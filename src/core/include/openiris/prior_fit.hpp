// A fit with priors (PLUGINS-SPEC 8.5.3): the values most probable given the data and what's known
// beforehand about each parameter (maximum a posteriori). Each parameter has a prior, a mean and a
// width: width 0 holds it where it starts, an infinite width leaves it to the data alone, and in
// between the data move it as far as they're sure of. The prior holds like a normal one near its
// mean and gives way to clear data far from it, with Student's t's tail (4 degrees of freedom; the
// PI: "go with the typed in value unless there is clear data contradicting"). After the fit, each parameter says
// how far it's known (its spread) and how much of that the data gave: what a calibration reports as
// fitted.
#pragma once

#include <cstddef>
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
/// `covariance`, if given: the posterior's covariance of all the parameters (n × n, row-major; held ones' rows are 0),
/// (JᵀJ)⁻¹ with the priors' rows in J, so the spread of anything made of them follows (`spread_of`).
bool fit_with_priors(std::vector<PriorParameter>& params, const Residuals& residuals, int max_iterations = 100,
                     std::vector<double>* covariance = nullptr);

/// A run of the data's residuals that belong together (one observation's two coordinates), which can be left out as a whole.
struct ResidualGroup {
  std::size_t size = 2;  ///< How many residuals it has.
  /// Groups of one set are compared with each other (the pupils of one eye, its glints); -1: never left out.
  int set = -1;
};

/// The data's residuals again, in groups, in order: where `skip[g]` is set, group g's are 0 (its size kept), so the fit has the
/// same rows whichever groups are in.
using GroupedResiduals =
    std::function<bool(const std::vector<double>& values, const std::vector<char>& skip, std::vector<double>& residuals)>;

/// When a group is an outlier (the data's own, a glint that isn't the cornea's, a pupil on the wrong blob): it is far from the model
/// (`limit`, in units of its residuals' spread: the group's length) **and** far from the other groups of its set (`factor` times
/// their median length, so a model that misses every group by the same is not taken for outliers).
struct ClipOptions {
  double limit = 5.0;
  double factor = 3.0;
  std::size_t smallest_set = 6;  ///< Fewer groups in a set than this and none is left out: nothing to tell an outlier from.
  double largest_share = 0.25;   ///< Of a set, at most this share is left out.
};

/// A group the fit left out: which, how far it was (the group's length in units of its spread) and the median of its set.
struct ClippedGroup {
  std::size_t group = 0;
  double length = 0.0, median = 0.0;
};

/// `fit_with_priors`, then while a group of the data is an outlier (`ClipOptions`): the worst one is left out and the fit made
/// again from where it ended. `dropped` lists them in the order they went; the fit and its covariance are the last one's. False when
/// the first fit can't be made.
bool fit_with_clipping(std::vector<PriorParameter>& params, const std::vector<ResidualGroup>& groups, const GroupedResiduals& residuals,
                       std::vector<ClippedGroup>& dropped, const ClipOptions& options = {}, int max_iterations = 100,
                       std::vector<double>* covariance = nullptr);

/// The posterior's standard deviation of a quantity of the parameters, from its gradient with respect to each
/// (the delta method) and the covariance `fit_with_priors` gave.
[[nodiscard]] double spread_of(const std::vector<double>& covariance, const std::vector<double>& gradient);

/// Where `name` is among `params`; −1 when it isn't.
[[nodiscard]] int parameter_index(const std::vector<PriorParameter>& params, const std::string& name);

}  // namespace oi
