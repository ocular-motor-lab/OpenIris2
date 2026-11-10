// The regression behind gaze.pupil, gaze.dpi and gaze.embedding (PLUGINS-SPEC 8.6; their base is
// gaze_regression.hpp): measured numbers in, gaze angles out.
// Ridge regression per output coordinate on standardized inputs, with an unpenalized intercept;
// linear and second order (squares and cross products) both tried, and the order and penalty kept
// are those that best predict groups of rows left out of the fit (a target, or a stretch of moving
// frames). Pure arithmetic, no tracker types: tested on its own.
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

struct RegressionOptions {
  std::vector<int> orders{1, 2};  ///< Tried; 2 only with at most max_second_order_inputs inputs.
  /// Penalties tried (on standardized inputs); one value fixes it.
  std::vector<double> lambdas{1e-4, 3e-4, 1e-3, 3e-3, 1e-2, 3e-2, 0.1, 0.3, 1, 3, 10, 30, 100};
  bool intercept = true;    ///< Fit an unpenalized constant.
  bool standardize = true;  ///< Scale each input to mean 0, SD 1 first (so λ means the same whatever the units).
  double weight_eps = 0.0;  ///< Added to every weight (SaccadeJS: 1e-7, so a weight of 0 counts a little).
  int max_second_order_inputs = 12;  ///< Beyond this, second order has too many terms for a calibration.
};

/// A fitted map. predict() allocates nothing once `work` has the size of features().
struct RegressionFit {
  bool ok = false;
  std::string why;  ///< When not ok.
  int inputs = 0;
  int order = 1;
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

/// Fits rows, choosing the order and λ among `options` by the left-out error (leave one group out),
/// preferring the simpler model when within 2 %. Needs at least 2 rows; NaN inputs aren't allowed.
RegressionFit fit_regression(const std::vector<RegressionRow>& rows, const RegressionOptions& options);

/// How many expanded features `inputs` numbers give at `order` (1: n; 2: n + n(n+1)/2).
int regression_features(int inputs, int order);

}  // namespace oi
