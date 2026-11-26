// The slip estimator, `head.slip` (PLUGINS-SPEC 8.12 parts 2b and 4, UI-SPEC 5.6): how far the head has
// moved against its cameras since the 3D eye model was calibrated (a head drifting in a chin rest, goggles
// slipping on the head), from where each eye's center is in its image. One frame-set step, before the eyes,
// from the frames before: it works each eye's center out from the pupil and the first glint (or reads a
// plugin's own, oi/eye/center), takes its median over its window, and combines the two eyes into one move
// (left, up, roll). The head's pose steps are in stages_head.cpp; the formulas are slip_geometry and
// eye_center_in_image (slip.hpp), the two-eye combination head_move_from_eyes (eye_places.hpp).
#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <string>
#include <vector>

#include "openiris/calibration.hpp"
#include "openiris/eye_model.hpp"
#include "openiris/frameset.hpp"
#include "openiris/pipeline.hpp"
#include "openiris/rig.hpp"
#include "openiris/slip.hpp"

namespace oi {

using Json = nlohmann::json;

namespace {

double median_of(std::vector<double> v) {
  if (v.empty()) return kNaN;
  const auto mid = v.begin() + static_cast<std::ptrdiff_t>(v.size() / 2);
  std::nth_element(v.begin(), mid, v.end());
  return *mid;
}

class SlipEstimatorStage : public FrameSetStage {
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

}  // namespace

void register_slip_estimator_stages() {
  FrameSetStageRegistry::instance().add(
      {"head.slip", "The slip estimator: how far the head moved against its cameras since calibration.",
       [] { return std::make_unique<SlipEstimatorStage>(); }});
}

}  // namespace oi
