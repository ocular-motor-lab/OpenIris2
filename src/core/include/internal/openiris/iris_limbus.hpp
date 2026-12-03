// The limbus found on an image (PLUGINS-SPEC 8.13): how wide the iris looks, white to white, measured
// on the frames a calibration takes. Not a step: the calibrations call it on the frames they keep.
#pragma once

#include <cmath>
#include <span>
#include <vector>

#include "openiris/geometry.hpp"
#include "openiris/iris_pattern.hpp"

namespace oi {

/// What find_limbus found.
struct LimbusFound {
  double width_px = kNaN;  ///< White to white: the limbus's major axis.
  Point center{kNaN, kNaN};  ///< The limbus's center, full-sensor px.
  double angle_deg = kNaN;   ///< Its shape: the major axis from +x toward +y, deg (the expected's, or 0 round).
  double aspect = kNaN;      ///< Its shape: minor over major (the expected's, or 1: the round tried after it).
  double spread = kNaN;    ///< The edge points' robust spread off the limbus, over its radius.
  double contrast = kNaN;  ///< The step's median height, gray levels, from the iris to the sclera.
  int edges = 0;           ///< Rays that found a step.
  int agree = 0;           ///< Of those, with a step on the limbus.
  std::vector<Point> points;  ///< Those steps (full-sensor px), to show.
  [[nodiscard]] bool found() const { return std::isfinite(width_px); }
};

/// The least step from the iris to the sclera that counts as the limbus, gray levels.
inline constexpr double kLimbusMinContrast = 12.0;

/// Where the iris meets the sclera on `image`: on rays from the pupil's center `pupil` in two fans of
/// ±35° about horizontal, left and right, where the lids leave it clearest, the strongest few steps
/// from dark to light between `inner` and `outer` px from the pupil's center, to a tenth of a pixel
/// (a ray cut at the image's edge; a step on a glint, `masks`, left out). The limbus is the ellipse of
/// the shape expected (its major axis `angle_deg` from +x toward +y, its minor over its major
/// `aspect`: the eye model's, else 1) most rays agree on, each counting its step's height (a step
/// within the iris or on a lash agrees with no circle the others make), found in the frame where that
/// shape is a circle and refined by least squares: its center found, not taken to be the pupil's.
/// Kept (true) when two thirds of the rays agree within 2.5 % of its radius, the step is at least
/// kLimbusMinContrast and the pupil lies within 0.12 of the radius of its center (pupils sit a few
/// tenths of a millimeter off their limbus's center; a circle through a lid's or a corner's step sits
/// further off); `out` says how it went either way.
bool find_limbus(const GrayView& image, const Point& pupil, double inner, double outer, double angle_deg, double aspect,
                 std::span<const IrisMask> masks, LimbusFound& out);

}  // namespace oi
