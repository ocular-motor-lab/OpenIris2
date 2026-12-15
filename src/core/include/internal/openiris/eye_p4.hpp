// P4 in the eye model (docs/spec/P4-SPEC.md 9, PLUGINS-SPEC 8.5.3): what the eye model's fit and its gaze do with the fourth Purkinje image when P1 and P4
// are in the pipeline (the eye model's glints and P4 inputs both connected). The model itself, apart from the calibration that gathers the frames and keeps the model (calibration_eye.cpp) and the fit
// that moves its parameters (eye_model_fit.cpp).
//
// P1, the cornea's reflection of the light, and P4, the lens's back surface's reflection seen back out through the lens and the cornea, are the same kind of
// thing: the rig's light traced through the eye's surfaces and seen by the camera where they really are (`eye_purkinje`, the ray tracer the renderer draws with),
// so a head's move, a camera's place and a light's distance show in both as the optics make them. Gaze is the model run backwards on a frame: P1 and P4
// are two measurements, each weighted as the fit weights it, and the lights are not collimated, so a shift of the eye moves them by different amounts, as the
// model has it. The eye's shift across its camera's view is solved with the line of sight (four numbers from four).
#pragma once

#include <cmath>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "openiris/eye_model.hpp"
#include "openiris/eye_population.hpp"
#include "openiris/prior_fit.hpp"

namespace oi::eye_p4 {

using Json = nlohmann::json;

/// P1 and P4 on a frame, px (NaN: not seen): P1 is the center of the glints' pattern (with one light, its one reflection's center).
struct Seen {
  Point p1{kNaN, kNaN}, p4{kNaN, kNaN};
  [[nodiscard]] bool good() const { return std::isfinite(p1.x) && std::isfinite(p1.y) && std::isfinite(p4.x) && std::isfinite(p4.y); }
};

/// One target as P1 and P4 saw it: this eye's direction to it (what gaze should be there, deg, Fick, the subject's signs) and what they showed there, each
/// the median over the target's frames.
struct Target {
  double h = 0.0, v = 0.0;
  Seen seen;
  int target = -1;                          ///< as the run numbered it
  Vec3 shift{.x = 0.0, .y = 0.0, .z = 0.0};  ///< where the head's wander had the eye at this target against where it is placed (the head's frame, mm; the fit's)
};

/// The eye as P4's model sees it: the eye (in the head's frame, through its camera), where the lights are (the same frame), and what the glints seen are off
/// where the lights taken put them (px; the fit's glint offset, 0 with the rig's lights).
struct Placed {
  const Eye3D& eye;
  const std::vector<Vec3>& lights;
  Point glint_offset{0.0, 0.0};
};

/// How well a frame's P1 and P4 are measured, px: the weight of a frame's gaze solve (`gaze`). The fit's own weights are the model's, one for the pupil, P1 and P4
/// alike (a target's fixation and the head are not known to a tenth of a pixel).
constexpr double kNoisePx = 0.1;

/// How wide the prior on the lens's back radius is, as a share of its mean: the number is where what the cornea and the pupil do not explain of P4 − P1 goes (the
/// lens's thickness and its depth would say the same, and the data cannot tell them apart), so it is wide, not a spread of lenses.
constexpr double kLensBackSd = 0.3;

/// P4's parameter in a grid's joint fit, for a subject of `population`: the lens's back radius as a share of the eye's size, centered on the population's, with
/// the width `kLensBackSd`. The rest of the lens (thickness, front radius, indices) is the population's at the eye's size, and its front is where the cornea shows
/// the pupil the fit has.
[[nodiscard]] std::vector<PriorParameter> parameters(const EyePopulation& population);

/// Where P4 shows with the fit's eye when the pupil's axis is `axis`, the light(s) at `lights` (the eye's frame) and the parameters are `parameters` (as
/// `parameters()` gave them, fitted): false when the lens gives no P4 or the camera doesn't see it (the fit steps back).
bool shown(const EyePopulation& population, const Eye3D& eye, const std::vector<Vec3>& lights, const Vec3& axis, const std::vector<double>& parameters, Point& p4);

/// P4's part of the eye's model after a grid's joint fit, written to `values` (kept under the eye's `p4`): from the fitted eye and its fitted `parameters`,
/// and what each target showed, so what the model leaves at the targets is said. False: not fitted (`message` says why).
bool settle(const EyePopulation& population, const Placed& eye, const std::vector<double>& parameters, const std::vector<Target>& targets, Json& values,
            std::string& message);

/// P4's part of the eye's model with one target or by hand (by hand: one, the frame placed on, its direction from the pupil): the lens of the eye model in effect
/// (`previous`: its values; null when none: an average eye, `population`'s kind of eye) and what the model leaves of P1 and P4 at the targets, said and not taken up:
/// a target sets nothing in P4. False: not placed (`message` says why).
bool place(const std::vector<Target>& targets, const Placed& eye, const EyePopulation& population, const Json& previous, Json& values, std::string& message);

/// How wide the prior on the eye's shift is, mm across its camera's view (a normal prior of the fit's kind: the data move it as far as they are sure of). Wide,
/// like the rig's tolerance on one eye's place (`Priors::left` and `up`, 10 mm): it keeps the solve well-posed and says nothing of how far a head is likely to move.
constexpr double kShiftPriorMm = 10.0;

/// What a frame's P1 and P4 say: the line of sight and where the eye is against where it was placed.
struct Solved {
  double h = 0.0, v = 0.0;  ///< The line of sight, deg (Fick, the subject's signs).
  /// How far the eye is from `Placed::eye`, across its camera's view (mm): `right` along the camera's image's x, `down` along its y. Not the depth: along the
  /// camera's line of sight the image shows a shift only as a change of size.
  Point shift_mm{0.0, 0.0};
  Point shift_spread_mm{0.0, 0.0};  ///< How far each of the two is known (the posterior's standard deviation).
};

/// Gaze from P1 and P4 on a frame with the model's `values`, the eye as placed on this frame: the line of sight and the eye's shift from there that make the model
/// show P1 and P4 as seen, weighted `kNoisePx` each. False: not measured.
bool gaze(const Seen& seen, const Placed& eye, const Json& values, Solved& out);

/// Where P1 and P4 put the eye's center in the image, for an eye of shape `shape` (the one the fit gives), as oi.eye.center does (which the slip estimator uses
/// when a step gives it): what a fit keeps as where it saw the center (center_seen_px), so the slip compares like with like. False when the lens gives no P4.
bool center(const Seen& seen, const EyeShape& shape, const EyePopulation& population, Point& c);

}  // namespace oi::eye_p4
