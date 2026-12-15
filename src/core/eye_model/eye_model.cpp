// The eye model's odds and ends (PLUGINS-SPEC 8.5): the iris width the models and the settings give, a model's values as an eye, the eye seen orthographically, where a glint puts the globe. The geometry is declared in eye_model.hpp.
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
    if (const auto m = models.store_->get("oi/eye/model")) {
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
  return invert_2x2(a, b, c, d, deg_per_px);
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
  eye.pupil_decentration_h = eye.pupil_decentration_v = 0.0;
  if (v.contains("pupil_decentration_deg")) {  // fitted with P4: both, or the model is not read; none: the pupil is on the axis
    const Json& d = v["pupil_decentration_deg"];
    if (!d.is_object() || !d.contains("h") || !d.contains("v") || !d["h"].is_number() || !d["v"].is_number()) return false;
    eye.pupil_decentration_h = d["h"].get<double>();
    eye.pupil_decentration_v = d["v"].get<double>();
  }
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
  eye.camera.lens = {.known = true, .f = c["focal_px"].get<double>(),
                     .cx = center[0].get<double>(), .cy = center[1].get<double>()};
  return true;
}

EyeGeometry orthographic_view(const Eye3D& eye, double& mm_per_px) {
  EyeGeometry g;
  double distance = 0;
  (void)camera_from_globe(eye.camera, eye.rest_center, g.camera, distance);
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
    double sx = 0, sy = 0;
    if (!solve_2x2(a, b, cc, d, r.x, r.y, sx, sy)) return false;
    const Point step{-sx, -sy};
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
              {"center_px", {c.lens.cx, c.lens.cy}}}},
            {"iris_mm", eye.iris_mm}};
  if (std::isfinite(eye.iris_px)) v["iris_px"] = eye.iris_px;  // how the iris looks: what iris_mm comes from
  if (eye.pupil_decentration_h != 0.0 || eye.pupil_decentration_v != 0.0) {  // said, not hidden: where the pupil is off the axis P1 and P4 follow
    v["pupil_decentration_deg"] = {{"h", eye.pupil_decentration_h}, {"v", eye.pupil_decentration_v}};
  }
  if (const PupilSizeTerm& t = eye.pupil_size; t.fitted()) {
    v["pupil_size"] = {{"reference_mm", t.reference_mm},
                       {"shift", {t.shift[0], t.shift[1]}},
                       {"slope", {{t.slope[0][0], t.slope[0][1]}, {t.slope[1][0], t.slope[1][1]}}}};
  }
  v.update(eye_shape_json(eye.shape));
  return v;
}

}  // namespace oi
