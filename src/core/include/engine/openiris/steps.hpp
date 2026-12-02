// Steps and connections (PLUGINS-SPEC 18): a profile's components in use, each a step with its own ID,
// and what each step's inputs are connected to.
//
//   "pipeline": {"frameset": [...], "eye": [...]}, "calibration": [...], "analysis": [...]
//
// Each list holds steps: {"step": ID, "component": ID (when it differs), "inputs": {output ID: step
// ID, or null for none}}, or just a component's ID for a step of that ID with nothing chosen yet.
// plan_steps() works out what each input reads (its connection, or the first step in the profile
// that produces its ID) and the order steps run in (after every step they read), and the profile
// is then written with every connection and in that order.
#pragma once

#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "openiris/output_store.hpp"

namespace oi {

/// The four lists, in the order they run in each frame (PLUGINS-SPEC 18.4), after the source's own
/// outputs (PLUGINS-SPEC 9.1: the step "source", in no list).
enum class StepGroup : std::uint8_t { Source, FrameSet, Eye, Calibration, Analysis };
const char* to_string(StepGroup group);

/// One step of a profile.
struct StepSpec {
  std::string id;      ///< Unique in the profile: the component's ID, or "<component>-2"…
  std::string component;  ///< The component's ID.
  /// Output ID → the step it comes from (a string), or null: left unconnected (an optional input).
  /// An input not listed is connected by the rule (PLUGINS-SPEC 18.3).
  nlohmann::json inputs = nlohmann::json::object();
};

/// A step whose component isn't here: not in this build, or from a plugin that's off. A profile
/// with one loads, the step kept in its list with its settings and connections, and doesn't
/// start until it's removed or replaced (or its plugin turned on).
struct MissingStep {
  StepGroup group = StepGroup::Eye;
  StepSpec spec;
  std::size_t at = 0;  ///< Its place in its list, as the profile has it.
  std::string why;     ///< "Its component, eye_model.manual, isn't available."
};

/// A list of steps from a profile or a command: step objects, or components' IDs. Throws
/// std::invalid_argument naming what's wrong, `what` saying which list.
std::vector<StepSpec> steps_from_json(const nlohmann::json& list, const std::string& what);
nlohmann::json step_json(const StepSpec& step);
nlohmann::json steps_json(const std::vector<StepSpec>& steps);
/// A new step ID for a component: its own ID, or with -2, -3… when that's taken.
std::string new_step_id(const std::string& component, const std::vector<std::string>& taken);

/// What plan_steps works on: one step, its list, and what its component declared.
struct StepNode {
  const StepSpec* spec = nullptr;
  StepGroup group = StepGroup::Eye;
  const ComponentDeclaration* declaration = nullptr;
};

/// Where a step runs, in order (PLUGINS-SPEC 18.4, 23.3): the source, the frame-set steps, the eye
/// steps of the live path, the calibrations, the eye steps that read ahead (behind the live path, so
/// they may read gaze), then the analysis. A step reads only from steps of its place or before.
int run_rank(StepGroup group, bool reads_ahead);
/// A step's, from its list and what its component declared.
int run_rank(const StepNode& node);

/// The order steps run in and what they read.
struct StepPlan {
  /// Node indexes, in the order they run: the source, the frame-set steps, then the eye steps,
  /// the calibrations and the analysis, each list after the steps it reads (PLUGINS-SPEC 18.4).
  std::vector<int> order;
  /// Per node, per input in the order its component declared them: the node it reads, -1 (none), or
  /// kRefused (a step of the live path that would read what a step that reads ahead gives later:
  /// its problem said).
  std::vector<std::vector<int>> from;
  static constexpr int kRefused = -2;
  /// Per node: its connections as the profile writes them (every input connected, and the ones
  /// set to none; an input nothing produces stays out, so a step added later connects it).
  std::vector<nlohmann::json> inputs;
  /// What doesn't fit: an input from a step that doesn't produce it, a loop… Required inputs that
  /// nothing feeds are the layout's to report (SampleLayout::build).
  std::vector<std::string> problems;
};

/// Works out the connections and the order of the nodes, given in the profile's order.
StepPlan plan_steps(const std::vector<StepNode>& nodes);

}  // namespace oi
