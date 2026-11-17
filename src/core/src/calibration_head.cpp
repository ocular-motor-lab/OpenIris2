// head.pose (PLUGINS-SPEC 8.11, 8.12 part 3): the head in the world, every frame, and its zero.
//
// The world is SPEC 9.2's: the head's axes at its reference (x forward, y left, z up), the origin
// midway between where the rig says the eyes usually are. Where the head comes from, the first that
// there is:
//   - a head tracker (oi/head/tracker_pose: a headset's tracking, later an IMU): its heading and
//     position less those at rest (oi/model/head, taken by a gaze calibration's one target), gravity's
//     up kept (8.11, decision 2);
//   - a camera's view of the face (oi/head/camera_pose: a webcam): through the camera's place in the
//     rig;
//   - with the eyes' cameras fixed to the world (a chin rest) and neither: the eye models' head
//     (oi/model/eye's head, where the calibration found it, and oi/head/moved since), yaw and pitch 0
//     (8.12, decision 11).
// With the eyes' cameras on the head and a measured head, gaze in the world too: the head's
// orientation times each eye's line of sight in the head (8.11, decision 3).
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <vector>

#include "openiris/calibration.hpp"
#include "openiris/eye_model.hpp"
#include "openiris/head_angles.hpp"
#include "openiris/rig.hpp"

namespace oi {

using Json = nlohmann::json;

namespace {

constexpr double kDeg = 180.0 / 3.14159265358979323846;

double median_of(std::vector<double> v) {
  if (v.empty()) return kNaN;
  const auto mid = v.begin() + static_cast<std::ptrdiff_t>(v.size() / 2);
  std::nth_element(v.begin(), mid, v.end());
  return *mid;
}

/// Where a rotation's forward axis points about up: right-hand, + to the left (deg).
double heading_of(const Quaternion& q) {
  const Vec3 f = rotate(q, {.x = 1, .y = 0, .z = 0});
  return std::atan2(f.y, f.x) * kDeg;
}

double wrap180(double deg) { return std::remainder(deg, 360.0); }

class HeadPoseCalibration : public CalibrationPlugin {
 public:
  [[nodiscard]] std::string name() const override { return "head.pose"; }

  void declare(Declarations& d) override {
    d.describe("Head pose", "The head in the world, from a tracker, a camera or the eyes",
               "Where the head is and which way it's turned, every frame, in the world: facing straight ahead (the "
               "screen, squarely) is zero. From a headset's (or another tracker's) own tracking, its heading zeroed "
               "when the subject looks at the center target with the head at rest: a gaze calibration's Calibrate, "
               "1 target does it. From a camera that sees the face (a webcam), through where the rig says the camera "
               "is. In a chin rest (the cameras fixed to the world) from the eyes: where the 3D eye model found the "
               "head, and how far it has moved since (the Eye's center step), the head's turn and tilt up taken as "
               "zero. With the cameras on the head and a tracker, also gaze in the world: where each eye points in "
               "the room.",
               "PLUGINS-SPEC 8.11, 8.12 part 3. A tracker: Rz(-heading at rest) times its pose, its position less the "
               "one at rest turned the same way; pitch and roll stay relative to gravity. The zero is the median "
               "heading and position over a gaze calibration's one-target run (joins any one_point procedure), "
               "oi/model/head. A camera: the face's pose (yaw 0 facing the camera) turned and moved by the camera's "
               "place in the rig (rig_camera_pose). The eyes: oi/model/eye's head (left, up, roll) plus oi/head/moved "
               "while it says the head moved (cameras on the world); the last move held through frames without it; "
               "forward, yaw and pitch 0. Gaze in the world: the head's orientation times oi/gaze/direction, when "
               "the eyes' cameras are fixed to the head and the head comes from a tracker.");
    tracker_ = d.can_use<out::HeadTrackerPose>("A head tracker's pose (a headset's): its heading zeroed at rest.");
    camera_ = d.can_use<out::HeadCameraPose>("The face's pose from a camera (a webcam): through the camera's place.");
    moved_ = d.can_use<out::HeadMoved>("In a chin rest: how far the head has moved since the eye model's calibration.");
    gaze_ = d.can_use<out::GazeDirection>("Each eye's line of sight in the head: gaze in the world.");
    d.reads_model("oi/model/head", "A tracker's heading and position at rest.");
    d.reads_model("oi/model/eye", "In a chin rest: where the eye models found the head (its head).");
    orientation_ = d.provide<out::HeadOrientation>("The head's orientation in the world.");
    position_ = d.provide<out::HeadPosition>("The point between the eyes in the world, mm.");
    world_ = d.provide<out::GazeWorld>("Each eye's line of sight in the world, with a tracker and cameras on the head.");
  }

  [[nodiscard]] std::vector<ProcedureInfo> procedures(const SettingsSnapshot&) const override { return {}; }

  [[nodiscard]] bool joins(const std::string&, const std::string& procedure) const override {
    return procedure == "one_point";
  }

  /// The zero: the tracker's heading and position at rest, over the run's frames.
  FitResult fit(const std::string&, const std::vector<TaggedSample>& samples, const ModelStore&,
                const SettingsSnapshot&) override {
    FitResult result;
    std::vector<double> heading, x, y, z;
    for (const auto& t : samples) {
      const auto p = t.sample->get(tracker_, 0);
      if (!p.good()) continue;
      heading.push_back(heading_of(p->quaternion));
      x.push_back(p->position.x);
      y.push_back(p->position.y);
      z.push_back(p->position.z);
    }
    if (heading.size() < 5) {
      result.message = "no head tracker: no head zero to take";
      return result;
    }
    const double h = median_of(heading);
    double spread = 0;
    for (const double v : heading) spread = std::max(spread, std::abs(wrap180(v - h)));
    Model m;
    m.id = "oi/model/head";
    m.source = "fitted";
    m.by = "head.pose";
    m.values = {{"yaw_deg", h}, {"position_mm", {median_of(x), median_of(y), median_of(z)}}};
    m.quality = {{"spread_deg", spread}, {"samples", heading.size()}};
    char buf[120];
    std::snprintf(buf, sizeof buf, "head zeroed: heading %.1f° (it moved %.1f° while collecting)", h, spread);
    result.ok = true;
    result.message = buf;
    result.models.push_back(std::move(m));
    return result;
  }

  void apply(SampleBlock& s, const ModelStore& models, const SettingsSnapshot& settings) override {
    const auto zero = models.get("oi/model/head");
    const auto eye = models.get("oi/model/eye");
    if (zero.get() != decoded_zero_.get() || eye.get() != decoded_eye_.get() || &settings != decoded_settings_ ||
        s.layout_ptr().get() != decoded_layout_) {
      decode(s, settings, zero, eye);
    }
    Quaternion q;
    Vec3 p;
    bool from_tracker = false;
    if (const auto t = s.get(tracker_, 0); t.good()) {
      q = quaternion_product(heading_zero_, t->quaternion);
      p = rotate(heading_zero_, {.x = t->position.x - rest_.x, .y = t->position.y - rest_.y, .z = t->position.z - rest_.z});
      from_tracker = true;
    } else if (const auto c = s.get(camera_, 0); c.good() && from_camera(settings, *c, q, p)) {
    } else if (cameras_on_world_ && have_eye_head_) {
      if (const auto m = s.get(moved_, 0); m.good() && m->what == 0) {  // the head moved, not the cameras
        moved_left_ = m->left;
        moved_up_ = m->up;
        moved_roll_ = m->roll;
      }
      q = quaternion_from_euler_zyx({.z = 0, .y = 0, .x = eye_head_roll_ + moved_roll_});
      p = {.x = 0, .y = eye_head_left_ + moved_left_, .z = eye_head_up_ + moved_up_};
    } else {
      s.write(orientation_, 0, Status::NotMeasured);
      s.write(position_, 0, Status::NotMeasured);
      for (int e = 0; e < kEyeCount; ++e) s.write(world_, e, Status::NotMeasured);
      return;
    }
    s.set(orientation_, 0, {.quaternion = q, .euler = euler_zyx_from_quaternion(q)}, Status::Good);
    s.set(position_, 0, {.position = p}, Status::Good);
    // Gaze in the world: the head's orientation times the eye's, with the eyes' cameras on the head.
    for (int e = 0; e < kEyeCount; ++e) {
      const auto g = s.get(gaze_, e);
      if (!from_tracker || !eye_on_head_[static_cast<std::size_t>(e)] || !g.good()) {
        s.write(world_, e, g ? g.status() : Status::NotMeasured);
        continue;
      }
      const Vec3 w = rotate(q, g->direction);
      s.set(world_, e, {.direction = w, .h = std::atan2(-w.y, w.x) * kDeg, .v = std::asin(std::clamp(w.z, -1.0, 1.0)) * kDeg},
            Status::Good, g.header->quality);
    }
  }

 private:
  void decode(const SampleBlock& s, const SettingsSnapshot& settings, const std::shared_ptr<const Model>& zero,
              const std::shared_ptr<const Model>& eye) {
    if (eye.get() != decoded_eye_.get()) moved_left_ = moved_up_ = moved_roll_ = 0.0;  // a new calibration: no move yet
    decoded_zero_ = zero;
    decoded_eye_ = eye;
    decoded_settings_ = &settings;
    decoded_layout_ = s.layout_ptr().get();
    // The tracker's zero: its heading at rest undone, its position at rest.
    heading_zero_ = {.w = 1, .x = 0, .y = 0, .z = 0};
    rest_ = {.x = 0, .y = 0, .z = 0};
    if (zero && zero->values.contains("yaw_deg")) {
      heading_zero_ = quaternion_about_z(-zero->values["yaw_deg"].get<double>());
      if (const Json& r = zero->values["position_mm"]; r.is_array() && r.size() == 3) {
        rest_ = {.x = r[0].get<double>(), .y = r[1].get<double>(), .z = r[2].get<double>()};
      }
    }
    // Which cameras the eyes are seen by, and what they're fixed to.
    cameras_on_world_ = false;
    bool any = false;
    for (int e = 0; e < kEyeCount; ++e) {
      const int view = s.layout().view_of(static_cast<Eye>(e));
      eye_on_head_[static_cast<std::size_t>(e)] = false;
      if (view < 0) continue;
      const int cam = s.info.views[static_cast<std::size_t>(view)].camera;
      const bool on_head = camera_rig(settings, cam).head_fixed;
      eye_on_head_[static_cast<std::size_t>(e)] = on_head;
      cameras_on_world_ = any ? cameras_on_world_ && !on_head : !on_head;
      any = true;
    }
    // The eye models' head: where the calibration found it.
    have_eye_head_ = eye && eye->values.contains("head");
    if (have_eye_head_) {
      const Json& h = eye->values["head"];
      eye_head_left_ = h.value("left_mm", 0.0);
      eye_head_up_ = h.value("up_mm", 0.0);
      eye_head_roll_ = h.value("roll_deg", 0.0);
    }
  }

  /// The head in the world from the face's pose relative to the camera that sees it: the camera's
  /// place in the rig, facing the head. False when the rig has no such camera.
  bool from_camera(const SettingsSnapshot& settings, const out::HeadCameraPose& c, Quaternion& q, Vec3& p) const {
    const int cam = static_cast<int>(c.camera);
    if (!std::isfinite(c.camera) || cam < 0) return false;
    const RigCameraPose pose = rig_camera_pose(camera_rig(settings, cam), {.x = 0, .y = 0, .z = 0});
    // The face's frame: x from the head toward the camera, z the image's up, y = z × x.
    const Vec3 x = {.x = -pose.forward.x, .y = -pose.forward.y, .z = -pose.forward.z};
    const Vec3 z = {.x = -pose.down.x, .y = -pose.down.y, .z = -pose.down.z};
    const Vec3 y = {.x = z.y * x.z - z.z * x.y, .y = z.z * x.x - z.x * x.z, .z = z.x * x.y - z.y * x.x};
    if (!std::isfinite(x.x) || !std::isfinite(z.x)) return false;
    const Quaternion face_to_world = quaternion_from_axes(x, y, z);
    q = quaternion_product(face_to_world, c.quaternion);
    const Vec3 r = rotate(face_to_world, c.position);
    p = {.x = pose.position.x + r.x, .y = pose.position.y + r.y, .z = pose.position.z + r.z};
    return true;
  }

  In<out::HeadTrackerPose> tracker_;
  In<out::HeadCameraPose> camera_;
  In<out::HeadMoved> moved_;
  In<out::GazeDirection> gaze_;
  Out<out::HeadOrientation> orientation_;
  Out<out::HeadPosition> position_;
  Out<out::GazeWorld> world_;
  std::shared_ptr<const Model> decoded_zero_, decoded_eye_;
  const SettingsSnapshot* decoded_settings_ = nullptr;
  const void* decoded_layout_ = nullptr;
  Quaternion heading_zero_{.w = 1, .x = 0, .y = 0, .z = 0};
  Vec3 rest_{.x = 0, .y = 0, .z = 0};
  std::array<bool, kEyeCount> eye_on_head_{};
  bool cameras_on_world_ = false;
  bool have_eye_head_ = false;
  double eye_head_left_ = 0, eye_head_up_ = 0, eye_head_roll_ = 0;
  double moved_left_ = 0, moved_up_ = 0, moved_roll_ = 0;  // since the eye model's calibration, the last measured
};

}  // namespace

void register_head_pose_calibration() {
  CalibrationRegistry::instance().add(
      {"head.pose", "The head in the world: from a tracker, a camera or the eyes.",
       [] { return std::make_unique<HeadPoseCalibration>(); }});
}

}  // namespace oi
