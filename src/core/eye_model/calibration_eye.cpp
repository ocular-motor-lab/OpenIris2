// The eye model (PLUGINS-SPEC 8.5): gaze from a model of the eye, calibrated with one target or
// several.
#include "openiris/eye_model.hpp"
#include "openiris/eye_population.hpp"
#include "openiris/globe.hpp"
#include "openiris/slip.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <functional>
#include <future>
#include <map>
#include <mutex>
#include <span>
#include <thread>
#include <vector>

#include "openiris/calibration.hpp"
#include "openiris/calibration_grid.hpp"
#include "openiris/commands.hpp"
#include "openiris/calibration_file.hpp"
#include "openiris/clock.hpp"
#include "openiris/eye_model_fit.hpp"
#include "openiris/eye_p4.hpp"
#include "openiris/euler.hpp"
#include "openiris/gaze_second_stage.hpp"
#include "openiris/glint_pattern.hpp"
#include "openiris/iris_fit.hpp"
#include "openiris/iris_limbus.hpp"
#include "openiris/log.hpp"
#include "openiris/prior_fit.hpp"
#include "openiris/calibration_run.hpp"
#include "openiris/rig.hpp"
#include "openiris/sample_codec.hpp"
#include "openiris/stats.hpp"

namespace oi {

using Json = nlohmann::json;
using namespace eye_fit;

namespace {

// ---- The calibration ----

/// A model placed by hand (PLUGINS-SPEC 8.8.1): it lists what the person set.
bool placed_by_hand(const Json& eye_values) { return eye_values.is_object() && eye_values.contains("placed"); }

/// The model's eye was fitted by a grid (its size or alpha the data's), not placed by one target or
/// by hand alone.
bool grid_fitted(const Json& eye_values) {
  const Json f = eye_values.value("fitted", Json::array());
  return std::find(f.begin(), f.end(), Json("pupil_distance")) != f.end() ||
         std::find(f.begin(), f.end(), Json("alpha")) != f.end();
}

/// How an eye's model was made (gaze_basis, PLUGINS-SPEC 8.8), from what its values say: placed by hand (by the
/// iris when placed from the eyes' movements), fitted by a grid, else an average eye placed by one target. Written
/// into the values once, with the model, as `basis`: the samples don't carry it.
const char* basis_of(const Json& eye_values) {
  if (placed_by_hand(eye_values)) return eye_values.value("placed_by", "") == "iris" ? gaze_basis::kByTheIris : gaze_basis::kByHand;
  return grid_fitted(eye_values) ? gaze_basis::kFitted : gaze_basis::kAverage;
}

/// The pupil and the first glint of an eye on a sample, px; the glint NaN when there's none. False
/// without a pupil; `tracked` says whether the eye's view had a frame.
bool pupil_and_glint(const SampleBlock& s, const In<out::PupilCenter>& center, const In<out::Glints>& glints_in, int eye,
                     double& px, double& py, double& gx, double& gy, bool& tracked) {
  const int view = s.layout().view_of(static_cast<Eye>(eye));
  tracked = view >= 0 && s.info.views[static_cast<std::size_t>(view)].tracked;
  gx = gy = kNaN;
  if (!tracked) return false;
  const auto c = s.get(center, view);
  if (!c.good() || std::isnan(c->center.x) || std::isnan(c->center.y)) return false;
  px = c->center.x;
  py = c->center.y;
  if (const auto g = s.get(glints_in, view)) {
    const Point first = first_glint(*g);
    gx = first.x;
    gy = first.y;
  }
  return true;
}

class EyeModelCalibration : public Calibration {
 public:
  EyeModelCalibration() = default;

  /// What it fits on and gives gaze from (PLUGINS-SPEC 8.10): the pipeline says, by what is connected to its inputs; no setting.
  /// The pupil alone; the pupil and the glints (the pupil-to-glint vector); the pupil, P1 and P4 (P1 is the glints' center, P4 needs it).
  enum class Mode { Pupil, PupilGlint, PupilGlintP4 };
  [[nodiscard]] Mode mode_of(const SampleLayout& layout) const {
    if (!layout.input_entry(glints_.producer(), glints_.input())) return Mode::Pupil;
    return layout.input_entry(p4_.producer(), p4_.input()) ? Mode::PupilGlintP4 : Mode::PupilGlint;
  }
  /// The mode of a run's frames (their layout is the pipeline's); the pupil alone when there are none.
  [[nodiscard]] Mode mode_of(const std::vector<TaggedSample>& samples) const {
    return samples.empty() || !samples.front().sample ? Mode::Pupil : mode_of(samples.front().sample->layout());
  }

  [[nodiscard]] std::vector<std::string> signal_points(const SettingsSnapshot&, const SampleLayout& layout) const override {
    switch (mode_of(layout)) {
      case Mode::PupilGlintP4: return {"P4 − P1", "P1", "P4", "pupil"};
      case Mode::PupilGlint: return {"pupil − glint", "pupil", "glint"};
      case Mode::Pupil: break;
    }
    return {"pupil"};
  }

  void read_signal_points(const SampleBlock& s, int eye, const SettingsSnapshot&, std::vector<double>& xy) const override {
    double px = kNaN, py = kNaN, gx = kNaN, gy = kNaN;
    bool tracked = false;
    if (!pupil_and_glint(s, center_, glints_, eye, px, py, gx, gy, tracked)) px = py = kNaN;
    const Mode mode = mode_of(s.layout());
    if (mode == Mode::PupilGlintP4) {
      eye_p4::Seen seen;
      xy.assign(6, kNaN);
      if (tracked && read_seen(s, eye, seen)) xy = {seen.p4.x - seen.p1.x, seen.p4.y - seen.p1.y, seen.p1.x, seen.p1.y, seen.p4.x, seen.p4.y};
      xy.push_back(px);
      xy.push_back(py);
      return;
    }
    if (mode == Mode::PupilGlint) {
      xy = {px - gx, py - gy, px, py, gx, gy};
      return;
    }
    xy = {px, py};
  }

  void declare(Declarations& d) override {
    d.describe("3D eye model", "Gaze from each eye in 3D: targets, or placed by hand",
               "Where each eye looks, from a model of the eye in 3D: its center in the head, the pupil turning on a "
               "sphere around it, the cornea in front, and the angle between the pupil's axis and the line of sight, "
               "seen through the camera's lens where the rig puts the camera. Starts from a typical eye where the rig "
               "says eyes are: one look at a target places it, and a grid of targets fits it to the subject, its "
               "error there its own. Each of its numbers has a prior (Calibration's eye priors): the eye's depth "
               "follows the rig's typed distances unless the data clearly say otherwise. After a grid, one target "
               "places it again and says how far off it was (the drift). Or Calibrate by hand, with no targets to "
               "look at: it holds the frame shown and draws the eye model on each eye, to drag until the drawn iris "
               "matches the iris (the globe's center and size, the cornea along the pupil's axis, alpha typed), and "
               "the eye's corners for the eyelids; if the subject looks at the zero position on that frame, say so. On the "
               "eye it draws the model where it has the eye on each frame: the globe's sphere with a grid fixed in the "
               "eye, which bends as the eye turns and turns with its torsion, the cornea's cap in dots, and the iris on "
               "its own plane as the cornea shows it, dotted where the limbus hides it; where the drawn iris is off the "
               "iris, the model is off.",
               "PLUGINS-SPEC 8.5.3. Per eye, in the head's frame as the calibration found it: the center of rotation, "
               "the shape (EyeShape: the pupil's distance, the cornea's center and radius), alpha (a turn fixed in "
               "the eye; the eye turned as Listing's law says, and by its measured torsion), and the camera as the "
               "model has it (the rig's pose and lens, a by-hand zero's turn, the lens's center when the rig doesn't "
               "give the sensor's size); the lights. The pupil through the camera's pinhole, exactly; back, the "
               "camera's ray meets the pupil's sphere. With glints in the pipeline, the pupil-to-glint vector: the first glint is "
               "the nearest light's reflection on the cornea, and gaze is solved each frame (Newton's method); with P1 and P4 "
               "both, the pupil, P1 and P4 in one fit, and gaze from P1 and P4. Each "
               "frame the camera where the head step and the slip put it (GlobeOf), the eye where it was. Fits: "
               "maximum a posteriori (fit_with_priors) on the pupil at each target and the first glint where it shows; "
               "not the iris: the camera's calibration and the rig give the scale. Each parameter with a prior "
               "(prior.*: the eye's depth and place across, its size, the cornea, alpha); fitted lists what the data "
               "gave more than half of, priors each parameter's value, prior, spread and the data's share. One "
               "target: the eye's center, the rest the model in effect's or the default's. A grid: the center, the "
               "size, alpha and, with glints, the cornea; its error at the targets is the model's own. By hand "
               "(PLUGINS-SPEC 8.8.1): calibration.place gives, for the frame calibration.start held, per eye the "
               "globe's center and the pixel size at the pupil (the globe's size, from the iris's width), the "
               "shape and alpha, and the eye's corners (PLUGINS-SPEC 24.10): the eye on the camera's ray through "
               "the center that far; with the zero, the camera turned about it so the pupil shows straight ahead. "
               "The model lists what the hand set (placed); gaze from it is labelled \"by hand\"; it replaces a "
               "grid's model. Placing starts from the last placement by hand, else from the "
               "first glint and the rig's nearest light, else the default eye looking straight ahead. Its overlay is "
               "the model itself (an eye mark, PLUGINS-SPEC 10): the interface draws it where it draws the frame, "
               "from what's already there, nothing of it in the sample: the eye model, placed as the head and the "
               "slip put it when following them (GlobeOf, head_now), turned as oi/eye/orientation says (the gaze "
               "given, the torsion included), on the image of the view its gaze is from "
               "(eye_in_image): the globe's outline, the exact ellipse the camera's pinhole makes of it "
               "(sphere_in_image); the grids fixed in the globe and the cornea (sphere_grid); the iris's edge as it "
               "shows, the limbus white to white (limbus_in_image, PLUGINS-SPEC 8.13), the arc the globe hides "
               "dotted. On the screen (PLUGINS-SPEC 8.5, GazeOnScreen): each eye's point is where the line of sight its angles give "
               "(oi/eye/angles, a kept second stage in them) meets the rig's screen, flat and square to straight ahead at "
               "rig.screen.distance, from the eye's place (the head model's, moved with the head when its camera is on the world, "
               "and by the slip), turned by the head's orientation: a head step's, else the head as the calibration found it "
               "(the fit turns the targets into that head's axes). Both eyes': the mean of the two. Not measured where the "
               "angles aren't, where a head step doesn't measure the head this frame, or where the line doesn't reach the "
               "screen's plane.");
    Settings& s = d.settings();
    second_stage_ = Param<std::string>{s.declare_choice(
        d.prefix() + "second_stage", "off", {"off", "linear", "quadratic"},
        "After a grid: off, and gaze is the model's own, its error at the targets with it. Linear or quadratic (quadratic has the crossed term "
        "h·v too): a ridge regression fitted on what the model leaves at the targets, which moves the model's gaze toward them; that is then "
        "the eye's gaze, and the model's own stays in the eye model's own angles. It removes a smooth, systematic error of the model across "
        "the range the targets covered, shrunk toward no correction, its penalty chosen by leaving each target out. It is kept for an eye "
        "only if its error on the targets left out is at least a tenth better than the model's; otherwise that eye's gaze is the model's, and "
        "the calibration says why. It holds its edge value beyond the range, and does not find what the model is missing.")};
    second_stage_lambda_ = Param<double>{s.declare_double(
        d.prefix() + "second_stage_lambda", 0.0, 0.0, 1e6, "",
        "The second stage's ridge penalty, on terms over 20°: 0 chosen by leaving each target out, else this one. A large one "
        "shrinks the correction toward none.")};
    second_stage_large_ = Param<double>{s.declare_double(
        d.prefix() + "second_stage_large", 1.0, 0.05, 20.0, "deg",
        "A second stage that adds more than this anywhere in the range the targets covered is said to be large: the model is wrong there.")};
    const TargetGridSettings grid = declare_target_grid(s, d.prefix(), TargetGridLimits{});
    targets_path_ = grid.targets_path;
    amplitude_path_ = grid.amplitude_path;
    aspect_path_ = grid.aspect_path;
    repeats_path_ = grid.repeats_path;
    repeats_ = grid.repeats;
    targets_ = grid.targets;
    amplitude_ = grid.amplitude;
    aspect_ = grid.aspect;
    settle_ = grid.settle;
    collect_ = grid.collect;
    center_ = d.require<out::PupilCenter>("Per eye.");
    glints_ = d.can_use<out::Glints>("Used when connected: the pupil-to-glint vector; with P4 also, P1.");
    p4_ = d.can_use<out::P4>("Used when connected, with the glints: the fourth Purkinje image, with P1 (oi/glints).");
    torsion_ = d.can_use<out::TorsionAngle>(
        "The third angle of the eye's orientation, when measured: the camera's, turned into the head's here.");
    iris_ = d.can_use<out::IrisSize>("By hand: the iris's width in the image, the pixel size to start from.");
    ellipse_ = d.can_use<out::PupilEllipse>(
        "From eye movements: the pupil's edge, where the iris starts, and how round it is (the reference moment).");
    size_ = d.can_use<out::PupilSize>(
        "The pupil's diameter: where its size shifts the pupil's center (the pupil-size term), told from the eye's offset when a calibration "
        "moves the pupil's size at each target (the calibration's background varying).");
    d.reads_rig("Each eye's camera, its lens and pose, and the lights: where to start from (PLUGINS-SPEC 8.14). The screen's "
                "distance, for the targets' directions and each eye's point on the screen.", true);
    eye_model_ = d.provide<out::EyeModel>("The eye's geometry, as the camera sees it.");
    head_model_ = d.provide<out::HeadModel>(
        "Where each eye is in the head, and where the head was, when a procedure finds where the eyes are "
        "(PLUGINS-SPEC 8.14).");
    torsion_model_ = d.provide<out::TorsionReference>(
        "Each eye's iris at zero torsion (PLUGINS-SPEC 8.5.1): the frame a procedure takes (by hand, its frame; from "
        "eye movements, its reference moment; at targets, the best at the center: both pupils steady and roundest), "
        "its iris, pupil and glints, and the pattern read on it through the eye model fitted.");
    torsion_one_path_ = d.prefix() + "torsion_with_one_target";
    torsion_one_ = Param<bool>{s.declare_bool(torsion_one_path_, false,
                                              "Drift correction (one target) also sets the torsion reference, from its best frame at "
                                              "the target; it always does when there's none. Off, a drift check keeps "
                                              "torsion's zero.")};
    follow_head_ = Param<bool>{s.declare_bool(
        d.prefix() + "follow_head", true,
        "Follow the head: when it moves against the cameras (in a chin rest, or goggles or a headset slipping), each "
        "eye's model moves with its globe, so gaze stays right: where the head step puts the head and the slip "
        "predicted for the frame (the Slip estimator step, which needs glints and the rig's sensor sizes) "
        "move the camera against the eye. Off: the model as calibrated; the slip is still measured and warned about.")};
    slip_ = d.can_use<out::HeadSlip>(
        "Following the head: how far it has moved against the cameras since calibration (oi.head.slip), for this frame. And the "
        "eyes moved against the screen, for their points on it.");
    position_ = d.can_use<out::HeadPosition>(
        "Following the head: where it is this frame (oi.head.fixed, oi.head.sensor): with its orientation and the slip, "
        "where each eye's globe is, so its model moves with it. And where each eye is against the screen, for its point on it.");
    angles_ = d.provide<out::EyeAngles>("The eye's Fick angles in the head, per eye, deg, and its Listing torsion: the model's gaze, moved by the second stage when one is fitted.");
    model_angles_ = d.provide<out::EyeModelAngles>("The eye model's own gaze, per eye, deg, before the second stage: the same as the eye's angles without one.");
    orientation_ = d.provide<out::EyeOrientation>("The eye's orientation in the head frame, a quaternion.");
    screen_ = d.provide<out::GazeScreenPoint>(
        "Per eye, where its line of sight (the eye's angles, the second stage in them when one is kept) from its place meets the rig's "
        "screen, mm from its center.");
    head_ = d.can_use<out::HeadOrientation>(
        "The head's orientation in the world (a head step's): with its position and the slip, where each eye's globe is "
        "this frame; and what turns each eye's line of sight toward the screen, for its point on it.");
    // On the eye, all the time (PLUGINS-SPEC 10): the model itself, in 3D (the PI: "a special new type
    // of overlay that is a 3D model with pose … It is important enough"; "it is never data"). The
    // interface draws it from the eye model and the gaze given, in one color, fine lines with no
    // shadow: the globe's outline and a grid fixed in it every 15° from the limbus back; the cornea's
    // cap, its sphere's part outside the globe's, every 30° in dots, each line going on from every
    // other globe line; the iris's edge (the limbus), the arc the globe hides dotted. No center (the PI: "not
    // useful").
    d.overlay({.kind = OverlayMark::Kind::Eye, .output = out::EyeOrientation::kId, .field = "quaternion",
               .color = 0xFFFFFFFFu, .model = out::EyeModel::kId, .follow = d.prefix() + "follow_head", .step = 15.0});
    both_.declare(d, true);
    std::vector<DeclaredProcedure> procedures;
    procedures.push_back({"one_point",
                 "Drift correction",
                 "One look at the center target.",
                 {{"oi/pupil/center", "At the target."},
                  {"oi/glints", "The pupil-to-glint vector, or P1 with P4.", false},
                  {"oi/p4", "With the glints: P4 and P1 as two measurements.", false}},
                 {{"oi/eye/model", "Where each eye is in the image; the rest kept, or typical values."},
                  {"oi/head/model", "Where each eye is in the head, and where the head was."}}});
    procedures.push_back({"grid",
                 "Start calibration",
                 "Targets on a grid (9 by default); the subject looks at each until it moves.",
                 {{"oi/pupil/center", "At each target."},
                  {"oi/glints", "The pupil-to-glint vector, or P1 with P4.", false},
                  {"oi/p4", "With the glints: P4 and P1 as two measurements.", false}},
                 {{"oi/eye/model", "The eye's geometry, fitted."},
                  {"oi/head/model", "Where each eye is in the head, and where the head was."}}});
    procedures.push_back({"by_hand",
                 "Calibrate by hand",
                 "The eye model placed by hand on the frame shown: no targets.",
                 {{"oi/pupil/center", "On the frame."},
                  {"oi/glints", "Where the cornea starts; with P4, P1.", false},
                  {"oi/p4", "With the glints: P4.", false},
                  {"oi/iris/size", "The pixel size to start from.", false},
                  {"oi/eyelids/landmarks", "Where the eye's corners start.", false}},
                 {{"oi/eye/model", "The eye model, as placed."},
                  {"oi/head/model", "Where each eye is in the head, and where the head was."}}});
    procedures.push_back({"movements",
                 "From eye movements",
                 "The eye model fitted from the eyes' own movements, by the iris: no targets, nothing asked of the subject.",
                 {{"oi/pupil/center", "On every frame."},
                  {"oi/pupil/ellipse", "The pupil's edge, where the iris starts, and how round it is."},
                  {"oi/glints", "Left out of the iris; where it starts.", false},
                  {"oi/eyelids/landmarks", "Where the eye's corners start.", false}},
                 {{"oi/eye/model", "Each globe where its iris unwraps the same on every frame, as placed by hand otherwise."},
                  {"oi/head/model", "Where each eye is in the head, and where the head was."}}});
    for (auto& p : procedures) {
      p.outputs.push_back({out::TorsionReference::kId,
                           p.id == "one_point" ? "Its best frame at the target, when there's none or the setting says so."
                                               : "Its frame, the iris read on it through the eye model fitted."});
      d.procedure(std::move(p));
    }
    // Promised (D546): the component (its ID, the stable outputs it gives, never to require more than the pupil's center: P4 is
    // one it can use) and, each by a mark of its own, its two procedures by targets. By hand and from eye movements stay changing.
    d.mark(Mark::Stable);
    d.mark_procedure("grid", Mark::Stable);
    d.mark_procedure("one_point", Mark::Stable);
  }

  [[nodiscard]] std::vector<ProcedureInfo> procedures(const SettingsSnapshot& s) const override {
    ProcedureInfo one;
    one.id = "one_point";
    // One target at the center: it places a typical eye while no eye model is in effect, then it
    // corrects the drift, with the model kept (UI-SPEC 12).
    one.name = kOneTargetCorrects;
    one.description = "Look at the center target, after the head has moved: each eye is placed where it is now, the rest "
                      "of the model is kept, and it says how far off gaze was and how far the head moved.";
    one.until_model = {eye_model_.id(), kOneTargetCalibrates,
                       "Look at the center target: a typical eye is placed on it."};
    one.targets = {{0.0, 0.0}};
    one.settle_seconds = s.get(settle_);
    one.collect_seconds = s.get(collect_);
    one.option = {torsion_one_path_, "Also set the torsion reference", out::TorsionReference::kId};
    ProcedureInfo grid;
    grid.id = "grid";
    grid.name = "Start calibration";  // the calibration (UI-SPEC 12): a grid of targets
    grid.description = "Look at each target until it moves.";
    grid.targets = calibration_targets(std::stoi(s.get(targets_)), s.get(amplitude_), aspect_ratio(s.get(aspect_)));
    grid.amplitude_setting = amplitude_path_;
    grid.aspect_setting = aspect_path_;
    grid.count_setting = targets_path_;
    grid.repeats = s.get(repeats_);
    grid.repeats_setting = repeats_path_;
    grid.settle_seconds = s.get(settle_);
    grid.collect_seconds = s.get(collect_);
    ProcedureInfo hand;
    hand.id = "by_hand";
    hand.name = "Calibrate by hand";
    hand.description = "Place the eye model on the frame shown: no targets.";
    hand.settle_seconds = 0;
    hand.collect_seconds = 0;
    hand.by_hand = true;
    ProcedureInfo moves;
    moves.id = "movements";
    moves.name = "From eye movements";
    moves.description = "Fits the eye model from the eyes' own movements as the frames come: no targets.";
    moves.settle_seconds = 0;
    moves.collect_seconds = 0;
    moves.refines = true;
    return {grid, one, hand, moves};  // the calibration first, then its drift correction (UI-SPEC 12)
  }

  FitResult fit(const std::string& procedure, const std::vector<TaggedSample>& samples, const Models& models,
                const SettingsSnapshot& s) override {
    const auto placed = models.get(head_model_);
    FitResult result;
    if (procedure == "by_hand" || procedure == "movements") {
      const bool by_iris = procedure == "movements";
      result = in_head(placed, [&](const Pose& head) { return fit_by_hand(samples, models, s, head, by_iris); });
    } else if (procedure == "one_point") {
      result = in_head(placed, [&](const Pose& head) { return fit_one_point(samples, models, s, head); });
    } else {
      result = in_head(placed, [&](const Pose& head) { return fit_grid(samples, models, s, head); });
    }
    if (result.ok) add_torsion_reference(procedure, samples, models, s, result);
    for (Model& m : result.models) {
      if (m.id != eye_model_.id()) continue;
      for (int e = 0; e < kEyeCount; ++e) {
        if (!m.values.contains(eye_key(e))) continue;
        m.values[eye_key(e)]["basis"] = basis_of(m.values[eye_key(e)]);
        // A second stage that adds a lot says the model is wrong, in the log too: once, here, since the fit may have run again for the head.
        if (procedure == "grid" && m.values[eye_key(e)].contains("second_stage") && m.values[eye_key(e)]["second_stage"].value("large", false)) {
          char said[160];
          std::snprintf(said, sizeof said, "%s: the second stage adds up to %.2f° in the range the targets covered: the model is wrong here",
                        eye_key(e), m.values[eye_key(e)]["second_stage"].value("max_correction_deg", 0.0));
          log_warning("eye_model", said);
        }
      }
    }
    return result;
  }

  /// The torsion reference with the eye model fitted (PLUGINS-SPEC 8.5.1): the frame the procedure
  /// takes, its iris, pupil and glints, and the pattern read on it through that eye model. One
  /// target sets it when there's none or torsion_with_one_target says so; otherwise the reference in
  /// effect stays, and the torsion step reads its frame again through the new eye model. None when no
  /// frame kept its cameras' images (a fit from a calibration record).
  void add_torsion_reference(const std::string& procedure, const std::vector<TaggedSample>& samples, const Models& models,
                             const SettingsSnapshot& s, FitResult& result) const {
    if (procedure == "one_point" && !s.get(torsion_one_) && models.get(torsion_model_)) return;
    const auto eye_model = std::find_if(result.models.begin(), result.models.end(), [&](const Model& m) { return m.id == eye_model_.id(); });
    if (eye_model == result.models.end()) return;
    const TaggedSample* frame = procedure == "by_hand" || procedure == "movements"
                                    ? (!samples.empty() && samples.front().cameras ? &samples.front() : nullptr)
                                    : steadiest_at_center(samples);
    if (!frame) return;
    Model m;
    m.id = torsion_model_.id();
    m.source = "fitted";
    m.by = eye_model->by;  // fitted with the eye model: the torsion step knows the pattern is this model's
    m.values = Json::object();
    for (int e = 0; e < kEyeCount; ++e) {
      if (!eye_model->values.contains(eye_key(e))) continue;
      if (Json v; torsion_frame(*frame, e, eye_model->values[eye_key(e)], v)) m.values[eye_key(e)] = std::move(v);
    }
    if (m.values.empty()) return;
    const std::int64_t at = frame->sample->info.source_position;
    result.message += "; the torsion reference from " +
                      (at >= 0 ? "the file's frame " + std::to_string(at)
                               : "frame " + std::to_string(frame->sample->info.frame_number));
    result.models.push_back(std::move(m));
  }

  /// Of the frames at the center target that kept their cameras' images, the one where both pupils
  /// are steady (no faster than the median between frames kept) and the less round of them roundest;
  /// only the eyes that saw the target count (PLUGINS-SPEC 20.4: monocular, both eyes, the frame is
  /// one eye's, and the other eye's reference is taken on it, covered).
  [[nodiscard]] const TaggedSample* steadiest_at_center(const std::vector<TaggedSample>& samples) const {
    struct Candidate {
      const TaggedSample* t;
      std::array<double, kEyeCount> round, speed;
    };
    std::vector<Candidate> c;
    std::array<Point, kEyeCount> last{Point{kNaN, kNaN}, Point{kNaN, kNaN}};
    std::array<std::uint64_t, kEyeCount> last_frame{};
    for (const auto& t : samples) {
      if (!t.cameras || !t.sample || std::abs(t.at.h) > 0.5 || std::abs(t.at.v) > 0.5) continue;
      Candidate k{&t, {kNaN, kNaN}, {kNaN, kNaN}};
      for (int e = 0; e < kEyeCount; ++e) {
        const auto i = static_cast<std::size_t>(e);
        const int v = t.sample->layout().view_of(static_cast<Eye>(e));
        if (v < 0 || !sees(t.seen_by, e)) continue;  // covered: not looking at it (PLUGINS-SPEC 20.4)
        const auto pc = t.sample->get(center_, v);
        const auto el = t.sample->get(ellipse_, v);
        if (!pc.good() || !el.good() || !(el->ellipse.major > 0)) continue;
        k.round[i] = el->ellipse.minor / el->ellipse.major;
        const std::uint64_t f = t.sample->info.frame_number;
        if (std::isfinite(last[i].x) && f > last_frame[i]) {
          k.speed[i] = std::hypot(pc->center.x - last[i].x, pc->center.y - last[i].y) / static_cast<double>(f - last_frame[i]);
        }
        last[i] = {pc->center.x, pc->center.y};
        last_frame[i] = f;
      }
      c.push_back(k);
    }
    std::array<double, kEyeCount> slow{};
    for (int e = 0; e < kEyeCount; ++e) {
      std::vector<double> v;
      for (const auto& k : c) {
        if (std::isfinite(k.speed[static_cast<std::size_t>(e)])) v.push_back(k.speed[static_cast<std::size_t>(e)]);
      }
      slow[static_cast<std::size_t>(e)] = std::numeric_limits<double>::infinity();
      if (!v.empty()) slow[static_cast<std::size_t>(e)] = median_in_place(v);
    }
    const TaggedSample* best = nullptr;
    double roundest = -1;
    for (const auto& k : c) {
      double least = std::numeric_limits<double>::infinity();
      bool any = false, steady = true;
      for (int e = 0; e < kEyeCount; ++e) {
        const auto i = static_cast<std::size_t>(e);
        if (!std::isfinite(k.round[i])) continue;
        any = true;
        least = std::min(least, k.round[i]);
        steady = steady && !(std::isfinite(k.speed[i]) && k.speed[i] > slow[i]);
      }
      if (any && steady && least > roundest) roundest = least, best = k.t;
    }
    return best;
  }

  /// How wide eye `e`'s iris looks on `frame`, found (find_limbus, PLUGINS-SPEC 8.13): on its camera's
  /// image kept with it, from the pupil's center, the limbus of the shape the eye model in effect gives
  /// it (turned by this frame's pupil), about as wide; else round and as wide
  /// as the typical width at the rig's pixel size; the glints masked as torsion masks them. False
  /// without the image, the pupil or its edge, or when the limbus doesn't show. `straight` is how wide
  /// it would look with the eye straight ahead (what `iris_px` is): the major axis found, over the
  /// expected's on this frame, times the expected's straight ahead, when it was found of the shape the
  /// eye model gives it; as found with no eye model (round expected); NaN when found only round where
  /// the eye model expects an ellipse (across, not along its longest axis: a turned eye's is
  /// foreshortened).
  bool limbus_on(const TaggedSample& frame, int e, const Models& models, const SettingsSnapshot& s, LimbusFound& out,
                 double& straight) const {
    out = LimbusFound{};
    straight = kNaN;
    if (!frame.sample || !frame.cameras) return false;
    const SampleBlock& sample = *frame.sample;
    const int v = sample.layout().view_of(static_cast<Eye>(e));
    if (v < 0 || !sample.info.views[static_cast<std::size_t>(v)].tracked) return false;
    const auto pc = sample.get(center_, v);
    const auto el = sample.get(ellipse_, v);
    if (!pc.good() || !el.good() || !(el->ellipse.major > 0)) return false;
    const int camera = sample.info.views[static_cast<std::size_t>(v)].camera;
    const HeldImage* image = nullptr;
    for (const auto& im : *frame.cameras) {
      if (im.camera == camera) image = &im;
    }
    if (!image || image->width <= 0 || image->gray.size() < static_cast<std::size_t>(image->width) * static_cast<std::size_t>(image->height)) {
      return false;
    }
    // Where the limbus should be: the eye model in effect's, turned by this pupil; else the typical
    // width at the rig's pixel size, its longest axis across.
    double expected = kNaN, axis = 0.0, aspect = 1.0, ahead = kNaN;
    Eye3D eye;
    Vec3 pupil_axis;
    if (has_eye_model(models, e) && eye_3d_from_model(models.get(eye_model_)->values[eye_key(e)], eye) &&
        eye_pupil_axis(eye, pc->center.x, pc->center.y, pupil_axis)) {
      Ellipse limbus;
      if (limbus_in_image(eye, eye_orientation(line_of_sight(pupil_axis, eye.alpha_h, eye.alpha_v, 0.0, eye.primary_pitch_deg), 0.0, eye.primary_pitch_deg), limbus) &&
          limbus.major > 0) {
        expected = limbus.major;
        axis = std::isnan(limbus.angle) ? 0.0 : limbus.angle;
        aspect = std::clamp(limbus.minor / limbus.major, 0.25, 1.0);
        ahead = iris_width_px(eye);
      }
    }
    if (!std::isfinite(expected)) {
      EyeView view;
      const auto rig = s.rig_ptr();
      if (eye_view_of(sample, *rig, e, view) && view.mm_per_px > 0) expected = population_of(s).iris_mm() / view.mm_per_px;
    }
    if (!(expected > 0)) return false;
    std::vector<IrisMask> masks;
    if (const auto g = sample.get(glints_, v); g.good()) {
      for (std::int32_t k = 0; k < g->glints.count; ++k) {
        const auto& it = g->glints.items[static_cast<std::size_t>(k)];
        if (std::isnan(it.position.x) || std::isnan(it.position.y)) continue;
        const double r = glint_radius(it.size) + 2;  // the torsion step's halo
        masks.push_back({.x = it.position.x, .y = it.position.y, .r2 = r * r});
      }
    }
    const GrayView gray{.data = image->gray.data(), .width = image->width, .height = image->height, .stride = image->width,
                        .x0 = image->roi.x, .y0 = image->roi.y};
    const double pupil_r = el->ellipse.major / 2;
    // From just past the pupil to six pupil radii or past the limbus expected: what's expected may be
    // far off (a rig of defaults, an eye model whose scale is), and the pupil sets a scale of its own.
    const double inner = 1.3 * pupil_r, outer = std::max(6.0 * pupil_r, 1.4 * expected / 2);
    if (!find_limbus(gray, {pc->center.x, pc->center.y}, inner, outer, axis, aspect, masks, out)) return false;
    if (!std::isfinite(ahead)) {
      straight = out.width_px;  // no eye gave a shape: round expected, found round
    } else if (std::abs(out.aspect - aspect) < 1e-9) {
      straight = out.width_px / expected * ahead;
    }
    return true;
  }

  /// Eye `e`'s torsion reference on `frame`, through the eye model's values `eye_values`: the iris
  /// (a square of its camera's image about the pupil, 1.3 iris radii each way), the pupil, its edge
  /// and the glints, and the pattern read on it (iris_fit.hpp's rings and angles, torsion's own).
  bool torsion_frame(const TaggedSample& frame, int e, const Json& eye_values, Json& out) const {
    const SampleBlock& s = *frame.sample;
    const int v = s.layout().view_of(static_cast<Eye>(e));
    if (v < 0 || !s.info.views[static_cast<std::size_t>(v)].tracked) return false;
    const auto pc = s.get(center_, v);
    const auto el = s.get(ellipse_, v);
    if (!pc.good() || !el.good() || !(el->ellipse.major > 0)) return false;
    const int camera = s.info.views[static_cast<std::size_t>(v)].camera;
    const HeldImage* image = nullptr;
    for (const auto& im : *frame.cameras) {
      if (im.camera == camera) image = &im;
    }
    Eye3D eye;
    if (!image || image->width <= 0 || !eye_3d_from_model(eye_values, eye)) return false;
    const double depth = dot(eye.rest_center - eye.camera.position(), eye.camera.forward());
    const double half = 1.3 * eye.iris_mm / 2 * eye.camera.lens.f / std::max(1.0, depth);
    const int x0 = std::max(image->roi.x, static_cast<int>(std::floor(pc->center.x - half)));
    const int y0 = std::max(image->roi.y, static_cast<int>(std::floor(pc->center.y - half)));
    const int x1 = std::min(image->roi.x + image->width, static_cast<int>(std::ceil(pc->center.x + half)));
    const int y1 = std::min(image->roi.y + image->height, static_cast<int>(std::ceil(pc->center.y + half)));
    if (x1 <= x0 || y1 <= y0) return false;
    const int w = x1 - x0, h = y1 - y0;
    std::vector<std::uint8_t> crop(static_cast<std::size_t>(w) * static_cast<std::size_t>(h));
    for (int y = 0; y < h; ++y) {
      const std::uint8_t* row = image->gray.data() + static_cast<std::ptrdiff_t>(y0 - image->roi.y + y) * image->width + (x0 - image->roi.x);
      std::copy(row, row + w, crop.begin() + static_cast<std::ptrdiff_t>(y) * w);
    }
    std::vector<IrisMask> masks;
    Json mask_json = Json::array();
    if (const auto g = s.get(glints_, v); g.good()) {
      for (std::int32_t k = 0; k < g->glints.count; ++k) {
        const auto& it = g->glints.items[static_cast<std::size_t>(k)];
        if (std::isnan(it.position.x) || std::isnan(it.position.y)) continue;
        const double r = glint_radius(it.size) + 2;  // the torsion step's halo
        masks.push_back({.x = it.position.x, .y = it.position.y, .r2 = r * r});
        mask_json.push_back({it.position.x, it.position.y, r * r});
      }
    }
    IrisPattern iris;
    iris.resize(kIrisFitRings, kIrisFitAngles);
    std::vector<float> pattern(iris.size(), std::numeric_limits<float>::quiet_NaN());
    const GrayView view{.data = crop.data(), .width = w, .height = h, .stride = w, .x0 = x0, .y0 = y0};
    const double pupil_r = el->ellipse.major / 2;
    if (!iris.read(eye, view, {pc->center.x, pc->center.y}, pupil_r, masks, pattern.data())) return false;
    Json p = Json::array();
    std::size_t seen = 0;
    for (const float x : pattern) {
      if (std::isfinite(x)) {
        p.push_back(x);
        ++seen;
      } else {
        p.push_back(nullptr);
      }
    }
    std::string pixels;
    append_base64(pixels, crop.data(), crop.size());
    out = {{"frame", s.info.frame_number},
           {"camera_frame", s.info.views[static_cast<std::size_t>(v)].frame_number},
           {"rings", kIrisFitRings},
           {"angles", kIrisFitAngles},
           {"pattern", std::move(p)},
           {"seen", static_cast<double>(seen) / static_cast<double>(pattern.size())},
           {"roundness", el->ellipse.minor / el->ellipse.major},
           {"pupil", {pc->center.x, pc->center.y}},
           {"pupil_r", pupil_r},
           {"masks", std::move(mask_json)},
           {"image", {{"roi", {x0, y0, w, h}}, {"width", w}, {"height", h}, {"pixels", std::move(pixels)}}}};
    if (s.info.source_position >= 0) out["file_frame"] = s.info.source_position;  // on a file: its frame there
    return true;
  }

  /// A fit in the frame of the head the calibration finds (PLUGINS-SPEC 8.12 part 5): each eye's
  /// targets and its camera seen from it turned into that head's axes, so gaze is the eye's in the
  /// head. The head is what the two eyes' places say, so first fitted in the head the last
  /// calibration found (else where the rig expects it), then again in the head this one found when
  /// that's elsewhere (twice at most: the places barely move with the head's frame).
  template <class Fit>
  FitResult in_head(const std::shared_ptr<const Model>& current, Fit fit) const {
    Pose head = current ? calibrated_head(current->values) : Pose{};
    FitResult result = fit(head);
    for (int again = 0; again < 2 && result.ok; ++again) {
      const auto placed = std::find_if(result.models.begin(), result.models.end(),
                                       [&](const Model& m) { return m.id == head_model_.id(); });
      if (placed == result.models.end() || !placed->values.contains("head")) break;
      const Pose found = calibrated_head(placed->values);
      const Pose change = inverse(head) * found;
      const double moved = norm(change.translation);
      const double turned = turn_angle(change.rotation) / kRadPerDeg;
      if (moved < 0.01 && turned < 0.01) break;  // mm, deg: the frame it was fitted in
      head = found;
      result = fit(head);
    }
    return result;
  }

  /// Calibrate by hand (PLUGINS-SPEC 8.8.1): what the frame held shows, and where placing starts; with
  /// a placement (calibration.preview), how it shows.
  [[nodiscard]] Json placing(const std::string&, const TaggedSample& frame, const Models& models,
                             const SettingsSnapshot& s) const override {
    if (frame.placed.is_object()) return preview(frame, models, s);
    Json eyes = Json::object();
    if (!frame.sample) return {{"eyes", eyes}};
    for (int e = 0; e < kEyeCount; ++e) {
      Json eye = hand_start(frame, models, s, e, kNaN);
      if (eye.is_null()) continue;
      eyes[eye_key(e)] = std::move(eye);
    }
    return {{"eyes", eyes}};
  }

  /// Whether the eye model in effect has eye `e`.
  bool has_eye_model(const Models& models, int e) const {
    const auto m = models.get(eye_model_);
    return m && m->values.contains(eye_key(e));
  }

  /// Where placing by hand starts for eye `e` on `frame` (PLUGINS-SPEC 8.8.1): what was found on it
  /// (the pupil, the glints, the iris's edge), and the globe's center, pixel size, shape, alpha and
  /// corners to start from. How the iris looks (`iris_px`; NaN: a step's on the frame, else found on
  /// its image, else the eye model in effect's; `iris_from` says which, `iris_points` the edge found)
  /// sizes the start when something says, the typical width's iris looking that wide; else the rig's
  /// pixel size. Null when the eye has no view on it.
  [[nodiscard]] Json hand_start(const TaggedSample& frame, const Models& models, const SettingsSnapshot& s, int e,
                                double iris_px) const {
    const SampleBlock& sample = *frame.sample;
    const auto current = models.get(eye_model_);
    const auto rig = s.rig_ptr();
    EyeView view;
    if (!eye_view_of(sample, *rig, e, view)) return Json();
    const int v = sample.layout().view_of(static_cast<Eye>(e));
    const EyePopulation& pop = population_of(s);
    const double iris_mm = pop.iris_mm();  // the width expected (PLUGINS-SPEC 8.13)
    Json eye = {{"camera", view.camera},
                {"iris_mm", iris_mm},
                {"rig",
                 {{"azimuth", view.camera_place.azimuth},
                  {"elevation", view.camera_place.elevation},
                  {"roll", view.camera_place.roll},
                  {"mm_per_px", view.mm_per_px}}}};
    // What was found on the frame.
    double px = kNaN, py = kNaN;
    bool tracked = false;
    double first_gx = 0, first_gy = 0;
    const bool pupil = pupil_and_glint(sample, center_, glints_, e, px, py, first_gx, first_gy, tracked);
    if (pupil) eye["pupil"] = {px, py};
    Json glints = Json::array();
    if (const auto g = sample.get(glints_, v)) {
      for (int k = 0; k < g->glints.count; ++k) {
        const auto& at = g->glints.items[static_cast<std::size_t>(k)].position;
        if (!std::isnan(at.x) && !std::isnan(at.y)) glints.push_back({at.x, at.y});
      }
    }
    eye["glints"] = glints;
    // How the iris looks, when something says: given, a step's on the frame, found on its image (the
    // edge it found, to show), the eye model in effect's.
    std::string iris_from = std::isfinite(iris_px) ? "given" : "";
    if (!std::isfinite(iris_px)) {
      if (const auto found = sample.get(iris_, v); found.good() && found->diameter > 0) iris_px = found->diameter, iris_from = "a step";
    }
    // Found: through the eye model in effect when there's one (its shape on this frame, the width
    // straight ahead); else round, as it shows across.
    bool found_round = false;
    auto show_points = [&](const LimbusFound& f) {
      Json pts = Json::array();
      for (const Point& q : f.points) pts.push_back({q.x, q.y});
      eye["iris_points"] = std::move(pts);
    };
    if (!std::isfinite(iris_px)) {
      LimbusFound f;
      double straight = kNaN;
      if (limbus_on(frame, e, models, s, f, straight)) {
        found_round = !has_eye_model(models, e) || !std::isfinite(straight);
        iris_px = std::isfinite(straight) ? straight : f.width_px, iris_from = "found on this frame";  // round: as it shows
        show_points(f);
      }
    }
    if (!std::isfinite(iris_px)) {
      iris_px = model_iris_px(models, e);
      if (std::isfinite(iris_px)) iris_from = "the eye model in effect";
    }
    if (!iris_from.empty()) eye["iris_from"] = iris_from;
    // Where to start: the pixel size from the iris when it's known (refined below, through the eye),
    // else the rig's.
    double mm_per_px = std::isfinite(iris_px) ? iris_mm / iris_px : view.mm_per_px;
    if (std::isfinite(iris_px)) eye["iris_px"] = iris_px;
    // Where the drawing starts: the globe's center in the image, the pixel size, the eye's shape and
    // alpha; the eye in 3D placed as placing by hand puts it (place_eye) with its center there.
    const auto rig_lights = reaching_lights(rig->camera(view.camera).lights, e);  // the lights that reach this eye (D531)
    EyeShape shape = pop.shape();
    double vertical_to_horizontal_ratio = pop.vertical_to_horizontal_ratio.mean, alpha_h = pop.alpha_h_of(e), alpha_v = pop.alpha_v_deg;
    Point center{kNaN, kNaN};
    std::string from;
    Eye3D in_effect;
    bool vector = false;
    const bool has_model = model_in_effect(current, e, in_effect, vector);
    if (has_model) {  // the eye's shape and its two centers: the model in effect's
      shape = in_effect.shape;
      vertical_to_horizontal_ratio = in_effect.vertical_to_horizontal_ratio;
    }
    const auto head_model = models.get(head_model_);
    const Pose head = head_model ? calibrated_head(head_model->values) : Pose{};
    auto put = [&](const Point& c, Eye3D& out) {
      out = Eye3D{.rest_center = {}, .shape = shape, .vertical_to_horizontal_ratio = vertical_to_horizontal_ratio, .alpha_h = alpha_h, .alpha_v = alpha_v, .camera = {}, .iris_mm = iris_mm};
      std::string why;
      return place_eye(view, head, c, mm_per_px, iris_mm, priors(s), out, why);
    };
    const bool from_placement = has_model && placed_by_hand(current->values[eye_key(e)]) && !vector;
    // The globe's center at the pixel size now.
    auto locate = [&] {
      from.clear();
      eye.erase("glints_unused");
      if (pupil && std::isfinite(first_gx) && std::isfinite(first_gy)) {
        // The globe whose pupil and nearest light's reflection show the pupil and the first glint
        // found (UI-SPEC 5.6), the light from the eye's center (the head's axes).
        std::optional<Vec3> nearest;
        for (const auto& l : rig_lights) {
          const Vec3 from_eye = inverse(head).turn(Vec3{.x = l.x, .y = l.y, .z = l.z} - view.place);
          if (!nearest || dot(from_eye, from_eye) < dot(*nearest, *nearest)) nearest = from_eye;
        }
        if (Point c; globe_from_glint({first_gx, first_gy}, {px, py}, nearest ? &*nearest : nullptr, put, c)) {
          center = c;
          from = nearest ? "the first glint and the rig's nearest light" : "the first glint (a light at the camera taken: the rig has none)";
        } else {
          eye["glints_unused"] = "no eye shows the pupil and the first glint so with the rig's nearest light";
        }
      }
      if (from.empty() && pupil) {
        // As if the eye looked straight ahead: the globe whose pupil, the line of sight forward,
        // shows where the pupil was found.
        if (Point c; center_for({px, py}, {px, py}, [&](const Point& at, Point& seen) {
              Eye3D trial;
              return put(at, trial) && eye_project(trial, Vec3{.x = 1.0, .y = 0.0, .z = 0.0}, 0.0, seen.x, seen.y);
            }, c)) {
          center = c;
          from = has_model ? "the eye model in effect's shape, the eye looking straight ahead"
                           : "the default eye model, looking straight ahead";
        }
      }
      if (from.empty()) {
        // No pupil: the middle of the eye's view.
        const Rect& r = sample.info.views[static_cast<std::size_t>(v)].region;
        center = {r.x + r.width / 2.0, r.y + r.height / 2.0};
        from = "the middle of the eye's image";
      }
    };
    if (from_placement) {
      double scale = 0;
      const EyeGeometry g = orthographic_view(in_effect, scale);
      center = {g.center_x, g.center_y};
      mm_per_px = scale;
      alpha_h = in_effect.alpha_h;
      alpha_v = in_effect.alpha_v;
      from = "the placement in effect";
    } else {
      locate();
      // Sized by the iris: the typical width's iris drawn through the eye as wide as it looks, the
      // center found again at that size, until both settle.
      for (int i = 0; i < 6 && std::isfinite(iris_px); ++i) {
        Eye3D at;
        if (!put(center, at)) break;
        const double w = iris_width_px(at);
        if (!std::isfinite(w) || std::abs(w - iris_px) < 0.01) break;
        mm_per_px *= w / iris_px;
        locate();
      }
      if (std::isfinite(iris_px)) from += ", sized by the iris";
    }
    // Found round (no eye model in effect to give its shape, or only round): across the iris, not
    // along its longest axis, which a turned eye foreshortens. Not found again through the eye as the
    // start places it: fans about horizontal see the iris across, its longest axis only the shape
    // expected's, and that eye's turn is a guess (the demo's right eye, 15° to the side: 161 px round,
    // 177 px through the start's eye, about 169 the true).
    if (found_round) iris_from = "found on this frame, round (across the iris: a turned eye's looks narrower)";
    eye["start"] = {{"center", {center.x, center.y}},
                    {"mm_per_px", mm_per_px},
                    {"shape", eye_shape_json(shape)},
                    {"alpha_deg", {alpha_h, alpha_v}}};
    if (std::isfinite(iris_px)) eye["start"]["iris_px"] = iris_px;
    eye["from"] = from;
    // The eye's corners, for the lids on the eye model (PLUGINS-SPEC 24.10), where they show: the
    // eye model in effect's through its eye; else the typical ones on the eye as the start places it.
    Eye3D through = in_effect;
    EyeCorners corners;
    std::string corners_from;
    if (has_model) {
      corners = corners_in_effect(current, e, in_effect.shape);
      corners_from = "the eye model in effect";
    } else if (put(center, through)) {
      corners = typical_corners(e, shape);
      corners_from = "the typical eye";
    }
    Point inner, outer;
    if (!corners_from.empty() &&
        through.camera.project(through.rest_center + corners.radius_mm * fick_direction(corners.inner_h, corners.inner_v),
                               inner.x, inner.y) &&
        through.camera.project(through.rest_center + corners.radius_mm * fick_direction(corners.outer_h, corners.outer_v),
                               outer.x, outer.y)) {
      eye["corners"] = {{"inner", {inner.x, inner.y}}, {"outer", {outer.x, outer.y}}, {"from", corners_from}};
    }
    return eye;
  }

  /// Its procedures' runs (calibration_run.hpp): placed by hand on the frame shown (ByHandRun); from
  /// eye movements, refined as the frames come (MovementsRun); the others the library's, keeping the
  /// cameras' images at the center target.
  [[nodiscard]] std::unique_ptr<CalibrationRun> run(const ProcedureInfo& info, const Json& options, RunControl& core) override {
    if (info.id == "by_hand") return std::make_unique<ByHandRun>(*this, info, core);
    if (info.id == "movements") return std::make_unique<MovementsRun>(*this, core);
    return library_run(*this, info, options, core, true);
  }

  void apply(SampleBlock& s, const Models& models, const SettingsSnapshot& settings) override {
    const auto eye = models.get(eye_model_);
    const auto rig = settings.rig_ptr();
    if (eye != decoded_eye_) decode(eye);
    place_eyes(s, settings, models, rig);
    // For each eye's point on the screen (GazeOnScreen, PLUGINS-SPEC 8.12): where the eyes are against it this frame. The model's
    // angles are in the axes of the head as its fit found it, so with no head step that head is the one that turns them.
    if (eyes_[0].valid || eyes_[1].valid) {
      on_screen_.place(s, models.get(head_model_), settings, {position_, head_, slip_}, GazeOnScreen::NoHeadStep::AsFound);
    }
    std::array<BothEyesGaze::EyeGaze, kEyeCount> both{};
    for (int e = 0; e < kEyeCount; ++e) {
      const auto i = static_cast<std::size_t>(e);
      const Decoded& m = eyes_[i];
      if (!m.valid) continue;
      auto& b = both[i];
      b.calibrated = s.layout().view_of(static_cast<Eye>(e)) >= 0;
      // The eye's torsion as the torsion step gives it (PLUGINS-SPEC 8.5.1): its deviation from
      // Listing's law in the camera's frame (the head's as it stood against the camera at the
      // calibration), clockwise as the subject sees it. NaN: not measured.
      double torsion = kNaN;
      if (const int view = s.layout().view_of(static_cast<Eye>(e)); view >= 0) {
        if (const auto t = s.get(torsion_, view); t.good()) torsion = t->angle;
      }
      const bool measured_torsion = std::isfinite(torsion);
      // The eye's orientation in the head's frame: from its pupil's axis there, the camera where the
      // head and the slip have put it (place_eyes), alpha fixed in the eye, and the torsion.
      const Eye3D& now = now_[i];
      Quaternion orientation;
      if (m.p4) {
        // From P1 and P4 (P4-SPEC 9), the same way every frame, for a model that has them: where they aren't seen, no gaze.
        eye_p4::Seen seen;
        if (!read_seen(s, e, seen)) {
          b.status = Status::NotMeasured;
          not_measured(s, e, b.status);
          continue;
        }
        eye_p4::Solved solved;
        if (!eye_p4::gaze(seen, eye_p4::Placed{now, lights_[i], m.glint_offset}, m.p4_values, solved)) {
          b.status = Status::Failed;
          not_measured(s, e, b.status);
          continue;
        }
        const Vec3 line = fick_direction(solved.h, solved.v);
        orientation = measured_torsion ? quaternion_product(turn_[i], eye_orientation(rotate(quaternion_inverse(turn_[i]), line), torsion))
                                       : eye_orientation(line, 0.0);
      } else {
        double px = 0, py = 0, gx = 0, gy = 0;
        bool tracked = false;
        if (!pupil_and_glint(s, center_, glints_, e, px, py, gx, gy, tracked) || (m.glints && !std::isfinite(gx))) {
          b.status = tracked ? Status::NoPupil : Status::NotMeasured;
          not_measured(s, e, b.status);
          continue;
        }
        Vec3 axis;
        if (!gaze_of(now, lights_[i], m.glints, m.glint_offset, px, py, gx, gy, pupil_mm(s, e), axis)) {
          b.status = Status::Failed;
          not_measured(s, e, b.status);
          continue;
        }
        orientation = orientation_from_axis(axis, now, torsion, turn_[i]);
      }
      // The torsion angles are there only when torsion is measured: without it the orientation is Listing's law's (in the quaternion), an
      // assumption and not a measure, so the third Fick angle and the Listing torsion are NaN.
      const OrientationAngles own = orientation_angles(orientation);  // the model's own gaze
      s.set(model_angles_, e, {.h = own.h, .v = own.v}, Status::Good);
      if (m.staged) {
        // The second stage (PLUGINS-SPEC 8.5.3): the model's gaze moved by what the ridge fitted on the targets, held at its edge beyond
        // the range they covered; the eye's deviation from Listing's law stays what it was, at the new line of sight.
        double dh = 0, dv = 0;
        m.stage.correction(own.h, own.v, dh, dv);
        orientation = eye_orientation(fick_direction(own.h + dh, own.v + dv), own.listing_torsion);
      }
      const OrientationAngles a = m.staged ? orientation_angles(orientation) : own;
      const double t = measured_torsion ? a.t : kNaN, listing = measured_torsion ? a.listing_torsion : kNaN;
      s.set(angles_, e, {.h = a.h, .v = a.v, .t = t, .listing_torsion = listing}, Status::Good, 1.0);  // quality 1: this model has no reduced variants
      s.set(orientation_, e, {.quaternion = orientation}, Status::Good);
      // Where that line of sight meets the screen: the eye's angles as given (the second stage in them when one is kept), from the
      // eye's place. Not measured where a head step's head isn't this frame or the line doesn't reach the screen's plane.
      double x = kNaN, y = kNaN;
      const bool on_screen = on_screen_.point(e, a.h, a.v, x, y);
      s.write(screen_, e, on_screen ? Status::Good : Status::NotMeasured, 1.0).point = {x, y};
      b = {.status = Status::Good, .h = a.h, .v = a.v, .torsion = t, .x = x, .y = y, .calibrated = true};
    }
    both_.write(s, both);  // both eyes together, on the screen too, and the vergence (PLUGINS-SPEC 20)
  }

 private:
  struct Decoded {
    bool valid = false;
    bool glints = false;
    Eye3D eye;        // in the head's frame as the calibration found it, the camera as the model has it
    Point glint_offset{0.0, 0.0};  // what the glints seen are off where the lights taken put them
    double ortho_mm = 0.0;  // the pixel size at the eye, seen orthographically about where it is
    bool p4 = false;  // gaze from P1 and P4 (P4-SPEC 9), with these values
    Json p4_values;
    second_stage::Fit stage;  // the second stage a grid fitted (PLUGINS-SPEC 8.5.3), when it chose one and applied it
    bool staged = false;
  };

  void not_measured(SampleBlock& s, int e, Status status) {
    s.write(angles_, e, status);
    s.write(model_angles_, e, status);
    s.write(orientation_, e, status);
    s.write(screen_, e, status);
  }

  /// Each eye where its globe is this frame (PLUGINS-SPEC 8.5.3, 8.12 part 5; GlobeOf): the eye
  /// stays where it is in the head, and the camera (with the lights) moves as far as the head this
  /// frame and the slip predicted for it have moved it against the head since the calibration. As
  /// calibrated when not following the head (follow_head off), and where nothing places the globe.
  void place_eyes(const SampleBlock& s, const SettingsSnapshot& settings, const Models& models,
                  const std::shared_ptr<const Rig>& rig) {
    for (int e = 0; e < kEyeCount; ++e) {
      const auto i = static_cast<std::size_t>(e);
      const Decoded& m = eyes_[i];
      now_[i] = m.eye;
      turn_[i] = kNoTurn;
      lights_[i] = lights_at_calibration_[i];
      pupil_scale_[i] = rig_scale(s, rig, e);
    }
    if (!settings.get(follow_head_)) return;
    const GlobeInputs in{position_, head_, slip_, {}, {}};  // its own models, given below
    for (int e = 0; e < kEyeCount; ++e) {
      const auto i = static_cast<std::size_t>(e);
      const Decoded& m = eyes_[i];
      const int view = s.layout().view_of(static_cast<Eye>(e));
      if (!m.valid || view < 0) continue;
      GlobeOf& globe = globes_[i];
      const GlobeInView& where = globe(s, rig, models.get(eye_model_), models.get(head_model_), e,
                                       s.info.views[static_cast<std::size_t>(view)].camera, in);
      if (!where.known || !where.in_3d) continue;
      now_[i].camera = m.eye.camera.in(where.camera_moved);
      turn_[i] = where.camera_moved.rotation;
      // The pupil's size in the rig's unit as the head has moved it nearer or farther since the calibration.
      if (where.calibrated && where.mm_per_px > 0 && m.ortho_mm > 0) pupil_scale_[i] *= where.mm_per_px / m.ortho_mm;
      // Only the lights that reach this eye (D531), the set the glint step looks for; the calibration was fitted on the set it stored, and a rig whose set has changed since is said, once.
      lights_[i].clear();
      const std::vector<int> reaching = lights_reaching(rig->shared.lights, e);
      for (const int k : reaching) {
        if (k >= 0 && static_cast<std::size_t>(k) < where.lights.size()) lights_[i].push_back(m.eye.rest_center + where.lights[static_cast<std::size_t>(k)]);
      }
      if (m.glints && !lights_at_calibration_[i].empty() && lights_[i].size() != lights_at_calibration_[i].size() && lights_set_said_[i] != lights_[i].size()) {
        lights_set_said_[i] = lights_[i].size();
        log_lights_changed(e, lights_at_calibration_[i].size(), lights_[i].size());
      }
      lights_[i] = lights_or_camera(std::move(lights_[i]), now_[i].camera);
    }
  }

  static void log_lights_changed(int e, std::size_t fitted, std::size_t now) {
    log_warning("eye_model", std::string(e == 0 ? "left" : "right") + " eye: the calibration was fitted with " + std::to_string(fitted) + " light(s) reaching it, the rig has " +
                                 std::to_string(now) + " now; the glint vector takes the lights now (D531)");
  }

  /// The rig's pixel size at eye `e` (mm): the unit the pupil's size is in (`PupilSizeTerm`), the same as the fit's. NaN without a view or a rig.
  double rig_scale(const SampleBlock& s, const std::shared_ptr<const Rig>& rig, int e) {
    const int view = s.layout().view_of(static_cast<Eye>(e));
    if (view < 0 || !rig) return kNaN;
    const int camera = s.info.views[static_cast<std::size_t>(view)].camera;
    ScaleCache& c = scale_cache_[static_cast<std::size_t>(e)];
    if (c.rig != rig || c.camera != camera) c = {rig, camera, eye_view(rig->camera(camera), e).mm_per_px};
    return c.mm_per_px;
  }

  /// Eye `e`'s pupil's apparent diameter on `s` (mm, the rig's unit moved with the head: place_eyes); NaN when the pupil step gave none.
  double pupil_mm(const SampleBlock& s, int e) const {
    const int view = s.layout().view_of(static_cast<Eye>(e));
    const double scale = pupil_scale_[static_cast<std::size_t>(e)];
    if (view < 0 || !(scale > 0)) return kNaN;
    const auto size = s.get(size_, view);
    return size.good() && size->area > 0 ? equivalent_diameter(size->area) * scale : kNaN;
  }

  // Reads the models once per model (not per sample).
  void decode(const std::shared_ptr<const Model>& eye) {
    decoded_eye_ = eye;
    for (int e = 0; e < kEyeCount; ++e) {
      Decoded d;
      lights_at_calibration_[static_cast<std::size_t>(e)].clear();
      if (eye && eye->values.contains(eye_key(e)) && eye_3d_from_model(eye->values[eye_key(e)], d.eye)) {
        const Json& ev = eye->values[eye_key(e)];
        d.valid = true;
        if (ev.contains("second_stage")) d.staged = second_stage::Fit::from_json(ev["second_stage"], d.stage);
        d.glints = ev.value("input", "pupil") == "pupil-glint";
        const Json g = ev.value("glint_offset_px", Json::array({0.0, 0.0}));  // the pupil-to-glint vector's and P1's alike
        d.glint_offset = {g[0].get<double>(), g[1].get<double>()};
        static_cast<void>(orthographic_view(d.eye, d.ortho_mm));
        if (ev.contains("p4")) {
          d.p4 = true;
          d.p4_values = ev["p4"];
        }
        // The lights as calibrated (the head's frame): where they are when nothing moves them.
        std::vector<Vec3> lights;
        for (const auto& l : ev.value("lights_mm", Json::array())) {
          if (l.is_array() && l.size() == 3) lights.push_back({.x = l[0].get<double>(), .y = l[1].get<double>(), .z = l[2].get<double>()});
        }
        lights_at_calibration_[static_cast<std::size_t>(e)] = lights_or_camera(std::move(lights), d.eye.camera);
      }
      eyes_[static_cast<std::size_t>(e)] = d;
    }
  }

  /// Where oi.head.slip puts this eye's center over the samples (their median), for the shape the model
  /// will have and the eye at `place` (the rig's frame), as the fit found it: where the head was,
  /// which gaze follows the head's moves from (PLUGINS-SPEC 8.12, part 2b). False without glints.
  bool center_seen(const std::vector<TaggedSample>& samples, int e, const Rig& rig, const EyeShape& shape, const EyePopulation& pop,
                   const Vec3& place, bool with_p4, Point& out) const {
    // With P1 and P4: where they put the center, as oi.eye.center does (P4-SPEC 9).
    if (with_p4) {
      std::vector<double> xs, ys;
      for (const auto& t : samples) {
        Point c;
        eye_p4::Seen seen;
        if (!sees(t.seen_by, e)) continue;  // its target was the other eye's (PLUGINS-SPEC 20.4)
        if (!read_seen(*t.sample, e, seen) || !eye_p4::center(seen, shape, pop, c)) continue;
        xs.push_back(c.x);
        ys.push_back(c.y);
      }
      if (xs.size() >= 5) {
        out = {median(xs), median(ys)};
        return true;
      }
    }
    EyeView first;
    if (!eye_view_of(samples, rig, e, first)) return false;
    const SlipGeometry g = slip_geometry(eye_view(rig.camera(first.camera), place), reaching_lights(rig.camera(first.camera).lights, e), shape);
    std::vector<double> xs, ys;
    for (const auto& t : samples) {
      if (!sees(t.seen_by, e)) continue;
      const int v = t.sample->layout().view_of(static_cast<Eye>(e));
      if (v < 0 || !t.sample->info.views[static_cast<std::size_t>(v)].tracked) continue;
      const auto c = t.sample->get(center_, v);
      const auto gl = t.sample->get(glints_, v);
      if (!c.good() || !gl.good()) continue;
      const Point first = first_glint(*gl);
      if (!std::isfinite(first.x)) continue;
      const Point q = eye_center_in_image(g, first, c->center);
      xs.push_back(q.x);
      ys.push_back(q.y);
    }
    if (xs.size() < 5) return false;
    out = {median(xs), median(ys)};
    return true;
  }

  /// P1 and P4 on a sample for eye `eye` (0 left, 1 right): P1 the center of the glints' pattern. False when either isn't there.
  bool read_seen(const SampleBlock& s, int eye, eye_p4::Seen& seen) const {
    const int view = s.layout().view_of(static_cast<Eye>(eye));
    if (view < 0) return false;
    const auto glints = s.get(glints_, view);
    const auto p4 = s.get(p4_, view);
    if (!glints.good() || !p4.good()) return false;
    seen.p1 = glints_center(*glints);
    seen.p4 = p4->position;
    return seen.good();
  }

  /// P1 and P4 at each target (P4-SPEC 9): each number's median over the target's frames, with this eye's own direction to it. Only the targets this eye
  /// saw (PLUGINS-SPEC 20.4), with at least three frames.
  std::vector<eye_p4::Target> p4_targets(const std::vector<TaggedSample>& samples, int e, const Vec3* place, double distance, const Pose& head) const {
    std::map<int, std::vector<eye_p4::Seen>> per_target;
    std::map<int, const TaggedSample*> where;
    for (const auto& t : samples) {
      eye_p4::Seen seen;
      if (!sees(t.seen_by, e) || !read_seen(*t.sample, e, seen)) continue;
      per_target[t.target].push_back(seen);
      where[t.target] = &t;
    }
    std::vector<eye_p4::Target> out;
    for (auto& [k, frames] : per_target) {
      if (frames.size() < 3) continue;
      eye_p4::Target o;
      // This eye's own direction to it, in the head's axes: from where the fit found the eye, else as
      // the core worked it out.
      const Target own = place ? target_in_head(where[k]->at, *place, distance, head)
                               : turned_into(where[k]->eyes[static_cast<std::size_t>(e)], head);
      o.h = own.h;
      o.v = own.v;
      o.target = k;
      std::vector<double> p1x, p1y, p4x, p4y;
      for (const auto& f : frames) {
        p1x.push_back(f.p1.x);
        p1y.push_back(f.p1.y);
        p4x.push_back(f.p4.x);
        p4y.push_back(f.p4.y);
      }
      o.seen = {{median(p1x), median(p1y)}, {median(p4x), median(p4y)}};
      out.push_back(o);
    }
    return out;
  }

  /// P4's part of an eye's model (P4-SPEC 9): its zero, placed on `targets` with the geometry the pupil gave, kept under the eye's `p4`. False (and said) when it
  /// isn't placed.
  bool place_p4(const std::vector<eye_p4::Target>& targets, const eye_p4::Placed& eye, const EyePopulation& pop, const Json& previous, Json& eye_values,
                std::string& summary, int e) const {
    Json values;
    std::string message;
    const bool ok = eye_p4::place(targets, eye, pop, previous, values, message);
    if (!message.empty()) summary += std::string(summary.empty() ? "" : "; ") + eye_key(e) + ": " + message;
    if (ok) eye_values["p4"] = std::move(values);
    return ok;
  }

  /// P4's part of the eye model in effect, for one target to place again (null: none).
  static Json previous_p4(const std::shared_ptr<const Model>& current, int e) {
    if (!current || !current->values.contains(eye_key(e))) return nullptr;
    const Json& ev = current->values[eye_key(e)];
    return ev.contains("p4") ? ev["p4"] : Json(nullptr);
  }

  /// The head model (PLUGINS-SPEC 8.14) from where the fit found each eye in the rig: each eye's place
  /// (`place_mm`), and with both, the head they give (PLUGINS-SPEC 8.12): how far it is to the side and
  /// up from a typical head's, its roll (right ear down +, the eyes' heights), and how far apart the
  /// eyes are, said in `summary`. Fitted with `eye` (its source and time); no eye found: the head
  /// model in effect, `had_one`, taken out. `held`: one eye saw the targets (PLUGINS-SPEC 20.4), whose
  /// place doesn't find the head: it stays where the head model in effect `held` has it, the frame
  /// the other eye's model is in (the core keeps that eye's place: keep_unseen_eye).
  /// `corrects`: the head model in effect, when this is a correction (one target with a model in effect): the
  /// head the calibration found (`calibrated`) is kept, so how far the head has moved is measured from the
  /// calibration's, never from the correction before. A calibration (a grid, by hand, from movements, the first
  /// one target) sets it to the head it found.
  void add_head_model(FitResult& result, const Model& eye, const std::array<std::optional<Vec3>, kEyeCount>& eyes,
                      std::string& summary, bool had_one, const Model* held = nullptr,
                      const Model* corrects = nullptr) const {
    Model head;  // read from `eye` before anything is pushed: it may be one of result's models
    head.id = head_model_.id();
    head.source = eye.source;
    head.by = eye.by;
    head.fitted_at = eye.fitted_at;
    head.wall_time = eye.wall_time;
    head.values = Json::object();
    for (int e = 0; e < kEyeCount; ++e) {
      if (const auto& p = eyes[static_cast<std::size_t>(e)]) head.values[eye_key(e)] = {{"place_mm", {p->x, p->y, p->z}}};
    }
    if (head.values.empty()) {
      if (had_one) result.cleared.push_back(head_model_.id());
      return;
    }
    if (held) {
      if (held->values.contains("head")) head.values["head"] = held->values["head"];
      if (held->values.contains("at_calibration")) head.values["at_calibration"] = held->values["at_calibration"];
      if (held->values.contains("corrections")) head.values["corrections"] = held->values["corrections"];
    } else if (eyes[0] && eyes[1]) {
      const Vec3& l = *eyes[0];
      const Vec3& r = *eyes[1];
      const double left = -(l.y + r.y) / 2, up = -(l.z + r.z) / 2;  // left is -y, up is -z
      const double roll = std::atan2(r.z - l.z, r.y - l.y) / kRadPerDeg;  // the line from the left eye to the right one about forward, right ear down +
      const double apart = std::sqrt((l.x - r.x) * (l.x - r.x) + (l.y - r.y) * (l.y - r.y) + (l.z - r.z) * (l.z - r.z));
      const double forward = (l.x + r.x) / 2;  // how far forward the head is: the eyes' depth, the one move the image can tell by their size
      head.values["head"] = {{"left_mm", left}, {"up_mm", up}, {"forward_mm", forward}, {"roll_deg", roll}, {"eye_distance_mm", apart}};
      if (corrects && corrects->values.contains("at_calibration")) {
        head.values["at_calibration"] = corrects->values["at_calibration"];
      } else {  // a calibration: the head it found, and by which procedure and when
        Json at = head.values["head"];
        at["by"] = eye.by;
        at["time"] = wall_time_now();
        head.values["at_calibration"] = std::move(at);
      }
      char buf[200];
      if (corrects) {
        const Json& c = head.values["at_calibration"];
        const double dl = left - c.value("left_mm", left), du = up - c.value("up_mm", up),
                     df = forward - c.value("forward_mm", forward), dr = roll - c.value("roll_deg", roll);
        if (std::abs(dl) < 0.05 && std::abs(du) < 0.05 && std::abs(df) < 0.05 && std::abs(dr) < 0.05) {
          std::snprintf(buf, sizeof buf, "head where it was calibrated");
        } else {
          std::snprintf(buf, sizeof buf, "head moved %.1f mm %s, %.1f mm %s, %.1f mm %s, rolled %+.1f° since the calibration",
                        std::abs(dl), dl >= 0 ? "left" : "right", std::abs(du), du >= 0 ? "up" : "down",
                        std::abs(df), df >= 0 ? "forward" : "back", std::abs(dr) < 0.05 ? 0.0 : dr);
        }
      } else {
        std::snprintf(buf, sizeof buf, "head %.1f mm %s and %.1f mm %s of a typical head's, roll %+.1f°, eyes %.1f mm apart",
                      std::abs(left), left >= 0 ? "left" : "right", std::abs(up), up >= 0 ? "up" : "down", roll, apart);
      }
      summary += std::string(summary.empty() ? "" : "; ") + buf;
    }
    result.models.push_back(std::move(head));
  }

  /// A correction's head (PLUGINS-SPEC 8.11): the head model's `corrections` gets a sample of the head's displacement, how far
  /// it is from where it was calibrated and from where the last fit had it, and the slip step's reading over the same frames, which
  /// predicted the move since that fit. The gap between them is what the slip missed, said in `summary`. `before`: the head
  /// model in effect.
  void note_head_correction(FitResult& result, std::string& summary, const std::vector<TaggedSample>& samples,
                            const Model& before) const {
    const auto it = std::find_if(result.models.begin(), result.models.end(), [&](const Model& m) { return m.id == head_model_.id(); });
    if (it == result.models.end() || !it->values.contains("head") || !before.values.contains("head")) return;
    const Json& now = it->values["head"];
    const Json& was = before.values["head"];
    const Json at = it->values.contains("at_calibration") ? it->values["at_calibration"] : now;
    auto move = [](const Json& to, const Json& from) {
      return Json{{"left_mm", to.value("left_mm", 0.0) - from.value("left_mm", 0.0)},
                  {"up_mm", to.value("up_mm", 0.0) - from.value("up_mm", 0.0)},
                  {"forward_mm", to.value("forward_mm", 0.0) - from.value("forward_mm", 0.0)},
                  {"roll_deg", to.value("roll_deg", 0.0) - from.value("roll_deg", 0.0)}};
    };
    Json entry = {{"time", wall_time_now()}, {"since_calibration", move(now, at)}, {"since_last", move(now, was)}, {"slip", nullptr}};
    std::vector<double> left, up, roll;
    for (const auto& t : samples) {
      if (!t.sample) continue;
      if (const auto s = t.sample->read<out::HeadSlip>(); s.good()) {
        left.push_back(s->left);
        up.push_back(s->up);
        roll.push_back(s->roll);
      }
    }
    if (!left.empty()) {
      entry["slip"] = {{"left_mm", median(left)}, {"up_mm", median(up)}, {"roll_deg", median(roll)}};
      const Json& last = entry["since_last"];
      const double gap_mm = std::max(std::abs(last["left_mm"].get<double>() - median(left)),
                                     std::abs(last["up_mm"].get<double>() - median(up)));
      const double gap_deg = std::abs(last["roll_deg"].get<double>() - median(roll));
      char buf[120];
      std::snprintf(buf, sizeof buf, "the slip step had predicted it to within %.2f mm and %.1f°", gap_mm, gap_deg);
      summary += std::string(summary.empty() ? "" : "; ") + buf;
    }
    Json log = before.values.value("corrections", Json::array());
    log.push_back(std::move(entry));
    it->values["corrections"] = std::move(log);
  }

  /// The joint fit's report of the head (each of its dimensions the fit moved, and the eyes' distance) goes with the head model's
  /// `head`, when the fit gave both eyes' places.
  void keep_head_report(FitResult& result, const HeadFit& fit) const {
    for (auto& m : result.models) {
      if (m.id != head_model_.id() || !m.values.contains("head") || fit.priors.empty()) continue;
      m.values["head"]["priors"] = fit.priors;
      if (!fit.wander.empty()) m.values["head"]["wander"] = fit.wander;  // said, not hidden: how far the head moved between targets
      // The calibration's posterior is what a correction's prior is: kept with the head the calibration found.
      if (m.values.contains("at_calibration") && !m.values["at_calibration"].contains("priors")) m.values["at_calibration"]["priors"] = fit.priors;
    }
  }

  /// How wide the eye model in effect has eye `e`'s iris look (Eye3D::iris_px); NaN when it doesn't say.
  double model_iris_px(const Models& models, int e) const {
    const auto m = models.get(eye_model_);
    if (!m || !m->values.contains(eye_key(e))) return kNaN;
    const Json& v = m->values[eye_key(e)];
    return v.contains("iris_px") && v["iris_px"].is_number() ? v["iris_px"].get<double>() : kNaN;
  }

  /// The pupil (and first glint) at each target eye `e` saw (PLUGINS-SPEC 20.4: a target shown to the
  /// other eye only is left out): medians over its frames, with the eye's own direction to it, and the pupil's apparent diameter
  /// (mm: its pixels times `mm_per_px`, the rig's at the eye). A run that moved the pupil's size, its 5th to 95th percentile covering
  /// at least `kMinPupilRangeMm` (the pupil's size term can be told from the eye's offset), gives each target as three observations, the
  /// medians of its frames with the smaller, the middle and the larger pupils, which share the target's weight; a frame without a diameter then has none.
  /// Otherwise one observation per target, as without the term.
  /// `varied`: null when the run's targets are not told apart by the pupil's size (one target: a drift correction); else says whether they were.
  std::vector<Observation> observations(const std::vector<TaggedSample>& samples, int e, double mm_per_px, bool with_p4, bool* varied = nullptr) const {
    struct Frame {
      double x = 0, y = 0, gx = kNaN, gy = kNaN, d = kNaN;
      eye_p4::Seen seen;  // P1 and P4 on the frame (with P1 and P4 in the pipeline); NaN: not seen
    };
    std::map<int, std::vector<Frame>> per_target;
    std::map<int, const TaggedSample*> where;
    std::vector<double> sizes;
    for (const auto& t : samples) {
      double x = 0, y = 0, gx = 0, gy = 0;
      bool tracked = false;
      if (!sees(t.seen_by, e)) continue;
      if (!pupil_and_glint(*t.sample, center_, glints_, e, x, y, gx, gy, tracked)) continue;
      Frame f{.x = x, .y = y, .gx = gx, .gy = gy};
      if (const int view = t.sample->layout().view_of(static_cast<Eye>(e)); view >= 0 && mm_per_px > 0) {
        if (const auto size = t.sample->get(size_, view); size.good() && size->area > 0) f.d = equivalent_diameter(size->area) * mm_per_px;
      }
      if (std::isfinite(f.d)) sizes.push_back(f.d);
      if (with_p4 && !read_seen(*t.sample, e, f.seen)) f.seen = {};
      per_target[t.target].push_back(f);
      where[t.target] = &t;
    }
    std::sort(sizes.begin(), sizes.end());
    auto percentile = [&](double q) { return sizes[static_cast<std::size_t>(q * static_cast<double>(sizes.size() - 1))]; };
    const bool split = varied && sizes.size() >= 30 && percentile(0.95) - percentile(0.05) >= kMinPupilRangeMm;
    if (varied) *varied = split;
    constexpr std::size_t kGroups = 3;
    std::vector<Observation> out;
    for (auto& [k, frames] : per_target) {
      // This eye's own direction to it (PLUGINS-SPEC 8.12), as the core worked it out; the fits aim
      // again from where they find the eye.
      const Target own = where[k]->eyes[static_cast<std::size_t>(e)];
      auto observation = [&](std::span<const Frame> part, double weight) {
        Observation o{.h = own.h, .v = own.v, .at = where[k]->at, .weight = weight, .target = k};
        std::vector<double> xs, ys, gxs, gys, ds;
        for (const Frame& f : part) {
          xs.push_back(f.x);
          ys.push_back(f.y);
          if (std::isfinite(f.gx)) {
            gxs.push_back(f.gx);
            gys.push_back(f.gy);
          }
          if (std::isfinite(f.d)) ds.push_back(f.d);
        }
        o.x = median(xs);
        o.y = median(ys);
        o.d = median(ds);
        if (gxs.size() >= 3 && gxs.size() * 2 >= xs.size()) {
          o.gx = median(gxs);
          o.gy = median(gys);
        }
        if (with_p4) {  // P4's median, where the frames that had P1 and P4 are at least three and half of them
          std::vector<double> p4xs, p4ys;
          for (const Frame& f : part) {
            if (!f.seen.good()) continue;
            p4xs.push_back(f.seen.p4.x);
            p4ys.push_back(f.seen.p4.y);
          }
          if (p4xs.size() >= 3 && p4xs.size() * 2 >= part.size()) {
            o.p4x = median(p4xs);
            o.p4y = median(p4ys);
          }
        }
        out.push_back(o);
      };
      if (!split) {
        if (frames.size() >= 3) observation(frames, 1.0);
        continue;
      }
      std::erase_if(frames, [](const Frame& f) { return !std::isfinite(f.d); });
      if (frames.size() < 3) continue;
      if (frames.size() < 3 * kGroups) {  // too few to tell apart: one observation
        observation(frames, 1.0);
        continue;
      }
      std::sort(frames.begin(), frames.end(), [](const Frame& a, const Frame& b) { return a.d < b.d; });
      for (std::size_t g = 0; g < kGroups; ++g) {
        const std::size_t from = g * frames.size() / kGroups, to = (g + 1) * frames.size() / kGroups;
        observation(std::span<const Frame>(frames).subspan(from, to - from), 1.0 / static_cast<double>(kGroups));
      }
    }
    return out;
  }

  FitResult fit_one_point(const std::vector<TaggedSample>& samples, const Models& models, const SettingsSnapshot& s,
                          const Pose& head) {
    FitResult result;
    const Mode mode = mode_of(samples);
    const bool with_p4 = mode == Mode::PupilGlintP4;
    const bool glints = mode == Mode::PupilGlint;  // the pupil-to-glint vector is the input; with P4, P1 and P4 are measured as the pupil is
    const auto current = models.get(eye_model_);
    const auto placed_at = models.get(head_model_);  // where it last found the eyes
    const auto rig = s.rig_ptr();
    Model m;
    m.id = eye_model_.id();
    m.source = "fitted";
    m.by = id() + ": " + (current ? kOneTargetCorrects : kOneTargetCalibrates);
    m.values = Json::object();
    m.values["drift"] = current && current->values.contains("drift") ? current->values["drift"] : Json::array();
    m.quality = Json::object();
    std::string summary;
    auto note = [&](const std::string& text) { summary += std::string(summary.empty() ? "" : "; ") + text; };
    std::array<std::optional<Vec3>, kEyeCount> found_eyes;  // where each eye is in the rig, when found
    const double distance = target_distance(s);
    // A correction uses the rig's tolerance on the head as it is, the depth with it; a calibration holds the depth.
    Priors pr = priors(s, current && placed_at);
    // A correction's prior for the eyes' distance is what the calibration knew of it, its posterior, not the population's
    // (PLUGINS-SPEC 8.11): a grid measured it (tight), a placement hardly did (loose). One principle, no rule: the distance
    // moves as far as its uncertainty allows, and how far apart the image puts the eyes is then evidence of how far the head is.
    if (current && placed_at && placed_at->values.contains("at_calibration")) {
      const Json known = placed_at->values["at_calibration"].value("priors", Json::object()).value("eye_distance", Json::object());
      if (known.contains("value") && known.contains("spread") && known["spread"].is_number()) {
        pr.eye_distance_known = Priors::Known{known["value"].get<double>(), known["spread"].get<double>()};
      }
    }
    const TargetEyes seen = seen_by(samples);  // one eye only: the other is kept (PLUGINS-SPEC 20.4)
    std::array<EyeJob, kEyeCount> jobs;
    HeadFit head_fit;
    for (int e = 0; e < kEyeCount; ++e) {  // each eye prepared; then both fitted together; then each written
      if (!sees(seen, e)) continue;
      EyeJob& job = jobs[static_cast<std::size_t>(e)];
      EyeView view;
      const bool has_view = eye_view_of(samples, *rig, e, view);
      job.obs = observations(samples, e, has_view ? view.mm_per_px : kNaN, with_p4);
      auto& obs = job.obs;
      if (obs.empty()) {
        note(std::string("no pupil for the ") + eye_key(e) + " eye");
        continue;
      }
      if (glints && !obs.front().glint()) {
        note(std::string("no glint for the ") + eye_key(e) + " eye");
        continue;
      }
      // Keeps what a grid fitted, or a hand placed (the subject's eye, the camera); only where the
      // eye is changes, as when the camera moved. Otherwise the default eye.
      Eye3D in_effect;
      bool effect_glints = false;
      const bool from_model = model_in_effect(current, e, in_effect, effect_glints) && effect_glints == glints;
      if (from_model) {
        // The model's eye and camera are in the frame of the head its calibration found (the head
        // model's): in this fit's head's.
        const Pose now_from_model = inverse(head) * (placed_at ? calibrated_head(placed_at->values) : Pose{});
        in_effect.rest_center = now_from_model(in_effect.rest_center);
        in_effect.camera = in_effect.camera.in(now_from_model);
      }
      const Json& was = from_model ? current->values[eye_key(e)] : Json::object();
      const bool by_hand = from_model && placed_by_hand(was);
      FitStart st;
      Vec3 here = view.place;
      if (from_model && placed_at) (void)model_eye_place(placed_at->values, e, here);
      st.eye.camera = camera_for(view, head);
      if (from_model) {
        st.eye.shape = in_effect.shape;
        st.eye.alpha_h = in_effect.alpha_h;
        st.eye.alpha_v = in_effect.alpha_v;
        st.eye.pupil_decentration_h = in_effect.pupil_decentration_h;
        st.eye.pupil_decentration_v = in_effect.pupil_decentration_v;
        st.eye.vertical_to_horizontal_ratio = in_effect.vertical_to_horizontal_ratio;
        st.eye.primary_pitch_deg = in_effect.primary_pitch_deg;
        st.eye.pupil_size = in_effect.pupil_size;  // a drift correction re-places the eye, its constants kept
        if (by_hand) st.eye.camera = in_effect.camera;  // a placement by hand keeps its camera (its zero)
      } else {  // the population's eye
        st.eye.shape = pr.pop.shape();
        st.eye.vertical_to_horizontal_ratio = pr.pop.vertical_to_horizontal_ratio.mean;
        st.eye.alpha_h = pr.pop.alpha_h_of(e);
        st.eye.alpha_v = pr.pop.alpha_v_deg;
      }
      st.eye.rest_center = inverse(head)(here);
      st.place = st.eye.rest_center;
      st.alpha_h = st.eye.alpha_h;
      st.lights = lights_for(*rig, e, view, head, st.eye.camera);
      st.lights_known = !lights_reaching(rig->camera(view.camera).lights, e).empty();
      st.vector = glints;
      if (from_model) {
        const Json g = was.value("glint_offset_px", Json::array({0.0, 0.0}));
        st.glint_offset = {g[0].get<double>(), g[1].get<double>()};
      }
      // The iris's width the model keeps (to draw the iris, and for torsion): the model in effect's,
      // else a typical one. The fit doesn't use the iris: the camera's calibration and the rig give the
      // scale (the PI, 2026-11-23).
      st.eye.iris_mm = from_model ? was.value("iris_mm", kNaN) : pr.pop.iris_mm();
      turn_into_head(obs, head);
      // With a model in effect (a grid's, a placement's by hand or by one target): how far off its gaze
      // was at the target before placing it again (the drift, PLUGINS-SPEC 8.8, 8.8.1).
      double drift = kNaN;
      if (from_model) {
        Eye3D before = in_effect;
        if (!by_hand) before.camera = st.eye.camera;
        before.rest_center = st.eye.rest_center;
        const auto g = gaze_at(before, st.lights, glints, st.glint_offset, {obs.front()});
        const double h = g.front().first, v = g.front().second;
        if (std::isfinite(h)) drift = fick_angle_between(h, v, obs.front().h, obs.front().v);
      }
      job.start = std::move(st);
      job.here = here;
      job.view = view;
      job.in_effect = in_effect;
      job.was = was;
      job.from_model = from_model;
      job.by_hand = by_hand;
      job.drift = drift;
      job.active = true;
    }
    // Placed: the eyes' centers from the targets, the head's depth with its prior, together; aimed again from where they
    // are until that settles.
    const bool any_placed = fit_jobs(jobs, pr, head, distance, head_fit);
    for (int e = 0; e < kEyeCount; ++e) {
      EyeJob& job = jobs[static_cast<std::size_t>(e)];
      if (!job.active) continue;
      if (!any_placed) {
        note(std::string(eye_key(e)) + ": the target is out of the model's reach (check the camera settings)");
        continue;
      }
      FitStart& st = job.start;
      FitEnd& end = job.end;
      const Vec3 here = job.here;
      const bool from_model = job.from_model, by_hand = job.by_hand;
      const double drift = job.drift;
      const Eye3D& in_effect = job.in_effect;
      const Json& was = job.was;
      found_eyes[static_cast<std::size_t>(e)] = here;
      if (!std::isnan(drift)) {
        const Vec3 moved = end.eye.rest_center - in_effect.rest_center;
        m.values["drift"].push_back({{"time", wall_time_now()}, {"group", eye_key(e)}, {"error_deg", drift},
                                     {"moved_mm", {moved.x, moved.y, moved.z}}});
        m.quality["drift_deg"][eye_key(e)] = drift;
        char buf[96];
        std::snprintf(buf, sizeof buf, "%s was %.2f° off", eye_key(e), drift);
        note(buf);
      }
      Json fitted = from_model ? was.value("fitted", Json::array()) : Json::array();
      for (const char* k : {"center", "depth"}) {
        const bool now = std::find(end.fitted.begin(), end.fitted.end(), Json(k)) != end.fitted.end();
        if (now && std::find(fitted.begin(), fitted.end(), Json(k)) == fitted.end()) fitted.push_back(k);
      }
      m.values[eye_key(e)] = eye_values(end.eye, st.lights, end.glint_offset, glints, fitted, end.priors,
                                        corners_in_effect(current, e, end.eye.shape));
      if (with_p4) {
        (void)place_p4(p4_targets(samples, e, &here, distance, head), eye_p4::Placed{end.eye, st.lights, end.glint_offset}, population_of(s),
                       previous_p4(current, e), m.values[eye_key(e)], summary, e);
      }
      if (Point c; center_seen(samples, e, *rig, end.eye.shape, population_of(s), here, with_p4, c)) {
        m.values[eye_key(e)]["center_seen_px"] = {{"x", c.x}, {"y", c.y}};  // where the head was
      }
      // A grid's range stays with what it fitted, and what a hand placed with the placement.
      if (from_model && was.contains("range_deg")) m.values[eye_key(e)]["range_deg"] = was["range_deg"];
      if (from_model && was.contains("second_stage")) m.values[eye_key(e)]["second_stage"] = was["second_stage"];  // fitted on the model's gaze at the grid's targets: kept as the range is
      if (by_hand) {
        if (was.contains("placed")) m.values[eye_key(e)]["placed"] = was["placed"];
        if (was.contains("placed_by")) m.values[eye_key(e)]["placed_by"] = was["placed_by"];  // by the iris stays so
      }
    }
    if (m.values.size() <= 1) {  // only the drift list: no eye placed
      result.message = summary;
      return result;
    }
    result.models.push_back(std::move(m));  // the eye model first, then the head model
    add_head_model(result, result.models.back(), found_eyes, summary, placed_at != nullptr,
                   seen == TargetEyes::Both ? nullptr : placed_at.get(), current ? placed_at.get() : nullptr);
    if (seen == TargetEyes::Both) keep_head_report(result, head_fit);  // one eye seen: the head model keeps the last report
    if (seen == TargetEyes::Both && current && placed_at) note_head_correction(result, summary, samples, *placed_at);
    result.ok = true;
    const std::string what = current ? "drift corrected" : "eye model placed";
    result.message = summary.empty() ? what : what + "; " + summary;
    return result;
  }

  /// What the second stage did for eye `e`, said in the fit's message and the quality (Models in effect): the model's error at the
  /// targets, the stage's on those it was fitted on and on the ones left out, that it was not kept when it did not beat the model on
  /// them, and a large correction as the model being wrong.
  static void said_second_stage(Json& quality, int e, const second_stage::Fit& stage, double large_deg, const std::function<void(const std::string&)>& note) {
    char buf[300];
    const char* eye = eye_key(e);
    if (!stage.fitted) {
      quality["second_stage"][eye] = {{"order", second_stage::order_name(stage.order)}, {"applied", false}, {"why", stage.why}};
      note(std::string(eye) + ": the second stage (" + second_stage::order_name(stage.order) + ") was not applied: " + stage.why);
      return;
    }
    quality["second_stage"][eye] = {{"order", second_stage::order_name(stage.order)}, {"applied", stage.applied}, {"model_deg", stage.model_rms},
                                    {"fitted_deg", stage.fitted_rms}, {"held_out_deg", stage.held_out_rms},
                                    {"max_correction_deg", stage.max_correction_deg}, {"large", stage.large}, {"lambda", stage.lambda}};
    if (!stage.applied) {  // fitted and scored, not kept: the gaze is the model's own, and the numbers say why
      quality["second_stage"][eye]["why"] = stage.why;
      note(std::string(eye) + ": the second stage (" + second_stage::order_name(stage.order) + ") was not applied: " + stage.why);
      return;
    }
    std::snprintf(buf, sizeof buf, "%s: second stage (%s, %s%g): the model's %.2f° is %.2f° on the targets left out (%.2f° on those it was fitted on)", eye,
                  second_stage::order_name(stage.order), stage.lambda_given ? "penalty typed " : "penalty ", stage.lambda, stage.model_rms,
                  stage.held_out_rms, stage.fitted_rms);
    note(buf);
    if (stage.large) {
      std::snprintf(buf, sizeof buf, "%s: the second stage adds up to %.2f° (over %.2f°): the model is wrong here", eye, stage.max_correction_deg, large_deg);
      note(buf);
    }
  }

  FitResult fit_grid(const std::vector<TaggedSample>& samples, const Models& models, const SettingsSnapshot& s,
                     const Pose& head) {
    FitResult result;
    const auto current = models.get(eye_model_);
    const auto placed_at = models.get(head_model_);  // where it last found the eyes
    const Mode mode = mode_of(samples);
    const bool with_p4 = mode == Mode::PupilGlintP4;
    const bool glints = mode == Mode::PupilGlint;  // the pupil-to-glint vector is the input; with P4, P1 and P4 are measured as the pupil is
    const auto rig = s.rig_ptr();
    Model eye;
    eye.id = eye_model_.id();
    eye.source = "fitted";
    eye.by = id() + ": Start calibration";
    eye.values = Json::object();
    std::string summary;
    auto note = [&](const std::string& text) { summary += std::string(summary.empty() ? "" : "; ") + text; };
    std::array<std::optional<Vec3>, kEyeCount> found_eyes;  // where each eye is in the rig, when found
    const double distance = target_distance(s);
    const Priors pr = priors(s);
    const TargetEyes seen = seen_by(samples);  // one eye only: the other is kept (PLUGINS-SPEC 20.4)
    std::array<EyeJob, kEyeCount> jobs;
    HeadFit head_fit;
    for (int e = 0; e < kEyeCount; ++e) {  // each eye prepared; then both fitted together; then each written
      if (!sees(seen, e)) continue;
      EyeJob& job = jobs[static_cast<std::size_t>(e)];
      EyeView view;
      const bool has_view = eye_view_of(samples, *rig, e, view);
      bool varied = false;
      job.obs = observations(samples, e, has_view ? view.mm_per_px : kNaN, with_p4, &varied);
      auto& obs = job.obs;
      // The targets seen: one each, however many observations the pupil's size told them into (their weights add up to one).
      auto targets_seen = [&](bool with_glint) {
        double n = 0;
        for (const Observation& o : obs) n += !with_glint || o.glint() ? o.weight : 0.0;
        return static_cast<int>(std::lround(n));
      };
      if (targets_seen(false) < 5) {
        note(std::string(eye_key(e)) + ": too few targets seen (" + std::to_string(targets_seen(false)) + " of at least 5)");
        continue;
      }
      if (glints && targets_seen(true) < 5) {
        note(std::string(eye_key(e)) + ": too few targets with a glint");
        continue;
      }
      // Where the eye is (PLUGINS-SPEC 8.12): first where the last calibration found it, else where
      // the rig says, as the core aimed this eye's targets from; then where the fit finds it, and
      // fitted again with this eye's own direction to each target from there.
      Vec3 here = view.place;
      if (current && current->values.contains(eye_key(e)) && placed_at) (void)model_eye_place(placed_at->values, e, here);
      FitStart st;
      st.shape = true;
      st.eye.camera = camera_for(view, head);
      st.eye.rest_center = inverse(head)(here);
      st.place = st.eye.rest_center;
      st.alpha_h = pr.pop.alpha_h_of(e);
      st.eye.shape = pr.pop.shape();  // the population's eye, where it starts
      st.eye.vertical_to_horizontal_ratio = pr.pop.vertical_to_horizontal_ratio.mean;
      st.eye.alpha_h = st.alpha_h;
      st.eye.alpha_v = pr.pop.alpha_v_deg;
      st.lights = lights_for(*rig, e, view, head, st.eye.camera);
      st.lights_known = !lights_reaching(rig->camera(view.camera).lights, e).empty();
      st.vector = glints;
      if (with_p4) st.p4_parameters = eye_p4::parameters(pr.pop);  // where each target gave P4 is a residual of the fit and its parameters part of it
      // A typical iris, kept to draw it and for torsion; the fit doesn't use the iris (the PI, 2026-11-23).
      st.eye.iris_mm = pr.pop.iris_mm();
      // The pupil's size term, when the run moved the pupil's size: zero at the size the run's targets had in the middle, its parts fitted with a prior of none.
      if (varied) {
        std::vector<double> sizes;
        for (const Observation& o : obs) {
          if (std::isfinite(o.d)) sizes.push_back(o.d);
        }
        st.pupil_term = !sizes.empty();
        if (st.pupil_term) st.eye.pupil_size.reference_mm = median(sizes);
      }
      turn_into_head(obs, head);
      job.start = std::move(st);
      job.here = here;
      job.view = view;
      job.active = true;
    }
    // Both eyes together (PLUGINS-SPEC 8.5.3), each aimed again from where the fit puts it until that settles.
    std::string terms_said;  // each eye's pupil terms: where it sits off the axis with P4, and its size term when the run gave one
    const bool fitted_once = fit_jobs(jobs, pr, head, distance, head_fit);
    for (int e = 0; e < kEyeCount; ++e) {
      EyeJob& job = jobs[static_cast<std::size_t>(e)];
      if (!job.active) continue;
      if (!fitted_once) {
        note(std::string(eye_key(e)) + ": the targets are out of the model's reach (check the camera settings)");
        continue;
      }
      auto& obs = job.obs;
      FitStart& st = job.start;
      FitEnd& end = job.end;
      const Vec3 here = job.here;
      found_eyes[static_cast<std::size_t>(e)] = here;
      // With P4 (P4-SPEC 9): its part settled on the eye as fitted, what the model leaves at the targets said.
      Json p4_values;
      std::vector<eye_p4::Target> p4_seen;
      const eye_p4::Placed placed_p4{end.eye, st.lights, end.glint_offset};
      if (with_p4) {
        p4_seen = p4_targets(samples, e, &here, distance, head);
        for (eye_p4::Target& t : p4_seen) {  // where each target's wander had the eye, so what the model leaves there is its own
          if (t.target >= 0 && static_cast<std::size_t>(t.target) < end.shifts.size()) t.shift = end.shifts[static_cast<std::size_t>(t.target)];
        }
        std::string message;
        const bool settled = eye_p4::settle(population_of(s), placed_p4, end.p4_values, p4_seen, p4_values, message);
        if (!message.empty()) note(std::string(eye_key(e)) + ": " + message);
        if (!settled) continue;
      }

      // What the model leaves at the targets, as angles: its error, its own.
      double seen_weight = 0;  // the targets: one each, however many observations the pupil's size told them into
      double model2 = 0, model_worst = 0;
      std::vector<second_stage::Row> stage_rows;  // the same, for the second stage: the model's gaze beside where the eye was asked to look
      auto leave = [&](double target_h, double target_v, double h, double v, double weight, int target) {
        const double off = fick_angle_between(target_h, target_v, h, v);
        model2 += weight * off * off;
        model_worst = std::max(model_worst, off);
        seen_weight += weight;
        stage_rows.push_back({.model_h = h, .model_v = v, .target_h = target_h, .target_v = target_v, .weight = weight, .target = target});
      };
      if (with_p4) {
        for (std::size_t k = 0; k < p4_seen.size(); ++k) {
          const auto& o = p4_seen[k];
          eye_p4::Solved solved;
          if (eye_p4::gaze(o.seen, placed_p4, p4_values, solved)) leave(o.h, o.v, solved.h, solved.v, 1.0, static_cast<int>(k));
        }
      } else {
        const auto gaze = gaze_at(end.eye, st.lights, glints, end.glint_offset, obs);
        for (std::size_t k = 0; k < obs.size(); ++k) {
          if (std::isfinite(gaze[k].first)) leave(obs[k].h, obs[k].v, gaze[k].first, gaze[k].second, obs[k].weight, obs[k].target);
        }
      }
      const int seen = static_cast<int>(std::lround(seen_weight));
      if (seen < 5) {
        note(std::string(eye_key(e)) + ": the model doesn't reach the targets (check the camera settings)");
        continue;
      }
      const double model_rms = std::sqrt(model2 / seen_weight);
      if (model_rms > 5.0) {
        char buf[160];
        std::snprintf(buf, sizeof buf, "%s: the model misses the targets by %.1f° (check the camera settings)",
                      eye_key(e), model_rms);
        note(buf);
        continue;
      }
      eye.values[eye_key(e)] = eye_values(end.eye, st.lights, end.glint_offset, glints, end.fitted, end.priors,
                                          corners_in_effect(current, e, end.eye.shape), end.rejected);
      for (const Json& r : end.rejected) {  // said, not hidden: what was left out and how far it was
        char buf[200];
        std::snprintf(buf, sizeof buf, "%s: left out the %s at (%.1f°, %.1f°), %.0f px from the model's (the others %.1f px)", eye_key(e),
                      r["input"].get<std::string>().c_str(), r["h"].get<double>(), r["v"].get<double>(), r["off_px"].get<double>(),
                      r["typical_px"].get<double>());
        note(buf);
      }
      if (with_p4) eye.values[eye_key(e)]["p4"] = p4_values;
      if (with_p4) {  // said, not hidden: where the pupil sits off the axis P1 and P4 follow
        const double nasal = e == 0 ? end.eye.pupil_decentration_h : -end.eye.pupil_decentration_h, up = end.eye.pupil_decentration_v;
        char buf[200];
        std::snprintf(buf, sizeof buf, "%s: the pupil sits %.1f° %s and %.1f° %s of the axis P1 and P4 follow", eye_key(e), std::abs(nasal),
                      nasal >= 0 ? "nasal" : "temporal", std::abs(up), up >= 0 ? "above" : "below");
        terms_said += (terms_said.empty() ? "" : "; ") + std::string(buf);
      }
      if (const PupilSizeTerm& t = end.eye.pupil_size; t.fitted()) {  // said, not hidden: what the pupil's size does to the pupil's center
        char buf[200];
        std::snprintf(buf, sizeof buf, "%s: the pupil's size shifts its center %.3f mm to the right and %.3f mm up per mm of diameter (about %.2f° of gaze per mm)",
                      eye_key(e), t.shift[0], t.shift[1], std::hypot(t.shift[0], t.shift[1]) / end.eye.shape.pupil_distance_mm / kRadPerDeg);
        terms_said += (terms_said.empty() ? "" : "; ") + std::string(buf);
      }
      if (Point c; center_seen(samples, e, *rig, end.eye.shape, population_of(s), here, with_p4, c)) {
        eye.values[eye_key(e)]["center_seen_px"] = {{"x", c.x}, {"y", c.y}};  // where the head was
      }
      // How far this eye's targets went: beyond them the model extrapolates (the gaze basis, 8.8).
      GazeRange range;
      if (with_p4) {
        for (const auto& o : p4_seen) range.add(o.h, o.v);
      } else {
        for (const auto& o : obs) range.add(o.h, o.v);
      }
      eye.values[eye_key(e)]["range_deg"] = range.to_json();
      // The model's own error at the targets.
      eye.quality["error_deg"][eye_key(e)] = model_rms;
      eye.quality["max_error_deg"][eye_key(e)] = model_worst;
      eye.quality["targets"][eye_key(e)] = seen;
      char buf[160];
      std::snprintf(buf, sizeof buf, "%s %.2f° (max %.2f°)", eye_key(e), model_rms, model_worst);
      summary += std::string(summary.empty() ? "" : ", ") + buf;
      // The second stage, when chosen (PLUGINS-SPEC 8.5.3, D547): a ridge on what the model leaves, beside the model's own gaze;
      // its record says what it fitted and how it did on the targets left out, or why it was not fitted.
      if (const second_stage::Order order = second_stage::order_of(s.get(second_stage_)); order != second_stage::Order::Off) {
        const second_stage::Fit stage = second_stage::fit(stage_rows, order, s.get(second_stage_lambda_), s.get(second_stage_large_));
        eye.values[eye_key(e)]["second_stage"] = stage.to_json();
        said_second_stage(eye.quality, e, stage, s.get(second_stage_large_), note);
      }
    }
    if (eye.values.empty()) {
      result.message = summary;
      return result;
    }
    result.models.push_back(std::move(eye));  // the eye model first, then the head model
    std::string head_said;
    add_head_model(result, result.models.front(), found_eyes, head_said, placed_at != nullptr,
                   seen == TargetEyes::Both ? nullptr : placed_at.get());
    if (seen == TargetEyes::Both) keep_head_report(result, head_fit);  // one eye seen: the head model keeps the last report
    result.ok = true;
    result.message = "gaze error " + summary;
    if (!terms_said.empty()) result.message += "; " + terms_said;
    if (!head_said.empty()) result.message += "; " + head_said;
    return result;
  }

  Param<double> amplitude_, settle_, collect_;
  Param<int> repeats_;  // how many times the whole grid is shown
  std::string amplitude_path_, aspect_path_, repeats_path_;
  std::string targets_path_;  // how many targets Start calibration shows
  Param<std::string> targets_, aspect_;
  In<out::PupilCenter> center_;
  In<out::Glints> glints_;
  In<out::P4> p4_;
  In<out::TorsionAngle> torsion_;
  In<out::IrisSize> iris_;
  In<out::PupilEllipse> ellipse_;
  In<out::PupilSize> size_;
  Out<out::EyeAngles> angles_;
  Out<out::EyeModelAngles> model_angles_;
  Param<std::string> second_stage_;
  Param<double> second_stage_lambda_, second_stage_large_;
  Out<out::EyeOrientation> orientation_;
  In<out::HeadOrientation> head_;
  BothEyesGaze both_;
  Out<out::GazeScreenPoint> screen_;
  GazeOnScreen on_screen_;  // each eye's point on the screen, as every calibration works it out
  std::shared_ptr<const Model> decoded_eye_;
  std::array<Decoded, kEyeCount> eyes_{};
  // Following the head (PLUGINS-SPEC 8.12, part 2b).
  Param<bool> follow_head_;
  In<out::HeadSlip> slip_;
  In<out::HeadPosition> position_;
  ModelOut eye_model_, head_model_, torsion_model_;  // what it fits
  Param<bool> torsion_one_;  // Drift correction also sets the torsion reference
  std::string torsion_one_path_;
  std::array<GlobeOf, kEyeCount> globes_;           // each eye's globe this frame (place_eyes)
  std::array<Eye3D, kEyeCount> now_{};               // each eye, its camera where it is this frame
  std::array<std::vector<Vec3>, kEyeCount> lights_;  // the lights there, the eye's frame
  std::array<std::vector<Vec3>, kEyeCount> lights_at_calibration_;
  std::array<std::size_t, kEyeCount> lights_set_said_{std::numeric_limits<std::size_t>::max(), std::numeric_limits<std::size_t>::max()};  // the count of lights last said to differ from the calibration's
  std::array<Quaternion, kEyeCount> turn_{};         // how its camera has turned in the head's frame
  struct ScaleCache {
    std::shared_ptr<const Rig> rig;
    int camera = -1;
    double mm_per_px = kNaN;
  };
  std::array<ScaleCache, kEyeCount> scale_cache_{};   // the rig's pixel size at each eye, per rig and camera
  std::array<double, kEyeCount> pupil_scale_{};       // the pupil's mm per px this frame: the rig's, the head's move since the calibration in it

  /// Calibrate by hand (PLUGINS-SPEC 8.8.1): the frame shown when it starts, held with its cameras'
  /// images. calibration.placing gives them and where placing starts, .preview how a placement shows
  /// before it's applied, .place fits it (refused, the frame kept, when it doesn't fit).
  class ByHandRun : public CalibrationRun {
   public:
    ByHandRun(EyeModelCalibration& cal, const ProcedureInfo& info, RunControl& core)
        : cal_(cal), core_(core), procedure_(info.id), held_(core.latest()) {
      core_.event("placed by hand on frame " + std::to_string(held_.sample->info.frame_number), held_.sample->info.frame_number);
    }
    void frame(const RunFrame&) override {}  // the frame held: nothing per frame
    [[nodiscard]] Json status() const override {
      return {{"by_hand", true}, {"frame", held_.sample->info.frame_number}, {"target", 0}, {"targets", 0},
              {"phase", "placing"}, {"progress", 0.0}};
    }
    [[nodiscard]] std::optional<RunCollected> collected() override {
      std::lock_guard lock(mutex_);
      if (!placed_ || taken_) return std::nullopt;
      taken_ = true;
      return std::move(collected_);
    }
    Json command(const std::string& name, const Json& params) override {
      if (name == "placing") return placing();
      if (name == "preview") {
        if (!params.is_object()) throw CommandError("placed: as calibration.place takes it");
        return cal_.placing(procedure_, TaggedSample{0, Target{}, held_.sample, params, {}, held_.cameras}, core_.models(),
                            *core_.settings());
      }
      if (name == "place") return place(params);
      return CalibrationRun::command(name, params);
    }

   private:
    /// The frame held: each camera's image (gray, base64, with its roi on the sensor), the views,
    /// and what the calibration says to draw and where placing starts.
    [[nodiscard]] Json placing() const {
      Json what = cal_.placing(procedure_, TaggedSample{0, Target{}, held_.sample, Json(), {}, held_.cameras}, core_.models(),
                               *core_.settings());
      Json imgs = Json::array();
      for (const auto& im : *held_.cameras) {
        std::string pixels;
        append_base64(pixels, im.gray.data(), im.gray.size());
        imgs.push_back({{"camera", im.camera},
                        {"roi", {im.roi.x, im.roi.y, im.roi.width, im.roi.height}},
                        {"width", im.width},
                        {"height", im.height},
                        {"pixels", std::move(pixels)}});
      }
      Json views = Json::array();
      const SampleBlock& held = *held_.sample;
      const SampleLayout& layout = held.layout();
      for (int v = 0; v < layout.view_count(); ++v) {
        const ViewInfo& vi = held.info.views[static_cast<std::size_t>(v)];
        views.push_back({{"eye", to_string(layout.view_eye(v))},
                         {"camera", vi.camera},
                         {"tracked", vi.tracked},
                         {"region", {vi.region.x, vi.region.y, vi.region.width, vi.region.height}}});
      }
      return {{"component", cal_.id()}, {"procedure", procedure_}, {"frame", held.info.frame_number},
              {"images", std::move(imgs)}, {"views", std::move(views)}, {"placing", std::move(what)}};
    }
    /// What the person placed: fitted dry first, refused when it doesn't fit.
    Json place(const Json& placed) {
      if (!placed.is_object()) {
        throw CommandError("placed: {\"left\": {\"center\": [x, y], \"mm_per_px\": s, \"shape\": {...}, "
                           "\"alpha_deg\": [h, v], \"iris_px\": w}, \"right\": {...}, \"zero\": false}");
      }
      const TaggedSample frame{0, Target{}, held_.sample, placed, {}, held_.cameras};
      const FitResult dry = cal_.fit(procedure_, {frame}, core_.models(), *core_.settings());
      if (!dry.ok) throw CommandError(dry.message);
      std::lock_guard lock(mutex_);
      if (placed_) throw CommandError("placed already: it's being fitted");
      RunCollected c;
      c.samples = {frame};
      c.frame_number = held_.sample->info.frame_number;
      // The zero's frame is kept with its images: the zero can be looked at again without the video.
      if (placed.value("zero", false)) c.images = held_.cameras;
      collected_ = std::move(c);
      placed_ = true;
      return Json::object();
    }

    EyeModelCalibration& cal_;
    RunControl& core_;
    const std::string procedure_;
    const HeldFrame held_;
    std::mutex mutex_;
    bool placed_ = false, taken_ = false;
    std::optional<RunCollected> collected_;
  };

  /// From eye movements (PLUGINS-SPEC 8.8.4): each globe placed where its iris unwraps the same on
  /// every frame but for torsion (iris_fit.hpp), refined as the frames come; no targets, nothing asked
  /// of the subject. The frames kept for the eye positions they add (up to kMostFrames); after the
  /// first kCollectSeconds, one reference moment for both eyes, chosen from the frames alone and
  /// kept; from where Calibrate by hand starts, a coarse look, then rounds of Nelder–Mead on the frames
  /// so far, until the eyes have turned kCoverageDeg each way across and each globe has stayed within
  /// kSettledPx and kSettledSize for kSettleSeconds. Then the same fit from two other reference
  /// moments: their spread is how well each globe is known (the reference frame moves it most). The
  /// placement goes to fit_by_hand, as a hand's would.
  class MovementsRun : public CalibrationRun {
   public:
    MovementsRun(const EyeModelCalibration& cal, RunControl& core)
        : cal_(cal), core_(core), models_(core.models()), settings_(core.settings()), rig_(settings_->rig_ptr()),
          started_(now()) {
      const auto head = models_.get(cal_.head_model_);
      head_ = head ? calibrated_head(head->values) : Pose{};
      progress_ = {{"phase", "collecting"}, {"progress", 0.0}, {"message", "waiting for frames"}, {"done", false}};
      core_.cameras_every(kFrameSeconds);
      worker_ = std::thread([this] { work(); });
    }
    ~MovementsRun() override {
      stop_ = true;
      if (worker_.joinable()) worker_.join();
      core_.cameras_every(-1);
    }

    /// Each frame with its cameras' images (about 25 a second), kept for the worker.
    void frame(const RunFrame& f) override {
      if (!f.cameras || done_) return;
      std::lock_guard lock(pending_mutex_);
      if (pending_.size() >= kMostPending) pending_.erase(pending_.begin());
      pending_.push_back({std::shared_ptr<const SampleBlock>(SampleBlock::copy_of(*f.sample)), f.cameras});
    }
    [[nodiscard]] bool outlasts_tracking() const override { return true; }
    [[nodiscard]] Json status() const override {
      std::lock_guard lock(progress_mutex_);
      return {{"refines", true},
              {"target", 0},
              {"targets", 0},
              {"phase", progress_.value("phase", "collecting")},
              {"progress", progress_.value("progress", 0.0)},
              {"message", progress_.value("message", "")}};
    }
    [[nodiscard]] std::optional<RunCollected> collected() override {
      if (!done_ || taken_.exchange(true)) return std::nullopt;
      core_.cameras_every(-1);
      RunCollected c;
      c.samples.push_back(result());
      c.frame_number = c.samples.back().sample ? c.samples.back().sample->info.frame_number : 0;
      return c;
    }
    Json command(const std::string& name, const Json& params) override {
      if (name == "refining") {
        std::lock_guard lock(progress_mutex_);
        return progress_;
      }
      if (name == "finish") {
        finish_ = true;
        return Json::object();
      }
      return CalibrationRun::command(name, params);
    }

   private:
    /// The worker: rounds of refining on the frames so far, until done, finished or stopped.
    void work() {
      while (!stop_) {
        const double started = now();
        Json p;
        try {
          p = refine();
        } catch (const std::exception& e) {
          p = progress();
          p["message"] = std::string("it failed: ") + e.what();
          p["done"] = true;
        }
        const bool done = p.value("done", false) || finish_;
        {
          std::lock_guard lock(progress_mutex_);
          progress_ = std::move(p);
        }
        core_.changed();
        if (done) {
          done_ = true;  // the last thing it does: result() reads what it found
          return;
        }
        if (now() - started < 0.05) std::this_thread::sleep_for(std::chrono::milliseconds(50));  // waiting for frames
      }
    }

    Json refine() {
      absorb();
      if (phase_ == Phase::Collecting) {
        begin_fit();
      } else if (phase_ == Phase::Fitting) {
        fit_round();
      } else if (phase_ == Phase::Checking) {
        check();
      }
      return progress();
    }

    TaggedSample result() {
      TaggedSample t;
      t.sample = reference_ ? reference_ : (shown_.sample ? shown_.sample : nullptr);
      // The reference moment's cameras' images, from its frames: the torsion reference's frame.
      if (reference_) {
        auto cameras = std::make_shared<std::vector<HeldImage>>();
        for (int e = 0; e < kEyeCount; ++e) {
          const EyeFit& f = eyes_[static_cast<std::size_t>(e)];
          const int v = reference_->layout().view_of(static_cast<Eye>(e));
          if (!f.on || v < 0 || f.ref >= frames_[static_cast<std::size_t>(e)].size()) continue;
          const int camera = reference_->info.views[static_cast<std::size_t>(v)].camera;
          if (std::any_of(cameras->begin(), cameras->end(), [&](const HeldImage& im) { return im.camera == camera; })) continue;
          const IrisFrame& fr = frames_[static_cast<std::size_t>(e)][f.ref];
          HeldImage im;
          im.camera = camera;
          im.roi = {fr.view.x0, fr.view.y0, fr.view.width, fr.view.height};
          im.width = fr.view.width;
          im.height = fr.view.height;
          im.gray.assign(fr.view.data, fr.view.data + static_cast<std::ptrdiff_t>(fr.view.width) * fr.view.height);
          cameras->push_back(std::move(im));
        }
        t.cameras = std::move(cameras);
      }
      Json placed = {{"zero", false}};
      Json quality = Json::object();
      std::string summary;
      for (int e = 0; e < kEyeCount; ++e) {
        const EyeFit& f = eyes_[static_cast<std::size_t>(e)];
        if (!f.on) continue;
        placed[eye_key(e)] = hand_at(e, f.globe);
        quality[eye_key(e)] = eye_quality(e);
        char b[200];
        std::snprintf(b, sizeof b, "%s%s globe at (%.1f, %.1f) px, %.4f mm a pixel%s", summary.empty() ? "" : "; ", eye_key(e),
                      f.globe.cx, f.globe.cy, f.globe.f, std::isfinite(f.spread_px) ? "" : " (how well: not checked)");
        summary += b;
        if (std::isfinite(f.spread_px)) {
          std::snprintf(b, sizeof b, ", within %.1f px and %.1f %% with other reference moments", f.spread_px, 100 * f.spread_size);
          summary += b;
        }
      }
      placed["quality"] = quality;
      placed["summary"] = summary;
      t.placed = std::move(placed);
      return t;
    }

   private:
    static constexpr std::size_t kMostPending = 64;
    static constexpr double kFrameSeconds = 0.04;     // the cameras' images about 25 times a second
    static constexpr std::size_t kMostFrames = 300;  // frame sets kept
    static constexpr double kCellPx = 10;            // the pupil's place, binned: a frame adds when its bin is short
    static constexpr int kPerCell = 3;
    static constexpr std::size_t kLeastFrames = 30;   // before the fit starts
    static constexpr std::size_t kSettledFrames = 100;
    static constexpr double kCollectSeconds = 2.0;
    static constexpr double kSettleSeconds = 3.0, kSettledPx = 0.5, kSettledSize = 0.01;
    // How far the eyes must have turned across, horizontally and vertically, through the model so far: a
    // floor (less, the eyes barely moved: the globe is weakly placed); how far they did is reported.
    static constexpr double kCoverageDeg = 10;
    static constexpr double kSizeBound = 1.3;   // the globe's size within 30 % of where it starts
    enum class Phase : std::uint8_t { Collecting, Fitting, Checking, Done };
    struct Pending {
      std::shared_ptr<const SampleBlock> sample;
      std::shared_ptr<const std::vector<HeldImage>> images;
    };
    struct EyeFit {
      bool on = false;     // placing found where to start
      Json start;          // where Calibrate by hand starts (its center, size, shape, alpha)
      Json corners;        // the eye's corners there, if any
      Globe globe;         // now: where it shows (px) and its pixel size (mm a pixel)
      double start_f = 0;
      std::size_t ref = 0;  // the reference's frame, in frames
      std::vector<double> scores;
      std::vector<std::pair<double, Globe>> history;  // (when, the globe then)
      double h_min = kNaN, h_max = kNaN, v_min = kNaN, v_max = kNaN;
      double spread_px = kNaN, spread_size = kNaN;
      std::map<std::pair<long, long>, int> cells;
      std::uint64_t last_frame = 0;
      Point last_pupil{kNaN, kNaN};
    };

    /// The frames that came since: each eye's iris frame, kept when it adds eye positions.
    void absorb() {
      std::vector<Pending> got;
      {
        std::lock_guard lock(pending_mutex_);
        got.swap(pending_);
      }
      for (auto& p : got) {
        if (!p.sample || !p.images) continue;
        ++seen_;
        const SampleBlock& s = *p.sample;
        std::array<IrisFrame, kEyeCount> f{};
        std::array<bool, kEyeCount> ok{};
        std::map<int, std::shared_ptr<const std::vector<std::uint8_t>>> shared;  // a camera's pixels, once
        for (int e = 0; e < kEyeCount; ++e) ok[static_cast<std::size_t>(e)] = frame_of(s, *p.images, e, shared, f[static_cast<std::size_t>(e)]);
        if (!ok[0] && !ok[1]) continue;
        ++usable_;
        for (int e = 0; e < kEyeCount; ++e) {
          auto& fit = eyes_[static_cast<std::size_t>(e)];
          auto& fr = f[static_cast<std::size_t>(e)];
          if (!ok[static_cast<std::size_t>(e)]) continue;
          if (std::isfinite(fit.last_pupil.x) && fr.frame > fit.last_frame) {
            fr.speed = std::hypot(fr.pupil.x - fit.last_pupil.x, fr.pupil.y - fit.last_pupil.y) / static_cast<double>(fr.frame - fit.last_frame);
          }
          fit.last_frame = fr.frame;
          fit.last_pupil = fr.pupil;
        }
        if (!starts_) find_starts(p.sample, p.images);
        bool adds = false;
        for (int e = 0; e < kEyeCount; ++e) {
          if (ok[static_cast<std::size_t>(e)] && eyes_[static_cast<std::size_t>(e)].cells[cell_of(f[static_cast<std::size_t>(e)].pupil)] < kPerCell) adds = true;
        }
        shown_ = p;
        if (!adds || kept_ >= kMostFrames) continue;
        for (int e = 0; e < kEyeCount; ++e) {
          if (!ok[static_cast<std::size_t>(e)]) continue;
          auto& fit = eyes_[static_cast<std::size_t>(e)];
          ++fit.cells[cell_of(f[static_cast<std::size_t>(e)].pupil)];
          frames_[static_cast<std::size_t>(e)].push_back(std::move(f[static_cast<std::size_t>(e)]));
        }
        samples_[s.info.frame_number] = p.sample;
        ++kept_;
      }
    }

    [[nodiscard]] static std::pair<long, long> cell_of(const Point& p) {
      return {std::lround(std::floor(p.x / kCellPx)), std::lround(std::floor(p.y / kCellPx))};
    }

    /// Eye `e`'s iris frame on sample `s`: its camera's pixels (shared between the eyes it sees), the
    /// pupil, its ellipse and the glints. False without a pupil and its ellipse.
    bool frame_of(const SampleBlock& s, const std::vector<HeldImage>& images, int e,
                  std::map<int, std::shared_ptr<const std::vector<std::uint8_t>>>& shared, IrisFrame& out) const {
      const int v = s.layout().view_of(static_cast<Eye>(e));
      if (v < 0 || !s.info.views[static_cast<std::size_t>(v)].tracked) return false;
      const auto pc = s.get(cal_.center_, v);
      const auto el = s.get(cal_.ellipse_, v);
      if (!pc.good() || !el.good() || !(el->ellipse.major > 0) || std::isnan(pc->center.x) || std::isnan(pc->center.y)) return false;
      const int camera = s.info.views[static_cast<std::size_t>(v)].camera;
      const HeldImage* image = nullptr;
      for (const auto& im : images) {
        if (im.camera == camera) image = &im;
      }
      if (!image || image->width <= 0 || image->height <= 0) return false;
      auto& pixels = shared[camera];
      if (!pixels) pixels = std::make_shared<const std::vector<std::uint8_t>>(image->gray);
      out.frame = s.info.frame_number;
      out.pixels = pixels;
      out.view = GrayView{.data = pixels->data(), .width = image->width, .height = image->height, .stride = image->width,
                          .x0 = image->roi.x, .y0 = image->roi.y};
      out.pupil = {pc->center.x, pc->center.y};
      out.pupil_r = el->ellipse.major / 2;
      out.roundness = el->ellipse.minor / el->ellipse.major;
      if (const auto g = s.get(cal_.glints_, v); g.good()) {
        for (std::int32_t k = 0; k < g->glints.count; ++k) {
          const auto& it = g->glints.items[static_cast<std::size_t>(k)];
          if (std::isnan(it.position.x) || std::isnan(it.position.y)) continue;
          const double r = glint_radius(it.size) + 2;  // the torsion step's halo
          out.masks.push_back({.x = it.position.x, .y = it.position.y, .r2 = r * r});
        }
      }
      return true;
    }

    /// Where Calibrate by hand starts on this frame (placing): each eye's start and corners.
    void find_starts(const std::shared_ptr<const SampleBlock>& sample, const std::shared_ptr<const std::vector<HeldImage>>& images) {
      const Json p = cal_.placing("by_hand", TaggedSample{0, Target{}, sample, Json(), {}, images}, models_, *settings_);
      const Json eyes = p.value("eyes", Json::object());
      for (int e = 0; e < kEyeCount; ++e) {
        const Json eye = eyes.value(eye_key(e), Json());
        if (!eye.is_object() || !eye.contains("start") || !eye.contains("pupil")) continue;
        auto& fit = eyes_[static_cast<std::size_t>(e)];
        fit.start = eye["start"];
        if (eye.contains("corners")) fit.corners = {{"inner", eye["corners"]["inner"]}, {"outer", eye["corners"]["outer"]}};
        const Json c = fit.start["center"];
        fit.globe = {c[0].get<double>(), c[1].get<double>(), fit.start.value("mm_per_px", 0.0)};
        fit.start_f = fit.globe.f;
        fit.on = fit.start_f > 0;
        starts_ = starts_ || fit.on;
      }
    }

    /// The placement for eye `e` with its globe at `g`: the start's shape and alpha, the corners.
    [[nodiscard]] Json hand_at(int e, const Globe& g) const {
      const EyeFit& f = eyes_[static_cast<std::size_t>(e)];
      Json h = f.start;
      h["center"] = {g.cx, g.cy};
      h["mm_per_px"] = g.f;
      if (f.corners.is_object()) h["corners"] = f.corners;
      return h;
    }

    /// The eye as a hand placing it so would place it, on `frame`.
    bool eye_at(int e, const Globe& g, const SampleBlock& frame, Eye3D& eye) const {
      EyeView view;
      bool shaped = false;
      std::string why;
      return cal_.eye_as_placed(hand_at(e, g), frame, *rig_, e, head_, models_, *settings_, view, eye, shaped, why);
    }

    /// The loss for eye `e` with its globe at `g`, the reference frame `ref`: 0 beyond the size's bound.
    [[nodiscard]] double score(int e, const Globe& g, std::size_t ref) const {
      const EyeFit& f = eyes_[static_cast<std::size_t>(e)];
      if (!(g.f > 0) || std::abs(std::log(g.f / f.start_f)) >= std::log(kSizeBound) || !reference_) return 0;
      Eye3D eye;
      if (!eye_at(e, g, *reference_, eye)) return 0;
      return iris_mean_correlation(frames_[static_cast<std::size_t>(e)], ref, eye);
    }

    /// Each eye that's on, at once.
    template <class F>
    void each_eye(F f) {
      std::array<std::future<void>, kEyeCount> runs;
      for (int e = 0; e < kEyeCount; ++e) {
        if (eyes_[static_cast<std::size_t>(e)].on) runs[static_cast<std::size_t>(e)] = std::async(std::launch::async, [&f, e] { f(e); });
      }
      for (auto& r : runs) {
        if (r.valid()) r.get();
      }
    }

    /// After the first seconds: the reference moment, then a coarse look around each start.
    void begin_fit() {
      if (!starts_ || kept_ < kLeastFrames || now() - started_ < kCollectSeconds) return;
      const bool both = eyes_[0].on && eyes_[1].on;
      std::array<std::size_t, kEyeCount> refs{frames_[0].size(), frames_[1].size()};
      if (both) {
        refs = iris_reference_frames(frames_);
      } else {
        for (int e = 0; e < kEyeCount; ++e) {
          if (eyes_[static_cast<std::size_t>(e)].on) refs[static_cast<std::size_t>(e)] = iris_reference_frame(frames_[static_cast<std::size_t>(e)]);
        }
      }
      std::uint64_t moment = 0;
      for (int e = 0; e < kEyeCount; ++e) {
        auto& f = eyes_[static_cast<std::size_t>(e)];
        if (!f.on) continue;
        if (refs[static_cast<std::size_t>(e)] >= frames_[static_cast<std::size_t>(e)].size()) return;  // no steady moment yet
        f.ref = refs[static_cast<std::size_t>(e)];
        moment = frames_[static_cast<std::size_t>(e)][f.ref].frame;
      }
      reference_ = samples_[moment];
      reference_frame_ = moment;
      each_eye([&](int e) {
        auto& f = eyes_[static_cast<std::size_t>(e)];
        Globe best = f.globe;
        double best_score = score(e, best, f.ref);
        for (double dx = -45; dx <= 45; dx += 15) {
          for (double dy = -45; dy <= 45; dy += 15) {
            for (const double sf : {0.85, 1.0, 1.15}) {
              const Globe g{f.globe.cx + dx, f.globe.cy + dy, f.globe.f * sf};
              if (const double v = score(e, g, f.ref); v > best_score) best_score = v, best = g;
            }
          }
        }
        f.globe = best;
        f.scores.push_back(best_score);
        f.history.emplace_back(now(), best);
      });
      phase_ = Phase::Fitting;
    }

    /// A round of Nelder–Mead on the frames so far, from where each globe is.
    void fit_round() {
      each_eye([&](int e) {
        auto& f = eyes_[static_cast<std::size_t>(e)];
        const Globe g = globe_nelder_mead(f.globe, [&](const Globe& t) { return score(e, t, f.ref); }, 2.0, 0.02, 16);
        f.globe = g;
        f.scores.push_back(score(e, g, f.ref));
        f.history.emplace_back(now(), g);
        coverage(e);
      });
      bool settled = kept_ >= kSettledFrames;
      for (int e = 0; e < kEyeCount; ++e) {
        if (eyes_[static_cast<std::size_t>(e)].on) settled = settled && covered(e) && steady(e);
      }
      if (settled) phase_ = Phase::Checking;
    }

    /// How far eye `e` turned on the frames kept, through the model so far.
    void coverage(int e) {
      auto& f = eyes_[static_cast<std::size_t>(e)];
      Eye3D eye;
      if (!reference_ || !eye_at(e, f.globe, *reference_, eye)) return;
      f.h_min = f.v_min = kNaN;
      f.h_max = f.v_max = kNaN;
      for (const IrisFrame& fr : frames_[static_cast<std::size_t>(e)]) {
        Vec3 axis;
        if (!eye_pupil_axis(eye, fr.pupil.x, fr.pupil.y, axis)) continue;
        const Target t = fick_of(line_of_sight(axis, eye.alpha_h, eye.alpha_v, 0.0, eye.primary_pitch_deg));
        f.h_min = std::isnan(f.h_min) ? t.h : std::min(f.h_min, t.h);
        f.h_max = std::isnan(f.h_max) ? t.h : std::max(f.h_max, t.h);
        f.v_min = std::isnan(f.v_min) ? t.v : std::min(f.v_min, t.v);
        f.v_max = std::isnan(f.v_max) ? t.v : std::max(f.v_max, t.v);
      }
    }
    [[nodiscard]] bool covered(int e) const {
      const EyeFit& f = eyes_[static_cast<std::size_t>(e)];
      return f.h_max - f.h_min >= kCoverageDeg && f.v_max - f.v_min >= kCoverageDeg;
    }
    /// The globe within kSettledPx and kSettledSize of where it is now, over the last kSettleSeconds.
    [[nodiscard]] bool steady(int e) const {
      const EyeFit& f = eyes_[static_cast<std::size_t>(e)];
      if (f.history.empty() || f.history.front().first > now() - kSettleSeconds) return false;
      const Globe& last = f.history.back().second;
      for (auto it = f.history.rbegin(); it != f.history.rend() && it->first >= now() - kSettleSeconds; ++it) {
        if (std::hypot(it->second.cx - last.cx, it->second.cy - last.cy) > kSettledPx ||
            std::abs(it->second.f / last.f - 1) > kSettledSize) {
          return false;
        }
      }
      return true;
    }
    /// How far the globe moved over the last kSettleSeconds (px), for the interface.
    [[nodiscard]] double moved(int e) const {
      const EyeFit& f = eyes_[static_cast<std::size_t>(e)];
      if (f.history.empty()) return kNaN;
      const Globe& last = f.history.back().second;
      double most = 0;
      for (auto it = f.history.rbegin(); it != f.history.rend() && it->first >= now() - kSettleSeconds; ++it) {
        most = std::max(most, std::hypot(it->second.cx - last.cx, it->second.cy - last.cy));
      }
      return most;
    }

    /// Settled: the same fit from two other reference moments; their spread from it.
    void check() {
      std::vector<std::uint64_t> skip{reference_frame_};
      for (int k = 0; k < 2; ++k) {
        const bool both = eyes_[0].on && eyes_[1].on;
        std::array<std::size_t, kEyeCount> refs{frames_[0].size(), frames_[1].size()};
        if (both) {
          refs = iris_reference_frames(frames_, skip);
        } else {
          // One eye: its roundest frame not yet used.
          for (int e = 0; e < kEyeCount; ++e) {
            if (!eyes_[static_cast<std::size_t>(e)].on) continue;
            std::vector<IrisFrame> rest;
            for (const auto& fr : frames_[static_cast<std::size_t>(e)]) {
              if (std::find(skip.begin(), skip.end(), fr.frame) == skip.end()) rest.push_back(fr);
            }
            const std::size_t i = iris_reference_frame(rest);
            if (i < rest.size()) {
              for (std::size_t j = 0; j < frames_[static_cast<std::size_t>(e)].size(); ++j) {
                if (frames_[static_cast<std::size_t>(e)][j].frame == rest[i].frame) refs[static_cast<std::size_t>(e)] = j;
              }
            }
          }
        }
        bool found = true;
        for (int e = 0; e < kEyeCount; ++e) {
          if (eyes_[static_cast<std::size_t>(e)].on && refs[static_cast<std::size_t>(e)] >= frames_[static_cast<std::size_t>(e)].size()) found = false;
        }
        if (!found) break;
        for (int e = 0; e < kEyeCount; ++e) {
          if (eyes_[static_cast<std::size_t>(e)].on) skip.push_back(frames_[static_cast<std::size_t>(e)][refs[static_cast<std::size_t>(e)]].frame);
        }
        each_eye([&](int e) {
          auto& f = eyes_[static_cast<std::size_t>(e)];
          const std::size_t ref = refs[static_cast<std::size_t>(e)];
          const Globe g = globe_nelder_mead(f.globe, [&](const Globe& t) { return score(e, t, ref); }, 2.0, 0.02, 30);
          const double px = std::hypot(g.cx - f.globe.cx, g.cy - f.globe.cy), size = std::abs(g.f / f.globe.f - 1);
          f.spread_px = std::isnan(f.spread_px) ? px : std::max(f.spread_px, px);
          f.spread_size = std::isnan(f.spread_size) ? size : std::max(f.spread_size, size);
        });
      }
      phase_ = Phase::Done;
    }

    [[nodiscard]] Json eye_quality(int e) const {
      const EyeFit& f = eyes_[static_cast<std::size_t>(e)];
      Json q = {{"frames", frames_[static_cast<std::size_t>(e)].size()},
                {"reference_frame", reference_frame_},
                {"score", f.scores.empty() ? Json() : Json(f.scores.back())}};
      if (std::isfinite(f.h_min)) q["range_deg"] = {{"h", {f.h_min, f.h_max}}, {"v", {f.v_min, f.v_max}}};
      if (std::isfinite(f.spread_px)) q["spread"] = {{"px", f.spread_px}, {"size", f.spread_size}};
      return q;
    }

    /// How it stands, for the interface (calibration.refining): the phase and a message; per eye the
    /// globe, its score over the rounds, the eye positions so far and, once checked, its spread; and
    /// the latest frame with each eye as the model so far places it, to draw as placing by hand does.
    [[nodiscard]] Json progress() const {
      Json j;
      const char* phase = phase_ == Phase::Collecting ? "collecting" : phase_ == Phase::Fitting ? "fitting"
                          : phase_ == Phase::Checking ? "checking" : "done";
      j["phase"] = phase;
      j["done"] = phase_ == Phase::Done;
      j["frames"] = {{"seen", seen_}, {"usable", usable_}, {"kept", kept_}};
      double fraction = 0;
      std::string message;
      if (phase_ == Phase::Collecting) {
        message = !starts_ && seen_ > 0 && usable_ == 0
                      ? "no frame has both a pupil and its ellipse yet (the pupil step must give oi/pupil/ellipse)"
                      : "collecting frames: " + std::to_string(kept_) + " kept so far";
        fraction = 0.1 * std::min(1.0, static_cast<double>(kept_) / kLeastFrames);
      } else {
        double cover = 1;
        std::string eyes_text;
        for (int e = 0; e < kEyeCount; ++e) {
          const EyeFit& f = eyes_[static_cast<std::size_t>(e)];
          if (!f.on || std::isnan(f.h_min)) continue;
          cover = std::min({cover, (f.h_max - f.h_min) / kCoverageDeg, (f.v_max - f.v_min) / kCoverageDeg});
          char b[160];
          std::snprintf(b, sizeof b, "%s%s %.0f° × %.0f°, moved %.1f px", eyes_text.empty() ? "" : "; ", eye_key(e),
                        f.h_max - f.h_min, f.v_max - f.v_min, moved(e));
          eyes_text += b;
        }
        fraction = phase_ == Phase::Done ? 1.0 : phase_ == Phase::Checking ? 0.95 : 0.1 + 0.8 * std::clamp(cover, 0.0, 1.0);
        char b[120];
        std::snprintf(b, sizeof b, " (the eyes need %.0f° × %.0f° across; settled: within %.1f px over %.0f s)", kCoverageDeg,
                      kCoverageDeg, kSettledPx, kSettleSeconds);
        message = phase_ == Phase::Done       ? "done"
                  : phase_ == Phase::Checking ? "settled: fitting again from other reference moments"
                                              : eyes_text + b;
      }
      j["progress"] = fraction;
      j["message"] = message;
      if (reference_) j["reference_frame"] = reference_frame_;
      Json eyes = Json::object();
      for (int e = 0; e < kEyeCount; ++e) {
        const EyeFit& f = eyes_[static_cast<std::size_t>(e)];
        if (!f.on) continue;
        Json eye = eye_quality(e);
        eye["globe"] = {{"center", {f.globe.cx, f.globe.cy}}, {"mm_per_px", f.globe.f}};
        eye["scores"] = f.scores;
        eyes[eye_key(e)] = std::move(eye);
      }
      // The latest frame, each eye on it as the model so far places it.
      if (shown_.sample && shown_.images) {
        const SampleBlock& s = *shown_.sample;
        Json images = Json::array();
        for (const auto& im : *shown_.images) {
          std::string pixels;
          append_base64(pixels, im.gray.data(), im.gray.size());
          images.push_back({{"camera", im.camera},
                            {"roi", {im.roi.x, im.roi.y, im.roi.width, im.roi.height}},
                            {"width", im.width},
                            {"height", im.height},
                            {"pixels", std::move(pixels)}});
        }
        Json views = Json::array();
        const SampleLayout& layout = s.layout();
        for (int v = 0; v < layout.view_count(); ++v) {
          const ViewInfo& vi = s.info.views[static_cast<std::size_t>(v)];
          views.push_back({{"eye", to_string(layout.view_eye(v))},
                           {"camera", vi.camera},
                           {"tracked", vi.tracked},
                           {"region", {vi.region.x, vi.region.y, vi.region.width, vi.region.height}}});
        }
        for (int e = 0; e < kEyeCount; ++e) {
          const EyeFit& f = eyes_[static_cast<std::size_t>(e)];
          if (!f.on || !eyes.contains(eye_key(e))) continue;
          Eye3D eye;
          if (!eye_at(e, f.globe, s, eye)) continue;
          eyes[eye_key(e)]["eye"] = eye_3d_json(eye);
          double px = kNaN, py = kNaN, gx = 0, gy = 0;
          bool tracked = false;
          Vec3 axis;
          if (pupil_and_glint(s, cal_.center_, cal_.glints_, e, px, py, gx, gy, tracked) && eye_pupil_axis(eye, px, py, axis)) {
            const Quaternion q = eye_orientation(line_of_sight(axis, eye.alpha_h, eye.alpha_v, 0.0, eye.primary_pitch_deg), 0.0, eye.primary_pitch_deg);
            eyes[eye_key(e)]["orientation"] = {q.w, q.x, q.y, q.z};
          }
        }
        j["frame"] = {{"number", s.info.frame_number}, {"images", std::move(images)}, {"views", std::move(views)}};
      }
      j["eyes"] = std::move(eyes);
      return j;
    }

    const EyeModelCalibration& cal_;
    RunControl& core_;
    Models models_;
    SettingsSnapshotPtr settings_;
    std::shared_ptr<const Rig> rig_;
    Pose head_;
    double started_ = 0;
    std::thread worker_;
    std::atomic<bool> stop_{false}, finish_{false}, done_{false}, taken_{false};
    mutable std::mutex progress_mutex_;
    Json progress_;  // under progress_mutex_
    std::mutex pending_mutex_;
    std::vector<Pending> pending_;  // under pending_mutex_
    Phase phase_ = Phase::Collecting;
    bool starts_ = false;
    std::array<EyeFit, kEyeCount> eyes_{};
    std::array<std::vector<IrisFrame>, kEyeCount> frames_;
    std::map<std::uint64_t, std::shared_ptr<const SampleBlock>> samples_;  // the frame sets kept, by frame number
    std::shared_ptr<const SampleBlock> reference_;
    std::uint64_t reference_frame_ = 0;
    Pending shown_;
    std::size_t seen_ = 0, usable_ = 0, kept_ = 0;
  };

  /// The eye a hand places (PLUGINS-SPEC 8.8.1), its shape and alpha as `eye` brings them: the
  /// camera the rig's in the head's frame (`head`), the eye's center on its ray through `at`, as far
  /// as the globe's size (`mm_per_px`, the pixel size at its pupil, the eye looking at the camera)
  /// and the rig's distances (the depth's prior) agree, the size a measurement as good as the iris's
  /// width (`iris_mm`). False, with why, when no eye is placed.
  static bool place_eye(const EyeView& view, const Pose& head, const Point& at, double mm_per_px, double iris_mm,
                        const Priors& pr, Eye3D& eye, std::string& why) {
    Camera camera = view.rig_camera.in(inverse(head));
    if (!camera.lens.known) {
      why = "the rig doesn't give the camera's lens";
      return false;
    }
    eye.camera = camera;
    const double pupil = eye.shape.pupil_distance_mm;
    const Vec3 ray = camera.frame_from_camera.turn(camera.lens.ray(at.x, at.y));
    const Vec3 expected = inverse(head)(view.place);  // where the rig's distances put the eye
    const double by_size = mm_per_px * camera.lens.f / dot(ray, camera.forward()) + pupil;
    if (!(std::abs(ray.x) > 1e-3)) {
      why = "the camera looks across the head: no depth for the eye from it";
      return false;
    }
    const double by_rig = (expected.x - camera.position().x) / ray.x;  // the point on the ray at the rig's depth
    // The eye's depth is the head's, as the fit has it (the rig's tolerance: 0 holds it at the rig's, the default, and the
    // iris's width then moves it not at all); a width above 0 lets the iris's width move it along the ray that far.
    std::vector<PriorParameter> along = {
        {.name = "distance", .value = by_rig, .mean = by_rig, .width = pr.depth / std::max(0.1, std::abs(ray.x)), .step = 1e-3}};
    {
      const double spread = by_size * pr.pop.iris_radius.sd / pr.pop.iris_radius.mean;  // the iris's width, relatively
      (void)fit_with_priors(along, [&](const std::vector<double>& v, std::vector<double>& r) {
        r.assign(1, (v[0] - by_size) / spread);
        return true;
      });
    }
    eye.rest_center = camera.position() + along[0].value * ray;
    return true;
  }

  /// The corners a model fitted now keeps (PLUGINS-SPEC 24.10): the model in effect's, their sphere
  /// outside this eye's cornea (`shape`); else the typical ones.
  static EyeCorners corners_in_effect(const std::shared_ptr<const Model>& current, int e, const EyeShape& shape) {
    if (current && current->values.contains(eye_key(e))) {
      const Json& was = current->values[eye_key(e)];
      EyeShape was_shape;
      if (EyeCorners c; eye_shape_from_json(was, was_shape) && eye_corners_from_json(was.value("lids", Json()), was_shape, c)) {
        c.radius_mm = std::clamp(c.radius_mm, shape.apex_mm(), 3 * shape.apex_mm());
        return c;
      }
    }
    return typical_corners(e, shape);
  }

  /// One eye as the hand placed it (PLUGINS-SPEC 8.8.1) on the frame: its view, and the eye in 3D on
  /// the camera's ray through the globe's center placed, as far as its size and the rig's distances
  /// say (place_eye), with the shape (`shaped`: the hand set one) and alpha set, else the default
  /// eye's. False, with why, when it isn't placed there.
  bool eye_as_placed(const Json& hand, const SampleBlock& frame, const Rig& rig, int e, const Pose& head, const Models& models,
                     const SettingsSnapshot& s, EyeView& view, Eye3D& eye, bool& shaped, std::string& why) const {
    if (!eye_view_of(frame, rig, e, view)) {
      why = "no view of it on the frame";
      return false;
    }
    const Json c = hand.value("center", Json());
    const double mm_per_px = hand.value("mm_per_px", 0.0);
    if (!c.is_array() || c.size() != 2 || !c[0].is_number() || !c[1].is_number() || !(mm_per_px > 0)) {
      why = "the globe's center and size are needed";
      return false;
    }
    const Point at{c[0].get<double>(), c[1].get<double>()};
    eye = Eye3D{};
    const EyePopulation& pop = population_of(s);  // the default eye is the population's
    eye.shape = pop.shape();
    eye.vertical_to_horizontal_ratio = pop.vertical_to_horizontal_ratio.mean;
    eye.alpha_h = pop.alpha_h_of(e);
    eye.alpha_v = pop.alpha_v_deg;
    eye.iris_mm = pop.iris_mm();  // the width expected (PLUGINS-SPEC 8.13)
    // How the iris looks, as the placement says (found, a step's, set by hand) or the model in effect has it:
    // the true width is then what shows it through the eye placed.
    eye.iris_px = hand.contains("iris_px") && hand["iris_px"].is_number() ? hand["iris_px"].get<double>() : model_iris_px(models, e);
    // The eye's shape as the hand set it, its size (the pupil's distance) and its cornea; none set,
    // the default eye's.
    shaped = hand.contains("shape");
    if (shaped && (!eye_shape_from_json(hand["shape"], eye.shape) || !EyeShape::pupil_in_range(eye.shape.pupil_distance_mm, pop.radius_mm))) {
      char buf[200];
      std::snprintf(buf, sizeof buf, "no eye has that shape: the pupil's distance %.1f to %.1f mm (the %s eye's), the cornea's center between "
                    "the pupil and the cornea's reach", EyeShape::kMinPupilShare * pop.radius_mm, EyeShape::kMaxPupilShare * pop.radius_mm,
                    pop.name.c_str());
      why = buf;
      return false;
    }
    if (const Json k = hand.value("alpha_deg", Json()); k.is_array() && k.size() == 2) {
      eye.alpha_h = k[0].get<double>();
      eye.alpha_v = k[1].get<double>();
    }
    if (!place_eye(view, head, at, mm_per_px, eye.iris_mm, priors(s), eye, why)) return false;
    if (!keep_iris(eye)) {
      char buf[160];
      std::snprintf(buf, sizeof buf, "no iris on the eye placed looks %.0f px wide: make the globe bigger or smaller, or the iris's circle",
                    eye.iris_px);
      why = buf;
      return false;
    }
    return true;
  }

  /// How a placement by hand shows on its frame before it's applied (calibration.preview, PLUGINS-SPEC
  /// 8.8.1): per eye the eye as Apply would place it (eye_as_placed, the zero; "eye", the eye model's
  /// values for one eye) and its turn, by the frame's pupil or the one given (following the video;
  /// "orientation", w, x, y, z, absent without a pupil), which the interface draws as the step's
  /// overlay does (eye_in_image). Or why it isn't placed.
  Json preview(const TaggedSample& frame, const Models& models, const SettingsSnapshot& s) const {
    Json eyes = Json::object();
    if (!frame.sample) return {{"eyes", eyes}};
    const auto current = models.get(head_model_);
    const Pose head = current ? calibrated_head(current->values) : Pose{};  // where a fit starts (in_head)
    const auto rig = s.rig_ptr();
    const bool zero = frame.placed.value("zero", false);
    for (int e = 0; e < kEyeCount; ++e) {
      if (!frame.placed.contains(eye_key(e))) continue;
      const Json& hand = frame.placed[eye_key(e)];
      Json shown = Json::object();
      EyeView view;
      Eye3D eye;
      bool shaped = false;
      std::string why;
      if (!eye_as_placed(hand, *frame.sample, *rig, e, head, models, s, view, eye, shaped, why)) {
        eyes[eye_key(e)] = {{"why", why}};
        continue;
      }
      double px = kNaN, py = kNaN;
      if (const Json p = hand.value("pupil", Json()); p.is_array() && p.size() == 2 && p[0].is_number() && p[1].is_number()) {
        px = p[0].get<double>();
        py = p[1].get<double>();
      } else {
        double gx = 0, gy = 0;
        bool tracked = false;
        (void)pupil_and_glint(*frame.sample, center_, glints_, e, px, py, gx, gy, tracked);
      }
      if (std::isfinite(px) && std::isfinite(py)) {
        Vec3 axis;
        if (zero && !aim_at_zero(eye, px, py)) {
          shown["why"] = "no camera direction shows this pupil for straight ahead";
        } else if (!eye_pupil_axis(eye, px, py, axis)) {
          shown["why"] = "the pupil is farther from the globe's center than the eye allows: make the globe bigger, or move it";
        } else {
          const Quaternion q = eye_orientation(line_of_sight(axis, eye.alpha_h, eye.alpha_v, 0.0, eye.primary_pitch_deg), 0.0, eye.primary_pitch_deg);
          shown["orientation"] = {q.w, q.x, q.y, q.z};
        }
      }
      shown["eye"] = eye_3d_json(eye);
      eyes[eye_key(e)] = shown;
    }
    return {{"eyes", eyes}};
  }

  /// Calibrate by hand (PLUGINS-SPEC 8.8.1): the eye model as placed on the frame held. The globe's
  /// center as placed is on the camera's ray through it, as far as the globe's size in the image
  /// says (the pixel size at the pupil, the eye looking at the camera).
  /// From eye movements (`by_iris`, PLUGINS-SPEC 8.8.4) the same, the placement the iris's.
  FitResult fit_by_hand(const std::vector<TaggedSample>& samples, const Models& models, const SettingsSnapshot& s,
                        const Pose& head, bool by_iris = false) {
    FitResult result;
    if (samples.empty() || !samples.front().sample) {
      result.message = "no frame to place on";
      return result;
    }
    const TaggedSample& frame = samples.front();
    const Json& placed = frame.placed;
    if (!placed.is_object()) {
      result.message = "nothing was placed";
      return result;
    }
    const bool zero = placed.value("zero", false);
    Model m;
    m.id = eye_model_.id();
    m.source = by_iris ? "by the iris" : "by hand";
    m.by = id() + (by_iris ? ": From eye movements" : ": Calibrate by hand");
    m.values = {{"drift", Json::array()}};
    m.quality = {{"by_hand", !by_iris}, {"zero", zero}};
    if (by_iris) m.quality["by_iris"] = placed.value("quality", Json::object());
    const auto rig = s.rig_ptr();
    std::string summary;
    auto note = [&](const std::string& text) { summary += std::string(summary.empty() ? "" : "; ") + text; };
    int done = 0;
    std::array<std::optional<Vec3>, kEyeCount> found_eyes;  // where each globe is in the head, when found
    for (int e = 0; e < kEyeCount; ++e) {
      if (!placed.contains(eye_key(e))) continue;
      const Json& hand = placed[eye_key(e)];
      const std::string eye = eye_key(e);
      EyeView view;
      Eye3D placed_eye;
      bool shaped = false;
      if (std::string why; !eye_as_placed(hand, *frame.sample, *rig, e, head, models, s, view, placed_eye, shaped, why)) {
        note(eye + ": " + why);
        continue;
      }
      Json what = Json::array({"center", "scale", "alpha"});
      if (shaped) what.insert(what.begin() + 2, "shape");
      double x = 0, y = 0, gx = 0, gy = 0;
      bool tracked = false;
      const bool pupil_seen = pupil_and_glint(*frame.sample, center_, glints_, e, x, y, gx, gy, tracked);
      Vec3 axis;
      if (pupil_seen && !eye_pupil_axis(placed_eye, x, y, axis)) {
        note(eye + ": the pupil is farther from the globe's center than the eye allows: make the globe bigger, or move it");
        continue;
      }
      char buf[160];
      if (zero) {
        if (!pupil_seen) {
          note(eye + ": no pupil on the frame, so no zero from it");
          continue;
        }
        if (!aim_at_zero(placed_eye, x, y)) {
          note(eye + ": no camera direction shows this pupil for straight ahead");
          continue;
        }
        what.push_back("zero");
        double d = 0;
        EyeCamera seen;
        (void)camera_from_globe(placed_eye.camera, placed_eye.rest_center, seen, d);
        std::snprintf(buf, sizeof buf, "%s: zero on its frame, the camera %.1f° azimuth, %.1f° elevation from the eye",
                      eye.c_str(), seen.azimuth, seen.elevation);
        note(buf);
      } else if (pupil_seen) {
        const Target t = fick_of(line_of_sight(axis, placed_eye.alpha_h, placed_eye.alpha_v, 0.0, placed_eye.primary_pitch_deg));
        std::snprintf(buf, sizeof buf, "%s looking %.1f° %s, %.1f° %s on its frame", eye.c_str(), std::abs(t.h),
                      t.h >= 0 ? "right" : "left", std::abs(t.v), t.v >= 0 ? "up" : "down");
        note(buf);
      }
      // The eye's corners (PLUGINS-SPEC 24.10): where the hand put them, each one's direction from the
      // eye's center on the lids' sphere (from the cornea's apex, or bigger when a corner shows beyond
      // its outline), through the camera's lens as the lids are drawn back; none put, the model in
      // effect's, else the typical ones.
      EyeCorners corners = corners_in_effect(models.get(eye_model_), e, placed_eye.shape);
      if (const Json k = hand.value("corners", Json()); k.is_object()) {
        auto point = [&](const char* name, double& px, double& py) {
          const Json c2 = k.value(name, Json());
          if (!c2.is_array() || c2.size() != 2 || !c2[0].is_number() || !c2[1].is_number()) return false;
          px = c2[0].get<double>();
          py = c2[1].get<double>();
          return std::isfinite(px) && std::isfinite(py);
        };
        double ix = 0, iy = 0, ox = 0, oy = 0;
        Vec3 pi, po;
        const double rho = point("inner", ix, iy) && point("outer", ox, oy)
                               ? std::max(placed_eye.shape.apex_mm(),
                                          std::max(eye_ray_distance(placed_eye, ix, iy), eye_ray_distance(placed_eye, ox, oy)) / 0.98)
                               : kNaN;
        if (std::isfinite(rho) && eye_sphere_point(placed_eye, ix, iy, rho, pi) && eye_sphere_point(placed_eye, ox, oy, rho, po)) {
          const Target ti = fick_of(pi / rho), to = fick_of(po / rho);
          corners = {.radius_mm = rho, .inner_h = ti.h, .inner_v = ti.v, .outer_h = to.h, .outer_v = to.v, .placed = true};
          what.push_back("corners");
        } else {
          note(eye + ": the corners need both, inner and outer");
        }
      }
      const std::vector<Vec3> placed_lights = lights_for(*rig, e, view, head, placed_eye.camera);
      m.values[eye] = eye_values(placed_eye, placed_lights, Point{0.0, 0.0}, false, Json::array(), Json::object(), corners);
      // With P4 (P4-SPEC 9): its zero from the frame, gazing where the pupil says.
      if (mode_of(frame.sample->layout()) == Mode::PupilGlintP4) {
        eye_p4::Seen seen;
        Vec3 now_axis;
        if (pupil_seen && eye_pupil_axis(placed_eye, x, y, now_axis) && read_seen(*frame.sample, e, seen)) {
          const Target t = fick_of(line_of_sight(now_axis, placed_eye.alpha_h, placed_eye.alpha_v, 0.0, placed_eye.primary_pitch_deg));
          (void)place_p4({eye_p4::Target{t.h, t.v, seen}}, eye_p4::Placed{placed_eye, placed_lights}, population_of(s), nullptr, m.values[eye], summary, e);
        } else {
          note(eye + ": P1 and P4 aren't on the frame, so no gaze from them");
        }
      }
      found_eyes[static_cast<std::size_t>(e)] = head(placed_eye.rest_center);
      m.values[eye]["placed"] = what;
      if (by_iris) m.values[eye]["placed_by"] = "iris";
      ++done;
    }
    if (done == 0) {
      result.message = summary.empty() ? "nothing was placed" : summary;
      return result;
    }
    result.models.push_back(std::move(m));  // the eye model first, then the head model
    add_head_model(result, result.models.back(), found_eyes, summary, models.get(head_model_) != nullptr);
    result.ok = true;
    result.message = (by_iris ? "placed by the iris: " + placed.value("summary", std::string()) : std::string("placed by hand")) +
                     (summary.empty() ? std::string() : "; " + summary);
    return result;
  }
};


}  // namespace

void register_eye_model_calibration() {
  CalibrationRegistry::instance().add({"gaze", "eye_model",
                                       "Gaze from a model of the eye: targets, or placed by hand.",
                                       [] { return std::make_unique<EyeModelCalibration>(); }});
}

}  // namespace oi
