// The standard cameras source (D610, issue 152): any camera the system reaches without a vendor's driver, one device per camera of the rig, through
// the system's own camera API (camera_standard.hpp). Frames carry the system's capture clock (`capture`), the format and rate are the camera's own,
// and the cameras run each on its own clock (the engine pairs their frames by time). The settings are the standard ones (D538): each camera's
// `device` and `size`, and the source's `frame_rate`; the one extra is `infrared`, which says what the pipeline gets: luminance of eyes (infrared
// eye cameras) or color of a face (a webcam).
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <mutex>
#include <stdexcept>
#include <variant>

#include "camera_standard.hpp"
#include "openiris/clock.hpp"
#include "openiris/settings.hpp"
#include "openiris/source.hpp"
#include "openiris/standard_settings.hpp"
#include "openiris/video_source.hpp"

namespace oi {

namespace {

constexpr int kMostCameras = 8;

class StandardCamerasSource : public FrameSource {
 public:
  explicit StandardCamerasSource(int cameras) : want_(cameras > 0 ? std::clamp(cameras, 1, kMostCameras) : 2) {}
  ~StandardCamerasSource() override { close(); }

  void declare_settings(Settings& settings) override {
    settings_ = &settings;
    settings.declare_bool(settings_prefix() + "infrared", true,
                          "What the cameras are: infrared cameras of the eyes (on: luminance only, each camera sees the eye the rig says) or "
                          "cameras of a face in visible light (off: color, the face found in each frame).",
                          Live::Idle);
  }
  [[nodiscard]] std::optional<NumberLimits> frame_rate_limits() const override { return NumberLimits{1, 1000, 30}; }
  /// The sizes camera 0's device lists, each at the highest rate it gives there (capped at 240 Hz), the largest first; none where there is none.
  [[nodiscard]] std::vector<CameraMode> frame_modes() const override {
    std::vector<CameraMode> out;
    const auto devices = standard_camera::list();
    if (devices.empty()) return out;
    const int index = std::clamp(device_setting(0), 0, static_cast<int>(devices.size()) - 1);
    for (const auto& f : devices[static_cast<std::size_t>(index)].formats) {
      out.push_back({f.width, f.height, std::min(f.max_rate, 240.0)});
    }
    std::sort(out.begin(), out.end(), [](const CameraMode& a, const CameraMode& b) { return a.width * a.height > b.width * b.height; });
    if (out.size() > 12) out.resize(12);
    return out;
  }
  [[nodiscard]] std::optional<CameraControls> camera_controls(int camera) const override {
    if (camera < 0 || camera >= kMostCameras) return std::nullopt;
    CameraControls c;
    c.device = IntLimits{0, 99, camera};
    c.size = CameraSize{{16, 7680, 640}, {16, 4320, 480}};
    c.exposure_ms = NumberLimits{0, 1000, 0};  // 0: as long as the frame rate allows; set on a camera that gives the control (report says whether it did)
    return c;
  }

  [[nodiscard]] bool cameras_triggered_together() const override { return planned() <= 1; }

  [[nodiscard]] std::vector<CameraInfo> cameras() const override {
    std::vector<CameraInfo> out;
    const bool ir = infrared();
    for (int c = 0; c < planned(); ++c) {
      std::lock_guard lock(mutex_);
      const bool open = c < static_cast<int>(open_.size()) && open_[static_cast<std::size_t>(c)];
      const auto& o = opened_[static_cast<std::size_t>(c)];
      out.push_back({open ? o.name : "camera " + std::to_string(c), ir ? FrameRole::Eye : FrameRole::Face, open ? o.width : size_of(c).first,
                     open ? o.height : size_of(c).second, open ? o.rate : rate_setting(), !ir, CameraClock::Capture});
    }
    return out;
  }
  [[nodiscard]] std::array<EyeRegion, kEyeCount> eye_mapping() const override {
    if (!infrared()) return {EyeRegion{0, {}, {}}, EyeRegion{0, {}, {}}};  // a face: both eyes, found in every frame
    if (planned() >= 2) return {EyeRegion{0, {}, {}}, EyeRegion{1, {}, {}}};
    return {EyeRegion{0, {}, {}}, EyeRegion{-1, {}, {}}};
  }
  [[nodiscard]] std::optional<CameraReport> report(int camera) const override {
    std::lock_guard lock(mutex_);
    if (camera < 0 || camera >= static_cast<int>(open_.size()) || !open_[static_cast<std::size_t>(camera)]) return std::nullopt;
    CameraReport r;
    r.device = opened_[static_cast<std::size_t>(camera)].name;
    r.sensor_width = opened_[static_cast<std::size_t>(camera)].width;
    r.sensor_height = opened_[static_cast<std::size_t>(camera)].height;
    r.exposure_ms = exposure_[static_cast<std::size_t>(camera)].exposure_ms;
    r.note = exposure_[static_cast<std::size_t>(camera)].note;
    return r;
  }
  [[nodiscard]] std::optional<CameraLossCounts> camera_loss_counts(int camera) const override {
    std::lock_guard lock(mutex_);
    if (camera < 0 || camera >= static_cast<int>(captures_.size()) || !captures_[static_cast<std::size_t>(camera)]) return std::nullopt;
    CameraLossCounts n;
    n.dropped = captures_[static_cast<std::size_t>(camera)]->dropped();
    return n;
  }

  void open() override {
    std::size_t count = 0;
    {
      std::lock_guard lock(mutex_);
      if (!captures_.empty()) return;
      const bool color = want_color_ && !infrared();  // color only when a step uses it, as the engine said before opening
      const double rate = rate_setting();
      std::vector<std::unique_ptr<standard_camera::Capture>> made;
      for (int c = 0; c < planned(); ++c) {
        const auto [w, h] = size_of(c);
        made.push_back(standard_camera::open(device_setting(c), w, h, rate, color));  // throws, naming why
      }
      captures_ = std::move(made);
      open_.assign(captures_.size(), true);
      for (std::size_t c = 0; c < captures_.size(); ++c) {
        opened_[c] = {captures_[c]->name(), captures_[c]->width(), captures_[c]->height(), captures_[c]->rate()};
      }
      numbers_.fill(0);
      seen_version_.fill(0);
      count = captures_.size();
    }
    for (std::size_t c = 0; c < count; ++c) apply_exposure(static_cast<int>(c), true);  // outside the lock, which it takes
  }
  void set_color(bool color) override { want_color_ = color; }
  void close() override {
    std::lock_guard lock(mutex_);
    for (auto& c : captures_) c->interrupt();
    captures_.clear();
    open_.clear();
  }
  void stop() override {
    stopping_ = true;
    std::lock_guard lock(mutex_);
    for (auto& c : captures_) c->interrupt();
  }
  void start(Pacing pacing) override {
    FrameSource::start(pacing);
    stopping_ = false;
  }

  bool grab(int camera, Frame& frame) override {
    standard_camera::Capture* capture = nullptr;
    {
      std::lock_guard lock(mutex_);
      if (camera < 0 || camera >= static_cast<int>(captures_.size())) return false;
      capture = captures_[static_cast<std::size_t>(camera)].get();
    }
    apply_exposure(camera, false);  // a change of the exposure setting, between frames
    // A live camera never ends: a camera silent for 5 s is an error, not "the source ended".
    standard_camera::Grabbed g;
    const double since = now();
    while (!capture->next(g, 0.1)) {
      if (stopping_) return false;
      if (now() - since > 5.0) throw std::runtime_error("camera " + std::to_string(camera) + " stopped sending frames (none for 5 s)");
    }
    if (g.channels == 4) {
      bgr_to_yuv420(g.pixels.data(), g.width, g.height, static_cast<std::size_t>(g.width) * 4, 4, frame);
    } else {
      frame.resize(g.width, g.height);
      for (int y = 0; y < g.height; ++y) std::memcpy(frame.mutable_row(y), g.pixels.data() + static_cast<std::size_t>(y) * g.width, static_cast<std::size_t>(g.width));
    }
    auto& info = frame.mutable_info();
    info.camera = camera;
    info.role = infrared() ? FrameRole::Eye : FrameRole::Face;
    info.frame_number = g.number;
    info.hw_timestamp = g.time;
    info.host_timestamp = g.arrival;
    info.roi = Rect{0, 0, frame.width(), frame.height()};
    info.source_position = -1;
    return true;
  }

 private:
  struct Opened {
    std::string name;
    int width = 0, height = 0;
    double rate = 0;
  };
  /// The exposure setting to the camera: with infrared cameras always (the pupil's brightness must not follow the scene), with cameras of a face only
  /// when a time is set (0 leaves the camera's own automatic exposure). `force`: at open; else only when the setting changed.
  void apply_exposure(int camera, bool force) {
    if (!settings_ || camera < 0 || camera >= kMostCameras) return;
    const auto c = static_cast<std::size_t>(camera);
    const double asked = get<double>(camera_setting_path(id(), camera, "exposure"), 0.0);
    if (!force) {
      const std::uint64_t v = settings_->snapshot()->version();
      if (v == seen_version_[c]) return;
      seen_version_[c] = v;
      if (asked == asked_[c]) return;
    }
    asked_[c] = asked;
    if (!infrared() && asked <= 0) return;
    standard_camera::Capture* capture = nullptr;
    {
      std::lock_guard lock(mutex_);
      if (c >= captures_.size()) return;
      capture = captures_[c].get();
    }
    const auto applied = capture->set_exposure(asked);
    std::lock_guard lock(mutex_);
    exposure_[c] = applied;
  }
  [[nodiscard]] int planned() const { return want_; }
  [[nodiscard]] bool infrared() const { return get<bool>(settings_prefix() + "infrared", true); }
  [[nodiscard]] double rate_setting() const { return get<double>(settings_prefix() + "frame_rate", 30.0); }
  [[nodiscard]] int device_setting(int camera) const { return get<int>(camera_setting_path(id(), camera, "device"), camera); }
  [[nodiscard]] std::pair<int, int> size_of(int camera) const {
    return {get<int>(camera_setting_path(id(), camera, "size.width"), 640), get<int>(camera_setting_path(id(), camera, "size.height"), 480)};
  }

  template <class T>
  T get(const std::string& path, T fallback) const {
    const int i = settings_ ? settings_->index_of(path) : -1;
    if (i < 0) return fallback;
    const Value v = settings_->snapshot()->value(i);
    if constexpr (std::is_same_v<T, bool>) {
      if (const auto* b = std::get_if<bool>(&v)) return *b;
    } else {
      if (const auto* d = std::get_if<double>(&v)) return static_cast<T>(*d);
      if (const auto* n = std::get_if<std::int64_t>(&v)) return static_cast<T>(*n);
    }
    return fallback;
  }

  int want_;
  Settings* settings_ = nullptr;
  mutable std::mutex mutex_;
  std::vector<std::unique_ptr<standard_camera::Capture>> captures_;
  std::vector<bool> open_;
  std::array<Opened, kMostCameras> opened_{};
  std::array<std::uint64_t, kMostCameras> numbers_{};
  std::array<standard_camera::AppliedExposure, kMostCameras> exposure_{};  // what each camera said of its exposure (under mutex_)
  std::array<double, kMostCameras> asked_{};
  std::array<std::uint64_t, kMostCameras> seen_version_{};
  bool want_color_ = false;  // said by the engine before open()
  std::atomic<bool> stopping_{false};
};

}  // namespace

FrameSourcePtr make_standard_cameras_source(int cameras) { return std::make_unique<StandardCamerasSource>(cameras); }

std::vector<StandardCameraDevice> list_standard_cameras() {
  std::vector<StandardCameraDevice> out;
  for (const auto& d : standard_camera::list()) out.push_back({d.name, d.id});
  return out;
}

}  // namespace oi
