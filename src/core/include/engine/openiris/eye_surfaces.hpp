// The geometry of a rendered eye (docs/spec/RENDERED-EYE-SPEC.md 2, docs/spec/SPECIES-SPEC.md 2): the surfaces the ray tracer draws, in the
// optical frame (x along the optic axis, the origin the eye's rest center B), in millimeters. The defaults are Le Grand's eye as the renderer has
// always drawn it; `from_population` draws any eye population's globe (the cornea, the limbus, the sclera, the entrance pupil, the iris's plane)
// with the same code, and its lens (the surfaces P3 and P4 reflect from, and the two indices) from its `optics`. What an entry does not say (the
// posterior cornea, the lids, the lashes, the face) is Le Grand's, scaled with the eye by `s`, so a species' eye is the same eye drawn smaller or
// larger, not a different one (SPECIES-SPEC 3).
#pragma once

#include <cmath>

#include "openiris/eye_population.hpp"

namespace oi {

/// A surface of revolution about the optic axis (x) that is a conic, as lens design writes it: with `rho` the distance from the axis and `w = vertex - x` the
/// distance behind the vertex (toward the eye's center), `rho² + (1 + q) w² - 2 R w = 0`. `radius` R is the radius at the vertex, positive when the surface
/// bulges toward +x (a cornea: its center is R behind the vertex) and negative when it bulges toward -x (the lens's back); `q` is the conic constant: 0 a
/// sphere, between -1 and 0 a prolate ellipsoid (it flattens away from its vertex, as the cornea does), -1 a paraboloid, below -1 a hyperboloid.
struct Conic {
  double vertex = 0, radius = 1, q = 0;
  /// The x component of the (unnormalized) outward normal at axial position x; its other components are the point's y and z.
  [[nodiscard]] double slope(double x) const { return radius - (1.0 + q) * (vertex - x); }
};

/// The conic constants of the human eye (Navarro's schematic eye, which the eye model has: the cornea's front surface a prolate ellipsoid, the lens's two
/// surfaces hyperboloid and paraboloid). Constants of the model like its refractive indices, not fitted numbers: the head-free difference P4 - P1 cannot
/// tell the cornea's asphericity from the lens's, so none of them is fitted (D619). Every eye the model draws, predicts or fits has them (what a species'
/// cornea and lens are is not known here): they are `EyeSurfaces`' defaults, and an eye of spheres, as Le Grand drew it, sets them to 0.
inline constexpr double kCorneaAsphericity = -0.26, kLensFrontAsphericity = -3.13, kLensBackAsphericity = -1.0;

/// The lens as the surfaces' tracing needs it (the same numbers the population's `optics` gives, as a lens and not as fractions of a scale): the front
/// surface lies on the iris's plane, the back vertex `thickness_mm` behind it, the radii positive (the back surface's center on the cornea's side of its
/// vertex), and the two indices. The surfaces need not close into a lens: rays through the pupil only need both radii above the largest pupil's.
struct EyeLens {
  double thickness_mm = 3.6, front_radius_mm = 10.2, back_radius_mm = 6.0;
  double index = 1.42;         ///< The uniform lens's, the one that gives it the real power: the refraction.
  double cortex_index = 1.386;  ///< At the surfaces, where P3 and P4 reflect: lower than the lens's.
  /// A population's lens.
  [[nodiscard]] static EyeLens of(const EyePopulation& population);
};

struct EyeSurfaces {
  double r1 = 7.8, c1 = 5.7;     ///< Anterior cornea: its radius and its center's distance from B.
  double r2 = 6.5, c2 = 6.45;    ///< Posterior cornea.
  double iris_x = 9.9;           ///< The iris and pupil plane, at the anterior lens's vertex.
  double r3 = 10.2, c3 = -0.3;   ///< Anterior lens.
  double r4 = 6.0, c4 = 11.9;    ///< Posterior lens (concave toward the cornea: its back cap).
  double n_lens = 1.42;          ///< The lens's index for refraction (the uniform lens's: the one that gives it the real power).
  double n_cortex = 1.386;       ///< The lens's index at its surfaces, where P3 and P4 reflect (Gullstrand's exact eye's cortex): lower than n_lens.
  double limbus_r = 5.85;        ///< The cornea's edge: half the iris's width, white to white.
  double limbus_x = 5.7 + std::sqrt(7.8 * 7.8 - 5.85 * 5.85);  ///< The limbus's plane, where the cornea's sphere is limbus_r wide.
  double sclera_r = std::sqrt(limbus_x * limbus_x + limbus_r * limbus_r);  ///< The globe: the sphere about B through the limbus (R).
  double iris_r = 5.5;           ///< The iris's root, where its plane meets the posterior cornea.
  double entrance_pupil_x = 10.4;  ///< The entrance pupil, where a camera facing the eye aims.
  double lid_r = 13.8;           ///< The eyelids' sphere, head-fixed, just outside the corneal apex.
  double face_x = 6.0;           ///< The face around the eye, a plane.
  double orbit_h = 0.0, orbit_v = 0.0;  ///< The direction the orbit opens in the head (deg from straight ahead: temporal, up): the lids and the face are in its frame.
  double s = 1.0;                ///< What is not the species' is drawn at this scale: the globe's radius over Le Grand's (lids, lashes, face, lens).
  double q1 = kCorneaAsphericity, q3 = kLensFrontAsphericity, q4 = kLensBackAsphericity;  ///< The conic constants of the anterior cornea and the lens's two surfaces (0: a sphere, as Le Grand drew them; the posterior cornea is a sphere).

  /// The four surfaces the rays meet, as conics: the vertex of each and its radius there (the spheres' radii above, the lens's back with its sign: it bulges toward -x).
  [[nodiscard]] Conic anterior() const { return {.vertex = c1 + r1, .radius = r1, .q = q1}; }
  [[nodiscard]] Conic posterior() const { return {.vertex = c2 + r2, .radius = r2, .q = 0.0}; }
  [[nodiscard]] Conic lens_front() const { return {.vertex = c3 + r3, .radius = r3, .q = q3}; }
  [[nodiscard]] Conic lens_back() const { return {.vertex = c4 - r4, .radius = -r4, .q = q4}; }

  /// The globe an eye population describes (PLUGINS-SPEC 8.5.4, version 2): the cornea's center and radius, the limbus's width, the pupil's offset
  /// behind the limbus's plane and the iris's plane at `optics.lens_depth`, the lens from `optics` (its radii and thickness, its two indices);
  /// everything else Le Grand's, scaled by `s` = the globe's radius over Le Grand's. The `le-grand` population gives the defaults back within a
  /// few hundredths of a millimeter.
  [[nodiscard]] static EyeSurfaces from_population(const EyePopulation& population);

  /// The globe an eye model has: the cornea's center and radius and the pupil's distance (the entrance pupil, `shape`) with the iris `iris_mm` wide, and a
  /// `lens`. The iris's plane, which is also the lens's front, is where the cornea shows the entrance pupil (`real_pupil_distance_mm`: the cornea's
  /// refraction of the iris, so the shape's one number for the pupil is the iris's depth too); the globe's sphere is the one through the limbus's ring; the
  /// rest as `from_population` has it (Le Grand's, scaled with the globe). False when there is no such eye: the iris wider than the cornea's sphere, a lens
  /// with no thickness, radius or index above one.
  [[nodiscard]] static bool from_eye(const EyeShape& shape, double iris_mm, const EyeLens& lens, EyeSurfaces& out);
};

}  // namespace oi
