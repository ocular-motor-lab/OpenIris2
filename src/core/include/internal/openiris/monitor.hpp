// The Monitor's trace panels (UI-SPEC 6.1) and what each plots, so the engine keeps the history of
// what the panels show (ENGINE-SPEC 5.10). A panel is one number of an output ("oi/eye/angles:h"), or an
// output by its ID ("oi/head/angles"), which plots all its numbers.
#pragma once

#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace oi {

class SampleLayout;

/// A line a panel plots: a trace column, what its key calls it, and whose it is, so the interface
/// names and colors it without knowing the panel.
struct PanelLine {
  /// Named like the samples file's columns ("left_eye_angles_h").
  std::string column;
  /// "Left eye", "Both eyes", "Head yaw": the eye's, or the field's name in the definition.
  std::string label = {};
  /// "left", "right", "both" (the eyes together, PLUGINS-SPEC 20), or empty: the eyes' colors.
  std::string eye = {};
};

/// A panel as the interface lists and titles it, all from the output definitions (D589): the output's name and the field's, the
/// field's unit, the family it is measured in.
struct PanelInfo {
  std::string id;     ///< "oi/eye/angles:h"
  std::string title;  ///< "Eye horizontal"
  std::string units;  ///< "deg"
  std::string help;   ///< The field's help, else the output's description.
  std::string group;  ///< "Eye": the output's family, for a list.
};

/// A panel's ID: an output ("oi/head/angles": all its numbers, one line each, as a head's yaw, pitch and roll) or one field of one
/// ("oi/eye/angles:h", "oi/pupil/center:center.x": that number, a line for each eye). An eye's or a view's numbers are one panel
/// each, never grouped; a frame's (the head's) are one panel.
struct PanelRef {
  std::string output, field;
};
PanelRef parse_panel(const std::string& id);

/// A panel by ID, from the output's definition; nothing for an output this build doesn't define or one with no numbers to plot.
std::optional<PanelInfo> panel_info(const std::string& id);
/// The panels the outputs being produced offer, in their order.
std::vector<PanelInfo> panels_offered(const std::vector<std::string>& produced, const SampleLayout* layout, const nlohmann::json& settings);
/// The panels a profile with none of its own starts with: the eyes' horizontal and vertical angles when they are produced, else the
/// pupil's position in the image.
std::vector<std::string> default_panels(const std::vector<std::string>& produced);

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

/// A panel as JSON, for monitor.panels: {"id", "title", "units", "help", "group"}.
nlohmann::json panel_info_json(const PanelInfo& info);
/// A panel's lines as JSON, for monitor.panels: [{"column", "label", "eye"}].
nlohmann::json panel_lines_json(const std::vector<PanelLine>& lines);

}  // namespace oi
