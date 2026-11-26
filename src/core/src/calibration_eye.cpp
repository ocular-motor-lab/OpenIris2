// The eye model (PLUGINS-SPEC 8.5): gaze from a model of the eye, calibrated with one target or
// several.
#include "openiris/eye_model.hpp"
#include "openiris/eye_population.hpp"
#include "openiris/globe.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <future>
#include <map>
#include <mutex>
#include <span>
#include <thread>
#include <vector>

#include "openiris/calibration.hpp"
#include "openiris/commands.hpp"
#include "openiris/calibration_file.hpp"
#include "openiris/clock.hpp"
#include "openiris/eye_model_signal.hpp"
#include "openiris/head_angles.hpp"
#include "openiris/iris_fit.hpp"
#include "openiris/iris_limbus.hpp"
#include "openiris/prior_fit.hpp"
#include "openiris/calibration_run.hpp"
#include "openiris/rig.hpp"
#include "openiris/sample_codec.hpp"

namespace oi {

using Json = nlohmann::json;

namespace {


/// An eye of shape `shape`, its center of rotation at `center` (head frame, mm), its optical axis
/// along the unit `axis` (straight ahead by default), as the rig's camera `camera` shows it: its
/// center, its pupil and the reflection of the light at `light` on its cornea, full-sensor px.
struct EyeImagePoints {
  double cx = 0, cy = 0, px = 0, py = 0, gx = 0, gy = 0;
};
bool eye_image_points(const Camera& camera, const EyeShape& shape, const Vec3& light, const Vec3& center,
                      EyeImagePoints& out, const Vec3& axis = {.x = 1.0, .y = 0.0, .z = 0.0}) {
  const Eye3D eye{.rest_center = center, .shape = shape, .camera = camera};
  return camera.project(eye_center_at(eye, axis), out.cx, out.cy) &&
         camera.project(eye_on_axis(eye, axis, shape.pupil_distance_mm), out.px, out.py) &&
         eye_glint(eye, axis, light, out.gx, out.gy);
}

}  // namespace

EyeCameraAxes eye_camera_axes(const EyeCamera& c) {
  const double ca = std::cos(c.azimuth * kRadPerDeg), sa = std::sin(c.azimuth * kRadPerDeg);
  const double ce = std::cos(c.elevation * kRadPerDeg), se = std::sin(c.elevation * kRadPerDeg);
  // The rotation that takes straight ahead to the camera's direction, applied to the axes of a
  // camera straight ahead: image right is the subject's left (or right, through a mirror), image
  // down is down.
  const Vec3 toward = fick_direction(c.azimuth, c.elevation);
  const double s = c.direct_view ? 1.0 : -1.0;
  const Vec3 right0{.x = s * sa, .y = s * ca, .z = 0.0};
  const Vec3 down0{.x = se * ca, .y = -se * sa, .z = -ce};
  // The image turned clockwise as displayed (y down): image right turns toward image down.
  const double cr = std::cos(c.roll * kRadPerDeg), sr = std::sin(c.roll * kRadPerDeg);
  return {.right = cr * right0 - sr * down0, .down = sr * right0 + cr * down0, .toward = toward};
}

namespace {

/// The camera seen from the eye along `toward` (unit, from the eye to the camera), its image's
/// right along `right` (any part along `toward` doesn't count), through a mirror unless `direct`:
/// what camera_axes gives back.
EyeCamera camera_seen_along(const Vec3& toward, const Vec3& right, bool direct) {
  EyeCamera c;
  c.direct_view = direct;
  c.elevation = std::asin(std::clamp(toward.z, -1.0, 1.0)) / kRadPerDeg;
  c.azimuth = std::atan2(-toward.y, toward.x) / kRadPerDeg;  // to the subject's right is -y
  // Its image's right against a level camera's there, both square to `toward`.
  const EyeCameraAxes level = eye_camera_axes(EyeCamera{c.azimuth, c.elevation, 0.0, direct});
  c.roll = std::atan2(-dot(right, level.down), dot(right, level.right)) / kRadPerDeg;
  return c;
}

/// `v` turned as the axes `from` turned into `to` (each the camera's toward, right and down, one
/// handedness): to · fromᵀ · v, a proper rotation.
Vec3 turned_as(const EyeCameraAxes& from, const EyeCameraAxes& to, const Vec3& v) {
  return dot(from.toward, v) * to.toward + dot(from.right, v) * to.right + dot(from.down, v) * to.down;
}

/// The camera at `camera` seen from a globe at `globe`, both in one frame (the head's, PLUGINS-SPEC
/// 8.12 part 5): its direction (Fick, deg, + to the subject's right and up), its distance (mm), and
/// its roll, from its image's right squared to the line to it against a level camera's there
/// (camera_axes), so that camera_axes gives back the pose's own image axes, a mirror's included.
/// The one way the fits and the globe each frame see the camera. False when they coincide.
bool camera_from_globe(const Camera& camera, const Vec3& globe, bool direct, EyeCamera& out, double& distance) {
  const Vec3 rel = camera.position() - globe;
  const double d = norm(rel);
  if (!(d > 0)) return false;
  distance = d;
  out = camera_seen_along(rel / d, camera.image_right(), direct);
  return true;
}

/// The Fick angles (deg) of the direction `d` (unit).
Target fick_of(const Vec3& d) {
  return {.h = std::atan2(-d.y, d.x) / kRadPerDeg, .v = std::asin(std::clamp(d.z, -1.0, 1.0)) / kRadPerDeg};
}

/// A direction (Fick, deg) in the rig's frame, in the axes of the head `rig_from_head`.
Target turned_into(const Target& t, const Pose& rig_from_head) {
  return fick_of(inverse(rig_from_head).turn(fick_direction(t.h, t.v)));
}

/// A target shown at `at` (Fick, from the point between the eyes, on the screen at `distance`), as
/// an eye at `place` (the rig's frame) sees it in the frame of a head at `head` (PLUGINS-SPEC 8.12
/// parts 3 and 5): the eye's own direction to it, turned into the head's axes, as gaze is measured.
Target target_in_head(const Target& at, const Vec3& place, double distance, const Pose& head) {
  return turned_into(eye_target(at, place, distance), head);
}

double median(std::vector<double> v) {
  if (v.empty()) return kNaN;
  const auto mid = v.begin() + static_cast<std::ptrdiff_t>(v.size() / 2);
  std::nth_element(v.begin(), mid, v.end());
  return *mid;
}

const char* eye_key(int e) { return e == 0 ? "left" : "right"; }

// ---- The calibration ----

/// One target's medians for one eye: the pupil, the first glint, and this eye's line of sight to it. A run that moved the pupil's size gives each
/// target as several (the frames of its smaller, middle and larger pupils), which share the one target's weight.
struct Observation {
  double h = 0, v = 0;          // the target as this eye sees it: Fick, deg, in the head's axes
  double x = kNaN, y = kNaN;    // the pupil, px
  double gx = kNaN, gy = kNaN;  // the first glint, px; NaN: none
  Target at;                    // the target as shown, from the point between the eyes
  double d = kNaN;              // the pupil's apparent diameter, mm at the rig's scale at the eye; NaN: not measured
  double weight = 1.0;          // 1 over the number of observations the target gave
  [[nodiscard]] bool glint() const { return std::isfinite(gx) && std::isfinite(gy); }
};

/// Each observation's target as the core worked it out for this eye (the rig's frame), in the axes
/// of the head at `head`: before the fit has found where the eye is.
void turn_into_head(std::vector<Observation>& obs, const Pose& head) {
  for (auto& o : obs) {
    const Target t = turned_into({o.h, o.v}, head);
    o.h = t.h;
    o.v = t.v;
  }
}

/// Each observation's target as an eye at `place` sees it, on the screen at `distance`, in the frame
/// of the head at `head` (PLUGINS-SPEC 8.12, parts 3 and 5).
void aim(std::vector<Observation>& obs, const Vec3& place, double distance, const Pose& head) {
  for (auto& o : obs) {
    const Target t = target_in_head(o.at, place, distance, head);
    o.h = t.h;
    o.v = t.v;
  }
}

/// The eye's values in the eye model (PLUGINS-SPEC 8.5.3): the eye and the camera as the model has
/// it, in the head's frame as its calibration found it.
Json eye_3d_json(const Eye3D& eye) {
  const Camera& c = eye.camera;
  const Vec3 at = c.position();
  const Quaternion& q = c.frame_from_camera.rotation;
  Json v = {{"center_mm", {eye.rest_center.x, eye.rest_center.y, eye.rest_center.z}},
            {"reach_ratio", eye.reach_ratio},
            {"primary_pitch_deg", eye.primary_pitch_deg},
            {"kappa_deg", {{"h", eye.kappa_h}, {"v", eye.kappa_v}}},
            {"camera",
             {{"position_mm", {at.x, at.y, at.z}},
              {"rotation", {q.w, q.x, q.y, q.z}},
              {"focal_px", c.lens.f},
              {"center_px", {c.lens.cx, c.lens.cy}},
              {"mirrored", c.lens.mirrored}}},
            {"iris_mm", eye.iris_mm}};
  if (std::isfinite(eye.iris_px)) v["iris_px"] = eye.iris_px;  // how the iris looks: what iris_mm comes from
  if (const PupilSizeTerm& t = eye.pupil_size; t.fitted()) {
    v["pupil_size"] = {{"reference_mm", t.reference_mm},
                       {"shift", {t.shift[0], t.shift[1]}},
                       {"slope", {{t.slope[0][0], t.slope[0][1]}, {t.slope[1][0], t.slope[1][1]}}}};
  }
  v.update(eye_shape_json(eye.shape));
  return v;
}

/// A model placed by hand (PLUGINS-SPEC 8.8.1): it lists what the person set.
bool placed_by_hand(const Json& eye_values) { return eye_values.is_object() && eye_values.contains("placed"); }

/// The model's eye was fitted by a grid (its size or kappa the data's), not placed by one target or
/// by hand alone.
bool grid_fitted(const Json& eye_values) {
  const Json f = eye_values.value("fitted", Json::array());
  return std::find(f.begin(), f.end(), Json("pupil_distance")) != f.end() ||
         std::find(f.begin(), f.end(), Json("kappa")) != f.end();
}

/// The pupil and the first glint of an eye on a sample, px; the glint NaN when there's none. False
/// without a pupil; `tracked` says whether the eye's view had a frame.
bool pupil_and_glint(const SampleBlock& s, const In<out::PupilCenter>& center, const In<out::Glints>& glints_in, int eye,
                     double& px, double& py, double& gx, double& gy, bool& tracked) {
  const int view = s.layout().view_of(static_cast<Eye>(eye));
  tracked = view >= 0 && s.info.views[static_cast<std::size_t>(view)].tracked;
  gx = gy = kNaN;
  if (!tracked) return false;
  const auto c = s.get(center, view);
  if (!c.good() || std::isnan(c->center.x) || std::isnan(c->center.y)) return false;
  px = c->center.x;
  py = c->center.y;
  if (const auto g = s.get(glints_in, view); g && g->glints.count >= 1) {
    gx = g->glints.items[0].position.x;
    gy = g->glints.items[0].position.y;
  }
  return true;
}

/// The lights the glints are from, in the eye's frame: the rig's; none, a light at the camera.
std::vector<Vec3> lights_or_camera(std::vector<Vec3> lights, const Camera& camera) {
  if (lights.empty()) lights.push_back(camera.position());
  return lights;
}

/// The first glint as the eye shows it with the pupil's axis `axis` (head frame): of the lights'
/// reflections, the nearest to (gx, gy), the glint seen. False when none reaches the camera (or, with `cap`,
/// is on the cornea).
bool nearest_glint(const Eye3D& eye, const Vec3& axis, const std::vector<Vec3>& lights, double gx, double gy, double& x,
                   double& y, bool cap = true) {
  double best = std::numeric_limits<double>::infinity();
  for (const Vec3& l : lights) {
    double u = 0, v = 0;
    if (!eye_glint(eye, axis, l, u, v, cap)) continue;
    if (const double d = std::hypot(u - gx, v - gy); d < best) {
      best = d;
      x = u;
      y = v;
    }
  }
  return std::isfinite(best);
}

/// The pupil's axis (head frame, unit) whose pupil and first glint show the pupil-to-glint vector
/// seen (the pupil at (px, py), the glint at (gx, gy)): Newton's method from the pupil's own axis, the
/// light the glint's the one nearest it there. False when it doesn't settle.
bool pupil_axis_from_vector(const Eye3D& eye, const std::vector<Vec3>& lights, double px, double py, double gx,
                            double gy, Vec3& axis) {
  if (!eye_pupil_axis(eye, px, py, axis)) axis = unit(eye.camera.position() - eye.rest_center);
  // The axis as two angles (Fick, rad), turned until the vector is the one seen.
  double a = std::atan2(-axis.y, axis.x), b = std::asin(std::clamp(axis.z, -1.0, 1.0));
  auto axis_of = [](double h, double v) {
    return Vec3{.x = std::cos(v) * std::cos(h), .y = -std::cos(v) * std::sin(h), .z = std::sin(v)};
  };
  // Which light: the one whose glint is nearest the glint seen, from where it starts.
  std::vector<Vec3> light;
  {
    double best = std::numeric_limits<double>::infinity();
    for (const Vec3& l : lights) {
      double u = 0, v = 0;
      if (eye_glint(eye, axis, l, u, v) && std::hypot(u - gx, v - gy) < best) {
        best = std::hypot(u - gx, v - gy);
        light = {l};
      }
    }
    if (light.empty()) return false;
  }
  auto vector_at = [&](double h, double v, double& vx, double& vy) {
    const Vec3 d = axis_of(h, v);
    double ux = 0, uy = 0, lx = 0, ly = 0;
    if (!eye.camera.project(eye_on_axis(eye, d, eye.shape.pupil_distance_mm), ux, uy) || !eye_glint(eye, d, light[0], lx, ly)) {
      return false;
    }
    vx = ux - lx;
    vy = uy - ly;
    return true;
  };
  const double wx = px - gx, wy = py - gy;
  constexpr double kStep = 1e-5;  // rad
  for (int iteration = 0; iteration < 20; ++iteration) {
    double vx = 0, vy = 0, ax = 0, ay = 0, bx = 0, by = 0;
    if (!vector_at(a, b, vx, vy) || !vector_at(a + kStep, b, ax, ay) || !vector_at(a, b + kStep, bx, by)) return false;
    const double j00 = (ax - vx) / kStep, j01 = (bx - vx) / kStep, j10 = (ay - vy) / kStep, j11 = (by - vy) / kStep;
    const double det = j00 * j11 - j01 * j10;
    if (!(std::abs(det) > 1e-12)) return false;
    const double rx = wx - vx, ry = wy - vy;
    const double da = (j11 * rx - j01 * ry) / det, db = (-j10 * rx + j00 * ry) / det;
    a += da;
    b += db;
    if (std::hypot(da, db) < 1e-10) break;
  }
  axis = axis_of(a, b);
  return true;
}

/// The eye's orientation (head frame) from its pupil's axis (head frame): kappa fixed in it,
/// Listing's law's about the line of sight, and the torsion measured, when it is, in the camera's
/// frame (the head's as it stood against the camera at the calibration, `turn` from there to now;
/// PLUGINS-SPEC 8.5.1) turned into the head's.
Quaternion orientation_from_axis(const Vec3& axis, const Eye3D& eye, double torsion, const Quaternion& turn) {
  if (!std::isfinite(torsion)) {
    return eye_orientation(line_of_sight(axis, eye.kappa_h, eye.kappa_v, 0.0, eye.primary_pitch_deg), 0.0, eye.primary_pitch_deg);
  }
  const Vec3 in_camera = rotate(quaternion_inverse(turn), axis);
  return quaternion_product(turn,
                            eye_orientation(line_of_sight(in_camera, eye.kappa_h, eye.kappa_v, torsion), torsion));
}

/// The eye's priors (PLUGINS-SPEC 8.5.3, 8.5.4): the subject's population, the eye's parts as fractions of its radius
/// with a mean and a width each, and how far the head may be from where the rig puts it (the rig's tolerance), which
/// with the eyes' distance gives the widths on one eye's place, forward, left and up (mm): marginal over the head's
/// pose, a head tilted or turned moving one eye up or down, nearer or farther.
struct Priors {
  EyePopulation pop;
  HeadTolerance head;  // the rig's: the width of each of the head's six dimensions (0 holds it)
  double depth = 0.0, left = 10.0, up = 10.0;  // one eye's place, marginal over the head's pose (by-hand placement's)
  /// What a calibration knew of the eyes' distance (its posterior: the value and its spread, mm), in place of the
  /// population's: a correction's prior (PLUGINS-SPEC 8.11).
  struct Known {
    double mean_mm = 0.0, sd_mm = 0.0;
  };
  std::optional<Known> eye_distance_known;
};

/// The pupil's size term's prior (PLUGINS-SPEC 8.5.3), each of its parts centered on none, its width the biggest the paper saw. Hooge et al. 2021: the artefact
/// at the camera's axis is 0.055 to 0.674° per mm of pupil diameter over four participants; a pupil's decentration of x mm turns the gaze it reads by x / s
/// of the pupil's distance s from the center (about 10 mm, the cornea magnifying it 1.13): 0.674° is 0.1 mm per mm. And the artefact changes
/// with the pupil's axis off the camera's axis by a few hundredths of a degree per mm of diameter for each degree: 0.005 mm per mm per degree.
constexpr double kPupilShiftSd = 0.1;
constexpr double kPupilSlopeSd = 0.005;
Priors make_priors(const EyePopulation& pop, const HeadTolerance& head) {
  const double half = pop.eye_distance_mm() / 2.0;
  Priors pr;
  pr.pop = pop;
  pr.head = head;
  pr.depth = std::hypot(head.x, half * head.yaw * kRadPerDeg);                       // yaw: one eye nearer, the other farther
  pr.left = std::hypot(head.y, pop.eye_distance.sd * pop.radius_mm / 2.0);           // the eyes' distance: each eye's share
  pr.up = std::hypot(head.z, half * head.roll * kRadPerDeg);                         // roll: one eye up, the other down
  return pr;
}

/// Turns the camera about the eye's center so that the line of sight straight ahead shows the pupil
/// at (x, y): a placement's zero (PLUGINS-SPEC 8.8.1). The camera's direction as seen from the eye
/// (azimuth, elevation) is what turns, its roll as seen from there kept; the eye's center stays where
/// it shows. Newton's method; false if no direction does.
bool aim_at_zero(Eye3D& eye, double x, double y) {
  const Eye3D start = eye;
  const bool direct = !start.camera.lens.mirrored;
  EyeCamera seen0;
  double distance = 0;
  if (!camera_from_globe(start.camera, start.rest_center, direct, seen0, distance)) return false;
  const EyeCameraAxes from = eye_camera_axes(seen0);
  auto turned = [&](double azimuth, double elevation) {
    // The rotation that takes the camera as seen from the eye to that direction: to · fromᵀ.
    const EyeCameraAxes to = eye_camera_axes(EyeCamera{azimuth, elevation, seen0.roll, direct});
    const Quaternion q = quaternion_from_axes(turned_as(from, to, {.x = 1.0, .y = 0.0, .z = 0.0}),
                                              turned_as(from, to, {.x = 0.0, .y = 1.0, .z = 0.0}),
                                              turned_as(from, to, {.x = 0.0, .y = 0.0, .z = 1.0}));
    Eye3D m = start;
    m.camera.frame_from_camera = Pose{.rotation = kNoTurn, .translation = start.rest_center} * Pose{.rotation = q} *
                                 Pose{.rotation = kNoTurn, .translation = -start.rest_center} * start.camera.frame_from_camera;
    return m;
  };
  const Vec3 ahead{.x = 1.0, .y = 0.0, .z = 0.0};
  double a = seen0.azimuth, b = seen0.elevation;
  constexpr double kStep = 1e-4;  // deg
  for (int iteration = 0; iteration < 60; ++iteration) {
    double px = 0, py = 0, ax = 0, ay = 0, bx = 0, by = 0;
    if (!eye_project(turned(a, b), ahead, 0.0, px, py) || !eye_project(turned(a + kStep, b), ahead, 0.0, ax, ay) ||
        !eye_project(turned(a, b + kStep), ahead, 0.0, bx, by)) {
      return false;
    }
    const double rx = x - px, ry = y - py;
    if (std::hypot(rx, ry) < 1e-9) {
      eye = turned(a, b);
      return true;
    }
    const double j00 = (ax - px) / kStep, j01 = (bx - px) / kStep, j10 = (ay - py) / kStep, j11 = (by - py) / kStep;
    const double det = j00 * j11 - j01 * j10;
    if (!(std::abs(det) > 1e-12)) return false;
    a += (j11 * rx - j01 * ry) / det;
    b += (-j10 * rx + j00 * ry) / det;
  }
  return false;
}

class EyeModelCalibration : public Calibration {
 public:
  EyeModelCalibration() = default;
  /// With a signal a plugin adds (PLUGINS-SPEC 8.8.2): gaze from it, the rest the eye model's.
  EyeModelCalibration(std::string name, std::unique_ptr<EyeModelSignal> signal)
      : name_(std::move(name)), signal_(std::move(signal)) {}

  [[nodiscard]] std::string name() const override { return name_; }

  [[nodiscard]] std::vector<std::string> signal_points(const SettingsSnapshot& settings) const override {
    if (signal_) {
      std::vector<std::string> names = signal_->point_names();
      names.emplace_back("pupil");
      return names;
    }
    if (settings.get(use_glints_)) return {"pupil − glint", "pupil", "glint"};
    return {"pupil"};
  }

  void read_signal_points(const SampleBlock& s, int eye, const SettingsSnapshot& settings,
                          std::vector<double>& xy) const override {
    double px = kNaN, py = kNaN, gx = kNaN, gy = kNaN;
    bool tracked = false;
    if (!pupil_and_glint(s, center_, glints_, eye, px, py, gx, gy, tracked)) px = py = kNaN;
    if (signal_) {
      const std::size_t n = signal_->point_names().size();
      std::vector<double> values;
      xy.clear();
      if (tracked && signal_->read(s, eye, values)) signal_->points(values, xy);
      xy.resize(2 * n, kNaN);
      xy.push_back(px);
      xy.push_back(py);
      return;
    }
    if (settings.get(use_glints_)) {
      xy = {px - gx, py - gy, px, py, gx, gy};
      return;
    }
    xy = {px, py};
  }

  void declare(Declarations& d) override {
    d.describe("3D eye model", "Gaze from each eye in 3D: targets, or placed by hand",
               "Where each eye looks, from a model of the eye in 3D: its center in the head, the pupil turning on a "
               "sphere around it, the cornea in front, and the angle between the pupil's axis and the line of sight, "
               "seen through the camera's lens where the rig puts the camera. Starts from a typical eye where the rig "
               "says eyes are: one look at a target places it, and a grid of targets fits it to the subject, its "
               "error there its own. Each of its numbers has a prior (Calibration's eye priors): the eye's depth "
               "follows the rig's typed distances unless the data clearly say otherwise. After a grid, one target "
               "places it again and says how far off it was (the drift). Or Calibrate by hand, with no targets to "
               "look at: it holds the frame shown and draws the eye model on each eye, to drag until the drawn iris "
               "matches the iris (the globe's center and size, the cornea along the pupil's axis, kappa typed), and "
               "the eye's corners for the eyelids; if the subject looks at the zero position on that frame, say so. On the "
               "eye it draws the model where it has the eye on each frame: the globe's sphere with a grid fixed in the "
               "eye, which bends as the eye turns and turns with its torsion, the cornea's cap in dots, and the iris on "
               "its own plane as the cornea shows it, dotted where the limbus hides it; where the drawn iris is off the "
               "iris, the model is off.",
               "PLUGINS-SPEC 8.5.3. Per eye, in the head's frame as the calibration found it: the center of rotation, "
               "the shape (EyeShape: the pupil's distance, the cornea's center and radius), kappa (a turn fixed in "
               "the eye; the eye turned as Listing's law says, and by its measured torsion), and the camera as the "
               "model has it (the rig's pose and lens, a by-hand zero's turn, the lens's center when the rig doesn't "
               "give the sensor's size); the lights. The pupil through the camera's pinhole, exactly; back, the "
               "camera's ray meets the pupil's sphere. With use_glints the pupil-to-glint vector: the first glint is "
               "the nearest light's reflection on the cornea, and gaze is solved each frame (Newton's method). Each "
               "frame the camera where the head step and the slip put it (GlobeOf), the eye where it was. Fits: "
               "maximum a posteriori (fit_with_priors) on the pupil at each target and the first glint where it shows; "
               "not the iris: the camera's calibration and the rig give the scale. Each parameter with a prior "
               "(prior.*: the eye's depth and place across, its size, the cornea, kappa); fitted lists what the data "
               "gave more than half of, priors each parameter's value, prior, spread and the data's share. One "
               "target: the eye's center, the rest the model in effect's or the default's. A grid: the center, the "
               "size, kappa and, with glints, the cornea; its error at the targets is the model's own. By hand "
               "(PLUGINS-SPEC 8.8.1): calibration.place gives, for the frame calibration.start held, per eye the "
               "globe's center and the pixel size at the pupil (the globe's size, from the iris's width), the "
               "shape and kappa, and the eye's corners (PLUGINS-SPEC 24.10): the eye on the camera's ray through "
               "the center that far; with the zero, the camera turned about it so the pupil shows straight ahead. "
               "The model lists what the hand set (placed); gaze from it is labelled \"by hand\"; it replaces a "
               "grid's model. Placing starts from the last placement by hand, else from the "
               "first glint and the rig's nearest light, else the default eye looking straight ahead. Its overlay is "
               "the model itself (an eye mark, PLUGINS-SPEC 10): the interface draws it where it draws the frame, "
               "from what's already there, nothing of it in the sample: the eye model, placed as the head and the "
               "slip put it when following them (GlobeOf, head_now), turned as oi/gaze/eye_orientation says (the gaze "
               "given, the torsion included), on the image of the view its gaze is from "
               "(eye_in_image): the globe's outline, the exact ellipse the camera's pinhole makes of it "
               "(sphere_in_image); the grids fixed in the globe and the cornea (sphere_grid); the iris's edge as it "
               "shows, the limbus white to white (limbus_in_image, PLUGINS-SPEC 8.13), the arc the globe hides "
               "dotted.");
    Settings& s = d.settings();
    use_glints_ =Param<bool>{s.declare_bool(d.prefix() + "use_glints", false,
                                             "Use the pupil-to-glint vector instead of the pupil: follows the camera "
                                             "moving relative to the head (a headset slipping).")};
    targets_path_ = d.prefix() + "targets";
    targets_ = Param<std::string>{s.declare_choice(targets_path_, "9", calibration_target_counts(),
                                                   "How many targets: 3 in a row, 5 in a cross, 9 in a 3 x 3 grid, or 13, "
                                                   "the 9 and one in the middle of each quadrant.")};
    amplitude_path_ = d.prefix() + "amplitude";
    amplitude_ = Param<double>{s.declare_double(amplitude_path_, 10, 1, 40, "deg",
                                                "How far the outer targets are from the center, horizontally "
                                                "(vertically, that over the aspect ratio).")};
    aspect_path_ = d.prefix() + "aspect";
    aspect_ = Param<std::string>{s.declare_choice(aspect_path_, "4:3", calibration_target_aspects(),
                                                  "The targets' width to their height: 4:3 puts the top and bottom "
                                                  "ones at three quarters of the sides' distance, as most screens are "
                                                  "wider than tall.")};
    settle_ = Param<double>{s.declare_double(d.prefix() + "settle", 0.6, 0.05, 5, "s",
                                             "After a target appears, time for the eye to get there before collecting.")};
    collect_ = Param<double>{s.declare_double(d.prefix() + "collect", 0.8, 0.05, 10, "s", "Collected per target.")};
    center_ = d.require<out::PupilCenter>("Per eye.");
    glints_ = d.can_use<out::Glints>("With use_glints: the pupil-to-glint vector.");
    torsion_ = d.can_use<out::TorsionAngle>(
        "The third angle of the eye's orientation, when measured: the camera's, turned into the head's here.");
    iris_ = d.can_use<out::IrisSize>("By hand: the iris's width in the image, the pixel size to start from.");
    ellipse_ = d.can_use<out::PupilEllipse>(
        "From eye movements: the pupil's edge, where the iris starts, and how round it is (the reference moment).");
    size_ = d.can_use<out::PupilSize>(
        "The pupil's diameter: where its size shifts the pupil's center (the pupil-size term), told from the eye's offset when a calibration "
        "moves the pupil's size at each target (the calibration's background varying).");
    d.reads_rig("Each eye's camera, its lens and pose, and the lights: where to start from (PLUGINS-SPEC 8.14).", true);
    eye_model_ = d.provide<out::ModelEye>("The eye's geometry, as the camera sees it.");
    head_model_ = d.provide<out::ModelHead>(
        "Where each eye is in the head, and where the head was, when a procedure finds where the eyes are "
        "(PLUGINS-SPEC 8.14).");
    torsion_model_ = d.provide<out::ModelTorsionReference>(
        "Each eye's iris at zero torsion (PLUGINS-SPEC 8.5.1): the frame a procedure takes (by hand, its frame; from "
        "eye movements, its reference moment; at targets, the best at the center: both pupils steady and roundest), "
        "its iris, pupil and glints, and the pattern read on it through the eye model fitted.");
    torsion_one_path_ = d.prefix() + "torsion_with_one_target";
    torsion_one_ = Param<bool>{s.declare_bool(torsion_one_path_, false,
                                              "Drift correction (one target) also sets the torsion reference, from its best frame at "
                                              "the target; it always does when there's none. Off, a drift check keeps "
                                              "torsion's zero.")};
    follow_head_ = Param<bool>{s.declare_bool(
        d.prefix() + "follow_head", true,
        "Follow the head: when it moves against the cameras (in a chin rest, or goggles or a headset slipping), each "
        "eye's model moves with its globe, so gaze stays right: where the head step puts the head and the slip "
        "predicted for the frame (the Slip step, which needs the Eye's center step, glints and the rig's sensor sizes) "
        "move the camera against the eye. Off: the model as calibrated; the slip is still measured and warned about.")};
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
    // On the eye, all the time (PLUGINS-SPEC 10): the model itself, in 3D (the PI: "a special new type
    // of overlay that is a 3D model with pose … It is important enough"; "it is never data"). The
    // interface draws it from the eye model and the gaze given, in one color, fine lines with no
    // shadow: the globe's outline and a grid fixed in it every 15° from the limbus back; the cornea's
    // cap, its sphere's part outside the globe's, every 30° in dots, each line going on from every
    // other globe line; the iris's edge (the limbus), the arc the globe hides dotted. No center (the PI: "not
    // useful").
    d.overlay({.kind = OverlayMark::Kind::Eye, .output = out::GazeEyeOrientation::kId, .field = "quaternion",
               .color = 0x38BDF8FFu, .model = out::ModelEye::kId, .follow = d.prefix() + "follow_head", .step = 15.0});
    both_.declare(d, false);
    std::vector<DeclaredProcedure> procedures;
    procedures.push_back({"one_point",
                 "Drift correction",
                 "One look at the center target.",
                 {{"oi/pupil/center", "At the target."},
                  {"oi/glints", "With use_glints.", false}},
                 {{"oi/model/eye", "Where each eye is in the image; the rest kept, or typical values."},
                  {"oi/model/head", "Where each eye is in the head, and where the head was."}}});
    procedures.push_back({"grid",
                 "Start calibration",
                 "Targets on a grid (9 by default); the subject looks at each until it moves.",
                 {{"oi/pupil/center", "At each target."},
                  {"oi/glints", "With use_glints.", false}},
                 {{"oi/model/eye", "The eye's geometry, fitted."},
                  {"oi/model/head", "Where each eye is in the head, and where the head was."}}});
    procedures.push_back({"by_hand",
                 "Calibrate by hand",
                 "The eye model placed by hand on the frame shown: no targets.",
                 {{"oi/pupil/center", "On the frame."},
                  {"oi/glints", "Where the cornea starts.", false},
                  {"oi/iris/size", "The pixel size to start from.", false},
                  {"oi/eyelids/landmarks", "Where the eye's corners start.", false}},
                 {{"oi/model/eye", "The eye model, as placed."},
                  {"oi/model/head", "Where each eye is in the head, and where the head was."}}});
    procedures.push_back({"movements",
                 "From eye movements",
                 "The eye model fitted from the eyes' own movements, by the iris: no targets, nothing asked of the subject.",
                 {{"oi/pupil/center", "On every frame."},
                  {"oi/pupil/ellipse", "The pupil's edge, where the iris starts, and how round it is."},
                  {"oi/glints", "Left out of the iris; where it starts.", false},
                  {"oi/eyelids/landmarks", "Where the eye's corners start.", false}},
                 {{"oi/model/eye", "Each globe where its iris unwraps the same on every frame, as placed by hand otherwise."},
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
      p.outputs.push_back({out::ModelTorsionReference::kId,
                           p.id == "one_point" ? "Its best frame at the target, when there's none or the setting says so."
                                               : "Its frame, the iris read on it through the eye model fitted."});
      d.procedure(std::move(p));
    }
  }

  [[nodiscard]] std::vector<ProcedureInfo> procedures(const SettingsSnapshot& s) const override {
    ProcedureInfo one;
    one.id = "one_point";
    // One target at the center: it places a typical eye while no eye model is in effect, then it
    // corrects the drift, with the model kept (UI-SPEC 12).
    one.name = kOneTargetCorrects;
    one.description = "Look at the center target, after the head has moved: each eye is placed where it is now, the rest "
                      "of the model is kept, and it says how far off gaze was and how far the head moved.";
    one.until_model = {eye_model_.id(), kOneTargetCalibrates,
                       "Look at the center target: a typical eye is placed on it."};
    one.targets = {{0.0, 0.0}};
    one.settle_seconds = s.get(settle_);
    one.collect_seconds = s.get(collect_);
    one.option = {torsion_one_path_, "Also set the torsion reference", out::ModelTorsionReference::kId};
    ProcedureInfo grid;
    grid.id = "grid";
    grid.name = "Start calibration";  // the calibration (UI-SPEC 12): a grid of targets
    grid.description = "Look at each target until it moves.";
    grid.targets = calibration_targets(std::stoi(s.get(targets_)), s.get(amplitude_), aspect_ratio(s.get(aspect_)));
    grid.amplitude_setting = amplitude_path_;
    grid.aspect_setting = aspect_path_;
    grid.count_setting = targets_path_;
    grid.settle_seconds = s.get(settle_);
    grid.collect_seconds = s.get(collect_);
    ProcedureInfo hand;
    hand.id = "by_hand";
    hand.name = "Calibrate by hand";
    hand.description = "Place the eye model on the frame shown: no targets.";
    hand.settle_seconds = 0;
    hand.collect_seconds = 0;
    hand.by_hand = true;
    ProcedureInfo moves;
    moves.id = "movements";
    moves.name = "From eye movements";
    moves.description = "Fits the eye model from the eyes' own movements as the frames come: no targets.";
    moves.settle_seconds = 0;
    moves.collect_seconds = 0;
    moves.refines = true;
    return {grid, one, hand, moves};  // the calibration first, then its drift correction (UI-SPEC 12)
  }

  FitResult fit(const std::string& procedure, const std::vector<TaggedSample>& samples, const Models& models,
                const SettingsSnapshot& s) override {
    const auto placed = models.get(head_model_);
    FitResult result;
    if (procedure == "by_hand" || procedure == "movements") {
      const bool by_iris = procedure == "movements";
      result = in_head(placed, [&](const Pose& head) { return fit_by_hand(samples, models, s, head, by_iris); });
    } else if (procedure == "one_point") {
      result = in_head(placed, [&](const Pose& head) { return fit_one_point(samples, models, s, head); });
    } else {
      result = in_head(placed, [&](const Pose& head) { return fit_grid(samples, models, s, head); });
    }
    if (result.ok) add_torsion_reference(procedure, samples, models, s, result);
    return result;
  }

  /// The torsion reference with the eye model fitted (PLUGINS-SPEC 8.5.1): the frame the procedure
  /// takes, its iris, pupil and glints, and the pattern read on it through that eye model. One
  /// target sets it when there's none or torsion_with_one_target says so; otherwise the reference in
  /// effect stays, and the torsion step reads its frame again through the new eye model. None when no
  /// frame kept its cameras' images (a fit from a calibration record).
  void add_torsion_reference(const std::string& procedure, const std::vector<TaggedSample>& samples, const Models& models,
                             const SettingsSnapshot& s, FitResult& result) const {
    if (procedure == "one_point" && !s.get(torsion_one_) && models.get(torsion_model_)) return;
    const auto eye_model = std::find_if(result.models.begin(), result.models.end(), [&](const Model& m) { return m.id == eye_model_.id(); });
    if (eye_model == result.models.end()) return;
    const TaggedSample* frame = procedure == "by_hand" || procedure == "movements"
                                    ? (!samples.empty() && samples.front().cameras ? &samples.front() : nullptr)
                                    : steadiest_at_center(samples);
    if (!frame) return;
    Model m;
    m.id = torsion_model_.id();
    m.source = "fitted";
    m.by = eye_model->by;  // fitted with the eye model: the torsion step knows the pattern is this model's
    m.values = Json::object();
    for (int e = 0; e < kEyeCount; ++e) {
      if (!eye_model->values.contains(eye_key(e))) continue;
      if (Json v; torsion_frame(*frame, e, eye_model->values[eye_key(e)], v)) m.values[eye_key(e)] = std::move(v);
    }
    if (m.values.empty()) return;
    const std::int64_t at = frame->sample->info.source_position;
    result.message += "; the torsion reference from " +
                      (at >= 0 ? "the file's frame " + std::to_string(at)
                               : "frame " + std::to_string(frame->sample->info.frame_number));
    result.models.push_back(std::move(m));
  }

  /// Of the frames at the center target that kept their cameras' images, the one where both pupils
  /// are steady (no faster than the median between frames kept) and the less round of them roundest;
  /// only the eyes that saw the target count (PLUGINS-SPEC 20.4: monocular, both eyes, the frame is
  /// one eye's, and the other eye's reference is taken on it, covered).
  [[nodiscard]] const TaggedSample* steadiest_at_center(const std::vector<TaggedSample>& samples) const {
    struct Candidate {
      const TaggedSample* t;
      std::array<double, kEyeCount> round, speed;
    };
    std::vector<Candidate> c;
    std::array<Point, kEyeCount> last{Point{kNaN, kNaN}, Point{kNaN, kNaN}};
    std::array<std::uint64_t, kEyeCount> last_frame{};
    for (const auto& t : samples) {
      if (!t.cameras || !t.sample || std::abs(t.at.h) > 0.5 || std::abs(t.at.v) > 0.5) continue;
      Candidate k{&t, {kNaN, kNaN}, {kNaN, kNaN}};
      for (int e = 0; e < kEyeCount; ++e) {
        const auto i = static_cast<std::size_t>(e);
        const int v = t.sample->layout().view_of(static_cast<Eye>(e));
        if (v < 0 || !sees(t.seen_by, e)) continue;  // covered: not looking at it (PLUGINS-SPEC 20.4)
        const auto pc = t.sample->get(center_, v);
        const auto el = t.sample->get(ellipse_, v);
        if (!pc.good() || !el.good() || !(el->ellipse.major > 0)) continue;
        k.round[i] = el->ellipse.minor / el->ellipse.major;
        const std::uint64_t f = t.sample->info.frame_number;
        if (std::isfinite(last[i].x) && f > last_frame[i]) {
          k.speed[i] = std::hypot(pc->center.x - last[i].x, pc->center.y - last[i].y) / static_cast<double>(f - last_frame[i]);
        }
        last[i] = {pc->center.x, pc->center.y};
        last_frame[i] = f;
      }
      c.push_back(k);
    }
    std::array<double, kEyeCount> slow{};
    for (int e = 0; e < kEyeCount; ++e) {
      std::vector<double> v;
      for (const auto& k : c) {
        if (std::isfinite(k.speed[static_cast<std::size_t>(e)])) v.push_back(k.speed[static_cast<std::size_t>(e)]);
      }
      slow[static_cast<std::size_t>(e)] = std::numeric_limits<double>::infinity();
      if (!v.empty()) {
        std::nth_element(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(v.size() / 2), v.end());
        slow[static_cast<std::size_t>(e)] = v[v.size() / 2];
      }
    }
    const TaggedSample* best = nullptr;
    double roundest = -1;
    for (const auto& k : c) {
      double least = std::numeric_limits<double>::infinity();
      bool any = false, steady = true;
      for (int e = 0; e < kEyeCount; ++e) {
        const auto i = static_cast<std::size_t>(e);
        if (!std::isfinite(k.round[i])) continue;
        any = true;
        least = std::min(least, k.round[i]);
        steady = steady && !(std::isfinite(k.speed[i]) && k.speed[i] > slow[i]);
      }
      if (any && steady && least > roundest) roundest = least, best = k.t;
    }
    return best;
  }

  /// How wide eye `e`'s iris looks on `frame`, found (find_limbus, PLUGINS-SPEC 8.13): on its camera's
  /// image kept with it, from the pupil's center, the limbus of the shape the eye model in effect gives
  /// it (turned by this frame's pupil), about as wide; else round and as wide
  /// as the typical width at the rig's pixel size; the glints masked as torsion masks them. False
  /// without the image, the pupil or its edge, or when the limbus doesn't show. `straight` is how wide
  /// it would look with the eye straight ahead (what `iris_px` is): the major axis found, over the
  /// expected's on this frame, times the expected's straight ahead, when it was found of the shape the
  /// eye model gives it; as found with no eye model (round expected); NaN when found only round where
  /// the eye model expects an ellipse (across, not along its longest axis: a turned eye's is
  /// foreshortened).
  bool limbus_on(const TaggedSample& frame, int e, const Models& models, const SettingsSnapshot& s, LimbusFound& out,
                 double& straight) const {
    out = LimbusFound{};
    straight = kNaN;
    if (!frame.sample || !frame.cameras) return false;
    const SampleBlock& sample = *frame.sample;
    const int v = sample.layout().view_of(static_cast<Eye>(e));
    if (v < 0 || !sample.info.views[static_cast<std::size_t>(v)].tracked) return false;
    const auto pc = sample.get(center_, v);
    const auto el = sample.get(ellipse_, v);
    if (!pc.good() || !el.good() || !(el->ellipse.major > 0)) return false;
    const int camera = sample.info.views[static_cast<std::size_t>(v)].camera;
    const HeldImage* image = nullptr;
    for (const auto& im : *frame.cameras) {
      if (im.camera == camera) image = &im;
    }
    if (!image || image->width <= 0 || image->gray.size() < static_cast<std::size_t>(image->width) * static_cast<std::size_t>(image->height)) {
      return false;
    }
    // Where the limbus should be: the eye model in effect's, turned by this pupil; else the typical
    // width at the rig's pixel size, its longest axis across.
    double expected = kNaN, axis = 0.0, aspect = 1.0, ahead = kNaN;
    Eye3D eye;
    Vec3 pupil_axis;
    if (has_eye_model(models, e) && eye_3d_from_model(models.get(eye_model_)->values[eye_key(e)], eye) &&
        eye_pupil_axis(eye, pc->center.x, pc->center.y, pupil_axis)) {
      Ellipse limbus;
      if (limbus_in_image(eye, eye_orientation(line_of_sight(pupil_axis, eye.kappa_h, eye.kappa_v, 0.0, eye.primary_pitch_deg), 0.0, eye.primary_pitch_deg), limbus) &&
          limbus.major > 0) {
        expected = limbus.major;
        axis = std::isnan(limbus.angle) ? 0.0 : limbus.angle;
        aspect = std::clamp(limbus.minor / limbus.major, 0.25, 1.0);
        ahead = iris_width_px(eye);
      }
    }
    if (!std::isfinite(expected)) {
      EyeView view;
      const auto rig = s.rig_ptr();
      if (eye_view_of(sample, *rig, e, view) && view.mm_per_px > 0) expected = population_of(s).iris_mm() / view.mm_per_px;
    }
    if (!(expected > 0)) return false;
    std::vector<IrisMask> masks;
    if (const auto g = sample.get(glints_, v); g.good()) {
      for (std::int32_t k = 0; k < g->glints.count; ++k) {
        const auto& it = g->glints.items[static_cast<std::size_t>(k)];
        if (std::isnan(it.position.x) || std::isnan(it.position.y)) continue;
        const double r = (std::isfinite(it.size) ? it.size / 2 : 0.0) + 2;  // the torsion step's halo
        masks.push_back({.x = it.position.x, .y = it.position.y, .r2 = r * r});
      }
    }
    const GrayView gray{.data = image->gray.data(), .width = image->width, .height = image->height, .stride = image->width,
                        .x0 = image->roi.x, .y0 = image->roi.y};
    const double pupil_r = el->ellipse.major / 2;
    // From just past the pupil to six pupil radii or past the limbus expected: what's expected may be
    // far off (a rig of defaults, an eye model whose scale is), and the pupil sets a scale of its own.
    const double inner = 1.3 * pupil_r, outer = std::max(6.0 * pupil_r, 1.4 * expected / 2);
    if (!find_limbus(gray, {pc->center.x, pc->center.y}, inner, outer, axis, aspect, masks, out)) return false;
    if (!std::isfinite(ahead)) {
      straight = out.width_px;  // no eye gave a shape: round expected, found round
    } else if (std::abs(out.aspect - aspect) < 1e-9) {
      straight = out.width_px / expected * ahead;
    }
    return true;
  }

  /// Eye `e`'s torsion reference on `frame`, through the eye model's values `eye_values`: the iris
  /// (a square of its camera's image about the pupil, 1.3 iris radii each way), the pupil, its edge
  /// and the glints, and the pattern read on it (iris_fit.hpp's rings and angles, torsion's own).
  bool torsion_frame(const TaggedSample& frame, int e, const Json& eye_values, Json& out) const {
    const SampleBlock& s = *frame.sample;
    const int v = s.layout().view_of(static_cast<Eye>(e));
    if (v < 0 || !s.info.views[static_cast<std::size_t>(v)].tracked) return false;
    const auto pc = s.get(center_, v);
    const auto el = s.get(ellipse_, v);
    if (!pc.good() || !el.good() || !(el->ellipse.major > 0)) return false;
    const int camera = s.info.views[static_cast<std::size_t>(v)].camera;
    const HeldImage* image = nullptr;
    for (const auto& im : *frame.cameras) {
      if (im.camera == camera) image = &im;
    }
    Eye3D eye;
    if (!image || image->width <= 0 || !eye_3d_from_model(eye_values, eye)) return false;
    const double depth = dot(eye.rest_center - eye.camera.position(), eye.camera.forward());
    const double half = 1.3 * eye.iris_mm / 2 * eye.camera.lens.f / std::max(1.0, depth);
    const int x0 = std::max(image->roi.x, static_cast<int>(std::floor(pc->center.x - half)));
    const int y0 = std::max(image->roi.y, static_cast<int>(std::floor(pc->center.y - half)));
    const int x1 = std::min(image->roi.x + image->width, static_cast<int>(std::ceil(pc->center.x + half)));
    const int y1 = std::min(image->roi.y + image->height, static_cast<int>(std::ceil(pc->center.y + half)));
    if (x1 <= x0 || y1 <= y0) return false;
    const int w = x1 - x0, h = y1 - y0;
    std::vector<std::uint8_t> crop(static_cast<std::size_t>(w) * static_cast<std::size_t>(h));
    for (int y = 0; y < h; ++y) {
      const std::uint8_t* row = image->gray.data() + static_cast<std::ptrdiff_t>(y0 - image->roi.y + y) * image->width + (x0 - image->roi.x);
      std::copy(row, row + w, crop.begin() + static_cast<std::ptrdiff_t>(y) * w);
    }
    std::vector<IrisMask> masks;
    Json mask_json = Json::array();
    if (const auto g = s.get(glints_, v); g.good()) {
      for (std::int32_t k = 0; k < g->glints.count; ++k) {
        const auto& it = g->glints.items[static_cast<std::size_t>(k)];
        if (std::isnan(it.position.x) || std::isnan(it.position.y)) continue;
        const double r = (std::isfinite(it.size) ? it.size / 2 : 0.0) + 2;  // the torsion step's halo
        masks.push_back({.x = it.position.x, .y = it.position.y, .r2 = r * r});
        mask_json.push_back({it.position.x, it.position.y, r * r});
      }
    }
    IrisPattern iris;
    iris.resize(kIrisFitRings, kIrisFitAngles);
    std::vector<float> pattern(iris.size(), std::numeric_limits<float>::quiet_NaN());
    const GrayView view{.data = crop.data(), .width = w, .height = h, .stride = w, .x0 = x0, .y0 = y0};
    const double pupil_r = el->ellipse.major / 2;
    if (!iris.read(eye, view, {pc->center.x, pc->center.y}, pupil_r, masks, pattern.data())) return false;
    Json p = Json::array();
    std::size_t seen = 0;
    for (const float x : pattern) {
      if (std::isfinite(x)) {
        p.push_back(x);
        ++seen;
      } else {
        p.push_back(nullptr);
      }
    }
    std::string pixels;
    append_base64(pixels, crop.data(), crop.size());
    out = {{"frame", s.info.frame_number},
           {"camera_frame", s.info.views[static_cast<std::size_t>(v)].frame_number},
           {"rings", kIrisFitRings},
           {"angles", kIrisFitAngles},
           {"pattern", std::move(p)},
           {"seen", static_cast<double>(seen) / static_cast<double>(pattern.size())},
           {"roundness", el->ellipse.minor / el->ellipse.major},
           {"pupil", {pc->center.x, pc->center.y}},
           {"pupil_r", pupil_r},
           {"masks", std::move(mask_json)},
           {"image", {{"roi", {x0, y0, w, h}}, {"width", w}, {"height", h}, {"pixels", std::move(pixels)}}}};
    if (s.info.source_position >= 0) out["file_frame"] = s.info.source_position;  // on a file: its frame there
    return true;
  }

  /// A fit in the frame of the head the calibration finds (PLUGINS-SPEC 8.12 part 5): each eye's
  /// targets and its camera seen from it turned into that head's axes, so gaze is the eye's in the
  /// head. The head is what the two eyes' places say, so first fitted in the head the last
  /// calibration found (else where the rig expects it), then again in the head this one found when
  /// that's elsewhere (twice at most: the places barely move with the head's frame).
  template <class Fit>
  FitResult in_head(const std::shared_ptr<const Model>& current, Fit fit) const {
    Pose head = current ? calibrated_head(current->values) : Pose{};
    FitResult result = fit(head);
    for (int again = 0; again < 2 && result.ok; ++again) {
      const auto placed = std::find_if(result.models.begin(), result.models.end(),
                                       [&](const Model& m) { return m.id == head_model_.id(); });
      if (placed == result.models.end() || !placed->values.contains("head")) break;
      const Pose found = calibrated_head(placed->values);
      const Pose change = inverse(head) * found;
      const double moved = norm(change.translation);
      const double turned = turn_angle(change.rotation) / kRadPerDeg;
      if (moved < 0.01 && turned < 0.01) break;  // mm, deg: the frame it was fitted in
      head = found;
      result = fit(head);
    }
    return result;
  }

  /// Calibrate by hand (PLUGINS-SPEC 8.8.1): what the frame held shows, and where placing starts; with
  /// a placement (calibration.preview), how it shows.
  [[nodiscard]] Json placing(const std::string&, const TaggedSample& frame, const Models& models,
                             const SettingsSnapshot& s) const override {
    if (frame.placed.is_object()) return preview(frame, models, s);
    Json eyes = Json::object();
    if (!frame.sample) return {{"eyes", eyes}};
    for (int e = 0; e < kEyeCount; ++e) {
      Json eye = hand_start(frame, models, s, e, kNaN);
      if (eye.is_null()) continue;
      eyes[eye_key(e)] = std::move(eye);
    }
    return {{"eyes", eyes}};
  }

  /// Whether the eye model in effect has eye `e`.
  bool has_eye_model(const Models& models, int e) const {
    const auto m = models.get(eye_model_);
    return m && m->values.contains(eye_key(e));
  }

  /// Where placing by hand starts for eye `e` on `frame` (PLUGINS-SPEC 8.8.1): what was found on it
  /// (the pupil, the glints, the iris's edge), and the globe's center, pixel size, shape, kappa and
  /// corners to start from. How the iris looks (`iris_px`; NaN: a step's on the frame, else found on
  /// its image, else the eye model in effect's; `iris_from` says which, `iris_points` the edge found)
  /// sizes the start when something says, the typical width's iris looking that wide; else the rig's
  /// pixel size. Null when the eye has no view on it.
  [[nodiscard]] Json hand_start(const TaggedSample& frame, const Models& models, const SettingsSnapshot& s, int e,
                                double iris_px) const {
    const SampleBlock& sample = *frame.sample;
    const auto current = models.get(eye_model_);
    const auto rig = s.rig_ptr();
    EyeView view;
    if (!eye_view_of(sample, *rig, e, view)) return Json();
    const int v = sample.layout().view_of(static_cast<Eye>(e));
    const EyePopulation& pop = population_of(s);
    const double iris_mm = pop.iris_mm();  // the width expected (PLUGINS-SPEC 8.13)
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
    double first_gx = 0, first_gy = 0;
    const bool pupil = pupil_and_glint(sample, center_, glints_, e, px, py, first_gx, first_gy, tracked);
    if (pupil) eye["pupil"] = {px, py};
    Json glints = Json::array();
    if (const auto g = sample.get(glints_, v)) {
      for (int k = 0; k < g->glints.count; ++k) {
        const auto& at = g->glints.items[static_cast<std::size_t>(k)].position;
        if (!std::isnan(at.x) && !std::isnan(at.y)) glints.push_back({at.x, at.y});
      }
    }
    eye["glints"] = glints;
    // How the iris looks, when something says: given, a step's on the frame, found on its image (the
    // edge it found, to show), the eye model in effect's.
    std::string iris_from = std::isfinite(iris_px) ? "given" : "";
    if (!std::isfinite(iris_px)) {
      if (const auto found = sample.get(iris_, v); found.good() && found->diameter > 0) iris_px = found->diameter, iris_from = "a step";
    }
    // Found: through the eye model in effect when there's one (its shape on this frame, the width
    // straight ahead); else round, as it shows across.
    bool found_round = false;
    auto show_points = [&](const LimbusFound& f) {
      Json pts = Json::array();
      for (const Point& q : f.points) pts.push_back({q.x, q.y});
      eye["iris_points"] = std::move(pts);
    };
    if (!std::isfinite(iris_px)) {
      LimbusFound f;
      double straight = kNaN;
      if (limbus_on(frame, e, models, s, f, straight)) {
        found_round = !has_eye_model(models, e) || !std::isfinite(straight);
        iris_px = std::isfinite(straight) ? straight : f.width_px, iris_from = "found on this frame";  // round: as it shows
        show_points(f);
      }
    }
    if (!std::isfinite(iris_px)) {
      iris_px = model_iris_px(models, e);
      if (std::isfinite(iris_px)) iris_from = "the eye model in effect";
    }
    if (!iris_from.empty()) eye["iris_from"] = iris_from;
    // Where to start: the pixel size from the iris when it's known (refined below, through the eye),
    // else the rig's.
    double mm_per_px = std::isfinite(iris_px) ? iris_mm / iris_px : view.mm_per_px;
    if (std::isfinite(iris_px)) eye["iris_px"] = iris_px;
    // Where the drawing starts: the globe's center in the image, the pixel size, the eye's shape and
    // kappa; the eye in 3D placed as placing by hand puts it (place_eye) with its center there.
    const auto& rig_lights = rig->camera(view.camera).lights;
    EyeShape shape = pop.shape();
    double reach_ratio = pop.reach_ratio.mean, kappa_h = pop.kappa_h_of(e), kappa_v = pop.kappa_v_deg;
    Point center{kNaN, kNaN};
    std::string from;
    Eye3D in_effect;
    bool vector = false;
    const bool has_model = model_in_effect(current, e, in_effect, vector);
    if (has_model) {  // the eye's shape and its two centers: the model in effect's
      shape = in_effect.shape;
      reach_ratio = in_effect.reach_ratio;
    }
    const auto head_model = models.get(head_model_);
    const Pose head = head_model ? calibrated_head(head_model->values) : Pose{};
    auto put = [&](const Point& c, Eye3D& out) {
      out = Eye3D{.rest_center = {}, .shape = shape, .reach_ratio = reach_ratio, .kappa_h = kappa_h, .kappa_v = kappa_v, .camera = {}, .iris_mm = iris_mm};
      std::string why;
      return place_eye(view, head, c, mm_per_px, iris_mm, priors(s), out, why);
    };
    const bool from_placement = has_model && placed_by_hand(current->values[eye_key(e)]) && !vector;
    // The globe's center at the pixel size now.
    auto locate = [&] {
      from.clear();
      eye.erase("glints_unused");
      if (pupil && std::isfinite(first_gx) && std::isfinite(first_gy)) {
        // The globe whose pupil and nearest light's reflection show the pupil and the first glint
        // found (UI-SPEC 5.6), the light from the eye's center (the head's axes).
        std::optional<Vec3> nearest;
        for (const auto& l : rig_lights) {
          const Vec3 from_eye = inverse(head).turn(Vec3{.x = l.x, .y = l.y, .z = l.z} - view.place);
          if (!nearest || dot(from_eye, from_eye) < dot(*nearest, *nearest)) nearest = from_eye;
        }
        if (Point c; globe_from_glint({first_gx, first_gy}, {px, py}, nearest ? &*nearest : nullptr, put, c)) {
          center = c;
          from = nearest ? "the first glint and the rig's nearest light" : "the first glint (a light at the camera taken: the rig has none)";
        } else {
          eye["glints_unused"] = "no eye shows the pupil and the first glint so with the rig's nearest light";
        }
      }
      if (from.empty() && pupil) {
        // As if the eye looked straight ahead: the globe whose pupil, the line of sight forward,
        // shows where the pupil was found.
        if (Point c; center_for({px, py}, {px, py}, [&](const Point& at, Point& seen) {
              Eye3D trial;
              return put(at, trial) && eye_project(trial, Vec3{.x = 1.0, .y = 0.0, .z = 0.0}, 0.0, seen.x, seen.y);
            }, c)) {
          center = c;
          from = has_model ? "the eye model in effect's shape, the eye looking straight ahead"
                           : "the default eye model, looking straight ahead";
        }
      }
      if (from.empty()) {
        // No pupil: the middle of the eye's view.
        const Rect& r = sample.info.views[static_cast<std::size_t>(v)].region;
        center = {r.x + r.width / 2.0, r.y + r.height / 2.0};
        from = "the middle of the eye's image";
      }
    };
    if (from_placement) {
      double scale = 0;
      const EyeGeometry g = orthographic_view(in_effect, scale);
      center = {g.center_x, g.center_y};
      mm_per_px = scale;
      kappa_h = in_effect.kappa_h;
      kappa_v = in_effect.kappa_v;
      from = "the placement in effect";
    } else {
      locate();
      // Sized by the iris: the typical width's iris drawn through the eye as wide as it looks, the
      // center found again at that size, until both settle.
      for (int i = 0; i < 6 && std::isfinite(iris_px); ++i) {
        Eye3D at;
        if (!put(center, at)) break;
        const double w = iris_width_px(at);
        if (!std::isfinite(w) || std::abs(w - iris_px) < 0.01) break;
        mm_per_px *= w / iris_px;
        locate();
      }
      if (std::isfinite(iris_px)) from += ", sized by the iris";
    }
    // Found round (no eye model in effect to give its shape, or only round): across the iris, not
    // along its longest axis, which a turned eye foreshortens. Not found again through the eye as the
    // start places it: fans about horizontal see the iris across, its longest axis only the shape
    // expected's, and that eye's turn is a guess (the demo's right eye, 15° to the side: 161 px round,
    // 177 px through the start's eye, about 169 the true).
    if (found_round) iris_from = "found on this frame, round (across the iris: a turned eye's looks narrower)";
    eye["start"] = {{"center", {center.x, center.y}},
                    {"mm_per_px", mm_per_px},
                    {"shape", eye_shape_json(shape)},
                    {"kappa_deg", {kappa_h, kappa_v}}};
    if (std::isfinite(iris_px)) eye["start"]["iris_px"] = iris_px;
    eye["from"] = from;
    // The eye's corners, for the lids on the eye model (PLUGINS-SPEC 24.10), where they show: the
    // eye model in effect's through its eye; else the typical ones on the eye as the start places it.
    Eye3D through = in_effect;
    EyeCorners corners;
    std::string corners_from;
    if (has_model) {
      corners = corners_in_effect(current, e, in_effect.shape);
      corners_from = "the eye model in effect";
    } else if (put(center, through)) {
      corners = typical_corners(e, shape);
      corners_from = "the typical eye";
    }
    Point inner, outer;
    if (!corners_from.empty() &&
        through.camera.project(through.rest_center + corners.radius_mm * fick_direction(corners.inner_h, corners.inner_v),
                               inner.x, inner.y) &&
        through.camera.project(through.rest_center + corners.radius_mm * fick_direction(corners.outer_h, corners.outer_v),
                               outer.x, outer.y)) {
      eye["corners"] = {{"inner", {inner.x, inner.y}}, {"outer", {outer.x, outer.y}}, {"from", corners_from}};
    }
    return eye;
  }

  /// Its procedures' runs (calibration_run.hpp): placed by hand on the frame shown (ByHandRun); from
  /// eye movements, refined as the frames come (MovementsRun); the others the library's, keeping the
  /// cameras' images at the center target.
  [[nodiscard]] std::unique_ptr<CalibrationRun> run(const ProcedureInfo& info, const Json& options, RunControl& core) override {
    if (info.id == "by_hand") return std::make_unique<ByHandRun>(*this, info, core);
    if (info.id == "movements") return std::make_unique<MovementsRun>(*this, core);
    return library_run(*this, info, options, core, true);
  }

  void apply(SampleBlock& s, const Models& models, const SettingsSnapshot& settings) override {
    const auto eye = models.get(eye_model_);
    const auto rig = settings.rig_ptr();
    if (eye != decoded_eye_) decode(eye);
    place_eyes(s, settings, models, rig);
    std::array<BothEyesGaze::EyeGaze, kEyeCount> both{};
    for (int e = 0; e < kEyeCount; ++e) {
      const auto i = static_cast<std::size_t>(e);
      const Decoded& m = eyes_[i];
      if (!m.valid) continue;
      auto& b = both[i];
      b.calibrated = s.layout().view_of(static_cast<Eye>(e)) >= 0;
      // The eye's torsion as the torsion step gives it (PLUGINS-SPEC 8.5.1): its deviation from
      // Listing's law in the camera's frame (the head's as it stood against the camera at the
      // calibration), clockwise as displayed; clockwise as the subject sees it: the same through a
      // mirror, the other way when the camera faces the eye. NaN: not measured.
      double torsion = kNaN;
      if (const int view = s.layout().view_of(static_cast<Eye>(e)); view >= 0) {
        if (const auto t = s.get(torsion_, view); t.good()) torsion = m.eye.camera.lens.mirrored ? t->angle : -t->angle;
      }
      const bool measured_torsion = std::isfinite(torsion);
      // The eye's orientation in the head's frame: from its pupil's axis there, the camera where the
      // head and the slip have put it (place_eyes), kappa fixed in the eye, and the torsion.
      const Eye3D& now = now_[i];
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
        if (!signal_->gaze(signal_buf_, ortho_now_[i], ortho_mm_[i], m.signal_values, shift_[i], h, v)) {
          b.status = Status::Failed;
          not_measured(s, e, b.status);
          continue;
        }
        const Vec3 line = fick_direction(h, v);
        orientation = measured_torsion ? quaternion_product(turn_[i], eye_orientation(rotate(quaternion_inverse(turn_[i]), line), torsion))
                                       : eye_orientation(line, 0.0);
      } else {
        double px = 0, py = 0, gx = 0, gy = 0;
        bool tracked = false;
        if (!pupil_and_glint(s, center_, glints_, e, px, py, gx, gy, tracked) || (m.glints && !std::isfinite(gx))) {
          b.status = tracked ? Status::NoPupil : Status::NotMeasured;
          not_measured(s, e, b.status);
          continue;
        }
        Vec3 axis;
        if (!gaze_of(now, lights_[i], m.glints, m.glint_offset, px, py, gx, gy, pupil_mm(s, e), axis)) {
          b.status = Status::Failed;
          not_measured(s, e, b.status);
          continue;
        }
        orientation = orientation_from_axis(axis, now, torsion, turn_[i]);
      }
      const Vec3 line = rotate(orientation, Vec3{.x = 1.0, .y = 0.0, .z = 0.0});
      const double h = std::atan2(-line.y, line.x) / kRadPerDeg, v = std::asin(std::clamp(line.z, -1.0, 1.0)) / kRadPerDeg;
      const double fick_torsion = euler_zyx_from_quaternion(orientation).x;
      const Label basis = m.by_iris   ? gaze_basis::kByIris
                          : m.by_hand ? gaze_basis::kByHand
                                      : gaze_basis::of(m.average, false, h, v, m.range);
      s.set(angles_, e, {.h = h, .v = v, .basis = basis}, Status::Good);
      s.set(direction_, e, {.direction = line}, Status::Good);
      gaze_in_world(s, rig, e, line);
      s.set(orientation_, e, {.quaternion = orientation, .euler = {.z = h, .y = v, .x = fick_torsion}}, Status::Good);
      b = {.status = Status::Good, .h = h, .v = v, .torsion = measured_torsion ? fick_torsion : kNaN, .basis = basis, .calibrated = true};
    }
    both_.write(s, both);  // both eyes together, and the vergence (PLUGINS-SPEC 20)
  }

 private:
  struct Decoded {
    bool valid = false;
    bool glints = false;
    bool average = true;  // placed by one target only: no grid fitted it
    bool by_hand = false;  // placed by hand (PLUGINS-SPEC 8.8.1)
    bool by_iris = false;  // placed by the iris, from eye movements (PLUGINS-SPEC 8.8.4)
    GazeRange range;  // how far the grid's targets went, this eye's own
    Eye3D eye;        // in the head's frame as the calibration found it, the camera as the model has it
    Point glint_offset{0.0, 0.0};  // what the glints seen are off where the lights taken put them
    EyeGeometry ortho;  // seen orthographically about where it is: for a plugin's signal
    double ortho_mm = 0.0;
    bool signal = false;  // gaze from the plugin's signal (PLUGINS-SPEC 8.8.2), with these values
    Json signal_values;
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
          {.direction = w, .h = std::atan2(-w.y, w.x) / kRadPerDeg, .v = std::asin(std::clamp(w.z, -1.0, 1.0)) / kRadPerDeg},
          Status::Good);
  }

  /// Each eye where its globe is this frame (PLUGINS-SPEC 8.5.3, 8.12 part 5; GlobeOf): the eye
  /// stays where it is in the head, and the camera (with the lights) moves as far as the head this
  /// frame and the slip predicted for it have moved it against the head since the calibration. As
  /// calibrated when not following the head (follow_head off), and where nothing places the globe.
  /// For a plugin's signal, the eye seen orthographically there (`ortho_now_`, `shift_`: how far its
  /// center moved).
  void place_eyes(const SampleBlock& s, const SettingsSnapshot& settings, const Models& models,
                  const std::shared_ptr<const Rig>& rig) {
    for (int e = 0; e < kEyeCount; ++e) {
      const auto i = static_cast<std::size_t>(e);
      const Decoded& m = eyes_[i];
      now_[i] = m.eye;
      ortho_now_[i] = m.ortho;
      ortho_mm_[i] = m.ortho_mm;
      shift_[i] = {0.0, 0.0};
      turn_[i] = kNoTurn;
      lights_[i] = lights_at_calibration_[i];
      pupil_scale_[i] = rig_scale(s, rig, e);
    }
    if (!settings.get(follow_head_)) return;
    const GlobeInputs in{position_, head_, slip_, {}, {}};  // its own models, given below
    for (int e = 0; e < kEyeCount; ++e) {
      const auto i = static_cast<std::size_t>(e);
      const Decoded& m = eyes_[i];
      const int view = s.layout().view_of(static_cast<Eye>(e));
      if (!m.valid || view < 0) continue;
      GlobeOf& globe = globes_[i];
      const GlobeInView& where = globe(s, rig, models.get(eye_model_), models.get(head_model_), e,
                                       s.info.views[static_cast<std::size_t>(view)].camera, in);
      if (!where.known || !where.in_3d) continue;
      now_[i].camera = m.eye.camera.in(where.camera_moved);
      turn_[i] = where.camera_moved.rotation;
      // The pupil's size in the rig's unit as the head has moved it nearer or farther since the calibration.
      if (where.calibrated && where.mm_per_px > 0 && m.ortho_mm > 0) pupil_scale_[i] *= where.mm_per_px / m.ortho_mm;
      lights_[i].clear();
      for (const Vec3& l : where.lights) lights_[i].push_back(m.eye.rest_center + l);
      lights_[i] = lights_or_camera(std::move(lights_[i]), now_[i].camera);
      EyeGeometry g;
      double mm_per_px = 0.0;
      if (globe.geometry(m.ortho, m.ortho_mm, m.glints, g, mm_per_px)) {
        shift_[i] = {g.center_x - m.ortho.center_x, g.center_y - m.ortho.center_y};
        ortho_now_[i] = g;
        ortho_mm_[i] = mm_per_px;
      }
    }
  }

  /// The rig's pixel size at eye `e` (mm): the unit the pupil's size is in (`PupilSizeTerm`), the same as the fit's. NaN without a view or a rig.
  double rig_scale(const SampleBlock& s, const std::shared_ptr<const Rig>& rig, int e) {
    const int view = s.layout().view_of(static_cast<Eye>(e));
    if (view < 0 || !rig) return kNaN;
    const int camera = s.info.views[static_cast<std::size_t>(view)].camera;
    ScaleCache& c = scale_cache_[static_cast<std::size_t>(e)];
    if (c.rig != rig || c.camera != camera) c = {rig, camera, eye_view(rig->camera(camera), e).mm_per_px};
    return c.mm_per_px;
  }

  /// Eye `e`'s pupil's apparent diameter on `s` (mm, the rig's unit moved with the head: place_eyes); NaN when the pupil step gave none.
  double pupil_mm(const SampleBlock& s, int e) const {
    const int view = s.layout().view_of(static_cast<Eye>(e));
    const double scale = pupil_scale_[static_cast<std::size_t>(e)];
    if (view < 0 || !(scale > 0)) return kNaN;
    const auto size = s.get(size_, view);
    return size.good() && size->diameter > 0 ? size->diameter * scale : kNaN;
  }

  // Reads the models once per model (not per sample).
  void decode(const std::shared_ptr<const Model>& eye) {
    decoded_eye_ = eye;
    for (int e = 0; e < kEyeCount; ++e) {
      Decoded d;
      lights_at_calibration_[static_cast<std::size_t>(e)].clear();
      if (eye && eye->values.contains(eye_key(e)) && eye_3d_from_model(eye->values[eye_key(e)], d.eye)) {
        const Json& ev = eye->values[eye_key(e)];
        d.valid = true;
        d.glints = ev.value("input", "pupil") == "pupil-glint";
        if (d.glints) {
          const Json g = ev.value("glint_offset_px", Json::array({0.0, 0.0}));
          d.glint_offset = {g[0].get<double>(), g[1].get<double>()};
        }
        d.ortho = orthographic_view(d.eye, d.ortho_mm);
        if (signal_ && ev.contains("signal")) {
          d.signal = true;
          d.signal_values = ev["signal"];
        }
        d.average = !grid_fitted(ev);
        d.by_hand = placed_by_hand(ev);
        d.by_iris = d.by_hand && ev.value("placed_by", "") == "iris";
        if (ev.contains("range_deg")) d.range = GazeRange::from_json(ev["range_deg"]);
        // The lights as calibrated (the head's frame): where they are when nothing moves them.
        std::vector<Vec3> lights;
        for (const auto& l : ev.value("lights_mm", Json::array())) {
          if (l.is_array() && l.size() == 3) lights.push_back({.x = l[0].get<double>(), .y = l[1].get<double>(), .z = l[2].get<double>()});
        }
        lights_at_calibration_[static_cast<std::size_t>(e)] = lights_or_camera(std::move(lights), d.eye.camera);
      }
      eyes_[static_cast<std::size_t>(e)] = d;
    }
  }

  /// Where eye.center puts this eye's center over the samples (their median), for the shape the model
  /// will have and the eye at `place` (the rig's frame), as the fit found it: where the head was,
  /// which gaze follows the head's moves from (PLUGINS-SPEC 8.12, part 2b). False without glints.
  bool center_seen(const std::vector<TaggedSample>& samples, int e, const Rig& rig, const EyeShape& shape, const EyePopulation& pop,
                   const Vec3& place, Point& out) const {
    // With a signal that says where the center is (PLUGINS-SPEC 8.8.2): as its eye-center step does.
    if (signal_) {
      std::vector<double> xs, ys, values;
      for (const auto& t : samples) {
        Point c;
        if (!sees(t.seen_by, e)) continue;  // its target was the other eye's (PLUGINS-SPEC 20.4)
        if (!signal_->read(*t.sample, e, values) || !signal_->center(values, shape, pop, c)) continue;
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
      if (!sees(t.seen_by, e)) continue;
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

  /// The signal at each target (PLUGINS-SPEC 8.8.2): each number's median over the target's frames,
  /// with this eye's own direction to it. Only the targets this eye saw (PLUGINS-SPEC 20.4).
  std::vector<SignalObservation> signal_observations(const std::vector<TaggedSample>& samples, int e, const Vec3* place,
                                                     double distance, const Pose& head) const {
    std::map<int, std::vector<std::vector<double>>> per_target;
    std::map<int, const TaggedSample*> where;
    std::vector<double> values;
    for (const auto& t : samples) {
      if (!sees(t.seen_by, e) || !signal_->read(*t.sample, e, values)) continue;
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
                  double mm_per_px, const EyePopulation& pop, const Json& previous, Json& eye_values, std::string& summary, int e) const {
    Json values;
    std::string message;
    const bool ok = signal_->fit(procedure, obs, g, mm_per_px, pop, previous, values, message);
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

  /// The head model (PLUGINS-SPEC 8.14) from where the fit found each eye in the rig: each eye's place
  /// (`place_mm`), and with both, the head they give (PLUGINS-SPEC 8.12): how far it is to the side and
  /// up from a typical head's, its roll (right ear down +, the eyes' heights), and how far apart the
  /// eyes are, said in `summary`. Fitted with `eye` (its source and time); no eye found: the head
  /// model in effect, `had_one`, taken out. `held`: one eye saw the targets (PLUGINS-SPEC 20.4), whose
  /// place doesn't find the head: it stays where the head model in effect `held` has it, the frame
  /// the other eye's model is in (the core keeps that eye's place: keep_unseen_eye).
  /// `corrects`: the head model in effect, when this is a correction (one target with a model in effect): the
  /// head the calibration found (`calibrated`) is kept, so how far the head has moved is measured from the
  /// calibration's, never from the correction before. A calibration (a grid, by hand, from movements, the first
  /// one target) sets it to the head it found.
  void add_head_model(FitResult& result, const Model& eye, const std::array<std::optional<Vec3>, kEyeCount>& eyes,
                      std::string& summary, bool had_one, const Model* held = nullptr,
                      const Model* corrects = nullptr) const {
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
    if (held) {
      if (held->values.contains("head")) head.values["head"] = held->values["head"];
      if (held->values.contains("at_calibration")) head.values["at_calibration"] = held->values["at_calibration"];
      if (held->values.contains("corrections")) head.values["corrections"] = held->values["corrections"];
    } else if (eyes[0] && eyes[1]) {
      const Vec3& l = *eyes[0];
      const Vec3& r = *eyes[1];
      const double left = (l.y + r.y) / 2, up = (l.z + r.z) / 2;
      const double roll = std::atan2(l.z - r.z, l.y - r.y) / kRadPerDeg;
      const double apart = std::sqrt((l.x - r.x) * (l.x - r.x) + (l.y - r.y) * (l.y - r.y) + (l.z - r.z) * (l.z - r.z));
      const double forward = (l.x + r.x) / 2;  // how far forward the head is: the eyes' depth, the one move the image can tell by their size
      head.values["head"] = {{"left_mm", left}, {"up_mm", up}, {"forward_mm", forward}, {"roll_deg", roll}, {"eye_distance_mm", apart}};
      if (corrects && corrects->values.contains("at_calibration")) {
        head.values["at_calibration"] = corrects->values["at_calibration"];
      } else {  // a calibration: the head it found, and by which procedure and when
        Json at = head.values["head"];
        at["by"] = eye.by;
        at["time"] = wall_time_now();
        head.values["at_calibration"] = std::move(at);
      }
      char buf[200];
      if (corrects) {
        const Json& c = head.values["at_calibration"];
        const double dl = left - c.value("left_mm", left), du = up - c.value("up_mm", up),
                     df = forward - c.value("forward_mm", forward), dr = roll - c.value("roll_deg", roll);
        if (std::abs(dl) < 0.05 && std::abs(du) < 0.05 && std::abs(df) < 0.05 && std::abs(dr) < 0.05) {
          std::snprintf(buf, sizeof buf, "head where it was calibrated");
        } else {
          std::snprintf(buf, sizeof buf, "head moved %.1f mm %s, %.1f mm %s, %.1f mm %s, rolled %+.1f° since the calibration",
                        std::abs(dl), dl >= 0 ? "left" : "right", std::abs(du), du >= 0 ? "up" : "down",
                        std::abs(df), df >= 0 ? "forward" : "back", std::abs(dr) < 0.05 ? 0.0 : dr);
        }
      } else {
        std::snprintf(buf, sizeof buf, "head %.1f mm %s and %.1f mm %s of a typical head's, roll %+.1f°, eyes %.1f mm apart",
                      std::abs(left), left >= 0 ? "left" : "right", std::abs(up), up >= 0 ? "up" : "down", roll, apart);
      }
      summary += std::string(summary.empty() ? "" : "; ") + buf;
    }
    result.models.push_back(std::move(head));
  }

  /// A correction's head (PLUGINS-SPEC 8.11): the head model's `corrections` gets a sample of the head's displacement, how far
  /// it is from where it was calibrated and from where the last fit had it, and the slip step's reading over the same frames, which
  /// predicted the move since that fit. The gap between them is what the slip missed, said in `summary`. `before`: the head
  /// model in effect.
  void note_head_correction(FitResult& result, std::string& summary, const std::vector<TaggedSample>& samples,
                            const Model& before) const {
    const auto it = std::find_if(result.models.begin(), result.models.end(), [&](const Model& m) { return m.id == head_model_.id(); });
    if (it == result.models.end() || !it->values.contains("head") || !before.values.contains("head")) return;
    const Json& now = it->values["head"];
    const Json& was = before.values["head"];
    const Json at = it->values.contains("at_calibration") ? it->values["at_calibration"] : now;
    auto move = [](const Json& to, const Json& from) {
      return Json{{"left_mm", to.value("left_mm", 0.0) - from.value("left_mm", 0.0)},
                  {"up_mm", to.value("up_mm", 0.0) - from.value("up_mm", 0.0)},
                  {"forward_mm", to.value("forward_mm", 0.0) - from.value("forward_mm", 0.0)},
                  {"roll_deg", to.value("roll_deg", 0.0) - from.value("roll_deg", 0.0)}};
    };
    Json entry = {{"time", wall_time_now()}, {"since_calibration", move(now, at)}, {"since_last", move(now, was)}, {"slip", nullptr}};
    std::vector<double> left, up, roll;
    for (const auto& t : samples) {
      if (!t.sample) continue;
      if (const auto s = t.sample->read<out::HeadSlip>(); s.good()) {
        left.push_back(s->left);
        up.push_back(s->up);
        roll.push_back(s->roll);
      }
    }
    if (!left.empty()) {
      entry["slip"] = {{"left_mm", median(left)}, {"up_mm", median(up)}, {"roll_deg", median(roll)}};
      const Json& last = entry["since_last"];
      const double gap_mm = std::max(std::abs(last["left_mm"].get<double>() - median(left)),
                                     std::abs(last["up_mm"].get<double>() - median(up)));
      const double gap_deg = std::abs(last["roll_deg"].get<double>() - median(roll));
      char buf[120];
      std::snprintf(buf, sizeof buf, "the slip step had predicted it to within %.2f mm and %.1f°", gap_mm, gap_deg);
      summary += std::string(summary.empty() ? "" : "; ") + buf;
    }
    Json log = before.values.value("corrections", Json::array());
    log.push_back(std::move(entry));
    it->values["corrections"] = std::move(log);
  }

  struct HeadFit;
  /// The joint fit's report of the head (each of its dimensions the fit moved, and the eyes' distance) goes with the head model's
  /// `head`, when the fit gave both eyes' places.
  void keep_head_report(FitResult& result, const HeadFit& fit) const {
    for (auto& m : result.models) {
      if (m.id != head_model_.id() || !m.values.contains("head") || fit.priors.empty()) continue;
      m.values["head"]["priors"] = fit.priors;
      // The calibration's posterior is what a correction's prior is: kept with the head the calibration found.
      if (m.values.contains("at_calibration") && !m.values["at_calibration"].contains("priors")) m.values["at_calibration"]["priors"] = fit.priors;
    }
  }

  // ---- The fit (PLUGINS-SPEC 8.5.3): the eye in 3D through the camera, each parameter with a prior ----

  /// What a fit starts from and may move, in the head's frame.
  struct FitStart {
    Eye3D eye;            // where it starts
    Vec3 place;           // the center's prior: where the rig, the head model or the model in effect has the eye
    double kappa_h = 0;   // kappa's prior, horizontal (nasal), deg
    bool shape = false;   // the size, kappa and, with glints, the cornea move: a grid
    bool pupil_term = false;  // the pupil's size term moves too (the run moved the pupil's size); else it is held where `eye` has it
    bool vector = false;  // gaze from the pupil-to-glint vector
    std::vector<Vec3> lights;  // where the glints are from
    /// The rig gives its lights; without them a light at the camera is taken, and where its glint
    /// shows is off by an amount the fit finds (the glints' offset), so only how they move counts.
    bool lights_known = false;
    Point glint_offset{0.0, 0.0};  // px, where it starts
  };
  struct FitEnd {
    Eye3D eye;
    Json fitted = Json::array();  // what the data gave more than half of
    Json priors = Json::object();  // each parameter that moved: its value, its prior, its spread, the data's share
    Json rejected = Json::array();  // what the fit left out as an outlier: which input, at which target, how far (px) from the model's
    Point glint_offset{0.0, 0.0};  // px: what the glints seen are off where the light taken puts them
  };

  /// The priors of a fit: the rig's tolerance on the head, how variable its positioning may be (PLUGINS-SPEC 8.11), one variability.
  /// A calibration ignores its depth: with one camera on each eye the depth can't be told from the eyes' distance, so the calibration's
  /// depth is the reference (0) and the eyes' distance is measured at it. (A calibration with another way to tell it, more than one
  /// camera on an eye or a measured eyes' distance, would not force it: none of today's does.) A correction (one target with a model in
  /// effect) uses the tolerance as it is: the calibration knows the eyes' distance, so the eyes' size tells how far the head has moved.
  [[nodiscard]] static Priors priors(const SettingsSnapshot& s, bool correcting = false) {
    HeadTolerance head = s.rig().shared.head_tolerance;
    if (!correcting) head.x = 0.0;
    return make_priors(population_of(s), head);
  }

  /// What a joint fit of the eyes seen says of the head (PLUGINS-SPEC 8.5.3): each of its parameters' value, prior and spread.
  struct HeadFit {
    Json priors = Json::object();
    double eye_distance_mm = kNaN;  // the eyes' distance as fitted, both eyes seen
  };
  /// An eye of a joint fit: where it starts, and what it saw.
  struct FitJob {
    FitStart start;
    std::vector<Observation> obs;
  };

  /// The eyes that best show the observations with what's known of them beforehand (maximum a posteriori): the pupil
  /// at each target, and the first glint where it shows, of each eye in `jobs` (null: not in the fit), **together**
  /// (PLUGINS-SPEC 8.5.3): the head with all its six dimensions, each a deviation from where the rig puts it with the rig's
  /// tolerance for a width (0 holds it), and the eyes' distance as a multiple `ι` of the eyes' radius, so the head's geometry
  /// has the eyes' size for its one scale: a wrong distance to the camera scales them together. Each eye's center is the head's
  /// pose applied to (its place's depth and height, ±ι R̄ / 2 to its side). Then each eye's own: the radius, the pupil's distance,
  /// the cornea's center and radius over it, the reach ratio, kappa and the glints' offset. Not the iris: the camera's
  /// calibration and the rig give the scale; if they're off, the eyes fitted are bigger or farther than they are, and their gaze
  /// the same (the PI, 2026-11-23). False when the observations can't be shown from where the eyes start.
  static bool fit_eyes(const std::array<const FitJob*, kEyeCount>& jobs, const Priors& pr, std::array<FitEnd, kEyeCount>& outs,
                       HeadFit& head_out) {
    const EyePopulation& pop = pr.pop;
    const HeadTolerance& tol = pr.head;
    constexpr double kInf = std::numeric_limits<double>::infinity();
    std::vector<int> present;  // the eyes in the fit
    for (int e = 0; e < kEyeCount; ++e) {
      if (jobs[static_cast<std::size_t>(e)]) present.push_back(e);
    }
    if (present.empty()) return false;
    const bool both = present.size() == 2;
    // The head: x forward (the depth), y left, z up, mm; yaw, pitch, roll, deg; the eyes' distance over the radius.
    enum { kX, kY, kZ, kYaw, kPitch, kRoll, kIota, kHead };
    // One eye's own parameters, from `kHead + slot * kOwn`.
    // The globe's radius (the sclera's sphere through the limbus's ring: the cornea's and the iris's make it), the cornea's center and radius and the
    // pupil's offset behind the limbus's plane (those three over the radius): the iris, held at the fraction of the radius the eye starts with,
    // and the cornea's sphere make the limbus's plane, and the pupil is the offset behind it (EyeShape::from_cornea).
    // And the pupil's size term when the run moved the pupil's size (else held where the eye has it): the shift's (right, up) and the slope's four.
    enum { kRadius, kCorneaAt, kCorneaRadius, kPupilOffset, kReach, kKappaH, kKappaV, kGlintX, kGlintY, kShiftH, kShiftV, kSlopeHx, kSlopeHy, kSlopeVx, kSlopeVy, kOwn };
    // The eyes' distance counts with both eyes seen, and the roll (it moves one eye up and the other down); one eye's place
    // has no more to say of them than its left and up do.
    std::vector<PriorParameter> p = {
        {.name = "x", .value = 0.0, .mean = 0.0, .width = tol.x, .step = 1e-3},
        {.name = "y", .value = 0.0, .mean = 0.0, .width = tol.y, .step = 1e-3},
        {.name = "z", .value = 0.0, .mean = 0.0, .width = tol.z, .step = 1e-3},
        {.name = "yaw", .value = 0.0, .mean = 0.0, .width = tol.yaw, .step = 1e-3},
        {.name = "pitch", .value = 0.0, .mean = 0.0, .width = tol.pitch, .step = 1e-3},
        {.name = "roll", .value = 0.0, .mean = 0.0, .width = both ? tol.roll : 0.0, .step = 1e-3},
        {.name = "eye_distance", .value = pop.eye_distance_mm() / pop.globe_radius_mm(), .mean = pop.eye_distance_mm() / pop.globe_radius_mm(),
         .width = both ? pop.eye_distance.sd * pop.radius_mm / pop.globe_radius_mm() : 0.0, .step = 1e-4}};
    struct Own {
      const FitStart* start = nullptr;
      const std::vector<Observation>* obs = nullptr;
      bool glints = false, use_glints = false, cornea = false, offset = false;
      double sigma = 0.2, side = 0.0;
      double depth = 0.0, height = 0.0, middle = 0.0;  // where the eye's place is in the head, before the head moves it
      double iris_fraction = 0.0;                      // half the iris's width over the globe's radius: held
    };
    std::vector<Own> own(present.size());
    double mid_y = 0.0;
    for (const int e : present) mid_y += jobs[static_cast<std::size_t>(e)]->start.place.y / static_cast<double>(present.size());
    const double r0 = pop.radius_mm;  // the globe's radius the population has (its scale): the fit's parts are fractions of it
    for (std::size_t k = 0; k < present.size(); ++k) {
      const FitStart& start = jobs[static_cast<std::size_t>(present[k])]->start;
      Own& o = own[k];
      o.start = &start;
      o.obs = &jobs[static_cast<std::size_t>(present[k])]->obs;
      for (const auto& ob : *o.obs) o.glints = o.glints || ob.glint();
      // The glints count on the pupil-to-glint vector, and to measure the cornea in a grid.
      o.use_glints = o.glints && (start.vector || start.shape);
      o.cornea = start.shape && o.glints;
      o.offset = o.use_glints && !start.lights_known;
      o.side = present[k] == 0 ? 1.0 : -1.0;  // the left eye to +y
      o.depth = start.place.x;
      o.height = start.place.z;
      // One eye: its place's lateral part is its own; two: the midpoint is the pair's, the eyes' distance fills the rest.
      o.middle = both ? mid_y : start.place.y - o.side * pop.eye_distance_mm() / 2.0;
      const Eye3D& e0 = start.eye;
      const double size0 = e0.shape.pupil_distance_mm;
      // The globe it starts from: the sphere about the rest center through the limbus (the iris as the population has it and the cornea's
      // sphere), the pupil's offset behind that plane, the cornea's radius over the globe's.
      const double half_iris = std::min(0.5 * pop.iris_mm(), e0.shape.cornea_radius_mm - 0.05);
      const double limbus0 = e0.shape.cornea_offset_mm + std::sqrt(std::max(0.0, e0.shape.cornea_radius_mm * e0.shape.cornea_radius_mm - half_iris * half_iris));
      const double globe0 = std::hypot(limbus0, half_iris);
      o.iris_fraction = half_iris / globe0;
      const double distance = norm(e0.camera.position() - e0.rest_center);
      const double gain = size0 * e0.camera.lens.f / std::max(1.0, distance - size0);  // px per rad
      o.sigma = std::max(0.2, gain * 0.25 * kRadPerDeg);  // how well a target's pupil is known: 0.25° of the eye's turn, in px
      p.push_back({.name = "radius", .value = globe0, .mean = r0, .width = start.shape ? r0 * pop.radius_sd_rel : 0.0, .step = 1e-3,
                   .lo = 5.0, .hi = 20.0});
      p.push_back({.name = "cornea_fraction", .value = e0.shape.cornea_offset_mm / globe0, .mean = pop.cornea_offset.mean,
                   .width = o.cornea ? pop.cornea_offset.sd : 0.0, .step = 1e-4});
      p.push_back({.name = "cornea_radius_fraction", .value = e0.shape.cornea_radius_mm / globe0, .mean = pop.cornea_radius.mean,
                   .width = o.cornea ? pop.cornea_radius.sd : 0.0, .step = 1e-4});
      p.push_back({.name = "pupil_offset_fraction", .value = (limbus0 - e0.shape.pupil_distance_mm) / globe0, .mean = pop.pupil_offset.mean,
                   .width = start.shape ? pop.pupil_offset.sd : 0.0, .step = 1e-4});
      p.push_back({.name = "reach_ratio", .value = e0.reach_ratio, .mean = pop.reach_ratio.mean,
                   .width = start.shape ? pop.reach_ratio.sd : 0.0, .step = 1e-4, .lo = 0.5, .hi = 1.5});
      p.push_back({.name = "kappa_h", .value = e0.kappa_h, .mean = start.kappa_h, .width = start.shape ? pop.kappa_sd_deg : 0.0, .step = 1e-3});
      p.push_back({.name = "kappa_v", .value = e0.kappa_v, .mean = pop.kappa_v_deg, .width = start.shape ? pop.kappa_sd_deg : 0.0, .step = 1e-3});
      p.push_back({.name = "glint_x", .value = start.glint_offset.x, .mean = 0.0, .width = o.offset ? kInf : 0.0, .step = 1e-2});
      p.push_back({.name = "glint_y", .value = start.glint_offset.y, .mean = 0.0, .width = o.offset ? kInf : 0.0, .step = 1e-2});
      const PupilSizeTerm& term = e0.pupil_size;
      const double shift_sd = start.pupil_term ? kPupilShiftSd : 0.0, slope_sd = start.pupil_term ? kPupilSlopeSd : 0.0;
      p.push_back({.name = "pupil_shift_h", .value = term.shift[0], .mean = 0.0, .width = shift_sd, .step = 1e-4});
      p.push_back({.name = "pupil_shift_v", .value = term.shift[1], .mean = 0.0, .width = shift_sd, .step = 1e-4});
      p.push_back({.name = "pupil_slope_hx", .value = term.slope[0][0], .mean = 0.0, .width = slope_sd, .step = 1e-5});
      p.push_back({.name = "pupil_slope_hy", .value = term.slope[0][1], .mean = 0.0, .width = slope_sd, .step = 1e-5});
      p.push_back({.name = "pupil_slope_vx", .value = term.slope[1][0], .mean = 0.0, .width = slope_sd, .step = 1e-5});
      p.push_back({.name = "pupil_slope_vy", .value = term.slope[1][1], .mean = 0.0, .width = slope_sd, .step = 1e-5});
    }
    // The eyes' distance starts where the eyes start: apart as the places they come from have them (the head model in effect's, after a calibration
    // found it; a typical head's before), not the population's typical. The prior's mean is the population's.
    if (both) {
      const double apart = std::abs(jobs[static_cast<std::size_t>(present[0])]->start.place.y - jobs[static_cast<std::size_t>(present[1])]->start.place.y);
      double radius_start = 0.0;
      for (std::size_t j = 0; j < present.size(); ++j) radius_start += p[kHead + j * kOwn + kRadius].value / static_cast<double>(present.size());
      if (apart > 0.0 && radius_start > 0.0) p[kIota].value = apart / radius_start;
      // What a calibration knew of it is the prior (a correction's): a grid measured it, a placement hardly did.
      if (pr.eye_distance_known && radius_start > 0.0) {
        p[kIota].mean = pr.eye_distance_known->mean_mm / radius_start;
        p[kIota].width = pr.eye_distance_known->sd_mm / radius_start;
      }
    }
    // Eye k's shape at the parameters `v`: the cornea's center and radius, the iris at its fraction of the globe's radius, and the pupil's offset.
    auto shape_at = [&](const std::vector<double>& v, std::size_t k) {
      const std::size_t b = kHead + k * kOwn;
      const double rr = v[b + kRadius];
      return EyeShape::from_cornea(v[b + kCorneaAt] * rr, v[b + kCorneaRadius] * rr, 2.0 * own[k].iris_fraction * rr, v[b + kPupilOffset] * rr);
    };
    // The head's pose, applied: yaw about up, pitch about the line between the ears, roll about forward (+ right ear down).
    auto eye_at = [&](const std::vector<double>& v, std::size_t k) {
      const Own& o = own[k];
      double radius_mean = 0.0;
      for (std::size_t j = 0; j < present.size(); ++j) radius_mean += v[kHead + j * kOwn + kRadius] / static_cast<double>(present.size());
      const Vec3 at{.x = o.depth, .y = o.middle + o.side * v[kIota] * radius_mean / 2.0, .z = o.height};
      const Quaternion turn = quaternion_from_euler_zyx({.z = v[kYaw], .y = v[kPitch], .x = v[kRoll]});
      const Vec3 moved = rotate(turn, at);
      const std::size_t b = kHead + k * kOwn;
      Eye3D m = o.start->eye;
      m.rest_center = {.x = moved.x + v[kX], .y = moved.y + v[kY], .z = moved.z + v[kZ]};
      m.shape = shape_at(v, k);
      m.reach_ratio = v[b + kReach];
      m.kappa_h = v[b + kKappaH];
      m.kappa_v = v[b + kKappaV];
      if (m.pupil_size.fitted()) {
        m.pupil_size.shift = {v[b + kShiftH], v[b + kShiftV]};
        m.pupil_size.slope = {{{v[b + kSlopeHx], v[b + kSlopeHy]}, {v[b + kSlopeVx], v[b + kSlopeVy]}}};
      }
      return m;
    };
    // The data's residuals in groups, in order: an observation's pupil (x, y) and, with glints, its glint (x, y). An outlier (a glint
    // that isn't the cornea's, a pupil on the wrong blob) is left out and the fit made again (`fit_with_clipping`): the pupils of an
    // eye are compared with each other, its glints with each other, and with fewer than six of a kind none is.
    struct Datum {
      std::size_t eye = 0, obs = 0;
      bool glint = false;
    };
    std::vector<ResidualGroup> groups;
    std::vector<Datum> data;
    for (std::size_t k = 0; k < present.size(); ++k) {
      const Own& o = own[k];
      for (std::size_t j = 0; j < o.obs->size(); ++j) {
        groups.push_back({.size = 2, .set = static_cast<int>(2 * k)});
        data.push_back({k, j, false});
        if (o.use_glints && (*o.obs)[j].glint()) {
          groups.push_back({.size = 2, .set = static_cast<int>(2 * k + 1)});
          data.push_back({k, j, true});
        }
      }
    }
    auto residuals = [&](const std::vector<double>& v, const std::vector<char>& skip, std::vector<double>& r) {
      r.clear();
      std::size_t group = 0;
      for (std::size_t k = 0; k < present.size(); ++k) {
        const Own& o = own[k];
        const std::size_t b = kHead + k * kOwn;
        const Eye3D m = eye_at(v, k);
        if (!m.shape.plausible() || !EyeShape::pupil_in_range(m.shape.pupil_distance_mm, v[b + kRadius])) return false;
        for (const auto& ob : *o.obs) {
          if (skip[group++]) {
            r.push_back(0.0);
            r.push_back(0.0);
          } else {
            const Vec3 line = fick_direction(ob.h, ob.v);
            double x = 0, y = 0;
            if (!eye_project(m, line, 0.0, ob.d, x, y)) return false;
            r.push_back((x - ob.x) / (o.sigma / std::sqrt(ob.weight)));  // a target told apart by the pupil's size shares its one weight
            r.push_back((y - ob.y) / (o.sigma / std::sqrt(ob.weight)));
          }
          if (o.use_glints && ob.glint()) {
            if (skip[group++]) {
              r.push_back(0.0);
              r.push_back(0.0);
              continue;
            }
            const Vec3 line = fick_direction(ob.h, ob.v);
            double gx = 0, gy = 0;
            // No cap here: the cornea's edge is for tracking; a fit's model is still being fitted, and a glint it can't explain is for the outlier rules.
            if (!nearest_glint(m, pupil_axis_of(m, line, 0.0), o.start->lights, ob.gx - v[b + kGlintX], ob.gy - v[b + kGlintY], gx, gy, false)) return false;
            r.push_back((gx + v[b + kGlintX] - ob.gx) / (o.sigma / std::sqrt(ob.weight)));
            r.push_back((gy + v[b + kGlintY] - ob.gy) / (o.sigma / std::sqrt(ob.weight)));
          }
        }
      }
      return true;
    };
    std::vector<double> covariance;
    std::vector<ClippedGroup> dropped;
    if (!fit_with_clipping(p, groups, residuals, dropped, {}, 100, &covariance)) return false;
    std::vector<double> values;
    for (const auto& q : p) values.push_back(q.value);
    const std::size_t n = p.size();
    auto from = [&](std::size_t i) { return p[i].from_data; };
    // The head: each parameter's report, and the eyes' distance in mm.
    head_out = HeadFit{};
    auto report = [&](Json& into, const char* name, double value, double prior, double width, double spread, double from_data) {
      into[name] = {{"value", value},
                    {"prior", prior},
                    {"width", std::isfinite(width) ? Json(width) : Json(nullptr)},
                    {"spread", std::isfinite(spread) ? Json(spread) : Json(nullptr)},
                    {"from_data", from_data}};
    };
    for (const int i : {kX, kY, kZ, kYaw, kPitch, kRoll}) {
      const PriorParameter& q = p[static_cast<std::size_t>(i)];
      if (!q.held()) report(head_out.priors, q.name.c_str(), q.value, q.mean, q.width, q.spread, q.from_data);
    }
    double radius_mean = 0.0;
    for (std::size_t k = 0; k < present.size(); ++k) radius_mean += values[kHead + k * kOwn + kRadius] / static_cast<double>(present.size());
    if (both) {
      head_out.eye_distance_mm = values[kIota] * radius_mean;
      // The eyes' distance is ι R̄: its spread from theirs, the radius's included (one scale).
      std::vector<double> g(n, 0.0), gp(n, 0.0);
      g[kIota] = radius_mean;
      for (std::size_t k = 0; k < present.size(); ++k) g[kHead + k * kOwn + kRadius] = values[kIota] / static_cast<double>(present.size());
      const double prior_width = std::hypot(radius_mean * p[kIota].width, values[kIota] * r0 * pop.radius_sd_rel / std::sqrt(2.0));
      const double spread = spread_of(covariance, g);
      if (prior_width > 0) {
        report(head_out.priors, "eye_distance", head_out.eye_distance_mm, pr.eye_distance_known ? pr.eye_distance_known->mean_mm : pop.eye_distance_mm(), prior_width, spread,
               std::clamp(1.0 - spread * spread / (prior_width * prior_width), 0.0, 1.0));
      }
    }
    // Each eye: what it is, in mm (a part is a fraction times the radius: its spread follows from theirs, the delta method),
    // what the data gave more than half of, and the report.
    for (std::size_t k = 0; k < present.size(); ++k) {
      const std::size_t b = kHead + k * kOwn;
      FitEnd& out = outs[static_cast<std::size_t>(present[k])];
      out = FitEnd{};
      for (const ClippedGroup& c : dropped) {
        const Datum& d = data[c.group];
        if (d.eye != k) continue;
        const Observation& ob = (*own[k].obs)[d.obs];
        const double sigma = own[k].sigma / std::sqrt(ob.weight);
        out.rejected.push_back({{"input", d.glint ? "glint" : "pupil"}, {"h", ob.h}, {"v", ob.v}, {"off_px", c.length * sigma},
                                {"typical_px", c.median * sigma}});
      }
      out.eye = eye_at(values, k);
      out.eye.iris_px = kNaN;  // not measured here: the iris drawn at the width the eye keeps
      out.glint_offset = {values[b + kGlintX], values[b + kGlintY]};
      struct Part {
        double value = 0, prior = 0, width = 0, spread = 0, from_data = 0;
        bool moves = false;
      };
      // A part of the shape in mm (the pupil's distance, the cornea's center, its radius, the pupil's offset) is made of the shape's four
      // parameters: its spread follows from theirs (the delta method), its prior from theirs at their means.
      auto part = [&](double (*of)(const EyeShape&, double globe, double offset)) {
        Part q;
        auto value_at = [&](const std::vector<double>& v) {
          const EyeShape shape = shape_at(v, k);
          return of(shape, v[b + kRadius], v[b + kPupilOffset] * v[b + kRadius]);
        };
        q.value = value_at(values);
        std::vector<double> at_prior = values;
        for (const std::size_t i : {kRadius, kCorneaAt, kCorneaRadius, kPupilOffset}) at_prior[b + i] = p[b + i].mean;
        q.prior = value_at(at_prior);
        std::vector<double> g(n, 0.0);
        double variance = 0.0;
        for (const std::size_t i : {kRadius, kCorneaAt, kCorneaRadius, kPupilOffset}) {
          if (p[b + i].held()) continue;
          const double h = std::max(1e-6, 1e-4 * std::abs(values[b + i]));
          std::vector<double> up = values, down = values;
          up[b + i] += h;
          down[b + i] -= h;
          g[b + i] = (value_at(up) - value_at(down)) / (2 * h);
          variance += g[b + i] * g[b + i] * p[b + i].width * p[b + i].width;
        }
        q.width = std::sqrt(variance);
        q.moves = q.width > 0;
        q.spread = spread_of(covariance, g);
        q.from_data = q.moves ? std::clamp(1.0 - (q.spread * q.spread) / (q.width * q.width), 0.0, 1.0) : 0.0;
        return q;
      };
      const Part pupil = part([](const EyeShape& s, double, double) { return s.pupil_distance_mm; });
      const Part cornea_at = part([](const EyeShape& s, double, double) { return s.cornea_offset_mm; });
      const Part cornea_radius = part([](const EyeShape& s, double, double) { return s.cornea_radius_mm; });
      const Part offset = part([](const EyeShape&, double, double pupil_offset) { return pupil_offset; });
      out.fitted = Json::array();
      if ((from(kY) + from(kZ)) / 2 > 0.5) out.fitted.push_back("center");
      if (from(kX) > 0.5) out.fitted.push_back("depth");
      if (pupil.from_data > 0.5) out.fitted.push_back("pupil_distance");
      if (cornea_at.from_data > 0.5) out.fitted.push_back("cornea");
      if (from(b + kReach) > 0.5) out.fitted.push_back("reach_ratio");
      if ((from(b + kKappaH) + from(b + kKappaV)) / 2 > 0.5) out.fitted.push_back("kappa");
      if (own[k].start->pupil_term && (from(b + kShiftH) + from(b + kShiftV)) / 2 > 0.5) out.fitted.push_back("pupil_size");
      out.priors = Json::object();
      for (const std::size_t i : {kReach, kKappaH, kKappaV, kGlintX, kGlintY, kShiftH, kShiftV, kSlopeHx, kSlopeHy, kSlopeVx, kSlopeVy}) {
        const PriorParameter& q = p[b + i];
        if (!q.held()) report(out.priors, q.name.c_str(), q.value, q.mean, q.width, q.spread, q.from_data);
      }
      // In mm, what people read (the fractions are the population's; the radius is the globe's, the sclera's).
      if (!p[b + kRadius].held()) {
        const PriorParameter& q = p[b + kRadius];
        report(out.priors, "radius", q.value, q.mean, q.width, q.spread, q.from_data);
      }
      if (pupil.moves) report(out.priors, "pupil_distance", pupil.value, pupil.prior, pupil.width, pupil.spread, pupil.from_data);
      if (cornea_at.moves) report(out.priors, "cornea", cornea_at.value, cornea_at.prior, cornea_at.width, cornea_at.spread, cornea_at.from_data);
      if (cornea_radius.moves) {
        report(out.priors, "cornea_radius", cornea_radius.value, cornea_radius.prior, cornea_radius.width, cornea_radius.spread,
               cornea_radius.from_data);
      }
      if (offset.moves) report(out.priors, "pupil_offset", offset.value, offset.prior, offset.width, offset.spread, offset.from_data);
    }
    return true;
  }

  /// One eye of a procedure that fits the eyes together: what it saw and where it starts (`FitJob`), and what the procedure
  /// keeps of it between preparing the fit and writing the model.
  struct EyeJob : FitJob {
    bool active = false;  // it has what the fit needs
    Vec3 here;            // where the eye is in the rig, as the fit has it
    EyeView view;
    FitEnd end;
    bool placed = false;
    Eye3D in_effect;      // the model in effect's eye, in this fit's head's frame
    Json was = Json::object();
    bool from_model = false, by_hand = false;
    double drift = kNaN;
  };

  /// Fits the eyes of `jobs` together (`fit_eyes`), each aimed again from where the fit puts it, with its own direction to every
  /// target from there (the parallax), until they settle. False when the first fit can't be made; later ones leave the last.
  static bool fit_jobs(std::array<EyeJob, kEyeCount>& jobs, const Priors& pr, const Pose& head, double distance, HeadFit& head_fit) {
    bool any = false;
    for (int pass = 0; pass < 4; ++pass) {
      std::array<const FitJob*, kEyeCount> in{};
      for (int e = 0; e < kEyeCount; ++e) {
        EyeJob& j = jobs[static_cast<std::size_t>(e)];
        if (!j.active) continue;
        if (pass > 0) aim(j.obs, j.here, distance, head);
        in[static_cast<std::size_t>(e)] = &j;
      }
      std::array<FitEnd, kEyeCount> ends;
      HeadFit fitted;
      if (!fit_eyes(in, pr, ends, fitted)) break;
      any = true;
      head_fit = std::move(fitted);
      double moved = 0.0;
      for (int e = 0; e < kEyeCount; ++e) {
        EyeJob& j = jobs[static_cast<std::size_t>(e)];
        if (!j.active) continue;
        j.end = std::move(ends[static_cast<std::size_t>(e)]);
        const Vec3 at = head(j.end.eye.rest_center);
        moved = std::max(moved, norm(at - j.here));
        j.here = at;
        j.start.eye = j.end.eye;
      }
      if (moved < 0.02) break;  // mm: settled
    }
    for (auto& j : jobs) j.placed = j.active && any;
    return any;
  }

  /// The line of sight (head frame) for an eye's input on a sample, through the eye as `eye` has it
  /// (the camera where it is now): from the pupil, or with `glints` the pupil-to-glint vector.
  /// False when there's no input, or no eye shows it; `status` says which.
  /// `offset`: what the glints seen are off where the light taken puts them (FitEnd).
  static bool gaze_of(const Eye3D& eye, const std::vector<Vec3>& lights, bool glints, const Point& offset, double px,
                      double py, double gx, double gy, double diameter_mm, Vec3& axis) {
    if (glints) {
      if (!std::isfinite(gx)) return false;
      double cx = px, cy = py;  // the pupil's size term (the glint isn't moved by it) taken off the pupil of the vector
      if (!eye_pupil_without_size_term(eye, px, py, diameter_mm, cx, cy)) cx = px, cy = py;
      return pupil_axis_from_vector(eye, lights, cx, cy, gx - offset.x, gy - offset.y, axis);
    }
    return eye_pupil_axis(eye, px, py, diameter_mm, axis);
  }

  /// The camera that sees eye `e` as a fit starts from it, in the frame of the head at `head`: the
  /// rig's (its lens never fitted: PLUGINS-SPEC 8.14).
  static Camera camera_for(const EyeView& view, const Pose& head) { return view.rig_camera.in(inverse(head)); }

  /// The lights (the rig's), in the frame of the head at `head`; none: a light at the camera.
  static std::vector<Vec3> lights_for(const Rig& rig, const EyeView& view, const Pose& head, const Camera& camera) {
    std::vector<Vec3> lights;
    const Pose head_from_rig = inverse(head);
    for (const RigLight& l : rig.camera(view.camera).lights) lights.push_back(head_from_rig(Vec3{.x = l.x, .y = l.y, .z = l.z}));
    return lights_or_camera(std::move(lights), camera);
  }

  /// How wide the eye model in effect has eye `e`'s iris look (Eye3D::iris_px); NaN when it doesn't say.
  double model_iris_px(const Models& models, int e) const {
    const auto m = models.get(eye_model_);
    if (!m || !m->values.contains(eye_key(e))) return kNaN;
    const Json& v = m->values[eye_key(e)];
    return v.contains("iris_px") && v["iris_px"].is_number() ? v["iris_px"].get<double>() : kNaN;
  }

  /// The eye of the model in effect for eye `e` (the head's frame as its calibration found it), if
  /// it has one on the same input.
  static bool model_in_effect(const std::shared_ptr<const Model>& current, int e, Eye3D& eye, bool& glints) {
    if (!current || !current->values.contains(eye_key(e))) return false;
    const Json& v = current->values[eye_key(e)];
    glints = v.value("input", "pupil") == "pupil-glint";
    return eye_3d_from_model(v, eye);
  }

  /// One eye's values: the eye (head frame), the lights its glints are from (the same frame), its
  /// input, the iris width it was made with, what was fitted and each prior's report.
  static Json eye_values(const Eye3D& eye, const std::vector<Vec3>& lights, const Point& glint_offset, bool glints,
                         const Json& fitted, const Json& priors, const EyeCorners& corners, const Json& rejected = Json()) {
    Json v = eye_3d_json(eye);
    v["lids"] = eye_corners_json(corners);
    if (glints) v["glint_offset_px"] = {glint_offset.x, glint_offset.y};
    Json at = Json::array();
    for (const Vec3& l : lights) at.push_back({l.x, l.y, l.z});
    v["lights_mm"] = at;
    v["input"] = glints ? "pupil-glint" : "pupil";
    v["fitted"] = fitted;
    if (!priors.empty()) v["priors"] = priors;
    if (rejected.is_array() && !rejected.empty()) v["rejected"] = rejected;
    return v;
  }

  /// Gaze at each observation through `eye` (a fit's): the line of sight's Fick angles, NaN where
  /// none.
  static std::vector<std::pair<double, double>> gaze_at(const Eye3D& eye, const std::vector<Vec3>& lights, bool glints,
                                                        const Point& offset, const std::vector<Observation>& obs) {
    std::vector<std::pair<double, double>> out;
    for (const auto& o : obs) {
      Vec3 axis;
      if (!gaze_of(eye, lights, glints, offset, o.x, o.y, o.gx, o.gy, o.d, axis)) {
        out.emplace_back(kNaN, kNaN);
        continue;
      }
      const Target t = fick_of(line_of_sight(axis, eye.kappa_h, eye.kappa_v, 0.0, eye.primary_pitch_deg));
      out.emplace_back(t.h, t.v);
    }
    return out;
  }

  /// The pupil (and first glint) at each target eye `e` saw (PLUGINS-SPEC 20.4: a target shown to the
  /// other eye only is left out): medians over its frames, with the eye's own direction to it, and the pupil's apparent diameter
  /// (mm: its pixels times `mm_per_px`, the rig's at the eye). A run that moved the pupil's size, its 5th to 95th percentile covering
  /// at least `kMinPupilRangeMm` (the pupil's size term can be told from the eye's offset), gives each target as three observations, the
  /// medians of its frames with the smaller, the middle and the larger pupils, which share the target's weight; a frame without a diameter then has none.
  /// Otherwise one observation per target, as without the term.
  /// `varied`: null when the run's targets are not told apart by the pupil's size (one target: a drift correction); else says whether they were.
  std::vector<Observation> observations(const std::vector<TaggedSample>& samples, int e, double mm_per_px, bool* varied = nullptr) const {
    struct Frame {
      double x = 0, y = 0, gx = kNaN, gy = kNaN, d = kNaN;
    };
    std::map<int, std::vector<Frame>> per_target;
    std::map<int, const TaggedSample*> where;
    std::vector<double> sizes;
    for (const auto& t : samples) {
      double x = 0, y = 0, gx = 0, gy = 0;
      bool tracked = false;
      if (!sees(t.seen_by, e)) continue;
      if (!pupil_and_glint(*t.sample, center_, glints_, e, x, y, gx, gy, tracked)) continue;
      Frame f{.x = x, .y = y, .gx = gx, .gy = gy};
      if (const int view = t.sample->layout().view_of(static_cast<Eye>(e)); view >= 0 && mm_per_px > 0) {
        if (const auto size = t.sample->get(size_, view); size.good() && size->diameter > 0) f.d = size->diameter * mm_per_px;
      }
      if (std::isfinite(f.d)) sizes.push_back(f.d);
      per_target[t.target].push_back(f);
      where[t.target] = &t;
    }
    std::sort(sizes.begin(), sizes.end());
    auto percentile = [&](double q) { return sizes[static_cast<std::size_t>(q * static_cast<double>(sizes.size() - 1))]; };
    const bool split = varied && sizes.size() >= 30 && percentile(0.95) - percentile(0.05) >= kMinPupilRangeMm;
    if (varied) *varied = split;
    constexpr std::size_t kGroups = 3;
    std::vector<Observation> out;
    for (auto& [k, frames] : per_target) {
      // This eye's own direction to it (PLUGINS-SPEC 8.12), as the core worked it out; the fits aim
      // again from where they find the eye.
      const Target own = where[k]->eyes[static_cast<std::size_t>(e)];
      auto observation = [&](std::span<const Frame> part, double weight) {
        Observation o{.h = own.h, .v = own.v, .at = where[k]->at, .weight = weight};
        std::vector<double> xs, ys, gxs, gys, ds;
        for (const Frame& f : part) {
          xs.push_back(f.x);
          ys.push_back(f.y);
          if (std::isfinite(f.gx)) {
            gxs.push_back(f.gx);
            gys.push_back(f.gy);
          }
          if (std::isfinite(f.d)) ds.push_back(f.d);
        }
        o.x = median(xs);
        o.y = median(ys);
        o.d = median(ds);
        if (gxs.size() >= 3 && gxs.size() * 2 >= xs.size()) {
          o.gx = median(gxs);
          o.gy = median(gys);
        }
        out.push_back(o);
      };
      if (!split) {
        if (frames.size() >= 3) observation(frames, 1.0);
        continue;
      }
      std::erase_if(frames, [](const Frame& f) { return !std::isfinite(f.d); });
      if (frames.size() < 3) continue;
      if (frames.size() < 3 * kGroups) {  // too few to tell apart: one observation
        observation(frames, 1.0);
        continue;
      }
      std::sort(frames.begin(), frames.end(), [](const Frame& a, const Frame& b) { return a.d < b.d; });
      for (std::size_t g = 0; g < kGroups; ++g) {
        const std::size_t from = g * frames.size() / kGroups, to = (g + 1) * frames.size() / kGroups;
        observation(std::span<const Frame>(frames).subspan(from, to - from), 1.0 / static_cast<double>(kGroups));
      }
    }
    return out;
  }

  FitResult fit_one_point(const std::vector<TaggedSample>& samples, const Models& models, const SettingsSnapshot& s,
                          const Pose& head) {
    FitResult result;
    const bool glints = s.get(use_glints_);
    const auto current = models.get(eye_model_);
    const auto placed_at = models.get(head_model_);  // where it last found the eyes
    const auto rig = s.rig_ptr();
    Model m;
    m.id = eye_model_.id();
    m.source = "fitted";
    m.by = name_ + ": " + (current ? kOneTargetCorrects : kOneTargetCalibrates);
    m.values = Json::object();
    m.values["drift"] = current && current->values.contains("drift") ? current->values["drift"] : Json::array();
    m.quality = Json::object();
    std::string summary;
    auto note = [&](const std::string& text) { summary += std::string(summary.empty() ? "" : "; ") + text; };
    std::array<std::optional<Vec3>, kEyeCount> found_eyes;  // where each eye is in the rig, when found
    const double distance = target_distance(s);
    // A correction uses the rig's tolerance on the head as it is, the depth with it; a calibration holds the depth.
    Priors pr = priors(s, current && placed_at);
    // A correction's prior for the eyes' distance is what the calibration knew of it, its posterior, not the population's
    // (PLUGINS-SPEC 8.11): a grid measured it (tight), a placement hardly did (loose). One principle, no rule: the distance
    // moves as far as its uncertainty allows, and how far apart the image puts the eyes is then evidence of how far the head is.
    if (current && placed_at && placed_at->values.contains("at_calibration")) {
      const Json known = placed_at->values["at_calibration"].value("priors", Json::object()).value("eye_distance", Json::object());
      if (known.contains("value") && known.contains("spread") && known["spread"].is_number()) {
        pr.eye_distance_known = Priors::Known{known["value"].get<double>(), known["spread"].get<double>()};
      }
    }
    const TargetEyes seen = seen_by(samples);  // one eye only: the other is kept (PLUGINS-SPEC 20.4)
    std::array<EyeJob, kEyeCount> jobs;
    HeadFit head_fit;
    for (int e = 0; e < kEyeCount; ++e) {  // each eye prepared; then both fitted together; then each written
      if (!sees(seen, e)) continue;
      EyeJob& job = jobs[static_cast<std::size_t>(e)];
      EyeView view;
      const bool has_view = eye_view_of(samples, *rig, e, view);
      job.obs = observations(samples, e, has_view ? view.mm_per_px : kNaN);
      auto& obs = job.obs;
      if (obs.empty()) {
        note(std::string("no pupil for the ") + eye_key(e) + " eye");
        continue;
      }
      if (glints && !obs.front().glint()) {
        note(std::string("no glint for the ") + eye_key(e) + " eye");
        continue;
      }
      // Keeps what a grid fitted, or a hand placed (the subject's eye, the camera); only where the
      // eye is changes, as when the camera moved. Otherwise the default eye.
      Eye3D in_effect;
      bool effect_glints = false;
      const bool from_model = model_in_effect(current, e, in_effect, effect_glints) && effect_glints == glints;
      if (from_model) {
        // The model's eye and camera are in the frame of the head its calibration found (the head
        // model's): in this fit's head's.
        const Pose now_from_model = inverse(head) * (placed_at ? calibrated_head(placed_at->values) : Pose{});
        in_effect.rest_center = now_from_model(in_effect.rest_center);
        in_effect.camera = in_effect.camera.in(now_from_model);
      }
      const Json& was = from_model ? current->values[eye_key(e)] : Json::object();
      const bool by_hand = from_model && placed_by_hand(was);
      FitStart st;
      Vec3 here = view.place;
      if (from_model && placed_at) (void)model_eye_place(placed_at->values, e, here);
      st.eye.camera = camera_for(view, head);
      if (from_model) {
        st.eye.shape = in_effect.shape;
        st.eye.kappa_h = in_effect.kappa_h;
        st.eye.kappa_v = in_effect.kappa_v;
        st.eye.reach_ratio = in_effect.reach_ratio;
        st.eye.primary_pitch_deg = in_effect.primary_pitch_deg;
        st.eye.pupil_size = in_effect.pupil_size;  // a drift correction re-places the eye, its constants kept
        if (by_hand) st.eye.camera = in_effect.camera;  // a placement by hand keeps its camera (its zero)
      } else {  // the population's eye
        st.eye.shape = pr.pop.shape();
        st.eye.reach_ratio = pr.pop.reach_ratio.mean;
        st.eye.kappa_h = pr.pop.kappa_h_of(e);
        st.eye.kappa_v = pr.pop.kappa_v_deg;
      }
      st.eye.rest_center = inverse(head)(here);
      st.place = st.eye.rest_center;
      st.kappa_h = st.eye.kappa_h;
      st.lights = lights_for(*rig, view, head, st.eye.camera);
      st.lights_known = !rig->camera(view.camera).lights.empty();
      st.vector = glints;
      if (from_model && glints) {
        const Json g = was.value("glint_offset_px", Json::array({0.0, 0.0}));
        st.glint_offset = {g[0].get<double>(), g[1].get<double>()};
      }
      // The iris's width the model keeps (to draw the iris, and for torsion): the model in effect's,
      // else a typical one. The fit doesn't use the iris: the camera's calibration and the rig give the
      // scale (the PI, 2026-11-23).
      st.eye.iris_mm = from_model ? was.value("iris_mm", kNaN) : pr.pop.iris_mm();
      turn_into_head(obs, head);
      // With a model in effect (a grid's, a placement's by hand or by one target): how far off its gaze
      // was at the target before placing it again (the drift, PLUGINS-SPEC 8.8, 8.8.1).
      double drift = kNaN;
      if (from_model) {
        Eye3D before = in_effect;
        if (!by_hand) before.camera = st.eye.camera;
        before.rest_center = st.eye.rest_center;
        const auto g = gaze_at(before, st.lights, glints, st.glint_offset, {obs.front()});
        const double h = g.front().first, v = g.front().second;
        if (std::isfinite(h)) drift = fick_angle_between(h, v, obs.front().h, obs.front().v);
      }
      job.start = std::move(st);
      job.here = here;
      job.view = view;
      job.in_effect = in_effect;
      job.was = was;
      job.from_model = from_model;
      job.by_hand = by_hand;
      job.drift = drift;
      job.active = true;
    }
    // Placed: the eyes' centers from the targets, the head's depth with its prior, together; aimed again from where they
    // are until that settles.
    const bool any_placed = fit_jobs(jobs, pr, head, distance, head_fit);
    for (int e = 0; e < kEyeCount; ++e) {
      EyeJob& job = jobs[static_cast<std::size_t>(e)];
      if (!job.active) continue;
      if (!any_placed) {
        note(std::string(eye_key(e)) + ": the target is out of the model's reach (check the camera settings)");
        continue;
      }
      FitStart& st = job.start;
      FitEnd& end = job.end;
      const Vec3 here = job.here;
      const bool from_model = job.from_model, by_hand = job.by_hand;
      const double drift = job.drift;
      const Eye3D& in_effect = job.in_effect;
      const Json& was = job.was;
      found_eyes[static_cast<std::size_t>(e)] = here;
      if (!std::isnan(drift)) {
        const Vec3 moved = end.eye.rest_center - in_effect.rest_center;
        m.values["drift"].push_back({{"time", wall_time_now()}, {"group", eye_key(e)}, {"error_deg", drift},
                                     {"moved_mm", {moved.x, moved.y, moved.z}}});
        m.quality["drift_deg"][eye_key(e)] = drift;
        char buf[96];
        std::snprintf(buf, sizeof buf, "%s was %.2f° off", eye_key(e), drift);
        note(buf);
      }
      Json fitted = from_model ? was.value("fitted", Json::array()) : Json::array();
      for (const char* k : {"center", "depth"}) {
        const bool now = std::find(end.fitted.begin(), end.fitted.end(), Json(k)) != end.fitted.end();
        if (now && std::find(fitted.begin(), fitted.end(), Json(k)) == fitted.end()) fitted.push_back(k);
      }
      m.values[eye_key(e)] = eye_values(end.eye, st.lights, end.glint_offset, glints, fitted, end.priors,
                                        corners_in_effect(current, e, end.eye.shape));
      if (signal_) {
        double mm = 0;
        const EyeGeometry g = orthographic_view(end.eye, mm);
        (void)fit_signal("one_point", signal_observations(samples, e, &here, distance, head), g, mm, population_of(s),
                         previous_signal(current, e), m.values[eye_key(e)], summary, e);
      }
      if (Point c; center_seen(samples, e, *rig, end.eye.shape, population_of(s), here, c)) {
        m.values[eye_key(e)]["center_seen_px"] = {{"x", c.x}, {"y", c.y}};  // where the head was
      }
      // A grid's range stays with what it fitted, and what a hand placed with the placement.
      if (from_model && was.contains("range_deg")) m.values[eye_key(e)]["range_deg"] = was["range_deg"];
      if (by_hand) {
        if (was.contains("placed")) m.values[eye_key(e)]["placed"] = was["placed"];
      }
    }
    if (m.values.size() <= 1) {  // only the drift list: no eye placed
      result.message = summary;
      return result;
    }
    result.models.push_back(std::move(m));  // the eye model first, then the head model
    add_head_model(result, result.models.back(), found_eyes, summary, placed_at != nullptr,
                   seen == TargetEyes::Both ? nullptr : placed_at.get(), current ? placed_at.get() : nullptr);
    if (seen == TargetEyes::Both) keep_head_report(result, head_fit);  // one eye seen: the head model keeps the last report
    if (seen == TargetEyes::Both && current && placed_at) note_head_correction(result, summary, samples, *placed_at);
    result.ok = true;
    const std::string what = current ? "drift corrected" : "eye model placed";
    result.message = summary.empty() ? what : what + "; " + summary;
    return result;
  }

  FitResult fit_grid(const std::vector<TaggedSample>& samples, const Models& models, const SettingsSnapshot& s,
                     const Pose& head) {
    FitResult result;
    const auto current = models.get(eye_model_);
    const auto placed_at = models.get(head_model_);  // where it last found the eyes
    const bool glints = s.get(use_glints_);
    const auto rig = s.rig_ptr();
    Model eye;
    eye.id = eye_model_.id();
    eye.source = "fitted";
    eye.by = name_ + ": Start calibration";
    eye.values = Json::object();
    std::string summary;
    auto note = [&](const std::string& text) { summary += std::string(summary.empty() ? "" : "; ") + text; };
    std::array<std::optional<Vec3>, kEyeCount> found_eyes;  // where each eye is in the rig, when found
    const double distance = target_distance(s);
    const Priors pr = priors(s);
    const TargetEyes seen = seen_by(samples);  // one eye only: the other is kept (PLUGINS-SPEC 20.4)
    std::array<EyeJob, kEyeCount> jobs;
    HeadFit head_fit;
    for (int e = 0; e < kEyeCount; ++e) {  // each eye prepared; then both fitted together; then each written
      if (!sees(seen, e)) continue;
      EyeJob& job = jobs[static_cast<std::size_t>(e)];
      EyeView view;
      const bool has_view = eye_view_of(samples, *rig, e, view);
      bool varied = false;
      job.obs = observations(samples, e, has_view ? view.mm_per_px : kNaN, &varied);
      auto& obs = job.obs;
      // The targets seen: one each, however many observations the pupil's size told them into (their weights add up to one).
      auto targets_seen = [&](bool with_glint) {
        double n = 0;
        for (const Observation& o : obs) n += !with_glint || o.glint() ? o.weight : 0.0;
        return static_cast<int>(std::lround(n));
      };
      if (targets_seen(false) < 5) {
        note(std::string(eye_key(e)) + ": too few targets seen (" + std::to_string(targets_seen(false)) + " of at least 5)");
        continue;
      }
      if (glints && targets_seen(true) < 5) {
        note(std::string(eye_key(e)) + ": too few targets with a glint");
        continue;
      }
      // Where the eye is (PLUGINS-SPEC 8.12): first where the last calibration found it, else where
      // the rig says, as the core aimed this eye's targets from; then where the fit finds it, and
      // fitted again with this eye's own direction to each target from there.
      Vec3 here = view.place;
      if (current && current->values.contains(eye_key(e)) && placed_at) (void)model_eye_place(placed_at->values, e, here);
      FitStart st;
      st.shape = true;
      st.eye.camera = camera_for(view, head);
      st.eye.rest_center = inverse(head)(here);
      st.place = st.eye.rest_center;
      st.kappa_h = pr.pop.kappa_h_of(e);
      st.eye.shape = pr.pop.shape();  // the population's eye, where it starts
      st.eye.reach_ratio = pr.pop.reach_ratio.mean;
      st.eye.kappa_h = st.kappa_h;
      st.eye.kappa_v = pr.pop.kappa_v_deg;
      st.lights = lights_for(*rig, view, head, st.eye.camera);
      st.lights_known = !rig->camera(view.camera).lights.empty();
      st.vector = glints;
      // A typical iris, kept to draw it and for torsion; the fit doesn't use the iris (the PI, 2026-11-23).
      st.eye.iris_mm = pr.pop.iris_mm();
      // The pupil's size term, when the run moved the pupil's size: zero at the size the run's targets had in the middle, its parts fitted with a prior of none.
      if (varied) {
        std::vector<double> sizes;
        for (const Observation& o : obs) {
          if (std::isfinite(o.d)) sizes.push_back(o.d);
        }
        st.pupil_term = !sizes.empty();
        if (st.pupil_term) st.eye.pupil_size.reference_mm = median(sizes);
      }
      turn_into_head(obs, head);
      job.start = std::move(st);
      job.here = here;
      job.view = view;
      job.active = true;
    }
    // Both eyes together (PLUGINS-SPEC 8.5.3), each aimed again from where the fit puts it until that settles.
    std::string size_said;  // each eye's pupil-size term, when the run gave one
    const bool fitted_once = fit_jobs(jobs, pr, head, distance, head_fit);
    for (int e = 0; e < kEyeCount; ++e) {
      EyeJob& job = jobs[static_cast<std::size_t>(e)];
      if (!job.active) continue;
      if (!fitted_once) {
        note(std::string(eye_key(e)) + ": the targets are out of the model's reach (check the camera settings)");
        continue;
      }
      auto& obs = job.obs;
      FitStart& st = job.start;
      FitEnd& end = job.end;
      const Vec3 here = job.here;
      found_eyes[static_cast<std::size_t>(e)] = here;
      // With a signal (PLUGINS-SPEC 8.8.2): its part fitted on the eye seen orthographically where
      // it is.
      Json signal_values;
      std::vector<SignalObservation> signal_obs;
      double mm = 0;
      const EyeGeometry ortho = orthographic_view(end.eye, mm);
      if (signal_) {
        signal_obs = signal_observations(samples, e, &here, distance, head);
        Json fitted_signal = Json::object();
        if (!fit_signal("grid", signal_obs, ortho, mm, population_of(s), nullptr, fitted_signal, summary, e)) continue;
        signal_values = fitted_signal["signal"];
      }

      // What the model leaves at the targets, as angles: its error, its own.
      double seen_weight = 0;  // the targets: one each, however many observations the pupil's size told them into
      double model2 = 0, model_worst = 0;
      auto leave = [&](double target_h, double target_v, double h, double v, double weight) {
        const double off = fick_angle_between(target_h, target_v, h, v);
        model2 += weight * off * off;
        model_worst = std::max(model_worst, off);
        seen_weight += weight;
      };
      if (signal_) {
        for (const auto& o : signal_obs) {
          double h = 0, v = 0;
          if (signal_->gaze(o.values, ortho, mm, signal_values, Point{0, 0}, h, v)) leave(o.h, o.v, h, v, 1.0);
        }
      } else {
        const auto gaze = gaze_at(end.eye, st.lights, glints, end.glint_offset, obs);
        for (std::size_t k = 0; k < obs.size(); ++k) {
          if (std::isfinite(gaze[k].first)) leave(obs[k].h, obs[k].v, gaze[k].first, gaze[k].second, obs[k].weight);
        }
      }
      const int seen = static_cast<int>(std::lround(seen_weight));
      if (seen < 5) {
        note(std::string(eye_key(e)) + ": the model doesn't reach the targets (check the camera settings)");
        continue;
      }
      const double model_rms = std::sqrt(model2 / seen_weight);
      if (model_rms > 5.0) {
        char buf[160];
        std::snprintf(buf, sizeof buf, "%s: the model misses the targets by %.1f° (check the camera settings)",
                      eye_key(e), model_rms);
        note(buf);
        continue;
      }
      eye.values[eye_key(e)] = eye_values(end.eye, st.lights, end.glint_offset, glints, end.fitted, end.priors,
                                          corners_in_effect(current, e, end.eye.shape), end.rejected);
      for (const Json& r : end.rejected) {  // said, not hidden: what was left out and how far it was
        char buf[200];
        std::snprintf(buf, sizeof buf, "%s: left out the %s at (%.1f°, %.1f°), %.0f px from the model's (the others %.1f px)", eye_key(e),
                      r["input"].get<std::string>().c_str(), r["h"].get<double>(), r["v"].get<double>(), r["off_px"].get<double>(),
                      r["typical_px"].get<double>());
        note(buf);
      }
      if (signal_) eye.values[eye_key(e)]["signal"] = signal_values;
      if (const PupilSizeTerm& t = end.eye.pupil_size; t.fitted()) {  // said, not hidden: what the pupil's size does to the pupil's center
        char buf[200];
        std::snprintf(buf, sizeof buf, "%s: the pupil's size shifts its center %.3f mm to the right and %.3f mm up per mm of diameter (about %.2f° of gaze per mm)",
                      eye_key(e), t.shift[0], t.shift[1], std::hypot(t.shift[0], t.shift[1]) / end.eye.shape.pupil_distance_mm / kRadPerDeg);
        size_said += (size_said.empty() ? "" : "; ") + std::string(buf);
      }
      if (Point c; center_seen(samples, e, *rig, end.eye.shape, population_of(s), here, c)) {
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
      // The model's own error at the targets.
      eye.quality["error_deg"][eye_key(e)] = model_rms;
      eye.quality["max_error_deg"][eye_key(e)] = model_worst;
      eye.quality["targets"][eye_key(e)] = seen;
      char buf[160];
      std::snprintf(buf, sizeof buf, "%s %.2f° (max %.2f°)", eye_key(e), model_rms, model_worst);
      summary += std::string(summary.empty() ? "" : ", ") + buf;
    }
    if (eye.values.empty()) {
      result.message = summary;
      return result;
    }
    result.models.push_back(std::move(eye));  // the eye model first, then the head model
    std::string head_said;
    add_head_model(result, result.models.front(), found_eyes, head_said, placed_at != nullptr,
                   seen == TargetEyes::Both ? nullptr : placed_at.get());
    if (seen == TargetEyes::Both) keep_head_report(result, head_fit);  // one eye seen: the head model keeps the last report
    result.ok = true;
    result.message = "gaze error " + summary;
    if (!size_said.empty()) result.message += "; " + size_said;
    if (!head_said.empty()) result.message += "; " + head_said;
    return result;
  }

  Param<double> amplitude_, settle_, collect_;
  std::string amplitude_path_, aspect_path_;
  std::string targets_path_;  // how many targets Start calibration shows
  Param<bool> use_glints_;
  Param<std::string> targets_, aspect_;
  In<out::PupilCenter> center_;
  In<out::Glints> glints_;
  In<out::TorsionAngle> torsion_;
  In<out::IrisSize> iris_;
  In<out::PupilEllipse> ellipse_;
  In<out::PupilSize> size_;
  Out<out::GazeAngles> angles_;
  Out<out::GazeDirection> direction_;
  Out<out::GazeEyeOrientation> orientation_;
  In<out::HeadOrientation> head_;
  Out<out::GazeWorld> world_;
  std::shared_ptr<const Rig> world_rig_;  // on_head_ is for this cameras' model and this layout
  const void* world_layout_ = nullptr;
  std::array<bool, kEyeCount> on_head_{};
  BothEyesGaze both_;
  std::shared_ptr<const Model> decoded_eye_;
  std::array<Decoded, kEyeCount> eyes_{};
  // Following the head (PLUGINS-SPEC 8.12, part 2b).
  Param<bool> follow_head_;
  In<out::HeadSlip> slip_;
  In<out::HeadPosition> position_;
  ModelOut eye_model_, head_model_, torsion_model_;  // what it fits
  Param<bool> torsion_one_;  // Drift correction also sets the torsion reference
  std::string torsion_one_path_;
  std::array<GlobeOf, kEyeCount> globes_;           // each eye's globe this frame (place_eyes)
  std::array<Eye3D, kEyeCount> now_{};               // each eye, its camera where it is this frame
  std::array<std::vector<Vec3>, kEyeCount> lights_;  // the lights there, the eye's frame
  std::array<std::vector<Vec3>, kEyeCount> lights_at_calibration_;
  std::array<Quaternion, kEyeCount> turn_{};         // how its camera has turned in the head's frame
  std::array<EyeGeometry, kEyeCount> ortho_now_{};   // seen orthographically there, for a plugin's signal
  std::array<double, kEyeCount> ortho_mm_{};
  std::array<Point, kEyeCount> shift_{};             // how far its center moved there
  struct ScaleCache {
    std::shared_ptr<const Rig> rig;
    int camera = -1;
    double mm_per_px = kNaN;
  };
  std::array<ScaleCache, kEyeCount> scale_cache_{};   // the rig's pixel size at each eye, per rig and camera
  std::array<double, kEyeCount> pupil_scale_{};       // the pupil's mm per px this frame: the rig's, the head's move since the calibration in it
  std::string name_ = "gaze.eye_model";
  std::unique_ptr<EyeModelSignal> signal_;  // a plugin's (PLUGINS-SPEC 8.8.2), or none
  mutable std::vector<double> signal_buf_;

  /// Calibrate by hand (PLUGINS-SPEC 8.8.1): the frame shown when it starts, held with its cameras'
  /// images. calibration.placing gives them and where placing starts, .preview how a placement shows
  /// before it's applied, .place fits it (refused, the frame kept, when it doesn't fit).
  class ByHandRun : public CalibrationRun {
   public:
    ByHandRun(EyeModelCalibration& cal, const ProcedureInfo& info, RunControl& core)
        : cal_(cal), core_(core), procedure_(info.id), held_(core.latest()) {
      core_.event("placed by hand on frame " + std::to_string(held_.sample->info.frame_number), held_.sample->info.frame_number);
    }
    void frame(const RunFrame&) override {}  // the frame held: nothing per frame
    [[nodiscard]] Json status() const override {
      return {{"by_hand", true}, {"frame", held_.sample->info.frame_number}, {"target", 0}, {"targets", 0},
              {"phase", "placing"}, {"progress", 0.0}};
    }
    [[nodiscard]] std::optional<RunCollected> collected() override {
      std::lock_guard lock(mutex_);
      if (!placed_ || taken_) return std::nullopt;
      taken_ = true;
      return std::move(collected_);
    }
    Json command(const std::string& name, const Json& params) override {
      if (name == "placing") return placing();
      if (name == "preview") {
        if (!params.is_object()) throw CommandError("placed: as calibration.place takes it");
        return cal_.placing(procedure_, TaggedSample{0, Target{}, held_.sample, params, {}, held_.cameras}, core_.models(),
                            *core_.settings());
      }
      if (name == "place") return place(params);
      return CalibrationRun::command(name, params);
    }

   private:
    /// The frame held: each camera's image (gray, base64, with its roi on the sensor), the views,
    /// and what the calibration says to draw and where placing starts.
    [[nodiscard]] Json placing() const {
      Json what = cal_.placing(procedure_, TaggedSample{0, Target{}, held_.sample, Json(), {}, held_.cameras}, core_.models(),
                               *core_.settings());
      Json imgs = Json::array();
      for (const auto& im : *held_.cameras) {
        std::string pixels;
        append_base64(pixels, im.gray.data(), im.gray.size());
        imgs.push_back({{"camera", im.camera},
                        {"roi", {im.roi.x, im.roi.y, im.roi.width, im.roi.height}},
                        {"width", im.width},
                        {"height", im.height},
                        {"pixels", std::move(pixels)}});
      }
      Json views = Json::array();
      const SampleBlock& held = *held_.sample;
      const SampleLayout& layout = held.layout();
      for (int v = 0; v < layout.view_count(); ++v) {
        const ViewInfo& vi = held.info.views[static_cast<std::size_t>(v)];
        views.push_back({{"eye", to_string(layout.view_eye(v))},
                         {"camera", vi.camera},
                         {"tracked", vi.tracked},
                         {"region", {vi.region.x, vi.region.y, vi.region.width, vi.region.height}}});
      }
      return {{"component", cal_.name()}, {"procedure", procedure_}, {"frame", held.info.frame_number},
              {"images", std::move(imgs)}, {"views", std::move(views)}, {"placing", std::move(what)}};
    }
    /// What the person placed: fitted dry first, refused when it doesn't fit.
    Json place(const Json& placed) {
      if (!placed.is_object()) {
        throw CommandError("placed: {\"left\": {\"center\": [x, y], \"mm_per_px\": s, \"shape\": {...}, "
                           "\"kappa_deg\": [h, v], \"iris_px\": w}, \"right\": {...}, \"zero\": false}");
      }
      const TaggedSample frame{0, Target{}, held_.sample, placed, {}, held_.cameras};
      const FitResult dry = cal_.fit(procedure_, {frame}, core_.models(), *core_.settings());
      if (!dry.ok) throw CommandError(dry.message);
      std::lock_guard lock(mutex_);
      if (placed_) throw CommandError("placed already: it's being fitted");
      RunCollected c;
      c.samples = {frame};
      c.frame_number = held_.sample->info.frame_number;
      // The zero's frame is kept with its images: the zero can be looked at again without the video.
      if (placed.value("zero", false)) c.images = held_.cameras;
      collected_ = std::move(c);
      placed_ = true;
      return Json::object();
    }

    EyeModelCalibration& cal_;
    RunControl& core_;
    const std::string procedure_;
    const HeldFrame held_;
    std::mutex mutex_;
    bool placed_ = false, taken_ = false;
    std::optional<RunCollected> collected_;
  };

  /// From eye movements (PLUGINS-SPEC 8.8.4): each globe placed where its iris unwraps the same on
  /// every frame but for torsion (iris_fit.hpp), refined as the frames come; no targets, nothing asked
  /// of the subject. The frames kept for the eye positions they add (up to kMostFrames); after the
  /// first kCollectSeconds, one reference moment for both eyes, chosen from the frames alone and
  /// kept; from where Calibrate by hand starts, a coarse look, then rounds of Nelder–Mead on the frames
  /// so far, until the eyes have turned kCoverageDeg each way across and each globe has stayed within
  /// kSettledPx and kSettledSize for kSettleSeconds. Then the same fit from two other reference
  /// moments: their spread is how well each globe is known (the reference frame moves it most). The
  /// placement goes to fit_by_hand, as a hand's would.
  class MovementsRun : public CalibrationRun {
   public:
    MovementsRun(const EyeModelCalibration& cal, RunControl& core)
        : cal_(cal), core_(core), models_(core.models()), settings_(core.settings()), rig_(settings_->rig_ptr()),
          started_(now()) {
      const auto head = models_.get(cal_.head_model_);
      head_ = head ? calibrated_head(head->values) : Pose{};
      progress_ = {{"phase", "collecting"}, {"progress", 0.0}, {"message", "waiting for frames"}, {"done", false}};
      core_.cameras_every(kFrameSeconds);
      worker_ = std::thread([this] { work(); });
    }
    ~MovementsRun() override {
      stop_ = true;
      if (worker_.joinable()) worker_.join();
      core_.cameras_every(-1);
    }

    /// Each frame with its cameras' images (about 25 a second), kept for the worker.
    void frame(const RunFrame& f) override {
      if (!f.cameras || done_) return;
      std::lock_guard lock(pending_mutex_);
      if (pending_.size() >= kMostPending) pending_.erase(pending_.begin());
      pending_.push_back({std::shared_ptr<const SampleBlock>(SampleBlock::copy_of(*f.sample)), f.cameras});
    }
    [[nodiscard]] bool outlasts_tracking() const override { return true; }
    [[nodiscard]] Json status() const override {
      std::lock_guard lock(progress_mutex_);
      return {{"refines", true},
              {"target", 0},
              {"targets", 0},
              {"phase", progress_.value("phase", "collecting")},
              {"progress", progress_.value("progress", 0.0)},
              {"message", progress_.value("message", "")}};
    }
    [[nodiscard]] std::optional<RunCollected> collected() override {
      if (!done_ || taken_.exchange(true)) return std::nullopt;
      core_.cameras_every(-1);
      RunCollected c;
      c.samples.push_back(result());
      c.frame_number = c.samples.back().sample ? c.samples.back().sample->info.frame_number : 0;
      return c;
    }
    Json command(const std::string& name, const Json& params) override {
      if (name == "refining") {
        std::lock_guard lock(progress_mutex_);
        return progress_;
      }
      if (name == "finish") {
        finish_ = true;
        return Json::object();
      }
      return CalibrationRun::command(name, params);
    }

   private:
    /// The worker: rounds of refining on the frames so far, until done, finished or stopped.
    void work() {
      while (!stop_) {
        const double started = now();
        Json p;
        try {
          p = refine();
        } catch (const std::exception& e) {
          p = progress();
          p["message"] = std::string("it failed: ") + e.what();
          p["done"] = true;
        }
        const bool done = p.value("done", false) || finish_;
        {
          std::lock_guard lock(progress_mutex_);
          progress_ = std::move(p);
        }
        core_.changed();
        if (done) {
          done_ = true;  // the last thing it does: result() reads what it found
          return;
        }
        if (now() - started < 0.05) std::this_thread::sleep_for(std::chrono::milliseconds(50));  // waiting for frames
      }
    }

    Json refine() {
      absorb();
      if (phase_ == Phase::Collecting) {
        begin_fit();
      } else if (phase_ == Phase::Fitting) {
        fit_round();
      } else if (phase_ == Phase::Checking) {
        check();
      }
      return progress();
    }

    TaggedSample result() {
      TaggedSample t;
      t.sample = reference_ ? reference_ : (shown_.sample ? shown_.sample : nullptr);
      // The reference moment's cameras' images, from its frames: the torsion reference's frame.
      if (reference_) {
        auto cameras = std::make_shared<std::vector<HeldImage>>();
        for (int e = 0; e < kEyeCount; ++e) {
          const EyeFit& f = eyes_[static_cast<std::size_t>(e)];
          const int v = reference_->layout().view_of(static_cast<Eye>(e));
          if (!f.on || v < 0 || f.ref >= frames_[static_cast<std::size_t>(e)].size()) continue;
          const int camera = reference_->info.views[static_cast<std::size_t>(v)].camera;
          if (std::any_of(cameras->begin(), cameras->end(), [&](const HeldImage& im) { return im.camera == camera; })) continue;
          const IrisFrame& fr = frames_[static_cast<std::size_t>(e)][f.ref];
          HeldImage im;
          im.camera = camera;
          im.roi = {fr.view.x0, fr.view.y0, fr.view.width, fr.view.height};
          im.width = fr.view.width;
          im.height = fr.view.height;
          im.gray.assign(fr.view.data, fr.view.data + static_cast<std::ptrdiff_t>(fr.view.width) * fr.view.height);
          cameras->push_back(std::move(im));
        }
        t.cameras = std::move(cameras);
      }
      Json placed = {{"zero", false}};
      Json quality = Json::object();
      std::string summary;
      for (int e = 0; e < kEyeCount; ++e) {
        const EyeFit& f = eyes_[static_cast<std::size_t>(e)];
        if (!f.on) continue;
        placed[eye_key(e)] = hand_at(e, f.globe);
        quality[eye_key(e)] = eye_quality(e);
        char b[200];
        std::snprintf(b, sizeof b, "%s%s globe at (%.1f, %.1f) px, %.4f mm a pixel%s", summary.empty() ? "" : "; ", eye_key(e),
                      f.globe.cx, f.globe.cy, f.globe.f, std::isfinite(f.spread_px) ? "" : " (how well: not checked)");
        summary += b;
        if (std::isfinite(f.spread_px)) {
          std::snprintf(b, sizeof b, ", within %.1f px and %.1f %% with other reference moments", f.spread_px, 100 * f.spread_size);
          summary += b;
        }
      }
      placed["quality"] = quality;
      placed["summary"] = summary;
      t.placed = std::move(placed);
      return t;
    }

   private:
    static constexpr std::size_t kMostPending = 64;
    static constexpr double kFrameSeconds = 0.04;     // the cameras' images about 25 times a second
    static constexpr std::size_t kMostFrames = 300;  // frame sets kept
    static constexpr double kCellPx = 10;            // the pupil's place, binned: a frame adds when its bin is short
    static constexpr int kPerCell = 3;
    static constexpr std::size_t kLeastFrames = 30;   // before the fit starts
    static constexpr std::size_t kSettledFrames = 100;
    static constexpr double kCollectSeconds = 2.0;
    static constexpr double kSettleSeconds = 3.0, kSettledPx = 0.5, kSettledSize = 0.01;
    // How far the eyes must have turned across, horizontally and vertically, through the model so far: a
    // floor (less, the eyes barely moved: the globe is weakly placed); how far they did is reported.
    static constexpr double kCoverageDeg = 10;
    static constexpr double kSizeBound = 1.3;   // the globe's size within 30 % of where it starts
    enum class Phase : std::uint8_t { Collecting, Fitting, Checking, Done };
    struct Pending {
      std::shared_ptr<const SampleBlock> sample;
      std::shared_ptr<const std::vector<HeldImage>> images;
    };
    struct EyeFit {
      bool on = false;     // placing found where to start
      Json start;          // where Calibrate by hand starts (its center, size, shape, kappa)
      Json corners;        // the eye's corners there, if any
      Globe globe;         // now: where it shows (px) and its pixel size (mm a pixel)
      double start_f = 0;
      std::size_t ref = 0;  // the reference's frame, in frames
      std::vector<double> scores;
      std::vector<std::pair<double, Globe>> history;  // (when, the globe then)
      double h_min = kNaN, h_max = kNaN, v_min = kNaN, v_max = kNaN;
      double spread_px = kNaN, spread_size = kNaN;
      std::map<std::pair<long, long>, int> cells;
      std::uint64_t last_frame = 0;
      Point last_pupil{kNaN, kNaN};
    };

    /// The frames that came since: each eye's iris frame, kept when it adds eye positions.
    void absorb() {
      std::vector<Pending> got;
      {
        std::lock_guard lock(pending_mutex_);
        got.swap(pending_);
      }
      for (auto& p : got) {
        if (!p.sample || !p.images) continue;
        ++seen_;
        const SampleBlock& s = *p.sample;
        std::array<IrisFrame, kEyeCount> f{};
        std::array<bool, kEyeCount> ok{};
        std::map<int, std::shared_ptr<const std::vector<std::uint8_t>>> shared;  // a camera's pixels, once
        for (int e = 0; e < kEyeCount; ++e) ok[static_cast<std::size_t>(e)] = frame_of(s, *p.images, e, shared, f[static_cast<std::size_t>(e)]);
        if (!ok[0] && !ok[1]) continue;
        ++usable_;
        for (int e = 0; e < kEyeCount; ++e) {
          auto& fit = eyes_[static_cast<std::size_t>(e)];
          auto& fr = f[static_cast<std::size_t>(e)];
          if (!ok[static_cast<std::size_t>(e)]) continue;
          if (std::isfinite(fit.last_pupil.x) && fr.frame > fit.last_frame) {
            fr.speed = std::hypot(fr.pupil.x - fit.last_pupil.x, fr.pupil.y - fit.last_pupil.y) / static_cast<double>(fr.frame - fit.last_frame);
          }
          fit.last_frame = fr.frame;
          fit.last_pupil = fr.pupil;
        }
        if (!starts_) find_starts(p.sample, p.images);
        bool adds = false;
        for (int e = 0; e < kEyeCount; ++e) {
          if (ok[static_cast<std::size_t>(e)] && eyes_[static_cast<std::size_t>(e)].cells[cell_of(f[static_cast<std::size_t>(e)].pupil)] < kPerCell) adds = true;
        }
        shown_ = p;
        if (!adds || kept_ >= kMostFrames) continue;
        for (int e = 0; e < kEyeCount; ++e) {
          if (!ok[static_cast<std::size_t>(e)]) continue;
          auto& fit = eyes_[static_cast<std::size_t>(e)];
          ++fit.cells[cell_of(f[static_cast<std::size_t>(e)].pupil)];
          frames_[static_cast<std::size_t>(e)].push_back(std::move(f[static_cast<std::size_t>(e)]));
        }
        samples_[s.info.frame_number] = p.sample;
        ++kept_;
      }
    }

    [[nodiscard]] static std::pair<long, long> cell_of(const Point& p) {
      return {std::lround(std::floor(p.x / kCellPx)), std::lround(std::floor(p.y / kCellPx))};
    }

    /// Eye `e`'s iris frame on sample `s`: its camera's pixels (shared between the eyes it sees), the
    /// pupil, its ellipse and the glints. False without a pupil and its ellipse.
    bool frame_of(const SampleBlock& s, const std::vector<HeldImage>& images, int e,
                  std::map<int, std::shared_ptr<const std::vector<std::uint8_t>>>& shared, IrisFrame& out) const {
      const int v = s.layout().view_of(static_cast<Eye>(e));
      if (v < 0 || !s.info.views[static_cast<std::size_t>(v)].tracked) return false;
      const auto pc = s.get(cal_.center_, v);
      const auto el = s.get(cal_.ellipse_, v);
      if (!pc.good() || !el.good() || !(el->ellipse.major > 0) || std::isnan(pc->center.x) || std::isnan(pc->center.y)) return false;
      const int camera = s.info.views[static_cast<std::size_t>(v)].camera;
      const HeldImage* image = nullptr;
      for (const auto& im : images) {
        if (im.camera == camera) image = &im;
      }
      if (!image || image->width <= 0 || image->height <= 0) return false;
      auto& pixels = shared[camera];
      if (!pixels) pixels = std::make_shared<const std::vector<std::uint8_t>>(image->gray);
      out.frame = s.info.frame_number;
      out.pixels = pixels;
      out.view = GrayView{.data = pixels->data(), .width = image->width, .height = image->height, .stride = image->width,
                          .x0 = image->roi.x, .y0 = image->roi.y};
      out.pupil = {pc->center.x, pc->center.y};
      out.pupil_r = el->ellipse.major / 2;
      out.roundness = el->ellipse.minor / el->ellipse.major;
      if (const auto g = s.get(cal_.glints_, v); g.good()) {
        for (std::int32_t k = 0; k < g->glints.count; ++k) {
          const auto& it = g->glints.items[static_cast<std::size_t>(k)];
          if (std::isnan(it.position.x) || std::isnan(it.position.y)) continue;
          const double r = (std::isfinite(it.size) ? it.size / 2 : 0.0) + 2;  // the torsion step's halo
          out.masks.push_back({.x = it.position.x, .y = it.position.y, .r2 = r * r});
        }
      }
      return true;
    }

    /// Where Calibrate by hand starts on this frame (placing): each eye's start and corners.
    void find_starts(const std::shared_ptr<const SampleBlock>& sample, const std::shared_ptr<const std::vector<HeldImage>>& images) {
      const Json p = cal_.placing("by_hand", TaggedSample{0, Target{}, sample, Json(), {}, images}, models_, *settings_);
      const Json eyes = p.value("eyes", Json::object());
      for (int e = 0; e < kEyeCount; ++e) {
        const Json eye = eyes.value(eye_key(e), Json());
        if (!eye.is_object() || !eye.contains("start") || !eye.contains("pupil")) continue;
        auto& fit = eyes_[static_cast<std::size_t>(e)];
        fit.start = eye["start"];
        if (eye.contains("corners")) fit.corners = {{"inner", eye["corners"]["inner"]}, {"outer", eye["corners"]["outer"]}};
        const Json c = fit.start["center"];
        fit.globe = {c[0].get<double>(), c[1].get<double>(), fit.start.value("mm_per_px", 0.0)};
        fit.start_f = fit.globe.f;
        fit.on = fit.start_f > 0;
        starts_ = starts_ || fit.on;
      }
    }

    /// The placement for eye `e` with its globe at `g`: the start's shape and kappa, the corners.
    [[nodiscard]] Json hand_at(int e, const Globe& g) const {
      const EyeFit& f = eyes_[static_cast<std::size_t>(e)];
      Json h = f.start;
      h["center"] = {g.cx, g.cy};
      h["mm_per_px"] = g.f;
      if (f.corners.is_object()) h["corners"] = f.corners;
      return h;
    }

    /// The eye as a hand placing it so would place it, on `frame`.
    bool eye_at(int e, const Globe& g, const SampleBlock& frame, Eye3D& eye) const {
      EyeView view;
      bool shaped = false;
      std::string why;
      return cal_.eye_as_placed(hand_at(e, g), frame, *rig_, e, head_, models_, *settings_, view, eye, shaped, why);
    }

    /// The loss for eye `e` with its globe at `g`, the reference frame `ref`: 0 beyond the size's bound.
    [[nodiscard]] double score(int e, const Globe& g, std::size_t ref) const {
      const EyeFit& f = eyes_[static_cast<std::size_t>(e)];
      if (!(g.f > 0) || std::abs(std::log(g.f / f.start_f)) >= std::log(kSizeBound) || !reference_) return 0;
      Eye3D eye;
      if (!eye_at(e, g, *reference_, eye)) return 0;
      return iris_mean_correlation(frames_[static_cast<std::size_t>(e)], ref, eye);
    }

    /// Each eye that's on, at once.
    template <class F>
    void each_eye(F f) {
      std::array<std::future<void>, kEyeCount> runs;
      for (int e = 0; e < kEyeCount; ++e) {
        if (eyes_[static_cast<std::size_t>(e)].on) runs[static_cast<std::size_t>(e)] = std::async(std::launch::async, [&f, e] { f(e); });
      }
      for (auto& r : runs) {
        if (r.valid()) r.get();
      }
    }

    /// After the first seconds: the reference moment, then a coarse look around each start.
    void begin_fit() {
      if (!starts_ || kept_ < kLeastFrames || now() - started_ < kCollectSeconds) return;
      const bool both = eyes_[0].on && eyes_[1].on;
      std::array<std::size_t, kEyeCount> refs{frames_[0].size(), frames_[1].size()};
      if (both) {
        refs = iris_reference_frames(frames_);
      } else {
        for (int e = 0; e < kEyeCount; ++e) {
          if (eyes_[static_cast<std::size_t>(e)].on) refs[static_cast<std::size_t>(e)] = iris_reference_frame(frames_[static_cast<std::size_t>(e)]);
        }
      }
      std::uint64_t moment = 0;
      for (int e = 0; e < kEyeCount; ++e) {
        auto& f = eyes_[static_cast<std::size_t>(e)];
        if (!f.on) continue;
        if (refs[static_cast<std::size_t>(e)] >= frames_[static_cast<std::size_t>(e)].size()) return;  // no steady moment yet
        f.ref = refs[static_cast<std::size_t>(e)];
        moment = frames_[static_cast<std::size_t>(e)][f.ref].frame;
      }
      reference_ = samples_[moment];
      reference_frame_ = moment;
      each_eye([&](int e) {
        auto& f = eyes_[static_cast<std::size_t>(e)];
        Globe best = f.globe;
        double best_score = score(e, best, f.ref);
        for (double dx = -45; dx <= 45; dx += 15) {
          for (double dy = -45; dy <= 45; dy += 15) {
            for (const double sf : {0.85, 1.0, 1.15}) {
              const Globe g{f.globe.cx + dx, f.globe.cy + dy, f.globe.f * sf};
              if (const double v = score(e, g, f.ref); v > best_score) best_score = v, best = g;
            }
          }
        }
        f.globe = best;
        f.scores.push_back(best_score);
        f.history.emplace_back(now(), best);
      });
      phase_ = Phase::Fitting;
    }

    /// A round of Nelder–Mead on the frames so far, from where each globe is.
    void fit_round() {
      each_eye([&](int e) {
        auto& f = eyes_[static_cast<std::size_t>(e)];
        const Globe g = globe_nelder_mead(f.globe, [&](const Globe& t) { return score(e, t, f.ref); }, 2.0, 0.02, 16);
        f.globe = g;
        f.scores.push_back(score(e, g, f.ref));
        f.history.emplace_back(now(), g);
        coverage(e);
      });
      bool settled = kept_ >= kSettledFrames;
      for (int e = 0; e < kEyeCount; ++e) {
        if (eyes_[static_cast<std::size_t>(e)].on) settled = settled && covered(e) && steady(e);
      }
      if (settled) phase_ = Phase::Checking;
    }

    /// How far eye `e` turned on the frames kept, through the model so far.
    void coverage(int e) {
      auto& f = eyes_[static_cast<std::size_t>(e)];
      Eye3D eye;
      if (!reference_ || !eye_at(e, f.globe, *reference_, eye)) return;
      f.h_min = f.v_min = kNaN;
      f.h_max = f.v_max = kNaN;
      for (const IrisFrame& fr : frames_[static_cast<std::size_t>(e)]) {
        Vec3 axis;
        if (!eye_pupil_axis(eye, fr.pupil.x, fr.pupil.y, axis)) continue;
        const Target t = fick_of(line_of_sight(axis, eye.kappa_h, eye.kappa_v, 0.0, eye.primary_pitch_deg));
        f.h_min = std::isnan(f.h_min) ? t.h : std::min(f.h_min, t.h);
        f.h_max = std::isnan(f.h_max) ? t.h : std::max(f.h_max, t.h);
        f.v_min = std::isnan(f.v_min) ? t.v : std::min(f.v_min, t.v);
        f.v_max = std::isnan(f.v_max) ? t.v : std::max(f.v_max, t.v);
      }
    }
    [[nodiscard]] bool covered(int e) const {
      const EyeFit& f = eyes_[static_cast<std::size_t>(e)];
      return f.h_max - f.h_min >= kCoverageDeg && f.v_max - f.v_min >= kCoverageDeg;
    }
    /// The globe within kSettledPx and kSettledSize of where it is now, over the last kSettleSeconds.
    [[nodiscard]] bool steady(int e) const {
      const EyeFit& f = eyes_[static_cast<std::size_t>(e)];
      if (f.history.empty() || f.history.front().first > now() - kSettleSeconds) return false;
      const Globe& last = f.history.back().second;
      for (auto it = f.history.rbegin(); it != f.history.rend() && it->first >= now() - kSettleSeconds; ++it) {
        if (std::hypot(it->second.cx - last.cx, it->second.cy - last.cy) > kSettledPx ||
            std::abs(it->second.f / last.f - 1) > kSettledSize) {
          return false;
        }
      }
      return true;
    }
    /// How far the globe moved over the last kSettleSeconds (px), for the interface.
    [[nodiscard]] double moved(int e) const {
      const EyeFit& f = eyes_[static_cast<std::size_t>(e)];
      if (f.history.empty()) return kNaN;
      const Globe& last = f.history.back().second;
      double most = 0;
      for (auto it = f.history.rbegin(); it != f.history.rend() && it->first >= now() - kSettleSeconds; ++it) {
        most = std::max(most, std::hypot(it->second.cx - last.cx, it->second.cy - last.cy));
      }
      return most;
    }

    /// Settled: the same fit from two other reference moments; their spread from it.
    void check() {
      std::vector<std::uint64_t> skip{reference_frame_};
      for (int k = 0; k < 2; ++k) {
        const bool both = eyes_[0].on && eyes_[1].on;
        std::array<std::size_t, kEyeCount> refs{frames_[0].size(), frames_[1].size()};
        if (both) {
          refs = iris_reference_frames(frames_, skip);
        } else {
          // One eye: its roundest frame not yet used.
          for (int e = 0; e < kEyeCount; ++e) {
            if (!eyes_[static_cast<std::size_t>(e)].on) continue;
            std::vector<IrisFrame> rest;
            for (const auto& fr : frames_[static_cast<std::size_t>(e)]) {
              if (std::find(skip.begin(), skip.end(), fr.frame) == skip.end()) rest.push_back(fr);
            }
            const std::size_t i = iris_reference_frame(rest);
            if (i < rest.size()) {
              for (std::size_t j = 0; j < frames_[static_cast<std::size_t>(e)].size(); ++j) {
                if (frames_[static_cast<std::size_t>(e)][j].frame == rest[i].frame) refs[static_cast<std::size_t>(e)] = j;
              }
            }
          }
        }
        bool found = true;
        for (int e = 0; e < kEyeCount; ++e) {
          if (eyes_[static_cast<std::size_t>(e)].on && refs[static_cast<std::size_t>(e)] >= frames_[static_cast<std::size_t>(e)].size()) found = false;
        }
        if (!found) break;
        for (int e = 0; e < kEyeCount; ++e) {
          if (eyes_[static_cast<std::size_t>(e)].on) skip.push_back(frames_[static_cast<std::size_t>(e)][refs[static_cast<std::size_t>(e)]].frame);
        }
        each_eye([&](int e) {
          auto& f = eyes_[static_cast<std::size_t>(e)];
          const std::size_t ref = refs[static_cast<std::size_t>(e)];
          const Globe g = globe_nelder_mead(f.globe, [&](const Globe& t) { return score(e, t, ref); }, 2.0, 0.02, 30);
          const double px = std::hypot(g.cx - f.globe.cx, g.cy - f.globe.cy), size = std::abs(g.f / f.globe.f - 1);
          f.spread_px = std::isnan(f.spread_px) ? px : std::max(f.spread_px, px);
          f.spread_size = std::isnan(f.spread_size) ? size : std::max(f.spread_size, size);
        });
      }
      phase_ = Phase::Done;
    }

    [[nodiscard]] Json eye_quality(int e) const {
      const EyeFit& f = eyes_[static_cast<std::size_t>(e)];
      Json q = {{"frames", frames_[static_cast<std::size_t>(e)].size()},
                {"reference_frame", reference_frame_},
                {"score", f.scores.empty() ? Json() : Json(f.scores.back())}};
      if (std::isfinite(f.h_min)) q["range_deg"] = {{"h", {f.h_min, f.h_max}}, {"v", {f.v_min, f.v_max}}};
      if (std::isfinite(f.spread_px)) q["spread"] = {{"px", f.spread_px}, {"size", f.spread_size}};
      return q;
    }

    /// How it stands, for the interface (calibration.refining): the phase and a message; per eye the
    /// globe, its score over the rounds, the eye positions so far and, once checked, its spread; and
    /// the latest frame with each eye as the model so far places it, to draw as placing by hand does.
    [[nodiscard]] Json progress() const {
      Json j;
      const char* phase = phase_ == Phase::Collecting ? "collecting" : phase_ == Phase::Fitting ? "fitting"
                          : phase_ == Phase::Checking ? "checking" : "done";
      j["phase"] = phase;
      j["done"] = phase_ == Phase::Done;
      j["frames"] = {{"seen", seen_}, {"usable", usable_}, {"kept", kept_}};
      double fraction = 0;
      std::string message;
      if (phase_ == Phase::Collecting) {
        message = !starts_ && seen_ > 0 && usable_ == 0
                      ? "no frame has both a pupil and its ellipse yet (the pupil step must give oi/pupil/ellipse)"
                      : "collecting frames: " + std::to_string(kept_) + " kept so far";
        fraction = 0.1 * std::min(1.0, static_cast<double>(kept_) / kLeastFrames);
      } else {
        double cover = 1;
        std::string eyes_text;
        for (int e = 0; e < kEyeCount; ++e) {
          const EyeFit& f = eyes_[static_cast<std::size_t>(e)];
          if (!f.on || std::isnan(f.h_min)) continue;
          cover = std::min({cover, (f.h_max - f.h_min) / kCoverageDeg, (f.v_max - f.v_min) / kCoverageDeg});
          char b[160];
          std::snprintf(b, sizeof b, "%s%s %.0f° × %.0f°, moved %.1f px", eyes_text.empty() ? "" : "; ", eye_key(e),
                        f.h_max - f.h_min, f.v_max - f.v_min, moved(e));
          eyes_text += b;
        }
        fraction = phase_ == Phase::Done ? 1.0 : phase_ == Phase::Checking ? 0.95 : 0.1 + 0.8 * std::clamp(cover, 0.0, 1.0);
        char b[120];
        std::snprintf(b, sizeof b, " (the eyes need %.0f° × %.0f° across; settled: within %.1f px over %.0f s)", kCoverageDeg,
                      kCoverageDeg, kSettledPx, kSettleSeconds);
        message = phase_ == Phase::Done       ? "done"
                  : phase_ == Phase::Checking ? "settled: fitting again from other reference moments"
                                              : eyes_text + b;
      }
      j["progress"] = fraction;
      j["message"] = message;
      if (reference_) j["reference_frame"] = reference_frame_;
      Json eyes = Json::object();
      for (int e = 0; e < kEyeCount; ++e) {
        const EyeFit& f = eyes_[static_cast<std::size_t>(e)];
        if (!f.on) continue;
        Json eye = eye_quality(e);
        eye["globe"] = {{"center", {f.globe.cx, f.globe.cy}}, {"mm_per_px", f.globe.f}};
        eye["scores"] = f.scores;
        eyes[eye_key(e)] = std::move(eye);
      }
      // The latest frame, each eye on it as the model so far places it.
      if (shown_.sample && shown_.images) {
        const SampleBlock& s = *shown_.sample;
        Json images = Json::array();
        for (const auto& im : *shown_.images) {
          std::string pixels;
          append_base64(pixels, im.gray.data(), im.gray.size());
          images.push_back({{"camera", im.camera},
                            {"roi", {im.roi.x, im.roi.y, im.roi.width, im.roi.height}},
                            {"width", im.width},
                            {"height", im.height},
                            {"pixels", std::move(pixels)}});
        }
        Json views = Json::array();
        const SampleLayout& layout = s.layout();
        for (int v = 0; v < layout.view_count(); ++v) {
          const ViewInfo& vi = s.info.views[static_cast<std::size_t>(v)];
          views.push_back({{"eye", to_string(layout.view_eye(v))},
                           {"camera", vi.camera},
                           {"tracked", vi.tracked},
                           {"region", {vi.region.x, vi.region.y, vi.region.width, vi.region.height}}});
        }
        for (int e = 0; e < kEyeCount; ++e) {
          const EyeFit& f = eyes_[static_cast<std::size_t>(e)];
          if (!f.on || !eyes.contains(eye_key(e))) continue;
          Eye3D eye;
          if (!eye_at(e, f.globe, s, eye)) continue;
          eyes[eye_key(e)]["eye"] = eye_3d_json(eye);
          double px = kNaN, py = kNaN, gx = 0, gy = 0;
          bool tracked = false;
          Vec3 axis;
          if (pupil_and_glint(s, cal_.center_, cal_.glints_, e, px, py, gx, gy, tracked) && eye_pupil_axis(eye, px, py, axis)) {
            const Quaternion q = eye_orientation(line_of_sight(axis, eye.kappa_h, eye.kappa_v, 0.0, eye.primary_pitch_deg), 0.0, eye.primary_pitch_deg);
            eyes[eye_key(e)]["orientation"] = {q.w, q.x, q.y, q.z};
          }
        }
        j["frame"] = {{"number", s.info.frame_number}, {"images", std::move(images)}, {"views", std::move(views)}};
      }
      j["eyes"] = std::move(eyes);
      return j;
    }

    const EyeModelCalibration& cal_;
    RunControl& core_;
    Models models_;
    SettingsSnapshotPtr settings_;
    std::shared_ptr<const Rig> rig_;
    Pose head_;
    double started_ = 0;
    std::thread worker_;
    std::atomic<bool> stop_{false}, finish_{false}, done_{false}, taken_{false};
    mutable std::mutex progress_mutex_;
    Json progress_;  // under progress_mutex_
    std::mutex pending_mutex_;
    std::vector<Pending> pending_;  // under pending_mutex_
    Phase phase_ = Phase::Collecting;
    bool starts_ = false;
    std::array<EyeFit, kEyeCount> eyes_{};
    std::array<std::vector<IrisFrame>, kEyeCount> frames_;
    std::map<std::uint64_t, std::shared_ptr<const SampleBlock>> samples_;  // the frame sets kept, by frame number
    std::shared_ptr<const SampleBlock> reference_;
    std::uint64_t reference_frame_ = 0;
    Pending shown_;
    std::size_t seen_ = 0, usable_ = 0, kept_ = 0;
  };

  /// The eye a hand places (PLUGINS-SPEC 8.8.1), its shape and kappa as `eye` brings them: the
  /// camera the rig's in the head's frame (`head`), the eye's center on its ray through `at`, as far
  /// as the globe's size (`mm_per_px`, the pixel size at its pupil, the eye looking at the camera)
  /// and the rig's distances (the depth's prior) agree, the size a measurement as good as the iris's
  /// width (`iris_mm`). False, with why, when no eye is placed.
  static bool place_eye(const EyeView& view, const Pose& head, const Point& at, double mm_per_px, double iris_mm,
                        const Priors& pr, Eye3D& eye, std::string& why) {
    Camera camera = view.rig_camera.in(inverse(head));
    if (!camera.lens.known) {
      why = "the rig doesn't give the camera's lens";
      return false;
    }
    eye.camera = camera;
    const double pupil = eye.shape.pupil_distance_mm;
    const Vec3 ray = camera.frame_from_camera.turn(camera.lens.ray(at.x, at.y));
    const Vec3 expected = inverse(head)(view.place);  // where the rig's distances put the eye
    const double by_size = mm_per_px * camera.lens.f / dot(ray, camera.forward()) + pupil;
    if (!(std::abs(ray.x) > 1e-3)) {
      why = "the camera looks across the head: no depth for the eye from it";
      return false;
    }
    const double by_rig = (expected.x - camera.position().x) / ray.x;  // the point on the ray at the rig's depth
    // The eye's depth is the head's, as the fit has it (the rig's tolerance: 0 holds it at the rig's, the default, and the
    // iris's width then moves it not at all); a width above 0 lets the iris's width move it along the ray that far.
    std::vector<PriorParameter> along = {
        {.name = "distance", .value = by_rig, .mean = by_rig, .width = pr.depth / std::max(0.1, std::abs(ray.x)), .step = 1e-3}};
    {
      const double spread = by_size * pr.pop.iris_radius.sd / pr.pop.iris_radius.mean;  // the iris's width, relatively
      (void)fit_with_priors(along, [&](const std::vector<double>& v, std::vector<double>& r) {
        r.assign(1, (v[0] - by_size) / spread);
        return true;
      });
    }
    eye.rest_center = camera.position() + along[0].value * ray;
    return true;
  }

  /// The corners a model fitted now keeps (PLUGINS-SPEC 24.10): the model in effect's, their sphere
  /// outside this eye's cornea (`shape`); else the typical ones.
  static EyeCorners corners_in_effect(const std::shared_ptr<const Model>& current, int e, const EyeShape& shape) {
    if (current && current->values.contains(eye_key(e))) {
      const Json& was = current->values[eye_key(e)];
      EyeShape was_shape;
      if (EyeCorners c; eye_shape_from_json(was, was_shape) && eye_corners_from_json(was.value("lids", Json()), was_shape, c)) {
        c.radius_mm = std::clamp(c.radius_mm, shape.apex_mm(), 3 * shape.apex_mm());
        return c;
      }
    }
    return typical_corners(e, shape);
  }

  /// One eye as the hand placed it (PLUGINS-SPEC 8.8.1) on the frame: its view, and the eye in 3D on
  /// the camera's ray through the globe's center placed, as far as its size and the rig's distances
  /// say (place_eye), with the shape (`shaped`: the hand set one) and kappa set, else the default
  /// eye's. False, with why, when it isn't placed there.
  bool eye_as_placed(const Json& hand, const SampleBlock& frame, const Rig& rig, int e, const Pose& head, const Models& models,
                     const SettingsSnapshot& s, EyeView& view, Eye3D& eye, bool& shaped, std::string& why) const {
    if (!eye_view_of(frame, rig, e, view)) {
      why = "no view of it on the frame";
      return false;
    }
    const Json c = hand.value("center", Json());
    const double mm_per_px = hand.value("mm_per_px", 0.0);
    if (!c.is_array() || c.size() != 2 || !c[0].is_number() || !c[1].is_number() || !(mm_per_px > 0)) {
      why = "the globe's center and size are needed";
      return false;
    }
    const Point at{c[0].get<double>(), c[1].get<double>()};
    eye = Eye3D{};
    const EyePopulation& pop = population_of(s);  // the default eye is the population's
    eye.shape = pop.shape();
    eye.reach_ratio = pop.reach_ratio.mean;
    eye.kappa_h = pop.kappa_h_of(e);
    eye.kappa_v = pop.kappa_v_deg;
    eye.iris_mm = pop.iris_mm();  // the width expected (PLUGINS-SPEC 8.13)
    // How the iris looks, as the placement says (found, a step's, set by hand) or the model in effect has it:
    // the true width is then what shows it through the eye placed.
    eye.iris_px = hand.contains("iris_px") && hand["iris_px"].is_number() ? hand["iris_px"].get<double>() : model_iris_px(models, e);
    // The eye's shape as the hand set it, its size (the pupil's distance) and its cornea; none set,
    // the default eye's.
    shaped = hand.contains("shape");
    if (shaped && (!eye_shape_from_json(hand["shape"], eye.shape) || !EyeShape::pupil_in_range(eye.shape.pupil_distance_mm, pop.radius_mm))) {
      char buf[200];
      std::snprintf(buf, sizeof buf, "no eye has that shape: the pupil's distance %.1f to %.1f mm (the %s eye's), the cornea's center between "
                    "the pupil and the cornea's reach", EyeShape::kMinPupilShare * pop.radius_mm, EyeShape::kMaxPupilShare * pop.radius_mm,
                    pop.name.c_str());
      why = buf;
      return false;
    }
    if (const Json k = hand.value("kappa_deg", Json()); k.is_array() && k.size() == 2) {
      eye.kappa_h = k[0].get<double>();
      eye.kappa_v = k[1].get<double>();
    }
    if (!place_eye(view, head, at, mm_per_px, eye.iris_mm, priors(s), eye, why)) return false;
    if (!keep_iris(eye)) {
      char buf[160];
      std::snprintf(buf, sizeof buf, "no iris on the eye placed looks %.0f px wide: make the globe bigger or smaller, or the iris's circle",
                    eye.iris_px);
      why = buf;
      return false;
    }
    return true;
  }

  /// How a placement by hand shows on its frame before it's applied (calibration.preview, PLUGINS-SPEC
  /// 8.8.1): per eye the eye as Apply would place it (eye_as_placed, the zero; "eye", the eye model's
  /// values for one eye) and its turn, by the frame's pupil or the one given (following the video;
  /// "orientation", w, x, y, z, absent without a pupil), which the interface draws as the step's
  /// overlay does (eye_in_image). Or why it isn't placed.
  Json preview(const TaggedSample& frame, const Models& models, const SettingsSnapshot& s) const {
    Json eyes = Json::object();
    if (!frame.sample) return {{"eyes", eyes}};
    const auto current = models.get(head_model_);
    const Pose head = current ? calibrated_head(current->values) : Pose{};  // where a fit starts (in_head)
    const auto rig = s.rig_ptr();
    const bool zero = frame.placed.value("zero", false);
    for (int e = 0; e < kEyeCount; ++e) {
      if (!frame.placed.contains(eye_key(e))) continue;
      const Json& hand = frame.placed[eye_key(e)];
      Json shown = Json::object();
      EyeView view;
      Eye3D eye;
      bool shaped = false;
      std::string why;
      if (!eye_as_placed(hand, *frame.sample, *rig, e, head, models, s, view, eye, shaped, why)) {
        eyes[eye_key(e)] = {{"why", why}};
        continue;
      }
      double px = kNaN, py = kNaN;
      if (const Json p = hand.value("pupil", Json()); p.is_array() && p.size() == 2 && p[0].is_number() && p[1].is_number()) {
        px = p[0].get<double>();
        py = p[1].get<double>();
      } else {
        double gx = 0, gy = 0;
        bool tracked = false;
        (void)pupil_and_glint(*frame.sample, center_, glints_, e, px, py, gx, gy, tracked);
      }
      if (std::isfinite(px) && std::isfinite(py)) {
        Vec3 axis;
        if (zero && !aim_at_zero(eye, px, py)) {
          shown["why"] = "no camera direction shows this pupil for straight ahead";
        } else if (!eye_pupil_axis(eye, px, py, axis)) {
          shown["why"] = "the pupil is farther from the globe's center than the eye allows: make the globe bigger, or move it";
        } else {
          const Quaternion q = eye_orientation(line_of_sight(axis, eye.kappa_h, eye.kappa_v, 0.0, eye.primary_pitch_deg), 0.0, eye.primary_pitch_deg);
          shown["orientation"] = {q.w, q.x, q.y, q.z};
        }
      }
      shown["eye"] = eye_3d_json(eye);
      eyes[eye_key(e)] = shown;
    }
    return {{"eyes", eyes}};
  }

  /// Calibrate by hand (PLUGINS-SPEC 8.8.1): the eye model as placed on the frame held. The globe's
  /// center as placed is on the camera's ray through it, as far as the globe's size in the image
  /// says (the pixel size at the pupil, the eye looking at the camera).
  /// From eye movements (`by_iris`, PLUGINS-SPEC 8.8.4) the same, the placement the iris's.
  FitResult fit_by_hand(const std::vector<TaggedSample>& samples, const Models& models, const SettingsSnapshot& s,
                        const Pose& head, bool by_iris = false) {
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
    m.source = by_iris ? "by the iris" : "by hand";
    m.by = name_ + (by_iris ? ": From eye movements" : ": Calibrate by hand");
    m.values = {{"drift", Json::array()}};
    m.quality = {{"by_hand", !by_iris}, {"zero", zero}};
    if (by_iris) m.quality["by_iris"] = placed.value("quality", Json::object());
    const auto rig = s.rig_ptr();
    std::string summary;
    auto note = [&](const std::string& text) { summary += std::string(summary.empty() ? "" : "; ") + text; };
    int done = 0;
    std::array<std::optional<Vec3>, kEyeCount> found_eyes;  // where each globe is in the head, when found
    for (int e = 0; e < kEyeCount; ++e) {
      if (!placed.contains(eye_key(e))) continue;
      const Json& hand = placed[eye_key(e)];
      const std::string eye = eye_key(e);
      EyeView view;
      Eye3D placed_eye;
      bool shaped = false;
      if (std::string why; !eye_as_placed(hand, *frame.sample, *rig, e, head, models, s, view, placed_eye, shaped, why)) {
        note(eye + ": " + why);
        continue;
      }
      Json what = Json::array({"center", "scale", "kappa"});
      if (shaped) what.insert(what.begin() + 2, "shape");
      double x = 0, y = 0, gx = 0, gy = 0;
      bool tracked = false;
      const bool pupil_seen = pupil_and_glint(*frame.sample, center_, glints_, e, x, y, gx, gy, tracked);
      Vec3 axis;
      if (pupil_seen && !eye_pupil_axis(placed_eye, x, y, axis)) {
        note(eye + ": the pupil is farther from the globe's center than the eye allows: make the globe bigger, or move it");
        continue;
      }
      char buf[160];
      if (zero) {
        if (!pupil_seen) {
          note(eye + ": no pupil on the frame, so no zero from it");
          continue;
        }
        if (!aim_at_zero(placed_eye, x, y)) {
          note(eye + ": no camera direction shows this pupil for straight ahead");
          continue;
        }
        what.push_back("zero");
        double d = 0;
        EyeCamera seen;
        (void)camera_from_globe(placed_eye.camera, placed_eye.rest_center, !placed_eye.camera.lens.mirrored, seen, d);
        std::snprintf(buf, sizeof buf, "%s: zero on its frame, the camera %.1f° azimuth, %.1f° elevation from the eye",
                      eye.c_str(), seen.azimuth, seen.elevation);
        note(buf);
      } else if (pupil_seen) {
        const Target t = fick_of(line_of_sight(axis, placed_eye.kappa_h, placed_eye.kappa_v, 0.0, placed_eye.primary_pitch_deg));
        std::snprintf(buf, sizeof buf, "%s looking %.1f° %s, %.1f° %s on its frame", eye.c_str(), std::abs(t.h),
                      t.h >= 0 ? "right" : "left", std::abs(t.v), t.v >= 0 ? "up" : "down");
        note(buf);
      }
      // The eye's corners (PLUGINS-SPEC 24.10): where the hand put them, each one's direction from the
      // eye's center on the lids' sphere (from the cornea's apex, or bigger when a corner shows beyond
      // its outline), through the camera's lens as the lids are drawn back; none put, the model in
      // effect's, else the typical ones.
      EyeCorners corners = corners_in_effect(models.get(eye_model_), e, placed_eye.shape);
      if (const Json k = hand.value("corners", Json()); k.is_object()) {
        auto point = [&](const char* name, double& px, double& py) {
          const Json c2 = k.value(name, Json());
          if (!c2.is_array() || c2.size() != 2 || !c2[0].is_number() || !c2[1].is_number()) return false;
          px = c2[0].get<double>();
          py = c2[1].get<double>();
          return std::isfinite(px) && std::isfinite(py);
        };
        double ix = 0, iy = 0, ox = 0, oy = 0;
        Vec3 pi, po;
        const double rho = point("inner", ix, iy) && point("outer", ox, oy)
                               ? std::max(placed_eye.shape.apex_mm(),
                                          std::max(eye_ray_distance(placed_eye, ix, iy), eye_ray_distance(placed_eye, ox, oy)) / 0.98)
                               : kNaN;
        if (std::isfinite(rho) && eye_sphere_point(placed_eye, ix, iy, rho, pi) && eye_sphere_point(placed_eye, ox, oy, rho, po)) {
          const Target ti = fick_of(pi / rho), to = fick_of(po / rho);
          corners = {.radius_mm = rho, .inner_h = ti.h, .inner_v = ti.v, .outer_h = to.h, .outer_v = to.v, .placed = true};
          what.push_back("corners");
        } else {
          note(eye + ": the corners need both, inner and outer");
        }
      }
      m.values[eye] = eye_values(placed_eye, lights_for(*rig, view, head, placed_eye.camera), Point{0.0, 0.0}, false,
                                 Json::array(), Json::object(), corners);
      // With a signal (PLUGINS-SPEC 8.8.2): its part from the frame, gazing where the pupil says.
      if (signal_) {
        double ortho_mm = 0;
        const EyeGeometry ortho = orthographic_view(placed_eye, ortho_mm);
        std::vector<double> values;
        Vec3 now_axis;
        if (pupil_seen && eye_pupil_axis(placed_eye, x, y, now_axis) && signal_->read(*frame.sample, e, values)) {
          const Target t = fick_of(line_of_sight(now_axis, placed_eye.kappa_h, placed_eye.kappa_v, 0.0, placed_eye.primary_pitch_deg));
          (void)fit_signal("by_hand", {SignalObservation{t.h, t.v, values}}, ortho, ortho_mm, population_of(s), nullptr, m.values[eye], summary,
                           e);
        } else {
          note(eye + ": no gaze signal on the frame, so no gaze from it");
        }
      }
      found_eyes[static_cast<std::size_t>(e)] = head(placed_eye.rest_center);
      m.values[eye]["placed"] = what;
      if (by_iris) m.values[eye]["placed_by"] = "iris";
      ++done;
    }
    if (done == 0) {
      result.message = summary.empty() ? "nothing was placed" : summary;
      return result;
    }
    result.models.push_back(std::move(m));  // the eye model first, then the head model
    add_head_model(result, result.models.back(), found_eyes, summary, models.get(head_model_) != nullptr);
    result.ok = true;
    result.message = (by_iris ? "placed by the iris: " + placed.value("summary", std::string()) : std::string("placed by hand")) +
                     (summary.empty() ? std::string() : "; " + summary);
    return result;
  }
};


}  // namespace

double model_iris_mm(const Model& m, int eye) {
  const char* key = eye_key(eye);
  for (const Json* at : {&m.values, m.values.is_object() && m.values.contains("groups") ? &m.values["groups"] : nullptr}) {
    if (!at || !at->is_object() || !at->contains(key)) continue;
    const Json& e = (*at)[key];
    if (e.is_object() && e.contains("iris_mm") && e["iris_mm"].is_number()) return e["iris_mm"].get<double>();
  }
  return kNaN;
}

double iris_width(const Models& models, int eye) {
  if (models.store_ != nullptr) {
    if (const auto m = models.store_->get("oi/model/eye")) {
      if (const double mm = model_iris_mm(*m, eye); mm > 0) return mm;
    }
  }
  return kTypicalIrisMm;
}

double iris_radius_px(const SampleBlock& sample, const SettingsSnapshot& s, const Models& models, const Model* eye_model,
                      const Rig& rig, int eye, int camera) {
  double mm_per_px = kNaN;
  EyeView first;
  if (eye_view_of(sample, rig, eye, first) && first.camera == camera) {
    if (ModelEye m; eye_model != nullptr && eye_model->values.contains(eye_key(eye)) &&
                    model_eye(eye_model->values[eye_key(eye)], m)) {
      if (std::isfinite(m.eye.iris_px)) return 0.5 * m.eye.iris_px;  // how the iris looks, as measured or set
      mm_per_px = m.mm_per_px;
    }
  }
  const double iris_mm = iris_width(models, eye);
  if (!(iris_mm > 0)) return kNaN;
  if (!(mm_per_px > 0)) mm_per_px = eye_view_in(rig, eye, camera).mm_per_px;  // the camera's, where eyes usually are
  return mm_per_px > 0 ? 0.5 * iris_mm / mm_per_px : kNaN;
}

Camera rig_camera(const CameraRig& rig) {
  Camera c;
  c.frame_from_camera = rig_from_camera(rig);
  c.lens.mirrored = rig.mirror;  // through a mirror, the image flipped left to right
  if (!(rig.focal_px > 0)) return c;
  c.lens.f = rig.focal_px;
  if (rig.sensor_width > 0 && rig.sensor_height > 0) {
    c.lens.cx = (rig.sensor_width - 1) / 2.0 + rig.principal_x;
    c.lens.cy = (rig.sensor_height - 1) / 2.0 + rig.principal_y;
    c.lens.known = true;
  }
  return c;
}

SlipGeometry slip_geometry(const EyeView& view, const std::vector<RigLight>& lights, const EyeShape& shape) {
  SlipGeometry g;
  const double p = shape.pupil_distance_mm, c = shape.cornea_offset_mm, r = shape.cornea_radius_mm;
  // The cornea's center, the eye looking straight ahead where it usually is; the camera, and the
  // nearest light (none: a light at the camera).
  const Vec3 cornea = view.place + Vec3{.x = c, .y = 0.0, .z = 0.0};
  const Vec3 lens = view.rig_camera.position();
  const double camera = norm(lens - cornea);
  double light = camera;
  Vec3 nearest = lens;
  for (const auto& l : lights) {
    const Vec3 at{.x = l.x, .y = l.y, .z = l.z};
    if (const double dl = norm(at - cornea); dl < light) {
      light = dl;
      nearest = at;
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
  if (!view.rig_camera.lens.known) return g;
  g.ax = view.rig_camera.lens.cx;
  g.ay = view.rig_camera.lens.cy;
  // Through the rig's pinhole: the eye moved 1 mm left, then 1 mm up (finite differences over half
  // a mm each way).
  std::array<EyeImagePoints, 4> at{};
  constexpr double kStep = 0.5;  // mm
  const Vec3 o = view.place;
  const std::array<Vec3, 4> places = {Vec3{o.x, o.y - kStep, o.z}, Vec3{o.x, o.y + kStep, o.z}, Vec3{o.x, o.y, o.z - kStep},
                                      Vec3{o.x, o.y, o.z + kStep}};
  for (std::size_t i = 0; i < 4; ++i) {
    if (!eye_image_points(view.rig_camera, shape, nearest, places[i], at[i])) return g;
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

bool eye_center_from_image(const Camera& camera, double x, double y, double forward_x, Vec3& center) {
  if (!camera.lens.known) return false;
  const Vec3 d = camera.frame_from_camera.turn(camera.lens.ray(x, y));
  if (std::abs(d.x) < 1e-6) return false;  // a camera looking along the plane: no crossing
  const Vec3 from = camera.position();
  const double t = (forward_x - from.x) / d.x;
  if (!(t > 0)) return false;
  center = {.x = forward_x, .y = from.y + t * d.y, .z = from.z + t * d.z};
  return true;
}

void camera_seen_from(const Camera& camera, const Vec3& center, double& azimuth, double& elevation, double& distance) {
  const Vec3 rel = camera.position() - center;
  distance = norm(rel);
  if (!(distance > 0)) return;
  elevation = std::asin(std::clamp(rel.z / distance, -1.0, 1.0)) / kRadPerDeg;
  azimuth = std::atan2(-rel.y, rel.x) / kRadPerDeg;  // to the subject's right is -y
}

EyeView eye_view(const CameraRig& rig, int eye) {
  return eye_view(rig, usual_eye_places()[eye == 0 ? 0 : 1]);  // the head model before a calibration (8.14)
}

EyeView eye_view(const CameraRig& rig, const Vec3& place) {
  EyeView v;
  v.place = place;
  v.rig_camera = rig_camera(rig);
  // The camera seen from this eye (PLUGINS-SPEC 8.14): its direction, distance and image's turn from
  // where the eye usually is, all worked out from the camera's pose, never typed.
  v.camera_place.direct_view = !rig.mirror;
  double d = 0.0;
  if (camera_from_globe(v.rig_camera, v.place, !rig.mirror, v.camera_place, d)) v.distance = d;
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

namespace {
/// A turn of `deg` about the head's forward axis (x), right-hand: right ear down +.
Quaternion about_forward(double deg) { return quaternion_about({.x = 1.0, .y = 0.0, .z = 0.0}, deg * kRadPerDeg); }
}  // namespace

Pose calibrated_head(const Json& values) {
  Pose h;
  if (!values.is_object() || !values.contains("head") || !values["head"].is_object()) return h;
  const Json& head = values["head"];
  h.translation = {.x = head.value("forward_mm", 0.0), .y = head.value("left_mm", 0.0), .z = head.value("up_mm", 0.0)};
  h.rotation = about_forward(head.value("roll_deg", 0.0));
  return h;
}

std::array<Vec3, kEyeCount> eyes_with_head_pose(const std::array<Vec3, kEyeCount>& places, const Pose& found,
                                                const Pose& head, const std::array<bool, kEyeCount>& on_world) {
  // On the head as found, then where the head is now.
  const Pose now_from_found = head * inverse(found);
  std::array<Vec3, kEyeCount> out = places;
  for (std::size_t e = 0; e < out.size(); ++e) {
    if (on_world[e]) out[e] = now_from_found(places[e]);
  }
  return out;
}

Pose head_slipped(const Pose& at, double left_mm, double up_mm, double roll_deg) {
  return {.rotation = quaternion_product(about_forward(roll_deg), at.rotation),
          .translation = at.translation + Vec3{.x = 0.0, .y = left_mm, .z = up_mm}};
}

Pose cameras_slipped(const Pose& found, double left_mm, double up_mm, double roll_deg) {
  // What's on the head, from the head as found to the head as it is: after⁻¹ × found.
  return inverse(head_slipped(found, left_mm, up_mm, roll_deg)) * found;
}

bool globe_setup(const SampleBlock& sample, const Rig& rig, const Model* model, const Model* head_model, int eye,
                 int camera, GlobeSetup& out, const Eye3D* default_eye) {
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
  out.eye = m.eye;  // without a calibration, the default eye's shape: placed below
  if (!out.calibrated && default_eye != nullptr) out.eye = *default_eye;
  const EyeGeometry& g = m.geometry;
  // The pixel size the calibration measured is its camera's.
  if (out.model_camera) out.model_mm_per_px = m.mm_per_px;
  Vec3 place = view.place;  // the default eye model: where a typical head's eye is
  if (out.calibrated) {
    if (head_model == nullptr || !model_eye_place(head_model->values, eye, place) || !view.rig_camera.lens.known) {
      // Calibrated without the camera's pose (the rig not giving the camera): where it shows in its
      // own camera, through the model's own lens, nowhere else.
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
  if (!view.rig_camera.lens.known) return false;
  out.in_head = inverse(out.found)(place);
  out.camera = view.rig_camera;
  if (!out.calibrated) {
    // The default eye: typical, where a typical head's eye is, seen by the rig's camera.
    out.eye.rest_center = out.in_head;
    if (default_eye == nullptr) out.eye.kappa_h = typical_kappa_h_deg(eye);
    out.eye.camera = view.rig_camera.in(inverse(out.found));
  }
  for (const RigLight& l : out.rig.lights) out.lights.push_back({.x = l.x, .y = l.y, .z = l.z});
  out.lights_head_fixed = out.rig.lights_head_fixed;
  out.known = true;
  out.in_3d = true;
  return true;
}

bool globe_now(const GlobeSetup& setup, const Pose* head, const Pose& slip, GlobeInView& out) {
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
  const Pose head_from_rig = inverse(head ? *head : setup.found), found_head_from_rig = inverse(setup.found);
  const Camera found = setup.camera.in(found_head_from_rig);
  const Camera camera = setup.rig.head_fixed ? found.in(slip) : setup.camera.in(head_from_rig);
  // How the camera has moved in the head's frame since: now × found⁻¹.
  out.camera_moved = camera.frame_from_camera * inverse(found.frame_from_camera);
  out.camera_in_head = camera;
  double x = 0.0, y = 0.0;
  if (!camera.project(out.in_head, x, y)) return false;
  out.image = {x, y};
  // The camera seen from the globe (camera_from_globe, as the fits see it).
  double d = 0.0;
  if (!camera_from_globe(camera, out.in_head, !setup.rig.mirror, out.camera, d)) return false;
  out.camera_distance_mm = d;
  // At the pupil, the eye looking at the camera: the calibration's, measured on the iris, as far as
  // the camera has come nearer or gone since (a pinhole's scale goes with the depth); the rig's
  // elsewhere.
  const double pupil = setup.eye.shape.pupil_distance_mm;
  const double at_found = norm(found.position() - out.in_head);
  if (setup.model_mm_per_px > 0 && at_found > pupil && d > pupil) {
    out.mm_per_px = setup.model_mm_per_px * (d - pupil) / (at_found - pupil);
  } else {
    out.mm_per_px = setup.rig.mm_per_px(d - pupil);
  }
  // The lights, from the globe: on the head, as the calibration found the head (slipped with cameras
  // on the head); on the world, through the head's pose now.
  for (const Vec3& p : setup.lights) {
    Vec3 h = setup.lights_head_fixed ? found_head_from_rig(p) : head_from_rig(p);
    if (setup.lights_head_fixed && setup.rig.head_fixed) h = slip(h);
    out.lights.push_back(h - out.in_head);
  }
  // The pupil-to-glint vector here, with the nearest light, the eye looking at the camera (where the
  // model's center is: what the camera's turn, above, doesn't move).
  const Vec3* nearest = nullptr;
  for (const Vec3& l : out.lights) {
    if (!nearest || dot(l, l) < dot(*nearest, *nearest)) nearest = &l;
  }
  EyeImagePoints points;
  const Vec3 toward = fick_direction(out.camera.azimuth, out.camera.elevation);
  if (nearest && eye_image_points(camera, setup.eye.shape, out.in_head + *nearest, out.in_head, points, toward)) {
    out.vector_zero = {points.px - points.gx, points.py - points.gy};
  }
  out.known = true;
  out.in_3d = true;
  return true;
}

bool globe_in_view(const SampleBlock& sample, const Rig& rig, const Model* model, const Model* head_model, int eye,
                   const Pose* head, const Pose& slip, GlobeInView& out) {
  GlobeSetup setup;
  EyeView first;
  if (!eye_view_of(sample, rig, eye, first) || !globe_setup(sample, rig, model, head_model, eye, first.camera, setup)) {
    out = GlobeInView{};
    return false;
  }
  return globe_now(setup, head, slip, out);
}

void GlobeInputs::declare(Declarations& d, std::string eye_model_note) {
  d.reads_rig("The eye's camera and the lights, where the globe shows in it (PLUGINS-SPEC 8.14).");
  eye_model = d.can_use<out::ModelEye>(std::move(eye_model_note));
  head_model = d.can_use<out::ModelHead>("Where the eye is in the head, and where the head was (PLUGINS-SPEC 8.14).");
  position = d.can_use<out::HeadPosition>("The head this frame (head.fixed, head.sensor): where the globe is now.");
  orientation = d.can_use<out::HeadOrientation>("The head's orientation this frame.");
  slip = d.can_use<out::HeadSlip>("The slip predicted for this frame (head.slip): the head moved against its cameras "
                                  "since the calibration.");
}

const GlobeInView& GlobeOf::operator()(const ViewContext& v, const GlobeInputs& in) {
  // The default eye before a calibration is the subject's kind of eye's typical one (PLUGINS-SPEC 8.5.4): set up again when that changes.
  const std::string key = subject_population_key(v.settings);
  if (!key.empty() && key != population_key_) {
    population_key_ = key;
    default_eye_ = population_of(v.settings).typical_eye(index(v.eye()));
    has_default_eye_ = true;
    camera_ = -2;  // the globe is set up again
  }
  return (*this)(v.sample, v.settings.rig_ptr(), v.models.get(in.eye_model), v.models.get(in.head_model),
                 index(v.eye()), v.info.camera, in);
}

HeadNow head_now(const SampleBlock& sample) {
  HeadNow now;
  const auto p = read_output_of_view(sample, out::HeadPosition::kId, -1);
  const auto o = read_output_of_view(sample, out::HeadOrientation::kId, -1);
  if (p && o) {
    now.head = true;
    now.pose = {.rotation = reinterpret_cast<const out::HeadOrientation*>(o->data)->quaternion,
                .translation = reinterpret_cast<const out::HeadPosition*>(p->data)->position};
  }
  if (const auto s = read_output_of_view(sample, out::HeadSlip::kId, -1)) {
    const auto* v = reinterpret_cast<const out::HeadSlip*>(s->data);
    now = {.head = now.head, .pose = now.pose, .slip = true, .left = v->left, .up = v->up, .roll = v->roll};
  }
  return now;
}

const GlobeInView& GlobeOf::operator()(const SampleBlock& sample, std::shared_ptr<const Rig> rig,
                                       std::shared_ptr<const Model> model, std::shared_ptr<const Model> head_model,
                                       int eye, int camera, const GlobeInputs& in) {
  HeadNow now;
  const auto p = sample.get(in.position, 0);
  const auto o = sample.get(in.orientation, 0);
  if (p.good() && o.good()) {
    now.head = true;
    now.pose = {.rotation = o->quaternion, .translation = p->position};
  }
  if (const auto s = sample.get(in.slip, 0); s.good()) {
    now.slip = true;
    now.left = s->left;
    now.up = s->up;
    now.roll = s->roll;
  }
  return (*this)(sample, std::move(rig), std::move(model), std::move(head_model), eye, camera, now);
}

const GlobeInView& GlobeOf::operator()(const SampleBlock& sample, std::shared_ptr<const Rig> rig,
                                       std::shared_ptr<const Model> model, std::shared_ptr<const Model> head_model,
                                       int eye, int camera, const HeadNow& now) {
  if (rig != rig_ || model != model_ || head_model != head_model_ || camera != camera_) {
    rig_ = std::move(rig);
    model_ = std::move(model);
    head_model_ = std::move(head_model);
    camera_ = camera;
    if (!globe_setup(sample, *rig_, model_.get(), head_model_.get(), eye, camera_, setup_, has_default_eye_ ? &default_eye_ : nullptr)) setup_ = {};
    if (!globe_now(setup_, nullptr, Pose{}, found_)) found_.known = false;
  }
  // The head this frame (none: where the calibration found it), moved by the slip for cameras on the
  // world; the slip the other way for cameras on the head.
  Pose head;
  const Pose* given = nullptr;
  if (now.head) {
    head = now.pose;
    given = &head;
  }
  Pose cameras;
  if (now.slip) {
    head = head_slipped(given ? head : setup_.found, now.left, now.up, now.roll);
    given = &head;
    cameras = cameras_slipped(setup_.found, now.left, now.up, now.roll);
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

bool EyeModelOnImage::operator()(const SampleBlock& sample, int view, const Quaternion& orientation,
                                 std::shared_ptr<const Rig> rig, std::shared_ptr<const Model> eye_model,
                                 std::shared_ptr<const Model> head_model, bool follow, EyeInImage& out) {
  int e = -1;
  for (int k = 0; k < kEyeCount; ++k) {
    if (sample.layout().view_of(static_cast<Eye>(k)) == view) e = k;
  }
  if (e < 0 || !eye_model || view >= static_cast<int>(sample.info.views.size())) return false;
  if (eye_model != decoded_ || e != eye_) {
    decoded_ = eye_model;
    eye_ = e;
    valid_ = eye_model->values.contains(eye_key(e)) && eye_3d_from_model(eye_model->values[eye_key(e)], eye3d_);
  }
  if (!valid_) return false;
  Eye3D now = eye3d_;
  if (follow && rig) {
    // As the step's place_eyes: the camera moved as far as the head and the slip have moved it.
    const GlobeInView& where = globe_(sample, std::move(rig), eye_model, std::move(head_model), e,
                                      sample.info.views[static_cast<std::size_t>(view)].camera, head_now(sample));
    if (where.known && where.in_3d) now.camera = eye3d_.camera.in(where.camera_moved);
  }
  return eye_in_image(now, orientation, out);
}

double IrisRadiusOf::operator()(const ViewContext& v, const ModelIn& eye_model) {
  auto model = v.models.get(eye_model);
  auto rig = v.settings.rig_ptr();
  if (&v.settings != settings_ || model != model_ || rig != rig_ || v.info.camera != camera_) {
    settings_ = &v.settings;
    model_ = std::move(model);
    rig_ = std::move(rig);
    camera_ = v.info.camera;
    px_ = iris_radius_px(v.sample, v.settings, v.models, model_.get(), *rig_, index(v.eye()), camera_);
  }
  return px_;
}

bool GlobeOf::eye_now(Eye3D& out) const {
  if (!globe_.known) return false;
  out = setup_.eye;
  if (globe_.calibrated && setup_.model_camera) {
    // The model's own camera, moved as the head and the slip have moved it since (as calibrated when
    // nothing places the camera).
    if (globe_.in_3d) out.camera = setup_.eye.camera.in(globe_.camera_moved);
    return true;
  }
  // Another camera of the same eye, or the default eye: the camera where it is now, its lens the rig's.
  if (!globe_.in_3d || !globe_.camera_in_head.lens.known) return false;
  out.camera = globe_.camera_in_head;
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

EyeCamera eye_camera_of_axes(const EyeCameraAxes& a, bool direct) {
  return camera_seen_along({a.toward.x, a.toward.y, a.toward.z}, {a.right.x, a.right.y, a.right.z}, direct);
}

EyeCamera camera_turned(const EyeCamera& model, const EyeCamera& from, const EyeCamera& to) {
  const EyeCameraAxes f = eye_camera_axes(from), t = eye_camera_axes(to), m = eye_camera_axes(model);
  return camera_seen_along(turned_as(f, t, m.toward), turned_as(f, t, m.right), model.direct_view);
}

CameraRig camera_seen_as(CameraRig rig, const Vec3& eye, double distance, const EyeCamera& seen) {
  const EyeCameraAxes a = eye_camera_axes(seen);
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
  if (!eye_3d_from_model(eye_values, out.eye)) return false;
  out.geometry = orthographic_view(out.eye, out.mm_per_px);
  out.glints = eye_values.value("input", "pupil") == "pupil-glint";
  return out.mm_per_px > 0;
}

bool eye_3d_from_model(const nlohmann::json& v, Eye3D& eye) {
  if (!v.is_object() || !(v.value("iris_mm", 0.0) > 0) || !eye_shape_from_json(v, eye.shape)) return false;
  eye.iris_mm = v["iris_mm"].get<double>();
  eye.iris_px = v.contains("iris_px") && v["iris_px"].is_number() ? v["iris_px"].get<double>() : kNaN;
  auto vec = [](const Json& a, Vec3& out) {
    if (!a.is_array() || a.size() != 3) return false;
    for (const auto& x : a) {
      if (!x.is_number()) return false;
    }
    out = {.x = a[0].get<double>(), .y = a[1].get<double>(), .z = a[2].get<double>()};
    return true;
  };
  const Json& c = v.value("camera", Json::object());
  const Json& q = c.value("rotation", Json());
  const Json& k = v.value("kappa_deg", Json::object());
  const Json& center = c.value("center_px", Json());
  Vec3 at;
  if (!vec(v.value("center_mm", Json()), eye.rest_center) || !vec(c.value("position_mm", Json()), at) || !q.is_array() ||
      q.size() != 4 || !center.is_array() || center.size() != 2 || !(c.value("focal_px", 0.0) > 0) ||
      !k.contains("h") || !k.contains("v") || !(v.value("reach_ratio", 0.0) > 0) || !v.contains("primary_pitch_deg")) {
    return false;
  }
  eye.reach_ratio = v["reach_ratio"].get<double>();
  eye.primary_pitch_deg = v["primary_pitch_deg"].get<double>();
  eye.kappa_h = k["h"].get<double>();
  eye.kappa_v = k["v"].get<double>();
  eye.pupil_size = {};
  if (v.contains("pupil_size")) {  // fitted from a calibration that varied the pupil's size: all of it, or the model is not read
    const Json& t = v["pupil_size"];
    auto number = [](const Json& a) { return a.is_number(); };
    if (!t.is_object() || !(t.value("reference_mm", 0.0) > 0) || !t.contains("shift") || !t["shift"].is_array() ||
        t["shift"].size() != 2 || !number(t["shift"][0]) || !number(t["shift"][1]) || !t.contains("slope") || !t["slope"].is_array() ||
        t["slope"].size() != 2) {
      return false;
    }
    for (int r = 0; r < 2; ++r) {
      const Json& row = t["slope"][static_cast<std::size_t>(r)];
      if (!row.is_array() || row.size() != 2 || !number(row[0]) || !number(row[1])) return false;
      eye.pupil_size.slope[static_cast<std::size_t>(r)] = {row[0].get<double>(), row[1].get<double>()};
    }
    eye.pupil_size.reference_mm = t["reference_mm"].get<double>();
    eye.pupil_size.shift = {t["shift"][0].get<double>(), t["shift"][1].get<double>()};
  }
  eye.camera.frame_from_camera = {
      .rotation = {.w = q[0].get<double>(), .x = q[1].get<double>(), .y = q[2].get<double>(), .z = q[3].get<double>()},
      .translation = at};
  eye.camera.lens = {.known = true, .mirrored = c.value("mirrored", false), .f = c["focal_px"].get<double>(),
                     .cx = center[0].get<double>(), .cy = center[1].get<double>()};
  return true;
}

EyeGeometry orthographic_view(const Eye3D& eye, double& mm_per_px) {
  EyeGeometry g;
  double distance = 0;
  (void)camera_from_globe(eye.camera, eye.rest_center, !eye.camera.lens.mirrored, g.camera, distance);
  // The pixel size at the pupil, the eye looking at the camera: its depth over the focal length.
  const Vec3 facing = unit(eye.camera.position() - eye.rest_center);
  const Vec3 pupil = eye_on_axis(eye, facing, eye.shape.pupil_distance_mm);
  mm_per_px = dot(pupil - eye.camera.position(), eye.camera.forward()) / eye.camera.lens.f;
  (void)eye.camera.project(eye_center_at(eye, facing), g.center_x, g.center_y);
  g.gain = eye.shape.pupil_distance_mm / mm_per_px;
  g.kappa_h = eye.kappa_h;
  g.kappa_v = eye.kappa_v;
  return g;
}

bool center_for(const Point& target, const Point& start, const std::function<bool(const Point& center, Point& at)>& seen,
                Point& center) {
  if (!std::isfinite(target.x) || !std::isfinite(target.y)) return false;
  auto off = [&](const Point& c, Point& r) {
    Point at;
    if (!seen(c, at)) return false;
    r = {at.x - target.x, at.y - target.y};
    return true;
  };
  constexpr double kStep = 0.25;  // px, for the derivatives
  Point c = start, r;
  if (!off(c, r)) return false;
  for (int iteration = 0; iteration < 30; ++iteration) {
    if (std::hypot(r.x, r.y) < 1e-3) {
      center = c;
      return true;
    }
    Point rx, ry;
    if (!off({c.x + kStep, c.y}, rx) || !off({c.x, c.y + kStep}, ry)) return false;
    const double a = (rx.x - r.x) / kStep, b = (ry.x - r.x) / kStep, cc = (rx.y - r.y) / kStep, d = (ry.y - r.y) / kStep;
    const double det = a * d - b * cc;
    if (!(std::abs(det) > 1e-12)) return false;
    const Point step{-(d * r.x - b * r.y) / det, -(-cc * r.x + a * r.y) / det};
    // Halved until it brings what's seen nearer.
    bool better = false;
    for (double f = 1.0; f > 1e-3 && !better; f /= 2) {
      const Point next{c.x + f * step.x, c.y + f * step.y};
      if (Point rn; off(next, rn) && std::hypot(rn.x, rn.y) < std::hypot(r.x, r.y)) {
        c = next;
        r = rn;
        better = true;
      }
    }
    if (!better) break;
  }
  center = c;
  return std::hypot(r.x, r.y) < 0.05;
}

bool globe_from_glint(const Point& glint, const Point& pupil, const Vec3* light,
                      const std::function<bool(const Point& center, Eye3D& eye)>& place, Point& center) {
  if (!std::isfinite(pupil.x) || !std::isfinite(pupil.y)) return false;
  // From the globe right behind the pupil (the eye facing the camera), to where its glint shows.
  return center_for(glint, pupil, [&](const Point& c, Point& at) {
    Eye3D eye;
    Vec3 axis;
    if (!place(c, eye) || !eye_pupil_axis(eye, pupil.x, pupil.y, axis)) return false;
    return eye_glint(eye, axis, light ? eye.rest_center + *light : eye.camera.position(), at.x, at.y);
  }, center);
}

EyeOutline eye_outline(const EyeShape& shape, double iris_mm) {
  EyeOutline o;
  const double r = shape.cornea_radius_mm;
  o.limbus_radius_mm = std::clamp(iris_mm, 1.0, 2 * r - 0.1) / 2;
  o.limbus_depth_mm = shape.cornea_offset_mm + std::sqrt(r * r - o.limbus_radius_mm * o.limbus_radius_mm);
  o.globe_radius_mm = std::hypot(o.limbus_depth_mm, o.limbus_radius_mm);
  return o;
}

/// The ellipse qa x² + 2 qb xy + qc y² + 2 qd x + 2 qe y + qg = 0, when the conic is one (false for a
/// hyperbola, a parabola, or none): full axes, the angle from +x toward +y in degrees.
static bool ellipse_of_conic(double qa, double qb, double qc, double qd, double qe, double qg, Ellipse& out) {
  if (qa < 0) qa = -qa, qb = -qb, qc = -qc, qd = -qd, qe = -qe, qg = -qg;  // its quadratic part positive
  const double det = qa * qc - qb * qb;
  if (!(det > 0)) return false;  // not an ellipse
  const double x0 = (qb * qe - qc * qd) / det, y0 = (qb * qd - qa * qe) / det;
  const double at_center = qg + qd * x0 + qe * y0;
  if (!(at_center < 0)) return false;
  // The quadratic part's eigenvalues: the half-axes are √(−at_center / λ), the major along the
  // smaller's direction, a right angle from the larger's (½ atan2(2 qb, qa − qc)).
  const double mean = 0.5 * (qa + qc), spread = std::hypot(0.5 * (qa - qc), qb);
  out.center = {x0, y0};
  out.major = 2.0 * std::sqrt(-at_center / (mean - spread));
  out.minor = 2.0 * std::sqrt(-at_center / (mean + spread));
  double angle = 0.5 * std::atan2(2.0 * qb, qa - qc) * kDegPerRad + 90.0;
  if (angle >= 90.0) angle -= 180.0;
  out.angle = spread > 1e-9 * mean ? angle : 0.0;  // a circle: any angle, so 0
  return true;
}

bool circle_in_image(const Camera& camera, const Vec3& center, const Vec3& normal, double radius, Ellipse& out) {
  const Intrinsics& lens = camera.lens;
  if (!lens.known || !(lens.f > 0) || !(radius > 0)) return false;
  const Pose to_camera = inverse(camera.frame_from_camera);
  const Vec3 c = to_camera(center), n = unit(to_camera.turn(normal));
  // Wholly in front of the camera: its point nearest the camera's plane.
  if (!(c.z - radius * std::sqrt(std::max(0.0, 1.0 - n.z * n.z)) > 1e-9)) return false;
  // The cone from the pinhole through the circle: the direction q meets the circle's plane at s q,
  // s = n·c / n·q, on the circle when |s q − c|² = r²; times (n·q)², qᵀ M q = 0 with
  // M = (n·c)² I − (n·c)(n cᵀ + c nᵀ) + (|c|² − r²) n nᵀ.
  const double nc = dot(n, c);
  if (!(std::abs(nc) > 1e-9 * norm(c))) return false;  // its plane through the pinhole: seen as a line
  const double cc = dot(c, c) - radius * radius;
  const double nv[3] = {n.x, n.y, n.z}, cv[3] = {c.x, c.y, c.z};
  double m[3][3];
  for (int i = 0; i < 3; ++i) {
    for (int j = 0; j < 3; ++j) m[i][j] = (i == j ? nc * nc : 0.0) - nc * (nv[i] * cv[j] + cv[i] * nv[j]) + cc * nv[i] * nv[j];
  }
  // In px: q = A (x, y, 1), A's rows (1/fx, 0, −cx/fx), (0, 1/f, −cy/f), (0, 0, 1), fx = −f through a
  // mirror (Intrinsics::project); the conic is Aᵀ M A.
  const double fx = lens.mirrored ? -lens.f : lens.f;
  const double a[3][3] = {{1.0 / fx, 0.0, -lens.cx / fx}, {0.0, 1.0 / lens.f, -lens.cy / lens.f}, {0.0, 0.0, 1.0}};
  double ma[3][3] = {}, q[3][3] = {};
  for (int i = 0; i < 3; ++i) {
    for (int j = 0; j < 3; ++j) {
      for (int k = 0; k < 3; ++k) ma[i][j] += m[i][k] * a[k][j];
    }
  }
  for (int i = 0; i < 3; ++i) {
    for (int j = 0; j < 3; ++j) {
      for (int k = 0; k < 3; ++k) q[i][j] += a[k][i] * ma[k][j];
    }
  }
  return ellipse_of_conic(q[0][0], q[0][1], q[1][1], q[0][2], q[1][2], q[2][2], out);
}

bool ellipse_through(std::span<const Point> points, Ellipse& out, double& worst_px) {
  // In units about the points' spread around their mean, for the least squares to be well posed.
  if (points.size() < 6) return false;
  double mx = 0, my = 0;
  for (const Point& p : points) mx += p.x, my += p.y;
  mx /= static_cast<double>(points.size());
  my /= static_cast<double>(points.size());
  double spread = 0;
  for (const Point& p : points) spread += (p.x - mx) * (p.x - mx) + (p.y - my) * (p.y - my);
  spread = std::sqrt(spread / static_cast<double>(points.size()));
  if (!(spread > 0)) return false;
  // a x² + b xy + c y² + d x + e y = 1 (the mean is inside), least squares: its normal equations.
  double n[5][6] = {};
  for (const Point& p : points) {
    const double x = (p.x - mx) / spread, y = (p.y - my) / spread;
    const double row[5] = {x * x, x * y, y * y, x, y};
    for (int i = 0; i < 5; ++i) {
      for (int j = 0; j < 5; ++j) n[i][j] += row[i] * row[j];
      n[i][5] += row[i];
    }
  }
  for (int c = 0; c < 5; ++c) {  // Gauss–Jordan, the largest pivot first
    int best = c;
    for (int r = c + 1; r < 5; ++r) best = std::abs(n[r][c]) > std::abs(n[best][c]) ? r : best;
    if (!(std::abs(n[best][c]) > 1e-12)) return false;
    for (int j = 0; j < 6; ++j) std::swap(n[c][j], n[best][j]);
    for (int r = 0; r < 5; ++r) {
      if (r == c) continue;
      const double f = n[r][c] / n[c][c];
      for (int j = c; j < 6; ++j) n[r][j] -= f * n[c][j];
    }
  }
  double k[5];
  for (int i = 0; i < 5; ++i) k[i] = n[i][5] / n[i][i];
  Ellipse e;
  if (!ellipse_of_conic(k[0], k[1] / 2, k[2], k[3] / 2, k[4] / 2, -1.0, e)) return false;
  out = {.center = {mx + spread * e.center.x, my + spread * e.center.y}, .major = spread * e.major,
         .minor = spread * e.minor, .angle = e.angle};
  // How far the points are from it, along the ray from its center: its own error.
  worst_px = 0;
  const double a = out.angle * kRadPerDeg;
  for (const Point& p : points) {
    const double dx = p.x - out.center.x, dy = p.y - out.center.y;
    const double u = dx * std::cos(a) + dy * std::sin(a), v = -dx * std::sin(a) + dy * std::cos(a);
    const double r = std::hypot(u, v), t = std::atan2(v / (0.5 * out.minor), u / (0.5 * out.major));
    worst_px = std::max(worst_px, std::abs(r - std::hypot(0.5 * out.major * std::cos(t), 0.5 * out.minor * std::sin(t))));
  }
  return true;
}

bool sphere_in_image(const Camera& camera, const Vec3& center, double radius, Ellipse& out) {
  // The circle where the camera's rays graze the sphere: r²/d from its center toward the camera.
  const Vec3 to_camera = camera.position() - center;
  const double d = norm(to_camera);
  if (!(d > radius)) return false;
  const Vec3 w = to_camera / d;
  return circle_in_image(camera, center + (radius * radius / d) * w, w, radius * std::sqrt(1.0 - radius * radius / (d * d)),
                         out);
}

bool limbus_in_image(const Eye3D& eye, const Quaternion& orientation, Ellipse& out) {
  const EyeOutline o = eye_outline(eye.shape, eye.iris_mm);
  const Vec3 axis = rotate(quaternion_product(orientation, kappa_turn(eye.kappa_h, eye.kappa_v)), Vec3{.x = 1.0, .y = 0.0, .z = 0.0});
  return circle_in_image(eye.camera, eye_on_axis(eye, axis, o.limbus_depth_mm), axis, o.limbus_radius_mm, out);
}

double iris_width_px(const Eye3D& eye) {
  Ellipse e;
  return limbus_in_image(eye, kNoTurn, e) ? e.major : kNaN;
}

double iris_mm_showing(const Eye3D& eye, double iris_px) {
  if (!(iris_px > 0)) return kNaN;
  Eye3D trial = eye;
  auto off = [&](double mm) {
    trial.iris_mm = mm;
    return iris_width_px(trial) - iris_px;
  };
  // From 1 mm to the cornea's reach (eye_outline's bounds): the width seen grows with the true one.
  double lo = 1.0, hi = 2 * eye.shape.cornea_radius_mm - 0.1;
  double f_lo = off(lo), f_hi = off(hi);
  if (!std::isfinite(f_lo) || !std::isfinite(f_hi) || f_lo > 0 || f_hi < 0) return kNaN;
  // Regula falsi, the Illinois way: the side that stays is halved, so it closes from both.
  int side = 0;
  double mm = lo;
  for (int i = 0; i < 60; ++i) {
    mm = (lo * f_hi - hi * f_lo) / (f_hi - f_lo);
    const double f = off(mm);
    if (!std::isfinite(f)) return kNaN;
    if (std::abs(f) < 1e-4 || hi - lo < 1e-7) break;
    if (f > 0) {
      hi = mm, f_hi = f;
      if (side == -1) f_lo /= 2;
      side = -1;
    } else {
      lo = mm, f_lo = f;
      if (side == 1) f_hi /= 2;
      side = 1;
    }
  }
  return mm;
}

bool keep_iris(Eye3D& eye) {
  if (!std::isfinite(eye.iris_px)) return true;
  const double mm = iris_mm_showing(eye, eye.iris_px);
  if (!std::isfinite(mm)) return false;
  eye.iris_mm = mm;
  return true;
}

bool eye_in_image(const Eye3D& eye, const Quaternion& orientation, EyeInImage& out) {
  const EyeOutline o = eye_outline(eye.shape, eye.iris_mm);
  // The eye's own axes: forward its pupil's axis, left and up turned with it by kappa.
  const Quaternion own = quaternion_product(orientation, kappa_turn(eye.kappa_h, eye.kappa_v));
  const Vec3 axis = rotate(own, Vec3{.x = 1.0, .y = 0.0, .z = 0.0});
  double x = kNaN, y = kNaN;
  const Vec3 globe = eye_center_at(eye, axis);  // where the globe is at this gaze
  if (!eye.camera.project(globe, x, y)) return false;
  out.center = {x, y};
  out.pupil = out.apex = {kNaN, kNaN};
  if (eye.camera.project(eye_on_axis(eye, axis, eye.shape.pupil_distance_mm), x, y)) out.pupil = {x, y};
  if (eye.camera.project(eye_on_axis(eye, axis, eye.shape.cornea_offset_mm + eye.shape.cornea_radius_mm), x, y)) {
    out.apex = {x, y};
  }
  if (!sphere_in_image(eye.camera, globe, o.globe_radius_mm, out.globe)) return false;
  // The iris's edge as it shows: the limbus, white to white (PLUGINS-SPEC 8.13), on the cornea's
  // outer surface, so seen straight: an exact ellipse (limbus_in_image). Where the globe turns it away
  // from the camera (the eye turned far) it's hidden: the arcs seen, their ends found by halving the
  // step between a point seen and one not.
  const Vec3 u = rotate(own, Vec3{.x = 0.0, .y = 1.0, .z = 0.0}), w = rotate(own, Vec3{.x = 0.0, .y = 0.0, .z = 1.0});
  const Vec3 limbus = eye_on_axis(eye, axis, o.limbus_depth_mm);
  const Vec3 camera_at = eye.camera.position();
  // Where the point at `a` round the limbus shows (`p`), and whether the globe faces the camera there
  // (false: behind it). False when it doesn't show at all.
  auto iris_point = [&](double a, Point& p, bool& in_cap) {
    const Vec3 at = limbus + o.limbus_radius_mm * (std::cos(a) * u + std::sin(a) * w);
    double px = kNaN, py = kNaN;
    if (!eye.camera.project(at, px, py)) return false;
    in_cap = dot(at - globe, camera_at - at) > 0;
    p = {px, py};
    return true;
  };
  auto seen_at = [&](double a, Point& p) {
    bool in_cap = false;
    return iris_point(a, p, in_cap) && in_cap;
  };
  constexpr int kN = EyeInImage::kIrisPoints;
  const double step = 2.0 * kPi / kN;
  std::array<Point, kN> ring{};
  std::array<bool, kN> shown{};
  std::size_t seen = 0;
  for (int k = 0; k < kN; ++k) {
    const auto i = static_cast<std::size_t>(k);
    bool in_cap = false;
    if (!iris_point(k * step, ring[i], in_cap)) continue;
    shown[i] = in_cap;
    if (in_cap) ++seen;
  }
  out.iris_arcs = 1;
  out.iris_seen[0] = {};
  if (!limbus_in_image(eye, orientation, out.iris) || seen == 0) {
    // Not in front of the camera, or wholly behind the globe (the eye turned far): no iris, the rest
    // drawn.
    out.iris = {};
    out.iris_arcs = 0;
  } else if (seen < static_cast<std::size_t>(kN)) {
    // Each run of points seen, going round; its ends to within a 64th of the step.
    auto edge = [&](double in, double out_a) {  // between a point seen and one not: the last seen
      Point p = ring[static_cast<std::size_t>((static_cast<int>(std::lround(in / step)) % kN + kN) % kN)];
      for (int i = 0; i < 6; ++i) {
        const double mid = 0.5 * (in + out_a);
        Point q;
        if (seen_at(mid, q)) in = mid, p = q;
        else out_a = mid;
      }
      return p;
    };
    // Their angles on the ellipse (its own parameter, deg), the arc from the first through the middle.
    const double ea = out.iris.angle * kRadPerDeg;
    auto param = [&](const Point& p) {
      const double dx = p.x - out.iris.center.x, dy = p.y - out.iris.center.y;
      const double pu = dx * std::cos(ea) + dy * std::sin(ea), pv = -dx * std::sin(ea) + dy * std::cos(ea);
      return std::atan2(pv / (0.5 * out.iris.minor), pu / (0.5 * out.iris.major)) / kRadPerDeg;
    };
    auto ahead_of = [](double from, double t) { return std::fmod(std::fmod(t - from, 360.0) + 360.0, 360.0); };
    out.iris_arcs = 0;
    for (int k = 0; k < kN && out.iris_arcs < EyeInImage::kMaxArcs; ++k) {
      if (!shown[static_cast<std::size_t>(k)] || shown[static_cast<std::size_t>((k + kN - 1) % kN)]) continue;
      int len = 0;
      while (len < kN && shown[static_cast<std::size_t>((k + len) % kN)]) ++len;
      const Point first = edge(k * step, (k - 1) * step);
      const Point last = edge((k + len - 1) * step, (k + len) * step);
      const Point middle = ring[static_cast<std::size_t>((k + len / 2) % kN)];
      const double t0 = param(first), t1 = param(last), tm = param(middle);
      EyeInImage::Arc& arc = out.iris_seen[static_cast<std::size_t>(out.iris_arcs++)];
      if (ahead_of(t0, tm) <= ahead_of(t0, t1)) arc = {t0, t0 + ahead_of(t0, t1)};
      else arc = {t1, t1 + ahead_of(t1, t0)};
    }
  }
  // The globe and the cornea in the camera's frame, for their grids: their centers, the eye's own
  // axes, where each grid stops or starts (the limbus, where the spheres meet), and the lens.
  const Pose to_camera = inverse(eye.camera.frame_from_camera);
  out.turn = quaternion_product(to_camera.rotation, own);
  out.globe_center = to_camera(globe);
  out.globe_radius = o.globe_radius_mm;
  out.limbus_deg = std::atan2(o.limbus_radius_mm, o.limbus_depth_mm) / kRadPerDeg;
  out.cornea_center = to_camera(eye_on_axis(eye, axis, eye.shape.cornea_offset_mm));
  out.cornea_radius = eye.shape.cornea_radius_mm;
  out.cornea_cap_deg = cornea_cap_rad(eye.shape, eye.iris_mm) / kRadPerDeg;
  const Intrinsics& lens = eye.camera.lens;
  out.lens = {.fx = lens.mirrored ? -lens.f : lens.f, .fy = lens.f, .cx = lens.cx, .cy = lens.cy};
  return true;
}

std::vector<std::vector<Point>> sphere_grid(const Vec3& center, const Quaternion& turn, double radius, double from_deg,
                                            double to_deg, double step_deg, double sample_deg, const GridLens& lens) {
  std::vector<std::vector<Point>> lines;
  if (!(radius > 0) || !(step_deg > 0) || !(sample_deg > 0)) return lines;
  const Vec3 axis = rotate(turn, Vec3{.x = 1.0, .y = 0.0, .z = 0.0}), u = rotate(turn, Vec3{.x = 0.0, .y = 1.0, .z = 0.0}),
             v = rotate(turn, Vec3{.x = 0.0, .y = 0.0, .z = 1.0});
  // The point of direction d is center + r d; it faces the pinhole (the origin) when w·d > r, w the
  // way from the center to it.
  const Vec3 w = -1.0 * center;
  const double from = from_deg * kRadPerDeg, to = std::min(to_deg * kRadPerDeg, kPi), step = step_deg * kRadPerDeg,
               sample = sample_deg * kRadPerDeg;
  // An arc of directions d(t), t0 to t1, through the lens.
  auto arc = [&](const auto& direction, double t0, double t1) {
    const int n = std::max(2, static_cast<int>(std::ceil((t1 - t0) / sample)) + 1);
    std::vector<Point> line;
    line.reserve(static_cast<std::size_t>(n));
    for (int k = 0; k < n; ++k) {
      const Vec3 p = center + radius * direction(t0 + (t1 - t0) * k / (n - 1));
      if (!(p.z > 1e-9)) return;  // behind the camera: nothing of it is drawn
      line.push_back({lens.cx + lens.fx * p.x / p.z, lens.cy + lens.fy * p.y / p.z});
    }
    lines.push_back(std::move(line));
  };
  // The meridians, d(θ) = cos θ axis + sin θ s, from `from` to `to`: facing the camera within
  // acos(r / √(A² + B²)) of atan2(B, A), A and B the camera's way along the axis and along s, so an
  // arc ends exactly where it passes behind the sphere, on its outline.
  for (int k = 0; k * step < 2.0 * kPi - 1e-9; ++k) {
    const Vec3 s = std::cos(k * step) * u + std::sin(k * step) * v;
    const double a = dot(w, axis), b = dot(w, s), reach = std::hypot(a, b);
    if (!(reach > radius)) continue;  // behind the sphere all the way round
    const double mid = std::atan2(b, a), half = std::acos(radius / reach);
    for (const double t : {-2.0 * kPi, 0.0, 2.0 * kPi}) {  // the span facing the camera, on [from, to]
      const double lo = std::max(from, mid - half + t), hi = std::min(to, mid + half + t);
      if (hi > lo) arc([&](double th) { return std::cos(th) * axis + std::sin(th) * s; }, lo, hi);
    }
  }
  // The parallels, d(φ) = cos θ axis + sin θ (cos φ u + sin φ v), every step from `from`, short of `to`: w·d =
  // cos θ A + sin θ ρ cos(φ − φ0), so facing the camera within acos((r − cos θ A) / (sin θ ρ)) of φ0.
  const double a = dot(w, axis), pu = dot(w, u), pv = dot(w, v), rho = std::hypot(pu, pv);
  for (int k = 1; from + k * step < to - 1e-9; ++k) {
    const double th = from + k * step;
    auto around = [&](double phi) { return std::cos(th) * axis + std::sin(th) * (std::cos(phi) * u + std::sin(phi) * v); };
    const double c = rho > 0 ? (radius - std::cos(th) * a) / (std::sin(th) * rho) : (std::cos(th) * a > radius ? -2.0 : 2.0);
    if (c >= 1.0) continue;
    if (c <= -1.0) {
      arc(around, 0.0, 2.0 * kPi);
    } else {
      const double phi0 = std::atan2(pv, pu), half = std::acos(c);
      arc(around, phi0 - half, phi0 + half);
    }
  }
  return lines;
}

EyeShape EyeShape::scaled_to(double pupil_distance) const {
  const double f = pupil_distance / pupil_distance_mm;
  return {.pupil_distance_mm = pupil_distance, .cornea_offset_mm = f * cornea_offset_mm, .cornea_radius_mm = f * cornea_radius_mm};
}

double EyeShape::limbus_depth_mm(double cornea_offset_mm, double cornea_radius_mm, double iris_mm) {
  const double half = 0.5 * iris_mm;
  if (!(half > 0) || !(cornea_radius_mm > half)) return kNaN;
  return cornea_offset_mm + std::sqrt(cornea_radius_mm * cornea_radius_mm - half * half);
}

double EyeShape::globe_radius_mm(double cornea_offset_mm, double cornea_radius_mm, double iris_mm) {
  const double limbus = limbus_depth_mm(cornea_offset_mm, cornea_radius_mm, iris_mm);
  return std::isfinite(limbus) ? std::hypot(limbus, 0.5 * iris_mm) : kNaN;
}

EyeShape EyeShape::from_cornea(double cornea_offset_mm, double cornea_radius_mm, double iris_mm, double pupil_offset_mm) {
  const double limbus = limbus_depth_mm(cornea_offset_mm, cornea_radius_mm, iris_mm);
  if (!std::isfinite(limbus)) return {.pupil_distance_mm = kNaN, .cornea_offset_mm = kNaN, .cornea_radius_mm = kNaN};
  return {.pupil_distance_mm = limbus - pupil_offset_mm, .cornea_offset_mm = cornea_offset_mm, .cornea_radius_mm = cornea_radius_mm};
}

EyeShape EyeShape::with_globe_radius(double iris_mm, double radius_mm) const {
  const double half = 0.5 * iris_mm;
  if (!(half > 0) || !(radius_mm > half) || !(cornea_radius_mm > half)) return *this;
  const double limbus = limbus_depth_mm(cornea_offset_mm, cornea_radius_mm, iris_mm);
  if (!std::isfinite(limbus)) return *this;
  const double center = std::sqrt(radius_mm * radius_mm - half * half) - std::sqrt(cornea_radius_mm * cornea_radius_mm - half * half);
  const EyeShape out = from_cornea(center, cornea_radius_mm, iris_mm, limbus - pupil_distance_mm);
  return out.plausible() ? out : *this;
}

bool EyeShape::plausible() const {
  return pupil_distance_mm > 0 && cornea_radius_mm > 0 &&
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

bool EyeCorners::plausible(const EyeShape& shape) const {
  const double apex = shape.apex_mm();
  const bool apart = std::abs(inner_h - outer_h) > 1e-6 || std::abs(inner_v - outer_v) > 1e-6;
  return radius_mm >= apex - 1e-9 && radius_mm <= 3 * apex && apart && std::abs(inner_h) < 180 &&
         std::abs(outer_h) < 180 && std::abs(inner_v) < 90 && std::abs(outer_v) < 90;
}

EyeCorners typical_corners(int eye, const EyeShape& shape) {
  constexpr double kAzimuth = 55.0, kInnerV = -2.0, kOuterV = 3.0;
  const double nasal = eye == 0 ? 1.0 : -1.0;  // the left eye's nose is to its right
  return {.radius_mm = shape.apex_mm(),
          .inner_h = nasal * kAzimuth,
          .inner_v = kInnerV,
          .outer_h = -nasal * kAzimuth,
          .outer_v = kOuterV};
}

Json eye_corners_json(const EyeCorners& c) {
  return {{"radius_mm", c.radius_mm},
          {"inner", {{"h", c.inner_h}, {"v", c.inner_v}}},
          {"outer", {{"h", c.outer_h}, {"v", c.outer_v}}},
          {"placed", c.placed}};
}

bool eye_corners_from_json(const Json& lids, const EyeShape& shape, EyeCorners& corners) {
  if (!lids.is_object() || !lids.contains("radius_mm") || !lids["radius_mm"].is_number() || !lids.contains("placed") ||
      !lids["placed"].is_boolean()) {
    return false;
  }
  auto point = [&](const char* k, double& h, double& v) {
    const Json& p = lids.value(k, Json());
    if (!p.is_object() || !p.contains("h") || !p.contains("v") || !p["h"].is_number() || !p["v"].is_number()) {
      return false;
    }
    h = p["h"].get<double>();
    v = p["v"].get<double>();
    return true;
  };
  EyeCorners read{.radius_mm = lids["radius_mm"].get<double>(), .placed = lids["placed"].get<bool>()};
  if (!point("inner", read.inner_h, read.inner_v) || !point("outer", read.outer_h, read.outer_v) || !read.plausible(shape)) {
    return false;
  }
  corners = read;
  return true;
}

Vec3 fick_direction(double h_deg, double v_deg) {
  const double ch = std::cos(h_deg * kRadPerDeg), sh = std::sin(h_deg * kRadPerDeg);
  const double cv = std::cos(v_deg * kRadPerDeg), sv = std::sin(v_deg * kRadPerDeg);
  return {.x = cv * ch, .y = -cv * sh, .z = sv};  // h to the subject's right is -y
}

double fick_angle_between(double h1_deg, double v1_deg, double h2_deg, double v2_deg) {
  const Vec3 a = fick_direction(h1_deg, v1_deg), b = fick_direction(h2_deg, v2_deg);
  return std::atan2(norm(cross(a, b)), dot(a, b)) / kRadPerDeg;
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

namespace {
/// The turn that pitches straight ahead up to Listing's primary position (a turn about y, left).
Quaternion primary_turn(double primary_pitch_deg) { return turn_about({.x = 0.0, .y = 1.0, .z = 0.0}, -primary_pitch_deg * kRadPerDeg); }
}  // namespace

Quaternion eye_orientation(const Vec3& line, double torsion_deg, double primary_pitch_deg) {
  if (primary_pitch_deg == 0.0) return quaternion_product(turn_about(line, torsion_deg * kRadPerDeg), listing_turn(line));
  // Listing's law holds in the frame of its plane: the line there, the turn there, the frame's turn after.
  const Quaternion frame = primary_turn(primary_pitch_deg);
  const Vec3 in_plane = rotate(quaternion_inverse(frame), line);
  return quaternion_product(frame, quaternion_product(turn_about(in_plane, torsion_deg * kRadPerDeg), listing_turn(in_plane)));
}

double listing_torsion(const Quaternion& orientation, double primary_pitch_deg) {
  const Quaternion frame = primary_turn(primary_pitch_deg);
  const Quaternion in_plane = quaternion_product(quaternion_inverse(frame), orientation);
  const Vec3 line = rotate(in_plane, kAhead);
  const Quaternion own = quaternion_product(in_plane, quaternion_inverse(listing_turn(line)));
  return 2.0 * std::atan2(own.x * line.x + own.y * line.y + own.z * line.z, own.w) / kRadPerDeg;
}

Quaternion kappa_turn(double kappa_h, double kappa_v) { return fick_quaternion(-kappa_h, -kappa_v, 0.0); }

Vec3 line_of_sight(const Vec3& pupil_axis, double kappa_h, double kappa_v, double torsion, double primary_pitch_deg,
                   double tolerance_rad) {
  // The line of sight turned until its eye's pupil axis is the one given: each step turns it as far
  // as the axis is off, which shrinks the miss by about kappa's share (12 steps at most to 1e-13,
  // gaze to 35°, kappa to 8°).
  const Quaternion k = kappa_turn(kappa_h, kappa_v);
  Vec3 line = rotate(quaternion_inverse(k), pupil_axis);  // as if the eye were straight ahead
  for (int step = 0; step < 30; ++step) {
    const Vec3 axis = rotate(quaternion_product(eye_orientation(line, torsion, primary_pitch_deg), k), kAhead);
    const Vec3 miss{.x = axis.y * pupil_axis.z - axis.z * pupil_axis.y, .y = axis.z * pupil_axis.x - axis.x * pupil_axis.z,
                    .z = axis.x * pupil_axis.y - axis.y * pupil_axis.x};
    const double sine = std::sqrt(miss.x * miss.x + miss.y * miss.y + miss.z * miss.z);
    const double angle = std::atan2(sine, axis.x * pupil_axis.x + axis.y * pupil_axis.y + axis.z * pupil_axis.z);
    if (angle < tolerance_rad) break;
    line = rotate(turn_about({.x = miss.x / sine, .y = miss.y / sine, .z = miss.z / sine}, angle), line);
    const double n = std::sqrt(line.x * line.x + line.y * line.y + line.z * line.z);
    line = {.x = line.x / n, .y = line.y / n, .z = line.z / n};
  }
  return line;
}

Vec3 pupil_axis_of(const Eye3D& eye, const Vec3& line, double torsion_deg) {
  return rotate(quaternion_product(eye_orientation(line, torsion_deg, eye.primary_pitch_deg), kappa_turn(eye.kappa_h, eye.kappa_v)),
                kAhead);
}

bool eye_project(const Eye3D& eye, const Vec3& line, double torsion_deg, double& x, double& y) {
  const Vec3 axis = pupil_axis_of(eye, line, torsion_deg);
  const Vec3 pupil = eye_on_axis(eye, axis, eye.shape.pupil_distance_mm);
  // The pupil faces the camera: it's on the sphere's side toward it.
  if (!(dot(axis, eye.camera.position() - pupil) > 0)) return false;
  return eye.camera.project(pupil, x, y);
}

namespace {
/// The pupil's center's shift with its size (`PupilSizeTerm`) as a vector in the head's frame (mm), the eye turned by `q` (eye → head) with its
/// pupil's axis `axis`: (right, up) in the eye's frame, so it turns with the eye. Zero without the term or a diameter.
Vec3 pupil_size_shift(const Eye3D& eye, const Quaternion& q, const Vec3& axis, double diameter_mm) {
  const PupilSizeTerm& t = eye.pupil_size;
  if (!t.fitted() || !std::isfinite(diameter_mm)) return {.x = 0.0, .y = 0.0, .z = 0.0};
  // The pupil's axis off the direction to the camera, along the camera's right and down seen from the eye.
  const Vec3 toward = unit(eye.camera.position() - eye.rest_center);
  auto across = [&](const Vec3& a) { return unit(a - dot(a, toward) * toward); };
  const Vec3 right = across(eye.camera.right()), down = across(eye.camera.down());
  const double gx = std::asin(std::clamp(dot(axis, right), -1.0, 1.0)) / kRadPerDeg;
  const double gy = std::asin(std::clamp(dot(axis, down), -1.0, 1.0)) / kRadPerDeg;
  const double change = diameter_mm - t.reference_mm;
  const double to_right = (t.shift[0] + t.slope[0][0] * gx + t.slope[0][1] * gy) * change;
  const double up = (t.shift[1] + t.slope[1][0] * gx + t.slope[1][1] * gy) * change;
  return rotate(q, Vec3{.x = 0.0, .y = -to_right, .z = up});  // the subject's right is -y in the eye's frame
}
}  // namespace

bool eye_project(const Eye3D& eye, const Vec3& line, double torsion_deg, double diameter_mm, double& x, double& y) {
  const Quaternion q = quaternion_product(eye_orientation(line, torsion_deg, eye.primary_pitch_deg), kappa_turn(eye.kappa_h, eye.kappa_v));
  const Vec3 axis = rotate(q, kAhead);
  const Vec3 pupil = eye_on_axis(eye, axis, eye.shape.pupil_distance_mm) + pupil_size_shift(eye, q, axis, diameter_mm);
  if (!(dot(axis, eye.camera.position() - pupil) > 0)) return false;
  return eye.camera.project(pupil, x, y);
}

bool eye_pupil_without_size_term(const Eye3D& eye, double x, double y, double diameter_mm, double& cx, double& cy) {
  cx = x;
  cy = y;
  if (!eye.pupil_size.fitted() || !std::isfinite(diameter_mm)) return true;
  // The term moves the pupil in the image by a few pixels, a little differently at each gaze: the shift at the gaze the pupil shows
  // without it, taken off, then the gaze again: it settles in a few rounds.
  for (int round = 0; round < 8; ++round) {
    Vec3 axis;
    if (!eye_pupil_axis(eye, cx, cy, axis)) return false;
    const Vec3 line = line_of_sight(axis, eye.kappa_h, eye.kappa_v, 0.0, eye.primary_pitch_deg);
    const Quaternion q = quaternion_product(eye_orientation(line, 0.0, eye.primary_pitch_deg), kappa_turn(eye.kappa_h, eye.kappa_v));
    const Vec3 on = eye_on_axis(eye, axis, eye.shape.pupil_distance_mm);
    double x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    if (!eye.camera.project(on, x0, y0) || !eye.camera.project(on + pupil_size_shift(eye, q, axis, diameter_mm), x1, y1)) return false;
    const double nx = x - (x1 - x0), ny = y - (y1 - y0);
    const bool settled = std::hypot(nx - cx, ny - cy) < 1e-9;
    cx = nx;
    cy = ny;
    if (settled) break;
  }
  return true;
}

bool eye_sphere_point(const Eye3D& eye, double x, double y, double radius_mm, Vec3& p) {
  if (!eye.camera.lens.known) return false;
  // The ray o + t d meets |p − c| = r at t² + 2 t d·(o − c) + |o − c|² − r² = 0: the nearer root.
  const Vec3 o = eye.camera.position(), d = eye.camera.frame_from_camera.turn(eye.camera.lens.ray(x, y));
  const Vec3 oc = o - eye.rest_center;
  const double b = dot(d, oc), q = b * b - (dot(oc, oc) - radius_mm * radius_mm);
  if (!(q >= 0)) return false;
  const double t = -b - std::sqrt(q);
  if (!(t > 0)) return false;
  p = oc + t * d;
  return true;
}

double eye_ray_distance(const Eye3D& eye, double x, double y) {
  if (!eye.camera.lens.known) return kNaN;
  const Vec3 d = eye.camera.frame_from_camera.turn(eye.camera.lens.ray(x, y));
  const Vec3 oc = eye.camera.position() - eye.rest_center;
  return norm(oc - dot(oc, d) * d);
}

bool eye_pupil_axis(const Eye3D& eye, double x, double y, Vec3& axis) {
  if (!eye.camera.lens.known) return false;
  // The pupil is on an ellipsoid (PLUGINS-SPEC 8.5.3, the law): about rest − d e_x, with semi-axes (s/ρ, s/ρ, s),
  // so the camera's ray meets it in closed form, in the space that makes it a unit sphere; the point
  // there is the axis. A sphere (ρ = 1) is the pupil's sphere about the center, as before.
  const double s = eye.shape.pupil_distance_mm, reach = s + axes_offset_mm(eye);
  const Vec3 e{.x = eye.rest_center.x - axes_offset_mm(eye), .y = eye.rest_center.y, .z = eye.rest_center.z};
  const Vec3 o = eye.camera.position() - e;
  const Vec3 u = eye.camera.frame_from_camera.turn(eye.camera.lens.ray(x, y));
  const Vec3 o2{.x = o.x / reach, .y = o.y / reach, .z = o.z / s}, u2{.x = u.x / reach, .y = u.y / reach, .z = u.z / s};
  const double a = dot(u2, u2), b = dot(o2, u2), q = b * b - a * (dot(o2, o2) - 1.0);
  if (!(q >= 0)) return false;
  const double t = (-b - std::sqrt(q)) / a;  // the nearer root: the side facing the camera
  if (!(t > 0)) return false;
  axis = o2 + t * u2;
  if (axes_offset_mm(eye) == 0.0) return true;
  // The law is about the visual axis, which the pupil's axis gives through kappa (eye_center_at): the
  // ellipsoid is the first guess, then the ray meets the pupil's sphere about the center at this gaze, a few rounds.
  const Vec3 from = eye.camera.position(), ray = eye.camera.frame_from_camera.turn(eye.camera.lens.ray(x, y));
  for (int round = 0; round < 100; ++round) {
    const Vec3 center = eye_center_at(eye, axis);
    const Vec3 oc = from - center;
    const double b2 = dot(oc, ray), q2 = b2 * b2 - (dot(oc, oc) - s * s);
    if (!(q2 >= 0)) return false;
    const double t2 = -b2 - std::sqrt(q2);
    if (!(t2 > 0)) return false;
    const Vec3 next = (oc + t2 * ray) / s;
    const bool settled = norm(next - axis) < 1e-14;
    axis = next;
    if (settled) break;
  }
  return true;
}

bool eye_pupil_axis(const Eye3D& eye, double x, double y, double diameter_mm, Vec3& axis) {
  double cx = x, cy = y;
  return eye_pupil_without_size_term(eye, x, y, diameter_mm, cx, cy) && eye_pupil_axis(eye, cx, cy, axis);
}

double cornea_cap_rad(const EyeShape& shape, double iris_mm) {
  return std::asin(eye_outline(shape, iris_mm).limbus_radius_mm / shape.cornea_radius_mm);
}

bool eye_glint(const Eye3D& eye, const Vec3& axis, const Vec3& light, double& x, double& y, bool cap) {
  const double kCap = cornea_cap_rad(eye.shape, eye.iris_mm);
  const Vec3 lens = eye.camera.position();
  const Vec3 cornea = eye_on_axis(eye, axis, eye.shape.cornea_offset_mm);
  const double r = eye.shape.cornea_radius_mm;
  // The law of reflection: the cornea's normal at the glint halves the directions to the light and to
  // the camera, from the glint. From the cornea's center first, then from where that puts the glint.
  Vec3 n = unit(unit(light - cornea) + unit(lens - cornea));
  Vec3 glint = cornea + r * n;
  for (int i = 0; i < 5; ++i) {
    n = unit(unit(light - glint) + unit(lens - glint));
    glint = cornea + r * n;
  }
  if (cap && !(dot(n, axis) >= std::cos(kCap))) return false;
  return eye.camera.project(glint, x, y);
}

bool eye_project(const EyeGeometry& g, double h_deg, double v_deg, double& x, double& y) {
  // The pupil's axis: the eye turned as Listing's law says for this line of sight, kappa fixed in it.
  const Vec3 axis = rotate(quaternion_product(eye_orientation(fick_direction(h_deg, v_deg), 0.0), kappa_turn(g.kappa_h, g.kappa_v)), kAhead);
  const Vec3 d{axis.x, axis.y, axis.z};
  const EyeCameraAxes c = eye_camera_axes(g.camera);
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
  const EyeCameraAxes c = eye_camera_axes(g.camera);
  axis = {.x = a * c.right.x + b * c.down.x + w * c.toward.x, .y = a * c.right.y + b * c.down.y + w * c.toward.y,
          .z = a * c.right.z + b * c.down.z + w * c.toward.z};
  return true;
}

bool eye_unproject(const EyeGeometry& g, double x, double y, double& h_deg, double& v_deg) {
  Vec3 axis;
  if (!eye_pupil_axis(g, x, y, axis)) return false;
  const Vec3 line = line_of_sight(axis, g.kappa_h, g.kappa_v, 0.0);
  h_deg = std::atan2(-line.y, line.x) / kRadPerDeg;
  v_deg = std::asin(std::clamp(line.z, -1.0, 1.0)) / kRadPerDeg;
  return true;
}

CalibrationPtr make_eye_model_calibration(std::string name, std::unique_ptr<EyeModelSignal> signal) {
  return std::make_unique<EyeModelCalibration>(std::move(name), std::move(signal));
}

void register_eye_model_calibration() {
  CalibrationRegistry::instance().add({"gaze.eye_model",
                                       "Gaze from a model of the eye: targets, or placed by hand.",
                                       [] { return std::make_unique<EyeModelCalibration>(); }});
}

}  // namespace oi
