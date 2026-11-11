// The real headset, through Varjo's Native SDK (varjo_headset.cpp, built only where the SDK is;
// varjo_headset_none.cpp otherwise). Used by the source (varjo_source.cpp).
#pragma once

#include <memory>

#include "openiris/frame.hpp"

namespace oi::varjo {

class FrameRecord;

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
};

/// Opens a session with Varjo Base and finds the eye camera stream; throws with a clear message if
/// it can't (no SDK in this build, Varjo Base not running, no eye camera stream). `swap_eyes`:
/// camera 0 is Varjo's second channel. `gaze`: also read Varjo's own gaze. `record`: where each
/// frame's pose and the gaze samples go (the source's; it outlives the headset).
std::unique_ptr<Headset> open_headset(bool swap_eyes, bool gaze, FrameRecord& record);

}  // namespace oi::varjo
