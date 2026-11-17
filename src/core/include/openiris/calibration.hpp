// Calibration (PLUGINS-SPEC 8): plugins that turn measures into calibrated data.
//
// A calibration plugin has two parts:
//   - procedures, started and stopped (a 9-point gaze calibration, "reset head reference"): while
//     one runs, the core shows its targets one after another, collects the samples tagged with
//     the target, and at the end hands them to the plugin's fit(), which writes models;
//   - apply(), on every sample, on the live thread: measures plus the models in effect give
//     calibrated data (gaze in degrees, the head relative to its reference).
// Models are small, named and separate (oi/model/gaze_pupil, oi/model/head_reference), each with where
// it came from (default, fitted, loaded) and how good the fit was. Anything may read a model; it
// always reads the last one fitted, so a model never makes a loop.
//
// A procedure runs alongside Tracking or Recording (a calibration is usually recorded), so it
// isn't a tracker state of its own.
#pragma once

#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "openiris/output_store.hpp"
#include "openiris/registry.hpp"
#include "openiris/sample.hpp"
#include "openiris/settings.hpp"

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

/// A model (PLUGINS-SPEC 8.2): parameters that change only when something fits them.
struct Model {
  std::string id;               ///< "oi/model/gaze_pupil"
  std::string source;           ///< "fitted", "loaded", "default", "typed"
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
  [[nodiscard]] std::shared_ptr<const Model> get(const std::string& id) const;
  /// Changes a model in place, atomically: `change` gets a copy of the one in effect (or an empty
  /// one with this id) and the result replaces it. For writers of one part each (an eye's).
  void update(const std::string& id, const std::function<void(Model&)>& change);
  [[nodiscard]] std::vector<std::shared_ptr<const Model>> all() const;
  void clear(const std::string& id);
  void clear_all();
  /// Changes whenever a model is set or cleared.
  [[nodiscard]] std::uint64_t version() const { return version_.load(std::memory_order_acquire); }

 private:
  mutable std::mutex mutex_;
  std::map<std::string, std::shared_ptr<const Model>> models_;
  std::atomic<std::uint64_t> version_{0};
};

/// A procedure a calibration plugin offers.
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
};

/// One sample collected during a procedure, with the target shown: a copy, kept until the fit.
struct TaggedSample {
  int target = -1;
  Target at;
  std::shared_ptr<const SampleBlock> sample;
  /// A procedure placed by hand: what the person placed on this frame, in place of a target.
  nlohmann::json placed;
};

struct FitResult {
  bool ok = false;
  std::string message;  ///< "gaze error 0.4° (left), 0.5° (right)" or why it failed
  std::vector<Model> models;
  /// Models the fit takes out of effect (a placement by hand drops a grid's correction).
  std::vector<std::string> cleared;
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
/// Beyond the outermost targets of a grid by more than this (deg, h or v): outside.
inline constexpr double kOutsideDeg = 1.0;
/// The label for gaze (h, v): from an average eye, or a grid's model (its reduced one when
/// `fallback`) fitted on targets out to (range_h, range_v) deg, or a model `taught` by another
/// tracker over that range; a NaN range is never outside.
[[nodiscard]] Label of(bool average, bool fallback, double h, double v, double range_h, double range_v,
                       bool taught = false);
}  // namespace gaze_basis

/// What a calibration gives for both eyes from its per-eye gaze (PLUGINS-SPEC 20): the conjugate
/// gaze (the mean of the eyes measured this frame, or the one) and the vergence (left minus right
/// of their Fick angles). A calibration that gives each eye's gaze declares it with its own outputs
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

class CalibrationPlugin {
 public:
  virtual ~CalibrationPlugin() = default;
  [[nodiscard]] virtual std::string name() const = 0;
  /// Describes the plugin, declares its settings (under d.prefix()), what apply() reads and
  /// provides, the models it reads, and its procedures (for the help).
  virtual void declare(Declarations& d) = 0;
  /// The procedures it offers (their targets may depend on its settings).
  [[nodiscard]] virtual std::vector<ProcedureInfo> procedures(const SettingsSnapshot& settings) const = 0;
  /// Fits models from the samples a procedure collected (read through the plugin's handles). Off
  /// the live thread.
  virtual FitResult fit(const std::string& procedure, const std::vector<TaggedSample>& samples,
                        const ModelStore& models, const SettingsSnapshot& settings) = 0;
  /// A procedure placed by hand (ProcedureInfo::by_hand): what to draw on the frame held for it, and
  /// where to start placing, for whoever places (the app, a remote client). Off the live thread.
  [[nodiscard]] virtual nlohmann::json placing(const std::string& procedure, const TaggedSample& frame,
                                               const ModelStore& models, const SettingsSnapshot& settings) const {
    return nlohmann::json::object();
  }
  /// Every sample, on the live thread, after the stages: calibrated data from the measures and the
  /// models in effect. Must be fast and must not allocate.
  virtual void apply(SampleBlock& s, const ModelStore& models, const SettingsSnapshot& settings) {}
};

using CalibrationPluginPtr = std::unique_ptr<CalibrationPlugin>;

struct CalibrationInfo {
  std::string name;
  std::string description;
  std::function<CalibrationPluginPtr()> create;
};

/// The calibrations of the plugins that are on (registry.hpp).
class CalibrationRegistry : public Registry<CalibrationInfo> {
 public:
  static CalibrationRegistry& instance();
  [[nodiscard]] CalibrationPluginPtr create(const std::string& name) const;  ///< nullptr if unknown.
};

/// Registers the core's calibration plugins: "gaze.eye_model" (gaze from a model of the eye),
/// "gaze.pupil" (gaze by a regression fitted on targets) and "head.reference" (the head pose
/// relative to a moment looking straight ahead). "torsion.reference" comes with the torsion stages.
void register_builtin_calibrations();
/// "gaze.eye_model": gaze from a model of the eye (PLUGINS-SPEC 8.5), in calibration_eye.cpp.
void register_eye_model_calibration();
/// "gaze.pupil": gaze by regression (PLUGINS-SPEC 8.6), in calibration_regression.cpp; its base,
/// which plugins' regressions share, is gaze_regression.hpp.
void register_regression_calibrations();

/// The targets of an n × n grid (n odd) spanning ±amplitude degrees, center first.
std::vector<Target> grid_targets(int n, double amplitude);

/// The local time of day, "10:42:03".
std::string wall_time_now();

}  // namespace oi
