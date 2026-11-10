// Calibration (PLUGINS-SPEC 8): plugins that turn measures into calibrated data.
//
// A calibration plugin has two parts:
//   - procedures, started and stopped (a 9-point gaze calibration, "reset head reference"): while
//     one runs, the core shows its targets one after another, collects the samples tagged with
//     the target, and at the end hands them to the plugin's fit(), which writes models;
//   - apply(), on every sample, on the live thread: measures plus the models in effect give
//     calibrated data (gaze in degrees, the head relative to its reference).
// Models are small, named and separate (oi/model/gaze, oi/model/head_reference), each with where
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
#include "openiris/sample.hpp"
#include "openiris/settings.hpp"

namespace oi {

/// Where a target is, in degrees from straight ahead: h positive to the subject's right, v up.
struct Target {
  double h = 0.0;
  double v = 0.0;
};

/// A model (PLUGINS-SPEC 8.2): parameters that change only when something fits them.
struct Model {
  std::string id;               ///< "oi/model/gaze"
  std::string source;           ///< "fitted", "loaded", "default", "typed"
  std::string by;               ///< "gaze.poly: Fit gaze model, 9 targets"
  double fitted_at = kNaN;      ///< Host time (now() clock) when it was fitted.
  std::string wall_time;        ///< Local time of day, "10:42:03", for people.
  nlohmann::json values;        ///< The parameters (per eye when they differ).
  nlohmann::json quality;       ///< How good the fit was, e.g. {"error_deg": {"left": 0.4}}.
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
  std::string name;         ///< "Fit gaze model, 9 targets"
  std::string description;  ///< For people: what the subject does.
  /// Targets shown one after another; one target at (0, 0) for "look straight ahead".
  std::vector<Target> targets;
  double settle_seconds = 0.6;   ///< After a target appears, before collecting (the eye gets there).
  double collect_seconds = 0.8;  ///< Collected per target.
};

/// One sample collected during a procedure, with the target shown: a copy, kept until the fit.
struct TaggedSample {
  int target = -1;
  Target at;
  std::shared_ptr<const SampleBlock> sample;
};

struct FitResult {
  bool ok = false;
  std::string message;  ///< "gaze error 0.4° (left), 0.5° (right)" or why it failed
  std::vector<Model> models;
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

class CalibrationRegistry {
 public:
  static CalibrationRegistry& instance();
  void add(CalibrationInfo info);
  [[nodiscard]] const std::vector<CalibrationInfo>& plugins() const { return plugins_; }
  [[nodiscard]] CalibrationPluginPtr create(const std::string& name) const;
  /// Who registered it: "core", or a plugin's name (PLUGINS-SPEC 17); empty if unknown.
  [[nodiscard]] std::string plugin_of(const std::string& name) const;

 private:
  std::vector<CalibrationInfo> plugins_;
  std::map<std::string, std::string> registered_by_;
};

/// Registers the built-in calibration plugins: "gaze.eye_model" (the default: gaze from a model of
/// the eye), "gaze.poly" (gaze from the pupil, a polynomial fitted on targets), "gaze.gain" and
/// "head.reference" (the head pose relative to a moment looking straight ahead).
void register_builtin_calibrations();
/// "gaze.eye_model": gaze from a model of the eye (PLUGINS-SPEC 8.5), in calibration_eye.cpp.
void register_eye_model_calibration();
/// "gaze.ridge": gaze on the screen from a feature vector (SaccadeJS), in calibration_ridge.cpp.
void register_ridge_calibration();
/// gaze.ridge's solver, for tests: weighted ridge without intercept, (Xᵀ W X + λ I) k = Xᵀ W t, one
/// row per embedding, weights used as sqrt(w + 1e-7) as SaccadeJS does. False if it can't solve.
bool ridge_kernels(const std::vector<std::vector<float>>& embeddings, const std::vector<double>& weights,
                   const std::vector<double>& x, const std::vector<double>& y, double lambda, std::vector<double>& kx,
                   std::vector<double>& ky);

/// The targets of an n × n grid (n odd) spanning ±amplitude degrees, center first.
std::vector<Target> grid_targets(int n, double amplitude);

/// The local time of day, "10:42:03".
std::string wall_time_now();

}  // namespace oi
