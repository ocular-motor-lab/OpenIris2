// The eye's center in the image, the slip's measure (PLUGINS-SPEC 8.12 parts 2a and 2b): where an eye's
// center of rotation shows in its camera, worked out from the pupil and the first glint. It moves when the
// eye moves against the camera (a head drifting in a chin rest, goggles slipping on the head) and not when
// the eye turns. The slip estimator (stages_slip_estimator.cpp) follows it frame by frame, and the eye
// model's calibration keeps where it saw it (center_seen_px), so the two compare like with like.
#pragma once

#include <array>
#include <vector>

#include "openiris/eye_model.hpp"
#include "openiris/geometry.hpp"
#include "openiris/rig.hpp"

namespace oi {

/// How the pupil and the first glint move, for the eye's center (the slip estimator, oi.head.slip, PLUGINS-SPEC 8.12): an
/// eye of shape `shape` with its camera and the nearest light where the rig puts them. center =
/// A + (q − A)·scale with q = (1 + k)·glint − k·pupil: k cancels the eye turning, and scale makes
/// q's moves the center's image's when the eye moves against the camera.
struct SlipGeometry {
  /// How far the glint moves when the cornea's center does, as a share of its move: a sphere's
  /// reflection moves less than the sphere, the more so the nearer the light and the camera,
  /// 1 − (R/2)(1/light + 1/camera); and more in the image for being nearer the camera than the
  /// pupil.
  double glint_shift = 1.0;
  /// What cancels a turn: the glint moves cornea offset × glint_shift as far as the pupil's
  /// distance, k = s·c / (p − s·c).
  double k = 0.0;
  double scale = 1.0;  ///< From q's moves to the center's image's: the center deeper than the pupil by its distance.
  double ax = 0.0, ay = 0.0;  ///< What the scale is about: the lens's center, when the rig gives the sensor's size.
  /// When the rig says where the camera points (its pose known): the eye looking straight ahead
  /// where the view puts it, moved 1 mm left and 1 mm up, through the rig's pinhole, with the
  /// nearest light's reflection (the law of reflection on the cornea): how far its pupil, its glint
  /// and its center move in the image, px per mm, row-major (x from left, x from up, y from left, y
  /// from up). Not the same each way when the light is near and off the camera's axis.
  bool exact = false;
  std::array<double, 4> pupil_per_mm{}, glint_per_mm{}, center_per_mm{};
  /// From q's moves to the center's image's: center_per_mm · ((1 + k)·glint_per_mm − k·pupil_per_mm)⁻¹
  /// when exact, else scale.
  std::array<double, 4> to_center{1.0, 0.0, 0.0, 1.0};
};
/// For the eye `view` shows, of shape `shape` (the eye model's, or the default's), with the rig's
/// `lights` (head frame).
[[nodiscard]] SlipGeometry slip_geometry(const EyeView& view, const std::vector<RigLight>& lights, const EyeShape& shape);
/// Where the eye's center is in the image (full-sensor px) from the first glint and the pupil:
/// A + to_center·(q − A) with q = (1 + k)·glint − k·pupil.
[[nodiscard]] Point eye_center_in_image(const SlipGeometry& g, const Point& glint, const Point& pupil);

}  // namespace oi
