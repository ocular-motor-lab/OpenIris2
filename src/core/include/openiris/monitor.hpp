// The Monitor's trace panels (UI-SPEC 6.1) and what each plots, so the engine keeps the history of
// what the panels show (ENGINE-SPEC 5.10). A panel is one of the built-in kinds ("horizontal",
// "head"…), or any output by its ID ("oi/torsion/angle"), which plots that output's numbers.
#pragma once

#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace oi {

class SampleLayout;

/// A line a panel plots: a trace column, what its key calls it, and whose it is, so the interface
/// names and colors it without knowing the panel.
struct PanelLine {
  /// Named like the samples file's columns ("left_gaze_angles_h"), or the head's angles as people
  /// read them ("head_yaw"). In a kind, "{eye}" stands for "left" and "right": one line each.
  std::string column;
  /// "Left eye", "Both eyes", "Yaw", "Horizontal vergence". In a kind, empty for an "{eye}" line:
  /// "Left eye" and "Right eye".
  std::string label = {};
  /// "left", "right", "both" (the eyes together, PLUGINS-SPEC 20), or empty: the eyes' colors.
  std::string eye = {};
};

struct PanelKind {
  std::string id;      ///< "horizontal"
  std::string title;   ///< "Horizontal"
  std::string units;   ///< "px"
  std::string help;
  std::string output;  ///< The output it plots: the Monitor sink takes it.
  std::vector<PanelLine> lines;
};

/// The built-in kinds, in the order the interface offers them.
const std::vector<PanelKind>& panel_kinds();
/// A built-in kind by ID, or nullptr.
const PanelKind* find_panel_kind(const std::string& id);

/// The lines of a panel: a kind's, for both eyes; for an output's ID, its number fields for each
/// instance in the samples' layout (`settings`: the flat {path: value}, for list sizes), named by
/// the eye and, when it has several, the field. Empty for an unknown panel or an output nothing
/// produces.
std::vector<PanelLine> panel_lines(const std::string& panel, const SampleLayout* layout, const nlohmann::json& settings);
/// The trace columns of a panel's lines.
std::vector<std::string> panel_columns(const std::string& panel, const SampleLayout* layout, const nlohmann::json& settings);

/// The columns the trace history always keeps, whatever the panels: the pupil's position and size
/// and the gaze per eye, and the head's angles (the default panels, and the Calibrate tab's trail).
const std::vector<std::string>& base_trace_columns();

/// The head's angles as people read them (SPEC 9.3), the derived trace columns: yaw (+ toward the
/// subject's right), pitch (chin up), roll (right ear down). Index 0, 1, 2, or -1.
int head_angle_index(const std::string& column);

/// The kinds as JSON, for monitor.panels: [{"id", "title", "units", "help", "output", "lines"}].
nlohmann::json panel_kinds_json();
/// A panel's lines as JSON, for monitor.panels: [{"column", "label", "eye"}].
nlohmann::json panel_lines_json(const std::vector<PanelLine>& lines);

}  // namespace oi
