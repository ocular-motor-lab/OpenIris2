// Where an eye's globe is this frame (PLUGINS-SPEC 8.12 part 4): placed once per view (globe_setup), with the head and the slip every frame (globe_now), as every eye step reads it (GlobeOf, globe.hpp).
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
#include "openiris/euler.hpp"
#include "openiris/rig.hpp"
#include "openiris/stats.hpp"

namespace oi {

using Json = nlohmann::json;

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
  const char* key = eye_key(eye);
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
    if (default_eye == nullptr) out.eye.alpha_h = typical_alpha_h_deg(eye);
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
  if (!camera_from_globe(camera, out.in_head, out.camera, d)) return false;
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
  eye_model = d.can_use<out::EyeModel>(std::move(eye_model_note));
  head_model = d.can_use<out::HeadModel>("Where the eye is in the head, and where the head was (PLUGINS-SPEC 8.14).");
  position = d.can_use<out::HeadPosition>("The head this frame (oi.head.fixed, oi.head.sensor): where the globe is now.");
  orientation = d.can_use<out::HeadOrientation>("The head's orientation this frame.");
  slip = d.can_use<out::HeadSlip>("The slip predicted for this frame (oi.head.slip): the head moved against its cameras "
                                  "since the calibration.");
}

void GlobeOf::use_subject_eye(const SettingsSnapshot& settings, int eye) {
  const std::string key = subject_population_key(settings);
  if (!key.empty() && key != population_key_) {
    population_key_ = key;
    default_eye_ = population_of(settings).typical_eye(eye);
    has_default_eye_ = true;
    camera_ = -2;  // the globe is set up again
  }
}

const GlobeInView& GlobeOf::operator()(const ViewContext& v, const GlobeInputs& in) {
  use_subject_eye(v.settings, index(v.eye()));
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
  if (rig != rig_ || model != model_ || head_model != head_model_ || camera != camera_ || eye != eye_) {
    eye_ = eye;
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

}  // namespace oi
