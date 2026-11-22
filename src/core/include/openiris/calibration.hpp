// Calibration (PLUGINS-SPEC 8): components that turn measures into calibrated data.
//
// A calibration component has two parts:
//   - procedures, started and stopped (a 9-point gaze calibration, "reset head reference"): while
//     one runs, the core shows its targets one after another, collects the samples tagged with
//     the target, and at the end hands them to the component's fit(), which writes models;
//   - apply(), on every sample, on the live thread: measures plus the models in effect give
//     calibrated data (gaze in degrees, the head relative to its reference).
// Models are small, named and separate (oi/model/gaze_pupil, oi/model/head), each with where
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

#include "openiris/frameset.hpp"
#include "openiris/output_store.hpp"
#include "openiris/output_types.hpp"
#include "openiris/registry.hpp"
#include "openiris/sample.hpp"
#include "openiris/settings.hpp"
#include "openiris/step_image.hpp"

namespace oi {

/// Where a target is: the Fick angles of the line of sight to it, in degrees from straight ahead
/// (h positive to the subject's right, v up; h first, then v), as gaze angles are (SPEC 10.8).
struct Target {
  double h = 0.0;
  double v = 0.0;
};

/// Where the line of sight at Fick angles (h, v) meets a flat screen square to straight ahead at
/// `distance` (PLUGINS-SPEC 8.3): x right, y up from the screen's center, in the distance's units.
/// x = distance·tan h, y = distance·tan v / cos h. False when the line doesn't reach the screen.
bool fick_to_screen(double h_deg, double v_deg, double distance, double& x, double& y);
/// The Fick angles (deg) of the line of sight through (x, y) on that screen.
void screen_to_fick(double x, double y, double distance, double& h_deg, double& v_deg);

/// Where each eye is (PLUGINS-SPEC 8.12): its center of rotation, mm, in the head's axes (x forward,
/// y to the subject's left, z up), from the point between where a typical head's eyes are. The
/// screen is square to x, at its distance from that point.
using EyePlaces = std::array<Vec3, kEyeCount>;
/// A typical head's eyes apart (centers of rotation): the head model's until a calibration finds
/// this subject's (PLUGINS-SPEC 8.14), never a setting.
inline constexpr double kTypicalEyeDistanceMm = 63.0;
/// Where a typical head's eyes are (PLUGINS-SPEC 8.14): the head model's default, half of
/// kTypicalEyeDistanceMm to each side. Approximate: no subject's eyes sit exactly there.
[[nodiscard]] EyePlaces usual_eye_places();
struct Model;
/// An eye's place from the head model's values (`oi/model/head`, each eye's `place_mm`), if it has
/// one: where its last calibration found the eye.
bool model_eye_place(const nlohmann::json& head_model_values, int eye, Vec3& place);
/// The eyes' places: where the head model has them (PLUGINS-SPEC 8.14), else a typical head's.
[[nodiscard]] EyePlaces eye_places(const Model* head_model);
/// How the head has moved against the cameras since a calibration found the eyes (PLUGINS-SPEC 8.12,
/// parts 2b and 4, the slip, `oi/head/slip`): the point midway between the eyes, left and up (mm), and the line
/// between them turned about it, around the head's forward axis (deg, right ear down +). Forward
/// and back, yaw and pitch aren't measured.
struct HeadMove {
  double left_mm = 0.0;
  double up_mm = 0.0;
  double roll_deg = 0.0;
  /// The eyes' cameras are fixed to the head (`rig.camera<N>.fixed_to`: goggles, a headset): they
  /// slipped on it, and the head didn't move against the world. False: fixed to the world (a desk),
  /// the head moved.
  bool cameras_on_head = false;
};
/// The eyes found at `places`, moved with the head: where they are against the cameras.
[[nodiscard]] EyePlaces moved_places(const EyePlaces& places, const HeadMove& move);
/// Where the eyes are against the world, and so against a screen in it: moved with the head when the
/// cameras are fixed to the world; where the calibration found them when the cameras are fixed to
/// the head, since then they slipped and the head stayed.
[[nodiscard]] EyePlaces eyes_in_world(const EyePlaces& places, const HeadMove& move);
/// The head's move from how far each eye at `places` seems to have moved (mm, head frame; only y and
/// z are read; none: not seen): the point midway between them, and the line between them turning.
/// One eye seen: its move, with the roll `held_roll_deg`. False when neither is.
bool head_move_from_eyes(const EyePlaces& places, const std::array<std::optional<Vec3>, kEyeCount>& moved,
                         double held_roll_deg, HeadMove& out);
/// The Fick angles (deg) of the line of sight from an eye at `place` to a target seen at Fick
/// angles `at` from the point between the eyes, on the screen at `distance` mm: the eye's own
/// direction to it (parallax: at 600 mm, the center target is about 3° nasal for each eye).
[[nodiscard]] Target eye_target(const Target& at, const Vec3& place, double distance);
/// Where the line of sight from an eye at `place`, at Fick angles (h, v), meets the screen at
/// `distance`: x right, y up, from its center, mm. False when it doesn't reach the screen.
bool eye_to_screen(double h_deg, double v_deg, const Vec3& place, double distance, double& x, double& y);
/// The distance from the eyes to where the targets are (calibration.display.distance), mm.
[[nodiscard]] double target_distance(const SettingsSnapshot& settings);
/// Declares calibration.display.distance, the screen's distance from the subject's eyes: once, for
/// the tracker and every calibration that reads it (a later declaration gets the same setting).
Param<double> declare_display_distance(Settings& settings);

/// A model (PLUGINS-SPEC 8.2): parameters that change only when something fits them.
struct Model {
  std::string id;               ///< "oi/model/gaze_pupil"
  std::string source;           ///< "fitted", "by hand", "reference" (a head tracker's rest), "loaded"
  std::string by;               ///< "gaze.pupil: Calibrate, 9 targets"
  double fitted_at = kNaN;      ///< Host time (now() clock) when it was fitted.
  std::string wall_time;        ///< Local time of day, "10:42:03", for people.
  nlohmann::json values;        ///< The parameters (per eye when they differ).
  nlohmann::json quality;       ///< How good the fit was, e.g. {"error_deg": {"left": 0.4}}.
  std::string file;             ///< The calibration file it was fitted in or loaded from (PLUGINS-SPEC 8.7).
  [[nodiscard]] nlohmann::json to_json() const;
  /// A model as to_json() wrote it (a recording's sidecar or events, SPEC 16.2).
  static Model from_json(const nlohmann::json& j);
};

/// The models in effect. Thread-safe: procedures write, the live thread reads (get() only copies
/// a pointer: no allocation).
class ModelStore {
 public:
  void set(Model model);
  /// The one in effect, fitted or given; nullptr when there's none.
  [[nodiscard]] std::shared_ptr<const Model> get(const std::string& id) const;
  /// Changes a model in place, atomically: `change` gets a copy of the one in effect (or an empty
  /// one with this id) and the result replaces it. For writers of one part each (an eye's).
  void update(const std::string& id, const std::function<void(Model&)>& change);
  /// The models fitted (or loaded, placed by hand): what a calibration file keeps, and clears.
  [[nodiscard]] std::vector<std::shared_ptr<const Model>> all() const;
  void clear(const std::string& id);
  void clear_all();
  /// A model the core gives, not fitted (the cameras' model, made from the rig's settings,
  /// PLUGINS-SPEC 8.14): read like the others, replaced whenever what it's made from changes; never
  /// in all(), never cleared, never kept in a calibration file.
  void give(Model model);
  [[nodiscard]] std::vector<std::shared_ptr<const Model>> given() const;

 private:
  mutable std::mutex mutex_;
  std::map<std::string, std::shared_ptr<const Model>> models_;
  std::map<std::string, std::shared_ptr<const Model>> given_;
};

/// A procedure a calibration offers.
struct ProcedureInfo {
  std::string id;           ///< "9point"
  std::string name;         ///< "Calibrate, 9 targets"
  std::string description;  ///< For people: what the subject does.
  /// Targets shown one after another; one target at (0, 0) for "look straight ahead".
  std::vector<Target> targets;
  double settle_seconds = 0.6;   ///< After a target appears, before collecting (the eye gets there).
  double collect_seconds = 0.8;  ///< Collected per target.
  /// A model that must be in effect before it can run (a network's one target needs a grid first),
  /// and why, for people. Empty: none.
  std::string needs_model;
  std::string needs;
  /// The setting that is its targets' amplitude, in degrees from the center, if one is: what an
  /// interface changes to fit the targets on the screen. Empty: none.
  std::string amplitude_setting;
  /// Learned from every frame of a file, not from targets: the output it learns from, which the
  /// file or the profile's steps must give (another tracker's gaze, "oi/gaze/reference", OMLAB-SPEC
  /// 5.1; or a measure, as gaze.iris's straight ahead, the median "oi/iris/center"). No targets; on
  /// a file, every frame of it from start to end, as fast as possible, nothing recorded. Empty: a
  /// procedure with targets.
  std::string reference;
  /// Placed by hand on one frame (PLUGINS-SPEC 8.8.1): no targets. The frame shown when it starts
  /// is held, with its images (calibration.placing); the person places the model on it, and what
  /// they placed (calibration.place) is the frame's tag, `TaggedSample::placed`, for the fit.
  bool by_hand = false;
  /// Refined as frames come (PLUGINS-SPEC 8.8.4): no targets, nothing asked of the subject, live or
  /// on a file playing. The core hands each frame it samples to the calibration's refiner(), which
  /// refines between them on a thread of its own until it says it's done or the person says to use
  /// what it has (calibration.finish); what it found is its frame's tag for the fit, as a placement
  /// by hand is.
  bool refines = false;
};

/// An image a step gave on a collected frame (PLUGINS-SPEC 3.2), held for the fit, not copied: a
/// procedure whose component reads it gets it with each frame it collects.
struct TaggedImage {
  int view = -1;
  const OutputDef* def = nullptr;
  std::shared_ptr<const StepImage> image;
};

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
  /// The images the component reads, as steps gave them on this frame (none in a calibration file).
  std::vector<TaggedImage> images;
  /// Image `in` of view `view` on this frame, or nullptr.
  [[nodiscard]] const StepImage* image(const ImageIn& in, int view) const;
};

/// Sets each sample's eyes' directions to its target, from the eyes' places (eye_places(), the head
/// model in effect) and the
/// targets' distance in `settings`. The core calls it before every fit, live and when fitting again
/// from a file (with the models in effect when it ran).
void place_eye_targets(std::vector<TaggedSample>& samples, const SettingsSnapshot& settings, const Model* head_model);

struct HeldImage;  // calibration_file.hpp

/// A procedure that refines as frames come (ProcedureInfo::refines). The core calls take() with each
/// frame it samples (on one thread) and refine() again and again (on another), until refine() says
/// it's done or the person says to use what it has; then result() goes to the calibration's fit.
class Refiner {
 public:
  virtual ~Refiner() = default;
  /// A frame as it came: its sample and each camera's gray image, copies, the refiner's to keep. May
  /// be called while refine() runs.
  virtual void take(std::shared_ptr<const SampleBlock> sample, std::vector<HeldImage> images) = 0;
  /// One round of refining on what it has (a fraction of a second or so): how it stands, for the
  /// interface (calibration.refining), at least {"done": bool, "message": "…"}; done when what it
  /// found is ready.
  virtual nlohmann::json refine() = 0;
  /// What it found, for the calibration's fit: a frame and its tag (TaggedSample::placed). Ready once
  /// refine() has run; also when the person says to use what it has before it's done.
  [[nodiscard]] virtual TaggedSample result() = 0;
};

struct FitResult {
  bool ok = false;
  std::string message;  ///< "gaze error 0.4° (left), 0.5° (right)" or why it failed
  std::vector<Model> models;
  /// Models the fit takes out of effect.
  std::vector<std::string> cleared;
};

/// How far the targets a model was fitted on went (PLUGINS-SPEC 8.8): the lowest and the highest h
/// and v, deg; beyond them the model extrapolates. Each eye's own: with parallax an eye's targets
/// are lopsided (8.12: at 600 mm a ±10° grid is −7° to +13° for the left eye). Empty: none.
struct GazeRange {
  double h_min = kNaN, h_max = kNaN, v_min = kNaN, v_max = kNaN;
  void add(double h, double v);
  [[nodiscard]] bool empty() const { return !(h_min <= h_max); }
  /// {"h": [min, max], "v": [min, max]}; null when empty.
  [[nodiscard]] nlohmann::json to_json() const;
  [[nodiscard]] static GazeRange from_json(const nlohmann::json& j);
};

/// How each sample's gaze was made (PLUGINS-SPEC 8.8): the `basis` label of oi/gaze/angles and
/// oi/gaze/conjugate_angles, its definitions' values in order, from best to worst.
namespace gaze_basis {
inline constexpr Label kFitted = 0;            ///< A grid's model.
inline constexpr Label kFittedOutside = 1;     ///< More than kOutsideDeg beyond its targets.
inline constexpr Label kFallback = 2;          ///< A grid's reduced model: an optional input missing.
inline constexpr Label kFallbackOutside = 3;
inline constexpr Label kTaught = 4;            ///< Fitted to another tracker's gaze, not to targets (OMLAB-SPEC 5.1).
inline constexpr Label kTaughtOutside = 5;     ///< Beyond the range that tracker's gaze covered.
inline constexpr Label kAverage = 6;           ///< An average eye placed by one target, no grid yet.
inline constexpr Label kByHand = 7;            ///< An eye model placed by hand (PLUGINS-SPEC 8.8.1).
inline constexpr Label kByIris = 8;            ///< An eye model placed by the iris, from eye movements (PLUGINS-SPEC 8.8.4).
/// Beyond the outermost targets of a grid by more than this (deg, h or v): outside.
inline constexpr double kOutsideDeg = 1.0;
/// The label for gaze (h, v): from an average eye, or a grid's model (its reduced one when
/// `fallback`) fitted on targets over `range`, or a model `taught` by another tracker over that
/// range; an empty range is never outside.
[[nodiscard]] Label of(bool average, bool fallback, double h, double v, const GazeRange& range, bool taught = false);
}  // namespace gaze_basis

/// What a calibration gives for both eyes from its per-eye gaze (PLUGINS-SPEC 20): the conjugate
/// gaze (the mean of the eyes it gives gaze for, on a frame that has them all: with two, none when
/// one is lost) and the vergence (left minus right of their Fick angles). A calibration that gives each eye's gaze declares it with its own outputs
/// and writes it at the end of apply(), so every calibration gives all of them, the same way.
class BothEyesGaze {
 public:
  /// An eye's gaze this frame, as the calibration found it.
  struct EyeGaze {
    Status status = Status::NotMeasured;  ///< Good: h and v are measured.
    double h = kNaN, v = kNaN;            ///< Fick angles, deg (as oi/gaze/angles).
    double torsion = kNaN;                ///< Fick T, deg, clockwise as seen by the subject; NaN: not measured.
    double x = kNaN, y = kNaN;            ///< On the screen, mm (as oi/gaze/screen_point); NaN: not given.
    double quality = 1.0;
    Label basis = kNoLabel;  ///< How it was made (gaze_basis); both eyes take the worse.
    /// The calibration gives this eye's gaze (a model of it, and the setup a view of it), measured
    /// on this frame or not: conjugate gaze needs every such eye.
    bool calibrated = false;
  };
  /// `screen`: the calibration gives each eye's point on the screen, so it gives both eyes' too.
  void declare(Declarations& d, bool screen);
  /// Writes the conjugate gaze, the vergence and (if declared) the conjugate point on the screen.
  void write(SampleBlock& s, const std::array<EyeGaze, kEyeCount>& eyes) const;

 private:
  Out<out::GazeConjugateAngles> angles_;
  Out<out::GazeConjugateScreenPoint> screen_;
  Out<out::GazeVergence> vergence_;
  bool screen_on_ = false;
};

class Calibration {
 public:
  virtual ~Calibration() = default;
  [[nodiscard]] virtual std::string name() const = 0;
  /// Describes the component, declares its settings (under d.prefix()), what apply() reads and
  /// provides, the models it fits and reads, and its procedures (for the help).
  virtual void declare(Declarations& d) = 0;
  /// The procedures it offers (their targets may depend on its settings).
  [[nodiscard]] virtual std::vector<ProcedureInfo> procedures(const SettingsSnapshot& settings) const = 0;
  /// Fits models from the samples a procedure collected (read through the component's handles). Off
  /// the live thread. The models it returns are ones it provides (ModelOut::id()).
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
  /// A procedure that refines as frames come (ProcedureInfo::refines): its refiner, from the models
  /// in effect and the settings when it starts. nullptr: it can't start (the refiner says why by
  /// throwing std::runtime_error).
  [[nodiscard]] virtual std::unique_ptr<Refiner> refiner(const std::string& procedure, const Models& models,
                                                         SettingsSnapshotPtr settings) {
    return nullptr;
  }
  /// Every sample, on the live thread, after the stages: calibrated data from the measures and the
  /// models in effect. Must be fast and must not allocate.
  virtual void apply(SampleBlock& s, const Models& models, const SettingsSnapshot& settings) {}
  /// Takes part in another component's procedure (a blended calibration, PLUGINS-SPEC 8.1): when a run of
  /// `procedure` by `component` ends well, this component's fit() runs on the same frames, and the models it
  /// gives join that run's. The head pose's zero, with a gaze calibration's one target (8.11,
  /// decision 4). A fit that finds nothing to take (not ok) leaves the run as it was.
  [[nodiscard]] virtual bool joins(const std::string& component, const std::string& procedure) const { return false; }
};

using CalibrationPtr = std::unique_ptr<Calibration>;

struct CalibrationInfo {
  std::string name;
  std::string description;
  std::function<CalibrationPtr()> create;
};

/// The calibrations of the plugins that are on (registry.hpp).
class CalibrationRegistry : public Registry<CalibrationInfo> {
 public:
  static CalibrationRegistry& instance();
  [[nodiscard]] CalibrationPtr create(const std::string& name) const;  ///< nullptr if unknown.
};

/// Registers the core's calibrations: "gaze.eye_model" (gaze from a model of the eye),
/// "gaze.pupil" (gaze by a regression fitted on targets) and "head.reference" (a head tracker's
/// heading and position at rest, with a gaze calibration's one target). "torsion.reference" comes
/// with the torsion stages.
void register_builtin_calibrations();
/// "head.reference": the head at rest, a tracker's reference (PLUGINS-SPEC 8.12 part 4), in
/// stages_head.cpp.
void register_head_reference_calibration();
/// "gaze.eye_model": gaze from a model of the eye (PLUGINS-SPEC 8.5), in calibration_eye.cpp.
void register_eye_model_calibration();
/// "gaze.pupil": gaze by regression (PLUGINS-SPEC 8.6), in calibration_regression.cpp; its base,
/// which components' regressions share, is gaze_regression.hpp.
void register_regression_calibrations();

/// The targets of an n × n grid (n odd) spanning ±amplitude degrees, center first.
std::vector<Target> grid_targets(int n, double amplitude);

/// The local time of day, "10:42:03".
std::string wall_time_now();

}  // namespace oi
