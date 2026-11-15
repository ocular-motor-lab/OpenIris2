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
#include <cstring>
#include <mutex>

#include "Spinnaker.h"
#include "SpinGenApi/SpinnakerGenApi.h"

#include "openiris/clock.hpp"
#include "openiris/log.hpp"
#include "openiris/settings.hpp"

namespace oi {

namespace {

constexpr int kMaxSpinCameras = 2;
constexpr const char* kTriggerLine = "Line2";  // red wire: the leader's exposure signal
constexpr const char* kStrobeLine = "Line1";   // white wire
constexpr const char* kInputLine = "Line0";    // black wire: free for a sync input
constexpr int kStreamBuffers = 200;            // ~0.4 s at 500 Hz: frames waiting are never overwritten

std::string text_of(const Spinnaker::GenICam::gcstring& s) { return std::string(s.c_str()); }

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
  int roi_x = -1, roi_y = -1, width = 720, height = 450;
  double exposure_ms = 0;  // 0: as long as the frame rate allows
  double gain_db = 9;
};

class SpinnakerSource : public FrameSource {
 public:
  SpinnakerSource() = default;
  ~SpinnakerSource() override { close(); }

  [[nodiscard]] std::string name() const override { return "spinnaker"; }

  [[nodiscard]] std::vector<CameraInfo> cameras() const override {
    std::lock_guard lock(mutex_);
    std::vector<CameraInfo> out;
    if (count_ > 0) {
      for (int c = 0; c < count_; ++c) {
        const auto& cam = info_[static_cast<std::size_t>(c)];
        out.push_back({cam.name, FrameRole::Eye, cam.sensor_w, cam.sensor_h, frame_rate_});
      }
      return out;
    }
    // Not opened yet (the cameras open at Start): the cameras the settings ask for, so what each
    // sees, the eye mapping and the pipeline can be set up while stopped. Their size until then is
    // the image size asked for; the sensor's own comes when they open.
    const double rate = get<double>("source.spinnaker.frame_rate", 500);
    for (int c = 0; c < planned_cameras(); ++c) {
      const std::string p = "source.spinnaker.camera" + std::to_string(c) + ".";
      const std::string serial = get<std::string>(p + "serial", "");
      out.push_back({"Teledyne camera " + std::to_string(c) + (serial.empty() ? "" : " " + serial), FrameRole::Eye,
                     get<int>(p + "roi.width", 720), get<int>(p + "roi.height", 450), rate});
    }
    return out;
  }

  [[nodiscard]] Capabilities capabilities() const override {
    Capabilities c;
    c.movable_roi = true;
    c.exposure_control = true;
    c.hardware_timestamps = true;
    return c;
  }

  [[nodiscard]] std::array<EyeRegion, kEyeCount> eye_mapping() const override {
    std::lock_guard lock(mutex_);
    if ((count_ > 0 ? count_ : planned_cameras()) >= 2) return {EyeRegion{0, {}, {}}, EyeRegion{1, {}, {}}};
    return {EyeRegion{0, {}, {}}, EyeRegion{-1, {}, {}}};  // one camera: the left eye, until "sees" says otherwise
  }

  /// A camera by its serial (filled in when it first opens), else by its place (PLUGINS-SPEC 8.9):
  /// its rig follows it from one profile to another.
  [[nodiscard]] std::string camera_key(int camera) const override {
    std::string serial;
    if (settings_) {
      const auto snap = settings_->snapshot();
      if (const int i = snap->index_of("source.spinnaker.camera" + std::to_string(camera) + ".serial"); i >= 0) {
        if (const auto* s = std::get_if<std::string>(&snap->value(i))) serial = *s;
      }
    }
    return "spinnaker/" + (serial.empty() ? std::to_string(camera) : serial);
  }

  void declare_settings(Settings& settings) override {
    settings_ = &settings;
    settings.declare_int("source.spinnaker.cameras", 2, 1, kMaxSpinCameras, "",
                         "How many cameras: 2 are wired so that one triggers the other (docs/hardware.md).", false);
    settings.declare_double("source.spinnaker.frame_rate", 500, 1, 2000, "Hz",
                            "Frames per second of every camera. Smaller images, shorter ones especially, allow more.", false);
    settings.declare_choice("source.spinnaker.leader", "camera 0", {"camera 0", "camera 1"},
                            "With two cameras: the one that runs on its own clock and triggers the other (any camera can, "
                            "they're wired the same).", false);
    for (int c = 0; c < kMaxSpinCameras; ++c) {
      const std::string p = "source.spinnaker.camera" + std::to_string(c) + ".";
      settings.declare_text(p + "serial", "",
                            "Serial number of this camera (empty: the order Spinnaker lists them; filled in when it opens).");
      for (const char* edge : {"x", "y"}) {
        ParamDesc e;
        e.path = p + "roi." + edge;
        e.type = ParamType::Int;
        e.default_value = std::int64_t{-1};
        e.min = -1;
        e.max = 10000;
        e.units = "px";
        e.help = std::string("Hardware region of interest: ") + (edge[0] == 'x' ? "left" : "top") +
                 " edge on the sensor (-1: centered). Moves while tracking.";
        e.named = {{std::int64_t{-1}, "centered"}};
        settings.declare(std::move(e));
      }
      settings.declare_int(p + "roi.width", 720, 8, 10000, "px",
                           "Image width read from the sensor (the camera sets the step, e.g. 4). Applies at Start.");
      settings.declare_int(p + "roi.height", 450, 8, 10000, "px",
                           "Image height read from the sensor: shorter images allow higher frame rates. Applies at Start.");
      GroupDesc roi;  // one rectangle (UI-SPEC 13.3)
      roi.path = p + "roi";
      roi.kind = GroupKind::Rectangle;
      roi.label = "ROI";
      roi.help = "Hardware region of interest: what the sensor sends. Smaller images allow higher frame rates.";
      roi.parts = {{"x", p + "roi.x"}, {"y", p + "roi.y"}, {"width", p + "roi.width"}, {"height", p + "roi.height"}};
      roi.camera = c;
      settings.declare_group(std::move(roi));
      settings.declare_double(p + "exposure", 0, 0, 1000, "ms",
                              "Exposure time (0: as long as the frame rate allows, minus 0.5 ms).");
      settings.declare_double(p + "gain", 9, 0, 48, "dB", "Gain: brighter, but noisier.");
    }
  }

  void open() override {
    std::lock_guard lock(mutex_);
    if (count_ > 0) return;
    read_settings();
    system_ = std::make_unique<SystemHandle>();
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
    try {
      // The cameras by serial number when given, else in the order Spinnaker lists them.
      std::vector<bool> taken(static_cast<std::size_t>(found), false);
      for (int c = 0; c < want_; ++c) {
        const auto& s = cfg_[static_cast<std::size_t>(c)].serial;
        if (s.empty()) continue;
        Spinnaker::CameraPtr cam;
        try_node("GetBySerial", [&] { cam = list_.GetBySerial(s); });
        if (!cam.IsValid()) {
          log_warning("spinnaker", "camera " + std::to_string(c) + ": no camera with serial " + s + "; using the next one found");
          continue;
        }
        cams_[static_cast<std::size_t>(c)] = cam;
        for (int i = 0; i < found; ++i) {
          if (text_of(list_.GetByIndex(static_cast<unsigned>(i))->TLDevice.DeviceSerialNumber.GetValue()) == s) taken[static_cast<std::size_t>(i)] = true;
        }
      }
      for (int c = 0; c < want_; ++c) {
        if (cams_[static_cast<std::size_t>(c)].IsValid()) continue;
        for (int i = 0; i < found; ++i) {
          if (taken[static_cast<std::size_t>(i)]) continue;
          taken[static_cast<std::size_t>(i)] = true;
          cams_[static_cast<std::size_t>(c)] = list_.GetByIndex(static_cast<unsigned>(i));
          break;
        }
      }
      count_ = want_;
      for (int c = 0; c < count_; ++c) configure(c);
      if (count_ == 2) configure_triggers();
    } catch (const Spinnaker::Exception& e) {
      release_cameras();
      throw std::runtime_error(std::string("Spinnaker: ") + e.what());
    } catch (...) {
      release_cameras();
      throw;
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
      // The follower first: it then waits for the leader's first exposure, so both cameras' first
      // frames are the same moment and their frame numbers match.
      for (int c = 0; c < count_; ++c) {
        if (c != leader_ || count_ == 1) cams_[static_cast<std::size_t>(c)]->BeginAcquisition();
      }
      if (count_ == 2) cams_[static_cast<std::size_t>(leader_)]->BeginAcquisition();
    } catch (const Spinnaker::Exception& e) {
      throw std::runtime_error(std::string("Spinnaker: can't start acquiring: ") + e.what());
    }
  }

  void stop() override { stopping_ = true; }

  bool grab(int camera, Frame& frame) override {
    if (camera < 0 || camera >= count_) return false;
    const auto c = static_cast<std::size_t>(camera);
    Spinnaker::CameraPtr cam = cams_[c];
    apply_live_settings(camera);  // between frames, on this camera's own thread
    while (!stopping_) {
      Spinnaker::ImagePtr image;
      try {
        image = cam->GetNextImage(100);
      } catch (const Spinnaker::Exception& e) {
        if (e.GetError() == Spinnaker::SPINNAKER_ERR_TIMEOUT) continue;  // the follower waits for triggers
        if (stopping_) return false;
        throw std::runtime_error("Spinnaker camera " + std::to_string(camera) + ": " + e.what());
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
      const std::uint64_t id = image->GetFrameID();
      if (!have_first_[c]) {
        first_id_[c] = id;
        have_first_[c] = true;
      }
      info.frame_number = id - first_id_[c];
      info.hw_timestamp = static_cast<double>(image->GetTimeStamp()) * 1e-9;
      info.host_timestamp = now();
      info.source_position = -1;
      int ox = roi_now_[c][0], oy = roi_now_[c][1];
      std::int64_t lines = -1;
      try {
        const Spinnaker::ChunkData& chunk = image->GetChunkData();
        if (roi_chunks_[c]) {
          ox = static_cast<int>(chunk.GetOffsetX());
          oy = static_cast<int>(chunk.GetOffsetY());
        }
        if (line_chunks_[c]) lines = chunk.GetExposureEndLineStatusAll();
      } catch (const Spinnaker::Exception&) {
      }
      info.roi = Rect{ox, oy, w, h};
      info.lines = static_cast<std::int32_t>(lines);
      image->Release();
      return true;
    }
    return false;
  }

 private:
  struct CamInfo {
    std::string name;
    int sensor_w = 0, sensor_h = 0;
  };

  template <class T>
  T get(const std::string& path, T fallback) const {
    const int i = settings_ ? settings_->index_of(path) : -1;
    if (i < 0) return fallback;
    const Value v = settings_->snapshot()->value(i);
    if constexpr (std::is_same_v<T, std::string>) {
      if (const auto* s = std::get_if<std::string>(&v)) return *s;
    } else {
      if (const auto* d = std::get_if<double>(&v)) return static_cast<T>(*d);
      if (const auto* n = std::get_if<std::int64_t>(&v)) return static_cast<T>(*n);
    }
    return fallback;
  }

  // How many cameras the settings ask for (before they open).
  [[nodiscard]] int planned_cameras() const { return std::clamp(get<int>("source.spinnaker.cameras", 2), 1, kMaxSpinCameras); }

  void read_settings() {
    want_ = std::clamp(get<int>("source.spinnaker.cameras", 2), 1, kMaxSpinCameras);
    frame_rate_ = get<double>("source.spinnaker.frame_rate", 500);
    leader_ = get<std::string>("source.spinnaker.leader", "camera 0") == "camera 1" && want_ == 2 ? 1 : 0;
    for (int c = 0; c < kMaxSpinCameras; ++c) {
      const std::string p = "source.spinnaker.camera" + std::to_string(c) + ".";
      auto& s = cfg_[static_cast<std::size_t>(c)];
      s.serial = get<std::string>(p + "serial", "");
      s.roi_x = get<int>(p + "roi.x", -1);
      s.roi_y = get<int>(p + "roi.y", -1);
      s.width = get<int>(p + "roi.width", 720);
      s.height = get<int>(p + "roi.height", 450);
      s.exposure_ms = get<double>(p + "exposure", 0);
      s.gain_db = get<double>(p + "gain", 9);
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

  double exposure_us(int c) const {
    const double period_us = 1e6 / frame_rate_;
    const double want = cfg_[static_cast<std::size_t>(c)].exposure_ms * 1000.0;
    return want > 0 ? std::min(want, period_us - 100.0) : period_us - 500.0;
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
    log_info("spinnaker", "camera " + std::to_string(c) + ": " + model + ", serial " + serial + ", firmware " + firmware +
                              (count_ == 2 ? (c == leader_ ? " (leader)" : " (follower)") : ""));
    if (settings_ && cfg_[cc].serial != serial) {
      (void)settings_->set("source.spinnaker.camera" + std::to_string(c) + ".serial", serial, ChangeOrigin::Code);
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
    set_offset(c, s.roi_x, s.roi_y);
    if (settings_) {
      const std::string p = "source.spinnaker.camera" + std::to_string(c) + ".roi.";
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

    cam->GainAuto.FromString("Off");
    cam->Gain.SetValue(std::clamp(s.gain_db, cam->Gain.GetMin(), cam->Gain.GetMax()));
    cam->ExposureAuto.FromString("Off");
    try_node("AcquisitionFrameRateEnable", [&] { cam->AcquisitionFrameRateEnable.SetValue(true); });
    const double max_rate = cam->AcquisitionFrameRate.GetMax();
    if (frame_rate_ > max_rate) {
      throw std::runtime_error("camera " + std::to_string(c) + " (" + model + ") can take at most " +
                               std::to_string(static_cast<int>(max_rate)) + " frames per second at " + std::to_string(s.width) +
                               "x" + std::to_string(s.height) + " pixels, not " + std::to_string(frame_rate_));
    }
    cam->ExposureTime.SetValue(std::clamp(exposure_us(c), cam->ExposureTime.GetMin(), cam->ExposureTime.GetMax()));
    cam->AcquisitionFrameRate.SetValue(frame_rate_);
    applied_[cc] = {s.exposure_ms, s.gain_db};
    have_first_[cc] = false;
  }

  // Two cameras: the leader drives line 2 with its exposure; the follower triggers on it.
  void configure_triggers() {
    Spinnaker::CameraPtr lead = cams_[static_cast<std::size_t>(leader_)];
    Spinnaker::CameraPtr follow = cams_[static_cast<std::size_t>(1 - leader_)];

    lead->LineSelector.FromString(kTriggerLine);
    lead->LineMode.FromString("Output");
    lead->LineSource.FromString("ExposureActive");
    lead->TriggerMode.FromString("Off");  // runs on its own clock

    // The follower's own rate a little above the leader's, so it's never the one holding back;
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

    // The strobe: only the leader may pull the shared line low, so the others' outputs stay high.
    for (auto cam : {follow}) {
      try_node("strobe line", [&] {
        cam->LineSelector.FromString(kStrobeLine);
        cam->LineInverter.SetValue(false);
        cam->LineSource.FromString("UserOutput3");
        cam->UserOutputSelector.FromString("UserOutput3");
        cam->UserOutputValue.SetValue(true);
      });
    }
    for (auto cam : {lead, follow}) {
      try_node("input line 0", [&] {
        cam->LineSelector.FromString(kInputLine);
        cam->LineMode.FromString("Input");
        cam->LineInverter.SetValue(false);
      });
    }
    log_info("spinnaker", "camera " + std::to_string(leader_) + " leads, camera " + std::to_string(1 - leader_) +
                              " follows its triggers on " + kTriggerLine);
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

  // Window position, exposure and gain may change while tracking: applied here, on the camera's
  // own thread, between frames.
  void apply_live_settings(int c) {
    if (!settings_) return;
    const auto cc = static_cast<std::size_t>(c);
    const std::uint64_t v = settings_->snapshot()->version();
    if (v == seen_version_[cc]) return;
    seen_version_[cc] = v;
    const std::string p = "source.spinnaker.camera" + std::to_string(c) + ".";
    Spinnaker::CameraPtr cam = cams_[cc];
    const int x = get<int>(p + "roi.x", roi_now_[cc][0]);
    const int y = get<int>(p + "roi.y", roi_now_[cc][1]);
    if (x >= 0 && y >= 0 && (x != roi_now_[cc][0] || y != roi_now_[cc][1])) {
      try_node("move ROI", [&] { set_offset(c, x, y); });
    }
    auto& s = cfg_[cc];
    s.exposure_ms = get<double>(p + "exposure", s.exposure_ms);
    s.gain_db = get<double>(p + "gain", s.gain_db);
    if (s.exposure_ms != applied_[cc][0]) {
      try_node("exposure", [&] { cam->ExposureTime.SetValue(std::clamp(exposure_us(c), cam->ExposureTime.GetMin(), cam->ExposureTime.GetMax())); });
      applied_[cc][0] = s.exposure_ms;
    }
    if (s.gain_db != applied_[cc][1]) {
      try_node("gain", [&] { cam->Gain.SetValue(std::clamp(s.gain_db, cam->Gain.GetMin(), cam->Gain.GetMax())); });
      applied_[cc][1] = s.gain_db;
    }
  }

  void release_cameras() {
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
  std::array<std::array<double, 2>, kMaxSpinCameras> applied_{};  // exposure, gain in effect
  std::array<std::uint64_t, kMaxSpinCameras> seen_version_{};
  std::array<bool, kMaxSpinCameras> roi_chunks_{};
  std::array<bool, kMaxSpinCameras> line_chunks_{};
  std::array<bool, kMaxSpinCameras> have_first_{};
  std::array<std::uint64_t, kMaxSpinCameras> first_id_{};
  std::array<std::atomic<std::uint64_t>, kMaxSpinCameras> incomplete_{};
  std::atomic<bool> stopping_{false};
  int count_ = 0;  // cameras opened
  int want_ = 2;
  int leader_ = 0;
  double frame_rate_ = 500;
};

}  // namespace

bool spinnaker_available() { return true; }

FrameSourcePtr make_spinnaker_source() { return std::make_unique<SpinnakerSource>(); }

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
