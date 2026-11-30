// The milestone 1 pupil algorithms, exposed for tests and reuse by other stages.
#pragma once

#include "openiris/measures.hpp"
#include "openiris/pipeline.hpp"
#include "openiris/pupil_shape.hpp"

namespace oi {

struct PupilParams {
  double threshold = 60;  ///< Gray level; darker is pupil.
  double min_radius = 4;  ///< px: the smallest pupil accepted
  double max_radius = 80; ///< px: how far the rays look (the pupil step: the iris's radius, iris_radius_px)
  int angles = 32;        ///< Radial shape angles.
  int harmonics = 3;      ///< Harmonics of the fitted shape after the center's: orders 2 to harmonics + 1 (pupil_shape.hpp).
  bool use_lids = false;  ///< Read the eyelids' outline: rays that stop on a lid are unseen for the shape.
  double lid_margin = 2.0;  ///< px: a ray's end this near the lid's margin is on the lid.
  PupilShapePrior shape_prior;  ///< Their prior: the weight at order 2 (px⁻²) and how it grows with the order.
  double glint_level = 230;
  int coarse_step = 4;    ///< Grid step of the approximate search.
  /// Smoothing before the threshold: a binomial kernel's radius, px (smoothing.hpp); 0: none. The
  /// threshold reads the smoothed image, glints are found on the image as it is.
  int blur = 0;
  /// How readily an edge point is kept (pipeline.pupil.edge_tolerance): the multiple of the usual
  /// tolerances within which it counts as the edge, not as something over the pupil, and the
  /// divisor of how near a glint it's taken for its halo (refine_pupil).
  double edge_tolerance = 1.0;
  /// The smallest area accepted, px²: a circle of min_radius.
  [[nodiscard]] double min_area() const { return kPi * min_radius * min_radius; }
};

struct PupilHandles {
  // Subject parameters, one value per eye (UI-SPEC 5.3).
  EyeParam<double> threshold;
  EyeParam<double> min_radius;  ///< mm at the eye
  EyeParam<int> blur;
  EyeParam<double> edge_tolerance;
  Param<int> angles;
  Param<int> harmonics;
  Param<bool> use_lids;
  Param<double> lid_margin;  ///< mm at the eye
  Param<double> harmonics_spread;  ///< mm at the eye
  Param<double> harmonics_decay;
  Param<double> glint_level;
  /// The settings as the algorithms take them: `min_radius`, `lid_margin` and `harmonics_spread` are in mm at the eye, in pixels by `mm_per_px`
  /// (eye_scale: NaN, no scale: 1 px, the least it ever was; 2 px; the spread's 1.1 px).
  [[nodiscard]] PupilParams read(const SettingsSnapshot& s, Eye eye, double mm_per_px) const;
};

/// Settings several stages share, declared the same way by each (the first declaration wins): the
/// pupil threshold (pipeline.pupil.threshold) and the glint threshold (pipeline.glints.threshold),
/// per eye.
EyeParam<double> declare_pupil_threshold(Settings& s);
EyeParam<double> declare_glint_threshold(Settings& s);
/// The smoothing before the pupil threshold (pipeline.pupil.blur), per eye, for every step that
/// reads it: a subject parameter, whose preview is the threshold's tint on the image smoothed.
EyeParam<int> declare_pupil_blur(Settings& s);
/// How rough the pupil's edge may be (pipeline.pupil.edge_tolerance), per eye, for the step that
/// finds the edge: a subject parameter beside the smoothing, its preview the same.
EyeParam<double> declare_pupil_edge_tolerance(Settings& s);

/// The region of a frame an eye image covers (its region clipped to the frame's ROI).
Rect eye_region(const EyeImage& image);

/// The first pass, a blob detector on a coarse grid of the pixels darker than the threshold: after one
/// erosion (which cuts off eyelashes and the lid's crease), the centroid and area of the blob that
/// holds the widest dark disc.
PupilMeasure approximate_pupil(const EyeImage& image, const PupilParams& p);

/// The pupil from the first pass's center: rays out to where each leaves the pupil (where the levels
/// cross the threshold), each edge then placed halfway between the pupil's level and the iris's past
/// it on that ray. Unseen where a glint hides the edge, where the ray leaves the image, where it's
/// far from the others, or where it stops inside the convex shape of the others (the pupil is
/// convex, so something over it stopped that ray); an unseen ray gets a second look near where its
/// neighbors put the edge. Then the area inside that edge with each pixel of a thin band around it
/// weighted by how much of it is pupil, between the pupil's level and the iris's on its ray; twice,
/// the second time from the first's centroid. Its centroid, area, second moments and the radial
/// shape.
PupilMeasure refine_pupil(const EyeImage& image, const PupilMeasure& approx, const PupilParams& p);

/// The ellipse with central second moments mu20, mu02, mu11 (per unit area, px²): axes 4√λ of the
/// covariance's eigenvalues (a uniform ellipse's own), the angle of the major axis (deg, from +x
/// toward +y).
[[nodiscard]] Ellipse moment_ellipse(double cx, double cy, double mu20, double mu02, double mu11);

}  // namespace oi
