#include "openiris/calibration_background.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace oi {

namespace {
constexpr const char* kLevel = "calibration.background";
constexpr const char* kVariation = "calibration.background_variation";
constexpr const char* kMin = "calibration.background_min";
constexpr const char* kMax = "calibration.background_max";
constexpr const char* kPeriod = "calibration.background_period";
constexpr const char* kSteps = "calibration.background_steps";

double number(const SettingsSnapshot& s, const char* path, double fallback) {
  if (const int i = s.index_of(path); i >= 0) {
    if (const auto* d = std::get_if<double>(&s.value(i))) return *d;
  }
  return fallback;
}
}  // namespace

void CalibrationBackground::declare(Settings& s) {
  s.declare_double(kLevel, 0.5, 0.0, 1.0, "",
                   "The luminance of the display behind the calibration's targets, as a fraction of its range: 0 black, 1 white. The desktop's target window and a "
                   "headset's display show it; the pupil's size follows it (a bright background makes it small), so it is part of what the calibration was "
                   "measured under. A headset's profile sets it to what the headset is used at.");
  s.declare_choice(kVariation, "off", {"off", "sweep", "steps"},
                   "Whether the background's luminance changes during each target, so the pupil spans a range of sizes at every target (the pupil-size effect on "
                   "gaze can only be told from the eye's offset when the pupil moves while the eye looks at one place). off: it stays at the setting above. sweep: a "
                   "slow sinusoid between the minimum and the maximum, one cycle in the period. steps: a few levels from the minimum to the maximum, each held for "
                   "the period divided by their number. The target is collected for a whole cycle, so each takes at least the period.");
  s.declare_double(kMin, 0.0, 0.0, 1.0, "", "The darkest the background gets while it varies (0 black).");
  s.declare_double(kMax, 1.0, 0.0, 1.0, "", "The brightest the background gets while it varies (1 white).");
  s.declare_double(kPeriod, 8.0, 1.0, 60.0, "s",
                   "One cycle of the varying background: a sweep's period (the pupil follows a slow one; 8 s in the literature), or all the steps' together. A target "
                   "is collected for at least this long.");
  s.declare_int(kSteps, 3, 2, 8, "", "How many levels the background steps through in a cycle, from the minimum to the maximum.");
}

CalibrationBackground CalibrationBackground::from(const SettingsSnapshot& s) {
  CalibrationBackground b;
  b.level = std::clamp(number(s, kLevel, b.level), 0.0, 1.0);
  b.min = std::clamp(number(s, kMin, b.min), 0.0, 1.0);
  b.max = std::clamp(number(s, kMax, b.max), 0.0, 1.0);
  if (b.max < b.min) std::swap(b.min, b.max);
  b.period = std::max(1.0, number(s, kPeriod, b.period));
  if (const int i = s.index_of(kSteps); i >= 0) {
    if (const auto* n = std::get_if<std::int64_t>(&s.value(i))) b.steps = static_cast<int>(std::clamp<std::int64_t>(*n, 2, 8));
  }
  if (const int i = s.index_of(kVariation); i >= 0) {
    if (const auto* v = std::get_if<std::string>(&s.value(i))) {
      b.variation = *v == "sweep" ? Variation::Sweep : *v == "steps" ? Variation::Steps : Variation::Off;
    }
  }
  return b;
}

double CalibrationBackground::at(double seconds) const {
  if (variation == Variation::Off || !(seconds >= 0.0)) return level;
  if (variation == Variation::Sweep) {
    return min + (max - min) * 0.5 * (1.0 - std::cos(2.0 * std::numbers::pi * seconds / period));
  }
  const double hold = period / steps;
  const int i = std::min(steps - 1, static_cast<int>(std::fmod(seconds, period) / hold));
  return min + (max - min) * static_cast<double>(i) / static_cast<double>(steps - 1);
}

const char* CalibrationBackground::variation_name() const {
  return variation == Variation::Sweep ? "sweep" : variation == Variation::Steps ? "steps" : "off";
}

nlohmann::json CalibrationBackground::to_json() const {
  nlohmann::json j = {{"variation", variation_name()}, {"level", level}};
  if (variation != Variation::Off) {
    j["min"] = min;
    j["max"] = max;
    j["period_s"] = period;
    if (variation == Variation::Steps) j["steps"] = steps;
  }
  return j;
}

}  // namespace oi
