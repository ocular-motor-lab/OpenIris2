// Frame sources (spec 12.1, 12.2): cameras, videos, recordings, synthetic eyes.
//
// The engine runs one thread per camera, each calling grab() in a loop. A source paces itself:
// grab() blocks until the camera's next frame is due (real time), or returns at once when the
// engine processes as fast as it can (offline). Seekable sources (videos, recordings) can also
// pause and seek; while paused they keep delivering the current frame, so changing a setting
// re-processes it (spec 16).
#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "openiris/frame.hpp"
#include "openiris/frameset.hpp"

namespace oi {

class Settings;

struct CameraInfo {
  std::string name;
  FrameRole role = FrameRole::Eye;
  int width = 0;
  int height = 0;
  double frame_rate = 0.0;
};

/// The fixed list of capabilities (spec 12.2).
struct Capabilities {
  bool seekable = false;
  bool movable_roi = false;
  bool exposure_control = false;
  bool hardware_timestamps = false;
  bool illuminator_geometry = false;
  bool provides_measures = false;
};

/// How a source paces frames.
enum class Pacing : std::uint8_t {
  RealTime,  ///< Frames come at the camera's rate; if processing falls behind, the live path skips.
  AsFastAsPossible,  ///< Offline: every frame is processed, as fast as the machine allows.
};

class FrameSource {
 public:
  virtual ~FrameSource() = default;

  [[nodiscard]] virtual std::string name() const = 0;
  [[nodiscard]] virtual std::vector<CameraInfo> cameras() const = 0;
  [[nodiscard]] virtual Capabilities capabilities() const { return {}; }
  /// Which camera and region shows each eye.
  [[nodiscard]] virtual std::array<EyeRegion, kEyeCount> eye_mapping() const = 0;

  /// Declares the source's own settings (under "source.<name>.").
  virtual void declare_settings(Settings& settings) {}

  /// Takes the hardware (opens the camera). Called by the engine when tracking starts, before it
  /// asks for the frame sizes, and never before: choosing a source (a profile, the source list)
  /// must not touch the device (UI-SPEC 4). Throws with a clear message if the device can't be
  /// opened. close() gives it back when tracking stops. Sources without hardware need neither.
  virtual void open() {}
  virtual void close() {}
  virtual void start(Pacing pacing) { pacing_ = pacing; }
  /// Makes blocked grab() calls return false soon.
  virtual void stop() {}

  /// Fills `frame` with the next image of `camera`: pixels (resize() first) and info. Blocks until
  /// it's due. Returns false when stopped or when a non-looping source ends.
  virtual bool grab(int camera, Frame& frame) = 0;

  // Seekable sources only (capabilities().seekable).
  [[nodiscard]] virtual std::int64_t frame_count() const { return 0; }
  [[nodiscard]] virtual std::int64_t position() const { return 0; }
  virtual void seek(std::int64_t position) {}
  virtual void set_paused(bool paused) {}
  [[nodiscard]] virtual bool paused() const { return false; }
  virtual void set_looping(bool looping) {}

  /// Optional (cameras with a movable ROI): one frame of the whole sensor, taken now, without
  /// changing the ROI the camera streams. Used to center the ROI on the eye (UI-SPEC 5.2). A real
  /// camera may reconfigure briefly to take it. Returns false if the source can't.
  virtual bool grab_full_frame(int camera, Frame& frame) { return false; }

  /// A calibration target is shown (or hidden), in degrees from straight ahead (h right, v up).
  /// Real sources ignore it; a simulated subject (synthetic eyes) looks at it.
  virtual void show_target(bool visible, double h_deg, double v_deg) {}

 protected:
  Pacing pacing_ = Pacing::RealTime;
};

using FrameSourcePtr = std::unique_ptr<FrameSource>;

}  // namespace oi
