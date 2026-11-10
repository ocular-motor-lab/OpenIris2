// The Monitor's trace panels (UI-SPEC 6.1) and what each plots, so the engine keeps the history of
// what the panels show (ENGINE-SPEC 5.10). A panel is one of the built-in kinds ("horizontal",
// "head"…), or any output by its ID ("oi/torsion/angle"), which plots that output's numbers.
#pragma once

#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace oi {

class SampleLayout;

struct PanelKind {
  std::string id;      ///< "horizontal"
  std::string title;   ///< "Horizontal"
  std::string units;   ///< "px"
  std::string help;
  std::string output;  ///< The output it plots: the Monitor sink takes it.
  /// The trace columns it plots, "{eye}" standing for "left" and "right": named like the samples
  /// file's columns ("{eye}_pupil_center_x"), or the head's angles as people read them
  /// ("head_yaw", "head_pitch", "head_roll").
  std::vector<std::string> columns;
};

/// The built-in kinds, in the order the interface offers them.
const std::vector<PanelKind>& panel_kinds();
/// A built-in kind by ID, or nullptr.
const PanelKind* find_panel_kind(const std::string& id);

/// The trace columns of a panel: a kind's, for both eyes; for an output's ID, its number fields
/// for each instance in the samples' layout (`settings`: the flat {path: value}, for list sizes).
/// Empty for an unknown panel or an output nothing produces.
std::vector<std::string> panel_columns(const std::string& panel, const SampleLayout* layout, const nlohmann::json& settings);

/// The columns the trace history always keeps, whatever the panels: the pupil's position and size
/// and the gaze per eye, and the head's angles (the default panels, and the Calibrate tab's trail).
const std::vector<std::string>& base_trace_columns();

/// The head's angles as people read them (SPEC 9.3), the derived trace columns: yaw (+ toward the
/// subject's right), pitch (chin up), roll (right ear down). Index 0, 1, 2, or -1.
int head_angle_index(const std::string& column);

/// The kinds as JSON, for monitor.panels: [{"id", "title", "units", "help", "output", "columns"}].
nlohmann::json panel_kinds_json();

}  // namespace oi
