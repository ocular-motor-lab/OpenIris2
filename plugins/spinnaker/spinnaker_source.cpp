// Teledyne cameras through the Spinnaker SDK. See spinnaker.hpp. Ported in behavior (not in
// code) from OpenIris's SpinnakerInterface (CameraEyeSpinnaker.cs), with its lessons kept:
// - every change to a camera happens on its own grabbing thread, between frames (a parameter read
//   or written while a hardware trigger arrives put the firmware in a bad state);
// - a camera left acquiring by a program that crashed is stopped before it's configured;
// - enough stream buffers that a frame isn't overwritten while it waits;
// - when tracking stops, the cameras go back to free running, so SpinView finds them working.
#include "spinnaker.hpp"

#include <stdexcept>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <optional>

#include "Spinnaker.h"
#include "SpinGenApi/SpinnakerGenApi.h"

#include "openiris/clock.hpp"
#include "openiris/log.hpp"
#include "openiris/settings.hpp"
#include "spinnaker_plan.hpp"
#include "spinnaker_scan.hpp"

namespace oi {

namespace {

using spinnaker::kMaxSpinCameras;
constexpr const char* kTriggerLine = "Line2";  // red wire: the leader's exposure signal
constexpr const char* kStrobeLine = "Line1";   // white wire
constexpr const char* kInputLine = "Line0";    // black wire: free for a sync input
constexpr int kStreamBuffers = 200;            // ~0.4 s at 500 Hz: frames waiting are never overwritten

std::string text_of(const Spinnaker::GenICam::gcstring& s) { return std::string(s.c_str()); }

/// "500", "499.5".
std::string number(double v) {
  char b[32];
  std::snprintf(b, sizeof b, "%g", v);
  return b;
}

/// "162 MB/s" (1 MB = 10^6 bytes, as USB rates are given).
std::string megabytes(double bytes_per_second) {
  char b[32];
  std::snprintf(b, sizeof b, "%.0f MB/s", bytes_per_second / 1e6);
  return b;
}

/// A USB link Spinnaker lists cameras on (an interface: its ID, and its name for people).
struct UsbLink {
  std::string id, name;
};

// Spinnaker nodes that a camera model may not have: try, and say why not in the log.
template <class F>
bool try_node(const std::string& what, F&& f) {
  try {
    f();
    return true;
  } catch (const Spinnaker::Exception& e) {
    log(LogLevel::Debug, "spinnaker", what + ": " + e.what());
    return false;
  }
}

// Holds the Spinnaker system while any source or listing uses it.
class SystemHandle {
 public:
  SystemHandle() : system_(Spinnaker::System::GetInstance()) {}
  ~SystemHandle() {
    try {
      system_->ReleaseInstance();
    } catch (...) {
    }
  }
  Spinnaker::SystemPtr operator->() const { return system_; }

 private:
  Spinnaker::SystemPtr system_;
};

struct CameraSettings {
  std::string serial;
  int device = 0;  // its number in the list Spinnaker gives; the serial wins when it is not empty
  int roi_x = -1, roi_y = -1, width = 720, height = 450;
  double exposure_ms = 0;  // 0: as long as the frame rate allows
  double gain_db = 9;
};

class SpinnakerSource : public FrameSource {
 public:
  /// `cameras`: how many the rig has (PLUGINS-SPEC 8.15), given as a value; 0: two, with one the leader.
  explicit SpinnakerSource(int cameras) : want_(cameras > 0 ? std::clamp(cameras, 1, kMaxSpinCameras) : 2) {}
  ~SpinnakerSource() override { close(); }

  [[nodiscard]] std::vector<CameraInfo> cameras() const override {
    std::lock_guard lock(mutex_);
    std::vector<CameraInfo> out;
    if (count_ > 0) {
      for (int c = 0; c < count_; ++c) {
        const auto& cam = info_[static_cast<std::size_t>(c)];
        out.push_back({cam.name, FrameRole::Eye, cam.sensor_w, cam.sensor_h, frame_rate_, false, CameraClock::Hardware});
      }
      return out;
    }
    // Not opened yet (the cameras open at Start): the cameras the settings ask for, so what each
    // sees, the eye mapping and the pipeline can be set up while stopped. Their size until then is
    // the image size asked for; the sensor's own comes when they open.
    const double rate = get<double>(settings_prefix() + "frame_rate", 500);
    for (int c = 0; c < planned_cameras(); ++c) {
      const std::string p = settings_prefix() + "camera" + std::to_string(c) + ".";
      const std::string serial = get<std::string>(p + "serial", "");
      const int w = get<int>(p + "roi.width", 720), h = get<int>(p + "roi.height", 450);  // 0: the whole sensor, known when it opens
      out.push_back({"Teledyne camera " + std::to_string(c) + (serial.empty() ? "" : " " + serial), FrameRole::Eye,
                     w > 0 ? w : 720, h > 0 ? h : 450, rate, false, CameraClock::Hardware});
    }
    return out;
  }

  /// What each camera applied of what was asked (read back from it after it was set), from a copy under a
  /// lock of its own: open() holds mutex_ for as long as the cameras take to open, and this never waits.
  [[nodiscard]] std::optional<CameraReport> report(int camera) const override {
    if (camera < 0 || camera >= kMaxSpinCameras) return std::nullopt;
    std::lock_guard lock(report_mutex_);
    if (!reported_[static_cast<std::size_t>(camera)]) return std::nullopt;
    return reports_[static_cast<std::size_t>(camera)];
  }

  /// The driver's own counts (its stream's), as the camera's thread last read them (refresh_loss_counts), with the incomplete
  /// frames grab() threw away.
  [[nodiscard]] std::optional<CameraLossCounts> camera_loss_counts(int camera) const override {
    if (camera < 0 || camera >= kMaxSpinCameras) return std::nullopt;
    const auto c = static_cast<std::size_t>(camera);
    CameraLossCounts n;
    n.incomplete = std::max(incomplete_[c].load(std::memory_order_relaxed), stream_incomplete_[c].load(std::memory_order_relaxed));
    n.no_buffer = stream_lost_[c].load(std::memory_order_relaxed);
    n.dropped = stream_dropped_[c].load(std::memory_order_relaxed);
    n.overflow = stream_overflow_[c].load(std::memory_order_relaxed);
    return n;
  }

  /// Together when the leader triggers the others (the trigger setting, D560); one camera is always in step with itself.
  [[nodiscard]] bool cameras_triggered_together() const override { return want_ <= 1 || trigger_; }

  /// The newest latch of camera `camera`'s clock (refresh_clock_latch).
  [[nodiscard]] std::optional<ClockLatch> clock_latch(int camera) const override {
    if (camera < 0 || camera >= kMaxSpinCameras) return std::nullopt;
    std::lock_guard lock(latch_mutex_);
    const ClockLatch& l = latch_[static_cast<std::size_t>(camera)];
    if (l.count == 0) return std::nullopt;
    return l;
  }

  [[nodiscard]] Capabilities capabilities() const override {
    Capabilities c;
    c.movable_roi = true;
    c.exposure_control = true;
    c.hardware_timestamps = true;
    return c;
  }

  /// Until each camera's "sees" (rig.camera<N>.sees) says otherwise: camera 0 the left eye, camera 1
  /// the right, any others nothing.
  [[nodiscard]] std::array<EyeRegion, kEyeCount> eye_mapping() const override {
    std::lock_guard lock(mutex_);
    if ((count_ > 0 ? count_ : planned_cameras()) >= 2) return {EyeRegion{0, {}, {}}, EyeRegion{1, {}, {}}};
    return {EyeRegion{0, {}, {}}, EyeRegion{-1, {}, {}}};
  }

  // The extras: which camera leads, and each camera's serial number. The frame rate and each camera's device, window, exposure and gain
  // are the standards (D538), said below.
  void declare_settings(Settings& settings) override {
    settings_ = &settings;
    settings.declare_choice(settings_prefix() + "leader", "camera 0", spinnaker::leader_choices(),
                            "With several cameras: the one that runs on its own clock and triggers all the others (any "
                            "camera can, they're wired the same). One of the cameras used.",
                            Live::Idle);
    settings.declare_bool(settings_prefix() + "trigger", true,
                          "With several cameras: the leader triggers the others through their trigger wire, so they take each frame "
                          "together (on), or each runs on its own clock at the frame rate (off: OpenIris pairs their frames by "
                          "time, and the faster camera's extra frame every few minutes goes into no frame set; D560).",
                          Live::Idle);
    for (int c = 0; c < kMaxSpinCameras; ++c) {
      settings.declare_text(settings_prefix() + "camera" + std::to_string(c) + ".serial", "",
                            "Serial number of this camera: it wins over the device number when it is not empty (empty: the device "
                            "number says which; filled in when it opens). Changing the device number clears it.");
    }
  }

  [[nodiscard]] std::optional<NumberLimits> frame_rate_limits() const override { return NumberLimits{1, 2000, 500}; }

  // Only the plugin's own default: which others a camera has depends on its sensor, which is not known here (Custom sets any).
  [[nodiscard]] std::vector<CameraMode> frame_modes() const override { return {{720, 450, 500}}; }

  [[nodiscard]] std::optional<CameraControls> camera_controls(int camera) const override {
    if (camera < 0 || camera >= kMaxSpinCameras) return std::nullopt;
    CameraControls c;
    c.device = IntLimits{0, 99, camera};
    c.window = CameraWindow{{-1, 10000, -1}, {-1, 10000, -1}, {0, 10000, 720}, {0, 10000, 450}};
    c.exposure_ms = NumberLimits{0, 1000, 0};
    c.gain_db = NumberLimits{0, 48, 9};
    return c;
  }

  void open() override {
    std::lock_guard lock(mutex_);
    if (count_ > 0) return;
    read_settings();  // throws when the leader isn't one of the cameras
    system_ = std::make_unique<SystemHandle>();
    const auto links = usb_links();  // before listing the cameras: listing the links lists them again
    list_ = (*system_)->GetCameras();
    const int found = static_cast<int>(list_.GetSize());
    if (found < want_) {
      const std::string serials = describe_list();
      list_.Clear();
      system_.reset();
      throw std::runtime_error("need " + std::to_string(want_) + " Spinnaker camera" + (want_ > 1 ? "s" : "") + ", found " +
                               std::to_string(found) + (serials.empty() ? "" : " (" + serials + ")") +
                               ". Check the cables and that no other program (SpinView) is using them.");
    }
    // What a failure says besides why: the cameras Spinnaker lists, and the ones the rig took.
    std::string context = "Spinnaker lists " + std::to_string(found) + (found == 1 ? " camera: " : " cameras: ") + describe_list();
    try {
      // The cameras by serial number when given, else in the order Spinnaker lists them.
      std::vector<std::string> wanted, connected;
      std::vector<int> numbers;
      for (int c = 0; c < want_; ++c) {
        wanted.push_back(cfg_[static_cast<std::size_t>(c)].serial);
        numbers.push_back(cfg_[static_cast<std::size_t>(c)].device);
      }
      for (int i = 0; i < found; ++i) {
        connected.push_back(text_of(list_.GetByIndex(static_cast<unsigned>(i))->TLDevice.DeviceSerialNumber.GetValue()));
      }
      const auto assigned = spinnaker::assign_cameras(wanted, numbers, connected);
      for (const auto& note : assigned.notes) log_warning("spinnaker", note);
      context += "; the rig took";
      for (int c = 0; c < want_; ++c) {
        context += (c == 0 ? " " : ", ") + std::string("camera ") + std::to_string(c + 1) + " = " +
                   connected[static_cast<std::size_t>(assigned.connected[static_cast<std::size_t>(c)])];
      }
      for (int c = 0; c < want_; ++c) {
        const int i = assigned.connected[static_cast<std::size_t>(c)];
        cams_[static_cast<std::size_t>(c)] = list_.GetByIndex(static_cast<unsigned>(i));
        const auto link = links.find(connected[static_cast<std::size_t>(i)]);
        link_[static_cast<std::size_t>(c)] = link == links.end() ? UsbLink{} : link->second;
        // Where it was found, whichever way: the device number follows the camera that was found (the serial is written in configure()).
        if (settings_ && cfg_[static_cast<std::size_t>(c)].device != i) {
          (void)settings_->set(camera_setting_path(id(), c, "device"), static_cast<std::int64_t>(i), ChangeOrigin::Code);
        }
      }
      count_ = want_;
      for (int c = 0; c < count_; ++c) configure(c);
      if (count_ > 1) {
        if (trigger_) configure_triggers();
        else run_free();
      }
      report_links();
    } catch (const Spinnaker::Exception& e) {
      release_cameras();
      throw std::runtime_error(std::string("Spinnaker: ") + e.what() + " (" + context + ")");
    } catch (const std::exception& e) {
      release_cameras();
      throw std::runtime_error(std::string(e.what()) + " (" + context + ")");
    }
  }

  void close() override {
    std::lock_guard lock(mutex_);
    release_cameras();
  }

  void start(Pacing pacing) override {
    pacing_ = pacing;
    stopping_ = false;
    std::lock_guard lock(mutex_);
    try {
      // The followers first: each then waits for the leader's first exposure, so all cameras' first
      // frames are the same moment and their frame numbers match.
      for (const int c : spinnaker::start_order(count_, leader_)) cams_[static_cast<std::size_t>(c)]->BeginAcquisition();
    } catch (const Spinnaker::Exception& e) {
      throw std::runtime_error(std::string("Spinnaker: can't start acquiring: ") + e.what());
    }
    acquiring_ = true;
  }

  void stop() override {
    stopping_ = true;
    acquiring_ = false;
  }

  /// The whole sensor, for centering the window on the eye (UI-SPEC 5.2). A Teledyne camera can't change the size of its window while it
  /// streams, and stopping the stream breaks what cameras triggered together share (their frame numbers start again, so their frames no
  /// longer pair). So the sensor is taken in tiles, the window moving from place to place while the stream goes on (spinnaker_scan.hpp):
  /// the camera's own thread moves it and copies a frame from each place; the frames go on to the pipeline all the while, as when the
  /// ROI is moved by hand (a few frames of other parts of the sensor, no gap). Needs the camera to say in each frame where its window
  /// was (the chunk data), or a frame can't be told from one that was on its way before the move.
  bool grab_full_frame(int camera, Frame& frame) override {
    if (camera < 0 || camera >= kMaxSpinCameras) return false;
    const auto c = static_cast<std::size_t>(camera);
    int tiles = 1;
    {
      std::lock_guard lock(mutex_);
      if (camera >= count_) {
        if (count_ == 0) throw std::runtime_error("the cameras open when tracking starts: start tracking, then center the eyes");
        return false;
      }
      if (!acquiring_) throw std::runtime_error("the camera is not streaming");
      if (!roi_chunks_[c]) {
        throw std::runtime_error("the camera does not say in each frame where its window sits (the chunk data OffsetX and OffsetY), so a frame "
                                 "from a new place can't be told from one that was on its way");
      }
      const int w = std::max(1, cfg_[c].width), h = std::max(1, cfg_[c].height);
      tiles = ((info_[c].sensor_w + w - 1) / w) * ((info_[c].sensor_h + h - 1) / h);
    }
    auto request = std::make_shared<spinnaker::SensorGrab>();
    {
      std::lock_guard lock(scan_mutex_);
      if (scan_[c]) throw std::runtime_error("the camera is already taking the picture of its sensor");
      scan_[c] = request;
    }
    // The camera's thread takes each tile from a frame of that place: some frames each, at the camera's rate.
    const spinnaker::SensorGrab::Picture picture = request->wait(3.0 + 0.5 * tiles);
    frame.resize(picture.width, picture.height);
    for (int y = 0; y < picture.height; ++y) {
      std::memcpy(frame.mutable_row(y), picture.pixels.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(picture.width),
                  static_cast<std::size_t>(picture.width));
    }
    auto& info = frame.mutable_info();
    info.camera = camera;
    info.role = FrameRole::Eye;
    info.roi = Rect{0, 0, picture.width, picture.height};
    info.source_position = -1;
    return true;
  }

  bool grab(int camera, Frame& frame) override {
    if (camera < 0 || camera >= count_) return false;
    const auto c = static_cast<std::size_t>(camera);
    Spinnaker::CameraPtr cam = cams_[c];
    apply_live_settings(camera);  // between frames, on this camera's own thread
    refresh_loss_counts(camera);
    refresh_clock_latch(camera);
    while (!stopping_) {
      Spinnaker::ImagePtr image;
      try {
        image = cam->GetNextImage(100);
      } catch (const Spinnaker::Exception& e) {
        if (e.GetError() == Spinnaker::SPINNAKER_ERR_TIMEOUT) continue;  // the follower waits for triggers
        if (stopping_) return false;
        throw std::runtime_error("Spinnaker camera " + std::to_string(camera) + ": " + e.what());
      }
      // Frame numbers count from the camera's first frame, even one that came incomplete: a
      // follower whose first frame is lost then still numbers its frames as the others do.
      const std::uint64_t id = image->GetFrameID();
      if (!have_first_[c]) {
        first_id_[c] = id;
        have_first_[c] = true;
      }
      if (image->IsIncomplete()) {
        incomplete_[c].fetch_add(1, std::memory_order_relaxed);
        image->Release();
        continue;
      }
      const int w = static_cast<int>(image->GetWidth());
      const int h = static_cast<int>(image->GetHeight());
      const auto stride = static_cast<std::size_t>(image->GetStride());
      frame.resize(w, h);
      const auto* src = static_cast<const std::uint8_t*>(image->GetData());
      for (int y = 0; y < h; ++y) {
        std::memcpy(frame.mutable_data() + static_cast<std::ptrdiff_t>(y) * frame.stride(), src + static_cast<std::size_t>(y) * stride,
                    static_cast<std::size_t>(w));
      }
      auto& info = frame.mutable_info();
      info.camera = camera;
      info.role = FrameRole::Eye;
      info.frame_number = id - first_id_[c];
      info.hw_timestamp = static_cast<double>(image->GetTimeStamp()) * 1e-9;
      info.host_timestamp = now();
      info.source_position = -1;
      int ox = roi_now_[c][0], oy = roi_now_[c][1];
      std::int64_t lines = -1;
      // What the camera used: with the frame if it sends it, else what was read back from it when it was last
      // set (auto exposure and gain are off, so that holds until the source changes it); NaN if neither.
      double exposure_ms = actual_[c][0], gain_db = actual_[c][1];
      try {
        const Spinnaker::ChunkData& chunk = image->GetChunkData();
        if (roi_chunks_[c]) {
          ox = static_cast<int>(chunk.GetOffsetX());
          oy = static_cast<int>(chunk.GetOffsetY());
        }
        if (line_chunks_[c]) lines = chunk.GetExposureEndLineStatusAll();
        if (exposure_chunks_[c]) exposure_ms = chunk.GetExposureTime() * 1e-3;  // µs
        if (gain_chunks_[c]) gain_db = chunk.GetGain();
      } catch (const Spinnaker::Exception&) {
      }
      info.roi = Rect{ox, oy, w, h};
      info.lines = static_cast<std::int32_t>(lines);
      info.exposure_ms = exposure_ms;
      info.gain_db = gain_db;
      image->Release();
      scan_frame(camera, frame);
      return true;
    }
    return false;
  }

 private:
  struct CamInfo {
    std::string name, model, serial;
    int sensor_w = 0, sensor_h = 0;
  };

  template <class T>
  T get(const std::string& path, T fallback) const {
    const int i = settings_ ? settings_->index_of(path) : -1;
    if (i < 0) return fallback;
    const Value v = settings_->snapshot()->value(i);
    if constexpr (std::is_same_v<T, std::string>) {
      if (const auto* s = std::get_if<std::string>(&v)) return *s;
    } else if constexpr (std::is_same_v<T, bool>) {
      if (const auto* b = std::get_if<bool>(&v)) return *b;
    } else {
      if (const auto* d = std::get_if<double>(&v)) return static_cast<T>(*d);
      if (const auto* n = std::get_if<std::int64_t>(&v)) return static_cast<T>(*n);
    }
    return fallback;
  }

  // How many cameras the rig has (before they open): the source was made with that many.
  [[nodiscard]] int planned_cameras() const { return want_; }

  void read_settings() {
    frame_rate_ = get<double>(settings_prefix() + "frame_rate", 500);
    leader_ = spinnaker::leader_index(get<std::string>(settings_prefix() + "leader", "camera 0"), want_);
    trigger_ = get<bool>(settings_prefix() + "trigger", true);
    for (int c = 0; c < kMaxSpinCameras; ++c) {
      auto& s = cfg_[static_cast<std::size_t>(c)];
      s.serial = get<std::string>(settings_prefix() + "camera" + std::to_string(c) + ".serial", "");
      CameraValues v;
      v.device = c;
      v.roi = Rect{-1, -1, 720, 450};
      v.exposure_ms = 0;
      v.gain_db = 9;
      if (settings_) read_camera_values(*settings_->snapshot(), id(), c, v);
      s.device = v.device;
      s.roi_x = v.roi.x;
      s.roi_y = v.roi.y;
      s.width = v.roi.width;
      s.height = v.roi.height;
      s.exposure_ms = v.exposure_ms;
      s.gain_db = v.gain_db;
    }
    if (settings_) seen_version_.fill(settings_->snapshot()->version());
  }

  std::string describe_list() {
    std::string out;
    for (unsigned i = 0; i < list_.GetSize(); ++i) {
      try {
        auto cam = list_.GetByIndex(i);
        out += (out.empty() ? "" : ", ") + text_of(cam->TLDevice.DeviceModelName.GetValue()) + " " +
               text_of(cam->TLDevice.DeviceSerialNumber.GetValue());
      } catch (...) {
      }
    }
    return out;
  }

  // Which USB link (Spinnaker's interface) each connected camera is on, by serial. Nothing when
  // Spinnaker can't say: the links then go unreported.
  std::map<std::string, UsbLink> usb_links() {
    std::map<std::string, UsbLink> out;
    try_node("interfaces", [&] {
      Spinnaker::InterfaceList interfaces = (*system_)->GetInterfaces();
      for (unsigned i = 0; i < interfaces.GetSize(); ++i) {
        Spinnaker::InterfacePtr link = interfaces.GetByIndex(i);
        UsbLink l;
        l.id = text_of(link->TLInterface.InterfaceID.GetValue());
        try_node("InterfaceDisplayName", [&] { l.name = text_of(link->TLInterface.InterfaceDisplayName.GetValue()); });
        if (l.name.empty()) l.name = l.id;
        Spinnaker::CameraList on = link->GetCameras();
        for (unsigned k = 0; k < on.GetSize(); ++k) out[text_of(on.GetByIndex(k)->TLDevice.DeviceSerialNumber.GetValue())] = l;
        on.Clear();
      }
      interfaces.Clear();
    });
    return out;
  }

  double exposure_us(int c) const { return spinnaker::exposure_us_asked(cfg_[static_cast<std::size_t>(c)].exposure_ms, frame_rate_); }

  // What the camera has now, read back from it: the request is cut to the camera's range and rounded to its
  // steps, and its exposure to what the frame rate allows. Then the camera's report says it. NaN where it can't
  // be read (a model without the node): never the request in its place.
  void read_back(int c) {
    const auto cc = static_cast<std::size_t>(c);
    Spinnaker::CameraPtr cam = cams_[cc];
    double exposure_ms = std::numeric_limits<double>::quiet_NaN(), gain_db = exposure_ms;
    try_node("read exposure back", [&] { exposure_ms = cam->ExposureTime.GetValue() * 1e-3; });
    try_node("read gain back", [&] { gain_db = cam->Gain.GetValue(); });
    actual_[cc] = {exposure_ms, gain_db};
    CameraReport r;
    r.device = info_[cc].model;
    r.serial = info_[cc].serial;
    r.sensor_width = info_[cc].sensor_w;
    r.sensor_height = info_[cc].sensor_h;
    r.roi = Rect{roi_now_[cc][0], roi_now_[cc][1], cfg_[cc].width, cfg_[cc].height};
    r.exposure_ms = exposure_ms;
    r.gain_db = gain_db;
    r.note = spinnaker::applied_note(cfg_[cc].exposure_ms, exposure_ms, frame_rate_, cfg_[cc].gain_db, gain_db);
    if (roi_asked_[cc][0] != roi_now_[cc][0] || roi_asked_[cc][1] != roi_now_[cc][1]) {
      r.note += (r.note.empty() ? "" : "; ") + std::string("window position set to the camera's steps and range");
    }
    std::lock_guard lock(report_mutex_);
    reports_[cc] = std::move(r);
    reported_[cc] = true;
  }

  // Everything that can only be set while the camera isn't acquiring.
  void configure(int c) {
    const auto cc = static_cast<std::size_t>(c);
    Spinnaker::CameraPtr cam = cams_[cc];
    cam->Init();
    // A camera left acquiring by a program that crashed keeps its settings locked: stop it.
    try_node("AcquisitionStop", [&] { if (!cam->IsStreaming()) cam->AcquisitionStop.Execute(); });
    try_node("TriggerMode Off", [&] { cam->TriggerMode.FromString("Off"); });

    const std::string model = text_of(cam->DeviceModelName.GetValue());
    const std::string serial = text_of(cam->DeviceSerialNumber.GetValue());
    const std::string firmware = text_of(cam->DeviceFirmwareVersion.GetValue());
    info_[cc].name = model + " " + serial;
    info_[cc].model = model;
    info_[cc].serial = serial;
    log_info("spinnaker", "camera " + std::to_string(c) + ": " + model + ", serial " + serial + ", firmware " + firmware +
                              (count_ > 1 && trigger_ ? (c == leader_ ? " (leader)" : " (follower)") : ""));
    if (settings_ && cfg_[cc].serial != serial) {
      (void)settings_->set(settings_prefix() + "camera" + std::to_string(c) + ".serial", serial, ChangeOrigin::Code);
    }

    try_node("PixelFormat Mono8", [&] { cam->PixelFormat.FromString("Mono8"); });
    try_node("GammaEnable", [&] { cam->GammaEnable.SetValue(false); });
    cam->AcquisitionMode.FromString("Continuous");
    try_node("Binning", [&] {
      cam->BinningHorizontal.SetValue(1);
      cam->BinningVertical.SetValue(1);
    });
    cam->OffsetX.SetValue(0);
    cam->OffsetY.SetValue(0);
    const int sw = static_cast<int>(cam->WidthMax.GetValue());
    const int sh = static_cast<int>(cam->HeightMax.GetValue());
    info_[cc].sensor_w = sw;
    info_[cc].sensor_h = sh;
    auto& s = cfg_[cc];
    if (s.width <= 0) s.width = sw;  // 0: the whole sensor
    if (s.height <= 0) s.height = sh;
    const auto wi = cam->Width.GetInc(), hi = cam->Height.GetInc();
    if (s.width < cam->Width.GetMin() || s.width > sw || s.width % wi != 0 || s.height < cam->Height.GetMin() || s.height > sh ||
        s.height % hi != 0) {
      throw std::runtime_error("camera " + std::to_string(c) + " (" + model + ") takes images of at most " + std::to_string(sw) +
                               "x" + std::to_string(sh) + " pixels, a width that is a multiple of " + std::to_string(wi) +
                               " and a height that is a multiple of " + std::to_string(hi) + ", not " +
                               std::to_string(s.width) + "x" + std::to_string(s.height));
    }
    cam->Width.SetValue(s.width);
    cam->Height.SetValue(s.height);
    // Where the window sits: centered unless set, rounded to the camera's steps.
    if (s.roi_x < 0) s.roi_x = (sw - s.width) / 2;
    if (s.roi_y < 0) s.roi_y = (sh - s.height) / 2;
    roi_asked_[cc] = {s.roi_x, s.roi_y};
    set_offset(c, s.roi_x, s.roi_y);
    if (settings_) {
      const std::string p = settings_prefix() + "camera" + std::to_string(c) + ".roi.";
      (void)settings_->set(p + "x", static_cast<std::int64_t>(roi_now_[cc][0]), ChangeOrigin::Code);
      (void)settings_->set(p + "y", static_cast<std::int64_t>(roi_now_[cc][1]), ChangeOrigin::Code);
    }

    // Enough stream buffers that a frame waiting in OpenIris's queues is never overwritten.
    try_node("StreamBufferCount", [&] {
      cam->TLStream.StreamBufferCountMode.FromString("Manual");
      const auto max = cam->TLStream.StreamBufferCountManual.GetMax();
      cam->TLStream.StreamBufferCountManual.SetValue(std::min<std::int64_t>(kStreamBuffers, max));
    });
    try_node("StreamBufferHandlingMode", [&] { cam->TLStream.StreamBufferHandlingMode.FromString("OldestFirst"); });

    // Chunk data with every frame: frame number, window position, input lines.
    cam->ChunkModeActive.SetValue(true);
    try_node("Chunk FrameID", [&] {
      cam->ChunkSelector.FromString("FrameID");
      cam->ChunkEnable.SetValue(true);
    });
    try_node("Chunk Timestamp", [&] {
      cam->ChunkSelector.FromString("Timestamp");
      cam->ChunkEnable.SetValue(true);
    });
    // What the camera used for the frame, if the model sends it (to check on ours: the SDK has the chunks, a model
    // may not): otherwise the values read back from the camera when it is set (read_back()).
    exposure_chunks_[cc] = try_node("Chunk ExposureTime", [&] {
      cam->ChunkSelector.FromString("ExposureTime");
      cam->ChunkEnable.SetValue(true);
    });
    gain_chunks_[cc] = try_node("Chunk Gain", [&] {
      cam->ChunkSelector.FromString("Gain");
      cam->ChunkEnable.SetValue(true);
    });
    if (!exposure_chunks_[cc] || !gain_chunks_[cc]) {
      log_info("spinnaker", "camera " + std::to_string(c) + " (firmware " + firmware +
                                ") doesn't send its exposure or gain with each frame: they are what the camera reports after "
                                "they are set");
    }
    roi_chunks_[cc] = try_node("Chunk OffsetX/Y", [&] {
      cam->ChunkSelector.FromString("OffsetX");
      cam->ChunkEnable.SetValue(true);
      cam->ChunkSelector.FromString("OffsetY");
      cam->ChunkEnable.SetValue(true);
    });
    line_chunks_[cc] = try_node("Chunk ExposureEndLineStatusAll", [&] {
      cam->ChunkSelector.FromString("ExposureEndLineStatusAll");
      cam->ChunkEnable.SetValue(true);
    });
    if (!line_chunks_[cc]) {
      log_warning("spinnaker", "camera " + std::to_string(c) + " (firmware " + firmware +
                                   ") can't report its input lines with each frame: that needs firmware 2306.0.653.0 or later");
    }

    // Line 0 (black wire) reads a sync signal, whatever the number of cameras.
    try_node("input line 0", [&] {
      cam->LineSelector.FromString(kInputLine);
      cam->LineMode.FromString("Input");
      cam->LineInverter.SetValue(false);
    });

    // The USB link at its fastest, every time: a camera can come back from a power cycle with a
    // lower throughput limit, which caps its frame rate (and sends each frame more slowly).
    std::int64_t limit = 0;
    try_node("DeviceLinkThroughputLimit", [&] { cam->DeviceLinkThroughputLimit.SetValue(cam->DeviceLinkThroughputLimit.GetMax()); });
    try_node("DeviceLinkThroughputLimit read", [&] { limit = cam->DeviceLinkThroughputLimit.GetValue(); });
    need_[cc] = spinnaker::mono8_bytes_per_second(s.width, s.height, frame_rate_);
    const std::string sends = std::to_string(s.width) + " x " + std::to_string(s.height) + " pixels at " + number(frame_rate_) +
                              " Hz, Mono8: " + megabytes(need_[cc]);
    const std::string carries = limit > 0 ? megabytes(static_cast<double>(limit)) : std::string("an unknown rate");
    log_info("spinnaker", "camera " + std::to_string(c) + " sends " + sends + "; its USB link is set to carry up to " + carries);
    if (limit > 0 && need_[cc] > static_cast<double>(limit)) {
      log_warning("spinnaker", "camera " + std::to_string(c) + " needs more than its USB link carries (" + sends + ", up to " +
                                   carries + "): a smaller image or a lower frame rate");
    }

    cam->GainAuto.FromString("Off");
    cam->Gain.SetValue(std::clamp(s.gain_db, cam->Gain.GetMin(), cam->Gain.GetMax()));
    cam->ExposureAuto.FromString("Off");
    try_node("AcquisitionFrameRateEnable", [&] { cam->AcquisitionFrameRateEnable.SetValue(true); });
    const double max_rate = cam->AcquisitionFrameRate.GetMax();
    if (frame_rate_ > max_rate) {
      throw std::runtime_error("camera " + std::to_string(c) + " (" + model + ") can take at most " +
                               std::to_string(static_cast<int>(max_rate)) + " frames per second at " + std::to_string(s.width) +
                               "x" + std::to_string(s.height) + " pixels, not " + number(frame_rate_) +
                               (limit > 0 && need_[cc] > static_cast<double>(limit)
                                    ? " (that needs " + megabytes(need_[cc]) + ", its USB link carries up to " + carries + ")"
                                    : std::string()));
    }
    cam->ExposureTime.SetValue(std::clamp(exposure_us(c), cam->ExposureTime.GetMin(), cam->ExposureTime.GetMax()));
    cam->AcquisitionFrameRate.SetValue(frame_rate_);
    asked_[cc] = {s.exposure_ms, s.gain_db};
    read_back(c);
    have_first_[cc] = false;
    // The stream starts afresh, and its counts with it.
    incomplete_[cc] = 0;
    stream_incomplete_[cc] = 0;
    stream_lost_[cc] = 0;
    stream_dropped_[cc] = 0;
    stream_overflow_[cc] = 0;
    loss_read_at_[cc] = 0;
    {
      std::lock_guard latch_lock(latch_mutex_);
      latch_[cc] = {};
    }
    latch_at_[cc] = 0;
    overflow_read_at_[cc] = 0;
    camera_overflow_base_[cc] = read_overflow(cam);  // the camera keeps counting across streams: from here
  }

  // Several cameras: the leader drives line 2 (red wire) with its exposure; every other camera
  // takes a frame on each rising edge of it.
  void configure_triggers() {
    Spinnaker::CameraPtr lead = cams_[static_cast<std::size_t>(leader_)];
    lead->LineSelector.FromString(kTriggerLine);
    lead->LineMode.FromString("Output");
    lead->LineSource.FromString("ExposureActive");
    lead->TriggerMode.FromString("Off");  // runs on its own clock

    std::vector<int> followers;
    for (int c = 0; c < count_; ++c) {
      if (c == leader_) continue;
      followers.push_back(c);
      Spinnaker::CameraPtr follow = cams_[static_cast<std::size_t>(c)];
      // Each follower's own rate a little above the leader's, so it's never the one holding back;
      // the triggers set the real rate.
      try_node("follower rate", [&] {
        follow->AcquisitionFrameRate.SetValue(std::min(frame_rate_ + 50.0, follow->AcquisitionFrameRate.GetMax()));
      });
      follow->LineSelector.FromString(kTriggerLine);
      try_node("V3_3Enable", [&] { follow->V3_3Enable.SetValue(false); });
      follow->LineMode.FromString("Input");
      try_node("LineInverter", [&] { follow->LineInverter.SetValue(false); });
      try_node("Deglitch", [&] { follow->LineInputFilterSelector.FromString("Deglitch"); });
      follow->TriggerMode.FromString("Off");  // the trigger source can only be set with triggers off
      follow->TriggerSelector.FromString("FrameStart");
      follow->TriggerSource.FromString(kTriggerLine);
      follow->TriggerActivation.FromString("RisingEdge");
      try_node("TriggerOverlap", [&] { follow->TriggerOverlap.FromString("ReadOut"); });
      follow->TriggerMode.FromString("On");

      // The strobe: only the leader may pull the shared line low, so the followers' outputs stay high.
      try_node("strobe line", [&] {
        follow->LineSelector.FromString(kStrobeLine);
        follow->LineInverter.SetValue(false);
        follow->LineSource.FromString("UserOutput3");
        follow->UserOutputSelector.FromString("UserOutput3");
        follow->UserOutputValue.SetValue(true);
      });
    }
    log_info("spinnaker", "camera " + std::to_string(leader_) + " leads; camera" + (followers.size() > 1 ? "s " : " ") +
                              spinnaker::camera_list(followers) + " follow" + (followers.size() > 1 ? "" : "s") +
                              " its triggers on " + kTriggerLine);
  }

  // Several cameras on their own clocks (the trigger setting off): none follows a trigger, each takes frames at the frame rate.
  // Their frames aren't taken together: the engine pairs them by time (D560).
  void run_free() {
    for (int c = 0; c < count_; ++c) {
      Spinnaker::CameraPtr cam = cams_[static_cast<std::size_t>(c)];
      try_node("TriggerMode Off", [&] { cam->TriggerMode.FromString("Off"); });
      try_node("frame rate", [&] { cam->AcquisitionFrameRate.SetValue(std::min(frame_rate_, cam->AcquisitionFrameRate.GetMax())); });
    }
    log_info("spinnaker", "cameras " + spinnaker::camera_list([&] {
                            std::vector<int> all;
                            for (int c = 0; c < count_; ++c) all.push_back(c);
                            return all;
                          }()) + " each run on their own clock, not triggered together: their frames are paired by time");
  }

  // The camera's clock latched at a known moment of the engine's (D560), on the camera's own thread, once a second: the
  // engine maps the camera's clock onto its own by these, free of the frames' transfer delay. Two short questions to the
  // camera over USB (latch, then read), between frames; the moment is the one around the latch.
  void refresh_clock_latch(int c) {
    const auto cc = static_cast<std::size_t>(c);
    const double t = now();
    if (t - latch_at_[cc] < 1.0) return;
    latch_at_[cc] = t;
    Spinnaker::CameraPtr cam = cams_[cc];
    try {
      if (!Spinnaker::GenApi::IsAvailable(cam->TimestampLatch) || !Spinnaker::GenApi::IsReadable(cam->TimestampLatchValue)) return;
      const double before = now();
      cam->TimestampLatch.Execute();
      const double after = now();
      const auto ns = static_cast<std::int64_t>(cam->TimestampLatchValue.GetValue());
      std::lock_guard lock(latch_mutex_);
      latch_[cc] = {static_cast<double>(ns) * 1e-9, before, after, latch_[cc].count + 1};
    } catch (const Spinnaker::Exception&) {
    }
  }

  // What the cameras send on each USB link (Spinnaker's interfaces), against what one USB 3 host
  // controller carries.
  void report_links() const {
    std::vector<std::string> ids;
    std::vector<double> need;
    for (int c = 0; c < count_; ++c) {
      ids.push_back(link_[static_cast<std::size_t>(c)].id);
      need.push_back(need_[static_cast<std::size_t>(c)]);
    }
    for (const auto& l : spinnaker::link_loads(ids, need)) {
      const std::string what = "camera" + std::string(l.cameras.size() > 1 ? "s " : " ") + spinnaker::camera_list(l.cameras) +
                               " on USB interface " + link_[static_cast<std::size_t>(l.cameras.front())].name + ": " +
                               megabytes(l.bytes_per_second) + (l.cameras.size() > 1 ? " together" : "");
      if (l.too_much()) {
        log_warning("spinnaker", what + ", more than one USB 3 host controller carries (about 320 to 380 MB/s): frames will "
                                        "be lost if they share one. Spread them over more controllers (docs/hardware.md).");
      } else {
        log_info("spinnaker", what);
      }
    }
  }

  // The camera as a scan of the sensor sees it: asked on the camera's own thread, which is where this is called from.
  class ScanCamera : public spinnaker::SensorGrab::Camera {
   public:
    ScanCamera(SpinnakerSource& source, int camera) : source_(source), c_(camera) {}

    spinnaker::ScanLimits limits() override {
      const auto cc = static_cast<std::size_t>(c_);
      spinnaker::ScanLimits l;
      l.sensor_w = source_.info_[cc].sensor_w;
      l.sensor_h = source_.info_[cc].sensor_h;
      l.tile_w = source_.cfg_[cc].width;
      l.tile_h = source_.cfg_[cc].height;
      try {
        Spinnaker::CameraPtr cam = source_.cams_[cc];
        l.x_inc = static_cast<int>(std::max<std::int64_t>(1, cam->OffsetX.GetInc()));
        l.y_inc = static_cast<int>(std::max<std::int64_t>(1, cam->OffsetY.GetInc()));
        l.x_max = static_cast<int>(cam->OffsetX.GetMax());
        l.y_max = static_cast<int>(cam->OffsetY.GetMax());
      } catch (const Spinnaker::Exception& e) {
        throw std::runtime_error(std::string("reading where the window can sit: ") + e.what());
      }
      return l;
    }

    std::pair<int, int> place() override {
      const auto cc = static_cast<std::size_t>(c_);
      return {source_.roi_now_[cc][0], source_.roi_now_[cc][1]};
    }

    std::pair<int, int> move(int x, int y) override {
      try {
        source_.set_offset(c_, x, y);
      } catch (const Spinnaker::Exception& e) {
        throw std::runtime_error(std::string("moving the window: ") + e.what());
      }
      return place();
    }

   private:
    SpinnakerSource& source_;
    int c_;
  };

  // A scan of the sensor under way (grab_full_frame): the frame goes to it, and on to the pipeline all the same.
  void scan_frame(int c, const Frame& frame) {
    const auto cc = static_cast<std::size_t>(c);
    std::shared_ptr<spinnaker::SensorGrab> request;
    {
      std::lock_guard lock(scan_mutex_);
      request = scan_[cc];
    }
    if (!request) return;
    ScanCamera camera(*this, c);
    const Rect& at = frame.info().roi;
    if (request->on_frame(camera, at.x, at.y, frame.width(), frame.height(), frame.row(0), static_cast<std::size_t>(frame.stride()))) {
      std::lock_guard lock(scan_mutex_);
      if (scan_[cc] == request) scan_[cc].reset();
    }
  }

  bool scanning(int c) const {
    std::lock_guard lock(scan_mutex_);
    return scan_[static_cast<std::size_t>(c)] != nullptr;
  }

  void set_offset(int c, int x, int y) {
    const auto cc = static_cast<std::size_t>(c);
    Spinnaker::CameraPtr cam = cams_[cc];
    const auto xi = std::max<std::int64_t>(1, cam->OffsetX.GetInc());
    const auto yi = std::max<std::int64_t>(1, cam->OffsetY.GetInc());
    const auto xmax = cam->OffsetX.GetMax(), ymax = cam->OffsetY.GetMax();
    const auto nx = std::clamp<std::int64_t>(x / xi * xi, 0, xmax);
    const auto ny = std::clamp<std::int64_t>(y / yi * yi, 0, ymax);
    cam->OffsetX.SetValue(nx);
    cam->OffsetY.SetValue(ny);
    roi_now_[cc] = {static_cast<int>(nx), static_cast<int>(ny)};
  }

  // The driver's counts of the frames it lost, read on the camera's own thread (the camera is open there) at most four times a
  // second: reading them is the driver's own memory, no transfer to the camera.
  void refresh_loss_counts(int c) {
    const auto cc = static_cast<std::size_t>(c);
    const double t = now();
    if (t - loss_read_at_[cc] < 0.25) return;
    loss_read_at_[cc] = t;
    Spinnaker::CameraPtr cam = cams_[cc];
    auto read = [&](Spinnaker::GenApi::IInteger& node, std::atomic<std::uint64_t>& into) {
      try {
        if (Spinnaker::GenApi::IsReadable(node)) {
          into.store(static_cast<std::uint64_t>(std::max<std::int64_t>(0, static_cast<std::int64_t>(node.GetValue()))), std::memory_order_relaxed);
        }
      } catch (const Spinnaker::Exception&) {
      }
    };
    read(cam->TLStream.StreamIncompleteFrameCount, stream_incomplete_[cc]);
    read(cam->TLStream.StreamLostFrameCount, stream_lost_[cc]);
    read(cam->TLStream.StreamDroppedFrameCount, stream_dropped_[cc]);
    // The camera's own count of the frames it never sent (its transmit queue overflowed): a question over USB, so once a
    // second, and counted from when this stream started (camera_overflow_base_).
    if (t - overflow_read_at_[cc] >= 1.0) {
      overflow_read_at_[cc] = t;
      if (const std::int64_t v = read_overflow(cam); v >= 0 && camera_overflow_base_[cc] >= 0) {
        stream_overflow_[cc].store(static_cast<std::uint64_t>(std::max<std::int64_t>(0, v - camera_overflow_base_[cc])), std::memory_order_relaxed);
      }
    }
  }

  // The camera's TransferQueueOverflowCount (Blackfly S and others: frames lost before being sent because its transmit queue
  // wasn't cleared fast enough); -1 where the camera has none.
  static std::int64_t read_overflow(const Spinnaker::CameraPtr& cam) {
    try {
      if (Spinnaker::GenApi::IsReadable(cam->TransferQueueOverflowCount)) return static_cast<std::int64_t>(cam->TransferQueueOverflowCount.GetValue());
    } catch (const Spinnaker::Exception&) {
    }
    return -1;
  }

  // Window position, exposure and gain may change while tracking: applied here, on the camera's
  // own thread, between frames.
  void apply_live_settings(int c) {
    if (!settings_) return;
    if (scanning(c)) return;  // the window is being moved from place to place: what was asked is applied when it is back
    const auto cc = static_cast<std::size_t>(c);
    const std::uint64_t v = settings_->snapshot()->version();
    if (v == seen_version_[cc]) return;
    seen_version_[cc] = v;
    const std::string p = settings_prefix() + "camera" + std::to_string(c) + ".";
    Spinnaker::CameraPtr cam = cams_[cc];
    const int x = get<int>(p + "roi.x", roi_now_[cc][0]);
    const int y = get<int>(p + "roi.y", roi_now_[cc][1]);
    bool changed = false;
    if (x >= 0 && y >= 0 && (x != roi_now_[cc][0] || y != roi_now_[cc][1])) {
      roi_asked_[cc] = {x, y};
      try_node("move ROI", [&] { set_offset(c, x, y); });
      changed = true;
    }
    auto& s = cfg_[cc];
    s.exposure_ms = get<double>(p + "exposure", s.exposure_ms);
    s.gain_db = get<double>(p + "gain", s.gain_db);
    if (s.exposure_ms != asked_[cc][0]) {
      try_node("exposure", [&] { cam->ExposureTime.SetValue(std::clamp(exposure_us(c), cam->ExposureTime.GetMin(), cam->ExposureTime.GetMax())); });
      asked_[cc][0] = s.exposure_ms;
      changed = true;
    }
    if (s.gain_db != asked_[cc][1]) {
      try_node("gain", [&] { cam->Gain.SetValue(std::clamp(s.gain_db, cam->Gain.GetMin(), cam->Gain.GetMax())); });
      asked_[cc][1] = s.gain_db;
      changed = true;
    }
    if (changed) read_back(c);  // what the camera did with it
  }

  void release_cameras() {
    acquiring_ = false;
    {
      std::lock_guard lock(scan_mutex_);
      scan_.fill(nullptr);
    }
    for (int c = 0; c < kMaxSpinCameras; ++c) {
      auto& cam = cams_[static_cast<std::size_t>(c)];
      if (!cam.IsValid()) continue;
      try {
        if (cam->IsStreaming()) cam->EndAcquisition();
      } catch (const Spinnaker::Exception& e) {
        log_warning("spinnaker", std::string("stopping camera ") + std::to_string(c) + ": " + e.what());
      }
      // Free running again, so other software (SpinView) finds the camera working.
      try_node("TriggerMode Off", [&] { cam->TriggerMode.FromString("Off"); });
      try_node("line 2 input", [&] {
        cam->LineSelector.FromString(kTriggerLine);
        cam->LineMode.FromString("Input");
      });
      try {
        cam->DeInit();
      } catch (...) {
      }
      cam = Spinnaker::CameraPtr();
    }
    link_.fill(UsbLink{});
    {
      std::lock_guard lock(report_mutex_);  // no camera, no report
      reported_.fill(false);
    }
    actual_.fill({std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::quiet_NaN()});
    count_ = 0;
    list_.Clear();
    system_.reset();
  }

  Settings* settings_ = nullptr;
  mutable std::mutex mutex_;
  std::unique_ptr<SystemHandle> system_;
  Spinnaker::CameraList list_;
  std::array<Spinnaker::CameraPtr, kMaxSpinCameras> cams_{};
  std::array<CamInfo, kMaxSpinCameras> info_{};
  std::array<CameraSettings, kMaxSpinCameras> cfg_{};
  std::array<std::array<int, 2>, kMaxSpinCameras> roi_now_{};
  std::array<std::array<double, 2>, kMaxSpinCameras> asked_{};  // exposure, gain last asked of the camera (the request, as set)
  std::array<std::array<int, 2>, kMaxSpinCameras> roi_asked_{};  // the window's position last asked of it
  std::array<std::array<double, 2>, kMaxSpinCameras> actual_{};  // exposure (ms), gain (dB) it has: read back from it
  std::array<bool, kMaxSpinCameras> exposure_chunks_{};
  std::array<bool, kMaxSpinCameras> gain_chunks_{};
  mutable std::mutex report_mutex_;  // the reports below; never held with mutex_, nor while talking to a camera
  std::array<CameraReport, kMaxSpinCameras> reports_{};
  std::array<bool, kMaxSpinCameras> reported_{};
  std::array<std::uint64_t, kMaxSpinCameras> seen_version_{};
  std::array<bool, kMaxSpinCameras> roi_chunks_{};
  std::array<bool, kMaxSpinCameras> line_chunks_{};
  std::array<bool, kMaxSpinCameras> have_first_{};
  std::array<std::uint64_t, kMaxSpinCameras> first_id_{};
  std::array<std::atomic<std::uint64_t>, kMaxSpinCameras> incomplete_{};
  // The driver's stream counts (refresh_loss_counts): since the stream opened.
  std::array<std::atomic<std::uint64_t>, kMaxSpinCameras> stream_incomplete_{};
  std::array<std::atomic<std::uint64_t>, kMaxSpinCameras> stream_lost_{};
  std::array<std::atomic<std::uint64_t>, kMaxSpinCameras> stream_dropped_{};
  std::array<std::atomic<std::uint64_t>, kMaxSpinCameras> stream_overflow_{};  // the camera's own, since the stream started
  std::array<std::int64_t, kMaxSpinCameras> camera_overflow_base_{};
  std::array<double, kMaxSpinCameras> loss_read_at_{};
  std::array<double, kMaxSpinCameras> overflow_read_at_{};
  mutable std::mutex latch_mutex_;  // latch_: written by a camera's thread, read by the engine's sync thread
  std::array<ClockLatch, kMaxSpinCameras> latch_{};
  std::array<double, kMaxSpinCameras> latch_at_{};  // when each camera's clock was last latched (its thread's)
  std::array<double, kMaxSpinCameras> need_{};  // bytes per second each camera sends
  std::array<UsbLink, kMaxSpinCameras> link_{};
  std::atomic<bool> stopping_{false};
  std::atomic<bool> acquiring_{false};  // the cameras stream (from Start to Stop)
  mutable std::mutex scan_mutex_;       // scan_: a request made by the thread that wants the sensor's picture, taken up by the camera's thread
  std::array<std::shared_ptr<spinnaker::SensorGrab>, kMaxSpinCameras> scan_{};
  int count_ = 0;  // cameras opened
  const int want_;  // the rig's cameras: with more than one, they're wired so that one (the leader) triggers all the others (docs/hardware.md)
  int leader_ = 0;
  std::atomic<bool> trigger_{true};  // several cameras: the leader triggers the others (else each on its own clock); read by the engine
  double frame_rate_ = 500;
};

}  // namespace

bool spinnaker_available() { return true; }

FrameSourcePtr make_spinnaker_source(int cameras) { return std::make_unique<SpinnakerSource>(cameras); }

std::vector<SpinnakerCameraInfo> list_spinnaker_cameras() {
  std::vector<SpinnakerCameraInfo> out;
  try {
    SystemHandle system;
    Spinnaker::CameraList list = system->GetCameras();
    for (unsigned i = 0; i < list.GetSize(); ++i) {
      auto cam = list.GetByIndex(i);
      out.push_back({text_of(cam->TLDevice.DeviceSerialNumber.GetValue()), text_of(cam->TLDevice.DeviceModelName.GetValue()), ""});
    }
    list.Clear();
  } catch (const Spinnaker::Exception& e) {
    log_warning("spinnaker", std::string("listing cameras: ") + e.what());
  }
  return out;
}

}  // namespace oi
