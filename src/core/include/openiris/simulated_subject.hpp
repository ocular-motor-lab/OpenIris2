// A simulated subject (PLUGINS-SPEC 8.12): who looks where, for the sources that simulate eyes (the
// synthetic eyes, the rendered eyes, a simulated headset). A calibration's targets are shown to it as
// they are to a person; it looks at them, each eye from its own place. While there is none, the
// source has the eyes move as it does.
//
// It knows nothing of cameras or images: it answers where each eye looks at a time of the frames'
// clock, which is all a source needs to draw it. Where the sources' eyes are is the source's to say
// (`places`). Realistic eye movements (saccades and the rest: the PI's VisiomLab simulator) would
// come in here, in place of the sources' own free movement; not built.
#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <optional>

#include "openiris/eye_places.hpp"

namespace oi {

/// How long a simulated subject takes to look at a target once it shows, s.
inline constexpr double kSimulatedReactionS = 0.15;

/// A gaze offset that steps, as the simulated eyes' saccades: a new pseudo-random value in
/// (−0.4, 0.4) every 0.6 s, reached in 30 ms. `salt` chooses the sequence (one per axis).
[[nodiscard]] double saccade_offset(double t, std::uint64_t salt);

class SimulatedSubject {
 public:
  /// A target is shown: at Fick angles `at` from the point between the eyes, on a screen square to
  /// straight ahead `distance_mm` from that point (kFarAway: so far that both eyes look along that
  /// line). The subject looks at it kSimulatedReactionS after it shows, in the frames' time, and holds
  /// still on it. Returns that time, from which the target shows: the newest frame's (frame_at), ahead
  /// of the samples still on their way, which the calibration's settle counts from.
  double look_at(const Target& at, double distance_mm);
  /// The target is gone: the eyes move as the source has them move.
  void look_away();
  /// A frame at the frames' time `t` (s since the source started) has been taken. Any thread.
  void frame_at(double t);
  /// The source starts: the frames' times start again, and no target is shown.
  void restart();
  /// Where each eye looks at `t`, eyes at `places`: its own direction to the target (eye_target), with
  /// a tiny tremor so the samples at a target aren't all equal, Fick angles in the head's frame.
  /// Nothing while no target is held: none is shown, or it showed less than kSimulatedReactionS ago.
  [[nodiscard]] std::optional<std::array<Target, kEyeCount>> gaze(double t, const EyePlaces& places) const;

 private:
  mutable std::mutex mutex_;  // the target: written by the tracker, read by the cameras' threads
  bool shown_ = false;
  Target at_;
  double distance_mm_ = kFarAway;
  double since_ = 0.0;
  std::atomic<double> latest_{0.0};  // the newest frame's time
};

}  // namespace oi
