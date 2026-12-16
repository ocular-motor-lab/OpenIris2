// The eye model's joint fit (PLUGINS-SPEC 8.5.3): the eyes that best show a calibration's observations with what is
// known of them beforehand (maximum a posteriori), through the camera, each parameter with a prior. The numbers of
// the fit, apart from the calibration that gathers the frames and keeps the model (calibration_eye.cpp).
#pragma once

#include <nlohmann/json.hpp>

#include <array>
#include <cmath>
#include <optional>
#include <utility>
#include <vector>

#include "openiris/eye_model.hpp"
#include "openiris/prior_fit.hpp"
#include "openiris/eye_places.hpp"
#include "openiris/eye_population.hpp"
#include "openiris/rig.hpp"
#include "openiris/settings.hpp"

namespace oi {

using Json = nlohmann::json;

namespace eye_fit {

/// One target's medians for one eye: the pupil, the first glint, and this eye's line of sight to it. A run that moved the pupil's size gives each
/// target as several (the frames of its smaller, middle and larger pupils), which share the one target's weight.
struct Observation {
  double h = 0, v = 0;          // the target as this eye sees it: Fick, deg, in the head's axes
  double x = kNaN, y = kNaN;    // the pupil, px
  double gx = kNaN, gy = kNaN;  // the first glint, px; NaN: none
  Target at;                    // the target as shown, from the point between the eyes
  double d = kNaN;              // the pupil's apparent diameter, mm at the rig's scale at the eye; NaN: not measured
  double weight = 1.0;          // 1 over the number of observations the target gave
  int target = 0;               // which target (the unit that is left out), as the run numbered it
  double p4x = kNaN, p4y = kNaN;  // P4 (the fourth Purkinje image), px: its median over the target's frames; NaN: none (P4 not in the pipeline, or not seen)
  [[nodiscard]] bool glint() const { return std::isfinite(gx) && std::isfinite(gy); }
  [[nodiscard]] bool p4() const { return std::isfinite(p4x) && std::isfinite(p4y); }
};

/// The eye's priors (PLUGINS-SPEC 8.5.3, 8.5.4): the subject's population, the eye's parts as fractions of its radius
/// with a mean and a width each, and how far the head may be from where the rig puts it (the rig's tolerance), which
/// with the eyes' distance gives the widths on one eye's place, forward, left and up (mm): marginal over the head's
/// pose, a head tilted or turned moving one eye up or down, nearer or farther.
struct Priors {
  EyePopulation pop;
  HeadTolerance head;  // the rig's: the width of each of the head's six dimensions (0 holds it)
  double depth = 0.0, left = 10.0, up = 10.0;  // one eye's place, marginal over the head's pose (by-hand placement's)
  /// What a calibration knew of the eyes' distance (its posterior: the value and its spread, mm), in place of the
  /// population's: a correction's prior (PLUGINS-SPEC 8.11).
  struct Known {
    double mean_mm = 0.0, sd_mm = 0.0;
  };
  std::optional<Known> eye_distance_known;
};

/// What a fit starts from and may move, in the head's frame.
struct FitStart {
  Eye3D eye;            // where it starts
  Vec3 place;           // the center's prior: where the rig, the head model or the model in effect has the eye
  double alpha_h = 0;   // alpha's prior, horizontal (nasal), deg
  bool shape = false;   // the size, alpha and, with glints, the cornea move: a grid
  bool pupil_term = false;  // the pupil's size term moves too (the run moved the pupil's size); else it is held where `eye` has it
  bool vector = false;  // gaze from the pupil-to-glint vector
  std::vector<Vec3> lights;  // where the glints are from
  /// The rig gives its lights; without them a light at the camera is taken, and where its glint
  /// shows is off by an amount the fit finds (the glints' offset), so only how they move counts.
  bool lights_known = false;
  Point glint_offset{0.0, 0.0};  // px, where it starts
  /// P4, which the eye shows with parameters of its own (eye_p4::shown): where each target gave it is a residual of the fit, its parameters part of it, each with
  /// the prior eye_p4::parameters gave it. Empty: P4 is not in the fit.
  std::vector<PriorParameter> p4_parameters;
  [[nodiscard]] bool with_p4() const { return !p4_parameters.empty(); }
};

struct FitEnd {
  Eye3D eye;
  Json fitted = Json::array();  // what the data gave more than half of
  Json priors = Json::object();  // each parameter that moved: its value, its prior, its spread, the data's share
  Json rejected = Json::array();  // what the fit left out as an outlier: which input, at which target, how far (px) from the model's
  Point glint_offset{0.0, 0.0};  // px: what the glints seen are off where the light taken puts them
  std::vector<double> p4_values;  // P4's parameters as fitted, in the order eye_p4::parameters gave them (their reports are in `priors`)
  /// With the head's wander (`HeadFit::wander`): how far each target's displacement had this eye from where the head's pose puts it (the head's frame, mm),
  /// by target (the run's numbering); empty when the head did not wander.
  std::vector<Vec3> shifts;
};

/// What a joint fit of the eyes seen says of the head (PLUGINS-SPEC 8.5.3): each of its parameters' value, prior and spread.
struct HeadFit {
  Json priors = Json::object();
  /// The head's wander between targets, when the fit let it (each target its own displacement, shared by the eyes, the rig's tolerance for the width of its
  /// prior): how many targets, and for y and z (mm) and roll (deg) the displacements' rms and the tolerance.
  Json wander = Json::object();
  double eye_distance_mm = kNaN;  // the eyes' distance as fitted, both eyes seen
};

/// An eye of a joint fit: where it starts, and what it saw.
struct FitJob {
  FitStart start;
  std::vector<Observation> obs;
};

/// One eye of a procedure that fits the eyes together: what it saw and where it starts (`FitJob`), and what the procedure
/// keeps of it between preparing the fit and writing the model.
struct EyeJob : FitJob {
  bool active = false;  // it has what the fit needs
  Vec3 here;            // where the eye is in the rig, as the fit has it
  EyeView view;
  FitEnd end;
  bool placed = false;
  Eye3D in_effect;      // the model in effect's eye, in this fit's head's frame
  Json was = Json::object();
  bool from_model = false, by_hand = false;
  double drift = kNaN;
};

/// The priors of a fit: the rig's tolerance on the head, how variable its positioning may be (PLUGINS-SPEC 8.11), one variability.
/// A calibration ignores its depth: with one camera on each eye the depth can't be told from the eyes' distance, so the calibration's
/// depth is the reference (0) and the eyes' distance is measured at it. (A calibration with another way to tell it, more than one
/// camera on an eye or a measured eyes' distance, would not force it: none of today's does.) A correction (one target with a model in
/// effect) uses the tolerance as it is: the calibration knows the eyes' distance, so the eyes' size tells how far the head has moved.
[[nodiscard]] Priors priors(const SettingsSnapshot& s, bool correcting = false);

/// The eyes that best show the observations with what's known of them beforehand (maximum a posteriori): the pupil
/// at each target, and the first glint where it shows, of each eye in `jobs` (null: not in the fit), **together**
/// (PLUGINS-SPEC 8.5.3): the head with all its six dimensions, each a deviation from where the rig puts it with the rig's
/// tolerance for a width (0 holds it), and the eyes' distance as a multiple `ι` of the eyes' radius, so the head's geometry
/// has the eyes' size for its one scale: a wrong distance to the camera scales them together. Each eye's center is the head's
/// pose applied to (its place's depth and height, ±ι R̄ / 2 to its side). Then each eye's own: the radius, the pupil's distance,
/// the cornea's center and radius over it, the vertical-to-horizontal ratio, alpha and the glints' offset. Not the iris: the camera's
/// calibration and the rig give the scale; if they're off, the eyes fitted are bigger or farther than they are, and their gaze
/// the same (the PI, 2026-11-23). False when the observations can't be shown from where the eyes start.
bool fit_eyes(const std::array<const FitJob*, kEyeCount>& jobs, const Priors& pr, std::array<FitEnd, kEyeCount>& outs, HeadFit& head_out);

/// Fits the eyes of `jobs` together (`fit_eyes`), each aimed again from where the fit puts it, with its own direction to every
/// target from there (the parallax), until they settle. False when the first fit can't be made; later ones leave the last.
bool fit_jobs(std::array<EyeJob, kEyeCount>& jobs, const Priors& pr, const Pose& head, double distance, HeadFit& head_fit);

/// The line of sight (head frame) for an eye's input on a sample, through the eye as `eye` has it
/// (the camera where it is now): from the pupil, or with `glints` the pupil-to-glint vector.
/// False when there's no input, or no eye shows it; `status` says which.
/// `offset`: what the glints seen are off where the light taken puts them (FitEnd).
bool gaze_of(const Eye3D& eye, const std::vector<Vec3>& lights, bool glints, const Point& offset, double px, double py, double gx, double gy, double diameter_mm, Vec3& axis);

/// The camera that sees eye `e` as a fit starts from it, in the frame of the head at `head`: the
/// rig's (its lens never fitted: PLUGINS-SPEC 8.14).
Camera camera_for(const EyeView& view, const Pose& head);

/// The lights that reach eye `eye` (the rig's, reaching_lights: the set the glint step searches for), in the frame of the head at `head`; none: a light at the camera.
[[nodiscard]] std::vector<Vec3> lights_for(const Rig& rig, int eye, const EyeView& view, const Pose& head, const Camera& camera);

/// The eye of the model in effect for eye `e` (the head's frame as its calibration found it), if
/// it has one on the same input.
bool model_in_effect(const std::shared_ptr<const Model>& current, int e, Eye3D& eye, bool& glints);

/// One eye's values: the eye (head frame), the lights its glints are from (the same frame), its
/// input, the iris width it was made with, what was fitted and each prior's report.
[[nodiscard]] Json eye_values(const Eye3D& eye, const std::vector<Vec3>& lights, const Point& glint_offset, bool glints, const Json& fitted, const Json& priors, const EyeCorners& corners, const Json& rejected = Json());

/// Gaze at each observation through `eye` (a fit's): the line of sight's Fick angles, NaN where
/// none.
std::vector<std::pair<double, double>> gaze_at(const Eye3D& eye, const std::vector<Vec3>& lights, bool glints, const Point& offset, const std::vector<Observation>& obs);

/// Each observation's target as the core worked it out for this eye (the rig's frame), in the axes
/// of the head at `head`: before the fit has found where the eye is.
void turn_into_head(std::vector<Observation>& obs, const Pose& head);

/// Each observation's target as an eye at `place` sees it, on the screen at `distance`, in the frame
/// of the head at `head` (PLUGINS-SPEC 8.12, parts 3 and 5).
void aim(std::vector<Observation>& obs, const Vec3& place, double distance, const Pose& head);

/// The eye's priors (PLUGINS-SPEC 8.5.3, 8.5.4) from the subject's population and the rig's head tolerance.
[[nodiscard]] Priors make_priors(const EyePopulation& pop, const HeadTolerance& head);

}  // namespace eye_fit

}  // namespace oi
