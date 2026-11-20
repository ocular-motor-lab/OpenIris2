// A fit with priors (PLUGINS-SPEC 8.5.3): the values most probable given the data and what's known
// beforehand about each parameter (maximum a posteriori). Each parameter has a prior, a mean and a
// width: width 0 holds it where it starts, an infinite width leaves it to the data alone, and in
// between the data move it as far as they're sure of. The prior holds like a normal one near its
// mean and gives way to clear data far from it, with Student's t's tail (4 degrees of freedom; the
// PI: "go with the typed in value unless there is clear data contradicting"). After the fit, each parameter says
// how far it's known (its spread) and how much of that the data gave: what a calibration reports as
// fitted.
#pragma once

#include <functional>
#include <limits>
#include <string>
#include <vector>

namespace oi {

struct PriorParameter {
  std::string name;
  double value = 0.0;  ///< Where it starts; after the fit, where it ended.
  double mean = 0.0;   ///< The prior's.
  /// The prior's spread: 0 holds the parameter where it starts; infinity, no prior.
  double width = std::numeric_limits<double>::infinity();
  double step = 1e-3;  ///< For the derivatives, in its own units.
  double lo = -std::numeric_limits<double>::infinity(), hi = std::numeric_limits<double>::infinity();  ///< Bounds.
  // After the fit:
  double spread = 0.0;  ///< How far it's known (the posterior's standard deviation); 0 held.
  /// How much of what's known of it the data gave, 0 to 1: 1 − (spread / width)²; 1 without a prior,
  /// 0 held.
  double from_data = 0.0;
  [[nodiscard]] bool held() const { return !(width > 0); }
};

/// The data's residuals at `values` (the parameters' in order), each in units of its own spread.
/// False when they can't be worked out there (the fit steps back).
using Residuals = std::function<bool(const std::vector<double>& values, std::vector<double>& residuals)>;

/// Levenberg-Marquardt on the data's residuals and the parameters' priors. False when the data
/// can't be worked out where the parameters start.
bool fit_with_priors(std::vector<PriorParameter>& params, const Residuals& residuals, int max_iterations = 100);

/// Where `name` is among `params`; −1 when it isn't.
[[nodiscard]] int parameter_index(const std::vector<PriorParameter>& params, const std::string& name);

}  // namespace oi
