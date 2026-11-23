// The Cameras stage (PLUGINS-SPEC 8.14 (d)): how each camera is known, and calibrating one by the
// iris or with the printed dot grid. The rig's settings (rig.camera<N>.*) are the one store; the core
// relays them as the cameras' model only when no camera is uncalibrated.
#pragma once

#include <span>
#include <string>
#include <vector>

#include "openiris/calibration_file.hpp"  // HeldImage
#include "openiris/dot_grid.hpp"
#include "openiris/iris_limbus.hpp"
#include "openiris/rig.hpp"

namespace oi {

/// A camera calibrated by the iris (PLUGINS-SPEC 8.14 (d)), the setup's, ballpark: the camera that
/// shows an iris `iris_mm` wide (the subject's typical width) `iris_px` px across, round (the subject
/// looking into it), with the front of the eye `distance_mm` from it. Nothing else of it is known, so
/// everything scales with those two: its focal length (to the limbus, behind the cornea's front as
/// the default eye has it), its axis at the center of its `sensor_width` × `sensor_height` frame, no
/// distortion, in front of eye `eye` (0 left, 1 right; −1 both: the point between them) at that
/// distance, where a typical head has it. Turned so the pupil shows where it was found, `pupil_at`
/// (for both eyes, the pupils' midpoint): the default eye, its kappa typical, looking into it
/// (aim_camera); NaN: the eye on its axis. Only what no iris shows is `was`'s: the mirror and what
/// it's fixed to. False when a number isn't one.
bool camera_by_iris(const CameraRig& was, int eye, int sensor_width, int sensor_height, double iris_px, double iris_mm,
                    double distance_mm, const Point& pupil_at, CameraRig& out);

/// `rig` turned about its own center, its roll as little as that takes, so the point `point` (the
/// rig's frame, mm) shows at `at` (px). False when its lens isn't known or the point is behind it.
bool aim_camera(CameraRig& rig, const Vec3& point, const Point& at);

/// The iris on a held frame, for by the iris (find_limbus, PLUGINS-SPEC 8.13): round, the subject
/// looking into the camera; from the pupil's center `pupil`, from just past the pupil (`pupil_radius`)
/// to six pupil radii, nothing known of the scale; `glints` masked. False when it doesn't show.
bool iris_on(const HeldImage& image, const Point& pupil, double pupil_radius, std::span<const IrisMask> glints,
             LimbusFound& out);

/// A view of the printed target (dot_grid.hpp) for calibrating a camera with it: the grid found on
/// the camera's image (full-sensor px, numbered as printed), with the page `position_mm` forward
/// along the head's forward axis (away from the face, toward the cameras), `frames` averaged.
struct TargetView {
  double position_mm = 0.0;
  int frames = 1;
  DotGridFound grid;
};

/// What the fit needs besides the views: the print's scale and where the eye is.
struct TargetOptions {
  /// What the print's horizontal and vertical 150 mm rulers measure, mm: printers scale a little,
  /// differently each way.
  double ruler_x_mm = kTargetRulerMm, ruler_y_mm = kTargetRulerMm;
  /// How far the eye's center of rotation is behind the page at position 0, mm: about 10 with the
  /// page where the pupil would be.
  double eye_behind_mm = 10.0;
  /// From the camera to the page at position 0, mm: assumed when every view is at one position
  /// (nothing then measures it, nor the focal length).
  double distance_mm = 60.0;
  bool k1 = true;  ///< The radial distortion's k1 fitted too (else 0).
};

/// A camera calibrated with the printed target, and how well. The spreads are standard errors from
/// the fit's residuals, each dot's error taken as independent: a lower bound on how far each is off.
struct TargetFit {
  CameraRig rig;                   ///< The camera, calibration `board`.
  int grid = -1;                   ///< The grid seen (printed_grids()).
  int eye = -1;                    ///< Whose grid (0 left, 1 right).
  bool distance_measured = false;  ///< Views at two positions or more; else the distance was assumed.
  int dots = 0;                    ///< In every view together.
  double rms_px = 0.0;             ///< The fit's error: the dots from where the camera puts them, root mean square.
  std::vector<double> view_rms_px;  ///< Each view's.
  double px_per_mm = 0.0;           ///< At the grid's center at position 0 (where the pupil would be).
  double focal_spread_px = 0.0;     ///< 0 when it was assumed (held).
  double k1_spread = 0.0;
  double distance_mm = 0.0, distance_spread_mm = 0.0;  ///< The camera from the eye's center of rotation.
  /// The camera seen from the eye (Fick: + to the subject's right, and up), deg.
  double azimuth_deg = 0.0, azimuth_spread_deg = 0.0;
  double elevation_deg = 0.0, elevation_spread_deg = 0.0;
  /// The head's up in the image, from the image's up, + clockwise, deg; its spread, the camera's turn
  /// about its axis.
  double head_up_deg = 0.0, roll_spread_deg = 0.0;
};

/// What keeps a grid found on a camera's image from being a view for it, the camera seeing eye `eye`
/// (0 left, 1 right; −1 both) and, as its rig says, through a mirror or not: empty when nothing does.
[[nodiscard]] std::string target_problem(const DotGridFound& grid, bool mirror, int eye);

/// A camera calibrated with the printed target (PLUGINS-SPEC 8.14 (d)), as the old OpenIris's camera
/// calibration did it: every view, each at a known position along the head's forward axis, one 3D
/// object in the rig's frame, fitted at once. The grid's center is where the eye goes: the eye's
/// center of rotation (where the head model has it, usual_eye_places()) `options.eye_behind_mm`
/// behind it at position 0; the pitch as the rulers measure the print. Fitted: the focal length
/// (held at what the dots' size gives at `options.distance_mm` when every view is at one position),
/// k1 (`options.k1`), and the camera's pose: its distance and direction from the eye and its turn.
/// Kept from `was`: the lens's center (a narrow view can't measure it), the mirror and what it's
/// fixed to; the sensor's size too, else `sensor_width` × `sensor_height` (the frame's). The pixels
/// square; k2, k3, p1, p2 none. False, and `why`, when the views can't make a camera.
bool camera_by_target(const CameraRig& was, int eye, int sensor_width, int sensor_height, std::span<const TargetView> views,
                      const TargetOptions& options, TargetFit& out, std::string& why);

}  // namespace oi
