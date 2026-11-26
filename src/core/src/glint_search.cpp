#include "openiris/glint_search.hpp"

#include <algorithm>
#include <cmath>

#include "openiris/eye_model.hpp"

namespace oi {

GlintSearchParams declare_glint_search(Settings& s, const std::string& prefix, const std::string& default_mode, const std::string& what, const std::string& center,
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
  radius.max = 40.0;
  radius.units = "mm";
  radius.help = "How far from where the eye model predicts it (or from the pupil) it is looked for: wide enough for an eye far from typical or a head far from where the rig "
                "puts it, small enough to leave out the lit skin and the lens's reflections. In millimeters at the eye, as the globe in view scales them (the head's pose, "
                "the calibration's and the slip's); drawn on the image as a circle round where the model puts it, at the rig's scale.";
  radius.preview = Preview::circle_of(Preview::Size::Radius, center);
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

GlintSearch search_near(ViewContext& v, GlobeOf& globe, const GlobeInputs& head, const GlintSearchParams& params, Point pupil, Point predicted) {
  GlintSearch out;
  const std::string& mode = v.settings.get(params.mode);
  if (mode == "anywhere") return out;
  const GlobeInView* g = nullptr;
  const double mm_per_px = scale_at_eye(v, globe, head, g);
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

GlintSearch glint_search(ViewContext& v, GlobeOf& globe, const GlobeInputs& head, const GlintSearchParams& params, Point pupil) {
  GlintSearch out;
  const std::string& mode = v.settings.get(params.mode);
  if (mode == "anywhere") return out;
  const GlobeInView* in_view = nullptr;
  const double mm_per_px = scale_at_eye(v, globe, head, in_view);
  const GlobeInView& g = *in_view;
  // Nothing to look around, or no scale to say how far: the whole region, not a guess.
  if (!std::isfinite(pupil.x) || !std::isfinite(pupil.y) || !(mm_per_px > 0)) return out;
  out.kind = GlintSearchKind::Pupil;
  out.center = pupil;
  out.radius_px = v.settings.get(params.radius[index(v.eye())]) / mm_per_px;
  if (mode != "model") return out;
  // Where the rig's light nearest the eye puts its reflection, on the eye in 3D whose pupil shows at `pupil`.
  const Vec3* light = nullptr;
  for (const Vec3& l : g.lights) {
    if (!light || dot(l, l) < dot(*light, *light)) light = &l;
  }
  Eye3D eye;
  if (g.in_3d && light && globe.eye_now(eye)) {
    Vec3 axis;
    const bool predicted = eye_pupil_axis(eye, pupil.x, pupil.y, axis) && eye_glint(eye, axis, eye.rest_center + *light, out.predicted.x, out.predicted.y);
    out.prediction = predicted ? Status::Good : Status::Failed;
    if (predicted) {
      out.kind = GlintSearchKind::Model;
      out.center = out.predicted;
      // Every light's reflection, for finding them together: the rig's lights in their own order.
      out.lights = static_cast<int>(std::min<std::size_t>(g.lights.size(), out.pattern.size()));
      for (int k = 0; k < out.lights; ++k) {
        Point at{kNaN, kNaN};
        if (!eye_glint(eye, axis, eye.rest_center + g.lights[static_cast<std::size_t>(k)], at.x, at.y)) at = {kNaN, kNaN};
        out.pattern[static_cast<std::size_t>(k)] = at;
      }
    } else {
      out.predicted = {kNaN, kNaN};
    }
  }
  return out;
}

}  // namespace oi
