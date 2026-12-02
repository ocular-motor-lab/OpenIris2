// The luminance of the display behind a calibration's targets (the PI, 2026-11-25: "the luminance of the background should have been a setting of the
// calibration to begin with", and "maybe add an option to the calibration to vary the luminance of the background"): a setting of the calibration, so every
// display that shows targets reads it (the desktop's target window, a headset), and an option to vary it during each target's dwell so the pupil spans
// a range of sizes at every target. The pupil-size effect on gaze (Hooge et al. 2021) can only be told from the eye's offset when the pupil moves while the
// eye looks at one place; a calibration at one luminance cannot. Off by default.
#pragma once

#include <cstdint>

#include <nlohmann/json.hpp>

#include "openiris/settings.hpp"

namespace oi {

struct CalibrationBackground {
  /// Off: the background stays at `level`. Sweep: a slow sinusoid between `min` and `max` of period `period` (the paper: 8 s, black to white), from `min`,
  /// so a target's dwell starts where the last one's ended. Steps: `steps` levels from `min` to `max`, each held for `period / steps`, then again.
  enum class Variation : std::uint8_t { Off, Sweep, Steps };
  Variation variation = Variation::Off;
  double level = 0.5;  ///< Off: a fraction of the display's range, 0 black to 1 white.
  double min = 0.0, max = 1.0;
  double period = 8.0;  ///< s
  int steps = 3;

  /// Declares the calibration's settings (`calibration.background`, `…_variation`, `…_min`, `…_max`, `…_period`, `…_steps`).
  static void declare(Settings& settings);
  static CalibrationBackground from(const SettingsSnapshot& settings);

  /// The level `seconds` after a target appeared (the cycle starts again with each target).
  [[nodiscard]] double at(double seconds) const;
  /// How long a target must be collected to see the whole cycle: 0 without variation. (The pupil takes about 2 to 3 s to follow a change.)
  [[nodiscard]] double dwell_seconds() const { return variation == Variation::Off ? 0.0 : period; }
  [[nodiscard]] const char* variation_name() const;
  /// What a record keeps of it.
  [[nodiscard]] nlohmann::json to_json() const;
};

}  // namespace oi
