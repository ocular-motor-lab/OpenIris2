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
// The world is SPEC 9.2's: the head's axes at its reference (x forward, y left, z up), the origin
// midway between where the rig says the eyes usually are.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <optional>
#include <vector>

#include "openiris/calibration.hpp"
#include "openiris/eye_model.hpp"
#include "openiris/frameset.hpp"
#include "openiris/head_angles.hpp"
#include "openiris/pipeline.hpp"
#include "openiris/rig.hpp"

namespace oi {

using Json = nlohmann::json;

namespace {


double median_of(std::vector<double> v) {
  if (v.empty()) return kNaN;
  const auto mid = v.begin() + static_cast<std::ptrdiff_t>(v.size() / 2);
  std::nth_element(v.begin(), mid, v.end());
  return *mid;
}

/// Where a rotation's forward axis points about up: right-hand, + to the left (deg).
double heading_of(const Quaternion& q) {
  const Vec3 f = rotate(q, {.x = 1, .y = 0, .z = 0});
  return std::atan2(f.y, f.x) * kDegPerRad;
}

double wrap180(double deg) { return std::remainder(deg, 360.0); }

void write_head(SampleBlock& s, const Out<out::HeadOrientation>& orientation, const Out<out::HeadPosition>& position,
                const Quaternion& q, const Vec3& p) {
  s.set(orientation, 0, {.quaternion = q, .euler = euler_zyx_from_quaternion(q)}, Status::Good);
  s.set(position, 0, {.position = p}, Status::Good);
}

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
    orientation_ = d.provide<out::HeadOrientation>("The head's orientation in the world.");
    position_ = d.provide<out::HeadPosition>("The point between the eyes in the world, mm.");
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
        p_ = {.x = h.value("forward_mm", 0.0), .y = h.value("left_mm", 0.0), .z = h.value("up_mm", 0.0)};
      }
    }
    write_head(c.sample, orientation_, position_, q_, p_);
  }

 private:
  Out<out::HeadOrientation> orientation_;
  Out<out::HeadPosition> position_;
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
    orientation_ = d.provide<out::HeadOrientation>("The head's orientation in the world.");
    position_ = d.provide<out::HeadPosition>("The point between the eyes in the world, mm.");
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
      s.write(orientation_, 0, Status::NotMeasured);
      s.write(position_, 0, Status::NotMeasured);
      return;
    }
    write_head(s, orientation_, position_, q, p);
  }

 private:
  void decode(const std::shared_ptr<const Model>& zero) {
    decoded_ = zero;
    heading_zero_ = {.w = 1, .x = 0, .y = 0, .z = 0};
    rest_ = {.x = 0, .y = 0, .z = 0};
    if (zero && zero->values.contains("yaw_deg")) {
      heading_zero_ = quaternion_about_z(-zero->values["yaw_deg"].get<double>());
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
    // The face's frame: x from the head toward the camera, z the image's up, y = z × x; the face's
    // pose in it, then the camera's in the rig.
    const Vec3 x = -camera.forward(), z = -camera.down();
    if (!std::isfinite(x.x) || !std::isfinite(z.x)) return false;
    const Pose rig_from_face{.rotation = quaternion_from_axes(x, cross(z, x), z), .translation = camera.position()};
    const Pose head = rig_from_face * Pose{.rotation = c.quaternion, .translation = c.position};
    q = head.rotation;
    p = head.translation;
    return true;
  }

  In<out::HeadTrackerPose> tracker_;
  In<out::HeadCameraPose> camera_;
  Out<out::HeadOrientation> orientation_;
  Out<out::HeadPosition> position_;
  ModelIn rest_model_;
  std::shared_ptr<const Model> decoded_;
  Quaternion heading_zero_{.w = 1, .x = 0, .y = 0, .z = 0};
  Vec3 rest_{.x = 0, .y = 0, .z = 0};
};

// ---- head.slip ----

class HeadSlipStage : public FrameSetStage {
 public:
  [[nodiscard]] std::string name() const override { return "head.slip"; }

  void declare(Declarations& d) override {
    d.describe("Slip estimator", "How far the head moved against its cameras since calibration",
               "How far the head has moved against its cameras since the 3D eye model was calibrated: a head "
               "drifting in a chin rest, goggles or a headset slipping on the head. From where each eye's center is "
               "in its image (worked out from the pupil and the first glint) against where it was while the "
               "calibration collected. It is slow by design: the median over the last couple of seconds, worked out "
               "from the frames before and given for this one, so the eye model's gaze follows a drift or a slip, "
               "not a fast head movement (a head sensor gives that). Needs the glints (or a step that gives each eye's "
               "center, as the DPI plugin's does), and an eye model calibrated with the rig's camera poses.",
               "PLUGINS-SPEC 8.12 parts 2b and 4, decisions 14 and 15. Before the eyes, from the frames before. Each "
               "eye's center in its image: q = (1 + k) glint - k pupil with the first glint (the one the 3D eye "
               "model's pupil-to-glint vector uses), mapped about the lens's center so it moves as the center's image "
               "does when the eye moves against the camera (slip_geometry, eye_center_in_image; k from the eye's "
               "shape, with the rig). Its steady value: the median over `window` of the earlier frames' (at most "
               "200 of them, evenly spread). Then each eye's place moved along its camera's line of sight at the "
               "head's distance (eye_center_from_image), against where the model's center_seen_px puts it; the two "
               "eyes' moves as one (head_move_from_eyes: left, up, roll), one eye's alone with the roll held; none in "
               "the window: the last slip, held. When a step of the profile gives each eye's center (oi/eye/center: "
               "the DPI plugin's, from P1 and P4, as its calibration kept where it saw it), those are used in place "
               "of q. What moved, from the rig: the head (cameras on the world) or the cameras (on the head). "
               "Flagged beyond `range`.");
    range_ = Param<double>{d.settings().declare_double(
        d.prefix() + "range", 3.0, 0.1, 20, "mm",
        "How far an eye may move since calibration before it's flagged (beyond): gaze still follows, but calibrating "
        "again is better.")};
    const std::string window = d.prefix() + "window";
    (void)d.settings().declare_double(
        window, 2000.0, 100.0, 30000.0, "ms",
        "How slow the slip is: the median of each eye's center over this long. Longer is steadier while the eyes look "
        "around, and follows a slip later. Read when tracking starts.", Live::Idle);
    d.reads_past_setting(window, "The frames before: each eye's pupil and first glint, for its center over the window.");
    pupil_ = d.reads_from_past<out::PupilCenter>("Each eye's pupil center in the frames before.", true);
    glints_ = d.reads_from_past<out::Glints>("Each eye's first glint in the frames before.", true);
    center_ = d.reads_from_past<out::EyeCenter>(
        "Each eye's center in its image, when a step of the profile gives it (the DPI plugin's, from P1 and P4): the "
        "slip is then worked out from these, and the pupil and the glint are left alone.");
    eye_model_ = d.require<out::ModelEye>("Where each eye's center was while the calibration collected (center_seen_px).");
    head_model_ = d.require<out::ModelHead>("Where the calibration found each eye (place_mm).");
    d.reads_rig("Each eye's camera's pose and the lights, for the eyes' places (PLUGINS-SPEC 8.14).");
    slip_ = d.provide<out::HeadSlip>("How far the head has moved against its cameras since calibration, for this frame.");
  }

  void reset() override {
    have_ = false;
    held_roll_ = 0.0;
    model_ = nullptr;
    head_model_now_ = nullptr;
    rig_ = nullptr;
  }

  void process(FrameSetContext& c) override {
    auto model = c.models.get(eye_model_);
    auto head = c.models.get(head_model_);
    auto rig = c.settings.rig_ptr();
    if (model != model_ || head != head_model_now_) {  // a new calibration: the head is where it was then
      have_ = false;
      held_roll_ = 0.0;
    }
    std::array<std::optional<Vec3>, kEyeCount> moved;
    double quality = 1.0;
    const int count = c.past.count();
    if (count > 0) {
      const SampleBlock& newest = *c.past.at(1);
      if (model != model_ || head != head_model_now_ || rig != rig_) decode(newest, rig, model, head);
      const int stride = std::max(1, count / kMedianSamples);
      for (int e = 0; on_ && e < kEyeCount; ++e) {
        const auto i = static_cast<std::size_t>(e);
        const int view = seen_[i] ? newest.layout().view_of(static_cast<Eye>(e)) : -1;
        if (view < 0) continue;
        // This eye's center in each earlier frame (the newest first), and the median of them: the steady one.
        xs_.clear();
        ys_.clear();
        double newest_quality = kNaN;
        for (int k = 1; k <= count; k += stride) {
          const SampleBlock& before = *c.past.at(k);
          Point center;
          double center_quality = kNaN;
          if (given_) {  // a step gives it (the DPI plugin's): the same one the calibration kept as where it saw it
            const auto given = before.get(center_, view);
            if (!given.good()) continue;
            center = given->center;
            center_quality = static_cast<double>(given.header->quality);
          } else {
            const auto pupil = before.get(pupil_, view);
            if (!pupil.good()) continue;
            const auto glints = before.get(glints_, view);
            if (!glints.good() || glints->glints.count < 1) continue;
            center = eye_center_in_image(geometry_[i], glints->glints.items[0].position, pupil->center);
            center_quality = static_cast<double>(pupil.header->quality);
          }
          if (xs_.empty()) newest_quality = center_quality;
          xs_.push_back(center.x);
          ys_.push_back(center.y);
        }
        Vec3 now;
        if (xs_.empty() || !eye_center_from_image(eye_camera_[i], median_of(xs_), median_of(ys_), places_[i].x, now)) continue;
        moved[i] = Vec3{.x = 0, .y = now.y - then_[i].y, .z = now.z - then_[i].z};
        if (std::isfinite(newest_quality)) quality = std::min(quality, newest_quality);
      }
    }
    HeadMove m;
    if (on_ && head_move_from_eyes(places_, moved, held_roll_, m)) {
      if (moved[0] && moved[1]) held_roll_ = m.roll_deg;
      last_ = m;
      have_ = true;
      last_quality_ = quality;
    }
    if (!on_ || !have_) {
      c.sample.write(slip_, 0, Status::NotMeasured);
      return;
    }
    const EyePlaces now = moved_places(places_, last_);
    double farthest = 0;
    for (std::size_t i = 0; i < kEyeCount; ++i) {
      if (seen_[i]) farthest = std::max(farthest, std::hypot(now[i].y - places_[i].y, now[i].z - places_[i].z));
    }
    c.sample.set(slip_, 0,
                 {.left = last_.left_mm,
                  .up = last_.up_mm,
                  .roll = last_.roll_deg,
                  .moved = farthest,
                  .what = cameras_on_head_ ? kCameras : kHead,
                  .range = farthest > c.settings.get(range_) ? kBeyond : kWithin},
                 Status::Good, last_quality_);
  }

 private:
  static constexpr Label kWithin = 0, kBeyond = 1;  // oi/head/slip's range
  static constexpr Label kHead = 0, kCameras = 1;   // and what moved

  /// Where the calibration found each eye, and where its center seen then puts it, through each
  /// camera's pose: worked out again when the cameras' model or the eye model change.
  void decode(const SampleBlock& s, const std::shared_ptr<const Rig>& rig, const std::shared_ptr<const Model>& model,
              const std::shared_ptr<const Model>& head) {
    model_ = model;
    head_model_now_ = head;
    rig_ = rig;
    given_ = s.layout().input_entry(center_.producer(), center_.input()) != nullptr;
    on_ = false;
    cameras_on_head_ = false;
    seen_ = {};
    places_ = usual_eye_places();
    if (!model || !head) return;
    for (int e = 0; e < kEyeCount; ++e) {
      const auto i = static_cast<std::size_t>(e);
      const bool placed = model_eye_place(head->values, e, places_[i]);
      const char* key = e == 0 ? "left" : "right";
      const Json& ev = model->values.contains(key) ? model->values[key] : Json::object();
      ModelEye m;
      EyeView first;
      if (!model_eye(ev, m) || !placed || !ev.contains("center_seen_px") || !eye_view_of(s, *rig, e, first) ||
          !first.rig_camera.lens.known) {
        continue;
      }
      // As the eye model follows it: the eye where the calibration found it, through the rig's pinhole.
      EyeView view = eye_view(rig->camera(first.camera), places_[i]);
      view.camera = first.camera;
      const SlipGeometry geometry = slip_geometry(view, rig->camera(view.camera).lights, m.eye.shape);
      if (!geometry.exact) continue;
      const Json& seen = ev["center_seen_px"];
      if (!eye_center_from_image(view.rig_camera, seen.value("x", kNaN), seen.value("y", kNaN), places_[i].x, then_[i])) {
        continue;
      }
      eye_camera_[i] = view.rig_camera;
      geometry_[i] = geometry;
      // Every followed eye's camera on the head: they slipped; any on the world: the head moved.
      cameras_on_head_ = (!on_ || cameras_on_head_) && rig->camera(view.camera).head_fixed;
      seen_[i] = true;
      on_ = true;
    }
  }

  static constexpr int kMedianSamples = 200;  // the steady center's median uses at most this many of the past

  Param<double> range_;
  In<out::PupilCenter> pupil_;
  In<out::Glints> glints_;
  In<out::EyeCenter> center_;
  Out<out::HeadSlip> slip_;
  ModelIn eye_model_, head_model_;
  std::shared_ptr<const Model> model_, head_model_now_;
  std::shared_ptr<const Rig> rig_;
  bool given_ = false;            // a step of the profile gives each eye's center (oi/eye/center), not worked out here
  bool on_ = false;               // some eye can be followed
  bool cameras_on_head_ = false;  // the followed eyes' cameras are fixed to the head
  EyePlaces places_{};            // where the calibration found the eyes (else the rig's)
  std::array<bool, kEyeCount> seen_{};
  std::array<Vec3, kEyeCount> then_{};  // where each eye's center seen puts it
  std::array<Camera, kEyeCount> eye_camera_{};  // each followed eye's, the rig's
  std::array<SlipGeometry, kEyeCount> geometry_{};  // how each followed eye's pupil and glint give its center
  std::vector<double> xs_, ys_;                     // one eye's centers over the window, for their median
  HeadMove last_;                 // the last slip measured: held through frames with no eye's center
  bool have_ = false;
  double held_roll_ = 0.0;        // the roll when both eyes were last seen
  double last_quality_ = 1.0;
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
    const double h = median_of(heading);
    double spread = 0;
    for (const double v : heading) spread = std::max(spread, std::abs(wrap180(v - h)));
    Model m;
    m.id = rest_model_.id();
    m.source = "reference";
    m.by = "head.reference";
    m.values = {{"yaw_deg", h}, {"position_mm", {median_of(x), median_of(y), median_of(z)}}};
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
  r.add({"head.slip", "The slip estimator: how far the head moved against its cameras since calibration.",
         [] { return std::make_unique<HeadSlipStage>(); }});
}

void register_head_reference_calibration() {
  CalibrationRegistry::instance().add(
      {"head.reference", "The head at rest: a tracker's heading and position, set with one target.",
       [] { return std::make_unique<HeadReferenceCalibration>(); }});
}

}  // namespace oi
