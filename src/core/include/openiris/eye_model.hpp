// The eye model's geometry (PLUGINS-SPEC 8.5): where the pupil appears in the image for a line of
// sight, and back.
//
// The pupil turns on a sphere around the eye's center of rotation; the cornea, a second sphere in
// front of it, makes the glints. The camera sees the eye from a direction (azimuth, elevation, and
// a roll of its image), close to orthographically: an eye camera is far compared with how much the
// pupil moves in depth, and what that leaves is the polynomial correction's job. Kappa, the angle
// between the pupil's (optical) axis and the line of sight, is an offset of the Fick angles.
//
// Angles are Fick, in degrees, with the subject's signs (SPEC 9.3): h positive to the subject's
// right, v up. Directions are in the head frame (SPEC 9.2: x forward, y left, z up).
#pragma once

#include <nlohmann/json.hpp>

#include "openiris/output_types.hpp"
#include "openiris/settings.hpp"

namespace oi {

/// Typical adult values (Le Grand's schematic eye): the starting point until a calibration fits
/// them.
struct EyePopulation {
  /// From the center of rotation to the pupil as seen through the cornea (the entrance pupil): the
  /// center of rotation is about 13.5 mm behind the cornea's apex, the entrance pupil about 3 mm.
  static constexpr double pupil_distance_mm = 10.4;
  static constexpr double cornea_offset_mm = 5.7;  ///< Cornea's center in front of the center of rotation.
  static constexpr double cornea_radius_mm = 7.8;
  static constexpr double kappa_nasal_deg = 5.0;  ///< The line of sight is nasal to the pupil's axis.
};

/// Where the eye's camera is, as seen from the eye.
struct EyeCamera {
  double azimuth = 0.0;    ///< deg, + to the subject's right.
  double elevation = 0.0;  ///< deg, + above the eye (a camera below, looking up: negative).
  double roll = 0.0;       ///< deg, the image turned clockwise as displayed.
  /// The camera sees the eye directly, not through a mirror: the pupil moves left in the image when
  /// the eye turns to the subject's right.
  bool direct_view = false;
};

/// One eye's model, as the image shows it.
struct EyeGeometry {
  double center_x = 0.0;  ///< px: the pupil's position when the pupil's axis points at the camera.
  double center_y = 0.0;
  double gain = 150.0;    ///< px per unit of the pupil's sphere: its radius / mm per pixel.
  EyeCamera camera;
  double kappa_h = 0.0;  ///< deg: line of sight minus pupil's axis, Fick.
  double kappa_v = 0.0;
};

/// The unit vector of a Fick direction (deg), in the head frame.
[[nodiscard]] Vec3 fick_direction(double h_deg, double v_deg);
/// The eye's orientation for Fick angles (deg; torsion clockwise as seen by the subject), as a
/// quaternion in the head frame.
[[nodiscard]] Quaternion fick_quaternion(double h_deg, double v_deg, double torsion_deg);

/// Where the pupil appears (px) when the line of sight is at (h, v). False if the pupil would face
/// away from the camera.
bool eye_project(const EyeGeometry& g, double h_deg, double v_deg, double& x, double& y);
/// The line of sight (deg) for a pupil at (x, y) px. False if no eye position puts it there.
bool eye_unproject(const EyeGeometry& g, double x, double y, double& h_deg, double& v_deg);

/// The camera's image axes in the head frame: image right, image down, and toward the camera.
struct EyeCameraAxes {
  Vec3 right, down, toward;
};
[[nodiscard]] EyeCameraAxes eye_camera_axes(const EyeCamera& c);

/// Where each eye's camera is, seen from the eye, and the size of a pixel at the eye (PLUGINS-SPEC
/// 8.8): settings of the view, per eye (`view.mm_per_px.left`…; the base path sets both), shared
/// by every calibration that starts from an average eye. Declaring them again returns the same.
struct ViewGeometry {
  EyeParam<double> mm_per_px, iris_mm, azimuth, elevation;
  EyeParam<bool> direct;
  static ViewGeometry declare(Settings& s);
  /// The camera of an eye (0 left, 1 right), its image not rolled.
  [[nodiscard]] EyeCamera camera(const SettingsSnapshot& s, int eye) const;
};

/// An average eye's linear map at straight ahead: degrees per pixel (row-major: h from x and y,
/// then v), for a point that turns on a sphere of `radius_mm` around the eye's center (the
/// pupil: 10.4 mm; P4 − P1 in Le Grand's eye: about 6.5 mm), seen from `camera`. False if the
/// camera can't see it.
bool average_eye_map(const EyeCamera& camera, double radius_mm, double mm_per_px, std::array<double, 4>& deg_per_px);

/// One eye's geometry from `oi/model/eye`'s values for that eye, for the pupil itself (not the
/// pupil-to-glint vector). `glints`: the model was fitted on the pupil-to-glint vector, whose
/// center isn't the pupil's. False if the values aren't an eye model.
bool eye_geometry_from_model(const nlohmann::json& eye_values, EyeGeometry& g, double& mm_per_px, bool& glints);

}  // namespace oi
