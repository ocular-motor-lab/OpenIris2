// Analysis components (spec 12.5): event detection and derived signals, on samples rather than
// images. A component is causal (uses only past samples, so it can run live) or needs future samples
// (offline only). Live events are pushed immediately through the same channels as other events
// (remote clients, recording), so stimulus programs can react to, say, a saccade's onset.
//
// Measures are in their own units: saccades read calibrated gaze, in degrees (PLUGINS-SPEC 7).
#pragma once

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "openiris/output_store.hpp"
#include "openiris/registry.hpp"
#include "openiris/sample.hpp"
#include "openiris/settings.hpp"

namespace oi {

struct AnalysisEvent {
  /// When it happened, host clock: a saccade's onset is dated back from the sample that decided
  /// it (its arrival time, less how long before it the onset was on the camera's clock).
  double time = kNaN;
  std::uint64_t frame_number = 0;  ///< The sample it was detected on.
  std::string type;                ///< e.g. "saccade_start"
  nlohmann::json data;             ///< e.g. {"eye": "both", "amplitude_deg": 4.2}
};

class Analysis : public Component {
 public:
  virtual ~Analysis() = default;
  /// True if it only needs past samples (can run live).
  [[nodiscard]] virtual bool causal() const { return true; }
  /// Describes the component, declares its settings (under d.prefix()), what it reads, and its events.
  virtual void declare(Declarations& d) = 0;
  /// Ends what's going on (tracking stops, or the samples jump: a seek), so that every start it
  /// announced gets an end (PLUGINS-SPEC 3.9), with "ended" saying why. `time`: now, host clock.
  virtual void close_spans(double time, std::uint64_t frame_number, std::vector<AnalysisEvent>& out) {}
  /// Forget everything (a new run, or after a seek).
  virtual void reset() {}
  /// Called for every sample, in order, read through the component's handles. Appends any events
  /// detected.
  virtual void process(const SampleBlock& s, const SettingsSnapshot& settings, std::vector<AnalysisEvent>& out) = 0;
};

using AnalysisPtr = std::unique_ptr<Analysis>;

struct AnalysisInfo {
  static constexpr const char* kKind = "analysis";
  static constexpr const char* kArea = "analysis";
  std::string family;  ///< A declared family (families.hpp): "saccades".
  std::string method;  ///< "velocity"; a plugin's only analysis of a family may have none.
  std::string description;
  std::function<AnalysisPtr()> create;
  /// Runs when a profile names no analysis (PLUGINS-SPEC 21.2): the default analysis is every one
  /// that says so, of the plugins that are on.
  bool by_default = false;
  std::string id = {};  ///< Composed by the registry: "events.saccades.velocity".
};

/// The analysis of the plugins that are on (registry.hpp).
class AnalysisRegistry : public ComponentRegistry<AnalysisInfo> {
 public:
  static AnalysisRegistry& instance();
};

/// The analysis a profile that names none runs: every registered one that runs by default, in
/// the order registered.
nlohmann::json default_analysis();

/// Declares analysis components, in order, as producers `first_producer`, `first_producer + 1`… (they
/// run after every component of the live path), each a step of its own ID (Component::id). Returns their
/// declarations, for the layout.
std::vector<ComponentDeclaration> declare_analysis(std::vector<AnalysisPtr>& components, Settings& settings,
                                                int first_producer);

/// Runs components over samples (offline): returns every event, in order. The components must have
/// been declared (declare_analysis) for the samples' layout.
std::vector<AnalysisEvent> run_analysis(const std::vector<const SampleBlock*>& samples,
                                        std::vector<AnalysisPtr>& components, Settings& settings);

}  // namespace oi
