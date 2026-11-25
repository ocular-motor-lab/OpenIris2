#include "openiris/glint_search.hpp"

#include <cmath>

#include "openiris/eye_model.hpp"

namespace oi {

GlintSearchParams declare_glint_search(Settings& s, const std::string& prefix, const std::string& default_mode) {
  GlintSearchParams p;
  p.mode = Param<std::string>{s.declare_choice(
      prefix + "search", default_mode, {"model", "pupil", "anywhere"},
      "Where a glint is looked for. model: around where the eye model puts the reflection of the rig's light nearest the eye on the cornea (the eye model's, or "
      "before a calibration the default eye's, where the head and the slip have put it), within search_radius of it; where it puts none (beyond the cornea's "
      "edge, no light or camera pose in the rig), or finds nothing there (a head that moved since, a typical eye before a calibration), around the pupil. pupil: around the pupil. anywhere: in the whole of the eye's region.")};
  p.radius = Param<double>{s.declare_double(
      prefix + "search_radius", 3.0, 0.5, 40.0, "mm",
      "How far from where the eye model predicts the glint (or from the pupil) a glint is looked for: wide enough for an eye far from typical or a head far from "
      "where the rig puts it, small enough to leave out the lit skin and the lens's reflections. In millimeters at the eye, as the globe in view scales them "
      "(the head's pose, the calibration's and the slip's).")};
  return p;
}

GlintSearch glint_search(ViewContext& v, GlobeOf& globe, const GlobeInputs& head, const GlintSearchParams& params, Point pupil) {
  GlintSearch out;
  const std::string& mode = v.settings.get(params.mode);
  if (mode == "anywhere") return out;
  const GlobeInView& g = globe(v, head);
  double mm_per_px = g.known ? g.mm_per_px : kNaN;
  // Where nothing places the globe (no rig the cameras are known by), the rig's pixel size at the eye where it expects it, the typical place.
  if (!(mm_per_px > 0)) {
    if (const auto rig = v.settings.rig_ptr(); rig) mm_per_px = eye_view(rig->camera(v.info.camera), index(v.eye())).mm_per_px;
  }
  // Nothing to look around, or no scale to say how far: the whole region, not a guess.
  if (!std::isfinite(pupil.x) || !std::isfinite(pupil.y) || !(mm_per_px > 0)) return out;
  out.kind = GlintSearchKind::Pupil;
  out.center = pupil;
  out.radius_px = v.settings.get(params.radius) / mm_per_px;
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
    } else {
      out.predicted = {kNaN, kNaN};
    }
  }
  return out;
}

}  // namespace oi
