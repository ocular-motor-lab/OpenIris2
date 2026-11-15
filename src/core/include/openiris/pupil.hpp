// The milestone 1 pupil algorithms, exposed for tests and reuse by other stages.
#pragma once

#include "openiris/measures.hpp"
#include "openiris/pipeline.hpp"

namespace oi {

struct PupilParams {
  double threshold = 60;  ///< Gray level; darker is pupil.
  double softness = 8;    ///< Half-width of the soft threshold.
  double min_radius = 4;  ///< px: the smallest pupil accepted
  double max_radius = 80; ///< px
  int angles = 32;        ///< Radial shape angles.
  double glint_level = 230;
  int coarse_step = 4;    ///< Grid step of the approximate search.
  /// Smoothing before the threshold: a binomial kernel's radius, px (smoothing.hpp); 0: none. The
  /// threshold reads the smoothed image, glints are found on the image as it is.
  int blur = 0;
  /// The smallest area accepted, px²: a circle of min_radius.
  [[nodiscard]] double min_area() const { return 3.14159265358979323846 * min_radius * min_radius; }
};

struct PupilHandles {
  // Subject parameters, one value per eye (UI-SPEC 5.3).
  EyeParam<double> threshold;
  EyeParam<double> softness;
  EyeParam<double> min_radius;
  EyeParam<double> max_radius;
  Param<int> angles;
  Param<double> glint_level;
  Param<int> blur;
  [[nodiscard]] PupilParams read(const SettingsSnapshot& s, Eye eye) const;
};

/// Settings several stages share, declared the same way by each (the first declaration wins): the
/// pupil threshold (pipeline.pupil.threshold) and the glint threshold (pipeline.glints.threshold),
/// per eye.
EyeParam<double> declare_pupil_threshold(Settings& s);
EyeParam<double> declare_glint_threshold(Settings& s);
/// The smoothing before the pupil threshold (pipeline.pupil.blur), for every step that reads it.
Param<int> declare_pupil_blur(Settings& s);

/// The region of a frame an eye image covers (its region clipped to the frame's ROI).
Rect eye_region(const EyeImage& image);

/// The first pass, a blob detector on a coarse grid of the pixels darker than the threshold: after one
/// erosion (which cuts off eyelashes and the lid's crease), the centroid and area of the blob that
/// holds the widest dark disc.
PupilMeasure approximate_pupil(const EyeImage& image, const PupilParams& p);

/// Soft-threshold centroid around an approximate position, and the radial shape.
PupilMeasure refine_pupil(const EyeImage& image, const PupilMeasure& approx, const PupilParams& p);

}  // namespace oi
