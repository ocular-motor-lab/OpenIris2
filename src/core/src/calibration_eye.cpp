// The eye model (PLUGINS-SPEC 8.5): gaze from a model of the eye, calibrated with one target or
// several.
#include "openiris/eye_model.hpp"
#include "openiris/globe.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <map>
#include <vector>

#include "openiris/calibration.hpp"
#include "openiris/eye_model_signal.hpp"
#include "openiris/head_angles.hpp"
#include "openiris/rig.hpp"

namespace oi {

using Json = nlohmann::json;

namespace {

constexpr double kRad = 3.14159265358979323846 / 180.0;

struct V3 {
  double x, y, z;
};
double dot(const V3& a, const V3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

V3 fick(double h_deg, double v_deg) {
  const double ch = std::cos(h_deg * kRad), sh = std::sin(h_deg * kRad);
  const double cv = std::cos(v_deg * kRad), sv = std::sin(v_deg * kRad);
  return {cv * ch, -cv * sh, sv};  // h to the subject's right is -y
}

V3 unit(const V3& v) {
  const double n = std::sqrt(dot(v, v));
  return n > 0 ? V3{v.x / n, v.y / n, v.z / n} : v;
}

/// An eye of shape `shape`, its center of rotation at `center` (head frame, mm), its optical axis
/// along the unit `axis` (straight ahead by default), as the rig's camera `pose` shows it: its
/// center, its pupil and the reflection of the light at `light` on its cornea, full-sensor px.
struct EyeImagePoints {
  double cx = 0, cy = 0, px = 0, py = 0, gx = 0, gy = 0;
};
bool eye_image_points(const RigCameraPose& pose, const EyeShape& shape, const V3& light, const V3& center,
                      EyeImagePoints& out, const V3& axis = {1.0, 0.0, 0.0}) {
  const V3 lens = {pose.position.x, pose.position.y, pose.position.z};
  const double c = shape.cornea_offset_mm;
  const V3 cornea = {center.x + c * axis.x, center.y + c * axis.y, center.z + c * axis.z};
  const double r = shape.cornea_radius_mm;
  // The law of reflection: the cornea's normal at the glint halves the directions to the light and to
  // the camera, from the glint. From the cornea's center first, then from where that puts the glint.
  const V3 a = unit({light.x - cornea.x, light.y - cornea.y, light.z - cornea.z});
  const V3 b = unit({lens.x - cornea.x, lens.y - cornea.y, lens.z - cornea.z});
  V3 n = unit({a.x + b.x, a.y + b.y, a.z + b.z});
  V3 glint = {cornea.x + r * n.x, cornea.y + r * n.y, cornea.z + r * n.z};
  for (int i = 0; i < 5; ++i) {
    const V3 to_light = unit({light.x - glint.x, light.y - glint.y, light.z - glint.z});
    const V3 to_lens = unit({lens.x - glint.x, lens.y - glint.y, lens.z - glint.z});
    n = unit({to_light.x + to_lens.x, to_light.y + to_lens.y, to_light.z + to_lens.z});
    glint = {cornea.x + r * n.x, cornea.y + r * n.y, cornea.z + r * n.z};
  }
  const double rp = shape.pupil_distance_mm;
  return rig_project(pose, {.x = center.x, .y = center.y, .z = center.z}, out.cx, out.cy) &&
         rig_project(pose, {.x = center.x + rp * axis.x, .y = center.y + rp * axis.y, .z = center.z + rp * axis.z}, out.px,
                     out.py) &&
         rig_project(pose, {.x = glint.x, .y = glint.y, .z = glint.z}, out.gx, out.gy);
}

/// The camera's axes in the head frame: image right, image down, and toward the camera.
struct CameraAxes {
  V3 right, down, toward;
};

CameraAxes camera_axes(const EyeCamera& c) {
  const double ca = std::cos(c.azimuth * kRad), sa = std::sin(c.azimuth * kRad);
  const double ce = std::cos(c.elevation * kRad), se = std::sin(c.elevation * kRad);
  // The rotation that takes straight ahead to the camera's direction, applied to the axes of a
  // camera straight ahead: image right is the subject's left (or right, through a mirror), image
  // down is down.
  const V3 toward = fick(c.azimuth, c.elevation);
  const double s = c.direct_view ? 1.0 : -1.0;
  const V3 right0{s * sa, s * ca, 0.0};
  const V3 down0{se * ca, -se * sa, -ce};
  // The image turned clockwise as displayed (y down): image right turns toward image down.
  const double cr = std::cos(c.roll * kRad), sr = std::sin(c.roll * kRad);
  return {{cr * right0.x - sr * down0.x, cr * right0.y - sr * down0.y, cr * right0.z - sr * down0.z},
          {sr * right0.x + cr * down0.x, sr * right0.y + cr * down0.y, sr * right0.z + cr * down0.z},
          toward};
}

/// The camera seen from the eye along `toward` (unit, from the eye to the camera), its image's
/// right along `right` (any part along `toward` doesn't count), through a mirror unless `direct`:
/// what camera_axes gives back.
EyeCamera camera_seen_along(const V3& toward, const V3& right, bool direct) {
  EyeCamera c;
  c.direct_view = direct;
  c.elevation = std::asin(std::clamp(toward.z, -1.0, 1.0)) / kRad;
  c.azimuth = std::atan2(-toward.y, toward.x) / kRad;  // to the subject's right is -y
  // Its image's right against a level camera's there, both square to `toward`.
  const CameraAxes level = camera_axes(EyeCamera{c.azimuth, c.elevation, 0.0, direct});
  c.roll = std::atan2(-dot(right, level.down), dot(right, level.right)) / kRad;
  return c;
}

/// `v` turned as the axes `from` turned into `to` (each the camera's toward, right and down, one
/// handedness): to · fromᵀ · v, a proper rotation.
V3 turned_as(const CameraAxes& from, const CameraAxes& to, const V3& v) {
  const double a = dot(from.toward, v), b = dot(from.right, v), c = dot(from.down, v);
  return {a * to.toward.x + b * to.right.x + c * to.down.x, a * to.toward.y + b * to.right.y + c * to.down.y,
          a * to.toward.z + b * to.right.z + c * to.down.z};
}

Vec3 into_head(const HeadPose& h, const Vec3& p);
RigCameraPose pose_in_head(const RigCameraPose& p, const HeadPose& h);

/// The camera at `camera` seen from a globe at `globe`, both in one frame (the head's, PLUGINS-SPEC
/// 8.12 part 5): its direction (Fick, deg, + to the subject's right and up), its distance (mm), and
/// its roll, from its image's right squared to the line to it against a level camera's there
/// (camera_axes), so that camera_axes gives back the pose's own image axes, a mirror's included.
/// The one way the fits and the globe each frame see the camera. False when they coincide.
bool camera_from_globe(const RigCameraPose& camera, const Vec3& globe, bool direct, EyeCamera& out, double& distance) {
  const V3 rel{camera.position.x - globe.x, camera.position.y - globe.y, camera.position.z - globe.z};
  const double d = std::sqrt(dot(rel, rel));
  if (!(d > 0)) return false;
  distance = d;
  out = camera_seen_along({rel.x / d, rel.y / d, rel.z / d}, {camera.right.x, camera.right.y, camera.right.z}, direct);
  return true;
}

/// A target shown at `at` (Fick, from the point between the eyes, on the screen at `distance`), as
/// an eye at `place` (the rig's frame) sees it in the frame of a head at `head` (PLUGINS-SPEC 8.12
/// parts 3 and 5): the eye's own direction to it, turned into the head's axes, as gaze is measured.
Target target_in_head(const Target& at, const Vec3& place, double distance, const HeadPose& head) {
  const Target t = eye_target(at, place, distance);
  const Vec3 d = rotate(quaternion_inverse(head.orientation), fick_direction(t.h, t.v));
  return {.h = std::atan2(-d.y, d.x) / kRad, .v = std::asin(std::clamp(d.z, -1.0, 1.0)) / kRad};
}
Target turned_into(const Target& t, const HeadPose& head);

double median(std::vector<double> v) {
  if (v.empty()) return kNaN;
  const auto mid = v.begin() + static_cast<std::ptrdiff_t>(v.size() / 2);
  std::nth_element(v.begin(), mid, v.end());
  return *mid;
}

const char* eye_key(int e) { return e == 0 ? "left" : "right"; }

/// Solves the n × n system a·x = b (row-major), partial pivoting. False if singular.
bool solve(std::vector<double> a, std::vector<double> b, std::vector<double>& x) {
  const std::size_t n = b.size();
  for (std::size_t c = 0; c < n; ++c) {
    std::size_t pivot = c;
    for (std::size_t r = c + 1; r < n; ++r) {
      if (std::abs(a[r * n + c]) > std::abs(a[pivot * n + c])) pivot = r;
    }
    if (std::abs(a[pivot * n + c]) < 1e-14) return false;
    if (pivot != c) {
      for (std::size_t k = 0; k < n; ++k) std::swap(a[c * n + k], a[pivot * n + k]);
      std::swap(b[c], b[pivot]);
    }
    for (std::size_t r = c + 1; r < n; ++r) {
      const double f = a[r * n + c] / a[c * n + c];
      for (std::size_t k = c; k < n; ++k) a[r * n + k] -= f * a[c * n + k];
      b[r] -= f * b[c];
    }
  }
  x.assign(n, 0.0);
  for (std::size_t i = n; i-- > 0;) {
    double s = b[i];
    for (std::size_t k = i + 1; k < n; ++k) s -= a[i * n + k] * x[k];
    x[i] = s / a[i * n + i];
  }
  return true;
}

// ---- The polynomial correction, in gaze angles ----

constexpr double kCorrectionScale = 20.0;  // deg: angles are divided by it, for a well-conditioned fit

/// The correction's terms at (h, v): 1, x, y, then xy, x², y² for a second-order fit.
void correction_terms(double h, double v, int n, double* t) {
  const double x = h / kCorrectionScale, y = v / kCorrectionScale;
  const double all[6] = {1.0, x, y, x * y, x * x, y * y};
  for (int k = 0; k < n; ++k) t[k] = all[k];
}

/// Least squares: rows of `n` terms → values.
bool least_squares(const std::vector<std::array<double, 6>>& rows, const std::vector<double>& values, int n,
                   std::vector<double>& out) {
  const auto un = static_cast<std::size_t>(n);
  std::vector<double> a(un * un, 0.0), b(un, 0.0);
  for (std::size_t r = 0; r < rows.size(); ++r) {
    for (std::size_t i = 0; i < un; ++i) {
      for (std::size_t j = 0; j < un; ++j) a[i * un + j] += rows[r][i] * rows[r][j];
      b[i] += rows[r][i] * values[r];
    }
  }
  return solve(a, b, out);
}

// ---- The plugin ----

/// One target's median input for one eye.
struct Observation {
  double h = 0, v = 0;  // the target, as this eye sees it
  double x = 0, y = 0;  // the pupil (or pupil-to-glint vector), px
  Target at;            // the target as shown, from the point between the eyes
};

/// A direction (Fick, deg) in the rig's frame, in the axes of the head at `head`.
Target turned_into(const Target& t, const HeadPose& head) {
  const Vec3 d = rotate(quaternion_inverse(head.orientation), fick_direction(t.h, t.v));
  return {.h = std::atan2(-d.y, d.x) / kRad, .v = std::asin(std::clamp(d.z, -1.0, 1.0)) / kRad};
}

/// Each observation's target as the core worked it out for this eye (the rig's frame), in the axes
/// of the head at `head`: before the fit has found where the eye is.
void turn_into_head(std::vector<Observation>& obs, const HeadPose& head) {
  for (auto& o : obs) {
    const Target t = turned_into({o.h, o.v}, head);
    o.h = t.h;
    o.v = t.v;
  }
}

/// Each observation's target as an eye at `place` sees it, on the screen at `distance`, in the frame
/// of the head at `head` (PLUGINS-SPEC 8.12, parts 3 and 5).
void aim(std::vector<Observation>& obs, const Vec3& place, double distance, const HeadPose& head) {
  for (auto& o : obs) {
    const Target t = target_in_head(o.at, place, distance, head);
    o.h = t.h;
    o.v = t.v;
  }
}

/// The parameters a fit with several targets adjusts, with what they start from.
struct Parameters {
  double cx = 0, cy = 0;
  double pupil_distance = EyeShape{}.pupil_distance_mm;  ///< The eye's size.
  double azimuth = 0, elevation = 0, roll = 0, kappa_h = 0, kappa_v = 0;
  static constexpr int kCount = 8;
  double& operator[](int i) {
    double* p[kCount] = {&cx, &cy, &pupil_distance, &azimuth, &elevation, &roll, &kappa_h, &kappa_v};
    return *p[i];
  }
  /// The eye's shape at any size (scaled to the pupil's distance): the default's, or with the cornea
  /// a calibration measured.
  EyeShape proportions;
  /// How far the first glint moves against the cornea's center, as the rig's light and camera show
  /// this eye (slip_geometry): what the pupil-to-glint vector shows of the eye's size is
  /// pupil distance − glint_shift × cornea offset.
  double glint_shift = 1.0;
  [[nodiscard]] EyeShape shape() const { return proportions.scaled_to(pupil_distance); }
};

/// The glint shift `p`'s eye has as `view` shows it with the rig's `lights`.
void seen_by(Parameters& p, const EyeView& view, const std::vector<RigLight>& lights) {
  p.glint_shift = slip_geometry(view, lights, p.shape()).glint_shift;
}

/// The default eye model, and where the rig says the camera is.
Parameters start(int e, const EyeView& view, const std::vector<RigLight>& lights) {
  Parameters p;
  p.azimuth = view.camera_place.azimuth;
  p.elevation = view.camera_place.elevation;
  p.roll = view.camera_place.roll;
  // Nasal: to the subject's right for the left eye.
  p.kappa_h = e == 0 ? kTypicalKappaNasalDeg : -kTypicalKappaNasalDeg;
  seen_by(p, view, lights);
  return p;
}

EyeGeometry geometry(const Parameters& p, double mm_per_px, bool glints, bool direct) {
  const EyeShape shape = p.shape();
  EyeGeometry g;
  g.center_x = p.cx;
  g.center_y = p.cy;
  g.gain = (shape.pupil_distance_mm - (glints ? p.glint_shift * shape.cornea_offset_mm : 0.0)) / mm_per_px;
  g.camera = {p.azimuth, p.elevation, p.roll, direct};
  g.kappa_h = p.kappa_h;
  g.kappa_v = p.kappa_v;
  return g;
}

/// Puts the eye in the image so that the line of sight at (h, v) shows the pupil at (x, y).
bool place(Parameters& p, double mm_per_px, bool glints, bool direct, const Observation& o) {
  p.cx = p.cy = 0.0;
  double x = 0, y = 0;
  if (!eye_project(geometry(p, mm_per_px, glints, direct), o.h, o.v, x, y)) return false;
  p.cx = o.x - x;
  p.cy = o.y - y;
  return true;
}

/// One eye's values; `iris_mm`: the iris's true width it was made with (PLUGINS-SPEC 8.13), beside
/// the pixel size.
Json encode(const Parameters& p, double mm_per_px, double iris_mm, bool glints, bool direct, const Json& fitted) {
  Json v = {{"input", glints ? "pupil-glint" : "pupil"},
            {"center_px", {{"x", p.cx}, {"y", p.cy}}},
            {"mm_per_px", mm_per_px},
            {"iris_mm", iris_mm},
            {"camera", {{"azimuth", p.azimuth}, {"elevation", p.elevation}, {"roll", p.roll}, {"direct_view", direct}}},
            {"kappa_deg", {{"h", p.kappa_h}, {"v", p.kappa_v}}},
            {"fitted", fitted}};
  v.update(eye_shape_json(p.shape()));
  return v;
}

/// False when `v` isn't an eye: its center, its shape, its pixel size and the width it was made with
/// are needed. The glint shift isn't the model's: the rig's (seen_by), where the vector is read.
bool decode_eye(const Json& v, Parameters& p, double& mm_per_px, double& iris_mm, bool& glints, bool& direct) {
  if (!v.is_object() || !v.contains("center_px")) return false;
  iris_mm = v.value("iris_mm", 0.0);
  if (!(iris_mm > 0) || !eye_shape_from_json(v, p.proportions)) return false;
  glints = v.value("input", "pupil") == "pupil-glint";
  p.cx = v["center_px"].value("x", 0.0);
  p.cy = v["center_px"].value("y", 0.0);
  p.pupil_distance = p.proportions.pupil_distance_mm;
  mm_per_px = v.value("mm_per_px", 0.07);
  const Json& c = v.contains("camera") ? v["camera"] : Json::object();
  p.azimuth = c.value("azimuth", 0.0);
  p.elevation = c.value("elevation", 0.0);
  p.roll = c.value("roll", 0.0);
  direct = c.value("direct_view", false);
  const Json& k = v.contains("kappa_deg") ? v["kappa_deg"] : Json::object();
  p.kappa_h = k.value("h", 0.0);
  p.kappa_v = k.value("v", 0.0);
  return mm_per_px > 0;
}

/// A model placed by hand (PLUGINS-SPEC 8.8.1): it lists what the person set.
bool placed_by_hand(const Json& eye_values) { return eye_values.is_object() && eye_values.contains("placed"); }

/// The pupil, or the pupil-to-glint vector, of an eye on a sample. False if unusable; `tracked`
/// says whether the eye's view had a frame.
bool eye_input(const SampleBlock& s, const In<out::PupilCenter>& center, const In<out::Glints>& glints_in, int eye,
               bool glints, double& x, double& y, bool& tracked) {
  const int view = s.layout().view_of(static_cast<Eye>(eye));
  tracked = view >= 0 && s.info.views[static_cast<std::size_t>(view)].tracked;
  if (!tracked) return false;
  const auto c = s.get(center, view);
  if (!c.good()) return false;
  x = c->center.x;
  y = c->center.y;
  if (glints) {
    const auto g = s.get(glints_in, view);
    if (!g || g->glints.count < 1) return false;
    x -= g->glints.items[0].position.x;
    y -= g->glints.items[0].position.y;
  }
  return !std::isnan(x) && !std::isnan(y);
}

// ---- The eye model placed by hand (PLUGINS-SPEC 8.8.1) ----

/// Turns the camera's direction (azimuth and elevation; the roll and the mirror stay) so that the
/// line of sight straight ahead shows the pupil at (x, y): the frame placed on is the subject looking
/// at zero. Newton's method from the rig's direction. False if no direction does.
bool aim_camera(Parameters& p, double mm_per_px, bool direct, double x, double y) {
  constexpr double kStep = 1e-3;  // deg, for the derivatives
  for (int iteration = 0; iteration < 60; ++iteration) {
    double px = 0, py = 0;
    if (!eye_project(geometry(p, mm_per_px, false, direct), 0, 0, px, py)) return false;
    const double rx = px - x, ry = py - y;
    if (std::hypot(rx, ry) < 1e-7) return true;
    double j[4];  // dx/daz, dx/del, dy/daz, dy/del
    for (int k = 0; k < 2; ++k) {
      Parameters plus = p, minus = p;
      (k == 0 ? plus.azimuth : plus.elevation) += kStep;
      (k == 0 ? minus.azimuth : minus.elevation) -= kStep;
      double ax = 0, ay = 0, bx = 0, by = 0;
      if (!eye_project(geometry(plus, mm_per_px, false, direct), 0, 0, ax, ay) ||
          !eye_project(geometry(minus, mm_per_px, false, direct), 0, 0, bx, by)) {
        return false;
      }
      j[k] = (ax - bx) / (2 * kStep);
      j[2 + k] = (ay - by) / (2 * kStep);
    }
    const double det = j[0] * j[3] - j[1] * j[2];
    if (std::abs(det) < 1e-12) return false;
    double da = -(j[3] * rx - j[1] * ry) / det;
    double de = -(-j[2] * rx + j[0] * ry) / det;
    const double most = std::max(std::abs(da), std::abs(de));
    if (most > 10) {  // at most 10° a step
      da *= 10 / most;
      de *= 10 / most;
    }
    p.azimuth = std::clamp(p.azimuth + da, -85.0, 85.0);
    p.elevation = std::clamp(p.elevation + de, -85.0, 85.0);
  }
  double px = 0, py = 0;
  return eye_project(geometry(p, mm_per_px, false, direct), 0, 0, px, py) && std::hypot(px - x, py - y) < 1e-3;
}

class EyeModelCalibration : public CalibrationPlugin {
 public:
  EyeModelCalibration() = default;
  /// With a signal a plugin adds (PLUGINS-SPEC 8.8.2): gaze from it, the rest the eye model's.
  EyeModelCalibration(std::string name, std::unique_ptr<EyeModelSignal> signal)
      : name_(std::move(name)), signal_(std::move(signal)) {}

  [[nodiscard]] std::string name() const override { return name_; }

  void declare(Declarations& d) override {
    d.describe("3D eye model", "Gaze from a model of each eye: targets, or placed by hand",
               "Where each eye looks, from a model of the eye: the pupil turning on a sphere around the eye's center, "
               "seen by the camera, and the angle between the pupil's axis and the line of sight. Starts from typical "
               "values: one look at a target is enough for roughly right gaze, and a grid of targets fits the model "
               "to the subject and corrects what's left. After a grid, one target places it again and says how far "
               "off it was (the drift). Or Calibrate by hand, with no targets to look at (videos with no calibration, "
               "eyes that can't look at targets): it holds the frame shown and draws the eye model on each eye, to drag "
               "until the drawn iris matches the iris (the globe's center and size, the cornea along the pupil's axis, "
               "kappa typed), and the eye's corners for the eyelids; if the subject looks at the zero position on that "
               "frame, say so. 1 px of the globe's center is about 0.25° at 0.045 mm per pixel.",
               "PLUGINS-SPEC 8.5. Per eye: the pupil (or the pupil-to-glint vector, whose sphere's radius is the "
               "pupil's distance minus the cornea's offset) on a sphere around the center of rotation, seen "
               "orthographically from the camera's direction (azimuth, elevation, image roll, mirror), the eye turned as "
               "Listing's law says for its line of sight (and its measured torsion about it), kappa a turn fixed in the "
               "eye from the line of sight to the pupil's axis. One target: population values (pupil 10.4 mm from the center of rotation, "
               "kappa 5° nasal), the camera settings and the pixel size (the subject's iris width, subject.iris_mm, "
               "over the iris's width in the image when a step gives it, oi/iris/size, else the rig's), and the target "
               "places the eye in the image. Each eye records the width it was made with (iris_mm), and a model in "
               "effect's width is used over the setting (PLUGINS-SPEC 8.13). A grid: "
               "Levenberg-Marquardt on the pupil's distance, the camera's direction and kappa, with typical values "
               "as priors, then a polynomial correction (linear from 5 targets, second order from 9 unless "
               "correction is linear) on the "
               "remaining errors, in gaze angles. Torsion from a torsion stage, when there is one, is the third "
               "angle of the eye's orientation (0, Fick, otherwise). By hand (PLUGINS-SPEC 8.8.1): calibration.place "
               "gives, for the frame calibration.start held, per eye the globe's center and the pixel size (the "
               "globe's size, from the iris's width: 12.3 mm for an 11.7 mm iris), the pupil's distance and kappa, and the eye's corners "
               "(PLUGINS-SPEC 24.10); the camera's direction the rig's, or with the zero the one that shows the pupil "
               "for straight ahead. The model lists what the hand set (placed); gaze from it is labelled \"by hand\"; "
               "it replaces a grid's model, whose correction goes. Placing starts from the last placement by hand, "
               "else from the glints and the rig's lights, else typical values.");
    Settings& s = d.settings();
    use_glints_ = Param<bool>{s.declare_bool(d.prefix() + "use_glints", false,
                                             "Use the pupil-to-glint vector instead of the pupil: follows the camera "
                                             "moving relative to the head (a headset slipping).")};
    grid_ = Param<int>{s.declare_int(d.prefix() + "grid", 3, 3, 7, "",
                                     "Targets per row and column of the grid: 3 gives 9 targets, 5 gives 25.")};
    amplitude_path_ = d.prefix() + "amplitude";
    amplitude_ = Param<double>{s.declare_double(amplitude_path_, 10, 1, 40, "deg",
                                                "How far the grid's outer targets are from the center.")};
    settle_ = Param<double>{s.declare_double(d.prefix() + "settle", 0.6, 0.05, 5, "s",
                                             "After a target appears, time for the eye to get there before collecting.")};
    collect_ = Param<double>{s.declare_double(d.prefix() + "collect", 0.8, 0.05, 10, "s", "Collected per target.")};
    correction_ = Param<std::string>{s.declare_choice(
        d.prefix() + "correction", "quadratic", {"quadratic", "linear"},
        "After a grid, the polynomial on what the model leaves: quadratic (with 9 targets or more), or linear, "
        "which keeps between and beyond the targets closer to the model (DPI's choice, as its regression was).")};
    center_ = d.require<out::PupilCenter>("Per eye.");
    glints_ = d.can_use<out::Glints>("With use_glints: the pupil-to-glint vector.");
    torsion_ = d.can_use<out::TorsionAngle>(
        "The third angle of the eye's orientation, when measured: the camera's, turned into the head's here.");
    iris_ = d.can_use<out::IrisSize>("The iris's width in the image: the pixel size at the eye, for the eye's size.");
    corners_ = d.can_use<out::EyelidsLandmarks>(
        "By hand: where to start the eye's corners, for the lids on the eye model (PLUGINS-SPEC 24.10): where the "
        "eyelid step has them.");
    cameras_ = d.require<out::ModelCamera>(
        "Each eye's camera, its lens and pose, and the lights: where to start from (PLUGINS-SPEC 8.14).");
    eye_model_ = d.provide<out::ModelEye>("The eye's geometry, as the camera sees it.");
    correction_model_ = d.provide<out::ModelGazeCorrection>("What the model leaves, from a grid calibration.");
    head_model_ = d.provide<out::ModelHead>(
        "Where each eye is in the head, and where the head was, when a procedure finds where the eyes are "
        "(PLUGINS-SPEC 8.14).");
    follow_head_ = Param<bool>{s.declare_bool(
        d.prefix() + "follow_head", true,
        "Follow the head: when it moves against the cameras (in a chin rest, or goggles or a headset slipping), each "
        "eye's model moves with its globe, so gaze stays right: where the head step puts the head and the slip "
        "predicted for the frame (the Slip step, which needs the Eye's center step, glints and the rig's sensor sizes) "
        "move the globe, and the model's center and its camera, as seen from the globe, with it. Off: the model as "
        "calibrated; the slip is still measured and warned about.")};
    slip_ = d.can_use<out::HeadSlip>(
        "Following the head: how far it has moved against the cameras since calibration (head.slip), for this frame.");
    position_ = d.can_use<out::HeadPosition>(
        "Following the head: where it is this frame (head.fixed, head.sensor): with its orientation and the slip, "
        "where each eye's globe is, so its model moves with it.");
    angles_ = d.provide<out::GazeAngles>("Fick angles of the line of sight, per eye, deg.");
    direction_ = d.provide<out::GazeDirection>("The line of sight, a unit vector in the head frame.");
    orientation_ = d.provide<out::GazeEyeOrientation>("The eye's orientation in the head frame.");
    head_ = d.can_use<out::HeadOrientation>(
        "The head's orientation in the world (a head-free setup's sensor): gaze in the world, with the eyes' cameras "
        "on the head.");
    world_ = d.provide<out::GazeWorld>(
        "Each eye's line of sight in the world, with the eyes' cameras on the head and the head measured.");
    both_.declare(d, false);
    std::vector<DeclaredProcedure> procedures;
    procedures.push_back({"one_point",
                 "Calibrate, 1 target",
                 "One look at the center target.",
                 {{"oi/pupil/center", "At the target."},
                  {"oi/glints", "With use_glints.", false},
                  {"oi/iris/size", "The eye's size in the image, from the iris; or the pixel size set.", false},
                  {"oi/model/camera", "The eye's camera: where to start from."}},
                 {{"oi/model/eye", "Where each eye is in the image; the rest kept, or typical values."},
                  {"oi/model/head", "Where each eye is in the head, and where the head was."}}});
    procedures.push_back({"grid",
                 "Calibrate, a grid of targets",
                 "Targets on a grid (9 by default); the subject looks at each until it moves.",
                 {{"oi/pupil/center", "At each target."},
                  {"oi/glints", "With use_glints.", false},
                  {"oi/iris/size", "The pixel size to start from.", false},
                  {"oi/model/camera", "The eye's camera: where to start from."}},
                 {{"oi/model/eye", "The eye's geometry, fitted."},
                  {"oi/model/gaze_correction", "A polynomial on what the model leaves, and the error at the targets."},
                  {"oi/model/head", "Where each eye is in the head, and where the head was."}}});
    procedures.push_back({"by_hand",
                 "Calibrate by hand",
                 "The eye model placed by hand on the frame shown: no targets.",
                 {{"oi/pupil/center", "On the frame."},
                  {"oi/glints", "Where the cornea starts.", false},
                  {"oi/iris/size", "The pixel size to start from.", false},
                  {"oi/eyelids/landmarks", "Where the eye's corners start.", false},
                  {"oi/model/camera", "The eye's camera: its direction from the eye, and the lights."}},
                 {{"oi/model/eye", "The eye model, as placed."},
                  {"oi/model/head", "Where each eye is in the head, and where the head was."}}});
    // The signal's description, in place of the above, and its inputs: every procedure fits from
    // them too.
    const std::size_t before = d.declaration().inputs.size();
    if (signal_) signal_->declare(d);
    const auto& inputs = d.declaration().inputs;
    for (auto& p : procedures) {
      for (std::size_t i = before; i < inputs.size(); ++i) {
        p.inputs.push_back({inputs[i].def->id, inputs[i].note, inputs[i].required});
      }
      d.procedure(std::move(p));
    }
  }

  [[nodiscard]] std::vector<ProcedureInfo> procedures(const SettingsSnapshot& s) const override {
    ProcedureInfo one;
    one.id = "one_point";
    one.name = "Calibrate, 1 target";
    one.description = "Look at the center target.";
    one.targets = {{0.0, 0.0}};
    one.settle_seconds = s.get(settle_);
    one.collect_seconds = s.get(collect_);
    ProcedureInfo grid;
    grid.id = "grid";
    const int n = s.get(grid_);
    grid.name = "Calibrate, " + std::to_string(n * n) + " targets";
    grid.description = "Look at each target until it moves.";
    grid.targets = grid_targets(n, s.get(amplitude_));
    grid.amplitude_setting = amplitude_path_;
    grid.settle_seconds = s.get(settle_);
    grid.collect_seconds = s.get(collect_);
    ProcedureInfo hand;
    hand.id = "by_hand";
    hand.name = "Calibrate by hand";
    hand.description = "Place the eye model on the frame shown: no targets.";
    hand.settle_seconds = 0;
    hand.collect_seconds = 0;
    hand.by_hand = true;
    return {one, grid, hand};
  }

  FitResult fit(const std::string& procedure, const std::vector<TaggedSample>& samples, const Models& models,
                const SettingsSnapshot& s) override {
    const auto placed = models.get(head_model_);
    FitResult result;
    if (procedure == "by_hand") {
      result = in_head(placed, [&](const HeadPose& head) { return fit_by_hand(samples, models, s, head); });
    } else if (procedure == "one_point") {
      result = in_head(placed, [&](const HeadPose& head) { return fit_one_point(samples, models, s, head); });
    } else {
      result = in_head(placed, [&](const HeadPose& head) { return fit_grid(samples, models, s, head); });
    }
    return result;
  }

  /// A fit in the frame of the head the calibration finds (PLUGINS-SPEC 8.12 part 5): each eye's
  /// targets and its camera seen from it turned into that head's axes, so gaze is the eye's in the
  /// head. The head is what the two eyes' places say, so first fitted in the head the last
  /// calibration found (else where the rig expects it), then again in the head this one found when
  /// that's elsewhere (twice at most: the places barely move with the head's frame).
  template <class Fit>
  FitResult in_head(const std::shared_ptr<const Model>& current, Fit fit) const {
    HeadPose head = current ? calibrated_head(current->values) : HeadPose{};
    FitResult result = fit(head);
    for (int again = 0; again < 2 && result.ok; ++again) {
      const auto placed = std::find_if(result.models.begin(), result.models.end(),
                                       [&](const Model& m) { return m.id == head_model_.id(); });
      if (placed == result.models.end() || !placed->values.contains("head")) break;
      const HeadPose found = calibrated_head(placed->values);
      const double moved = std::hypot(found.position.x - head.position.x, found.position.y - head.position.y,
                                      found.position.z - head.position.z);
      const Quaternion turn = quaternion_product(quaternion_inverse(head.orientation), found.orientation);
      const double turned = 2 * std::acos(std::clamp(std::abs(turn.w), 0.0, 1.0)) / kRad;
      if (moved < 0.01 && turned < 0.01) break;  // mm, deg: the frame it was fitted in
      head = found;
      result = fit(head);
    }
    return result;
  }

  /// Calibrate by hand (PLUGINS-SPEC 8.8.1): what the frame held shows, and where placing starts.
  [[nodiscard]] Json placing(const std::string&, const TaggedSample& frame, const Models& models,
                             const SettingsSnapshot& s) const override {
    Json eyes = Json::object();
    if (!frame.sample) return {{"eyes", eyes}};
    const SampleBlock& sample = *frame.sample;
    const auto current = models.get(eye_model_);
    const auto rig = rig_of(models, cameras_);
    for (int e = 0; e < kEyeCount; ++e) {
      EyeView view;
      if (!eye_view_of(sample, *rig, e, view)) continue;
      const int v = sample.layout().view_of(static_cast<Eye>(e));
      const double iris_mm = iris_width(s, models, e);  // the subject's, or the models' in effect (PLUGINS-SPEC 8.13)
      Json eye = {{"camera", view.camera},
                  {"iris_mm", iris_mm},
                  {"rig",
                   {{"azimuth", view.camera_place.azimuth},
                    {"elevation", view.camera_place.elevation},
                    {"roll", view.camera_place.roll},
                    {"direct_view", view.camera_place.direct_view},
                    {"mm_per_px", view.mm_per_px}}}};
      // What was found on the frame.
      double px = kNaN, py = kNaN;
      bool tracked = false;
      const bool pupil = eye_input(sample, center_, glints_, e, false, px, py, tracked);
      if (pupil) eye["pupil"] = {px, py};
      Json glints = Json::array();
      std::vector<Point> found;
      if (const auto g = sample.get(glints_, v)) {
        for (int k = 0; k < g->glints.count; ++k) {
          const auto& at = g->glints.items[static_cast<std::size_t>(k)].position;
          if (std::isnan(at.x) || std::isnan(at.y)) continue;
          glints.push_back({at.x, at.y});
          found.push_back(at);
        }
      }
      eye["glints"] = glints;
      // The eye's corners, for the lids on the eye model (PLUGINS-SPEC 24.10): the placement in effect's,
      // else where the eyelid step has them on the frame.
      if (current && current->values.contains(eye_key(e)) && current->values[eye_key(e)].contains("lids") &&
          current->values[eye_key(e)].contains("corners_px")) {
        eye["corners"] = current->values[eye_key(e)]["corners_px"];
        eye["corners"]["from"] = "the placement in effect";
      } else if (const auto lm = sample.get(corners_, v); lm.good() && std::isfinite(lm->inner_corner.x) &&
                                                          std::isfinite(lm->outer_corner.x)) {
        eye["corners"] = {{"inner", {lm->inner_corner.x, lm->inner_corner.y}},
                          {"outer", {lm->outer_corner.x, lm->outer_corner.y}},
                          {"from", "the eyelid step"}};
      }
      // Where to start: the pixel size from the iris when a step gives its width, else the rig's.
      double mm_per_px = view.mm_per_px;
      if (const auto iris = sample.get(iris_, v); iris.good() && iris->diameter > 0) {
        mm_per_px = iris_mm / iris->diameter;
        eye["iris_px"] = iris->diameter;
      }
      const auto& rig_lights = rig->camera(view.camera).lights;
      Parameters p = start(e, view, rig_lights);
      const bool direct = view.camera_place.direct_view;
      std::string from;
      Parameters q;
      double scale = 0, held = 0;
      bool vector = false, d = false;
      const bool in_effect = current && current->values.contains(eye_key(e)) &&
                             decode_eye(current->values[eye_key(e)], q, scale, held, vector, d);
      if (in_effect) {
        // The eye's shape: the model in effect's.
        p.proportions = q.proportions;
        p.pupil_distance = q.pupil_distance;
      }
      if (in_effect && placed_by_hand(current->values[eye_key(e)]) && !vector) {
        p = q;
        mm_per_px = scale;
        from = "the placement in effect";
      } else if (pupil && !found.empty()) {
        // The cornea's center from the glints and the rig's lights, and the globe on the line from the
        // pupil through it, as the eye's shape puts it (UI-SPEC 5.6).
        std::vector<Vec3> lights;
        for (const auto& l : rig_lights) {
          lights.push_back({.x = l.x - view.place.x, .y = l.y - view.place.y, .z = l.z - view.place.z});
        }
        double cx = 0, cy = 0;
        if (globe_from_glints(found, px, py, lights, p.shape(), view.camera_place, view.distance, mm_per_px, cx, cy)) {
          p.cx = cx;
          p.cy = cy;
          if (std::hypot(px - p.cx, py - p.cy) < 0.9 * p.pupil_distance / mm_per_px) {
            from = lights.empty() ? "the glints (a light at the camera taken: the rig has none)" : "the glints and the rig's lights";
          }
        }
        if (from.empty()) eye["glints_unused"] = "the glints found don't match the rig's lights";
      }
      if (from.empty() && pupil && place(p, mm_per_px, false, direct, Observation{0, 0, px, py})) {
        from = in_effect ? "the eye model in effect's shape, the eye looking straight ahead"
                         : "the default eye model, looking straight ahead";
      }
      if (from.empty()) {
        // No pupil: the middle of the eye's view.
        const Rect& r = sample.info.views[static_cast<std::size_t>(v)].region;
        p.cx = r.x + r.width / 2.0;
        p.cy = r.y + r.height / 2.0;
        from = "the middle of the eye's image";
      }
      eye["start"] = {{"center", {p.cx, p.cy}},
                      {"mm_per_px", mm_per_px},
                      {"shape", eye_shape_json(p.shape())},
                      {"kappa_deg", {p.kappa_h, p.kappa_v}}};
      eye["from"] = from;
      eyes[eye_key(e)] = std::move(eye);
    }
    return {{"eyes", eyes}};
  }


  void apply(SampleBlock& s, const Models& models, const SettingsSnapshot& settings) override {
    const auto eye = models.get(eye_model_);
    const auto correction = models.get(correction_model_);
    const auto rig = rig_of(models, cameras_);
    const auto head_model = models.get(head_model_);
    if (eye != decoded_eye_ || correction != decoded_correction_ || rig != decoded_rig_ || head_model != decoded_head_ ||
        s.layout_ptr().get() != decoded_layout_) {
      decode(eye, correction, rig, head_model, s);
    }
    place_eyes(s, settings, models, rig);
    std::array<BothEyesGaze::EyeGaze, kEyeCount> both{};
    for (int e = 0; e < kEyeCount; ++e) {
      const auto i = static_cast<std::size_t>(e);
      const Decoded& m = eyes_[i];
      if (!m.valid) continue;
      auto& b = both[i];
      // The eye's torsion as the torsion step gives it (PLUGINS-SPEC 8.5.1): its deviation from
      // Listing's law in the camera's frame (the head's as it stood against the camera at the
      // calibration), clockwise as displayed; clockwise as the subject sees it: the same through a
      // mirror, the other way when the camera faces the eye. NaN: not measured.
      double torsion = kNaN;
      if (const int view = s.layout().view_of(static_cast<Eye>(e)); view >= 0) {
        if (const auto t = s.get(torsion_, view); t.good()) torsion = m.geometry.camera.direct_view ? -t->angle : t->angle;
      }
      const bool measured_torsion = std::isfinite(torsion);
      // The eye's orientation in the camera's frame, from its line of sight (or its pupil's axis,
      // kappa fixed in the eye) and the torsion, turned into the head's frame by how the camera has
      // turned in it since the calibration (place_eyes); without torsion, Listing's law's in the
      // head's frame. Exact: gaze and torsion both read from it.
      const Quaternion& turn = turn_[i];
      auto in_head = [&](const Vec3& line_in_camera) {
        return quaternion_product(turn, eye_orientation(line_in_camera, torsion));
      };
      Quaternion orientation;
      if (signal_) {
        // From the plugin's signal (PLUGINS-SPEC 8.8.2), the same way every frame: none (or a model
        // without the signal's part), no gaze.
        if (!m.signal || !signal_->read(s, e, signal_buf_)) {
          b.status = Status::NotMeasured;
          not_measured(s, e, b.status);
          continue;
        }
        double h = 0, v = 0;
        if (!signal_->gaze(signal_buf_, now_[i], m.mm_per_px, m.signal_values, shift_[i], h, v)) {
          b.status = Status::Failed;
          not_measured(s, e, b.status);
          continue;
        }
        const Vec3 line = fick_direction(h, v);
        orientation = measured_torsion ? in_head(rotate(quaternion_inverse(turn), line)) : eye_orientation(line, 0.0);
      } else {
        double x = 0, y = 0;
        bool tracked = false;
        if (!input(s, e, m.glints, x, y, tracked)) {
          b.status = tracked ? Status::NoPupil : Status::NotMeasured;
          not_measured(s, e, b.status);
          continue;
        }
        // The pupil's axis, the eye where the head and the slip have moved it (place_eyes).
        Vec3 axis;
        if (!eye_pupil_axis(now_[i], x, y, axis)) {
          b.status = Status::Failed;
          not_measured(s, e, b.status);
          continue;
        }
        const double kh = m.geometry.kappa_h, kv = m.geometry.kappa_v;
        orientation = measured_torsion ? in_head(line_of_sight(rotate(quaternion_inverse(turn), axis), kh, kv, torsion))
                                       : eye_orientation(line_of_sight(axis, kh, kv, 0.0), 0.0);
      }
      Vec3 line = rotate(orientation, Vec3{.x = 1.0, .y = 0.0, .z = 0.0});
      double h = std::atan2(-line.y, line.x) / kRad, v = std::asin(std::clamp(line.z, -1.0, 1.0)) / kRad;
      if (m.terms > 0) {
        // What a grid's polynomial leaves corrected (gaze_correction): the line of sight moved, the
        // eye's own torsion (from Listing's law) kept.
        double t[6];
        correction_terms(h, v, m.terms, t);
        double dh = 0, dv = 0;
        for (int k = 0; k < m.terms; ++k) {
          dh += m.h[static_cast<std::size_t>(k)] * t[k];
          dv += m.v[static_cast<std::size_t>(k)] * t[k];
        }
        h += dh;
        v += dv;
        line = fick_direction(h, v);
        orientation = eye_orientation(line, listing_torsion(orientation));
      }
      const double fick_torsion = euler_zyx_from_quaternion(orientation).x;
      const Label basis = m.by_hand ? gaze_basis::kByHand : gaze_basis::of(m.average, false, h, v, m.range);
      s.set(angles_, e, {.h = h, .v = v, .basis = basis}, Status::Good);
      s.set(direction_, e, {.direction = line}, Status::Good);
      gaze_in_world(s, rig, e, line);
      s.set(orientation_, e, {.quaternion = orientation, .euler = {.z = h, .y = v, .x = fick_torsion}}, Status::Good);
      b = {.status = Status::Good, .h = h, .v = v, .torsion = measured_torsion ? fick_torsion : kNaN, .basis = basis};
    }
    both_.write(s, both);  // both eyes together, and the vergence (PLUGINS-SPEC 20)
  }

 private:
  struct Decoded {
    bool valid = false;
    bool glints = false;
    bool average = true;  // placed by one target only: no grid fitted it
    bool by_hand = false;  // placed by hand (PLUGINS-SPEC 8.8.1)
    GazeRange range;  // how far the grid's targets went, this eye's own
    EyeGeometry geometry;
    double mm_per_px = 0.0;
    bool signal = false;  // gaze from the plugin's signal (PLUGINS-SPEC 8.8.2), with these values
    Json signal_values;
    int terms = 0;  // of the correction; 0: none
    std::array<double, 6> h{}, v{};
  };

  void not_measured(SampleBlock& s, int e, Status status) {
    s.write(angles_, e, status);
    s.write(direction_, e, status);
    s.write(orientation_, e, status);
    s.write(world_, e, status);
  }

  /// Gaze in the world (PLUGINS-SPEC 8.11, decision 3): the head's orientation times the eye's line
  /// of sight in the head, when the eye's camera is on the head and the head is measured this frame.
  void gaze_in_world(SampleBlock& s, const std::shared_ptr<const Rig>& rig, int e, const Vec3& direction) {
    if (rig != world_rig_ || s.layout_ptr().get() != world_layout_) {
      world_rig_ = rig;
      world_layout_ = s.layout_ptr().get();
      for (int k = 0; k < kEyeCount; ++k) {
        const int view = s.layout().view_of(static_cast<Eye>(k));
        on_head_[static_cast<std::size_t>(k)] =
            view >= 0 && rig->camera(s.info.views[static_cast<std::size_t>(view)].camera).head_fixed;
      }
    }
    const auto head = s.get(head_, 0);
    if (!on_head_[static_cast<std::size_t>(e)] || !head.good()) {
      s.write(world_, e, Status::NotMeasured);
      return;
    }
    const Vec3 w = rotate(head->quaternion, direction);
    s.set(world_, e,
          {.direction = w, .h = std::atan2(-w.y, w.x) / kRad, .v = std::asin(std::clamp(w.z, -1.0, 1.0)) / kRad},
          Status::Good);
  }

  /// Each eye's model where its globe is this frame (PLUGINS-SPEC 8.12 part 5; GlobeOf): the
  /// head this frame and the slip predicted for it move the globe, and the model moves with it: its
  /// center in the image, and the camera turned as seen from it. As calibrated when not following
  /// the head (follow_head off), and where nothing places the globe. `shift`: how far its center
  /// moved, for a signal's own zero.
  void place_eyes(const SampleBlock& s, const SettingsSnapshot& settings, const Models& models,
                  const std::shared_ptr<const Rig>& rig) {
    for (int e = 0; e < kEyeCount; ++e) {
      now_[static_cast<std::size_t>(e)] = eyes_[static_cast<std::size_t>(e)].geometry;
      shift_[static_cast<std::size_t>(e)] = {0.0, 0.0};
      turn_[static_cast<std::size_t>(e)] = {.w = 1.0, .x = 0.0, .y = 0.0, .z = 0.0};
    }
    if (!settings.get(follow_head_)) return;
    const GlobeInputs in{position_, head_, slip_, cameras_, {}, {}};  // its own models, given below
    for (int e = 0; e < kEyeCount; ++e) {
      const auto i = static_cast<std::size_t>(e);
      const Decoded& m = eyes_[i];
      const int view = s.layout().view_of(static_cast<Eye>(e));
      if (!m.valid || view < 0) continue;
      GlobeOf& globe = globes_[i];
      const GlobeInView& where = globe(s, rig, models.get(eye_model_), models.get(head_model_), e,
                                       s.info.views[static_cast<std::size_t>(view)].camera, in);
      EyeGeometry g;
      double mm_per_px = 0.0;
      if (!globe.geometry(m.geometry, m.mm_per_px, m.glints, g, mm_per_px)) continue;
      shift_[i] = {g.center_x - m.geometry.center_x, g.center_y - m.geometry.center_y};
      now_[i] = g;
      turn_[i] = where.camera_turn;
    }
  }

  /// The pupil center of an eye, or the pupil-to-glint vector. False if unusable.
  bool input(const SampleBlock& s, int eye, bool glints, double& x, double& y, bool& tracked) const {
    return eye_input(s, center_, glints_, eye, glints, x, y, tracked);
  }

  /// This eye's k for where its center is in the image (eye.center, PLUGINS-SPEC 8.12): the k that
  /// keeps the first glint plus k times the pupil-to-glint vector still across the targets (the
  /// eye turned, the head didn't): what measures the cornea (settle_shape). From each target's
  /// median pupil and glint; false without glints at enough targets, or when the targets barely
  /// turned the eye.
  bool center_k(const std::vector<TaggedSample>& samples, int e, double& k) const {
    std::map<int, std::array<std::vector<double>, 4>> per_target;  // pupil x, y, glint x, y
    for (const auto& t : samples) {
      const int view = t.sample->layout().view_of(static_cast<Eye>(e));
      if (view < 0 || !t.sample->info.views[static_cast<std::size_t>(view)].tracked) continue;
      const auto c = t.sample->get(center_, view);
      const auto g = t.sample->get(glints_, view);
      if (!c.good() || !g || g->glints.count < 1) continue;
      auto& v = per_target[t.target];
      v[0].push_back(c->center.x);
      v[1].push_back(c->center.y);
      v[2].push_back(g->glints.items[0].position.x);
      v[3].push_back(g->glints.items[0].position.y);
    }
    std::vector<std::array<double, 4>> m;  // each target's medians: glint (x, y), glint minus pupil (x, y)
    for (auto& [target, v] : per_target) {
      if (v[0].size() < 3) continue;
      const double px = median(v[0]), py = median(v[1]), gx = median(v[2]), gy = median(v[3]);
      m.push_back({gx, gy, gx - px, gy - py});
    }
    if (m.size() < 5) return false;
    std::array<double, 4> mean{};
    for (const auto& r : m) {
      for (std::size_t i = 0; i < 4; ++i) mean[i] += r[i] / static_cast<double>(m.size());
    }
    // Least squares: Σ |(g − ḡ) + k (d − d̄)|² smallest.
    double gd = 0, dd = 0;
    for (const auto& r : m) {
      const double gx = r[0] - mean[0], gy = r[1] - mean[1], dx = r[2] - mean[2], dy = r[3] - mean[3];
      gd += gx * dx + gy * dy;
      dd += dx * dx + dy * dy;
    }
    if (!(dd > 1.0)) return false;  // px²: the vector barely changed
    k = -gd / dd;
    return std::isfinite(k) && k > 0.0;
  }

  /// The eye's shape and the glint shift it has with the rig, made one (PLUGINS-SPEC 8.5), what the
  /// fit holds kept: the pupil's distance, or on the pupil-to-glint vector what the vector shows of
  /// the eye's size, p − s·c. The glint shows the cornea's center (s·c from the eye's, against the
  /// pupil's p), so eye.center's k, fitted (`k`, center_k), measures the cornea: s·c / (p − s·c) =
  /// k, s·c = k / (1 + k) · p; on the vector it gives the pupil's distance too, p = (1 + k)(p − s·c).
  /// Its radius follows the eye's size. Without k, or when what it gives isn't an eye's, the cornea
  /// stays in proportion. The glint shift depends on the shape: worked out again until it settles.
  /// True when the cornea was measured.
  static bool settle_shape(Parameters& p, bool glints, double k, const EyeView& view, const std::vector<RigLight>& lights) {
    const EyeShape start = p.shape();
    const double held = start.pupil_distance_mm - (glints ? p.glint_shift * start.cornea_offset_mm : 0.0);
    const double share = p.proportions.cornea_offset_mm / p.proportions.pupil_distance_mm;  // in proportion
    for (const bool measure : {true, false}) {
      if (measure && !(k > 0)) continue;
      Parameters q = p;
      for (int i = 0; i < 6; ++i) {
        seen_by(q, view, lights);
        const double seen = measure ? k / (1.0 + k) : q.glint_shift * share;  // s·c over p
        const double pd = glints ? held / (1.0 - seen) : held;
        q.pupil_distance = pd;
        if (measure) q.proportions = {pd, seen * pd / q.glint_shift, p.proportions.scaled_to(pd).cornea_radius_mm};
      }
      if (!q.shape().plausible()) continue;
      p = q;
      return measure;
    }
    return false;
  }

  /// Where eye.center puts this eye's center over the samples (their median), for the shape the model
  /// will have and the eye at `place` (the rig's frame), as the fit found it: where the head was,
  /// which gaze follows the head's moves from (PLUGINS-SPEC 8.12, part 2b). False without glints.
  bool center_seen(const std::vector<TaggedSample>& samples, int e, const Rig& rig, const EyeShape& shape,
                   const Vec3& place, Point& out) const {
    // With a signal that says where the center is (PLUGINS-SPEC 8.8.2): as its eye-center step does.
    if (signal_) {
      std::vector<double> xs, ys, values;
      for (const auto& t : samples) {
        Point c;
        if (!signal_->read(*t.sample, e, values) || !signal_->center(values, shape, c)) continue;
        xs.push_back(c.x);
        ys.push_back(c.y);
      }
      if (xs.size() >= 5) {
        out = {median(xs), median(ys)};
        return true;
      }
    }
    EyeView first;
    if (!eye_view_of(samples, rig, e, first)) return false;
    const SlipGeometry g = slip_geometry(eye_view(rig.camera(first.camera), place), rig.camera(first.camera).lights, shape);
    std::vector<double> xs, ys;
    for (const auto& t : samples) {
      const int v = t.sample->layout().view_of(static_cast<Eye>(e));
      if (v < 0 || !t.sample->info.views[static_cast<std::size_t>(v)].tracked) continue;
      const auto c = t.sample->get(center_, v);
      const auto gl = t.sample->get(glints_, v);
      if (!c.good() || !gl.good() || gl->glints.count < 1) continue;
      const Point q = eye_center_in_image(g, gl->glints.items[0].position, c->center);
      xs.push_back(q.x);
      ys.push_back(q.y);
    }
    if (xs.size() < 5) return false;
    out = {median(xs), median(ys)};
    return true;
  }

  std::vector<Observation> observations(const std::vector<TaggedSample>& samples, int e, bool glints) const {
    std::map<int, std::pair<std::vector<double>, std::vector<double>>> per_target;
    std::map<int, const TaggedSample*> where;
    for (const auto& t : samples) {
      double x = 0, y = 0;
      bool tracked = false;
      if (!input(*t.sample, e, glints, x, y, tracked)) continue;
      per_target[t.target].first.push_back(x);
      per_target[t.target].second.push_back(y);
      where[t.target] = &t;
    }
    std::vector<Observation> out;
    for (auto& [k, xy] : per_target) {
      if (xy.first.size() < 3) continue;
      // This eye's own direction to it (PLUGINS-SPEC 8.12), as the core worked it out; the fits aim
      // again from where they find the eye.
      const Target own = where[k]->eyes[static_cast<std::size_t>(e)];
      out.push_back({own.h, own.v, median(xy.first), median(xy.second), where[k]->at});
    }
    return out;
  }

  /// The signal at each target (PLUGINS-SPEC 8.8.2): each number's median over the target's frames,
  /// with this eye's own direction to it.
  std::vector<SignalObservation> signal_observations(const std::vector<TaggedSample>& samples, int e, const Vec3* place,
                                                     double distance, const HeadPose& head) const {
    std::map<int, std::vector<std::vector<double>>> per_target;
    std::map<int, const TaggedSample*> where;
    std::vector<double> values;
    for (const auto& t : samples) {
      if (!signal_->read(*t.sample, e, values)) continue;
      per_target[t.target].push_back(values);
      where[t.target] = &t;
    }
    std::vector<SignalObservation> out;
    for (auto& [k, frames] : per_target) {
      if (frames.size() < 3) continue;
      SignalObservation o;
      // This eye's own direction to it, in the head's axes: from where the fit found the eye, else as
      // the core worked it out.
      const Target own = place ? target_in_head(where[k]->at, *place, distance, head)
                               : turned_into(where[k]->eyes[static_cast<std::size_t>(e)], head);
      o.h = own.h;
      o.v = own.v;
      for (std::size_t i = 0; i < frames.front().size(); ++i) {
        std::vector<double> column;
        for (const auto& f : frames) {
          if (i < f.size()) column.push_back(f[i]);
        }
        o.values.push_back(median(column));
      }
      out.push_back(std::move(o));
    }
    return out;
  }

  /// The signal's part of an eye's model (PLUGINS-SPEC 8.8.2): fitted on `obs` with the geometry the
  /// pupil gave, kept under the eye's `signal`. False (and said) when it isn't fitted.
  bool fit_signal(const std::string& procedure, const std::vector<SignalObservation>& obs, const EyeGeometry& g,
                  double mm_per_px, const Json& previous, Json& eye_values, std::string& summary, int e) const {
    Json values;
    std::string message;
    const bool ok = signal_->fit(procedure, obs, g, mm_per_px, previous, values, message);
    if (!message.empty()) summary += std::string(summary.empty() ? "" : "; ") + eye_key(e) + ": " + message;
    if (ok) eye_values["signal"] = std::move(values);
    return ok;
  }

  /// The signal's values in the eye model in effect, for one target to place again (null: none).
  static Json previous_signal(const std::shared_ptr<const Model>& current, int e) {
    if (!current || !current->values.contains(eye_key(e))) return nullptr;
    const Json& ev = current->values[eye_key(e)];
    return ev.contains("signal") ? ev["signal"] : Json(nullptr);
  }

  /// Where this eye is in the rig (PLUGINS-SPEC 8.12): where the fitted eye puts its center in the
  /// image, from the pupil's own positions at the targets (each less where the eye puts the pupil from
  /// its center; their median), on the camera's line of sight at the head's distance as the rig says.
  /// False when the rig doesn't say where the camera points (its sensor's size).
  static bool eye_place(const std::vector<Observation>& pupils, const Parameters& p, double mm_per_px, bool direct,
                        const EyeView& view, Vec3& place) {
    if (!view.pose.known || pupils.empty()) return false;
    Parameters at_zero = p;
    at_zero.cx = at_zero.cy = 0.0;
    const EyeGeometry g = geometry(at_zero, mm_per_px, false, direct);
    std::vector<double> xs, ys;
    for (const auto& o : pupils) {
      double x = 0, y = 0;
      if (!eye_project(g, o.h, o.v, x, y)) continue;
      xs.push_back(o.x - x);
      ys.push_back(o.y - y);
    }
    if (xs.empty()) return false;
    return eye_center_from_image(view.pose, median(xs), median(ys), view.place.x, place);
  }

  /// The camera seen from an eye at `place` (the rig's frame), in the frame of the head at `head`:
  /// the rig's camera from there (PLUGINS-SPEC 8.12, parts 3 and 5; camera_from_globe, as the globe
  /// each frame has it); where the rig says, seen from where eyes usually are, when it doesn't say
  /// where the camera points.
  static void camera_from(Parameters& p, const EyeView& view, const Vec3& place, const HeadPose& head) {
    p.roll = view.camera_place.roll;
    p.azimuth = view.camera_place.azimuth;
    p.elevation = view.camera_place.elevation;
    if (!view.pose.known) return;
    EyeCamera c;
    double distance = 0;
    if (!camera_from_globe(pose_in_head(view.pose, head), into_head(head, place), view.camera_place.direct_view, c,
                           distance)) {
      return;
    }
    p.azimuth = c.azimuth;
    p.elevation = c.elevation;
    p.roll = c.roll;
  }

  /// The head model (PLUGINS-SPEC 8.14) from where the fit found each eye in the rig: each eye's place
  /// (`place_mm`), and with both, the head they give (PLUGINS-SPEC 8.12): how far it is to the side and
  /// up from a typical head's, its roll (right ear down +, the eyes' heights), and how far apart the
  /// eyes are, said in `summary`. Fitted with `eye` (its source and time); no eye found: the head
  /// model in effect, `had_one`, taken out.
  void add_head_model(FitResult& result, const Model& eye, const std::array<std::optional<Vec3>, kEyeCount>& eyes,
                      std::string& summary, bool had_one) const {
    Model head;  // read from `eye` before anything is pushed: it may be one of result's models
    head.id = head_model_.id();
    head.source = eye.source;
    head.by = eye.by;
    head.fitted_at = eye.fitted_at;
    head.wall_time = eye.wall_time;
    head.values = Json::object();
    for (int e = 0; e < kEyeCount; ++e) {
      if (const auto& p = eyes[static_cast<std::size_t>(e)]) head.values[eye_key(e)] = {{"place_mm", {p->x, p->y, p->z}}};
    }
    if (head.values.empty()) {
      if (had_one) result.cleared.push_back(head_model_.id());
      return;
    }
    if (eyes[0] && eyes[1]) {
      const Vec3& l = *eyes[0];
      const Vec3& r = *eyes[1];
      const double left = (l.y + r.y) / 2, up = (l.z + r.z) / 2;
      const double roll = std::atan2(l.z - r.z, l.y - r.y) / kRad;
      const double apart = std::sqrt((l.x - r.x) * (l.x - r.x) + (l.y - r.y) * (l.y - r.y) + (l.z - r.z) * (l.z - r.z));
      head.values["head"] = {{"left_mm", left}, {"up_mm", up}, {"roll_deg", roll}, {"eye_distance_mm", apart}};
      char buf[160];
      std::snprintf(buf, sizeof buf, "head %.1f mm %s and %.1f mm %s of a typical head's, roll %+.1f°, eyes %.1f mm apart",
                    std::abs(left), left >= 0 ? "left" : "right", std::abs(up), up >= 0 ? "up" : "down", roll, apart);
      summary += std::string(summary.empty() ? "" : "; ") + buf;
    }
    result.models.push_back(std::move(head));
  }

  /// The pixel size at the eye from the iris's width in the image (median over the samples), or the
  /// rig's when no step gives it. `from_iris` says which.
  double pixel_size(const std::vector<TaggedSample>& samples, int e, double iris_mm, const EyeView& view,
                    bool& from_iris) const {
    std::vector<double> diameters;
    for (const auto& t : samples) {
      const int v = t.sample->layout().view_of(static_cast<Eye>(e));
      if (v < 0) continue;
      const auto iris = t.sample->get(iris_, v);
      if (iris.good() && iris->diameter > 0) diameters.push_back(iris->diameter);
    }
    from_iris = !diameters.empty();
    return from_iris ? iris_mm / median(diameters) : view.mm_per_px;
  }

  // Reads the models once per model, cameras' model and layout (not per sample): on the
  // pupil-to-glint vector, the glint shift the eye has with the rig where the calibration found it.
  void decode(const std::shared_ptr<const Model>& eye, const std::shared_ptr<const Model>& correction,
              const std::shared_ptr<const Rig>& rig, const std::shared_ptr<const Model>& head_model,
              const SampleBlock& s) {
    decoded_eye_ = eye;
    decoded_correction_ = correction;
    decoded_rig_ = rig;
    decoded_head_ = head_model;
    decoded_layout_ = s.layout_ptr().get();
    for (int e = 0; e < kEyeCount; ++e) {
      Decoded d;
      Parameters p;
      double mm_per_px = 0, iris_mm = 0;
      bool direct = false;
      if (eye && eye->values.contains(eye_key(e)) &&
          decode_eye(eye->values[eye_key(e)], p, mm_per_px, iris_mm, d.glints, direct)) {
        if (EyeView first; eye_view_of(s, *rig, e, first)) {
          seen_by(p, eye_view_in(*rig, e, first.camera, head_model.get()), rig->camera(first.camera).lights);
        }
        d.valid = true;
        d.geometry = geometry(p, mm_per_px, d.glints, direct);
        d.mm_per_px = mm_per_px;
        const Json& ev = eye->values[eye_key(e)];
        if (signal_ && ev.contains("signal")) {
          d.signal = true;
          d.signal_values = ev["signal"];
        }
        d.average = ev.value("fitted", Json::array({"center"})).size() <= 1;
        d.by_hand = placed_by_hand(ev);
        if (ev.contains("range_deg")) d.range = GazeRange::from_json(ev["range_deg"]);
        if (correction && correction->values.contains(eye_key(e))) {
          const Json& c = correction->values[eye_key(e)];
          d.terms = std::clamp(c.value("terms", 0), 0, 6);
          for (std::size_t k = 0; k < static_cast<std::size_t>(d.terms); ++k) {
            d.h[k] = c["h"][k].get<double>();
            d.v[k] = c["v"][k].get<double>();
          }
        }
      }
      eyes_[static_cast<std::size_t>(e)] = d;
    }
  }

  FitResult fit_one_point(const std::vector<TaggedSample>& samples, const Models& models, const SettingsSnapshot& s,
                          const HeadPose& head) {
    FitResult result;
    const bool glints = s.get(use_glints_);
    const auto current = models.get(eye_model_);
    const auto placed_at = models.get(head_model_);  // where it last found the eyes
    const auto correction = models.get(correction_model_);
    const auto rig = rig_of(models, cameras_);
    Model m;
    m.id = eye_model_.id();
    m.source = "fitted";
    m.by = name_ + ": Calibrate, 1 target";
    m.values = Json::object();
    m.values["drift"] = current && current->values.contains("drift") ? current->values["drift"] : Json::array();
    m.quality = Json::object();
    Json kept_correction = correction ? correction->values : Json::object();
    bool correction_changed = false;
    std::string summary;
    std::array<std::optional<Vec3>, kEyeCount> found_eyes;  // where each eye is in the rig, when found
    const double distance = target_distance(s);
    for (int e = 0; e < kEyeCount; ++e) {
      auto obs = observations(samples, e, glints);
      if (obs.empty()) {
        summary += std::string(summary.empty() ? "" : "; ") + "no pupil for the " + eye_key(e) + " eye";
        continue;
      }
      // Keeps what a grid fitted (the subject's eye, the camera); only where the eye is in the image
      // changes, as when the camera moved. Otherwise typical values and the settings.
      EyeView view;
      (void)eye_view_of(samples, *rig, e, view);  // the eye has observations, so a view
      const auto& lights = rig->camera(view.camera).lights;
      Parameters p = start(e, view, lights);
      bool from_iris = false;
      double iris_mm = iris_width(s, models, e);  // the subject's, or the models' in effect (PLUGINS-SPEC 8.13)
      double mm_per_px = pixel_size(samples, e, iris_mm, view, from_iris);
      bool direct = view.camera_place.direct_view;
      bool from_model = false;
      if (current && current->values.contains(eye_key(e))) {
        Parameters q;
        double scale = 0, width = 0;
        bool g = false, d = false;
        if (decode_eye(current->values[eye_key(e)], q, scale, width, g, d) && g == glints) {
          p = q;
          mm_per_px = scale;
          iris_mm = width;
          direct = d;
          from_model = true;
          from_iris = false;
        }
      }
      // After a grid: how far the fitted model was off at the target before placing it again (the
      // drift, PLUGINS-SPEC 8.8). A model placed by one target only has nothing to compare with.
      // After a placement by hand, the same: how far off the placement was (8.8.1); the target
      // then sets the center, the rest of what the hand set stays.
      Json fitted = from_model ? current->values[eye_key(e)].value("fitted", Json::array({"center"}))
                               : Json::array({"center"});
      const bool after_grid = from_model && fitted.size() > 1;
      const bool by_hand = from_model && placed_by_hand(current->values[eye_key(e)]);
      if (by_hand && std::find(fitted.begin(), fitted.end(), Json("center")) == fitted.end()) fitted.push_back("center");
      // Where the eye is (PLUGINS-SPEC 8.12): where the last calibration found it, else where the rig
      // says, as the core aimed this eye's target from; the camera as seen from there (a placement by
      // hand keeps the camera it set).
      auto pupils = glints ? observations(samples, e, false) : std::vector<Observation>{};
      Vec3 here = view.place;
      if (from_model && placed_at) (void)model_eye_place(placed_at->values, e, here);
      seen_by(p, eye_view(rig->camera(view.camera), here), lights);  // the glint where the eye is
      turn_into_head(obs, head);
      turn_into_head(pupils, head);
      if (!by_hand) camera_from(p, view, here, head);
      double drift = kNaN;
      const double old_cx = p.cx, old_cy = p.cy;
      if (after_grid || by_hand) {
        double h = 0, v = 0;
        if (eye_unproject(geometry(p, mm_per_px, glints, direct), obs.front().x, obs.front().y, h, v)) {
          if (correction && correction->values.contains(eye_key(e))) {
            const Json& c = correction->values[eye_key(e)];
            const int terms = std::clamp(c.value("terms", 0), 0, 6);
            double t[6];
            correction_terms(h, v, terms, t);
            for (int k = 0; k < terms; ++k) {
              h += c["h"][static_cast<std::size_t>(k)].get<double>() * t[k];
              v += c["v"][static_cast<std::size_t>(k)].get<double>() * t[k];
            }
          }
          drift = std::hypot(h - obs.front().h, v - obs.front().v);
        }
      }
      if (!place(p, mm_per_px, glints, direct, obs.front())) {
        summary += std::string(summary.empty() ? "" : "; ") + eye_key(e) + ": the target is out of the model's reach";
        continue;
      }
      // Where that puts the eye in the rig, when the rig says where the camera points; placed again
      // from there until it settles.
      bool in_rig = false;
      for (int pass = 0; !by_hand && pass < 4; ++pass) {
        Vec3 at;
        if (!eye_place(glints ? pupils : obs, p, mm_per_px, direct, view, at)) break;
        const double moved = std::hypot(at.x - here.x, at.y - here.y, at.z - here.z);
        here = at;
        in_rig = true;
        if (moved < 0.02) break;  // mm: settled
        aim(obs, here, distance, head);
        aim(pupils, here, distance, head);
        camera_from(p, view, here, head);
        if (!place(p, mm_per_px, glints, direct, obs.front())) break;
      }
      if (in_rig) found_eyes[static_cast<std::size_t>(e)] = here;
      if (!std::isnan(drift)) {
        m.values["drift"].push_back({{"time", wall_time_now()}, {"group", eye_key(e)}, {"error_deg", drift},
                                     {"shift_px", {p.cx - old_cx, p.cy - old_cy}}});
        m.quality["drift_deg"][eye_key(e)] = drift;
        char buf[96];
        std::snprintf(buf, sizeof buf, "%s was %.2f° off", eye_key(e), drift);
        summary += std::string(summary.empty() ? "" : "; ") + buf;
      }
      m.values[eye_key(e)] = encode(p, mm_per_px, iris_mm, glints, direct, fitted);
      if (signal_) {
        (void)fit_signal("one_point", signal_observations(samples, e, in_rig ? &here : nullptr, distance, head), geometry(p, mm_per_px, glints, direct), mm_per_px,
                         previous_signal(current, e), m.values[eye_key(e)], summary, e);
      }
      if (Point c; in_rig && center_seen(samples, e, *rig, p.shape(), here, c)) {
        m.values[eye_key(e)]["center_seen_px"] = {{"x", c.x}, {"y", c.y}};  // where the head was
      }
      // A grid's range stays with what it fitted, and what a hand placed with the placement.
      if (from_model && current->values[eye_key(e)].contains("range_deg")) {
        m.values[eye_key(e)]["range_deg"] = current->values[eye_key(e)]["range_deg"];
      }
      if (by_hand) m.values[eye_key(e)]["placed"] = current->values[eye_key(e)]["placed"];
      if (from_iris) {
        char buf[96];
        std::snprintf(buf, sizeof buf, "%s: %.4f mm/px from the iris (%.1f mm wide)", eye_key(e), mm_per_px, iris_mm);
        summary += std::string(summary.empty() ? "" : "; ") + buf;
      }
      if (!from_model && kept_correction.contains(eye_key(e))) {
        kept_correction.erase(eye_key(e));  // fitted for another model
        correction_changed = true;
      }
    }
    if (m.values.size() <= 1) {  // only the drift list: no eye placed
      result.message = summary;
      return result;
    }
    result.models.push_back(std::move(m));  // the eye model first, then the head model
    add_head_model(result, result.models.back(), found_eyes, summary, placed_at != nullptr);
    result.ok = true;
    result.message = summary.empty() ? "eye model placed" : "eye model placed; " + summary;
    if (correction_changed) {
      Model c = *correction;
      c.values = kept_correction;
      result.models.push_back(std::move(c));
    }
    return result;
  }

  FitResult fit_grid(const std::vector<TaggedSample>& samples, const Models& models, const SettingsSnapshot& s,
                     const HeadPose& head) {
    FitResult result;
    const auto current = models.get(eye_model_);
    const auto placed_at = models.get(head_model_);  // where it last found the eyes
    const bool glints = s.get(use_glints_);
    const auto rig = rig_of(models, cameras_);
    Model eye;
    eye.id = eye_model_.id();
    eye.source = "fitted";
    eye.by = name_ + ": Calibrate, grid";
    eye.values = Json::object();
    Model correction;
    correction.id = correction_model_.id();
    correction.source = "fitted";
    correction.by = eye.by;
    correction.values = Json::object();
    correction.quality = {{"error_deg", Json::object()}, {"max_error_deg", Json::object()},
                          {"model_error_deg", Json::object()}};
    std::string summary;
    auto note = [&](const std::string& text) { summary += std::string(summary.empty() ? "" : "; ") + text; };
    std::array<std::optional<Vec3>, kEyeCount> found_eyes;  // where each eye is in the rig, when found
    const double distance = target_distance(s);
    for (int e = 0; e < kEyeCount; ++e) {
      auto obs = observations(samples, e, glints);
      if (obs.size() < 5) {
        note(std::string(eye_key(e)) + ": too few targets seen (" + std::to_string(obs.size()) + " of at least 5)");
        continue;
      }
      // The pupil's own positions, for where the eye is in the image (with glints, the fit's inputs
      // are the pupil-to-glint vectors).
      auto pupils = glints ? observations(samples, e, false) : std::vector<Observation>{};
      EyeView view;
      (void)eye_view_of(samples, *rig, e, view);
      bool from_iris = false;
      const double iris_mm = iris_width(s, models, e);  // the subject's, or the models' in effect (PLUGINS-SPEC 8.13)
      const double mm_per_px = pixel_size(samples, e, iris_mm, view, from_iris);
      const bool direct = view.camera_place.direct_view;
      const auto& lights = rig->camera(view.camera).lights;
      const Parameters prior = start(e, view, lights);
      Parameters p = prior;
      // What measures the cornea: eye.center's k, when the glints show (settle_shape).
      double glint_k = kNaN;
      if (double fitted = 0; center_k(samples, e, fitted)) glint_k = fitted;
      bool cornea = false;
      // Where the eye is (PLUGINS-SPEC 8.12): first where the last calibration found it, else where the
      // rig says, as the core aimed this eye's targets from; then, when the rig says where the camera
      // points, where the fitted eye shows it, and fitted again from there, with this eye's own
      // direction to each target and the camera as seen from that place.
      Vec3 here = view.place;
      if (current && current->values.contains(eye_key(e)) && placed_at) (void)model_eye_place(placed_at->values, e, here);
      bool in_rig = false, reached = true;
      for (int pass = 0; pass < 4; ++pass) {
        if (pass == 0) {
          turn_into_head(obs, head);
          turn_into_head(pupils, head);
        } else {
          aim(obs, here, distance, head);
          aim(pupils, here, distance, head);
        }
        camera_from(p, view, here, head);
        if (pass == 0) {
          // Start from the target nearest straight ahead.
          const auto nearest = std::min_element(obs.begin(), obs.end(), [](const Observation& a, const Observation& b) {
            return std::hypot(a.h, a.v) < std::hypot(b.h, b.v);
          });
          if (!place(p, mm_per_px, glints, direct, *nearest)) {
            reached = false;
            break;
          }
        }
        const double gain0 = geometry(p, mm_per_px, glints, direct).gain;
        fit_parameters(p, prior, obs, mm_per_px, glints, direct, gain0);
        cornea = settle_shape(p, glints, glint_k, eye_view(rig->camera(view.camera), here), lights);
        Vec3 at;
        if (!eye_place(glints ? pupils : obs, p, mm_per_px, direct, view, at)) break;
        const double moved = std::hypot(at.x - here.x, at.y - here.y, at.z - here.z);
        here = at;
        in_rig = true;
        if (moved < 0.02) break;  // mm: settled
      }
      if (!reached) {
        note(std::string(eye_key(e)) + ": the targets are out of the model's reach (check the camera settings)");
        continue;
      }
      if (in_rig) found_eyes[static_cast<std::size_t>(e)] = here;
      const EyeGeometry g = geometry(p, mm_per_px, glints, direct);
      // With a signal (PLUGINS-SPEC 8.8.2): its part fitted on the pupil's geometry, and the
      // correction on what it leaves.
      Json signal_values;
      std::vector<SignalObservation> signal_obs;
      if (signal_) {
        signal_obs = signal_observations(samples, e, in_rig ? &here : nullptr, distance, head);
        Json fitted_signal = Json::object();
        if (!fit_signal("grid", signal_obs, g, mm_per_px, nullptr, fitted_signal, summary, e)) continue;
        signal_values = fitted_signal["signal"];
      }

      // What the model leaves, in gaze angles, and a polynomial on it.
      std::vector<std::array<double, 6>> rows;
      std::vector<double> dh, dv;
      double model2 = 0;
      auto leave = [&](double target_h, double target_v, double h, double v) {
        std::array<double, 6> t{};
        correction_terms(h, v, 6, t.data());
        rows.push_back(t);
        dh.push_back(target_h - h);
        dv.push_back(target_v - v);
        model2 += (target_h - h) * (target_h - h) + (target_v - v) * (target_v - v);
      };
      if (signal_) {
        for (const auto& o : signal_obs) {
          double h = 0, v = 0;
          if (signal_->gaze(o.values, g, mm_per_px, signal_values, Point{0, 0}, h, v)) leave(o.h, o.v, h, v);
        }
      } else {
        for (const auto& o : obs) {
          double h = 0, v = 0;
          if (eye_unproject(g, o.x, o.y, h, v)) leave(o.h, o.v, h, v);
        }
      }
      if (rows.size() < 5) {
        note(std::string(eye_key(e)) + ": the model doesn't reach the targets (check the camera settings)");
        continue;
      }
      const double model_rms = std::sqrt(model2 / static_cast<double>(rows.size()));
      if (model_rms > 5.0) {
        char buf[160];
        std::snprintf(buf, sizeof buf, "%s: the model misses the targets by %.1f° (check the camera settings)",
                      eye_key(e), model_rms);
        note(buf);
        continue;
      }
      const int terms = rows.size() >= 9 && s.get(correction_) == "quadratic" ? 6 : 3;
      std::vector<double> ch, cv;
      if (!least_squares(rows, dh, terms, ch) || !least_squares(rows, dv, terms, cv)) {
        note(std::string(eye_key(e)) + ": the targets don't separate");
        continue;
      }
      double sum2 = 0, worst = 0;
      for (std::size_t i = 0; i < rows.size(); ++i) {
        double rh = dh[i], rv = dv[i];
        for (std::size_t k = 0; k < static_cast<std::size_t>(terms); ++k) {
          rh -= ch[k] * rows[i][k];
          rv -= cv[k] * rows[i][k];
        }
        sum2 += rh * rh + rv * rv;
        worst = std::max(worst, std::hypot(rh, rv));
      }
      const double rms = std::sqrt(sum2 / static_cast<double>(rows.size()));
      // The camera's direction isn't fitted: the rig's, seen from where the eye is (PLUGINS-SPEC 8.12).
      Json fitted = Json::array({"center", "pupil_distance", "kappa"});
      if (cornea) fitted.push_back("cornea");
      if (in_rig) fitted.push_back("place");
      eye.values[eye_key(e)] = encode(p, mm_per_px, iris_mm, glints, direct, fitted);
      if (signal_) eye.values[eye_key(e)]["signal"] = signal_values;
      if (Point c; in_rig && center_seen(samples, e, *rig, p.shape(), here, c)) {
        eye.values[eye_key(e)]["center_seen_px"] = {{"x", c.x}, {"y", c.y}};  // where the head was
      }
      // How far this eye's targets went: beyond them the model extrapolates (the gaze basis, 8.8).
      GazeRange range;
      if (signal_) {
        for (const auto& o : signal_obs) range.add(o.h, o.v);
      } else {
        for (const auto& o : obs) range.add(o.h, o.v);
      }
      eye.values[eye_key(e)]["range_deg"] = range.to_json();
      eye.quality["model_error_deg"][eye_key(e)] = model_rms;
      eye.quality["targets"][eye_key(e)] = rows.size();
      correction.values[eye_key(e)] = {{"terms", terms}, {"scale_deg", kCorrectionScale}, {"h", ch}, {"v", cv}};
      correction.quality["error_deg"][eye_key(e)] = rms;
      correction.quality["max_error_deg"][eye_key(e)] = worst;
      correction.quality["model_error_deg"][eye_key(e)] = model_rms;
      char buf[128];
      std::snprintf(buf, sizeof buf, "%s %.2f° (model alone %.2f°)", eye_key(e), rms, model_rms);
      summary += std::string(summary.empty() ? "" : ", ") + buf;
    }
    if (eye.values.empty()) {
      result.message = summary;
      return result;
    }
    result.models.push_back(std::move(eye));  // the eye model first, its correction, then the head model
    result.models.push_back(std::move(correction));
    std::string head_said;
    add_head_model(result, result.models.front(), found_eyes, head_said, placed_at != nullptr);
    result.ok = true;
    result.message = "gaze error " + summary;
    if (!head_said.empty()) result.message += "; " + head_said;
    return result;
  }

  /// Levenberg-Marquardt: the parameters that put the pupil where it was at each target, with the
  /// typical values as priors (the targets alone barely tell kappa from where the eye is). The
  /// camera's direction and roll aren't fitted (PLUGINS-SPEC 8.12): they're the rig's, seen from
  /// where the eye is, and stay as `p` has them.
  static void fit_parameters(Parameters& p, const Parameters& prior, const std::vector<Observation>& obs,
                             double mm_per_px, bool glints, bool direct, double gain0) {
    constexpr int n = Parameters::kCount;
    constexpr double kObservationDeg = 0.25;  // how well a target's pupil is known
    // Prior widths: pupil distance (mm), kappa (deg). The center is free; 0: not fitted.
    const double widths[n] = {0, 0, 1.5, 0, 0, 0, 2, 2};
    const bool free[n] = {true, true, true, false, false, false, true, true};
    auto residuals = [&](Parameters q, std::vector<double>& r) {
      r.clear();
      const EyeGeometry g = geometry(q, mm_per_px, glints, direct);
      for (const auto& o : obs) {
        double x = 0, y = 0;
        if (!eye_project(g, o.h, o.v, x, y) || g.gain <= 0) {
          r.push_back(1e3);
          r.push_back(1e3);
          continue;
        }
        r.push_back((x - o.x) / gain0 / kRad / kObservationDeg);
        r.push_back((y - o.y) / gain0 / kRad / kObservationDeg);
      }
      Parameters pr = prior;
      for (int i = 2; i < n; ++i) {
        if (free[i] && widths[i] > 0) r.push_back((q[i] - pr[i]) / widths[i]);
      }
    };
    auto cost = [](const std::vector<double>& r) {
      double c = 0;
      for (double x : r) c += x * x;
      return c;
    };
    const double steps[n] = {0.05, 0.05, 1e-3, 1e-3, 1e-3, 1e-3, 1e-3, 1e-3};
    std::vector<double> r, rp, rm;
    residuals(p, r);
    double c = cost(r);
    double lambda = 1e-3;
    for (int iteration = 0; iteration < 100; ++iteration) {
      // The Jacobian, by central differences.
      const std::size_t m = r.size();
      std::vector<double> jac(m * n);
      for (int j = 0; j < n; ++j) {
        if (!free[j]) continue;  // its column stays 0
        Parameters plus = p, minus = p;
        plus[j] += steps[j];
        minus[j] -= steps[j];
        residuals(plus, rp);
        residuals(minus, rm);
        for (std::size_t i = 0; i < m; ++i) jac[i * n + static_cast<std::size_t>(j)] = (rp[i] - rm[i]) / (2 * steps[j]);
      }
      std::vector<double> a(n * n, 0.0), b(n, 0.0);
      for (std::size_t i = 0; i < m; ++i) {
        for (std::size_t j = 0; j < n; ++j) {
          b[j] -= jac[i * n + j] * r[i];
          for (std::size_t k = 0; k < n; ++k) a[j * n + k] += jac[i * n + j] * jac[i * n + k];
        }
      }
      for (int j = 0; j < n; ++j) {
        if (!free[j]) a[static_cast<std::size_t>(j * n + j)] = 1.0;  // held: its step solves to 0
      }
      bool improved = false;
      double last_step = 0;
      while (lambda < 1e8) {
        std::vector<double> damped = a, delta;
        for (std::size_t j = 0; j < n; ++j) damped[j * n + j] += lambda * std::max(a[j * n + j], 1e-9);
        if (!solve(damped, b, delta)) {
          lambda *= 10;
          continue;
        }
        Parameters q = p;
        for (int j = 0; j < n; ++j) q[j] += delta[static_cast<std::size_t>(j)];
        q.pupil_distance = std::clamp(q.pupil_distance, EyeShape::kMinPupilDistanceMm, EyeShape::kMaxPupilDistanceMm);
        for (double* angle : {&q.azimuth, &q.elevation, &q.roll}) *angle = std::clamp(*angle, -80.0, 80.0);
        residuals(q, rp);
        const double cq = cost(rp);
        if (cq < c) {
          last_step = 0;
          for (double d : delta) last_step = std::max(last_step, std::abs(d));
          const double gain = c - cq;
          p = q;
          r = rp;
          c = cq;
          lambda = std::max(lambda / 3, 1e-9);
          improved = true;
          if (gain < 1e-10 * std::max(1.0, c)) last_step = 0;
          break;
        }
        lambda *= 4;
      }
      if (!improved || last_step < 1e-7) break;
    }
  }

  Param<double> amplitude_, settle_, collect_;
  Param<std::string> correction_;
  std::string amplitude_path_;
  Param<bool> use_glints_;
  Param<int> grid_;
  In<out::PupilCenter> center_;
  In<out::Glints> glints_;
  In<out::TorsionAngle> torsion_;
  In<out::IrisSize> iris_;
  Out<out::GazeAngles> angles_;
  Out<out::GazeDirection> direction_;
  Out<out::GazeEyeOrientation> orientation_;
  In<out::HeadOrientation> head_;
  Out<out::GazeWorld> world_;
  std::shared_ptr<const Rig> world_rig_;  // on_head_ is for this cameras' model and this layout
  const void* world_layout_ = nullptr;
  std::array<bool, kEyeCount> on_head_{};
  BothEyesGaze both_;
  In<out::EyelidsLandmarks> corners_;
  std::shared_ptr<const Model> decoded_eye_, decoded_correction_, decoded_head_;
  std::shared_ptr<const Rig> decoded_rig_;
  const void* decoded_layout_ = nullptr;
  std::array<Decoded, kEyeCount> eyes_{};
  // Following the head (PLUGINS-SPEC 8.12, part 2b).
  Param<bool> follow_head_;
  In<out::HeadSlip> slip_;
  In<out::HeadPosition> position_;
  ModelIn cameras_;                                   // the cameras' model (PLUGINS-SPEC 8.14)
  ModelOut eye_model_, correction_model_, head_model_;  // what it fits
  std::array<GlobeOf, kEyeCount> globes_;           // each eye's globe this frame (place_eyes)
  std::array<EyeGeometry, kEyeCount> now_{};        // each eye's model there
  std::array<Point, kEyeCount> shift_{};            // how far its center moved
  std::array<Quaternion, kEyeCount> turn_{};         // how its camera has turned in the head's frame
  std::string name_ = "gaze.eye_model";
  std::unique_ptr<EyeModelSignal> signal_;  // a plugin's (PLUGINS-SPEC 8.8.2), or none
  mutable std::vector<double> signal_buf_;

  /// Calibrate by hand (PLUGINS-SPEC 8.8.1): the eye model as placed on the frame held.
  FitResult fit_by_hand(const std::vector<TaggedSample>& samples, const Models& models, const SettingsSnapshot& s,
                        const HeadPose& head) {
    FitResult result;
    if (samples.empty() || !samples.front().sample) {
      result.message = "no frame to place on";
      return result;
    }
    const TaggedSample& frame = samples.front();
    const Json& placed = frame.placed;
    if (!placed.is_object()) {
      result.message = "nothing was placed";
      return result;
    }
    const bool zero = placed.value("zero", false);
    Model m;
    m.id = eye_model_.id();
    m.source = "by hand";
    m.by = name_ + ": Calibrate by hand";
    m.values = {{"drift", Json::array()}};
    m.quality = {{"by_hand", true}, {"zero", zero}};
    const auto rig = rig_of(models, cameras_);
    std::string summary;
    auto note = [&](const std::string& text) { summary += std::string(summary.empty() ? "" : "; ") + text; };
    int done = 0;
    std::array<std::optional<Vec3>, kEyeCount> found_eyes;  // where each globe is in the head, when found
    for (int e = 0; e < kEyeCount; ++e) {
      if (!placed.contains(eye_key(e))) continue;
      const Json& hand = placed[eye_key(e)];
      const std::string eye = eye_key(e);
      EyeView view;
      if (!eye_view_of(*frame.sample, *rig, e, view)) {
        note(eye + ": no view of it on the frame");
        continue;
      }
      Parameters p = start(e, view, rig->camera(view.camera).lights);  // the rig's camera, typical kappa
      const Json c = hand.value("center", Json());
      const double mm_per_px = hand.value("mm_per_px", 0.0);
      if (!c.is_array() || c.size() != 2 || !c[0].is_number() || !c[1].is_number() || !(mm_per_px > 0)) {
        note(eye + ": the globe's center and size are needed");
        continue;
      }
      p.cx = c[0].get<double>();
      p.cy = c[1].get<double>();
      // The eye's shape as the hand set it, its size (the pupil's distance) and its cornea; none
      // set, the default eye's.
      const bool shaped = hand.contains("shape");
      if (shaped && !eye_shape_from_json(hand["shape"], p.proportions)) {
        char buf[160];
        std::snprintf(buf, sizeof buf, "%s: no eye has that shape: the pupil's distance %.0f to %.0f mm, the cornea's "
                      "center between the pupil and the cornea's reach", eye.c_str(), EyeShape::kMinPupilDistanceMm,
                      EyeShape::kMaxPupilDistanceMm);
        note(buf);
        continue;
      }
      p.pupil_distance = p.proportions.pupil_distance_mm;
      if (const Json k = hand.value("kappa_deg", Json()); k.is_array() && k.size() == 2) {
        p.kappa_h = k[0].get<double>();
        p.kappa_v = k[1].get<double>();
      }
      // The globe in 3D (PLUGINS-SPEC 8.12, part 4), as the fits find it: on the camera's line of sight
      // through where it was placed, at the head's distance as the rig says; the camera's direction
      // then seen from there (decision 12), unless the zero aims it below. Needs the camera's pose.
      Vec3 here;
      const bool in_rig = eye_center_from_image(view.pose, p.cx, p.cy, view.place.x, here);
      if (in_rig) camera_from(p, view, here, head);
      const bool direct = view.camera_place.direct_view;
      Json what = shaped ? Json::array({"center", "scale", "shape", "kappa"}) : Json::array({"center", "scale", "kappa"});
      double x = 0, y = 0;
      bool tracked = false;
      const bool pupil = eye_input(*frame.sample, center_, glints_, e, false, x, y, tracked);
      if (pupil && std::hypot(x - p.cx, y - p.cy) >= p.pupil_distance / mm_per_px) {
        note(eye + ": the pupil is farther from the globe's center than the eye allows: make the globe bigger, or move it");
        continue;
      }
      char buf[160];
      if (zero) {
        if (!pupil) {
          note(eye + ": no pupil on the frame, so no zero from it");
          continue;
        }
        if (!aim_camera(p, mm_per_px, direct, x, y)) {
          note(eye + ": no camera direction shows this pupil for straight ahead");
          continue;
        }
        what.push_back("zero");
        std::snprintf(buf, sizeof buf, "%s: zero on its frame, the camera %.1f° azimuth, %.1f° elevation from the eye",
                      eye.c_str(), p.azimuth, p.elevation);
        note(buf);
      } else if (pupil) {
        double h = 0, v = 0;
        if (eye_unproject(geometry(p, mm_per_px, false, direct), x, y, h, v)) {
          std::snprintf(buf, sizeof buf, "%s looking %.1f° %s, %.1f° %s on its frame", eye.c_str(), std::abs(h),
                        h >= 0 ? "right" : "left", std::abs(v), v >= 0 ? "up" : "down");
          note(buf);
        }
      }
      // The globe was drawn from the width (PLUGINS-SPEC 8.13): the subject's, or the models' in effect.
      m.values[eye] = encode(p, mm_per_px, iris_width(s, models, e), false, direct, Json::array());
      // With a signal (PLUGINS-SPEC 8.8.2): its part from the frame, gazing where the pupil says.
      if (signal_) {
        double h = 0, v = 0;
        std::vector<double> values;
        if (pupil && eye_unproject(geometry(p, mm_per_px, false, direct), x, y, h, v) &&
            signal_->read(*frame.sample, e, values)) {
          (void)fit_signal("by_hand", {SignalObservation{h, v, values}}, geometry(p, mm_per_px, false, direct), mm_per_px,
                           nullptr, m.values[eye], summary, e);
        } else {
          note(eye + ": no gaze signal on the frame, so no gaze from it");
        }
      }
      if (in_rig) found_eyes[static_cast<std::size_t>(e)] = here;
      // The eye's corners (PLUGINS-SPEC 24.10), when placed: each one's direction from the eye's center
      // on the lids' sphere, from the cornea's apex, or bigger when a corner shows beyond its outline.
      // Seen as the model sees the eye: orthographically.
      if (const Json k = hand.value("corners", Json()); k.is_object()) {
        auto point = [&](const char* name, double& x, double& y) {
          const Json c2 = k.value(name, Json());
          if (!c2.is_array() || c2.size() != 2 || !c2[0].is_number() || !c2[1].is_number()) return false;
          x = c2[0].get<double>();
          y = c2[1].get<double>();
          return std::isfinite(x) && std::isfinite(y);
        };
        double ix = 0, iy = 0, ox = 0, oy = 0;
        if (point("inner", ix, iy) && point("outer", ox, oy)) {
          const CameraAxes ax = camera_axes(EyeCamera{p.azimuth, p.elevation, p.roll, direct});
          const double ri = std::hypot(ix - p.cx, iy - p.cy) * mm_per_px, ro = std::hypot(ox - p.cx, oy - p.cy) * mm_per_px;
          const double rho = std::max(p.shape().apex_mm(), std::max(ri, ro) / 0.98);
          auto direction = [&](double x, double y) {
            const double a = (x - p.cx) * mm_per_px, b = (y - p.cy) * mm_per_px;
            const double w = std::sqrt(std::max(0.0, rho * rho - a * a - b * b));
            const V3 d{(a * ax.right.x + b * ax.down.x + w * ax.toward.x) / rho,
                       (a * ax.right.y + b * ax.down.y + w * ax.toward.y) / rho,
                       (a * ax.right.z + b * ax.down.z + w * ax.toward.z) / rho};
            return Json{{"h", std::atan2(-d.y, d.x) / kRad}, {"v", std::asin(std::clamp(d.z, -1.0, 1.0)) / kRad}};
          };
          m.values[eye]["lids"] = {{"radius_mm", rho}, {"inner", direction(ix, iy)}, {"outer", direction(ox, oy)}};
          m.values[eye]["corners_px"] = {{"inner", {ix, iy}}, {"outer", {ox, oy}}};
          what.push_back("corners");
        } else {
          note(eye + ": the corners need both, inner and outer");
        }
      }
      m.values[eye]["placed"] = what;
      ++done;
    }
    if (done == 0) {
      result.message = summary.empty() ? "nothing was placed" : summary;
      return result;
    }
    result.models.push_back(std::move(m));  // the eye model first, then the head model
    add_head_model(result, result.models.back(), found_eyes, summary, models.get(head_model_) != nullptr);
    result.ok = true;
    result.message = "placed by hand" + (summary.empty() ? std::string() : "; " + summary);
    // An alternative to a grid: its correction was fitted on the grid's model.
    if (models.get(correction_model_)) result.cleared.push_back(correction_model_.id());
    return result;
  }
};


}  // namespace

void declare_subject(Settings& s) {
  ParamDesc d;
  d.path = kSubjectIrisMm;
  d.label = "Iris width";
  d.type = ParamType::Double;
  d.default_value = 11.7;
  d.min = 8;
  d.max = 16;
  d.units = "mm";
  d.help = "The iris's true width, white to white, the subject's: the ruler every calibration reads. The pixel size "
           "at the eye is this width over the iris's width in the image, and Calibrate by hand draws the iris and "
           "the globe from it. About 11.7 mm in adults. Set in Calibrate; locked while a model made with it is in "
           "effect.";
  (void)s.declare_per_eye(std::move(d));
}

double subject_iris_mm(const SettingsSnapshot& s, int eye) {
  const int i = s.index_of(std::string(kSubjectIrisMm) + (eye == 0 ? ".left" : ".right"));
  if (i < 0) return kNaN;
  const auto* v = std::get_if<double>(&s.value(i));
  return v ? *v : kNaN;
}

double model_iris_mm(const Model& m, int eye) {
  const char* key = eye_key(eye);
  for (const Json* at : {&m.values, m.values.is_object() && m.values.contains("groups") ? &m.values["groups"] : nullptr}) {
    if (!at || !at->is_object() || !at->contains(key)) continue;
    const Json& e = (*at)[key];
    if (e.is_object() && e.contains("iris_mm") && e["iris_mm"].is_number()) return e["iris_mm"].get<double>();
  }
  return kNaN;
}

std::array<IrisLock, kEyeCount> iris_locks(const ModelStore& models) {
  std::array<IrisLock, kEyeCount> out{};
  auto all = models.all();
  // The eye model's first: it's the one the lock names when several were made with the width.
  std::stable_partition(all.begin(), all.end(), [](const auto& m) { return m->id == "oi/model/eye"; });
  for (const auto& m : all) {
    for (int e = 0; e < kEyeCount; ++e) {
      IrisLock& l = out[static_cast<std::size_t>(e)];
      if (l.locked()) continue;
      const double mm = model_iris_mm(*m, e);
      if (mm > 0) l = {mm, m->id};
    }
  }
  return out;
}

double iris_width(const SettingsSnapshot& s, const Models& models, int eye) {
  if (models.store_ == nullptr) return subject_iris_mm(s, eye);
  const IrisLock lock = iris_locks(*models.store_)[static_cast<std::size_t>(eye)];
  return lock.locked() ? lock.mm : subject_iris_mm(s, eye);
}

double iris_radius_px(const SampleBlock& sample, const SettingsSnapshot& s, const Models& models, const Model* eye_model,
                      const Rig& rig, int eye, int camera) {
  const double iris_mm = iris_width(s, models, eye);
  if (!(iris_mm > 0)) return kNaN;
  double mm_per_px = kNaN;
  EyeView first;
  if (eye_view_of(sample, rig, eye, first) && first.camera == camera) {
    if (ModelEye m; eye_model != nullptr && eye_model->values.contains(eye_key(eye)) &&
                    model_eye(eye_model->values[eye_key(eye)], m)) {
      mm_per_px = m.mm_per_px;
    }
  }
  if (!(mm_per_px > 0)) mm_per_px = eye_view_in(rig, eye, camera).mm_per_px;  // the camera's, where eyes usually are
  return mm_per_px > 0 ? 0.5 * iris_mm / mm_per_px : kNaN;
}

std::string iris_lock_reason(const IrisLock& lock) {
  if (!lock.locked()) return {};
  const OutputDef* def = OutputCatalog::instance().find(lock.model);
  const std::string what = lock.model == "oi/model/eye" ? std::string("the eye model")
                           : def                         ? def->name
                                                         : lock.model;
  return "Locked: " + what + " was made with it. Clear the calibration, or reset that model, to change it.";
}

RigCameraPose rig_camera_pose(const CameraRig& rig) {
  RigCameraPose p;
  p.position = {.x = rig.x, .y = rig.y, .z = rig.z};
  // Its body's axes from its yaw, pitch and roll; through a mirror, its image's right is flipped.
  camera_body_axes(rig, p.forward, p.right, p.down);
  if (rig.mirror) p.right = {.x = -p.right.x, .y = -p.right.y, .z = -p.right.z};
  if (!(rig.pixel_size > 0) || !(rig.focal_length > 0)) return p;
  p.f_px = rig.focal_length / (rig.pixel_size * 1e-3);
  if (rig.sensor_width > 0 && rig.sensor_height > 0) {
    p.cx = (rig.sensor_width - 1) / 2.0 + rig.principal_x;
    p.cy = (rig.sensor_height - 1) / 2.0 + rig.principal_y;
    p.known = true;
  }
  return p;
}

SlipGeometry slip_geometry(const EyeView& view, const std::vector<RigLight>& lights, const EyeShape& shape) {
  SlipGeometry g;
  const double p = shape.pupil_distance_mm, c = shape.cornea_offset_mm, r = shape.cornea_radius_mm;
  // The cornea's center, the eye looking straight ahead where it usually is; the camera, and the
  // nearest light (none: a light at the camera).
  const V3 cornea = {view.place.x + c, view.place.y, view.place.z};
  const V3 lens = {view.pose.position.x, view.pose.position.y, view.pose.position.z};
  const V3 to_camera = {lens.x - cornea.x, lens.y - cornea.y, lens.z - cornea.z};
  const double camera = std::sqrt(dot(to_camera, to_camera));
  double light = camera;
  V3 nearest = lens;
  for (const auto& l : lights) {
    const V3 d = {l.x - cornea.x, l.y - cornea.y, l.z - cornea.z};
    if (const double dl = std::sqrt(dot(d, d)); dl < light) {
      light = dl;
      nearest = {l.x, l.y, l.z};
    }
  }
  if (camera > 1.0 && light > 1.0) {
    g.glint_shift = std::max(0.1, 1.0 - r / 2 * (1.0 / light + 1.0 / camera));
  }
  // In the image: the glint, on the cornea's surface, is nearer the camera than the pupil, so its
  // image moves that much more for the same move (5 % at 70 mm).
  const double glint_depth = view.distance - c - r;
  if (glint_depth > 1.0 && view.distance > p) g.glint_shift *= (view.distance - p) / glint_depth;
  const double share = c * g.glint_shift / p;
  g.k = share / (1.0 - share);
  const double gain = (1.0 + g.k) * g.glint_shift - g.k;  // how far q moves for the eye's own move
  // The center's image moves less than the pupil's: it's farther.
  const double depth = view.distance > p ? (view.distance - p) / view.distance : 1.0;
  if (gain > 0.2) g.scale = depth / gain;
  g.to_center = {g.scale, 0.0, 0.0, g.scale};
  if (!view.pose.known) return g;
  g.ax = view.pose.cx;
  g.ay = view.pose.cy;
  // Through the rig's pinhole: the eye moved 1 mm left, then 1 mm up (finite differences over half
  // a mm each way).
  std::array<EyeImagePoints, 4> at{};
  constexpr double kStep = 0.5;  // mm
  const V3 o = {view.place.x, view.place.y, view.place.z};
  const std::array<V3, 4> places = {V3{o.x, o.y - kStep, o.z}, V3{o.x, o.y + kStep, o.z}, V3{o.x, o.y, o.z - kStep},
                                    V3{o.x, o.y, o.z + kStep}};
  for (std::size_t i = 0; i < 4; ++i) {
    if (!eye_image_points(view.pose, shape, nearest, places[i], at[i])) return g;
  }
  auto per_mm = [&](double EyeImagePoints::* x, double EyeImagePoints::* y) {
    return std::array<double, 4>{(at[1].*x - at[0].*x) / (2 * kStep), (at[3].*x - at[2].*x) / (2 * kStep),
                                 (at[1].*y - at[0].*y) / (2 * kStep), (at[3].*y - at[2].*y) / (2 * kStep)};
  };
  g.pupil_per_mm = per_mm(&EyeImagePoints::px, &EyeImagePoints::py);
  g.glint_per_mm = per_mm(&EyeImagePoints::gx, &EyeImagePoints::gy);
  g.center_per_mm = per_mm(&EyeImagePoints::cx, &EyeImagePoints::cy);
  // q's move per mm, inverted: the center's move for q's.
  std::array<double, 4> q{};
  for (std::size_t i = 0; i < 4; ++i) q[i] = (1 + g.k) * g.glint_per_mm[i] - g.k * g.pupil_per_mm[i];
  const double det = q[0] * q[3] - q[1] * q[2];
  if (!(std::abs(det) > 1e-9)) return g;
  const std::array<double, 4> inv = {q[3] / det, -q[1] / det, -q[2] / det, q[0] / det};
  const auto& m = g.center_per_mm;
  g.to_center = {m[0] * inv[0] + m[1] * inv[2], m[0] * inv[1] + m[1] * inv[3], m[2] * inv[0] + m[3] * inv[2],
                 m[2] * inv[1] + m[3] * inv[3]};
  g.exact = true;
  return g;
}

Point eye_center_in_image(const SlipGeometry& g, const Point& glint, const Point& pupil) {
  // q doesn't move when the eye turns; about the lens's center, to_center makes its moves the
  // center's image's when the eye moves against the camera.
  const double qx = (1 + g.k) * glint.x - g.k * pupil.x - g.ax, qy = (1 + g.k) * glint.y - g.k * pupil.y - g.ay;
  const auto& m = g.to_center;
  return {g.ax + m[0] * qx + m[1] * qy, g.ay + m[2] * qx + m[3] * qy};
}

bool rig_project(const RigCameraPose& pose, const Vec3& point, double& x, double& y) {
  if (!pose.known) return false;
  const V3 r = {point.x - pose.position.x, point.y - pose.position.y, point.z - pose.position.z};
  const double z = r.x * pose.forward.x + r.y * pose.forward.y + r.z * pose.forward.z;
  if (!(z > 0)) return false;
  x = pose.cx + pose.f_px * (r.x * pose.right.x + r.y * pose.right.y + r.z * pose.right.z) / z;
  y = pose.cy + pose.f_px * (r.x * pose.down.x + r.y * pose.down.y + r.z * pose.down.z) / z;
  return true;
}

bool eye_center_from_image(const RigCameraPose& pose, double x, double y, double forward_x, Vec3& center) {
  if (!pose.known) return false;
  const double u = (x - pose.cx) / pose.f_px, w = (y - pose.cy) / pose.f_px;
  const Vec3 d = {.x = pose.forward.x + u * pose.right.x + w * pose.down.x,
                  .y = pose.forward.y + u * pose.right.y + w * pose.down.y,
                  .z = pose.forward.z + u * pose.right.z + w * pose.down.z};
  if (std::abs(d.x) < 1e-6) return false;  // a camera looking along the plane: no crossing
  const double t = (forward_x - pose.position.x) / d.x;
  if (!(t > 0)) return false;
  center = {.x = forward_x, .y = pose.position.y + t * d.y, .z = pose.position.z + t * d.z};
  return true;
}

void camera_seen_from(const RigCameraPose& pose, const Vec3& center, double& azimuth, double& elevation, double& distance) {
  const V3 rel = {pose.position.x - center.x, pose.position.y - center.y, pose.position.z - center.z};
  distance = std::sqrt(dot(rel, rel));
  if (!(distance > 0)) return;
  elevation = std::asin(std::clamp(rel.z / distance, -1.0, 1.0)) / kRad;
  azimuth = std::atan2(-rel.y, rel.x) / kRad;  // to the subject's right is -y
}

EyeView eye_view(const CameraRig& rig, int eye) {
  return eye_view(rig, usual_eye_places()[eye == 0 ? 0 : 1]);  // the head model before a calibration (8.14)
}

EyeView eye_view(const CameraRig& rig, const Vec3& place) {
  EyeView v;
  v.place = place;
  v.pose = rig_camera_pose(rig);
  // The camera seen from this eye (PLUGINS-SPEC 8.14): its direction, distance and image's turn from
  // where the eye usually is, all worked out from the camera's pose, never typed.
  v.camera_place.direct_view = !rig.mirror;
  double d = 0.0;
  if (camera_from_globe(v.pose, v.place, !rig.mirror, v.camera_place, d)) v.distance = d;
  v.mm_per_px = rig.mm_per_px(v.distance - EyeShape{}.pupil_distance_mm);  // at the default eye's pupil
  return v;
}

bool eye_view_of(const SampleBlock& sample, const Rig& rig, int eye, EyeView& out) {
  const int view = sample.layout().view_of(static_cast<Eye>(eye));
  if (view < 0) return false;
  out = eye_view_in(rig, eye, sample.info.views[static_cast<std::size_t>(view)].camera);
  return true;
}

EyeView eye_view_in(const Rig& rig, int eye, int camera, const Model* head_model) {
  Vec3 place = usual_eye_places()[eye == 0 ? 0 : 1];
  if (head_model != nullptr) (void)model_eye_place(head_model->values, eye, place);
  EyeView out = eye_view(rig.camera(camera), place);
  out.camera = camera;
  return out;
}

bool eye_view_of(const std::vector<TaggedSample>& samples, const Rig& rig, int eye, EyeView& out) {
  for (const auto& t : samples) {
    if (t.sample && eye_view_of(*t.sample, rig, eye, out)) return true;
  }
  return false;
}

HeadPose calibrated_head(const Json& values) {
  HeadPose h;
  if (!values.is_object() || !values.contains("head") || !values["head"].is_object()) return h;
  const Json& head = values["head"];
  h.position = {.x = 0.0, .y = head.value("left_mm", 0.0), .z = head.value("up_mm", 0.0)};
  const double half = head.value("roll_deg", 0.0) * kRad / 2;  // right-hand about forward: right ear down +
  h.orientation = {.w = std::cos(half), .x = std::sin(half), .y = 0.0, .z = 0.0};
  return h;
}

namespace {
Vec3 into_head(const HeadPose& h, const Vec3& p);
}  // namespace

std::array<Vec3, kEyeCount> eyes_with_head_pose(const std::array<Vec3, kEyeCount>& places, const HeadPose& found,
                                                const HeadPose& head, const std::array<bool, kEyeCount>& on_world) {
  std::array<Vec3, kEyeCount> out = places;
  for (std::size_t e = 0; e < out.size(); ++e) {
    if (!on_world[e]) continue;
    const Vec3 r = rotate(head.orientation, into_head(found, places[e]));  // on the head, then where it is now
    out[e] = {.x = head.position.x + r.x, .y = head.position.y + r.y, .z = head.position.z + r.z};
  }
  return out;
}

namespace {

/// A point of the rig's frame in the frame of a head at `h`.
Vec3 into_head(const HeadPose& h, const Vec3& p) {
  return rotate(quaternion_inverse(h.orientation),
                Vec3{.x = p.x - h.position.x, .y = p.y - h.position.y, .z = p.z - h.position.z});
}

/// A camera of the rig, seen from a head at `h`.
RigCameraPose pose_in_head(const RigCameraPose& p, const HeadPose& h) {
  const Quaternion back = quaternion_inverse(h.orientation);
  RigCameraPose out = p;
  out.position = into_head(h, p.position);
  out.forward = rotate(back, p.forward);
  out.right = rotate(back, p.right);
  out.down = rotate(back, p.down);
  return out;
}

/// A point on the head (a camera's, a light's) after the slip, in the head's frame.
Vec3 slipped(const CameraSlip& s, const Vec3& p) {
  const Vec3 r = rotate(s.rotation, p);
  return {.x = r.x + s.translation.x, .y = r.y + s.translation.y, .z = r.z + s.translation.z};
}

RigCameraPose slipped(const CameraSlip& s, const RigCameraPose& p) {
  RigCameraPose out = p;
  out.position = slipped(s, p.position);
  out.forward = rotate(s.rotation, p.forward);
  out.right = rotate(s.rotation, p.right);
  out.down = rotate(s.rotation, p.down);
  return out;
}

}  // namespace

HeadPose head_slipped(const HeadPose& at, double left_mm, double up_mm, double roll_deg) {
  const double half = roll_deg * kRad / 2;  // right-hand about forward: right ear down +
  HeadPose h;
  h.position = {.x = at.position.x, .y = at.position.y + left_mm, .z = at.position.z + up_mm};
  h.orientation = quaternion_product(Quaternion{.w = std::cos(half), .x = std::sin(half), .y = 0.0, .z = 0.0}, at.orientation);
  return h;
}

CameraSlip cameras_slipped(const HeadPose& found, double left_mm, double up_mm, double roll_deg) {
  // What's on the head, from the head as found to the head as it is: after⁻¹ × found.
  const HeadPose after = head_slipped(found, left_mm, up_mm, roll_deg);
  const Quaternion back = quaternion_inverse(after.orientation);
  CameraSlip s;
  s.rotation = quaternion_product(back, found.orientation);
  s.translation = rotate(back, Vec3{.x = found.position.x - after.position.x,
                                    .y = found.position.y - after.position.y,
                                    .z = found.position.z - after.position.z});
  return s;
}

bool globe_setup(const SampleBlock& sample, const Rig& rig, const Model* model, const Model* head_model, int eye,
                 int camera, GlobeSetup& out) {
  out = GlobeSetup{};
  if (camera < 0) return false;
  // This camera's view of the eye, and whether it's the camera the eye model was made with: the
  // eye's first view's.
  const EyeView view = eye_view_in(rig, eye, camera);
  EyeView first;
  out.model_camera = eye_view_of(sample, rig, eye, first) && first.camera == camera;
  out.rig = rig.camera(camera);
  // The eye model in effect, when a calibration found this eye; else the default's.
  const char* key = eye == 0 ? "left" : "right";
  ModelEye m;
  out.calibrated = model && model->values.contains(key) && model_eye(model->values[key], m);
  out.shape = m.shape;
  const EyeGeometry& g = m.geometry;
  // The pixel size the calibration measured is its camera's.
  if (out.model_camera) out.model_mm_per_px = m.mm_per_px;
  Vec3 place = view.place;  // the default eye model: where a typical head's eye is
  if (out.calibrated) {
    if (head_model == nullptr || !model_eye_place(head_model->values, eye, place)) {
      // Calibrated without the camera's pose: where it shows in its own camera, nowhere else.
      if (!out.model_camera) return false;
      // Calibrated without the camera's pose: where it shows, not where it is.
      out.known = true;
      out.flat.known = true;
      out.flat.calibrated = true;
      out.flat.image = {g.center_x, g.center_y};
      out.flat.camera = g.camera;
      out.flat.camera_distance_mm = view.distance;
      out.flat.mm_per_px = out.model_mm_per_px;
      return true;
    }
    out.found = calibrated_head(head_model->values);
  }
  if (!view.pose.known) return false;
  out.in_head = into_head(out.found, place);
  out.pose = view.pose;
  for (const RigLight& l : out.rig.lights) out.lights.push_back({.x = l.x, .y = l.y, .z = l.z});
  out.lights_head_fixed = out.rig.lights_head_fixed;
  out.known = true;
  out.in_3d = true;
  return true;
}

namespace {
/// The rotation that takes camera pose `from`'s axes to `to`'s (both in one frame): N F^T, the
/// axes as columns, a proper rotation whatever mirror both have.
Quaternion camera_turn(const RigCameraPose& from, const RigCameraPose& to) {
  const Vec3 f[3] = {from.forward, from.right, from.down}, n[3] = {to.forward, to.right, to.down};
  auto column = [&](double Vec3::* axis) {
    Vec3 c{.x = 0.0, .y = 0.0, .z = 0.0};
    for (int k = 0; k < 3; ++k) {
      c.x += f[k].*axis * n[k].x;
      c.y += f[k].*axis * n[k].y;
      c.z += f[k].*axis * n[k].z;
    }
    return c;
  };
  return quaternion_from_axes(column(&Vec3::x), column(&Vec3::y), column(&Vec3::z));
}
}  // namespace

bool globe_now(const GlobeSetup& setup, const HeadPose* head, const CameraSlip& slip, GlobeInView& out) {
  std::vector<Vec3> lights = std::move(out.lights);  // its room, kept
  lights.clear();
  out = GlobeInView{};
  out.lights = std::move(lights);
  if (!setup.known) return false;
  if (!setup.in_3d) {
    out.known = setup.flat.known;
    out.calibrated = setup.flat.calibrated;
    out.image = setup.flat.image;
    out.camera = setup.flat.camera;
    out.camera_distance_mm = setup.flat.camera_distance_mm;
    out.mm_per_px = setup.flat.mm_per_px;
    return true;
  }
  out.calibrated = setup.calibrated;
  // Everything in the head's frame: the globe; the camera, on the head as the calibration found the
  // head, slipped, or on the world, through the head's pose now.
  out.in_head = setup.in_head;
  const HeadPose& now = head ? *head : setup.found;
  const RigCameraPose found = pose_in_head(setup.pose, setup.found);
  const RigCameraPose camera = setup.rig.head_fixed ? slipped(slip, found) : pose_in_head(setup.pose, now);
  out.camera_turn = camera_turn(found, camera);
  double x = 0.0, y = 0.0;
  if (!rig_project(camera, out.in_head, x, y)) return false;
  out.image = {x, y};
  // The camera seen from the globe (camera_from_globe, as the fits see it).
  double d = 0.0;
  if (!camera_from_globe(camera, out.in_head, !setup.rig.mirror, out.camera, d)) return false;
  out.camera_distance_mm = d;
  // At the pupil, the eye looking at the camera: the calibration's, measured on the iris, as far as
  // the camera has come nearer or gone since (a pinhole's scale goes with the depth); the rig's
  // elsewhere.
  const double pupil = setup.shape.pupil_distance_mm;
  const double at_found = std::hypot(found.position.x - out.in_head.x, found.position.y - out.in_head.y,
                                     found.position.z - out.in_head.z);
  if (setup.model_mm_per_px > 0 && at_found > pupil && d > pupil) {
    out.mm_per_px = setup.model_mm_per_px * (d - pupil) / (at_found - pupil);
  } else {
    out.mm_per_px = setup.rig.mm_per_px(d - pupil);
  }
  // The lights, from the globe: on the head, as the calibration found the head (slipped with cameras
  // on the head); on the world, through the head's pose now.
  for (const Vec3& p : setup.lights) {
    Vec3 h = setup.lights_head_fixed ? into_head(setup.found, p) : into_head(now, p);
    if (setup.lights_head_fixed && setup.rig.head_fixed) h = slipped(slip, h);
    out.lights.push_back({.x = h.x - out.in_head.x, .y = h.y - out.in_head.y, .z = h.z - out.in_head.z});
  }
  // The pupil-to-glint vector here, with the nearest light, the eye looking at the camera (where the
  // model's center is: what the camera's turn, above, doesn't move).
  const Vec3* nearest = nullptr;
  for (const Vec3& l : out.lights) {
    if (!nearest || l.x * l.x + l.y * l.y + l.z * l.z < nearest->x * nearest->x + nearest->y * nearest->y + nearest->z * nearest->z) {
      nearest = &l;
    }
  }
  EyeImagePoints points;
  const V3 toward = fick(out.camera.azimuth, out.camera.elevation);
  if (nearest && eye_image_points(camera, setup.shape,
                                  {out.in_head.x + nearest->x, out.in_head.y + nearest->y, out.in_head.z + nearest->z},
                                  {out.in_head.x, out.in_head.y, out.in_head.z}, points, toward)) {
    out.vector_zero = {points.px - points.gx, points.py - points.gy};
  }
  out.known = true;
  out.in_3d = true;
  return true;
}

bool globe_in_view(const SampleBlock& sample, const Rig& rig, const Model* model, const Model* head_model, int eye,
                   const HeadPose* head, const CameraSlip& slip, GlobeInView& out) {
  GlobeSetup setup;
  EyeView first;
  if (!eye_view_of(sample, rig, eye, first) || !globe_setup(sample, rig, model, head_model, eye, first.camera, setup)) {
    out = GlobeInView{};
    return false;
  }
  return globe_now(setup, head, slip, out);
}

void GlobeInputs::declare(Declarations& d, std::string eye_model_note) {
  cameras = d.require<out::ModelCamera>("The eye's camera and the lights, where the globe shows in it (PLUGINS-SPEC 8.14).");
  eye_model = d.can_use<out::ModelEye>(std::move(eye_model_note));
  head_model = d.can_use<out::ModelHead>("Where the eye is in the head, and where the head was (PLUGINS-SPEC 8.14).");
  position = d.can_use<out::HeadPosition>("The head this frame (head.fixed, head.sensor): where the globe is now.");
  orientation = d.can_use<out::HeadOrientation>("The head's orientation this frame.");
  slip = d.can_use<out::HeadSlip>("The slip predicted for this frame (head.slip): the head moved against its cameras "
                                  "since the calibration.");
}

const GlobeInView& GlobeOf::operator()(const ViewContext& v, const GlobeInputs& in) {
  return (*this)(v.sample, rig_of(v.models, in.cameras), v.models.get(in.eye_model), v.models.get(in.head_model),
                 index(v.eye()), v.info.camera, in);
}

const GlobeInView& GlobeOf::operator()(const SampleBlock& sample, std::shared_ptr<const Rig> rig,
                                       std::shared_ptr<const Model> model, std::shared_ptr<const Model> head_model,
                                       int eye, int camera, const GlobeInputs& in) {
  if (rig != rig_ || model != model_ || head_model != head_model_ || camera != camera_) {
    rig_ = std::move(rig);
    model_ = std::move(model);
    head_model_ = std::move(head_model);
    camera_ = camera;
    if (!globe_setup(sample, *rig_, model_.get(), head_model_.get(), eye, camera_, setup_)) setup_ = {};
    if (!globe_now(setup_, nullptr, CameraSlip{}, found_)) found_.known = false;
  }
  // The head this frame (none: where the calibration found it), moved by the slip for cameras on the
  // world; the slip the other way for cameras on the head.
  HeadPose head;
  const HeadPose* given = nullptr;
  const auto p = sample.get(in.position, 0);
  const auto o = sample.get(in.orientation, 0);
  if (p.good() && o.good()) {
    head = {.position = p->position, .orientation = o->quaternion};
    given = &head;
  }
  CameraSlip cameras;
  if (const auto s = sample.get(in.slip, 0); s.good()) {
    head = head_slipped(given ? head : setup_.found, s->left, s->up, s->roll);
    given = &head;
    cameras = cameras_slipped(setup_.found, s->left, s->up, s->roll);
  }
  if (!globe_now(setup_, given, cameras, globe_)) globe_.known = false;
  return globe_;
}

bool GlobeOf::geometry(const EyeGeometry& model, double model_mm_per_px, bool glints, EyeGeometry& out,
                       double& mm_per_px) const {
  if (!globe_.known || !globe_.calibrated || !(globe_.mm_per_px > 0) || !(model_mm_per_px > 0)) return false;
  out = model;
  if (setup_.model_camera) {
    if (!found_.known) return false;
    // Where the model's input shows when the eye looks at its camera: the globe's center, or for the
    // pupil-to-glint vector the vector there, moved as the poses move them.
    const Point now = glints ? globe_.vector_zero : globe_.image, then = glints ? found_.vector_zero : found_.image;
    if (!std::isfinite(now.x) || !std::isfinite(then.x)) return false;
    out.center_x += now.x - then.x;
    out.center_y += now.y - then.y;
    // The model's camera turned as the poses turned the camera seen from the globe (the camera as
    // calibrated may differ from the poses', a placement's zero).
    out.camera = camera_turned(model.camera, found_.camera, globe_.camera);
  } else {
    if (glints) return false;  // the vector's: its own camera's
    out.center_x = globe_.image.x;
    out.center_y = globe_.image.y;
    out.camera = globe_.camera;
  }
  // The eye as large as the pixel size there makes it: the calibration's, as far as the camera has
  // come nearer or gone since, in its own camera; the rig's in another.
  out.gain = model.gain * model_mm_per_px / globe_.mm_per_px;
  mm_per_px = globe_.mm_per_px;
  return true;
}

bool average_eye_map(const EyeCamera& camera, double radius_mm, double mm_per_px, std::array<double, 4>& deg_per_px) {
  if (!(radius_mm > 0) || !(mm_per_px > 0)) return false;
  EyeGeometry g;
  g.gain = radius_mm / mm_per_px;
  g.camera = camera;
  constexpr double kStep = 1.0;  // deg: the map's slope at straight ahead
  double x0 = 0, y0 = 0, xh = 0, yh = 0, xv = 0, yv = 0;
  if (!eye_project(g, 0, 0, x0, y0) || !eye_project(g, kStep, 0, xh, yh) || !eye_project(g, 0, kStep, xv, yv)) return false;
  // px per degree, then its inverse.
  const double a = (xh - x0) / kStep, b = (xv - x0) / kStep, c = (yh - y0) / kStep, d = (yv - y0) / kStep;
  const double det = a * d - b * c;
  if (std::abs(det) < 1e-12) return false;
  deg_per_px = {d / det, -b / det, -c / det, a / det};
  return true;
}

EyeCameraAxes eye_camera_axes(const EyeCamera& c) {
  const CameraAxes a = camera_axes(c);
  return {{a.right.x, a.right.y, a.right.z}, {a.down.x, a.down.y, a.down.z}, {a.toward.x, a.toward.y, a.toward.z}};
}

EyeCamera eye_camera_of_axes(const EyeCameraAxes& a, bool direct) {
  return camera_seen_along({a.toward.x, a.toward.y, a.toward.z}, {a.right.x, a.right.y, a.right.z}, direct);
}

EyeCamera camera_turned(const EyeCamera& model, const EyeCamera& from, const EyeCamera& to) {
  const CameraAxes f = camera_axes(from), t = camera_axes(to), m = camera_axes(model);
  return camera_seen_along(turned_as(f, t, m.toward), turned_as(f, t, m.right), model.direct_view);
}

CameraRig camera_seen_as(CameraRig rig, const Vec3& eye, double distance, const EyeCamera& seen) {
  const CameraAxes a = camera_axes(seen);
  rig.x = eye.x + distance * a.toward.x;
  rig.y = eye.y + distance * a.toward.y;
  rig.z = eye.z + distance * a.toward.z;
  rig.mirror = !seen.direct_view;
  // Looking at the eye's center; its body's right is its image's, unmirrored.
  const double m = seen.direct_view ? 1.0 : -1.0;
  set_camera_orientation(rig, Vec3{.x = -a.toward.x, .y = -a.toward.y, .z = -a.toward.z},
                         Vec3{.x = m * a.right.x, .y = m * a.right.y, .z = m * a.right.z});
  return rig;
}

bool model_eye(const nlohmann::json& eye_values, ModelEye& out) {
  Parameters p;
  bool direct = false;
  double iris_mm = 0, mm_per_px = 0;
  if (!decode_eye(eye_values, p, mm_per_px, iris_mm, out.glints, direct) || !(mm_per_px > 0)) return false;
  out.geometry = geometry(p, mm_per_px, false, direct);  // the pupil's sphere
  out.shape = p.shape();
  out.mm_per_px = mm_per_px;
  return true;
}

namespace {

/// The camera as globe_from_glints and glints_of_lights see an eye of shape `shape` (PLUGINS-SPEC
/// 8.8.1): a pinhole at its distance from the eye's center of rotation, its scale the one at the
/// pupil; and where on the cornea a light shows, where the cornea faces halfway between it and the
/// camera.
struct CorneaCamera {
  EyeShape shape;
  CameraAxes axes;
  double depth = 0.0;  ///< mm from the eye's center to the camera.
  double focal = 0.0;  ///< px.
  V3 at{};             ///< The camera, mm from the eye's center.
  /// Lights facing the cornea's cap (out to the limbus, asin(5.85 / 7.8), 48.6° for an iris 11.7 mm
  /// wide in the typical eye, and a little more) show on it.
  static constexpr double kCap = 50.0 * kRad;

  CorneaCamera(const EyeShape& eye, const EyeCamera& camera, double camera_distance_mm, double mm_per_px)
      : shape(eye), axes(camera_axes(camera)) {
    depth = std::max(camera_distance_mm, shape.pupil_distance_mm + 1.0);
    focal = (depth - shape.pupil_distance_mm) / mm_per_px;
    at = {depth * axes.toward.x, depth * axes.toward.y, depth * axes.toward.z};
  }
  /// A point (mm, from the eye's center) seen this far from where the center is seen, px.
  void image(const V3& p, double& u, double& v) const {
    const double z = depth - dot(p, axes.toward);
    u = focal * dot(p, axes.right) / z;
    v = focal * dot(p, axes.down) / z;
  }
  /// The direction halfway between light `l` and the camera, from the cornea's center `k3`.
  bool half_way(const Vec3& l, const V3& k3, V3& half) const {
    const V3 to_cam{at.x - k3.x, at.y - k3.y, at.z - k3.z};
    const V3 to_light{l.x - k3.x, l.y - k3.y, l.z - k3.z};
    const double cn = std::sqrt(dot(to_cam, to_cam)), ln = std::sqrt(dot(to_light, to_light));
    if (!(cn > 0) || !(ln > 0)) return false;
    half = {to_light.x / ln + to_cam.x / cn, to_light.y / ln + to_cam.y / cn, to_light.z / ln + to_cam.z / cn};
    const double m = std::sqrt(dot(half, half));
    if (!(m > 1e-9)) return false;
    half = {half.x / m, half.y / m, half.z / m};
    return true;
  }
  /// Where light `l` shows on the cornea centered at `k3`, from where its center shows, px; false
  /// when the light doesn't face the cornea's cap around `axis`.
  bool glint_offset(const Vec3& l, const V3& k3, const V3& axis, double& u, double& v) const {
    V3 half{};
    if (!half_way(l, k3, half) || std::acos(std::clamp(dot(half, axis), -1.0, 1.0)) > kCap) return false;
    double ku = 0, kv = 0;
    image(k3, ku, kv);
    const double r = shape.cornea_radius_mm;
    image({k3.x + r * half.x, k3.y + r * half.y, k3.z + r * half.z}, u, v);
    u -= ku;
    v -= kv;
    return true;
  }
  /// The cornea's center for the eye's axis `axis` (unit), mm from the eye's center.
  [[nodiscard]] V3 cornea_center(const V3& axis) const {
    const double d = shape.cornea_offset_mm;
    return {d * axis.x, d * axis.y, d * axis.z};
  }
  /// px per unit of the pupil's sphere at the pupil: how far the pupil shows from the center.
  [[nodiscard]] double gain(double mm_per_px) const { return shape.pupil_distance_mm / mm_per_px; }
  /// The eye's axis, for a pupil seen (a, b) pupil distances from where the center is seen,
  /// orthographically; false if no axis puts it there.
  [[nodiscard]] bool axis_of(double a, double b, V3& axis) const {
    const double q = 1.0 - a * a - b * b;
    if (!(q > 0)) return false;
    const double w = std::sqrt(q);
    axis = {a * axes.right.x + b * axes.down.x + w * axes.toward.x,  //
            a * axes.right.y + b * axes.down.y + w * axes.toward.y,  //
            a * axes.right.z + b * axes.down.z + w * axes.toward.z};
    return true;
  }
};

}  // namespace

bool globe_from_glints(const std::vector<Point>& glints, double pupil_x, double pupil_y, const std::vector<Vec3>& lights,
                       const EyeShape& shape, const EyeCamera& camera, double camera_distance_mm, double mm_per_px,
                       double& x, double& y) {
  if (glints.empty() || !(mm_per_px > 0) || std::isnan(pupil_x) || std::isnan(pupil_y)) return false;
  double gx = 0, gy = 0;
  for (const Point& g : glints) {
    gx += g.x;
    gy += g.y;
  }
  gx /= static_cast<double>(glints.size());
  gy /= static_cast<double>(glints.size());
  const CorneaCamera cc(shape, camera, camera_distance_mm, mm_per_px);
  // Beyond the cornea's center from the pupil: the center's offset over what separates them.
  const double ratio = shape.cornea_offset_mm / (shape.pupil_distance_mm - shape.cornea_offset_mm);
  // Which lights the glints are: those facing the cornea's cap, the eye taken to face the camera.
  std::vector<Vec3> facing;
  {
    const V3 axis = cc.axes.toward;
    const V3 k3 = cc.cornea_center(axis);
    for (const Vec3& l : lights) {
      double u = 0, v = 0;
      if (cc.glint_offset(l, k3, axis, u, v)) facing.push_back(l);
    }
  }
  if (facing.empty() && !lights.empty()) return false;  // lights known, none facing the cornea: these glints are something else
  if (!facing.empty() && facing.size() != glints.size()) return false;
  // The cornea's center, from where the eye's axis puts it; the axis from the globe that gives; again.
  V3 axis = cc.axes.toward;
  for (int iteration = 0; iteration < 8; ++iteration) {
    const V3 k3 = cc.cornea_center(axis);
    double ox = 0, oy = 0;
    for (const Vec3& l : facing) {
      V3 half{};
      if (!cc.half_way(l, k3, half)) return false;
      double ku = 0, kv = 0, u = 0, v = 0;
      cc.image(k3, ku, kv);
      const double r = shape.cornea_radius_mm;
      cc.image({k3.x + r * half.x, k3.y + r * half.y, k3.z + r * half.z}, u, v);
      ox += u - ku;
      oy += v - kv;
    }
    const double n = facing.empty() ? 1.0 : static_cast<double>(facing.size());
    const double kx = gx - ox / n, ky = gy - oy / n;
    x = kx + ratio * (kx - pupil_x);
    y = ky + ratio * (ky - pupil_y);
    const double gain = cc.gain(mm_per_px);
    if (!cc.axis_of((pupil_x - x) / gain, (pupil_y - y) / gain, axis)) return false;
  }
  return true;
}

bool glints_of_lights(const Point& center, const Point& pupil, const std::vector<Vec3>& lights, const EyeShape& shape,
                      const EyeCamera& camera, double camera_distance_mm, double mm_per_px, std::vector<Point>& glints) {
  glints.clear();
  if (!(mm_per_px > 0) || std::isnan(pupil.x) || std::isnan(pupil.y) || std::isnan(center.x) || std::isnan(center.y)) {
    return false;
  }
  const CorneaCamera cc(shape, camera, camera_distance_mm, mm_per_px);
  const double gain = cc.gain(mm_per_px);
  V3 axis{};
  if (!cc.axis_of((pupil.x - center.x) / gain, (pupil.y - center.y) / gain, axis)) return false;
  // The cornea's center as globe_from_glints places it: on the line from the center through the
  // pupil, its offset's share of the pupil's distance of the way.
  const double share = shape.cornea_offset_mm / shape.pupil_distance_mm;
  const Point cornea{center.x + share * (pupil.x - center.x), center.y + share * (pupil.y - center.y)};
  const V3 k3 = cc.cornea_center(axis);
  for (const Vec3& l : lights) {
    double u = 0, v = 0;
    glints.push_back(cc.glint_offset(l, k3, axis, u, v) ? Point{cornea.x + u, cornea.y + v} : Point{});
  }
  return true;
}

EyeOutline eye_outline(const EyeShape& shape, double iris_mm) {
  EyeOutline o;
  const double r = shape.cornea_radius_mm;
  o.limbus_radius_mm = std::clamp(iris_mm, 1.0, 2 * r - 0.1) / 2;
  o.limbus_depth_mm = shape.cornea_offset_mm + std::sqrt(r * r - o.limbus_radius_mm * o.limbus_radius_mm);
  o.globe_radius_mm = std::hypot(o.limbus_depth_mm, o.limbus_radius_mm);
  return o;
}

EyeDrawing eye_drawing(double center_x, double center_y, double mm_per_px, const EyeShape& shape, double pupil_x,
                       double pupil_y, double iris_mm) {
  EyeDrawing d;
  const double pupil_distance_mm = shape.pupil_distance_mm;
  if (!(mm_per_px > 0) || !(pupil_distance_mm > 0)) return d;
  const EyeOutline o = eye_outline(shape, iris_mm);
  d.globe_x = center_x;
  d.globe_y = center_y;
  d.globe_r = o.globe_radius_mm / mm_per_px;
  // The pupil's axis in the image, per mm along it: orthographic, so every point on the axis is
  // the center plus its depth times this.
  double ax = 0, ay = 0;
  if (!std::isnan(pupil_x) && !std::isnan(pupil_y)) {
    ax = (pupil_x - center_x) / pupil_distance_mm;
    ay = (pupil_y - center_y) / pupil_distance_mm;
  }
  const double sine = std::hypot(ax, ay) * mm_per_px;  // the axis's sine from the camera's direction
  d.valid = sine < 1.0;
  const double s = std::min(sine, 1.0);
  d.turned_deg = std::asin(s) / kRad;
  d.cornea_x = center_x + ax * shape.cornea_offset_mm;
  d.cornea_y = center_y + ay * shape.cornea_offset_mm;
  d.cornea_r = shape.cornea_radius_mm / mm_per_px;
  d.limbus_x = center_x + ax * o.limbus_depth_mm;
  d.limbus_y = center_y + ay * o.limbus_depth_mm;
  // A circle across the axis: full width across the axis's direction in the image, foreshortened
  // by the cosine along it.
  d.limbus_major = o.limbus_radius_mm / mm_per_px;
  d.limbus_minor = d.limbus_major * std::sqrt(1.0 - s * s);
  d.limbus_angle = sine > 0 ? std::atan2(ay, ax) + 3.14159265358979323846 / 2 : 0.0;
  return d;
}

EyeShape EyeShape::scaled_to(double pupil_distance) const {
  const double f = pupil_distance / pupil_distance_mm;
  return {.pupil_distance_mm = pupil_distance, .cornea_offset_mm = f * cornea_offset_mm, .cornea_radius_mm = f * cornea_radius_mm};
}

bool EyeShape::plausible() const {
  return pupil_distance_mm >= kMinPupilDistanceMm && pupil_distance_mm <= kMaxPupilDistanceMm && cornea_radius_mm > 0 &&
         cornea_offset_mm >= min_cornea_offset_mm() && cornea_offset_mm <= max_cornea_offset_mm();
}

Json eye_shape_json(const EyeShape& shape) {
  return {{"pupil_distance_mm", shape.pupil_distance_mm},
          {"cornea_offset_mm", shape.cornea_offset_mm},
          {"cornea_radius_mm", shape.cornea_radius_mm}};
}

bool eye_shape_from_json(const Json& values, EyeShape& shape) {
  if (!values.is_object()) return false;
  for (const char* k : {"pupil_distance_mm", "cornea_offset_mm", "cornea_radius_mm"}) {
    if (!values.contains(k) || !values[k].is_number()) return false;
  }
  const EyeShape read{.pupil_distance_mm = values["pupil_distance_mm"].get<double>(),
                      .cornea_offset_mm = values["cornea_offset_mm"].get<double>(),
                      .cornea_radius_mm = values["cornea_radius_mm"].get<double>()};
  if (!read.plausible()) return false;
  shape = read;
  return true;
}

Vec3 fick_direction(double h_deg, double v_deg) {
  const V3 d = fick(h_deg, v_deg);
  return {.x = d.x, .y = d.y, .z = d.z};
}

Quaternion fick_quaternion(double h_deg, double v_deg, double torsion_deg) {
  // Right-hand angles about z, then y, then x: to the subject's right is -z, up is -y.
  return quaternion_from_euler_zyx({.z = -h_deg, .y = -v_deg, .x = torsion_deg});
}

namespace {
/// A turn of `rad` about the unit vector `axis`, right-hand.
Quaternion turn_about(const Vec3& axis, double rad) {
  const double s = std::sin(rad / 2);
  return {.w = std::cos(rad / 2), .x = s * axis.x, .y = s * axis.y, .z = s * axis.z};
}
/// Listing's law's orientation looking along `line` (unit): from straight ahead (x) about x × line.
Quaternion listing_turn(const Vec3& line) {
  const double side = std::hypot(line.y, line.z);  // |x × line|
  if (side < 1e-15) return {.w = 1.0, .x = 0.0, .y = 0.0, .z = 0.0};
  return turn_about({.x = 0.0, .y = -line.z / side, .z = line.y / side}, std::atan2(side, line.x));
}
constexpr Vec3 kAhead{.x = 1.0, .y = 0.0, .z = 0.0};
}  // namespace

Quaternion eye_orientation(const Vec3& line, double torsion_deg) {
  return quaternion_product(turn_about(line, torsion_deg * kRad), listing_turn(line));
}

double listing_torsion(const Quaternion& orientation) {
  const Vec3 line = rotate(orientation, kAhead);
  const Quaternion own = quaternion_product(orientation, quaternion_inverse(listing_turn(line)));
  return 2.0 * std::atan2(own.x * line.x + own.y * line.y + own.z * line.z, own.w) / kRad;
}

Quaternion kappa_turn(double kappa_h, double kappa_v) { return fick_quaternion(-kappa_h, -kappa_v, 0.0); }

Vec3 line_of_sight(const Vec3& pupil_axis, double kappa_h, double kappa_v, double torsion) {
  // The line of sight turned until its eye's pupil axis is the one given: each step turns it as far
  // as the axis is off, which shrinks the miss by about kappa's share (12 steps at most to 1e-13,
  // gaze to 35°, kappa to 8°).
  const Quaternion k = kappa_turn(kappa_h, kappa_v);
  Vec3 line = rotate(quaternion_inverse(k), pupil_axis);  // as if the eye were straight ahead
  for (int step = 0; step < 30; ++step) {
    const Vec3 axis = rotate(quaternion_product(eye_orientation(line, torsion), k), kAhead);
    const Vec3 miss{.x = axis.y * pupil_axis.z - axis.z * pupil_axis.y, .y = axis.z * pupil_axis.x - axis.x * pupil_axis.z,
                    .z = axis.x * pupil_axis.y - axis.y * pupil_axis.x};
    const double sine = std::sqrt(miss.x * miss.x + miss.y * miss.y + miss.z * miss.z);
    const double angle = std::atan2(sine, axis.x * pupil_axis.x + axis.y * pupil_axis.y + axis.z * pupil_axis.z);
    if (angle < 1e-13) break;
    line = rotate(turn_about({.x = miss.x / sine, .y = miss.y / sine, .z = miss.z / sine}, angle), line);
    const double n = std::sqrt(line.x * line.x + line.y * line.y + line.z * line.z);
    line = {.x = line.x / n, .y = line.y / n, .z = line.z / n};
  }
  return line;
}

bool eye_project(const EyeGeometry& g, double h_deg, double v_deg, double& x, double& y) {
  // The pupil's axis: the eye turned as Listing's law says for this line of sight, kappa fixed in it.
  const Vec3 axis = rotate(quaternion_product(eye_orientation(fick_direction(h_deg, v_deg), 0.0), kappa_turn(g.kappa_h, g.kappa_v)), kAhead);
  const V3 d{axis.x, axis.y, axis.z};
  const CameraAxes c = camera_axes(g.camera);
  if (dot(d, c.toward) <= 0) return false;
  x = g.center_x + g.gain * dot(d, c.right);
  y = g.center_y + g.gain * dot(d, c.down);
  return true;
}

bool eye_pupil_axis(const EyeGeometry& g, double x, double y, Vec3& axis) {
  if (!(g.gain > 0)) return false;
  const double a = (x - g.center_x) / g.gain, b = (y - g.center_y) / g.gain;
  const double q = 1.0 - a * a - b * b;
  if (!(q >= 0)) return false;
  const double w = std::sqrt(q);
  const CameraAxes c = camera_axes(g.camera);
  axis = {.x = a * c.right.x + b * c.down.x + w * c.toward.x, .y = a * c.right.y + b * c.down.y + w * c.toward.y,
          .z = a * c.right.z + b * c.down.z + w * c.toward.z};
  return true;
}

bool eye_unproject(const EyeGeometry& g, double x, double y, double& h_deg, double& v_deg) {
  Vec3 axis;
  if (!eye_pupil_axis(g, x, y, axis)) return false;
  const Vec3 line = line_of_sight(axis, g.kappa_h, g.kappa_v, 0.0);
  h_deg = std::atan2(-line.y, line.x) / kRad;
  v_deg = std::asin(std::clamp(line.z, -1.0, 1.0)) / kRad;
  return true;
}

CalibrationPluginPtr make_eye_model_calibration(std::string name, std::unique_ptr<EyeModelSignal> signal) {
  return std::make_unique<EyeModelCalibration>(std::move(name), std::move(signal));
}

void register_eye_model_calibration() {
  CalibrationRegistry::instance().add({"gaze.eye_model",
                                       "Gaze from a model of the eye: targets, or placed by hand.",
                                       [] { return std::make_unique<EyeModelCalibration>(); }});
}

}  // namespace oi
