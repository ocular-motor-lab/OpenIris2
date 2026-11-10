// Analysis plugins (spec 12.5): event detection and derived signals, on samples rather than
// images. A plugin is causal (uses only past samples, so it can run live) or needs future samples
// (offline only). Live events are pushed immediately through the same channels as other events
// (remote clients, recording), so stimulus programs can react to, say, a saccade's onset.
//
// milestone 1 and 2 measures are in image pixels (calibration arrives in milestone 3), so thresholds are in px and px/s.
#pragma once

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "openiris/output_store.hpp"
#include "openiris/sample.hpp"
#include "openiris/settings.hpp"

namespace oi {

struct AnalysisEvent {
  /// When it happened, host clock: a saccade's onset is dated back from the sample that decided
  /// it (its arrival time, less how long before it the onset was on the camera's clock).
  double time = kNaN;
  std::uint64_t frame_number = 0;  ///< The sample it was detected on.
  std::string type;                ///< e.g. "saccade_start"
  nlohmann::json data;             ///< e.g. {"eye": "left", "amplitude_px": 12.3}
};

class AnalysisPlugin {
 public:
  virtual ~AnalysisPlugin() = default;
  [[nodiscard]] virtual std::string name() const = 0;
  /// True if it only needs past samples (can run live).
  [[nodiscard]] virtual bool causal() const { return true; }
  /// Describes the plugin, declares its settings (under d.prefix()), what it reads, and its events.
  virtual void declare(Declarations& d) = 0;
  /// Ends what's going on (tracking stops, or the samples jump: a seek), so that every start it
  /// announced gets an end (PLUGINS-SPEC 3.9), with "ended" saying why. `time`: now, host clock.
  virtual void close_spans(double time, std::uint64_t frame_number, std::vector<AnalysisEvent>& out) {}
  /// Forget everything (a new run, or after a seek).
  virtual void reset() {}
  /// Called for every sample, in order, read through the plugin's handles. Appends any events
  /// detected.
  virtual void process(const SampleBlock& s, const SettingsSnapshot& settings, std::vector<AnalysisEvent>& out) = 0;
};

using AnalysisPluginPtr = std::unique_ptr<AnalysisPlugin>;

struct AnalysisInfo {
  std::string name;
  std::string description;
  std::function<AnalysisPluginPtr()> create;
};

class AnalysisRegistry {
 public:
  static AnalysisRegistry& instance();
  void add(AnalysisInfo info);
  [[nodiscard]] const std::vector<AnalysisInfo>& plugins() const { return plugins_; }
  [[nodiscard]] AnalysisPluginPtr create(const std::string& name) const;
  /// Who registered it: "core", or a plugin's name (PLUGINS-SPEC 17); empty if unknown.
  [[nodiscard]] std::string plugin_of(const std::string& name) const;

 private:
  std::vector<AnalysisInfo> plugins_;
  std::map<std::string, std::string> registered_by_;
};

/// Registers the built-in analysis plugins: "saccades.velocity" and "blinks.status".
void register_builtin_analysis();

/// Declares analysis plugins, in order, as producers `first_producer`, `first_producer + 1`… (they
/// run after every plugin of the live path). Returns their declarations, for the layout.
std::vector<PluginDeclaration> declare_analysis(std::vector<AnalysisPluginPtr>& plugins, Settings& settings,
                                                int first_producer);

/// Runs plugins over samples (offline): returns every event, in order. The plugins must have
/// been declared (declare_analysis) for the samples' layout.
std::vector<AnalysisEvent> run_analysis(const std::vector<const SampleBlock*>& samples,
                                        std::vector<AnalysisPluginPtr>& plugins, Settings& settings);

}  // namespace oi
