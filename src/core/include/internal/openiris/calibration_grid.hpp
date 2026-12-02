// The grid of targets a calibration shows (D538), as a standard: the same five settings under every calibration component's prefix,
// each with the component's own limits (the counts it can fit on, the defaults).
#pragma once

#include <string>
#include <vector>

#include "openiris/settings.hpp"

namespace oi {

/// What a calibration component says of its grid: the target counts it can fit on (of calibration_target_counts()), its defaults,
/// and a note for what else its counts need.
struct TargetGridLimits {
  std::vector<std::string> counts;  ///< Empty: every count.
  std::string count = "9";          ///< The default count: one of `counts`.
  double amplitude = 10;            ///< deg
  double settle = 0.6;              ///< s
  double collect = 0.8;             ///< s
  std::string counts_note;          ///< Added to the count's help ("Fewer can't fit the map.").
};

/// The declared grid: its settings and their paths (the procedure names three of them, so an interface can edit them in place).
struct TargetGridSettings {
  Param<std::string> targets, aspect;
  Param<double> amplitude, settle, collect;
  std::string targets_path, amplitude_path, aspect_path;
};

/// Declares `<prefix>targets`, `amplitude`, `aspect`, `settle` and `collect` (`prefix` ends with a dot), each marked with its standard
/// (ParamDesc::standard "calibration.targets", ...), so they are stable.
TargetGridSettings declare_target_grid(Settings& settings, const std::string& prefix, const TargetGridLimits& limits);

}  // namespace oi
