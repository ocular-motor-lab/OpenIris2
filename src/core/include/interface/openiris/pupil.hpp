// The milestone 1 pupil algorithms, exposed for tests and reuse by other stages.
#pragma once

#include <string>

#include "openiris/measures.hpp"
#include "openiris/pipeline.hpp"
#include "openiris/pupil_shape.hpp"

namespace oi {

struct PupilParams {
  double threshold = 60;  ///< Gray level; darker is pupil.
  double min_radius = 4;  ///< px: the smallest pupil accepted (the pupil steps: the subject's kind of eye's smallest, halved, D595)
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
  /// How readily an edge point is kept (pipeline.pupil.centroid.edge_tolerance): the multiple of the usual
  /// tolerances within which it counts as the edge, not as something over the pupil, and the
  /// divisor of how near a glint it's taken for its halo (refine_pupil).
  double edge_tolerance = 1.0;
  /// What a known scale and a known globe add to the first pass (approximate_pupil, D606); NaN: none, the picture's shares and no place. The
  /// widest pupil's diameter, px (the pupil steps: the subject's kind of eye's, in mm at the eye); and where the globe's center shows with how far
  /// the pupil's center may be from it, px.
  double widest = kNaN;
  Point globe{kNaN, kNaN};
  double reach = kNaN;
  /// The first pass's smallest blob by its shape (D618): the share of `min_radius` a perfectly round blob may be as small as; the less round
  /// it is the more of `min_radius` it needs, all of it from an elongation of 1.4 (approximate_pupil sets it). 1: `min_radius` for every blob,
  /// as every other caller has it.
  double round_share = 1.0;
  /// The smallest area accepted, px²: a circle of min_radius.
  [[nodiscard]] double min_area() const { return kPi * min_radius * min_radius; }
};

struct PupilHandles {
  // Subject parameters, one value per eye (UI-SPEC 5.3).
  EyeParam<double> threshold;
  EyeParam<int> blur;
  EyeParam<double> edge_tolerance;
  Param<int> angles;
  Param<int> harmonics;
  Param<bool> use_lids;
  Param<double> lid_margin;  ///< mm at the eye
  Param<double> harmonics_spread;  ///< mm at the eye
  Param<double> harmonics_decay;
  Param<double> glint_level;
  /// The settings as the algorithms take them: `lid_margin` and `harmonics_spread` are in mm at the eye, in pixels by `mm_per_px`
  /// (eye_scale: NaN, no scale: 2 px; the spread's 1.1 px). Not the smallest pupil, which is the subject's kind of eye's (D595).
  [[nodiscard]] PupilParams read(const SettingsSnapshot& s, Eye eye, double mm_per_px) const;
};

/// The region of a frame an eye image covers (its region clipped to the frame's ROI).
Rect eye_region(const EyeImage& image);

/// The first pass, a blob detector on a coarse grid of the pixels darker than the threshold: after one erosion (which cuts off eyelashes
/// and the lid's crease), the centroid and area of a blob. Of the blobs a pupil's size and shape (a diameter from 3 % to half of the
/// picture's width, no smaller than `min_radius` or, for a round blob, as small as half of it, D618; its moments' axes within a ratio of 3,
/// thick enough to survive the erosion), the one most darker than the ring of
/// cells around it, all around (the ring's mean level less its own, times the share of the ring that is not dark), if its ring is more than
/// 1.3 times as bright as it and the region's edge does not cut it off (D594, D605). When none is, the status is NoPupil: a closed lid, a
/// headset's rim or a patch of shade is not made into a pupil, and the frame says so.
/// It reads the threshold, `min_radius`, `blur` and `coarse_step`; its other sizes are shares of the picture, none the rig's or the eye
/// model's (its step gives `min_radius` from the subject's kind of eye, D595). Where a scale says (D606) it also reads `widest`, the widest
/// pupil's diameter (narrower than half the picture's width: the picture's share stays the limit where `widest` is NaN or wider), and, with a
/// calibrated globe, `globe` and `reach`: a blob whose center is farther from `globe` than `reach` is not taken. Each NaN is none.
PupilMeasure approximate_pupil(const EyeImage& image, const PupilParams& p);

/// What find_pupil found, or why not.
struct PupilFound {
  PupilMeasure measure;  ///< The first pass's blob at `level`; good() when a pupil was found.
  double level = kNaN;   ///< The gray level the picture was read at: the middle of the range below, on a logarithmic scale.
  double level_low = kNaN, level_high = kNaN;  ///< The range of levels over which that blob stays the same (below one it grows into the pupil, above it the iris).
  bool at_edge = false;  ///< The blob reaches the edge of the region: the pupil may go on outside it.
  std::string why;       ///< Not found: why, in a sentence.
};

/// The first pass with the level and the sizes taken from the picture, not given (`p.threshold`, `p.min_radius` and `p.max_radius` are not
/// read): the pupil is the largest compact blob, between a tenth and a half of the picture's width, that holds over a range of levels, and
/// not the one around another such blob (the iris around the pupil). The sizes are shares of the picture's width, never the rig's millimetres
/// or the eye model's iris: the first time a system is used it has neither yet. The levels are tried in a logarithmic spacing from the
/// darkest in the picture, and every test is a ratio or a share of the picture, never a gray level, so the camera's gain and exposure and
/// the light move every level and the choice with them. The levels are those of the picture
/// as `blur` smooths it (the image the first pass reads), the blob is the first pass's (approximate_pupil): its coarse grid, filled
/// reflections, the erosion that cuts a lash from the pupil.
///
/// It reads no setting but how the picture is looked at (`blur`, `coarse_step`), so it is the one pupil segmentation made without
/// the person's help: Center eyes (`camera.center_roi`) finds the eye with it, and a one-time *measure the pupil's thresholds from the
/// picture* (the Eyes view's Auto, issue #77) is its next user, from `level`, `level_low` and `level_high`, written into the settings once.
/// Where the pupil is no more than 1.3 times darker than the iris (a very dark iris, or a gain that clips the iris at the sensor's top level)
/// it finds none and says so in `why`; it does not make one up. (An iris with no darker pupil in it that fills under half the picture's width
/// is, with these sizes, taken for the pupil: its center is right, its level is not.)
PupilFound find_pupil(const EyeImage& image, const PupilParams& p);

/// The pupil from the first pass's center: rays out to where each leaves the pupil (where the levels
/// cross the threshold), each edge then placed halfway between the pupil's level and the iris's past
/// it on that ray. Unseen where a glint hides the edge, where the ray leaves the image, where it's
/// far from the others, or where it stops inside the convex shape of the others (the pupil is
/// convex, so something over it stopped that ray); an unseen ray gets a second look near where its
/// neighbors put the edge. Then the area inside that edge with each pixel of a thin band around it
/// weighted by how much of it is pupil, between the pupil's level and the iris's on its ray, once
/// (D596). Its centroid, area, second moments, and the radial shape from where its rays start (ox,
/// oy: the centroid of the pixels darker than the threshold near the first pass's center).
PupilMeasure refine_pupil(const EyeImage& image, const PupilMeasure& approx, const PupilParams& p);

/// The ellipse with central second moments mu20, mu02, mu11 (per unit area, px²): axes 4√λ of the
/// covariance's eigenvalues (a uniform ellipse's own), the angle of the major axis (deg, from +x
/// toward +y).
[[nodiscard]] Ellipse moment_ellipse(double cx, double cy, double mu20, double mu02, double mu11);

}  // namespace oi
