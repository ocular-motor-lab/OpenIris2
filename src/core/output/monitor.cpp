#include "openiris/monitor.hpp"

#include <algorithm>

#include "openiris/output_store.hpp"
#include "openiris/recording.hpp"

namespace oi {

const std::vector<PanelKind>& panel_kinds() {
  static const std::vector<PanelKind> kinds = {
      {"horizontal", "Horizontal", "px", "Horizontal pupil position, in image pixels (degrees once calibrated).",
       "oi/pupil/center", {{"{eye}_pupil_center_x"}}},
      {"vertical", "Vertical", "px", "Vertical pupil position, in image pixels (degrees once calibrated).", "oi/pupil/center",
       {{"{eye}_pupil_center_y"}}},
      {"size", "Pupil size", "px²", "Pupil area, in image pixels.", "oi/pupil/size", {{"{eye}_pupil_size_area"}}},
      {"velocity", "Velocity", "px/s", "Eye speed, from the pupil position.", "oi/pupil/center",
       {{"{eye}_pupil_center_x"}, {"{eye}_pupil_center_y"}}},
      {"eye_h", "Eye horizontal", "deg",
       "Where each eye points in the head, horizontally (+ to the subject's right), from the gaze calibration, and both "
       "together (their half-way rotation when both are measured; the eye's when only one is calibrated).",
       "oi/eye/angles", {{"{eye}_eye_angles_h"}, {"gaze_conjugate_angles_h", "Both eyes", "both"}}},
      {"eye_v", "Eye vertical", "deg",
       "Where each eye points in the head, vertically (+ up), from the gaze calibration, and both together.",
       "oi/eye/angles", {{"{eye}_eye_angles_v"}, {"gaze_conjugate_angles_v", "Both eyes", "both"}}},
      {"torsion", "Torsion", "deg",
       "How much each eye has turned about its line of sight (+ clockwise as the subject sees it), from the 3D eye "
       "model's orientation in the head: the third of its Fick angles, there when torsion is measured. Raw torsion is the "
       "measured one alone, in the camera's frame, with the same sign.",
       "oi/eye/angles", {{"{eye}_eye_angles_t"}}},
      {"head", "Head", "deg",
       "Head rotation in the world, from a camera that sees the face or a head tracker: yaw (+ toward the subject's "
       "right), pitch (chin up), roll (right ear down).",
       "oi/head/angles", {{"head_angles_h", "Yaw"}, {"head_angles_v", "Pitch"}, {"head_angles_t", "Roll"}}},
  };
  return kinds;
}

const PanelKind* find_panel_kind(const std::string& id) {
  for (const auto& k : panel_kinds()) {
    if (k.id == id) return &k;
  }
  return nullptr;
}

std::vector<PanelLine> panel_lines(const std::string& panel, const SampleLayout* layout, const nlohmann::json& settings) {
  std::vector<PanelLine> out;
  auto add = [&](PanelLine line) {
    for (const auto& l : out) {
      if (l.column == line.column) return;
    }
    out.push_back(std::move(line));
  };
  if (const PanelKind* k = find_panel_kind(panel)) {
    for (const auto& l : k->lines) {
      const auto at = l.column.find("{eye}");
      if (at == std::string::npos) {
        add(l);
        continue;
      }
      for (const char* eye : {"left", "right"}) {
        add({l.column.substr(0, at) + eye + l.column.substr(at + 5), *eye == 'l' ? "Left eye" : "Right eye", eye});
      }
    }
    return out;
  }
  // Any output by ID: its number fields, as the samples file names them.
  if (!layout || panel.empty()) return out;
  const SampleTable table(*layout, {panel}, settings);
  const OutputDef* def = OutputCatalog::instance().find(panel);
  // Each column's field ("angle", "point.x"): the field's name, and the part of it ("x").
  struct Part {
    std::string field, sub;
  };
  auto part_of = [](const std::string& path) {
    const auto dot = path.find('.');
    const auto last = path.rfind('.');
    return Part{path.substr(0, dot), dot == std::string::npos ? "" : path.substr(last + 1)};
  };
  std::vector<const Column*> columns;
  for (const auto& c : table.columns()) {
    if (c.output != panel || c.field == "status" || c.field == "quality") continue;
    if (c.field.size() >= 5 && c.field.compare(c.field.size() - 5, 5, "count") == 0) continue;
    // A field of many numbers (a ring, a radial outline, a vector of weights) is a drawing, not a
    // trace: it has no line (torsion's 12 wedges and two rings of 36 points would fill the panel).
    if (def) {
      const std::string id = c.field.substr(0, c.field.find_first_of(".["));
      const auto f = std::find_if(def->fields.begin(), def->fields.end(), [&](const auto& x) { return x.id == id; });
      if (f != def->fields.end() &&
          (f->type == FieldType::Polygon || f->type == FieldType::Vector || f->type == FieldType::Radial))
        continue;
    }
    columns.push_back(&c);
  }
  // Named by the eye; by the field too when there are several, by its part alone when they share it.
  bool several = false, one_field = true;
  for (const Column* c : columns) {
    several = several || c->field != columns.front()->field;
    one_field = one_field && part_of(c->field).field == part_of(columns.front()->field).field;
  }
  for (const Column* c : columns) {
    std::string label = c->eye == 0 ? "Left eye" : c->eye == 1 ? "Right eye" : "";
    if (several || label.empty()) {
      const Part part = part_of(c->field);
      std::string what = part.field;
      if (def) {
        for (const auto& f : def->fields) {
          if (f.id == part.field) what = f.name;
        }
      }
      if (one_field && several && !part.sub.empty()) {
        what = part.sub;
      } else if (!part.sub.empty()) {
        what += " " + part.sub;
      }
      label = label.empty() ? what : label + ", " + what;
    }
    add({c->name, label, c->eye == 0 ? "left" : c->eye == 1 ? "right" : ""});
  }
  return out;
}

std::vector<std::string> panel_columns(const std::string& panel, const SampleLayout* layout, const nlohmann::json& settings) {
  std::vector<std::string> out;
  for (const auto& l : panel_lines(panel, layout, settings)) out.push_back(l.column);
  return out;
}

const std::vector<std::string>& base_trace_columns() {
  static const std::vector<std::string> columns = {
      "left_pupil_center_x",  "right_pupil_center_x",  "left_pupil_center_y", "right_pupil_center_y",
      "left_pupil_size_area", "right_pupil_size_area", "left_eye_angles_h", "right_eye_angles_h",
      "left_eye_angles_v",   "right_eye_angles_v",   "head_angles_h",       "head_angles_v",
      "head_angles_t",
      // One gaze for both eyes (a webcam network's, webcam.gaze.embedding): the Calibrate tab plots it.
      "gaze_conjugate_angles_h", "gaze_conjugate_angles_v"};
  return columns;
}

nlohmann::json panel_kinds_json() {
  nlohmann::json out = nlohmann::json::array();
  for (const auto& k : panel_kinds()) {
    out.push_back({{"id", k.id},
                   {"title", k.title},
                   {"units", k.units},
                   {"help", k.help},
                   {"output", k.output},
                   {"lines", panel_lines_json(k.lines)}});
  }
  return out;
}

nlohmann::json panel_lines_json(const std::vector<PanelLine>& lines) {
  nlohmann::json out = nlohmann::json::array();
  for (const auto& l : lines) out.push_back({{"column", l.column}, {"label", l.label}, {"eye", l.eye}});
  return out;
}

}  // namespace oi
