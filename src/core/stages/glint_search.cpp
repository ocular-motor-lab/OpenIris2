#include "openiris/glint_search.hpp"

#include <algorithm>
#include <cmath>

#include "openiris/eye_model.hpp"

namespace oi {

GlintSearchParams declare_glint_search(Settings& s, const std::string& prefix, const std::string& default_mode, const std::string& what, const std::string& label, const std::string& center,
                                       double default_radius_mm) {
  GlintSearchParams p;
  ParamDesc mode;
  mode.path = prefix + "search";
  mode.label = what + " search";
  mode.type = ParamType::Choice;
  mode.default_value = default_mode;
  mode.choices = {"model", "pupil", "anywhere"};
  mode.help = "Where it is looked for. model: around where the eye model puts it (a glint: the reflection of the rig's light nearest the eye on the cornea, the eye model's, "
              "or before a calibration the default eye's, where the head and the slip have put it; P4: from P1 and the pupil), within the search radius of it; where it puts none "
              "(beyond the cornea's edge, no light or camera pose in the rig), or finds nothing there (a head that moved since, a typical eye before a calibration), around the "
              "pupil. pupil: around the pupil. anywhere: in the whole region (P4: the whole pupil).";
  p.mode = Param<std::string>{s.declare(std::move(mode))};
  ParamDesc radius;
  radius.path = prefix + "search_radius";
  radius.label = what + " search radius";
  radius.type = ParamType::Double;
  radius.default_value = default_radius_mm;
  radius.min = 0.5;
  radius.max = 10.0;
  radius.units = "mm";
  radius.help = "How far from where the eye model predicts it (or from the pupil) it is looked for: wide enough for an eye far from typical or a head far from where the rig "
                "puts it, small enough to leave out the lit skin and the lens's reflections. In millimeters at the eye, as the globe in view scales them (the head's pose, "
                "the calibration's and the slip's); drawn on the image as a circle round where the model puts it, at the rig's scale.";
  radius.preview = Preview::circle_of(Preview::Size::Radius, center, Preview::kCyan, {}, label);
  p.radius = s.declare_per_eye_param<double>(std::move(radius));
  return p;
}

namespace {
/// How many millimeters a pixel is at the eye: the globe in view's (the head's pose, the calibration's, the slip's), else the rig's where it expects the eye. NaN: none.
double scale_at_eye(ViewContext& v, GlobeOf& globe, const GlobeInputs& head, const GlobeInView*& in_view) {
  const GlobeInView& g = globe(v, head);
  in_view = &g;
  double mm_per_px = g.known ? g.mm_per_px : kNaN;
  // Where nothing places the globe (no rig the cameras are known by), the rig's pixel size at the eye where it expects it, the typical place.
  if (!(mm_per_px > 0)) {
    if (const auto rig = v.settings.rig_ptr(); rig) mm_per_px = eye_view(rig->camera(v.info.camera), index(v.eye())).mm_per_px;
  }
  return mm_per_px;
}
}  // namespace

double eye_scale(ViewContext& v, GlobeOf& globe, const GlobeInputs& head) {
  const GlobeInView* in_view = nullptr;
  return scale_at_eye(v, globe, head, in_view);
}

double eye_scale(ViewContext& v, GlobeOf& globe, const GlobeInputs& head, const GlobeInView*& in_view) {
  return scale_at_eye(v, globe, head, in_view);
}

GlintSearch search_near(ViewContext& v, GlobeOf& globe, const GlobeInputs& head, const GlintSearchParams& params, Point pupil, Point predicted) {
  GlintSearch out;
  const std::string& mode = v.settings.get(params.mode);
  const GlobeInView* g = nullptr;
  const double mm_per_px = scale_at_eye(v, globe, head, g);
  out.mm_per_px = mm_per_px;
  if (mode == "anywhere") return out;
  const bool have_prediction = std::isfinite(predicted.x) && std::isfinite(predicted.y);
  const bool have_pupil = std::isfinite(pupil.x) && std::isfinite(pupil.y);
  if (!(mm_per_px > 0) || !(have_pupil || (mode == "model" && have_prediction))) return out;
  out.radius_px = v.settings.get(params.radius[index(v.eye())]) / mm_per_px;
  if (mode == "model" && have_prediction) {
    out.kind = GlintSearchKind::Model;
    out.center = out.predicted = predicted;
    out.prediction = Status::Good;
  } else {
    out.kind = GlintSearchKind::Pupil;
    out.center = pupil;
    if (mode == "model") out.prediction = Status::Failed;
  }
  return out;
}

GlintSearch glint_search(ViewContext& v, GlobeOf& globe, const GlobeInputs& head, const GlintSearchParams& params, Point pupil, std::span<const int> reaching) {
  GlintSearch out;
  const std::string& mode = v.settings.get(params.mode);
  const GlobeInView* in_view = nullptr;
  const double mm_per_px = scale_at_eye(v, globe, head, in_view);
  out.mm_per_px = mm_per_px;
  if (mode == "anywhere") return out;
  const GlobeInView& g = *in_view;
  // Nothing to look around, or no scale to say how far: the whole region, not a guess.
  if (!std::isfinite(pupil.x) || !std::isfinite(pupil.y) || !(mm_per_px > 0)) return out;
  out.kind = GlintSearchKind::Pupil;
  out.center = pupil;
  out.radius_px = v.settings.get(params.radius[index(v.eye())]) / mm_per_px;
  if (mode != "model") return out;
  // Where the rig's light nearest the eye puts its reflection (and every light that reaches the eye its own), on the eye in 3D whose pupil shows at `pupil`.
  Eye3D eye;
  if (g.in_3d && !g.lights.empty() && globe.eye_now(eye)) {
    LightGlints places;
    const bool predicted = predict_light_glints(eye, g, pupil, reaching, places) && std::isfinite(places.nearest.x);
    out.prediction = predicted ? Status::Good : Status::Failed;
    if (predicted) {
      out.kind = GlintSearchKind::Model;
      out.predicted = out.center = places.nearest;
      out.pattern = places.at;
      out.lights = places.lights;
    }
  }
  return out;
}

std::span<const int> LightsReaching::operator()(const std::shared_ptr<const Rig>& rig, int eye) {
  if (rig != rig_ || eye != eye_) {
    rig_ = rig;
    eye_ = eye;
    reaching_ = rig ? lights_reaching(rig->shared.lights, eye) : std::vector<int>{};
  }
  return reaching_;
}

bool predict_light_glints(const Eye3D& eye, const GlobeInView& g, Point pupil, std::span<const int> reaching, LightGlints& out) {
  out = {};
  Vec3 axis;
  if (g.lights.empty() || !eye_pupil_axis(eye, pupil.x, pupil.y, axis)) return false;
  out.lights = static_cast<int>(std::min<std::size_t>(g.lights.size(), out.at.size()));
  for (auto& p : out.at) p = {kNaN, kNaN};
  const Vec3* nearest = nullptr;
  for (const int k : reaching) {
    if (k < 0 || k >= out.lights) continue;
    const Vec3& l = g.lights[static_cast<std::size_t>(k)];
    if (!nearest || dot(l, l) < dot(*nearest, *nearest)) nearest = &l;
    Point at{kNaN, kNaN};
    if (!eye_glint(eye, axis, eye.rest_center + l, at.x, at.y)) at = {kNaN, kNaN};
    out.at[static_cast<std::size_t>(k)] = at;
  }
  if (nearest) eye_glint(eye, axis, eye.rest_center + *nearest, out.nearest.x, out.nearest.y);  // false: it keeps its NaN
  return true;
}

bool GlintPlacesOnImage::operator()(const SampleBlock& sample, int view, const SettingsSnapshot& settings, std::shared_ptr<const Rig> rig,
                                    std::shared_ptr<const Model> eye_model, std::shared_ptr<const Model> head_model, GlintPlaces& out) {
  out = {};
  if (!rig || view < 0 || view >= static_cast<int>(sample.info.views.size())) return false;
  int e = -1;
  for (int k = 0; k < kEyeCount; ++k) {
    if (sample.layout().view_of(static_cast<Eye>(k)) == view) e = k;
  }
  if (e < 0) return false;
  const int camera = sample.info.views[static_cast<std::size_t>(view)].camera;
  const auto approx = read_point_of_view(sample, out::PupilApproxCenter::kId, view);
  if (!approx || !std::isfinite(approx->x) || !std::isfinite(approx->y)) return false;
  out.pupil = *approx;
  globe_.use_subject_eye(settings, e);
  const GlobeInView& g = globe_(sample, rig, std::move(eye_model), std::move(head_model), e, camera, head_now(sample));
  out.mm_per_px = g.known ? g.mm_per_px : kNaN;
  if (!(out.mm_per_px > 0)) out.mm_per_px = eye_view(rig->camera(camera), e).mm_per_px;
  Eye3D eye;
  if (!g.in_3d || !globe_.eye_now(eye)) return false;
  return predict_light_glints(eye, g, out.pupil, reaching_(rig, e), out.lights);
}

}  // namespace oi
