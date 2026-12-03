// The grid of targets a calibration shows (D538), as a standard: the same five settings under every calibration component's prefix,
// each with the component's own limits (the counts it can fit on, the defaults), and a sixth, `repeats`, that is not part of the
// standard (it was added after it was promised: it starts as changing, D546).
#pragma once

#include <string>
#include <vector>

#include "openiris/settings.hpp"

namespace oi {

/// The most passes of the grid a run can show: a limit of the setting, so a mistyped number does not run for an hour.
inline constexpr int kMaxGridRepeats = 10;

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
  Param<int> repeats;  ///< How many times the whole grid is shown, in the same order (1: one pass, the error estimated by leaving one target out).
  std::string targets_path, amplitude_path, aspect_path, repeats_path;
};

/// Declares `<prefix>targets`, `amplitude`, `aspect`, `settle` and `collect` (`prefix` ends with a dot), each marked with its standard
/// (ParamDesc::standard "calibration.targets", ...), so they are stable; and `repeats`, which is no standard's and so changing.
TargetGridSettings declare_target_grid(Settings& settings, const std::string& prefix, const TargetGridLimits& limits);

}  // namespace oi
