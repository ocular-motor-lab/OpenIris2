// For tests on the rendered eyes. They're ray-traced, a frame's cost its pixels, and such a test runs
// alone (tests/CMakeLists.txt): tracked as fast as possible, in the frames' own time (a calibration's
// targets and the rendered subject both count it), it takes as long as its frames take to render,
// not as long as they last. And where the eyes move in the image (a head that moves, goggles that
// slip), a window on the sensor about each eye rather than the whole sensor.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>

#include "openiris/clock.hpp"
#include "openiris/rendered_eye.hpp"
#include "openiris/tracker.hpp"

namespace oi::test {

/// The latest sample's time, its frames' own (since the source started); NaN before one.
inline double frame_time(Tracker& t) {
  const auto s = t.latest_sample();
  return s ? s->info.hw_timestamp : kNaN;
}

/// Waits until the frames' time has gone `seconds` past what it is now (a step's window, a
/// subject's movement), however fast they're processed. False when the frames stop for 30 s.
inline bool wait_frame_time(Tracker& t, double seconds) {
  double from = frame_time(t);
  double seen = from, grew = now();
  while (!(std::isfinite(from) && seen >= from + seconds)) {
    if (now() - grew > 30.0) return false;
    sleep_until(now() + 0.002);
    const double f = frame_time(t);
    if (!std::isfinite(f)) continue;
    if (!std::isfinite(from)) from = f;
    if (!std::isfinite(seen) || f > seen) {
      seen = f;
      grew = now();
    }
  }
  return true;
}

/// Camera `camera`'s window on the sensor, 400 × 320 px (the realistic profiles' is 320 × 240),
/// about where it shows its eye looking straight ahead with `p` (its setup; on the sensor itself, whatever the picture's flip): room for the eye
/// looking ±12° (about 50 px) and the head moving 2 mm against the camera (about 45 px on the
/// goggles). False when a setting is refused.
inline bool window_about_eye(Tracker& t, const RenderedEyeParams& p, int camera) {
  const auto eyes = rendered_eyes_of(p, camera);
  if (eyes.empty()) return false;
  const Eye eye = eyes.front().eye;
  const RenderedEyeTruth straight = rendered_eye_truth(p, camera, eye, rendered_eye_looking(eye, 0, 0, 0, p));
  if (!std::isfinite(straight.pupil_x) || !std::isfinite(straight.pupil_y)) return false;
  constexpr int kWidth = 400, kHeight = 320;
  // The window is in the sensor's axes, the truth in the picture as the pipeline sees it: a camera behind a mirror has it flipped.
  const double pupil_x = t.camera_mirror(camera) ? p.width - 1 - straight.pupil_x : straight.pupil_x;
  const std::string roi = "source.rendered.camera" + std::to_string(camera) + ".roi.";
  const auto x = static_cast<std::int64_t>(std::clamp(static_cast<int>(std::lround(pupil_x)) - kWidth / 2, 0, p.width - kWidth));
  const auto y = static_cast<std::int64_t>(std::clamp(static_cast<int>(std::lround(straight.pupil_y)) - kHeight / 2, 0, p.height - kHeight));
  auto& s = t.settings();
  return s.set(roi + "x", x).empty() && s.set(roi + "y", y).empty() && s.set(roi + "width", std::int64_t{kWidth}).empty() &&
         s.set(roi + "height", std::int64_t{kHeight}).empty();
}

}  // namespace oi::test
