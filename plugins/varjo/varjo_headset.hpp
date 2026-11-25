// The real headset, through Varjo's Native SDK (varjo_headset.cpp, built only where the SDK is;
// varjo_headset_none.cpp otherwise). Used by the source (varjo_source.cpp).
#pragma once

#include <memory>

#include "openiris/eye_places.hpp"
#include "openiris/frame.hpp"
#include "openiris/source.hpp"

namespace oi::varjo {

class FrameRecord;

/// A calibration target as the headset draws it (VARJO-SPEC 11), as the engine gives it
/// (FrameSource::show_target): the Fick angles of the line to it from the point between the eyes
/// (h right, v up), on a plane square to straight ahead `distance_mm` away (kFarAway: a direction),
/// seen by `eyes`. While one is visible the headset shows a black field with it over everything;
/// none: the application shows again.
struct ShownTarget {
  bool visible = false;
  double h_deg = 0;
  double v_deg = 0;
  double distance_mm = kFarAway;
  TargetEyes eyes = TargetEyes::Both;
};

/// The eye camera stream as the headset gives it.
struct StreamInfo {
  int width = 0;
  int height = 0;
  double frame_rate = 0;
};

class Headset {
 public:
  virtual ~Headset() = default;
  [[nodiscard]] virtual StreamInfo stream() const = 0;
  /// Starts the eye camera stream (and Varjo's gaze, if asked for). Each frame's pose and the gaze
  /// samples go into the source's record (open_headset's) before the frames are delivered.
  virtual void start() = 0;
  /// Stops the stream; blocked grab() calls return false.
  virtual void stop() = 0;
  /// The next image of a camera (0: the left eye, 1: the right), waiting for it. False once stopped.
  virtual bool grab(int camera, Frame& frame) = 0;
  /// Shows a calibration target in the headset, or hides it (VARJO-SPEC 11). Drawn while the stream
  /// runs; a headset that can't draw ignores it.
  virtual void show_target(const ShownTarget& /*target*/) {}
  /// The luminance behind the targets (a fraction of the display's range, 0 black to 1 white: the calibration's background); a headset that can't draw ignores it.
  virtual void show_background(double /*level*/) {}
  /// Whether the target last shown is on the headset yet (FrameSource::target_shown).
  [[nodiscard]] virtual bool target_shown() const { return true; }
};

/// Opens a session with Varjo Base and finds the eye camera stream; throws with a clear message if
/// it can't (no SDK in this build, Varjo Base not running, no eye camera stream). `swap_eyes`:
/// camera 0 is Varjo's second channel. `gaze`: also read Varjo's own gaze. `record`: where each
/// frame's pose and the gaze samples go (the source's; it outlives the headset).
std::unique_ptr<Headset> open_headset(bool swap_eyes, bool gaze, FrameRecord& record);

}  // namespace oi::varjo
