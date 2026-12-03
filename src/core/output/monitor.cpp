#include "openiris/monitor.hpp"

#include <algorithm>
#include <cctype>

#include "openiris/output_store.hpp"
#include "openiris/recording.hpp"

namespace oi {

namespace {

/// An output whose panels also show another's line, "Both eyes" (the eyes' half-way rotation, PLUGINS-SPEC 20.3): the one place a panel
/// is more than its own output's numbers, a short table and not a rule.
const char* companion_of(const std::string& output) { return output == "oi/eye/angles" ? "oi/gaze/conjugate_angles" : nullptr; }
bool is_companion(const std::string& output) { return output == "oi/gaze/conjugate_angles"; }

struct Part {
  std::string field, sub;
};
/// A column's field path ("center.x", "h"): the field's id and the part of it ("x").
Part part_of(const std::string& path) {
  const auto dot = path.find('.');
  const auto last = path.rfind('.');
  return Part{path.substr(0, dot), dot == std::string::npos ? "" : path.substr(last + 1)};
}

/// Whether a column is a number a line can plot: not a status, a quality, a count, or a field of many numbers (a ring, a radial outline, a
/// vector of weights is a drawing, not a trace: torsion's 12 wedges and two rings of 36 points would fill the panel).
bool plottable(const Column& c, const OutputDef* def) {
  if (c.field == "status" || c.field == "quality") return false;
  if (c.field.size() >= 5 && c.field.compare(c.field.size() - 5, 5, "count") == 0) return false;
  if (!def) return true;
  const std::string id = c.field.substr(0, c.field.find_first_of(".["));
  const auto f = std::find_if(def->fields.begin(), def->fields.end(), [&](const auto& x) { return x.id == id; });
  if (f != def->fields.end() && !f->monitor) return false;
  return f == def->fields.end() || !(f->type == FieldType::Polygon || f->type == FieldType::Vector || f->type == FieldType::Radial ||
                                     f->type == FieldType::Label);
}

/// The family an output is measured in ("oi/eye/angles": "Eye"; "oi/glints": "Glints"), to group a list.
std::string group_of(const std::string& output) {
  std::vector<std::string> seg;
  std::size_t from = 0;
  for (std::size_t at; (at = output.find('/', from)) != std::string::npos; from = at + 1) seg.push_back(output.substr(from, at - from));
  seg.push_back(output.substr(from));
  std::string g = seg.size() >= 3 ? seg[1] : seg.back();
  if (!g.empty()) g[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(g[0])));
  for (auto& ch : g) {
    if (ch == '_') ch = ' ';
  }
  return g;
}

/// What the definition file says of an output (`user`) or of one of its fields (`help`), as written.
std::string help_of(const OutputDef& def, const std::string& field) {
  const auto j = nlohmann::json::parse(def.json, nullptr, false);
  if (!j.is_object()) return "";
  if (!field.empty() && j.contains("fields")) {
    for (const auto& f : j["fields"]) {
      if (f.value("id", "") == field && f.contains("help")) return f.value("help", "");
    }
  }
  return j.value("user", "");
}

std::string units_of(const FieldDef& f, const std::string& sub) {
  const auto u = f.part_units.find(sub);
  return u != f.part_units.end() ? u->second : f.units;
}

}  // namespace

PanelRef parse_panel(const std::string& id) {
  const auto colon = id.find(':');
  return colon == std::string::npos ? PanelRef{id, ""} : PanelRef{id.substr(0, colon), id.substr(colon + 1)};
}

std::optional<PanelInfo> panel_info(const std::string& id) {
  const PanelRef ref = parse_panel(id);
  const OutputDef* def = OutputCatalog::instance().find(ref.output);
  if (!def || def->kind != OutputKind::Measure) return std::nullopt;
  const auto number = [](const FieldDef& f) {
    return f.type == FieldType::Number || f.type == FieldType::Point || f.type == FieldType::Vector3 || f.type == FieldType::Euler;
  };
  PanelInfo info{id, def->name, "", "", group_of(ref.output)};
  if (ref.field.empty()) {
    for (const auto& f : def->fields) {
      if (number(f)) {
        info.units = units_of(f, "");
        info.help = help_of(*def, "");
        return info;
      }
    }
    return std::nullopt;
  }
  const Part part = part_of(ref.field);
  const auto f = std::find_if(def->fields.begin(), def->fields.end(), [&](const auto& x) { return x.id == part.field; });
  if (f == def->fields.end() || !number(*f)) return std::nullopt;
  info.title = f->name.empty() ? part.field : f->name;
  if (!part.sub.empty()) info.title += " " + part.sub;
  info.units = units_of(*f, part.sub);
  info.help = help_of(*def, part.field);
  return info;
}

std::vector<PanelInfo> panels_offered(const std::vector<std::string>& produced, const SampleLayout* layout, const nlohmann::json& settings) {
  std::vector<PanelInfo> out;
  if (!layout) return out;
  const SampleTable table(*layout, produced, settings);
  for (const auto& output : produced) {
    const OutputDef* def = OutputCatalog::instance().find(output);
    if (!def || def->kind != OutputKind::Measure || is_companion(output)) continue;
    std::vector<std::string> fields;
    for (const auto& c : table.columns()) {
      if (c.output != output || !plottable(c, def)) continue;
      if (std::find(fields.begin(), fields.end(), c.field) == fields.end()) fields.push_back(c.field);
    }
    if (fields.empty()) continue;
    // An eye's or a view's numbers are a panel each; a frame's (the head's pose) are one.
    if (def->scope == Scope::Frame) {
      if (auto info = panel_info(output)) out.push_back(std::move(*info));
      continue;
    }
    for (const auto& field : fields) {
      if (auto info = panel_info(output + ":" + field)) out.push_back(std::move(*info));
    }
  }
  return out;
}

std::vector<std::string> default_panels(const std::vector<std::string>& produced) {
  // The two outputs named here are the one place the default is not read from a definition.
  if (std::find(produced.begin(), produced.end(), "oi/eye/angles") != produced.end()) return {"oi/eye/angles:h", "oi/eye/angles:v"};
  return {"oi/pupil/center:center.x", "oi/pupil/center:center.y"};
}

std::vector<PanelLine> panel_lines(const std::string& panel, const SampleLayout* layout, const nlohmann::json& settings) {
  std::vector<PanelLine> out;
  if (!layout || panel.empty()) return out;
  const PanelRef ref = parse_panel(panel);
  const char* companion = companion_of(ref.output);
  std::vector<std::string> outputs = {ref.output};
  if (companion && !ref.field.empty()) outputs.emplace_back(companion);
  const SampleTable table(*layout, outputs, settings);
  const OutputDef* def = OutputCatalog::instance().find(ref.output);
  auto add = [&](PanelLine line) {
    for (const auto& l : out) {
      if (l.column == line.column) return;
    }
    out.push_back(std::move(line));
  };
  std::vector<const Column*> columns;
  for (const auto& c : table.columns()) {
    const bool own = c.output == ref.output, other = companion && c.output == companion && !ref.field.empty();
    if (!own && !other) continue;
    if (!plottable(c, own ? def : OutputCatalog::instance().find(c.output))) continue;
    if (!ref.field.empty() && c.field != ref.field) continue;
    columns.push_back(&c);
  }
  // A field of its own: named by the eye (the other output's line, the eyes together). A whole output: by its fields' names.
  bool several = false, one_field = true;
  for (const Column* c : columns) {
    several = several || c->field != columns.front()->field;
    one_field = one_field && part_of(c->field).field == part_of(columns.front()->field).field;
  }
  for (const Column* c : columns) {
    if (c->output != ref.output) {
      add({c->name, "Both eyes", "both"});
      continue;
    }
    std::string label = c->eye == 0 ? "Left eye" : c->eye == 1 ? "Right eye" : "";
    if (ref.field.empty() && (several || label.empty())) {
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
    } else if (label.empty()) {
      label = panel_info(panel) ? panel_info(panel)->title : c->field;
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

nlohmann::json panel_info_json(const PanelInfo& info) {
  return {{"id", info.id}, {"title", info.title}, {"units", info.units}, {"help", info.help}, {"group", info.group}};
}

nlohmann::json panel_lines_json(const std::vector<PanelLine>& lines) {
  nlohmann::json out = nlohmann::json::array();
  for (const auto& l : lines) out.push_back({{"column", l.column}, {"label", l.label}, {"eye", l.eye}});
  return out;
}

}  // namespace oi
