// The pupil's shape as a few harmonics of its radius (D534, issue #99): r(θ) = r0 + Σ (a_k cos kθ +
// b_k sin kθ), k = 2 … terms + 1, about a fitted center. Pure arithmetic on the radii the pupil step
// measured: no image is read.
#pragma once

#include <array>

#include "openiris/measures.hpp"
#include "openiris/output_types.hpp"

namespace oi {

/// Most harmonics after the center's: orders 2 to 8.
inline constexpr int kMaxShapeTerms = 7;

/// The fit. The center is fitted with the shape, so there is no order 1 (it would be a shifted circle). Order 2 is
/// the ellipse (amplitude ≈ (a−b)/2, long axis at atan2(b, a)/2), 3 the egg, and so on. Angles go from +x toward +y,
/// as the radial shape's do.
struct PupilShapeFit {
  bool fitted = false;           ///< False when too little of the edge was seen: nothing else is set.
  Point center{kNaN, kNaN};      ///< px: the curve's center, fitted with its shape.
  double radius = kNaN;          ///< r0, px.
  int terms = 0;                 ///< Harmonics stored: orders 2 to terms + 1.
  std::array<double, kMaxShapeTerms> a{};  ///< Cosine coefficients, px: order k + 2 at index k.
  std::array<double, kMaxShapeTerms> b{};  ///< Sine coefficients, px.
  double gap = kNaN;             ///< deg: the longest stretch of the edge with no ray that saw it.
  int rejected = 0;              ///< Rays the robust weights gave less than half their say.

  /// The fitted radius at angle `theta` (rad).
  [[nodiscard]] double radius_at(double theta) const;
};

/// The prior on the harmonics: each coefficient of order k ≥ 2 is a Gaussian about 0 (a round pupil) whose
/// precision, in the fit's px⁻² (per 32 angles; each ray seen counts 1, an edge good to about 1 px), is
/// `order2 · (k / 2)^exponent`. An exponent of 4 is a spread that falls as 1 / k², the amplitude a convex curve
/// allows; 2 is a spread that falls as 1 / k. Order 1, the center, and order 0, the size, have no prior. The
/// default is the spread of 1.1 px at order 2 (`pupil_shape_prior` makes it from the setting, in mm).
struct PupilShapePrior {
  double order2 = 0.8;
  double exponent = 4.0;
};

/// The prior as its setting gives it: `spread_mm`, the spread of the ellipse's amplitude (order 2) in mm at the
/// eye, in pixels by `mm_per_px` (px_at_eye) is the precision's 1 / spread²; `exponent` as it is. No scale at the
/// eye (`mm_per_px` NaN or 0): the default's 1.1 px, which is a guess about the size and says so only here.
[[nodiscard]] PupilShapePrior pupil_shape_prior(double spread_mm, double exponent, double mm_per_px);

/// Fits the shape to the radii of a radial shape around (cx, cy): `n` angles at 2π i / n, NaN where
/// the edge wasn't seen. One loss, minimized over the center, the size and the harmonics together: Huber's on
/// each seen edge point's radial residual (|p − c| − R(φ), so a few rays far from the rest, a glint's halo or a
/// lash, don't pull it), plus a penalty on orders 2 and up that grows with k⁴ (a round pupil where the data say
/// nothing, never a shape they don't ask for; the amplitudes a convex curve allows fall as 1 / k²). Gauss-Newton
/// with the weights of each step's residuals, until the parameters stop moving (a thousandth of a pixel) or 8
/// steps. `terms` is clamped to 1 … kMaxShapeTerms.
[[nodiscard]] PupilShapeFit fit_pupil_shape(double cx, double cy, const float* radii, int n, int terms, const PupilShapePrior& prior = {});

/// The rays whose edge point is on a lid, not on the pupil: those whose end (cx + r cos θ, cy + r sin θ) lies outside
/// the polygon of the eye's opening (`outline`, `count` points, closed) or within `margin` px of its boundary (the lid's
/// margin is a bright-to-dark edge as much as the pupil's: a ray stops on it as on the pupil's edge). They are set to NaN,
/// unseen, as a glint's are; returns how many were. Rays already unseen stay so.
int hide_rays_at_lids(double cx, double cy, float* radii, int n, const Point* outline, int count, double margin);

}  // namespace oi
