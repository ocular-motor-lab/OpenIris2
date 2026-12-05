// An EyeLink folder of JPEGs as a seekable source (SPEC 16.8, README.md): one camera that sees both eyes, each picture
// whole and in gray, on the device's own clock (the times in the folder), numbered by the device's own numbers. A
// folder with no times is placed by a frame rate the person states (the source's standard `frame_rate`), and says so.
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <mutex>
#include <stdexcept>

#include <opencv2/core.hpp>
#include <opencv2/imgcodecs.hpp>

#include "eyelink.hpp"
#include "openiris/clock.hpp"
#include "openiris/settings.hpp"
#include "openiris/standard_settings.hpp"
#include "openiris/video_source.hpp"

namespace oi::eyelink {

namespace {

class EyeLinkSource : public FrameSource {
 public:
  EyeLinkSource(Recording rec, bool loop, bool recorded_timing)
      : rec_(std::move(rec)), loop_(loop), recorded_timing_(recorded_timing), count_(static_cast<std::int64_t>(rec_.files.size())) {
    if (rec_.timed() && count_ >= 2 && rec_.times.back() > rec_.times.front()) {
      rate_ = static_cast<double>(count_ - 1) / (rec_.times.back() - rec_.times.front());
    }
  }

  [[nodiscard]] std::vector<CameraInfo> cameras() const override {
    std::string name = device_info(rec_.device).camera;
    if (!rec_.timed()) name += " (frame times from a stated rate, not recorded)";
    return {{name, FrameRole::Eye, rec_.width, rec_.height, rec_.timed() ? rate_ : stated_rate(), false,
             rec_.timed() ? CameraClock::Hardware : CameraClock::File}};
  }
  [[nodiscard]] Capabilities capabilities() const override {
    Capabilities caps;
    caps.seekable = true;
    caps.hardware_timestamps = rec_.timed();
    return caps;
  }
  /// One camera that sees both eyes, the left eye on the picture's left half (before the mirror, if the device's pictures arrive
  /// mirrored: the engine flips them back, regions and all).
  [[nodiscard]] std::array<EyeRegion, kEyeCount> eye_mapping() const override {
    const int half = rec_.width / 2;
    return {EyeRegion{0, Rect{0, 0, half, rec_.height}, {}}, EyeRegion{0, Rect{half, 0, rec_.width - half, rec_.height}, {}}};
  }

  /// The folder's frame rate is the person's only where it has no times.
  [[nodiscard]] std::optional<NumberLimits> frame_rate_limits() const override {
    if (rec_.timed()) return std::nullopt;
    return NumberLimits{0, 100000, 0};
  }
  void declare_settings(Settings& settings) override { settings_ = &settings; }

  void open() override {
    if (rec_.timed()) return;
    const double stated = stated_rate();
    if (!(stated > 0)) {
      throw std::runtime_error(std::string("these pictures have no frame times (no index.csv): state the camera's frame rate in Hz in ") +
                               settings_prefix() + "frame_rate (the source's settings), then start again");
    }
    rate_ = stated;
  }
  void start(Pacing pacing) override {
    FrameSource::start(pacing);
    stopping_ = false;
    emitted_ = 0;
    next_due_ = 0.0;
  }
  void stop() override { stopping_ = true; }

  bool grab(int camera, Frame& frame) override {
    if (stopping_ || camera != 0) return false;
    const bool is_paused = paused_.load();
    const bool paced = pacing_ == Pacing::RealTime || is_paused;
    if (paced) {
      if (next_due_ == 0.0 || next_due_ < now() - 0.5) next_due_ = now();
      sleep_until(next_due_);
      if (stopping_) return false;
    }
    std::lock_guard lock(mutex_);
    const bool hold = paused_.load();  // again: a pause may have come while sleeping
    if (seek_generation_ != seen_seek_.load()) {
      seek_generation_ = seen_seek_.load();
      position_next_ = seek_target_.load();
      have_current_ = false;
    }
    if (!hold || !have_current_) {
      std::int64_t pos = position_next_;
      if (pos >= count_) {
        if (!loop_) return false;
        pos = 0;
      }
      decode(pos);
      current_ = pos;
      position_next_ = pos + 1;
      have_current_ = true;
      position_.store(pos);
    }
    frame.resize(gray_.cols, gray_.rows);
    for (int y = 0; y < gray_.rows; ++y) std::copy_n(gray_.ptr<std::uint8_t>(y), gray_.cols, frame.mutable_row(y));
    auto& info = frame.mutable_info();
    info.camera = 0;
    info.role = FrameRole::Eye;
    info.source_position = current_;
    info.roi = Rect{0, 0, gray_.cols, gray_.rows};
    const double t = time_of(current_);
    info.hw_timestamp = t;
    if (recorded_timing_) {
      // Reprocessing: the device's own number and time, so the samples line up with its other files (SPEC 16.5).
      info.frame_number = static_cast<std::uint64_t>(rec_.numbers[static_cast<std::size_t>(current_)]);
      info.host_timestamp = t;
    } else {
      info.frame_number = emitted_;
      info.host_timestamp = now();
    }
    ++emitted_;
    if (paced) next_due_ += is_paused ? 1.0 / 30.0 : interval_after(current_);
    return true;
  }

  [[nodiscard]] std::int64_t frame_count() const override { return count_; }
  [[nodiscard]] std::int64_t position() const override { return position_.load(); }
  void seek(std::int64_t pos) override {
    seek_target_.store(std::clamp<std::int64_t>(pos, 0, std::max<std::int64_t>(0, count_ - 1)));
    seen_seek_.fetch_add(1);
  }
  void set_paused(bool p) override { paused_.store(p); }
  [[nodiscard]] bool paused() const override { return paused_.load(); }
  void set_looping(bool looping) override { loop_ = looping; }

 private:
  // The rate the person stated; 0: none (or the settings are not there yet).
  [[nodiscard]] double stated_rate() const {
    return settings_ ? read_frame_rate(*settings_->snapshot(), id(), 0.0) : 0.0;
  }
  // The frame's time (s): the folder's own, or its place at the stated rate from 0.
  [[nodiscard]] double time_of(std::int64_t pos) const {
    if (rec_.timed()) return rec_.times[static_cast<std::size_t>(pos)];
    return rate_ > 0 ? static_cast<double>(pos) / rate_ : 0.0;
  }
  // How long after frame `pos` the next is due: their own times' difference (the last one, a period).
  [[nodiscard]] double interval_after(std::int64_t pos) const {
    if (pos + 1 < count_ && rec_.timed()) return rec_.times[static_cast<std::size_t>(pos + 1)] - rec_.times[static_cast<std::size_t>(pos)];
    return rate_ > 0 ? 1.0 / rate_ : 1.0 / 30.0;
  }

  // Picture `pos` into gray_, the engine's gray (PLUGINS-SPEC 16.5): a gray picture as it is, a color one by the core's conversion.
  void decode(std::int64_t pos) {
    const auto& path = rec_.files[static_cast<std::size_t>(pos)];
    const cv::Mat m = cv::imread(path.string(), cv::IMREAD_ANYCOLOR);
    if (m.empty()) throw std::runtime_error(path.string() + ": can't be read as a picture");
    if (m.cols != rec_.width || m.rows != rec_.height || m.depth() != CV_8U || (m.channels() != 1 && m.channels() != 3)) {
      throw std::runtime_error(path.filename().string() + ": a picture of " + std::to_string(m.cols) + " x " + std::to_string(m.rows) +
                               ", " + std::to_string(m.channels()) + " channels, where the first is " + std::to_string(rec_.width) + " x " +
                               std::to_string(rec_.height) + " (every picture of a folder is the same)");
    }
    gray_.create(m.rows, m.cols, CV_8U);
    bgr_to_gray(m.ptr<std::uint8_t>(0), m.cols, m.rows, m.step, m.channels(), gray_.ptr<std::uint8_t>(0), gray_.step);
  }

  Recording rec_;
  bool loop_;
  bool recorded_timing_;
  std::int64_t count_;
  double rate_ = 0.0;  // the folder's own (from its times), or the one stated at open()
  Settings* settings_ = nullptr;

  cv::Mat gray_;
  std::mutex mutex_;
  std::int64_t position_next_ = 0;
  std::int64_t current_ = 0;
  bool have_current_ = false;
  std::uint64_t emitted_ = 0;
  double next_due_ = 0.0;
  std::uint64_t seek_generation_ = 0;
  std::atomic<std::uint64_t> seen_seek_{0};
  std::atomic<std::int64_t> seek_target_{0};
  std::atomic<bool> stopping_{false};
  std::atomic<bool> paused_{false};
  std::atomic<std::int64_t> position_{0};
};

}  // namespace

FrameSourcePtr make_source(Device device, const std::filesystem::path& folder, bool loop, bool recorded_timing) {
  return std::make_unique<EyeLinkSource>(read_recording(device, folder), loop, recorded_timing);
}

}  // namespace oi::eyelink
