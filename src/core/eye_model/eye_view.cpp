// The camera and the view of an eye (PLUGINS-SPEC 8.9, 8.12, 8.14): the camera seen from an eye and turned, the rig's camera as a camera, the eye as a camera sees it, the head as calibrated and as slipped. Declared in eye_model.hpp.
#include "openiris/eye_model.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <span>
#include <vector>

#include "openiris/calibration.hpp"
#include "openiris/eye_population.hpp"
#include "openiris/globe.hpp"
#include "openiris/head_angles.hpp"
#include "openiris/rig.hpp"
#include "openiris/stats.hpp"

namespace oi {

using Json = nlohmann::json;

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

}  // namespace oi
