// eye.center (UI-SPEC 5.6, PLUGINS-SPEC 8.12): where the eye's center of rotation is in the image,
// every frame, from the pupil and the first glint. It moves when the eye moves against the camera
// (the head in a chin rest, goggles slipping on the head), not when the eye turns: it tracks the
// slip.
#include "openiris/calibration.hpp"
#include "openiris/eye_model.hpp"
#include "openiris/frameset.hpp"
#include "openiris/pipeline.hpp"
#include "openiris/rig.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace oi {

namespace {

/// A typical eye's k: the cornea's center 5.7 mm and the pupil 10.4 mm in front of the center of
/// rotation, so the center is the glint plus 5.7 / (10.4 − 5.7) times the pupil-to-glint vector.
constexpr double kTypicalK =
    EyePopulation::cornea_offset_mm / (EyePopulation::pupil_distance_mm - EyePopulation::cornea_offset_mm);

class EyeCenterStage : public Stage {
 public:
  [[nodiscard]] std::string name() const override { return "eye.center"; }

  void declare(Declarations& d) override {
    d.describe("Eye's center (slip)", "The eye's center in the image: the head or goggles slipping",
               "Where the eye's center of rotation is in the image, every frame. It moves when the eye moves against "
               "the camera (the head in a chin rest, goggles or a headset slipping on the head), not when the eye "
               "turns, so it tracks the slip. Needs the glints: with the pupil alone, a frame can't tell a slip from "
               "the eye turning.",
               "q = (1 + k) glint - k pupil, with the first glint (the one the 3D eye model's pupil-to-glint "
               "vector uses): when the eye turns, the pupil moves more than the glint, and k cancels the turn. Then "
               "scaled about the lens's center so it moves as the center's image does when the eye moves against "
               "the camera: a sphere's reflection moves less than the sphere when the light is near, and the center "
               "is 10.4 mm deeper than the pupil. Both from the rig (the camera's and the nearest light's distances) "
               "and a typical eye where the calibration found this eye, else where the rig says eyes usually are, in this "
               "view's camera (slip_geometry, eye_model.hpp); k is this eye's from the 3D eye model's grid "
               "(center_k) when it fitted one. Where it is is the center's image up to a constant (the lights' "
               "geometry); how it moves is the slip. Steady: the median of the centers over the window, what "
               "the 3D eye model follows the head with (PLUGINS-SPEC 8.12, part 2b). Not measured without a "
               "pupil or a glint; quality, the pupil's.");
    const std::string window = d.prefix() + "window";
    (void)d.settings().declare_double(
        window, 2000.0, 0.0, 30000.0, "ms",
        "How far back the steady center looks: the median of the centers over this long. Longer is steadier while "
        "the eye looks around, and follows a slip later. 0: this frame's center. Read when tracking starts.",
        false);
    pupil_ = d.require<out::PupilCenter>("The pupil's center.");
    glints_ = d.require<out::Glints>("The first glint.");
    eye_model_ = d.can_use<out::ModelEye>("This eye's k (center_k), when the 3D eye model's grid fitted it.");
    head_model_ = d.can_use<out::ModelHead>("Where the calibration found the eye (place_mm), else a typical head's.");
    cameras_ = d.require<out::ModelCamera>("The eye's camera and the lights: the rig's geometry for this eye (PLUGINS-SPEC 8.14).");
    d.reads_past_setting(window, "This eye's centers over the window, for the steady one.");
    d.uses("samples", "Every frame: the pupil and the first glint.");
    center_ = d.provide<out::EyeCenter>("The eye's center of rotation in the image, px, this frame's and steady.");
    d.overlay({.kind = OverlayMark::Kind::Cross, .output = "oi/eye/center", .field = "center", .color = 0xF472B6FFu,
               .label = "center"});
  }

  void process(ViewContext& v) override {
    const auto pupil = v.get(pupil_);
    if (!pupil.good()) {
      v.write(center_, pupil ? pupil.status() : Status::NotMeasured);
      return;
    }
    const auto glints = v.get(glints_);
    if (!glints.good() || glints->glints.count < 1) {
      v.write(center_, glints && !glints.good() ? glints.status() : Status::NotMeasured);
      return;
    }
    const Point center = eye_center_in_image(geometry_of(v), glints->glints.items[0].position, pupil->center);
    // Steady: the median over the window, this frame's included (at most kMedianSamples of the past,
    // evenly spread).
    xs_.clear();
    ys_.clear();
    xs_.push_back(center.x);
    ys_.push_back(center.y);
    const Past& past = v.past;
    const int stride = std::max(1, past.count() / kMedianSamples);
    for (int k = 1; k <= past.count(); k += stride) {
      const auto c = past.at(k)->get(center_, v.view);
      if (c.good()) {
        xs_.push_back(c->center.x);
        ys_.push_back(c->center.y);
      }
    }
    v.set(center_, {.center = center, .steady = {median(xs_), median(ys_)}}, Status::Good, pupil.header->quality);
  }

 private:
  static constexpr int kMedianSamples = 200;  // the steady center's median uses at most this many of the past

  static double median(std::vector<double>& v) {
    const auto mid = v.begin() + static_cast<std::ptrdiff_t>(v.size() / 2);
    std::nth_element(v.begin(), mid, v.end());
    return *mid;
  }

  /// The rig's geometry for this eye, and its k: the eye model's when its grid fitted one. Worked
  /// out again only when the cameras' model or the models change (a pointer compare otherwise).
  const SlipGeometry& geometry_of(ViewContext& v) {
    auto rig = rig_of(v.models, cameras_);
    const auto model = v.models.get(eye_model_);
    const auto head = v.models.get(head_model_);
    if (rig == decoded_rig_ && model.get() == decoded_model_.get() && head.get() == decoded_head_.get() &&
        v.info.camera == decoded_camera_) {
      return geometry_;
    }
    decoded_rig_ = std::move(rig);
    decoded_model_ = model;
    decoded_head_ = head;
    decoded_camera_ = v.info.camera;
    double fitted = kNaN;
    const char* key = v.eye() == Eye::Left ? "left" : "right";
    if (model && model->values.contains(key) && model->values[key].contains("center_k")) {
      fitted = model->values[key]["center_k"].get<double>();
    }
    geometry_ = {};
    if (v.info.camera >= 0) {
      // This view's camera; the eye where the calibration found it, else where a typical head's is
      // (as head.slip and the eye model take it, PLUGINS-SPEC 8.12 part 4, 8.14).
      EyeView view = eye_view_in(*decoded_rig_, index(v.eye()), v.info.camera);
      if (head) (void)model_eye_place(head->values, index(v.eye()), view.usual);
      geometry_ = slip_geometry(view, decoded_rig_->camera(v.info.camera).lights, fitted);
    } else {
      geometry_.k = std::isfinite(fitted) && fitted > 0 ? fitted : kTypicalK;
    }
    return geometry_;
  }

  In<out::PupilCenter> pupil_;
  In<out::Glints> glints_;
  Out<out::EyeCenter> center_;
  ModelIn eye_model_, head_model_, cameras_;
  std::shared_ptr<const Rig> decoded_rig_;
  std::shared_ptr<const Model> decoded_model_, decoded_head_;
  int decoded_camera_ = -2;
  SlipGeometry geometry_;
  std::vector<double> xs_, ys_;
};

}  // namespace

void register_eye_center_stages() {
  static bool done = false;
  if (done) return;
  done = true;
  StageRegistry::instance().add({"eye.center", "Where the eye's center is in the image: the head or goggles slipping.",
                                 [] { return std::make_unique<EyeCenterStage>(); }});
}

}  // namespace oi
