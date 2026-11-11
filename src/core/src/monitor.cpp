#include "openiris/monitor.hpp"

#include <algorithm>

#include "openiris/output_store.hpp"
#include "openiris/recording.hpp"

namespace oi {

const std::vector<PanelKind>& panel_kinds() {
  static const std::vector<PanelKind> kinds = {
      {"horizontal", "Horizontal", "px", "Horizontal pupil position, in image pixels (degrees once calibrated).",
       "oi/pupil/center", {"{eye}_pupil_center_x"}},
      {"vertical", "Vertical", "px", "Vertical pupil position, in image pixels (degrees once calibrated).", "oi/pupil/center",
       {"{eye}_pupil_center_y"}},
      {"size", "Pupil size", "px", "Pupil diameter.", "oi/pupil/size", {"{eye}_pupil_size_diameter"}},
      {"velocity", "Velocity", "px/s", "Eye speed, from the pupil position.", "oi/pupil/center",
       {"{eye}_pupil_center_x", "{eye}_pupil_center_y"}},
      {"gaze_h", "Gaze horizontal", "deg",
       "Where the eyes look, horizontally (+ to the subject's right), from the gaze calibration.", "oi/gaze/angles",
       {"{eye}_gaze_angles_h"}},
      {"gaze_v", "Gaze vertical", "deg", "Where the eyes look, vertically (+ up), from the gaze calibration.",
       "oi/gaze/angles", {"{eye}_gaze_angles_v"}},
      {"head", "Head", "deg",
       "Head rotation, from a camera that sees the face: yaw (+ toward the subject's right), pitch (chin up), roll "
       "(right ear down).",
       "oi/head/orientation", {"head_yaw", "head_pitch", "head_roll"}},
  };
  return kinds;
}

const PanelKind* find_panel_kind(const std::string& id) {
  for (const auto& k : panel_kinds()) {
    if (k.id == id) return &k;
  }
  return nullptr;
}

namespace {

void add_unique(std::vector<std::string>& out, const std::string& name) {
  if (std::find(out.begin(), out.end(), name) == out.end()) out.push_back(name);
}

}  // namespace

std::vector<std::string> panel_columns(const std::string& panel, const SampleLayout* layout, const nlohmann::json& settings) {
  std::vector<std::string> out;
  if (const PanelKind* k = find_panel_kind(panel)) {
    for (const auto& c : k->columns) {
      const auto at = c.find("{eye}");
      if (at == std::string::npos) {
        add_unique(out, c);
        continue;
      }
      for (const char* eye : {"left", "right"}) add_unique(out, c.substr(0, at) + eye + c.substr(at + 5));
    }
    return out;
  }
  // Any output by ID: its number fields, as the samples file names them.
  if (!layout || panel.empty()) return out;
  const SampleTable table(*layout, {panel}, settings);
  for (const auto& c : table.columns()) {
    if (c.output != panel || c.field == "status" || c.field == "quality") continue;
    if (c.field.size() >= 5 && c.field.compare(c.field.size() - 5, 5, "count") == 0) continue;
    add_unique(out, c.name);
  }
  return out;
}

const std::vector<std::string>& base_trace_columns() {
  static const std::vector<std::string> columns = {
      "left_pupil_center_x",  "right_pupil_center_x",  "left_pupil_center_y", "right_pupil_center_y",
      "left_pupil_size_diameter", "right_pupil_size_diameter", "left_gaze_angles_h", "right_gaze_angles_h",
      "left_gaze_angles_v",   "right_gaze_angles_v",   "head_yaw",            "head_pitch",
      "head_roll",
      // One gaze for both eyes (a webcam network's, gaze.embedding): the Calibrate tab plots it.
      "gaze_conjugate_angles_h", "gaze_conjugate_angles_v"};
  return columns;
}

int head_angle_index(const std::string& column) {
  if (column == "head_yaw") return 0;
  if (column == "head_pitch") return 1;
  if (column == "head_roll") return 2;
  return -1;
}

nlohmann::json panel_kinds_json() {
  nlohmann::json out = nlohmann::json::array();
  for (const auto& k : panel_kinds()) {
    out.push_back({{"id", k.id},
                   {"title", k.title},
                   {"units", k.units},
                   {"help", k.help},
                   {"output", k.output},
                   {"columns", k.columns}});
  }
  return out;
}

}  // namespace oi
