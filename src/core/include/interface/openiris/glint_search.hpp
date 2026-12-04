// Where a glint is looked for (PLUGINS-SPEC 8.5.3; the PI, 2026-11-25): the same in every step that looks for one (the core's oi.glints.blob, which is P1 for P4
// too since 2026-11-26, and oi.p4.blob), with the same options. The eye model predicts the glint of the rig's nearest light on the cornea (`eye_glint`, the cornea's cap deciding
// whether there is one: tracking only, a fit has none) and the step looks within a search size of it; with no prediction (beyond the cap, no light, no camera
// pose) it looks around the pupil, within the same size. The size is in millimeters, as the eye is, turned into pixels by the scale the globe in view gives
// (`GlobeInView::mm_per_px`: the head's pose, the calibration's, the slip's), so a profile's setting means the same on every camera.
#pragma once

#include <array>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "openiris/globe.hpp"
#include "openiris/measures.hpp"
#include "openiris/pipeline.hpp"

namespace oi {

/// The two settings every step that looks for something near a place declares (`<prefix>search`, `<prefix>search_radius`): the core's oi.glints.blob and
/// oi.p4.blob (the PI, 2026-11-25: "the settings here are very inconsistent and unclear, window and search radius for P4 but not for P1").
struct GlintSearchParams {
  Param<std::string> mode;  ///< "model": around where the eye model predicts it, else (or if nothing is found there) around the pupil; "pupil": around the pupil; "anywhere": the eye's whole region (P4: the whole pupil).
  EyeParam<double> radius;  ///< mm, per eye: how far from the prediction (or the pupil) it is looked for. The Eyes tab draws it on the image (a circle round the prediction), as the other radii.
};
/// Declares them under `prefix` ("pipeline.glints.blob."), the same for every step; `default_mode` is the step's own for now: the core's oi.glints.blob looks around
/// the pupil (the P4 profiles say `model`), oi.p4.blob around the prediction. `what` names what is looked for ("Glint", "P4"): the settings are labeled "<what> search"
/// and "<what> search radius"; `center` is what the circle's preview is drawn round: a point output ("oi/p4/predicted") or kGlintSearchCenter (round each light's place, which the interface works out); `default_radius_mm` the radius to start from. The
/// prediction is a first try: a step that finds nothing there looks around the pupil too, within the same size. Not enough where the prediction is off by more than
/// the search is wide (a head that moved since, an eye far off the cameras' axis) and another bright blob is in the window: the core's stage, which the slip and the
/// eye's center are found from, keeps `pupil` until the lights' glints are found together, the arrangement matched to the blobs (PLUGINS-SPEC 8.5.3), which does not
/// take the other blob for P1.
[[nodiscard]] GlintSearchParams declare_glint_search(Settings& settings, const std::string& prefix, const std::string& default_mode, const std::string& what,
                                                     const std::string& label, const std::string& center, double default_radius_mm = 3.0);

enum class GlintSearchKind : std::uint8_t {
  Model,     ///< Around the model's prediction.
  Pupil,     ///< Around the pupil (no prediction: the mode says so, or there is none).
  Anywhere,  ///< Everywhere in the eye's region: the mode says so, or there is no pupil or no scale to look around.
};

struct GlintSearch {
  GlintSearchKind kind = GlintSearchKind::Anywhere;
  Point center{kNaN, kNaN};     ///< Model: the prediction; Pupil: the pupil's center; Anywhere: NaN.
  double radius_px = kNaN;      ///< The search size in pixels at the eye (NaN: Anywhere).
  Point predicted{kNaN, kNaN};  ///< The model's prediction for the rig's light nearest the eye, when it made one.
  /// The model's prediction for every light of the rig (the order the rig gives them: light k is slot k of the glints), NaN for a light it has no place for
  /// (beyond the cornea's edge, its reflection missing the camera) and for a light that doesn't reach this eye (lights_reaching): the arrangement the lights' glints are
  /// found together by (glint_pattern.hpp). `lights` counts the rig's.
  std::array<Point, kMaxLights> pattern{};
  int lights = 0;
  Status prediction = Status::NotMeasured;  ///< Good: predicted; Failed: the model could not (beyond the cornea's cap, the light's reflection misses the camera); NotMeasured: not asked or nothing to ask.
  /// How many millimeters a pixel is at the eye this frame (the globe in view's, else the rig's where it expects the eye; NaN: none): the scale every size a step
  /// has in mm turns into pixels by, with `px_at_eye`.
  double mm_per_px = kNaN;
};

/// The pixel size, in mm at the eye, the defaults of the sizes at the eye were made at (D523): the rendered source's camera, 6 µm pixels, an 8 mm lens, 59.6 mm to the
/// pupil. A default is the pixels it was times this (the largest glint 40 px, 1.788 mm); a profile's camera has its own scale, which is what the setting follows.
inline constexpr double kSizeDefaultsMmPerPx = 0.006 * 59.6 / 8.0;

/// A size at the eye in millimeters (a setting) in this view's pixels, by `mm_per_px` (GlintSearch::mm_per_px, eye_scale): NaN where there is no scale, which a
/// step reads as no limit, never as a guess.
[[nodiscard]] inline double px_at_eye(double mm, double mm_per_px) { return mm_per_px > 0 ? mm / mm_per_px : kNaN; }

/// How many millimeters a pixel is at the eye in `v` this frame: the globe in view's (the head's pose, the calibration's, the slip's), else the rig's where it expects
/// the eye; NaN when nothing says. For a step whose sizes are in mm and that looks for no glint (the pupil's).
[[nodiscard]] double eye_scale(ViewContext& v, GlobeOf& globe, const GlobeInputs& head);
/// The same, and the globe in view it came from (`in_view`, valid until the next call on `globe`), for a step that reads where the globe shows too.
[[nodiscard]] double eye_scale(ViewContext& v, GlobeOf& globe, const GlobeInputs& head, const GlobeInView*& in_view);

/// Where the eye in 3D `eye`, its pupil showing at `pupil` (px), puts the reflection of each of the globe's lights `g.lights`, in the rig's order (light k is the glints' slot
/// k): `at[k]` is NaN for a light it has no place for (beyond the cornea's edge, its reflection missing the camera) and for one that isn't in `reaching` (the indices of the
/// lights that reach this eye, lights_reaching: the others are not looked for); `nearest` is the place of the reaching light nearest the eye, the one a single search is
/// round. False when the pupil's axis can't be had (the pupil beyond the eye's pupil sphere).
struct LightGlints {
  std::array<Point, kMaxLights> at{};
  int lights = 0;
  Point nearest{kNaN, kNaN};
};
[[nodiscard]] bool predict_light_glints(const Eye3D& eye, const GlobeInView& g, Point pupil, std::span<const int> reaching, LightGlints& out);

/// The rig's lights that reach an eye (lights_reaching), kept between frames: worked out again only when the rig changes (a pointer compare), so a step reads it every
/// frame without allocating. One per step instance, as GlobeOf is.
class LightsReaching {
 public:
  /// The indices of the lights of `rig` that reach eye `eye`.
  [[nodiscard]] std::span<const int> operator()(const std::shared_ptr<const Rig>& rig, int eye);

 private:
  std::shared_ptr<const Rig> rig_;
  int eye_ = -1;
  std::vector<int> reaching_;
};

/// The name a glint search radius's circle preview takes for its center (Preview::circle_of): not an output but where the search is round, which the interface works out
/// (GlintPlacesOnImage): round each light's place when the search is by the model, else round the rough pupil.
inline constexpr const char* kGlintSearchCenter = "glint_search";

/// What an interface draws of where a glint is looked for (PLUGINS-SPEC 10: the overlay of kind `lights`, and the search radius's preview), worked out where it's drawn
/// from what the sample and the models already hold, as the glint stage works it out (glint_search), nothing of it in the sample: each light's place, and the pixel size.
struct GlintPlaces {
  LightGlints lights;
  Point pupil{kNaN, kNaN};  ///< The rough pupil center the places were worked out from, px.
  double mm_per_px = kNaN;  ///< At the eye: the globe in view's, else the rig's where it expects the eye.
};
/// One per view drawn: it keeps the globe's setup between frames (pointer compares on the rig and the models, as EyeModelOnImage).
class GlintPlacesOnImage {
 public:
  /// The places in `view` of `sample`, as the globe's eye puts them: the eye model `eye_model` (none before a calibration: the default eye of `settings`' subject), the head
  /// model, the head and the slip this frame. False when nothing places the eye (no rig lights or camera pose) or there is no rough pupil.
  bool operator()(const SampleBlock& sample, int view, const SettingsSnapshot& settings, std::shared_ptr<const Rig> rig, std::shared_ptr<const Model> eye_model,
                  std::shared_ptr<const Model> head_model, GlintPlaces& out);

 private:
  GlobeOf globe_;
  LightsReaching reaching_;
};

/// Where to look for a glint around `pupil` (px; NaN: no pupil found), as the settings say: the prediction needs the rig's lights that reach the eye (`reaching`) and
/// the camera's pose (GlobeOf), and the pixels need its scale; without them it is wider, never invented.
[[nodiscard]] GlintSearch glint_search(ViewContext& v, GlobeOf& globe, const GlobeInputs& head, const GlintSearchParams& params, Point pupil, std::span<const int> reaching);

/// The same search around a place the step already has (`predicted`: NaN when it has none, then around the pupil): the mode and the size in mm turned into pixels as
/// glint_search does, for what is not the light's reflection (P4, from P1 and the pupil). `anywhere` and no scale or place: the whole region.
[[nodiscard]] GlintSearch search_near(ViewContext& v, GlobeOf& globe, const GlobeInputs& head, const GlintSearchParams& params, Point pupil, Point predicted);

}  // namespace oi
