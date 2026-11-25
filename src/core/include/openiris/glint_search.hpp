// Where a glint is looked for (PLUGINS-SPEC 8.5.3; the PI, 2026-11-25): the same in every step that looks for one (the core's glints.blob and DPI's
// glints.p1), with the same options. The eye model predicts the glint of the rig's nearest light on the cornea (`eye_glint`, the cornea's cap deciding
// whether there is one: tracking only, a fit has none) and the step looks within a search size of it; with no prediction (beyond the cap, no light, no camera
// pose) it looks around the pupil, within the same size. The size is in millimeters, as the eye is, turned into pixels by the scale the globe in view gives
// (`GlobeInView::mm_per_px`: the head's pose, the calibration's, the slip's), so a profile's setting means the same on every camera.
#pragma once

#include <string>

#include "openiris/globe.hpp"
#include "openiris/measures.hpp"
#include "openiris/pipeline.hpp"

namespace oi {

/// The two settings every step that looks for a glint declares (`<prefix>search`, `<prefix>search_radius`).
struct GlintSearchParams {
  Param<std::string> mode;  ///< "model": around the glint the eye model predicts, else (or if nothing is found there) around the pupil; "pupil": around the pupil; "anywhere": the eye's whole region.
  Param<double> radius;     ///< mm: how far from the prediction (or the pupil) a glint is looked for.
};
/// Declares them under `prefix` ("pipeline.glints.blob."), the same for every step; `default_mode` is the step's own for now: the core's glints.blob looks around
/// the pupil, DPI's glints.p1 around the prediction. The prediction is a first try: a step that finds nothing there looks around the pupil too, within the same
/// size. Not enough where the prediction is off by more than the search is wide (a head that moved since, an eye far off the cameras' axis) and another bright
/// blob is in the window: the core's stage, which the slip and the eye's center are found from, keeps `pupil` until the lights' glints are found together, the
/// arrangement matched to the blobs (PLUGINS-SPEC 8.5.3), which does not take the other blob for P1.
[[nodiscard]] GlintSearchParams declare_glint_search(Settings& settings, const std::string& prefix, const std::string& default_mode);

enum class GlintSearchKind : std::uint8_t {
  Model,     ///< Around the model's prediction.
  Pupil,     ///< Around the pupil (no prediction: the mode says so, or there is none).
  Anywhere,  ///< Everywhere in the eye's region: the mode says so, or there is no pupil or no scale to look around.
};

struct GlintSearch {
  GlintSearchKind kind = GlintSearchKind::Anywhere;
  Point center{kNaN, kNaN};     ///< Model: the prediction; Pupil: the pupil's center; Anywhere: NaN.
  double radius_px = kNaN;      ///< The search size in pixels at the eye (NaN: Anywhere).
  Point predicted{kNaN, kNaN};  ///< The model's prediction, when it made one.
  Status prediction = Status::NotMeasured;  ///< Good: predicted; Failed: the model could not (beyond the cornea's cap, the light's reflection misses the camera); NotMeasured: not asked or nothing to ask.
};

/// Where to look for a glint around `pupil` (px; NaN: no pupil found), as the settings say: the prediction needs the rig's light nearest the eye and
/// the camera's pose (GlobeOf), and the pixels need its scale; without them it is wider, never invented.
[[nodiscard]] GlintSearch glint_search(ViewContext& v, GlobeOf& globe, const GlobeInputs& head, const GlintSearchParams& params, Point pupil);

}  // namespace oi
