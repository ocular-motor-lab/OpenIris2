// The eye model's geometry (PLUGINS-SPEC 8.5): where the pupil appears in the image for a line of
// sight, and back.
//
// The pupil turns on a sphere around the eye's center of rotation; the cornea, a second sphere in
// front of it, makes the glints (EyeShape). The camera sees the eye from a direction (azimuth,
// elevation, and a roll of its image), close to orthographically: an eye camera is far compared with
// how much the pupil moves in depth, and what that leaves is the model's own error. Alpha,
// the angle between the model's axis (the cornea's and lens's optical axis) and the line of sight, is a turn fixed in the eye,
// which turns as Listing's law says. Kappa, the angle between the pupil's axis and the line of sight, is alpha less the pupil's decentration.
//
// Angles are Fick, in degrees, with the subject's signs (SPEC 9.3): h positive to the subject's
// right, v up. Directions are in the head frame (SPEC 9.2: x forward, y right, z down).
#pragma once

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <functional>
#include <iterator>
#include <span>
#include <vector>

#include "openiris/geometry.hpp"
#include "openiris/measures.hpp"
#include "openiris/output_types.hpp"
#include "openiris/rig.hpp"
#include "openiris/settings.hpp"

namespace oi {

class SampleBlock;
struct TaggedSample;

/// The eye's shape (PLUGINS-SPEC 8.5): where its parts are, mm in front of its center of rotation
/// along the pupil's axis. Each eye of the eye model has its own; these defaults are a typical
/// adult's (Le Grand's schematic eye), the default eye model's: what every step takes until a
/// calibration has measured the eye. What a calibration doesn't measure follows the eye's size
/// (scaled_to).
struct EyeShape {
  /// The pupil as seen through the cornea (the entrance pupil, about 3 mm behind the cornea's
  /// apex): the sphere the pupil turns on, the eye's size.
  double pupil_distance_mm = 10.4;
  double cornea_offset_mm = 5.7;  ///< The center of the cornea's sphere.
  double cornea_radius_mm = 7.8;
  /// The sizes an eye has, as shares of its eyeball's radius (the population's, PLUGINS-SPEC 8.5.4): its pupil's
  /// distance from the rest center, short of an eye far smaller or bigger than any of that kind. Not millimeters: a
  /// marmoset's or a mouse's eye is a few mm across.
  static constexpr double kMinPupilShare = 0.4, kMaxPupilShare = 1.4;
  /// Whether a pupil's distance is within those shares of an eyeball of radius `radius_mm`.
  [[nodiscard]] static bool pupil_in_range(double pupil_distance_mm, double radius_mm) {
    return pupil_distance_mm >= kMinPupilShare * radius_mm && pupil_distance_mm <= kMaxPupilShare * radius_mm;
  }
  /// The same shape at the size that puts the pupil `pupil_distance_mm` away: every part in
  /// proportion.
  [[nodiscard]] EyeShape scaled_to(double pupil_distance_mm) const;
  /// Where the cornea's center can be (mm), for this pupil and cornea: the pupil inside the
  /// cornea's sphere and in front of its center, with a twentieth of its distance to spare.
  [[nodiscard]] double min_cornea_offset_mm() const { return pupil_distance_mm * 1.05 - cornea_radius_mm; }
  [[nodiscard]] double max_cornea_offset_mm() const { return pupil_distance_mm * 0.95; }
  /// An eye's: its cornea where it can be (its size in range is `pupil_in_range`, against a radius).
  [[nodiscard]] bool plausible() const;
  /// The cornea's apex (13.5 mm typical), where the lids' sphere starts.
  [[nodiscard]] double apex_mm() const { return cornea_offset_mm + cornea_radius_mm; }
  /// The limbus's plane: where the cornea's sphere is as wide as the iris (`iris_mm`, white to white), its distance from the rest center,
  /// `cornea_offset + sqrt(cornea_radius² - (iris/2)²)` (PLUGINS-SPEC 8.5.4). It holds the iris, and the pupil a little behind it. NaN when the
  /// iris is wider than the cornea's sphere.
  [[nodiscard]] static double limbus_depth_mm(double cornea_offset_mm, double cornea_radius_mm, double iris_mm);
  /// The globe's radius, the sclera's sphere about the rest center through the limbus's ring (11.4 mm for the adult human, 12.3 Le Grand's):
  /// `hypot(limbus's plane, iris/2)`. NaN as the limbus's plane is.
  [[nodiscard]] static double globe_radius_mm(double cornea_offset_mm, double cornea_radius_mm, double iris_mm);
  /// The shape of an eye whose cornea is the sphere of radius `cornea_radius_mm` about `cornea_offset_mm`, its iris `iris_mm` wide, and the pupil
  /// as the camera sees it `pupil_offset_mm` behind the limbus's plane (PLUGINS-SPEC 8.5.4): the pupil's distance is the limbus's plane less
  /// the offset. All NaN (not plausible) when the iris is wider than the cornea's sphere.
  [[nodiscard]] static EyeShape from_cornea(double cornea_offset_mm, double cornea_radius_mm, double iris_mm, double pupil_offset_mm);
  /// The same eye with its globe `radius_mm` in radius (the sclera's sphere through the limbus's ring), its iris `iris_mm` wide: the globe's radius is the eye's
  /// size, so the cornea's radius stays and its center follows, `sqrt(R² - (iris/2)²) - sqrt(rc² - (iris/2)²)` (as EyePopulation::derive_cornea_center), and the
  /// pupil stays as far behind the limbus's plane as it was. Unchanged when there is no such eye (the iris wider than the cornea's sphere or the globe, a shape
  /// that is not plausible): what sizing the globe by hand does.
  [[nodiscard]] EyeShape with_globe_radius(double iris_mm, double radius_mm) const;
};
/// The shape as the eye model holds it, in each eye's values (`oi/eye/model`): pupil_distance_mm,
/// cornea_offset_mm, cornea_radius_mm.
[[nodiscard]] nlohmann::json eye_shape_json(const EyeShape& shape);
/// The shape from what holds those fields (an eye's values). False when they aren't all there, or
/// aren't an eye's (EyeShape::plausible).
bool eye_shape_from_json(const nlohmann::json& values, EyeShape& shape);

/// The eye model's alpha until a calibration fits it (PLUGINS-SPEC 8.5): the line of sight this
/// far nasal to the model's axis, a typical adult's.
inline constexpr double kTypicalAlphaNasalDeg = 5.0;
/// An adult's iris, white to white (PLUGINS-SPEC 8.13): the width assumed wherever nothing measured
/// it. No setting: nobody knows their own (the PI: "nobody will know their iris size ever"); a
/// subject's true width is measured, the eye model's, when the cameras' scale comes from elsewhere.
inline constexpr double kTypicalIrisMm = 11.7;
/// Eye `eye`'s typical alpha (deg, h): nasal, the left eye's to the right (+ in Fick's h), the right
/// eye's to the left.
[[nodiscard]] inline constexpr double typical_alpha_h_deg(int eye) {
  return eye == 0 ? kTypicalAlphaNasalDeg : -kTypicalAlphaNasalDeg;
}

/// The eye's corners, where the lids meet (PLUGINS-SPEC 24.10): two points on the lids' sphere
/// about the eye's center, fixed in the head, each one's direction from the center (Fick, deg: h to
/// the subject's right, v up). Part of the eye model: the typical ones until a person moves them.
struct EyeCorners {
  double radius_mm = 0.0;  ///< The lids' sphere: from the cornea's apex out.
  double inner_h = 0.0, inner_v = 0.0;  ///< Toward the nose.
  double outer_h = 0.0, outer_v = 0.0;
  bool placed = false;  ///< A person put them (Calibrate by hand); false: the typical ones.
  /// On a sphere outside the cornea of `shape` (to 3 times its apex), apart, and within reach.
  [[nodiscard]] bool plausible(const EyeShape& shape) const;
};
/// The corners every eye has until a person moves them: 55° either side of straight ahead, the
/// inner one 2° below and the outer one 3° above, on the sphere through the cornea's apex. The
/// rendered eyes' (rendered_eye.cpp's Lids), which are typical: real eyes vary, and the corners are
/// moved by hand (Calibrate by hand).
[[nodiscard]] EyeCorners typical_corners(int eye, const EyeShape& shape);
/// The corners as the eye model holds them, in each eye's `lids`: radius_mm, inner and outer {h, v},
/// placed.
[[nodiscard]] nlohmann::json eye_corners_json(const EyeCorners& corners);
/// The corners from an eye's `lids`. False when they aren't all there, or aren't plausible for
/// `shape`.
bool eye_corners_from_json(const nlohmann::json& lids, const EyeShape& shape, EyeCorners& corners);

/// Where the eye's camera is, as seen from the eye.
struct EyeCamera {
  double azimuth = 0.0;    ///< deg, + to the subject's right.
  double elevation = 0.0;  ///< deg, + above the eye (a camera below, looking up: negative).
  double roll = 0.0;       ///< deg, the image turned clockwise as displayed.
};

/// One eye's model, as the image shows it.
struct EyeGeometry {
  double center_x = 0.0;  ///< px: the pupil's position when the pupil's axis points at the camera.
  double center_y = 0.0;
  double gain = 150.0;    ///< px per unit of the pupil's sphere: its radius / mm per pixel.
  EyeCamera camera;
  /// deg: the line of sight minus the model's axis, as Fick angles with the eye looking straight
  /// ahead; a turn fixed in the eye (alpha_turn), so the same in every position (PLUGINS-SPEC 8.5).
  double alpha_h = 0.0;
  double alpha_v = 0.0;
};

/// The unit vector of a Fick direction (deg), in the head frame.
[[nodiscard]] Vec3 fick_direction(double h_deg, double v_deg);
/// The angle between two lines of sight given by their Fick angles (deg): how far apart they are,
/// not the hypotenuse of the angles' differences (which a horizontal difference above or below the
/// horizon overstates, by 1 / cos v).
[[nodiscard]] double fick_angle_between(double h1_deg, double v1_deg, double h2_deg, double v2_deg);
/// The eye's orientation for Fick angles (deg; torsion clockwise as seen by the subject), as a
/// quaternion in the head frame.
[[nodiscard]] Quaternion fick_quaternion(double h_deg, double v_deg, double torsion_deg);
/// The eye's orientation (eye → frame, PLUGINS-SPEC 8.5): Listing's law's for its line of sight
/// `line` (unit: turned from straight ahead about an axis square to it), then turned `torsion_deg`
/// about the line of sight (+ clockwise as the subject sees: right-hand about it). Listing's law
/// holds in the frame `line` is in. `primary_pitch_deg`: Listing's primary position, the line of sight
/// at which the eye is at rest and its torsion zero, pitched up from straight ahead (PLUGINS-SPEC 8.5.3);
/// Listing's law holds about it.
[[nodiscard]] Quaternion eye_orientation(const Vec3& line, double torsion_deg, double primary_pitch_deg = 0.0);
/// The eye's torsion as a deviation from Listing's law (deg, + clockwise as the subject sees): how
/// far `orientation` is turned about its line of sight from Listing's law's orientation there.
[[nodiscard]] double listing_torsion(const Quaternion& orientation, double primary_pitch_deg = 0.0);
/// Alpha as the turn it is, fixed in the eye: from the line of sight to the model's axis (`alpha_h`,
/// `alpha_v`: the line of sight minus the model's axis, Fick, looking straight ahead).
[[nodiscard]] Quaternion alpha_turn(double alpha_h_deg, double alpha_v_deg);
/// The line of sight (unit) of the eye whose model's axis is `pupil_axis` (unit), its orientation
/// Listing's law's turned `torsion_deg` and alpha fixed in it: exact (to about 1e-13 rad, a few
/// iterations: no closed form).
/// `tolerance_rad`: how near the pupil's axis must come (the default is the iteration's floor).
[[nodiscard]] Vec3 line_of_sight(const Vec3& pupil_axis, double alpha_h_deg, double alpha_v_deg, double torsion_deg,
                                 double primary_pitch_deg = 0.0, double tolerance_rad = 1e-13);

/// Where the pupil appears (px) when the line of sight is at (h, v), the eye turned as Listing's law
/// says and alpha fixed in it. False if the pupil would face away from the camera.
bool eye_project(const EyeGeometry& g, double h_deg, double v_deg, double& x, double& y);
/// The pupil's axis (unit, the frame `g`'s camera is in) for a pupil at (x, y) px. False if no eye
/// position puts it there.
bool eye_pupil_axis(const EyeGeometry& g, double x, double y, Vec3& axis);
/// The line of sight (deg) for a pupil at (x, y) px, the eye turned as Listing's law says. False if
/// no eye position puts it there.
bool eye_unproject(const EyeGeometry& g, double x, double y, double& h_deg, double& v_deg);

/// The pupil's size must have covered this much (its 5th to 95th percentile, in mm) in a calibration for its term to be told from the eye's offset: a
/// calibration at one luminance cannot, and the term then stays out of the model.
inline constexpr double kMinPupilRangeMm = 1.0;

/// How the pupil's size moves where the pupil shows (the pupil-size artefact, Hooge et al. 2021; PLUGINS-SPEC 8.5.3): the pupil's center shifts in
/// the iris's plane as it opens and closes, by `(shift + slope · g) (d − reference_mm)` mm, in the eye's own frame (it turns with the eye): `d` the
/// pupil's apparent diameter (mm at the eye's scale: its pixels times the rig's size of one at the eye), `g` the pupil's axis off the direction to the camera
/// (deg, along the camera's right and down; the artefact falls with that angle in every participant of the paper). A subject's constant, stable for a
/// year. Zero at `reference_mm` (the calibration's median size), so the eye's offsets are where they were at that size. Not fitted: `reference_mm` 0.
struct PupilSizeTerm {
  double reference_mm = 0.0;
  std::array<double, 2> shift{0.0, 0.0};          ///< mm per mm of diameter, (right, up) as the subject sees, at the camera's axis.
  std::array<std::array<double, 2>, 2> slope{};   ///< mm per mm per deg: [right, up][the camera's right, down].
  [[nodiscard]] bool fitted() const { return reference_mm > 0.0; }
};

/// One eye as the 3D eye model has it (PLUGINS-SPEC 8.5.3): in the head's frame (x forward, y
/// right, z down, mm), seen through its camera exactly.
struct Eye3D {
  /// Where the eye is in the head at the primary position: the globe's center there. What is fixed to
  /// the head (the eye's place, the head model, the lids, the slip's reference) reads this; what turns
  /// with the eye reads `eye_center_at(eye, axis)` and `eye_on_axis(eye, axis, mm)`.
  Vec3 rest_center{.x = 0.0, .y = 0.0, .z = 0.0};
  EyeShape shape;
  /// The pupil's excursion up and down over its excursion aside (PLUGINS-SPEC 8.5.3, "The eye's two centers"):
  /// 1 is a sphere about the center, below 1 a turn up shows less of the pupil's motion than the same
  /// turn aside. The eye's two rotation axes then sit `s (1/ρ − 1)` apart, s the pupil's distance.
  double vertical_to_horizontal_ratio = 1.0;
  /// Listing's primary position (PLUGINS-SPEC 8.5.3): the line of sight, pitched up from straight ahead (deg),
  /// at which the eye is at rest (its torsion zero, its center `rest_center`). Locked at 0 for now; the same
  /// kinematics later takes Listing's plane's other parameters (L2, with vergence).
  double primary_pitch_deg = 0.0;
  /// deg: alpha, the line of sight minus the model's axis, a turn fixed in the eye (alpha_turn). With P1 and P4 the model's axis is the cornea's and lens's, which they
  /// follow; with the pupil alone it is the pupil's.
  double alpha_h = 0.0, alpha_v = 0.0;
  /// deg: the pupil's decentration (PLUGINS-SPEC 8.5.3): the pupil's center is off the model's axis, seen from the cornea's center of curvature, by this turn fixed in
  /// the eye (Fick's h to the subject's right, v up; the pupil moves round the cornea's center on the sphere of its distance from it). With P1 and P4 a pupil is never
  /// quite on the model's axis (a few tenths of a millimeter, nasal and above); with the pupil alone the axis is the pupil's and this is 0. It is derived: a calibration with
  /// P4 fits alpha and kappa, and this is alpha less kappa.
  double pupil_decentration_h = 0.0, pupil_decentration_v = 0.0;
  /// deg: kappa, the line of sight minus the pupil's axis (the clinical angle kappa): alpha less the pupil's decentration, so alpha where the pupil is on the axis.
  [[nodiscard]] double kappa_h() const { return alpha_h - pupil_decentration_h; }
  [[nodiscard]] double kappa_v() const { return alpha_v - pupil_decentration_v; }
  Camera camera;  ///< The camera that sees it, in the same frame.
  /// The iris's true width (mm): the limbus, where the cornea's cap ends. With iris_px known, what
  /// shows that width through this eye (keep_iris); else the subject's, assumed.
  double iris_mm = kTypicalIrisMm;
  /// How wide the iris looks in the image (px), white to white, the eye looking straight ahead
  /// (iris_width_px): what a calibration found on its frames (find_limbus), a step measured, or
  /// Calibrate by hand set (PLUGINS-SPEC 8.13). The truth
  /// about the iris in the image; NaN when nothing gave it.
  double iris_px = kNaN;
  PupilSizeTerm pupil_size;  ///< The pupil's size's shift of the pupil's center (`eye_project`/`eye_pupil_axis` with a diameter read it).
};
/// How far the globe's center is from the horizontal rotation's axis along the primary position,
/// d = s (1/ρ − 1) mm (0 for a sphere).
[[nodiscard]] inline double axes_offset_mm(const Eye3D& eye) {
  return eye.shape.pupil_distance_mm * (1.0 / std::clamp(eye.vertical_to_horizontal_ratio, 0.5, 1.5) - 1.0);
}
/// Where the globe's center is when the line of sight (unit, the torsion zero) is `line` (PLUGINS-SPEC 8.5.3, the law): the center follows the horizontal part of the
/// **visual axis**, rest + d · P_h (line − e_x), P_h the projection on the horizontal plane, in Listing's frame (pitched by the primary position). Explicit in the line;
/// `eye_center_at` is the same from the pupil's axis, which takes the line first.
[[nodiscard]] inline Vec3 eye_center_for_line(const Eye3D& eye, const Vec3& line) {
  const double d = axes_offset_mm(eye);
  if (d == 0.0) return eye.rest_center;
  const double p = eye.primary_pitch_deg * kRadPerDeg, c = std::cos(p), s = std::sin(p);
  const double along = d * ((c * line.x - s * line.z) - 1.0);  // in Listing's frame, ahead is its x, pitched up (-z)
  return {.x = eye.rest_center.x + c * along, .y = eye.rest_center.y + d * line.y, .z = eye.rest_center.z - s * along};
}
/// Where the globe's center is when the pupil's axis is `axis` (unit, the head's axes): the center follows the horizontal part of the **visual axis** (the line of
/// sight, with the torsion zero), `eye_center_for_line` of the line this axis has at torsion zero. The pupil and the cornea's apex are points of the body on the pupil's axis;
/// the visual axis, alpha from it, is what the kinematics is about. A function of the gaze only.
[[nodiscard]] inline Vec3 eye_center_at(const Eye3D& eye, const Vec3& axis) {
  if (axes_offset_mm(eye) == 0.0) return eye.rest_center;
  // The visual axis from the pupil's takes a few rounds (`line_of_sight`), and what reads the eye's parts asks again and
  // again for one gaze: the last line is kept (it depends on the gaze and alpha, not on where the eye is).
  struct Last {
    double key[6] = {0, 0, 0, 0, 0, 0};
    Vec3 line{.x = 1.0, .y = 0.0, .z = 0.0};
    bool set = false;
  };
  static thread_local Last last;
  const double key[6] = {axis.x, axis.y, axis.z, eye.alpha_h, eye.alpha_v, eye.primary_pitch_deg};
  if (!(last.set && std::equal(std::begin(key), std::end(key), std::begin(last.key)))) {
    last.line = line_of_sight(axis, eye.alpha_h, eye.alpha_v, 0.0, eye.primary_pitch_deg);
    std::copy(std::begin(key), std::end(key), std::begin(last.key));
    last.set = true;
  }
  return eye_center_for_line(eye, last.line);
}
/// The point `mm` along the pupil's axis from the globe's center at that gaze: the pupil (its
/// distance), the cornea's center and apex, the limbus.
[[nodiscard]] inline Vec3 eye_on_axis(const Eye3D& eye, const Vec3& axis, double mm) {
  return eye_center_at(eye, axis) + mm * axis;
}
/// The pupil's axis (unit, the eye's frame) for the line of sight `line` (unit), the eye turned as
/// Listing's law says for it and `torsion_deg` about it.
[[nodiscard]] Vec3 pupil_axis_of(const Eye3D& eye, const Vec3& line, double torsion_deg);
/// How far the pupil's center is from the point on the model's axis at the pupil's distance (head frame, mm), the eye at the line of sight `line` and `torsion_deg`:
/// its decentration (the pupil round the cornea's center, `pupil_decentration_h/v`) and, for a pupil of apparent diameter `diameter_mm`, its size's term (`pupil_size`);
/// NaN: no size term. A vector fixed in the eye, so it turns with it. Zero for an eye with neither.
[[nodiscard]] Vec3 eye_pupil_shift(const Eye3D& eye, const Vec3& line, double torsion_deg, double diameter_mm = kNaN);
/// Where the pupil shows (px) when the line of sight is `line` (unit), the eye turned as Listing's
/// law says and `torsion_deg` about the line: the pupil on its sphere through the camera's pinhole, off the axis by its decentration.
/// False when it faces away from the camera or the camera's lens isn't known.
bool eye_project(const Eye3D& eye, const Vec3& line, double torsion_deg, double& x, double& y);
/// The same with the pupil of apparent diameter `diameter_mm` (the eye's `pupil_size` shifts its center); NaN, or an eye without the term: the same as without it.
bool eye_project(const Eye3D& eye, const Vec3& line, double torsion_deg, double diameter_mm, double& x, double& y);
/// Where the pupil seen at (x, y) with apparent diameter `diameter_mm` would show were the pupil on the model's axis, the eye's `pupil_size` term zero: (cx, cy) px.
/// The pupil's glint follows the axis, so what a pupil-to-glint vector and `eye_pupil_axis` read is that pupil. The shift depends on the gaze, which it moves a
/// little, so it is solved with the gaze (Newton on the line of sight, the same few steps as `eye_pupil_axis`), the torsion taken as 0 (the image of the pupil does not say it; the shift
/// turns with the eye's torsion, a few hundredths of a degree of gaze for a degree of it). False when no axis puts the pupil there. An eye with no shift: (x, y).
bool eye_pupil_without_shift(const Eye3D& eye, double x, double y, double diameter_mm, double& cx, double& cy);
/// The point `p` (mm from the eye's center) of the sphere of radius `radius_mm` about the eye's
/// center that shows at (x, y): where the camera's ray through it meets the sphere first, on the
/// side facing the camera. False when the ray misses it (beyond its outline) or the lens isn't
/// known.
bool eye_sphere_point(const Eye3D& eye, double x, double y, double radius_mm, Vec3& p);
/// How near the camera's ray through (x, y) passes the eye's center (mm): the smallest sphere about
/// it that shows there. NaN when the lens isn't known.
[[nodiscard]] double eye_ray_distance(const Eye3D& eye, double x, double y);
/// The model's axis (unit) for the pupil seen at (x, y): its point on the pupil's sphere
/// (eye_sphere_point), the pupil's decentration taken off first (`eye_pupil_without_shift`). False when the ray misses the sphere.
bool eye_pupil_axis(const Eye3D& eye, double x, double y, Vec3& axis);
/// The same for a pupil of apparent diameter `diameter_mm`, the eye's `pupil_size` term taken off too; NaN, or an eye without the term: the same as without it.
bool eye_pupil_axis(const Eye3D& eye, double x, double y, double diameter_mm, Vec3& axis);
/// Where the light at `light` (the eye's frame, mm) shows as its reflection on the cornea (a glint,
/// P1) when the pupil's axis is `axis`: the law of reflection on the cornea's sphere, toward the
/// camera, through its pinhole. False when the reflection is off the cornea's cap (`cap`: the criterion of
/// tracking, where a glint beyond the cornea isn't the cornea's; a fit leaves it off, the PI, 2026-11-25:
/// a model that is still being fitted can't tell), or doesn't reach the camera.
bool eye_glint(const Eye3D& eye, const Vec3& axis, const Vec3& light, double& x, double& y, bool cap = true);
/// An eye of shape `shape`, its center of rotation at `center` (head frame, mm), its optical axis
/// along the unit `axis` (straight ahead by default), as the camera `camera` shows it: its center, its
/// pupil and the reflection of the light at `light` on its cornea, full-sensor px.
struct EyeImagePoints {
  double cx = 0, cy = 0, px = 0, py = 0, gx = 0, gy = 0;
};
inline bool eye_image_points(const Camera& camera, const EyeShape& shape, const Vec3& light, const Vec3& center,
                             EyeImagePoints& out, const Vec3& axis = {.x = 1.0, .y = 0.0, .z = 0.0}) {
  const Eye3D eye{.rest_center = center, .shape = shape, .camera = camera};
  return camera.project(eye_center_at(eye, axis), out.cx, out.cy) &&
         camera.project(eye_on_axis(eye, axis, shape.pupil_distance_mm), out.px, out.py) &&
         eye_glint(eye, axis, light, out.gx, out.gy);
}
/// The cornea's cap (rad): the angle of the cornea's normal from the pupil's axis at the limbus, where the iris's edge meets the cornea
/// (its conic, `kCorneaAsphericity`): the farthest a glint's normal can be from the axis and the glint still the cornea's (44.5° for an iris 11.7 mm
/// wide on a cornea of 7.8 mm at its vertex; 48.6° for a sphere).
[[nodiscard]] double cornea_cap_rad(const EyeShape& shape, double iris_mm);

/// The cornea as one refracting surface, its sphere the shape's, its index the keratometric one
/// (Le Grand's cornea and aqueous as one).
inline constexpr double kCorneaIndex = 1.3375;
/// The real pupil's and iris's distance from the eye's center (mm): where they are for the cornea
/// to show them, looking straight on, at the entrance pupil (`pupil_distance_mm`): 9.84 mm for Le
/// Grand's 10.4.
[[nodiscard]] double real_pupil_distance_mm(const EyeShape& shape);
/// How much the cornea magnifies the real pupil's plane, looking straight on: 1.13 for Le Grand's.
[[nodiscard]] double cornea_magnification(const EyeShape& shape);
/// The camera's ray through (x, y) refracted at the cornea of `eye` turned so its pupil's axis is
/// `axis`: where it enters (`at`) and its direction inside (`inside`, unit). False when it misses
/// the cornea's cap (`whole`: its sphere, past the cap, as if the sclera were clear).
bool eye_ray_into_cornea(const Eye3D& eye, const Vec3& axis, double x, double y, Vec3& at, Vec3& inside,
                         bool whole = false);
/// The pupil's axis (unit) for the pupil seen at (x, y) through the cornea: the real pupil
/// (real_pupil_distance_mm) on the camera's ray as the cornea of the eye with that axis bends it.
/// False when no axis puts it there.
bool eye_pupil_axis_through_cornea(const Eye3D& eye, double x, double y, Vec3& axis);
/// Where the point `p` (the eye's frame, behind the cornea) shows when the pupil's axis is `axis`:
/// the camera's ray whose refraction at the cornea passes through it. `x`, `y` in: where to start
/// (the point seen straight is near); out: where it shows. False when it doesn't settle, or the ray
/// misses the cornea's cap (`whole`: its sphere, past the cap: where a point the limbus hides
/// would show were the sclera clear).
bool eye_show_through_cornea(const Eye3D& eye, const Vec3& axis, const Vec3& p, double& x, double& y,
                             bool whole = false);
/// One eye of the eye model's values (`oi/eye/model`, PLUGINS-SPEC 8.5.3): the eye, in the head's
/// frame as its calibration found it, through the camera as the model has it. False if they aren't
/// an eye's (no old forms).
bool eye_3d_from_model(const nlohmann::json& eye_values, Eye3D& eye);
/// The eye seen orthographically about where it is: its center's image, the camera's direction and
/// roll as seen from it, and the gain at the pupil, the eye looking at the camera; `mm_per_px` the
/// pixel size there. What a plugin's signal (8.8.2) and the steps not yet through the lens read.
[[nodiscard]] EyeGeometry orthographic_view(const Eye3D& eye, double& mm_per_px);

/// The camera's image axes in the head frame: image right, image down, and toward the camera.
struct EyeCameraAxes {
  Vec3 right, down, toward;
};
[[nodiscard]] EyeCameraAxes eye_camera_axes(const EyeCamera& c);
/// The camera whose axes are `axes` (`toward` unit; any part of `right` along it doesn't count):
/// eye_camera_axes the other way.
[[nodiscard]] EyeCamera eye_camera_of_axes(const EyeCameraAxes& axes);
/// The camera `model` turned as the camera seen from the eye turned from `from` to `to`: its axes turned by the one rotation that takes `from`'s to `to`'s, whatever the angles
/// (PLUGINS-SPEC 8.12 part 5). `to` when `model` is `from`; `model` when `from` is `to`.
[[nodiscard]] EyeCamera camera_turned(const EyeCamera& model, const EyeCamera& from, const EyeCamera& to);
/// `rig` placed so that an eye at `eye` (the rig's frame) sees it as `seen`: `distance` mm away in that
/// direction, looking at the eye's center, its image turned as `seen` says.
/// What camera_from_globe gives back from its pose.
[[nodiscard]] CameraRig camera_seen_as(CameraRig rig, const Vec3& eye, double distance, const EyeCamera& seen);


class Models;
struct Model;
/// The width a model was made with, for eye `eye`: `iris_mm` beside the pixel size it gave, in that
/// eye's values (the eye model, sam.gaze.iris) or its group's (an average eye's map). NaN when it wasn't
/// made with one (a regression's grid, an average eye scaled by the rig).
[[nodiscard]] double model_iris_mm(const Model& m, int eye);
/// The width a calibration other than the eye model uses for eye `eye` (sam.gaze.iris, an average eye's
/// map): the eye model's in effect, so the models share one ruler, else the typical width.
[[nodiscard]] double iris_width(const Models& models, int eye);
/// The iris's radius in eye `eye`'s image from camera `camera` (px): the largest pupil that image can
/// show, how far the pupil step looks. Half the eye model's iris_px when a calibration found this eye
/// in this camera (the eye's first view's, the one it models: `eye_model`, the one the step reads)
/// and it knows how the iris looks; else the width a calibration uses (iris_width) over the pixel
/// size at the pupil, the eye model's or the camera's (the cameras' model `rig`) where eyes usually
/// are. NaN when none is known.
[[nodiscard]] double iris_radius_px(const SampleBlock& sample, const SettingsSnapshot& s, const Models& models,
                                    const Model* eye_model, const Rig& rig, int eye, int camera);

/// Camera `rig` as its settings say (PLUGINS-SPEC 8.14): where it is and how it's turned in the
/// rig's frame (x forward, y right, z down, from the point between the eyes), and its lens; the lens not
/// `known` when the rig doesn't give the sensor's size. Its image is the frames' as the pipeline sees
/// them: a mirror's flip is undone in them (PLUGINS-SPEC 8.9), so the camera is a plain one.
[[nodiscard]] Camera rig_camera(const CameraRig& rig);
/// Where an eye's center of rotation is, in the frame `camera` is in, from where it shows in the
/// camera's image (full-sensor px): on that line of sight, as far forward as `forward_x` (the
/// head's distance, as the rig says). False when the lens isn't known or the line runs along that
/// plane.
bool eye_center_from_image(const Camera& camera, double x, double y, double forward_x, Vec3& center);
/// The camera seen from an eye whose center is at `center`: its direction (Fick, deg, + to the
/// subject's right and up) and distance (mm).
void camera_seen_from(const Camera& camera, const Vec3& center, double& azimuth, double& elevation, double& distance);
/// The camera seen from the eye along `toward` (unit, from the eye to the camera), its image's right along
/// `right` (any part along `toward` doesn't count): what eye_camera_axes gives back.
[[nodiscard]] EyeCamera camera_seen_along(const Vec3& toward, const Vec3& right);
/// `v` turned as the axes `from` turned into `to` (each the camera's toward, right and down, one handedness):
/// to · fromᵀ · v, a proper rotation.
[[nodiscard]] Vec3 turned_as(const EyeCameraAxes& from, const EyeCameraAxes& to, const Vec3& v);
/// The camera at `camera` seen from a globe at `globe`, both in one frame (the head's, PLUGINS-SPEC 8.12
/// part 5): its direction, distance and roll, so that eye_camera_axes gives back the pose's own image axes,
/// The one way the fits and the globe each frame see the camera. False when they coincide.
bool camera_from_globe(const Camera& camera, const Vec3& globe, EyeCamera& out, double& distance);

/// The eye's values in the eye model (PLUGINS-SPEC 8.5.3): the eye and the camera as the model has
/// it, in the head's frame as its calibration found it.
[[nodiscard]] nlohmann::json eye_3d_json(const Eye3D& eye);

/// The lights the glints are from, in the eye's frame: the rig's; none, a light at the camera.
[[nodiscard]] std::vector<Vec3> lights_or_camera(std::vector<Vec3> lights, const Camera& camera);

/// The first glint as the eye shows it with the pupil's axis `axis` (head frame): of the lights'
/// reflections, the nearest to (gx, gy), the glint seen. False when none reaches the camera (or, with `cap`,
/// is on the cornea).
bool nearest_glint(const Eye3D& eye, const Vec3& axis, const std::vector<Vec3>& lights, double gx, double gy, double& x, double& y, bool cap = true);

/// The pupil's axis (head frame, unit) whose pupil and first glint show the pupil-to-glint vector
/// seen (the pupil at (px, py), the glint at (gx, gy)): Newton's method from the pupil's own axis, the
/// light the glint's the one nearest it there. False when it doesn't settle.
bool pupil_axis_from_vector(const Eye3D& eye, const std::vector<Vec3>& lights, double px, double py, double gx, double gy, Vec3& axis);

/// The eye's orientation (head frame) from its pupil's axis (head frame): alpha fixed in it,
/// Listing's law's about the line of sight, and the torsion measured, when it is, in the camera's
/// frame (the head's as it stood against the camera at the calibration, `turn` from there to now;
/// PLUGINS-SPEC 8.5.1) turned into the head's.
[[nodiscard]] Quaternion orientation_from_axis(const Vec3& axis, const Eye3D& eye, double torsion, const Quaternion& turn);

/// Turns the camera about the eye's center so that the line of sight straight ahead shows the pupil
/// at (x, y): a placement's zero (PLUGINS-SPEC 8.8.1). The camera's direction as seen from the eye
/// (azimuth, elevation) is what turns, its roll as seen from there kept; the eye's center stays where
/// it shows. Newton's method; false if no direction does.
bool aim_at_zero(Eye3D& eye, double x, double y);


/// What an eye's camera gives the calibrations (PLUGINS-SPEC 8.9): the camera seen from that eye,
/// the size of a pixel at the eye (at the default eye model's pupil), and how far the camera is.
struct EyeView {
  int camera = -1;
  EyeCamera camera_place;
  double mm_per_px = 0.0;
  double distance = 0.0;  ///< mm, from the eye's center of rotation.
  /// Where this eye is (head frame, from the point between the eyes): where eyes usually are, or
  /// where a calibration found it; and its camera, the rig's: what turns where the eye is in the
  /// image into where it is in the rig (PLUGINS-SPEC 8.12).
  Vec3 place;
  Camera rig_camera;
};
/// A camera of the rig as an eye at `place` (the rig's frame) sees it: its direction, distance and
/// pixel size, from its pose.
[[nodiscard]] EyeView eye_view(const CameraRig& rig, const Vec3& place);
/// Eye `eye` (0 left, 1 right) where a typical head's is (the head model's default), whether the
/// camera sees one eye or both.
[[nodiscard]] EyeView eye_view(const CameraRig& rig, int eye);
/// Eye `eye` as this sample's views show it: the camera of its first view, its part of the cameras'
/// model `rig` (a camera that also shows the other eye sees both). False if the eye has no view.
bool eye_view_of(const SampleBlock& sample, const Rig& rig, int eye, EyeView& out);
/// Eye `eye` as camera `camera` sees it, one of its views': where the head model `head_model` has
/// it (where its calibration found it, PLUGINS-SPEC 8.14), else where a typical head's is.
[[nodiscard]] EyeView eye_view_in(const Rig& rig, int eye, int camera, const Model* head_model = nullptr);

class ModelStore;
// The head's pose (PLUGINS-SPEC 8.12 part 4) is rig_from_head: where the point between the eyes is
// and how the head is turned, in the rig's frame, as the setup's head step gives them (oi.head.fixed,
// oi.head.sensor: oi/head/position, oi/head/orientation). The slip of what's on the head (decision
// 15), the cameras and lights fixed to it moved as one against it, is a pose in the head's frame,
// from where they were to where they are: turned about the point between the eyes, then moved.
/// Where an eye's globe (its center of rotation) is and shows in one view (PLUGINS-SPEC 8.12 part
/// 4): the one way the pipeline finds the eye's center.
struct GlobeInView {
  bool known = false;       ///< Something places it: a calibration, or the rig's camera pose for the default eye.
  bool calibrated = false;  ///< From a calibration (oi/eye/model); false: the default eye model, never the gaze estimate.
  bool in_3d = false;       ///< Its place is known (the camera's pose is): `in_head` and `lights` are set.
  Vec3 in_head;             ///< mm, the head's frame (x forward, y right, z down, from the point between the eyes).
  Point image;              ///< px, where its center shows.
  EyeCamera camera;         ///< The camera's direction from it, and its roll as seen from it.
  double camera_distance_mm = kNaN;
  /// At the pupil, the eye looking at the camera: the calibration's in its own camera, as far as
  /// the camera has come nearer or gone since; the rig's elsewhere.
  double mm_per_px = kNaN;
  std::vector<Vec3> lights;  ///< The rig's lights from the globe, mm, the head's axes.
  /// The pupil-to-glint vector the eye here shows looking at its camera, with the light nearest
  /// it (px): how the vector moves when the globe does. NaN without the rig's lights.
  Point vector_zero{kNaN, kNaN};
  /// How the camera has moved in the head's frame since the calibration found the head (the head
  /// moving before cameras on the world, goggles slipping): what takes the camera's frame (the
  /// head's as it stood against the camera then) to the head's now. None when nothing has moved.
  Pose camera_moved;
  /// The camera now, in the head's frame (its lens the rig's).
  Camera camera_in_head;
};
/// The head at `at` (rig_from_head) moved by a slip (oi/head/slip, PLUGINS-SPEC 8.12 part 4): the
/// point between the eyes `left_mm` left and `up_mm` up, and turned `roll_deg` about the head's
/// forward axis (right ear down +), in the rig's frame. For cameras on the world: the head moved
/// against them.
[[nodiscard]] Pose head_slipped(const Pose& at, double left_mm, double up_mm, double roll_deg);
/// The same slip as what's on the head moving against the head the calibration found (`found`), the
/// other way, in the head's frame: for cameras on the head.
[[nodiscard]] Pose cameras_slipped(const Pose& found, double left_mm, double up_mm, double roll_deg);

/// The head the eye model's calibration found (its `head`: sideways, up, roll, in its values), in the
/// rig's frame; where the rig expects the head when it has none (one eye placed).
[[nodiscard]] Pose calibrated_head(const nlohmann::json& eye_model_values);
/// The eyes' places (eye_places: the rig's frame, the head as the calibration found it, `found`) with
/// the head now at `head`, the head step's pose this frame (PLUGINS-SPEC 8.12 part 4): moved with
/// it, each eye whose camera is on the world (`on_world`); as found, each whose camera is on the head,
/// which carries it as a headset carries its display. The slip comes after (eyes_in_world).
[[nodiscard]] std::array<Vec3, kEyeCount> eyes_with_head_pose(const std::array<Vec3, kEyeCount>& places,
                                                              const Pose& found, const Pose& head,
                                                              const std::array<bool, kEyeCount>& on_world);

/// What globe_in_view works out once per view, settings and eye model (globe_setup), so where the
/// globe shows can be worked out every frame cheaply (globe_now) with the head and the slip.
struct GlobeSetup {
  bool known = false;
  bool calibrated = false;
  bool in_3d = false;
  bool model_camera = false;  ///< The camera the eye model was made with (the eye's first view's).
  GlobeInView flat;          ///< Calibrated without the camera's pose: where it shows, not where it is.
  Vec3 in_head;              ///< The globe in the head's frame.
  Pose found;                ///< The head the calibration found, rig_from_head (the default: the rig's).
  Camera camera;             ///< The rig's camera, in the rig's frame.
  CameraRig rig;
  /// The eye in 3D: the eye model's (the head's frame as its calibration found it, its camera the
  /// model's); else the default eye's (a typical eye at `in_head`, the rig's camera). Its shape the
  /// model's, or the default's, also without the camera's pose.
  Eye3D eye;
  double model_mm_per_px = kNaN;  ///< The calibration's, in its own camera; NaN elsewhere.
  std::vector<Vec3> lights;  ///< The rig's, in its frame.
  bool lights_head_fixed = true;
};
/// Eye `eye`'s globe as camera `camera` sees it: the eye model's place and shape, projected through
/// this camera (the model's own pixel size in its own camera, the rig's elsewhere); calibrated
/// without the camera's pose, only in its own camera. False when nothing places it there. Before a calibration the eye is
/// `default_eye` (a population's typical eye: `EyePopulation::typical_eye`) when given, else Le Grand's.
bool globe_setup(const SampleBlock& sample, const Rig& rig, const Model* model, const Model* head_model, int eye,
                 int camera, GlobeSetup& out, const Eye3D* default_eye = nullptr);
/// Where the globe of `setup` shows now, with the head's pose (cameras on the world; none: where the
/// calibration found the head) and the slip (cameras on the head). Reuses `out`'s room for the
/// lights (nothing allocated once warmed up).
bool globe_now(const GlobeSetup& setup, const Pose* head, const Pose& slip, GlobeInView& out);

/// Where eye `eye`'s globe is and shows in its first view of `sample`. From the eye model in effect
/// when a calibration found this eye (its place in the rig, `place_mm`, taken back into the head's
/// frame through the head the calibration found, `head`), else the default eye model (EyeShape's
/// defaults where the rig says eyes usually are, with the head where the rig expects it). A camera on the
/// world sees it through the head's pose `head` (none: where the calibration found the head); a
/// camera on the head, through its rig pose as seen from the head the calibration found, slipped by
/// `slip`. Lights on the head move with the head (and slip when its cameras are on it too); lights
/// on the world don't. False when nothing places it (no view, or no calibration and no camera pose).
bool globe_in_view(const SampleBlock& sample, const Rig& rig, const Model* model, const Model* head_model, int eye,
                   const Pose* head, const Pose& slip, GlobeInView& out);
/// The same from the first of `samples` that shows the eye; false if none does.
bool eye_view_of(const std::vector<TaggedSample>& samples, const Rig& rig, int eye, EyeView& out);

/// An average eye's linear map at straight ahead: degrees per pixel (row-major: h from x and y,
/// then v), for a point that turns on a sphere of `radius_mm` around the eye's center (the pupil:
/// its distance; P4 − P1 in Le Grand's eye: about 6.5 mm), seen from `camera`. False if the camera
/// can't see it.
bool average_eye_map(const EyeCamera& camera, double radius_mm, double mm_per_px, std::array<double, 4>& deg_per_px);

/// One eye of the eye model (`oi/eye/model`), as a step reads it.
struct ModelEye {
  Eye3D eye;             ///< In the head's frame as its calibration found it, its camera the model's.
  EyeGeometry geometry;  ///< For the pupil itself (not the pupil-to-glint vector).
  double mm_per_px = kNaN;  ///< At the pupil, as its calibration measured it in its camera.
  bool glints = false;      ///< Fitted on the pupil-to-glint vector, whose center isn't the pupil's.
};
/// The eye whose values are `eye_values` (`oi/eye/model`'s, for that eye). False if they aren't an
/// eye's.
bool model_eye(const nlohmann::json& eye_values, ModelEye& out);

/// Where an eye's center shows, so that what `seen` gives for the eye with its center there (px)
/// lands on `target`: Newton's method on the center, from `start`. False when `seen` fails or it
/// doesn't settle.
bool center_for(const Point& target, const Point& start, const std::function<bool(const Point& center, Point& at)>& seen,
                Point& center);
/// Where the globe's center shows, from the pupil and the first glint (PLUGINS-SPEC 8.8.1): the eye
/// `place` puts with its center on the camera's ray through a point of the image (as placing by
/// hand puts it), moved across the image, from right behind the pupil, until its pupil's axis
/// through the pupil found makes the light's reflection (eye_glint; `light` from the eye's center,
/// mm, the head's axes; none: a light at the camera) show where the first glint was found. The
/// first glint is the nearest light's, as everywhere in the eye model. False when no globe shows
/// them so (the light so far off the eye's axis that its reflection would be off the cornea).
bool globe_from_glint(const Point& glint, const Point& pupil, const Vec3* light,
                      const std::function<bool(const Point& center, Eye3D& eye)>& place, Point& center);

/// The outline of an eye of shape `shape` whose iris is `iris_mm` wide: the limbus's plane in front
/// of the center of rotation, where the cornea's sphere is as wide as the iris, and the globe's
/// radius, the sclera's sphere around the center of rotation that meets the cornea there. 10.86 and
/// 12.34 mm for the typical eye and an iris 11.7 mm wide.
struct EyeOutline {
  double limbus_depth_mm = 0.0;
  double limbus_radius_mm = 0.0;
  double globe_radius_mm = 0.0;
};
[[nodiscard]] EyeOutline eye_outline(const EyeShape& shape, double iris_mm);

/// The ellipse a circle in 3D makes through `camera`'s pinhole (exactly: a circle's image is a
/// conic), its center, unit normal and radius in the camera's frame of reference; full axes, the
/// angle from +x toward +y in degrees. False when the circle isn't wholly in front of the camera,
/// is seen edge on, or the lens isn't known.
bool circle_in_image(const Camera& camera, const Vec3& center, const Vec3& normal, double radius, Ellipse& out);

/// The outline of the sphere about `center` of radius `radius` through `camera`'s pinhole: the
/// circle where its rays graze it, as circle_in_image shows it. False with the camera inside it.
bool sphere_in_image(const Camera& camera, const Vec3& center, double radius, Ellipse& out);

/// A pinhole as a sphere overlay mark has it: a point (x, y, z) of the camera's frame (x right, y
/// down, z forward) shows at (cx + fx x/z, cy + fy y/z).
struct GridLens {
  double fx = 0.0, fy = 0.0, cx = 0.0, cy = 0.0;
};
/// How a sphere overlay mark is drawn (PLUGINS-SPEC 10), for any interface: the sphere about
/// `center` (the camera's frame, mm) of radius `radius`, its own axes `turn`, through `lens`; a grid
/// fixed in it between `from_deg` and `to_deg` off its +x axis, its meridians every `step_deg` about
/// that axis and its parallels every `step_deg` from `from_deg`, where they face the camera.
/// Polylines in image px, a point every `sample_deg` at most along each one's own arc, its ends
/// exactly where it passes behind the sphere.
[[nodiscard]] std::vector<std::vector<Point>> sphere_grid(const Vec3& center, const Quaternion& turn, double radius,
                                                          double from_deg, double to_deg, double step_deg,
                                                          double sample_deg, const GridLens& lens);

/// The ellipse nearest `points` (at least 6; least squares on the conic through them), and how far
/// the farthest is from it (px, along the ray from its center). False when they show no ellipse.
bool ellipse_through(std::span<const Point> points, Ellipse& out, double& worst_px);

/// The 3D eye model on its camera's image (PLUGINS-SPEC 8.5.3), as an interface draws it (the `eye`
/// mark, PLUGINS-SPEC 10; nothing of it is in the sample): its center of rotation, the globe's
/// outline, the iris's edge on its own plane as the cornea shows it, and the globe and the cornea
/// in the camera's frame for their grids (sphere_grid): the globe's from the limbus back, the
/// cornea's over its cap, its sphere's part outside the globe's (the two meet at the limbus, which
/// has no ring of its own).
struct EyeInImage {
  /// Points round the iris's edge, for the arcs of it seen.
  static constexpr int kIrisPoints = 16;
  Point center;
  /// The pupil (the entrance pupil, as the model has it seen) and the cornea's apex, on the pupil's
  /// axis in 3D: on the image one over the other only when the eye faces the camera, the apex
  /// farther out the more it turns away (3.1 mm in front of the pupil in the default eye).
  Point pupil, apex;
  Ellipse globe;
  /// The iris's edge as it shows: the limbus, white to white, on the cornea's outer surface, seen
  /// straight (limbus_in_image): an exact ellipse (PLUGINS-SPEC 8.13).
  Ellipse iris;
  /// The arcs of it seen, on the ellipse's own parameter from its major axis (deg, from < to, to up
  /// to from + 360): one, 0 to 360, when all of it shows; none when none does. Turned far from the
  /// camera, the globe hides its far side.
  struct Arc {
    double from = 0.0, to = 360.0;
  };
  static constexpr int kMaxArcs = 4;
  std::array<Arc, kMaxArcs> iris_seen{};
  int iris_arcs = 1;
  Quaternion turn;              ///< The eye's own axes, the camera's frame: x its pupil's axis, y its right, z its down.
  Vec3 globe_center;            ///< The center of rotation, the camera's frame (mm).
  double globe_radius = 0.0;    ///< mm
  double limbus_deg = 0.0;      ///< The limbus off the pupil's axis, from the globe's center.
  Vec3 cornea_center;           ///< The cornea's sphere's center, the camera's frame (mm).
  double cornea_radius = 0.0;   ///< mm
  double cornea_cap_deg = 0.0;  ///< The limbus off the pupil's axis, from the center of the cornea's vertex sphere (the sphere the eye is drawn with).
  GridLens lens;
};
/// For the eye turned to `orientation` (the head's frame, as oi/eye/orientation: its line of
/// sight and torsion; the pupil's axis alpha from it). False when a part doesn't show (the camera
/// inside a sphere, a circle not wholly in front of the camera) or the lens isn't known.
bool eye_in_image(const Eye3D& eye, const Quaternion& orientation, EyeInImage& out);

/// The limbus (the iris's visible edge, white to white: where the cornea meets the sclera, on its
/// outer surface, so seen straight, with no refraction) through the camera, the eye turned to
/// `orientation`: the circle's ellipse (circle_in_image). False when it doesn't show.
bool limbus_in_image(const Eye3D& eye, const Quaternion& orientation, Ellipse& out);
/// How wide the iris looks in the image (px): the limbus's ellipse's major axis, the eye looking
/// straight ahead (limbus_in_image), the definition of Eye3D::iris_px (PLUGINS-SPEC 8.13). NaN when
/// it doesn't show.
[[nodiscard]] double iris_width_px(const Eye3D& eye);
/// The iris's true width (mm) that looks `iris_px` wide through `eye`, everything else about the eye
/// as it is (iris_width_px's inverse). NaN when no width from 1 mm to the cornea's reach does.
[[nodiscard]] double iris_mm_showing(const Eye3D& eye, double iris_px);
/// With the eye's iris_px known, its iris_mm made what shows it (iris_mm_showing): after anything
/// that moves or sizes the eye. False when no width shows it (iris_mm left as it was); true with
/// iris_px unknown (nothing to keep).
bool keep_iris(Eye3D& eye);

}  // namespace oi
