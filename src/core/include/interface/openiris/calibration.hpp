// Calibration (PLUGINS-SPEC 8): components that turn measures into calibrated data.
//
// A calibration component has two parts:
//   - procedures, started and stopped (a 9-point gaze calibration, "reset head reference"): while
//     one runs, the core shows its targets one after another, collects the samples tagged with
//     the target, and at the end hands them to the component's fit(), which writes models;
//   - apply(), on every sample, on the live thread: measures plus the models in effect give
//     calibrated data (gaze in degrees, the head relative to its reference).
// Models are small, named and separate (oi/gaze/regression_model, oi/head/model), each with where
// it came from (default, fitted, loaded) and how good the fit was. A model is an output of the step
// that fits it (one per profile) and an input of the steps that read it, connected as any input
// (PLUGINS-SPEC 3.3); a step reads the last one fitted, so a model never makes a loop.
//
// A procedure runs alongside Tracking or Recording (a calibration is usually recorded), so it
// isn't a tracker state of its own.
#pragma once

#include <array>
#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "openiris/eye_places.hpp"
#include "openiris/geometry.hpp"
#include "openiris/frameset.hpp"
#include "openiris/output_store.hpp"
#include "openiris/output_types.hpp"
#include "openiris/registry.hpp"
#include "openiris/sample.hpp"
#include "openiris/settings.hpp"
#include "openiris/source.hpp"
#include "openiris/step_image.hpp"

namespace oi {

struct Model;
/// An eye's place from the head model's values (`oi/head/model`, each eye's `place_mm`), if it has
/// one: where its last calibration found the eye.
bool model_eye_place(const nlohmann::json& head_model_values, int eye, Vec3& place);
/// The eyes' places: where the head model has them (PLUGINS-SPEC 8.14), else a typical head's.
[[nodiscard]] EyePlaces eye_places(const Model* head_model);
/// The distance from the eyes' centers of rotation to where the targets are: the rig's screen (rig.screen.distance), mm.
[[nodiscard]] double target_distance(const SettingsSnapshot& settings);

/// A model (PLUGINS-SPEC 8.2): parameters that change only when something fits them.
struct Model {
  std::string id;               ///< "oi/gaze/regression_model"
  std::string source;           ///< "fitted", "by hand", "reference" (a head tracker's rest), "loaded"
  std::string by;               ///< "oi.gaze.regression: Start calibration"
  double fitted_at = kNaN;      ///< Host time (now() clock) when it was fitted.
  std::string wall_time;        ///< Local time of day, "10:42:03", for people.
  nlohmann::json values;        ///< The parameters (per eye when they differ).
  nlohmann::json quality;       ///< How good the fit was, e.g. {"error_deg": {"left": 0.4}}.
  std::string run;              ///< The run in the store that fitted it (RunRecord::id); empty: none kept (PLUGINS-SPEC 8.7).
  [[nodiscard]] nlohmann::json to_json() const;
  /// A model as to_json() wrote it (the calibration record's, or an event's, SPEC 16.2).
  static Model from_json(const nlohmann::json& j);
};

/// A procedure's run kept with the models it fitted (PLUGINS-SPEC 8.7): what the fit read (the
/// frames' inputs, the settings, the models in effect before) and the targets, so it can be fitted
/// again. The frames are kept as text, in the record's form: a run can hold a whole file's.
struct RunRecord {
  std::string id;           ///< "20261123-101500_oi.gaze.eye_model_one_point"; unique in the store.
  nlohmann::json head;      ///< Everything about it but its frames (calibration_file.hpp).
  std::string frames;       ///< The frames table, as the record's file writes it.
  /// The run it moved on from (a drift check of a model one run fitted), or empty.
  [[nodiscard]] std::string from() const;
};
using RunPtr = std::shared_ptr<const RunRecord>;

/// What a ModelStore holds: the models in effect and the runs behind them.
struct StoreContents {
  std::vector<Model> models;
  std::vector<RunPtr> runs;
};

/// The calibration in effect: the models and the runs behind them (PLUGINS-SPEC 8.7). Thread-safe:
/// procedures write, the live thread reads (get() only copies a pointer: no allocation). A run is
/// kept while a model in effect points to it, or a run kept does (`from`); the rest let go.
class ModelStore {
 public:
  void set(Model model);
  /// The one in effect; nullptr when there's none.
  [[nodiscard]] std::shared_ptr<const Model> get(const std::string& id) const;
  /// Changes a model in place, atomically: `change` gets a copy of the one in effect (or an empty
  /// one with this id) and the result replaces it. For writers of one part each (an eye's).
  void update(const std::string& id, const std::function<void(Model&)>& change);
  /// The models fitted (or loaded, placed by hand): what the calibration record keeps, and clears.
  [[nodiscard]] std::vector<std::shared_ptr<const Model>> all() const;
  void clear(const std::string& id);
  void clear_all();
  /// Puts models and runs in effect together: a model replaces the one with its id, a run joins the
  /// ones held (a run's id is its own: an id held is the same run). Only then are the runs nothing in
  /// effect points to let go.
  void add(const StoreContents& contents);
  /// `base`, or the first of base_2, base_3… that no run held has: the id for a run about to be added.
  [[nodiscard]] std::string unused_run_id(const std::string& base) const;
  [[nodiscard]] RunPtr run(const std::string& id) const;
  /// Everything held, and its replacement by what a recording or a file had.
  [[nodiscard]] StoreContents contents() const;
  void replace(const StoreContents& contents);

 private:
  /// Lets go of the runs nothing in effect points to. Under mutex_.
  void prune_runs();
  mutable std::mutex mutex_;
  std::map<std::string, std::shared_ptr<const Model>> models_;
  std::map<std::string, RunPtr> runs_;
};

/// One target at the center is one procedure with two names (UI-SPEC 12): with no model in effect it
/// calibrates (it places a typical eye or an average map), with one in effect it corrects the drift.
inline constexpr const char* kOneTargetCalibrates = "Calibrate, 1 target";
inline constexpr const char* kOneTargetCorrects = "Drift correction";

/// A procedure a calibration offers.
struct ProcedureInfo {
  std::string id;           ///< "9point"
  std::string name;         ///< "Start calibration"
  std::string description;  ///< For people: what the subject does.
  /// Targets shown one after another; one target at (0, 0) for "look straight ahead".
  std::vector<Target> targets;
  double settle_seconds = 0.6;   ///< After a target appears, before collecting (the eye gets there).
  double collect_seconds = 0.8;  ///< Collected per target.
  /// A model that must be in effect before it can run (a network's one target needs a grid first),
  /// and why, for people. Empty: none.
  std::string needs_model;
  std::string needs;
  /// A procedure that calibrates while its model isn't in effect and corrects the model once it is
  /// (one target: it places a typical eye, then it corrects the drift): the model, and what the
  /// procedure is called and says until that model is in effect. Empty model: the same either way.
  struct UntilModel {
    std::string model;
    std::string name;
    std::string description;
  } until_model;
  /// The setting that is its targets' amplitude, in degrees from the center, if one is: what an
  /// interface changes to fit the targets on the screen. Empty: none.
  std::string amplitude_setting;
  /// The setting that is its number of targets, if one is (a grid's size): shown with it as an option.
  std::string count_setting;
  /// The setting that is its targets' aspect ratio, width to height, if one is: shown with it as an option.
  std::string aspect_setting;
  /// How many times the whole grid is shown, in the same order (`targets` is one pass), and the setting that says so, if one does: shown
  /// with it as an option. 1: one pass.
  int repeats = 1;
  std::string repeats_setting;
  /// A switch shown with the procedure, if it has one: a bool setting, its label for people, and a
  /// model without which the switch is on whatever the setting says (1 target's "Also set the torsion
  /// reference", on while none is in effect). Empty setting: none.
  struct Option {
    std::string setting;
    std::string label;
    std::string on_without_model;
  } option;
  /// Learned from every frame of a file, not from targets: the output it learns from, which the
  /// file or the profile's steps must give (another tracker's gaze, "oi/eye/reference", OMLAB-SPEC
  /// 5.1; or a measure, as sam.gaze.iris's straight ahead, the median "oi/iris/center"). No targets; on
  /// a file, every frame of it from start to end, as fast as possible, nothing recorded. Empty: a
  /// procedure with targets.
  std::string reference;
  /// Placed by hand on one frame (PLUGINS-SPEC 8.8.1): no targets. The frame shown when it starts
  /// is held, with its images (calibration.placing); the person places the model on it, and what
  /// they placed (calibration.place) is the frame's tag, `TaggedSample::placed`, for the fit.
  bool by_hand = false;
  /// Refined as frames come (PLUGINS-SPEC 8.8.4): no targets, nothing asked of the subject, live or
  /// on a file playing, until it says it's done or the person says to use what it has
  /// (calibration.finish). Its calibration makes the run (Calibration::run).
  bool refines = false;
};

struct HeldImage;  // calibration_file.hpp
class CalibrationRun;  // calibration_run.hpp
class RunControl;

/// One sample collected during a procedure, with the target shown: a copy, kept until the fit.
struct TaggedSample {
  int target = -1;
  /// The target as shown: from the point between the eyes. What a fit on both eyes together uses
  /// (the webcam network's).
  Target at;
  std::shared_ptr<const SampleBlock> sample;
  /// A procedure placed by hand: what the person placed on this frame, in place of a target.
  nlohmann::json placed;
  /// Each eye's own direction to the target, from its place (PLUGINS-SPEC 8.12): what a fit of one
  /// eye uses. Set by place_eye_targets() before the fit.
  std::array<Target, kEyeCount> eyes{};
  /// The cameras' images of this frame, when its run kept them (the 3D eye model's reference frame
  /// for torsion); none in a calibration record.
  std::shared_ptr<const std::vector<HeldImage>> cameras;
  /// The eyes that saw the target (PLUGINS-SPEC 20.4), as the run's mode showed it. A fit of one eye
  /// uses only the frames whose target it saw; a fit of both together, only those both saw.
  TargetEyes seen_by = TargetEyes::Both;
  /// Which pass of the grid it was collected in (0 from the first), when the run repeated the grid (ProcedureInfo::repeats); 0 for a
  /// run of one pass. What the error estimate leaves out together (calibration_estimate.hpp).
  int pass = 0;
};

/// Sets each sample's eyes' directions to its target, from the eyes' places (eye_places(), the head
/// model in effect) and the
/// targets' distance in `settings`. The core calls it before every fit, live and when fitting again
/// from a file (with the models in effect when it ran).
void place_eye_targets(std::vector<TaggedSample>& samples, const SettingsSnapshot& settings, const Model* head_model);

/// Whether eye `eye` (0 left, 1 right) sees a target shown to `eyes` (PLUGINS-SPEC 20.4).
[[nodiscard]] constexpr bool sees(TargetEyes eyes, int eye) {
  return eyes == TargetEyes::Both || (eyes == TargetEyes::Left) == (eye == 0);
}
/// "both", "left", "right": a target's eyes in a calibration record and calibration.status.
[[nodiscard]] const char* to_string(TargetEyes eyes);
/// The eyes a name says: "left", "right"; anything else, both (a file from before it was said).
[[nodiscard]] TargetEyes target_eyes(const std::string& name);
/// The eyes that saw the samples' targets: both when they saw them together, or when some were
/// seen by one and some by the other, or there are none.
[[nodiscard]] TargetEyes seen_by(const std::vector<TaggedSample>& samples);

struct FitResult {
  bool ok = false;
  std::string message;  ///< "gaze error 0.4° (left), 0.5° (right)" or why it failed
  std::vector<Model> models;
  /// Models the fit takes out of effect.
  std::vector<std::string> cleared;
};

/// After a run whose targets one eye saw (`eyes`: seen_by() of its samples, PLUGINS-SPEC 20.4): the
/// other eye's part of every model the fit gives (its values under "left" or "right", a regression's
/// under "groups") as it was in `before`, the models the fit read; none when it had none. The core
/// calls it after every fit, live and from a file.
void keep_unseen_eye(FitResult& fit, TargetEyes eyes, const ModelStore& before);

/// How far the targets a model was fitted on went (PLUGINS-SPEC 8.8): the lowest and the highest h
/// and v, deg; beyond them the model extrapolates. Each eye's own: with parallax an eye's targets
/// are lopsided (8.12: at 600 mm a ±10° grid is −7° to +13° for the left eye). Empty: none. Kept in
/// the calibration record (`range_deg`); readers work out which samples are outside it (oi/eye/angles).
struct GazeRange {
  double h_min = kNaN, h_max = kNaN, v_min = kNaN, v_max = kNaN;
  void add(double h, double v);
  [[nodiscard]] bool empty() const { return !(h_min <= h_max); }
  /// {"h": [min, max], "v": [min, max]}; null when empty.
  [[nodiscard]] nlohmann::json to_json() const;
};

/// How a gaze model was made (PLUGINS-SPEC 8.8): the `basis` key of a regression's values and of each
/// eye's values of the eye model, written once with the model into the calibration record, not in
/// every sample.
namespace gaze_basis {
inline constexpr const char* kFitted = "fitted";      ///< A grid's model.
inline constexpr const char* kTaught = "taught";      ///< Fitted to another tracker's gaze, not to targets (OMLAB-SPEC 5.1).
inline constexpr const char* kAverage = "average";    ///< An average eye placed by one target, no grid yet.
inline constexpr const char* kByHand = "by_hand";     ///< An eye model placed by hand (PLUGINS-SPEC 8.8.1).
inline constexpr const char* kByTheIris = "by_the_iris";  ///< An eye model placed by the iris, from eye movements (8.8.4).
}  // namespace gaze_basis

/// The head for a point on the screen (PLUGINS-SPEC 8.11): the screen is in the world, so where a line of sight meets it is
/// worked out with the head's orientation composed with the eye's in the head; no output is gaze in the world. With no head step
/// in the profile the head is where it is expected (level, the identity); with a head step that doesn't measure it this frame,
/// the line can't be put in the world.
struct HeadForGaze {
  bool ok = true;              ///< False: a head step gives the head and doesn't measure it this frame.
  Quaternion q = kNoTurn;      ///< The head's orientation in the world.
  bool given = false;          ///< A head step in the profile gives the head.
};
/// The head's orientation as the sample has it, read through `head` (a calibration's optional input).
[[nodiscard]] HeadForGaze head_for_gaze(const SampleBlock& s, const In<out::HeadOrientation>& head);

/// Where a line of sight meets the rig's screen (PLUGINS-SPEC 8.3, 8.12): how every calibration that has an eye's angles in the head
/// gives its point on the screen (oi/gaze/screen_point, oi/gaze/conjugate_screen_point), the one place it is worked out. The screen is
/// in the world, flat and square to straight ahead at rig.screen.distance, as wide as it needs to be (its width is not read: a point
/// beyond its edge is still a point on its plane). The line starts at the eye's place: the head model's (oi/head/model), else a typical
/// head's of the subject's kind of eye, moved with the head this frame when the eye's camera is on the world, and by the slip. Its
/// direction is the angles' turned by the head's orientation (HeadForGaze): no output is gaze in the world. A calibration declares the
/// inputs as its own and hands them over each frame.
class GazeOnScreen {
 public:
  /// A calibration's optional inputs: the head this frame and the slip predicted for it.
  struct Inputs {
    In<out::HeadPosition> position;
    In<out::HeadOrientation> orientation;
    In<out::HeadSlip> slip;
  };
  /// The frame the calibration's angles are in when the profile has no head step to say how the head is turned.
  enum class NoHeadStep {
    Level,    ///< The rig's: the head where it is expected, level (a regression, fitted on the targets' directions in the rig).
    AsFound,  ///< The head's as the head model has it (its roll): the 3D eye model's, whose fit turns the targets into that head's axes.
  };
  /// Each frame, before point(): where the eyes are against the screen, how the head is turned and how far the screen is.
  void place(const SampleBlock& s, const std::shared_ptr<const Model>& head_model, const SettingsSnapshot& settings, const Inputs& in,
             NoHeadStep no_head_step);
  /// Where the line of sight at Fick angles (h, v: deg, in the head) from eye `eye` (0 left, 1 right) meets the screen: mm from its
  /// center, x right, y up. False, with x and y NaN: the angles are not numbers, a head step's head isn't measured this frame, or
  /// the line doesn't reach the screen's plane (it points away from it, or the eye is at or beyond it).
  bool point(int eye, double h, double v, double& x, double& y) const;
  /// The same from the point between the eyes: for angles fitted on both eyes together.
  bool point_between(double h, double v, double& x, double& y) const;

 private:
  bool point_from(const Vec3& place, double h, double v, double& x, double& y) const;
  std::shared_ptr<const Model> head_model_;            // the head model last read
  std::array<bool, kEyeCount> has_place_{};            // which eyes it places
  EyePlaces model_places_{};                           // where, the rig's frame, the head as it was found
  Pose found_;                                         // that head
  std::shared_ptr<const Rig> on_world_rig_;            // which eyes' cameras are on the world, worked out again when
  const void* on_world_layout_ = nullptr;              // the rig or the views change
  std::array<bool, kEyeCount> on_world_{};
  EyePlaces places_{};                                 // this frame: the eyes against the screen
  HeadForGaze head_;                                   // the head's orientation
  double distance_ = kNaN;                             // the screen's distance from the eyes' centers, mm
};

/// An orientation in the head as every angle output has it (oi/eye/angles, oi/gaze/conjugate_angles, oi/gaze/vergence): its
/// Fick angles (SPEC 9.3, deg) and its Listing torsion, the deviation about its line of sight from Listing's law's orientation there.
struct OrientationAngles {
  double h = kNaN, v = kNaN, t = kNaN, listing_torsion = kNaN;
};
/// The four angles of `orientation`, in the head's axes.
[[nodiscard]] OrientationAngles orientation_angles(const Quaternion& orientation);

/// What a calibration gives for both eyes from its per-eye angles (PLUGINS-SPEC 20): the conjugate angles (the exact
/// half-way rotation of the eyes it gives angles for, on a frame that has them all: with two, none when one is lost) and the
/// vergence (the exact relative rotation of the eyes, left against right), both in head axes as Fick angles with a Listing
/// torsion, and (if the calibration gives each eye's point on the screen) the conjugate point on the screen. A calibration
/// that gives each eye's angles declares it with its own outputs and writes it at the end of apply(), so every calibration
/// gives all of them, the same way.
class BothEyesGaze {
 public:
  /// An eye's angles this frame, as the calibration found them, in the head.
  struct EyeGaze {
    Status status = Status::NotMeasured;  ///< Good: h and v are measured.
    double h = kNaN, v = kNaN;            ///< Fick angles, deg (as oi/eye/angles).
    double torsion = kNaN;                ///< Fick T, deg, clockwise as seen by the subject; NaN: not measured.
    double x = kNaN, y = kNaN;            ///< On the screen, mm (as oi/gaze/screen_point); NaN: not given.
    double quality = 1.0;
    /// The calibration gives this eye's angles (a model of it, and the setup a view of it), measured
    /// on this frame or not: the conjugate angles need every such eye.
    bool calibrated = false;
  };
  /// `screen`: the calibration gives each eye's point on the screen, so it gives both eyes' too.
  void declare(Declarations& d, bool screen);
  /// Writes the conjugate angles, the vergence and (if declared) the conjugate point on the screen.
  void write(SampleBlock& s, const std::array<EyeGaze, kEyeCount>& eyes) const;
  /// An eye's orientation in the head from its angles: its Fick angles when torsion is measured, else Listing's law's.
  [[nodiscard]] static Quaternion orientation_of(const EyeGaze& e);

 private:
  Out<out::GazeConjugateAngles> angles_;
  Out<out::GazeConjugateScreenPoint> screen_;
  Out<out::GazeVergence> vergence_;
  bool screen_on_ = false;
};

class Calibration : public Component {
 public:
  virtual ~Calibration() = default;
  /// Describes the component, declares its settings (under d.prefix()), what apply() reads and
  /// provides, the models it fits and reads, and its procedures (for the help).
  virtual void declare(Declarations& d) = 0;
  /// The procedures it offers (their targets may depend on its settings).
  [[nodiscard]] virtual std::vector<ProcedureInfo> procedures(const SettingsSnapshot& settings) const = 0;
  /// Fits models from the samples a procedure collected (read through the component's handles). Off
  /// the live thread, while apply() runs on it: it never writes what apply() keeps between frames (the
  /// models it decoded, its buffers), and never waits for the live loop; what it needs of the models in
  /// effect it reads for itself. The models it returns are ones it provides (ModelOut::id()).
  virtual FitResult fit(const std::string& procedure, const std::vector<TaggedSample>& samples,
                        const Models& models, const SettingsSnapshot& settings) = 0;
  /// A procedure placed by hand (ProcedureInfo::by_hand): what to draw on the frame held for it, and
  /// where to start placing, for whoever places (the app, a remote client). With a placement in
  /// `frame.placed` (calibration.preview): how it shows on the frame, before it's applied, for the
  /// interface to draw as the component's overlay does. Off the live thread.
  [[nodiscard]] virtual nlohmann::json placing(const std::string& procedure, const TaggedSample& frame,
                                               const Models& models, const SettingsSnapshot& settings) const {
    return nlohmann::json::object();
  }
  /// A calibration's run (calibration_run.hpp): made when it starts, fed the frames as they come; what it
  /// collects goes to fit(). The default is the library's run its ProcedureInfo calls for (targets, a
  /// stretch or the fixations of a file, the reference tracker over a file); a calibration makes its
  /// own for a procedure placed by hand or refined. Throws CommandError when it can't start.
  [[nodiscard]] virtual std::unique_ptr<CalibrationRun> run(const ProcedureInfo& info, const nlohmann::json& options,
                                                          RunControl& core);
  /// Every sample, on the live thread, after the stages: calibrated data from the measures and the
  /// models in effect. Must be fast and must not allocate.
  virtual void apply(SampleBlock& s, const Models& models, const SettingsSnapshot& settings) {}
  /// Takes part in another component's procedure (a blended calibration, PLUGINS-SPEC 8.1): when a run of
  /// `procedure` by `component` ends well, this component's fit() runs on the same frames, and the models it
  /// gives join that run's. The head pose's zero, with a gaze calibration's one target (8.11,
  /// decision 4). A fit that finds nothing to take (not ok) leaves the run as it was.
  [[nodiscard]] virtual bool joins(const std::string& component, const std::string& procedure) const { return false; }
  /// What it fits on, as points in each eye's image (px), for people to watch while it calibrates
  /// and after (UI-SPEC 12: beside the targets, calibration.signal and calibration.points): their
  /// names, the first the one it fits on (the eye model with glints: "pupil − glint", then "pupil"
  /// and "glint"; with P1 and P4 in the pipeline: "P4 − P1", then "P1" and "P4"). `layout` is the
  /// pipeline's: what each step's inputs are connected to. The default: the pupil's center.
  [[nodiscard]] virtual std::vector<std::string> signal_points(const SettingsSnapshot& settings, const SampleLayout& layout) const {
    (void)settings;
    (void)layout;
    return {"pupil"};
  }
  /// Those points on a sample for eye `eye` (0 left, 1 right), in the order signal_points() gives
  /// with the same settings and the sample's layout: two numbers each in `xy`, NaN where it isn't seen.
  /// Off the live thread. The default: the pupil's center.
  virtual void read_signal_points(const SampleBlock& s, int eye, const SettingsSnapshot& settings,
                                  std::vector<double>& xy) const;
};

using CalibrationPtr = std::unique_ptr<Calibration>;

struct CalibrationInfo {
  static constexpr const char* kKind = "calibration";
  static constexpr const char* kArea = "calibration";
  std::string family;  ///< A declared family (families.hpp): "gaze".
  std::string method;  ///< "eye_model"; a plugin's only calibration of a family may have none.
  std::string description;
  std::function<CalibrationPtr()> create;
  std::string id = {};  ///< Composed by the registry: "oi.gaze.eye_model".
};

/// The calibrations of the plugins that are on (registry.hpp).
class CalibrationRegistry : public ComponentRegistry<CalibrationInfo> {
 public:
  static CalibrationRegistry& instance();
};

/// Registers the core's calibrations: "oi.gaze.eye_model" (gaze from a model of the eye),
/// "oi.gaze.regression" (gaze by a regression fitted on targets) and "oi.head.reference_fit" (a head tracker's
/// heading and position at rest, with a gaze calibration's one target).
void register_builtin_calibrations();
/// "oi.head.reference_fit": the head at rest, a tracker's reference (PLUGINS-SPEC 8.12 part 4), in
/// stages_head.cpp.
void register_head_reference_calibration();
/// "oi.gaze.eye_model": gaze from a model of the eye (PLUGINS-SPEC 8.5), in calibration_eye.cpp.
void register_eye_model_calibration();
/// "oi.gaze.regression": gaze by regression (PLUGINS-SPEC 8.6), in calibration_regression.cpp; its base,
/// which components' regressions share, is gaze_regression.hpp. The core's alternative to the eye model
/// (D552).
void register_regression_calibrations();

/// A calibration's targets, by how many (the PI): 3 in a row, 5 in a cross, 9 in a 3 × 3 grid, 13
/// the 9 and one in the middle of each quadrant; the outer ones `amplitude` degrees from the center
/// horizontally and amplitude / aspect vertically (aspect: their width to their height, 4:3 on most
/// screens); the center first, then from the top, left to right (the 13's four last). Any other
/// count: none.
std::vector<Target> calibration_targets(int count, double amplitude, double aspect);
/// The counts calibration_targets lays out, as a choice setting's values: "3", "5", "9", "13".
const std::vector<std::string>& calibration_target_counts();
/// The targets' aspect ratios, width to height, as a choice setting's values: "1:1", "5:4", "4:3",
/// "16:10", "16:9".
const std::vector<std::string>& calibration_target_aspects();
/// One of those as a number, width over height ("4:3": 1.33); 1 for a value that isn't "w:h".
double aspect_ratio(const std::string& choice);

/// The local time of day, "10:42:03".
std::string wall_time_now();

}  // namespace oi
