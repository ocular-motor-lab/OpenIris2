// The head (PLUGINS-SPEC 8.12 part 4, decisions 16 and 17): fixed or measured, never calibrated.
// Its pose belongs to its frame, from the one head step the setup has, before the eyes:
//   - head.fixed: a head-fixed setup (a chin rest, a bite bar): the head where the rig puts it, as
//     the eye model's calibration found it (oi/model/head's head: sideways, up, roll; decision 12),
//     the same every frame until a calibration changes it;
//   - head.sensor: a head-free setup: a head tracker's pose (oi/head/tracker_pose: a headset's
//     tracking, later an IMU), its heading and position less those at rest (the reference,
//     oi/model/head_reference), gravity's up kept (8.11, decision 2); or a camera's view of the face
//     (oi/head/camera_pose: a webcam), through the camera's place in the rig.
// The reference, at most: head.reference, a calibration that only sets it (the heading and position
// at rest, over a gaze calibration's one target), never a fit of the head.
//
// The world is SPEC 9.2's: the head's axes at its reference (x forward, y right, z down), the origin
// midway between where the rig says the eyes usually are.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <optional>
#include <vector>

#include "openiris/calibration.hpp"
#include "openiris/eye_model.hpp"
#include "openiris/frameset.hpp"
#include "openiris/euler.hpp"
#include "openiris/pipeline.hpp"
#include "openiris/rig.hpp"
#include "openiris/stats.hpp"

namespace oi {

using Json = nlohmann::json;

namespace {


/// Where a rotation's forward axis points about down: right-hand, + to the right (deg).
double heading_of(const Quaternion& q) {
  const Vec3 f = rotate(q, {.x = 1, .y = 0, .z = 0});
  return std::atan2(f.y, f.x) * kDegPerRad;
}

double wrap180(double deg) { return std::remainder(deg, 360.0); }

/// What the head step gives: the orientation (a quaternion), its angles (the plain conversion of it, as the eye's
/// are of the eye's) and the position, of one frame.
struct HeadOuts {
  Out<out::HeadOrientation> orientation;
  Out<out::HeadAngles> angles;
  Out<out::HeadPosition> position;

  void declare(Declarations& d) {
    orientation = d.provide<out::HeadOrientation>("The head's orientation in the world.");
    angles = d.provide<out::HeadAngles>("The head's yaw, pitch and roll in the world, deg: its orientation as Fick angles.");
    position = d.provide<out::HeadPosition>("The point between the eyes in the world, mm.");
  }
  void write(SampleBlock& s, const Quaternion& q, const Vec3& p) const {
    const Euler e = euler_zyx_from_quaternion(q);
    s.set(orientation, 0, {.quaternion = q}, Status::Good);
    s.set(angles, 0, {.h = e.z, .v = e.y, .t = e.x}, Status::Good);
    s.set(position, 0, {.position = p}, Status::Good);
  }
  void not_measured(SampleBlock& s) const {
    s.write(orientation, 0, Status::NotMeasured);
    s.write(angles, 0, Status::NotMeasured);
    s.write(position, 0, Status::NotMeasured);
  }
};

// ---- head.fixed ----

class HeadFixedStage : public FrameSetStage {
 public:
  [[nodiscard]] std::string name() const override { return "head.fixed"; }

  void declare(Declarations& d) override {
    d.describe("Head, fixed", "The head where the calibration found it (a chin rest)",
               "For a head-fixed setup (a chin rest, a bite bar): the head is where the rig puts it, as the eye "
               "model's calibration found it (sideways, up, and the roll of the line between the eyes), the same "
               "every frame. What the eyes see moving (the head shifting in the chin rest) is the slip, added to it.",
               "PLUGINS-SPEC 8.12 part 4, decisions 12, 16 and 17. oi/model/head's head (left_mm, up_mm, forward_mm, "
               "roll_deg: where the calibration found the head, from both eyes' places); without it, where the rig "
               "expects the head (the origin, level). Forward, yaw and pitch 0 (decision 11).");
    head_model_ = d.can_use<out::ModelHead>("Where the calibration found the head (its head); without it, level at the origin.");
    out_.declare(d);
  }

  void process(FrameSetContext& c) override {
    const auto head = c.models.get(head_model_);
    if (head != decoded_) {
      decoded_ = head;
      q_ = {.w = 1, .x = 0, .y = 0, .z = 0};
      p_ = {.x = 0, .y = 0, .z = 0};
      if (head && head->values.contains("head") && head->values["head"].is_object()) {
        const Json& h = head->values["head"];
        q_ = quaternion_from_euler_zyx({.z = 0, .y = 0, .x = h.value("roll_deg", 0.0)});
        p_ = {.x = h.value("forward_mm", 0.0), .y = -h.value("left_mm", 0.0), .z = -h.value("up_mm", 0.0)};  // left is -y, up is -z
      }
    }
    out_.write(c.sample, q_, p_);
  }

 private:
  HeadOuts out_;
  ModelIn head_model_;
  std::shared_ptr<const Model> decoded_;
  Quaternion q_{.w = 1, .x = 0, .y = 0, .z = 0};
  Vec3 p_{.x = 0, .y = 0, .z = 0};
};

// ---- head.sensor ----

class HeadSensorStage : public FrameSetStage {
 public:
  [[nodiscard]] std::string name() const override { return "head.sensor"; }

  void declare(Declarations& d) override {
    d.describe("Head, from a sensor", "The head in the world, from a tracker or the face",
               "For a head-free setup: where the head is and which way it's turned, this frame, in the world: facing "
               "straight ahead (the screen, squarely) is zero. From a headset's (or another tracker's) own tracking, "
               "its heading zeroed when the subject looks at the center target with the head at rest (Head "
               "reference, with a gaze calibration's Drift correction). From a camera that sees the face (a "
               "webcam), through where the rig says the camera is.",
               "PLUGINS-SPEC 8.11, 8.12 parts 3 and 4, decisions 16 and 17. A tracker: Rz(-heading at rest) times "
               "its pose, its position less the one at rest turned the same way (oi/model/head_reference, set by "
               "head.reference); pitch and roll stay relative to gravity. A camera: the face's pose (yaw 0 facing the "
               "camera) turned and moved by the camera's place in the rig (rig_camera). Not measured without "
               "either.");
    tracker_ = d.can_use<out::HeadTrackerPose>("A head tracker's pose (a headset's): its heading zeroed at rest.");
    camera_ = d.can_use<out::HeadCameraPose>("The face's pose from a camera (a webcam): through the camera's place.");
    rest_model_ = d.can_use<out::ModelHeadReference>("A tracker's heading and position at rest (head.reference).");
    d.reads_rig("The camera that sees the face: where it is (PLUGINS-SPEC 8.14).");
    out_.declare(d);
  }

  void process(FrameSetContext& c) override {
    SampleBlock& s = c.sample;
    const auto zero = c.models.get(rest_model_);
    if (zero != decoded_) decode(zero);
    Quaternion q;
    Vec3 p;
    if (const auto t = s.get(tracker_, 0); t.good()) {
      q = quaternion_product(heading_zero_, t->quaternion);
      p = rotate(heading_zero_, {.x = t->position.x - rest_.x, .y = t->position.y - rest_.y, .z = t->position.z - rest_.z});
    } else if (const auto f = s.get(camera_, 0); !(f.good() && from_camera(c.settings.rig(), *f, q, p))) {
      out_.not_measured(s);
      return;
    }
    out_.write(s, q, p);
  }

 private:
  void decode(const std::shared_ptr<const Model>& zero) {
    decoded_ = zero;
    heading_zero_ = {.w = 1, .x = 0, .y = 0, .z = 0};
    rest_ = {.x = 0, .y = 0, .z = 0};
    if (zero && zero->values.contains("yaw_deg")) {
      heading_zero_ = quaternion_from_euler_zyx({.z = -zero->values["yaw_deg"].get<double>(), .y = 0, .x = 0});
      if (const Json& r = zero->values["position_mm"]; r.is_array() && r.size() == 3) {
        rest_ = {.x = r[0].get<double>(), .y = r[1].get<double>(), .z = r[2].get<double>()};
      }
    }
  }

  /// The head in the world from the face's pose relative to the camera that sees it: the camera's
  /// place in the rig, facing the head. False when the rig has no such camera.
  static bool from_camera(const Rig& rig, const out::HeadCameraPose& c, Quaternion& q, Vec3& p) {
    const int cam = static_cast<int>(c.camera);
    if (!std::isfinite(c.camera) || cam < 0) return false;
    const Camera camera = rig_camera(rig.camera(cam));
    // The face's frame: x from the head toward the camera, z the image's down, y = z × x (the subject's
    // right, facing the camera); the face's pose in it, then the camera's in the rig.
    const Vec3 x = -camera.forward(), z = camera.down();
    if (!std::isfinite(x.x) || !std::isfinite(z.x)) return false;
    const Pose rig_from_face{.rotation = quaternion_from_axes(x, cross(z, x), z), .translation = camera.position()};
    const Pose head = rig_from_face * Pose{.rotation = c.quaternion, .translation = c.position};
    q = head.rotation;
    p = head.translation;
    return true;
  }

  In<out::HeadTrackerPose> tracker_;
  In<out::HeadCameraPose> camera_;
  HeadOuts out_;
  ModelIn rest_model_;
  std::shared_ptr<const Model> decoded_;
  Quaternion heading_zero_{.w = 1, .x = 0, .y = 0, .z = 0};
  Vec3 rest_{.x = 0, .y = 0, .z = 0};
};

// ---- head.reference ----

class HeadReferenceCalibration : public Calibration {
 public:
  [[nodiscard]] std::string name() const override { return "head.reference"; }

  void declare(Declarations& d) override {
    d.describe("Head reference", "A head tracker's heading and position at rest",
               "Sets where a head tracker's head is at rest (its heading and position), so the head in the world is "
               "zero facing straight ahead: when the subject looks at the center target with the head at rest, with "
               "a gaze calibration's Drift correction. Nothing about the head is fitted.",
               "PLUGINS-SPEC 8.11, 8.12 part 4, decision 16. The median heading and position of the tracker's pose "
               "over the run (joins any one_point procedure): oi/model/head, which head.sensor reads.");
    tracker_ = d.can_use<out::HeadTrackerPose>("A head tracker's pose (a headset's), at rest.");
    rest_model_ = d.provide<out::ModelHeadReference>("The head at rest: a tracker's heading and position, which head.sensor reads.");
  }

  [[nodiscard]] std::vector<ProcedureInfo> procedures(const SettingsSnapshot&) const override { return {}; }

  [[nodiscard]] bool joins(const std::string&, const std::string& procedure) const override {
    return procedure == "one_point";
  }

  /// The tracker's heading and position at rest, over the run's frames.
  FitResult fit(const std::string&, const std::vector<TaggedSample>& samples, const Models&,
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
      result.message = "no head tracker: no head reference to set";
      return result;
    }
    const double h = median(heading);
    double spread = 0;
    for (const double v : heading) spread = std::max(spread, std::abs(wrap180(v - h)));
    Model m;
    m.id = rest_model_.id();
    m.source = "reference";
    m.by = "head.reference";
    m.values = {{"yaw_deg", h}, {"position_mm", {median(x), median(y), median(z)}}};
    m.quality = {{"spread_deg", spread}, {"samples", heading.size()}};
    char buf[120];
    std::snprintf(buf, sizeof buf, "head at rest: heading %.1f° (it moved %.1f° while collecting)", h, spread);
    result.ok = true;
    result.message = buf;
    result.models.push_back(std::move(m));
    return result;
  }

  void apply(SampleBlock&, const Models&, const SettingsSnapshot&) override {}

 private:
  In<out::HeadTrackerPose> tracker_;
  ModelOut rest_model_;
};

}  // namespace

void register_head_stages() {
  auto& r = FrameSetStageRegistry::instance();
  r.add({"head.fixed", "The head where the rig and the calibration put it: a head-fixed setup (a chin rest).",
         [] { return std::make_unique<HeadFixedStage>(); }});
  r.add({"head.sensor", "The head in the world from a tracker or a camera on the face: a head-free setup.",
         [] { return std::make_unique<HeadSensorStage>(); }});
}

void register_head_reference_calibration() {
  CalibrationRegistry::instance().add(
      {"head.reference", "The head at rest: a tracker's heading and position, set with one target.",
       [] { return std::make_unique<HeadReferenceCalibration>(); }});
}

}  // namespace oi
