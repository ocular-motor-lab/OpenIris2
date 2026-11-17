// eye.center (UI-SPEC 5.6, PLUGINS-SPEC 8.12): where the eye's center of rotation is in the image,
// every frame, from the pupil and the first glint. It moves when the eye moves against the camera
// (the head in a chin rest, goggles slipping on the head), not when the eye turns: it tracks the
// slip.
#include "openiris/calibration.hpp"
#include "openiris/eye_model.hpp"
#include "openiris/frameset.hpp"
#include "openiris/pipeline.hpp"
#include "openiris/rig.hpp"

#include <cmath>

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
               "and a typical eye (slip_geometry, eye_model.hpp); k is this eye's from the 3D eye model's grid "
               "(center_k) when it fitted one. Where it is is the center's image up to a constant (the lights' "
               "geometry); how it moves is the slip. Not measured without a pupil or a glint; quality, the "
               "pupil's.");
    pupil_ = d.require<out::PupilCenter>("The pupil's center.");
    glints_ = d.require<out::Glints>("The first glint.");
    d.reads_model("oi/model/eye", "This eye's k (center_k), when the 3D eye model's grid fitted it.");
    d.uses("samples", "Every frame: the pupil and the first glint.");
    center_ = d.provide<out::EyeCenter>("The eye's center of rotation in the image, px.");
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
    const Geometry& geo = geometry_of(v);
    const double k = geo.slip.k;
    const Point g = glints->glints.items[0].position;
    const Point p = pupil->center;
    // q doesn't move when the eye turns; scaled about the lens's center, it moves as the center's
    // image does when the eye moves against the camera.
    const double qx = (1 + k) * g.x - k * p.x, qy = (1 + k) * g.y - k * p.y;
    v.set(center_,
          {.center = {geo.ax + (qx - geo.ax) * geo.slip.scale, geo.ay + (qy - geo.ay) * geo.slip.scale}},
          Status::Good, pupil.header->quality);
  }

 private:
  struct Geometry {
    SlipGeometry slip;
    double ax = 0, ay = 0;  ///< What the scale is about: the lens's center, when the rig gives the sensor's size.
  };

  /// The rig's geometry for this eye, and its k: the eye model's when its grid fitted one. Worked
  /// out again only when the settings or the model change (a pointer compare otherwise).
  const Geometry& geometry_of(ViewContext& v) {
    const auto model = v.models ? v.models->get("oi/model/eye") : nullptr;
    if (&v.settings == decoded_settings_ && model.get() == decoded_model_.get() && v.info.camera == decoded_camera_) {
      return geometry_;
    }
    decoded_settings_ = &v.settings;
    decoded_model_ = model;
    decoded_camera_ = v.info.camera;
    double fitted = kNaN;
    const char* key = v.eye() == Eye::Left ? "left" : "right";
    if (model && model->values.contains(key) && model->values[key].contains("center_k")) {
      fitted = model->values[key]["center_k"].get<double>();
    }
    EyeView view;
    geometry_ = {};
    if (eye_view_of(v.sample, v.settings, index(v.eye()), view)) {
      geometry_.slip = slip_geometry(view, rig_shared(v.settings).lights, fitted);
      if (view.pose.known) {
        geometry_.ax = view.pose.cx;
        geometry_.ay = view.pose.cy;
      }
    } else {
      geometry_.slip.k = std::isfinite(fitted) && fitted > 0 ? fitted : kTypicalK;
    }
    return geometry_;
  }

  In<out::PupilCenter> pupil_;
  In<out::Glints> glints_;
  Out<out::EyeCenter> center_;
  const SettingsSnapshot* decoded_settings_ = nullptr;
  std::shared_ptr<const Model> decoded_model_;
  int decoded_camera_ = -2;
  Geometry geometry_;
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
