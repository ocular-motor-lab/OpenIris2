// The regression behind oi.gaze.regression and webcam.gaze.embedding (PLUGINS-SPEC 8.6; their base is
// gaze_regression.hpp): measured numbers in, gaze angles out.
// Ridge regression per output coordinate on standardized inputs, with an unpenalized intercept.
// Linear by default; quadratic, cubic and interaction terms are options (PLUGINS-SPEC 8.10, decision
// 8). The penalty kept is the one that best predicts groups of rows left out of the fit (a target).
// Shifts of the inputs that shouldn't change gaze can be given as a rule: a penalty on how much the
// fitted gaze changes under them (decision 12). Pure arithmetic, no tracker types: tested on its own.
#pragma once

#include <string>
#include <vector>

namespace oi {

/// One example: the inputs' numbers, its weight, where the subject looked, and its group (rows of
/// one target share a group; the left-out error leaves out whole groups).
struct RegressionRow {
  std::vector<double> x;
  double w = 1.0;
  double h = 0.0;  ///< deg (or any unit: the fit works in the targets' units)
  double v = 0.0;
  int group = 0;
};

/// The terms a fit has besides the linear ones (PLUGINS-SPEC 8.10, decision 8): none by default.
struct RegressionTerms {
  bool quadratic = false;     ///< Each input squared.
  bool cubic = false;         ///< Each input cubed.
  bool interactions = false;  ///< Each pair of inputs multiplied.
  bool operator==(const RegressionTerms&) const = default;
  [[nodiscard]] bool linear() const { return !quadratic && !cubic && !interactions; }
};

struct RegressionOptions {
  RegressionTerms terms;  ///< Linear only unless asked.
  /// Penalties tried (on standardized inputs); one value fixes it.
  std::vector<double> lambdas{1e-4, 3e-4, 1e-3, 3e-3, 1e-2, 3e-2, 0.1, 0.3, 1, 3, 10, 30, 100};
  bool intercept = true;    ///< Fit an unpenalized constant.
  bool standardize = true;  ///< Scale each input to mean 0, SD 1 first (so λ means the same whatever the units).
  double weight_eps = 0.0;  ///< Added to every weight (SaccadeJS: 1e-7, so a weight of 0 counts a little).
  int max_terms_inputs = 12;  ///< With more inputs, only linear terms: the others would be too many.
  /// Changes of the inputs that shouldn't change gaze (PLUGINS-SPEC 8.10, decision 12), each in the
  /// inputs' own units: for every row and every shift, the row's weight times the squared change of
  /// the fitted gaze is added to the fit as a penalty. Empty: no such rule.
  std::vector<std::vector<double>> invariant_shifts;
  /// The left-out error frame by frame: the RMS, over every left-out row, of |prediction - its own
  /// target| (weighted). For targets that change within a group: another tracker's gaze teaching
  /// the fit, the groups stretches of a recording (OMLAB-SPEC 5.1). Otherwise each group's mean
  /// prediction against its target.
  bool loo_by_row = false;
};

/// A fitted map. predict() allocates nothing once `work` has the size of features().
struct RegressionFit {
  bool ok = false;
  std::string why;  ///< When not ok.
  int inputs = 0;
  RegressionTerms terms;  ///< Those fitted (linear only when there were too many inputs for more).
  double lambda = 0;
  bool intercept = true;
  std::vector<double> mean, scale;  ///< Per input (0 and 1 when not standardized).
  std::vector<double> coef_h, coef_v;  ///< Per expanded feature.
  double b_h = 0, b_v = 0;             ///< Intercepts.
  double loo_error = 0;   ///< RMS over left-out groups of |mean prediction - target|; NaN with < 3 groups.
  double rms_error = 0;   ///< Weighted RMS over the rows fitted.
  int rows = 0, groups = 0;

  [[nodiscard]] int features() const { return static_cast<int>(coef_h.size()); }
  /// h, v for one row of inputs; `work` holds the expanded features (size features()).
  void predict(const double* x, double& h, double& v, std::vector<double>& work) const;
};

/// Fits rows with `options`' terms, choosing λ among its penalties by the left-out error (leave one
/// group out). Needs at least 2 rows; NaN inputs aren't allowed.
RegressionFit fit_regression(const std::vector<RegressionRow>& rows, const RegressionOptions& options);

/// How many expanded features `inputs` numbers give with these terms: n, plus n squares, n cubes
/// and n(n − 1)/2 products.
int regression_features(int inputs, const RegressionTerms& terms);

/// The terms in words: "linear", "linear, quadratic and interactions"…
std::string regression_terms_text(const RegressionTerms& terms);

}  // namespace oi
