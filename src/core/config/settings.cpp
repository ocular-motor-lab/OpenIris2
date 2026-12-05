#include "openiris/settings.hpp"

#include <unordered_map>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <sstream>
#include <stdexcept>
#include <string_view>

#include <nlohmann/json.hpp>

namespace oi {

namespace {

ParamType type_of(const Value& v) {
  switch (v.index()) {
    case 0: return ParamType::Bool;
    case 1: return ParamType::Int;
    case 2: return ParamType::Double;
    default: return ParamType::Text;
  }
}

const char* origin_name(ChangeOrigin o) {
  switch (o) {
    case ChangeOrigin::Ui: return "ui";
    case ChangeOrigin::Remote: return "remote";
    case ChangeOrigin::Profile: return "profile";
    case ChangeOrigin::Code: return "code";
  }
  return "code";
}

/// Settings that went on purpose, which a file of an earlier release (a profile, a settings file, a recording's) may still name: loading one
/// is no problem, its value is left out. Each with what does its work now. A path is retired when it is one of these or one's value for an
/// eye or a view (`.left`, `.right_2`).
constexpr std::string_view kRetired[] = {
    "pipeline.pupil.min_radius",  // the smallest pupil is the subject's kind of eye's, halved (D595)
};

bool retired(std::string_view path) {
  for (const std::string_view base : kRetired) {
    if (path.starts_with(base) && (path.size() == base.size() || path[base.size()] == '.')) return true;
  }
  return false;
}

}  // namespace

const char* to_string(ChangeOrigin origin) {
  return origin == ChangeOrigin::Ui ? "interface" : origin_name(origin);
}

const char* to_string(ParamType type) {
  switch (type) {
    case ParamType::Bool: return "bool";
    case ParamType::Int: return "int";
    case ParamType::Double: return "double";
    case ParamType::Choice: return "choice";
    case ParamType::Text: return "text";
  }
  return "text";
}

const char* to_string(GroupKind kind) {
  switch (kind) {
    case GroupKind::Rectangle: return "rectangle";
    case GroupKind::Size: return "size";
    case GroupKind::Point: return "point";
    case GroupKind::Place: return "place";
    case GroupKind::Angles: return "angles";
    case GroupKind::Range: return "range";
  }
  return "rectangle";
}

GroupKind group_kind_from_string(const std::string& name) {
  for (GroupKind k : {GroupKind::Rectangle, GroupKind::Size, GroupKind::Point, GroupKind::Place, GroupKind::Angles,
                      GroupKind::Range}) {
    if (name == to_string(k)) return k;
  }
  throw std::invalid_argument("unknown group kind " + name);
}

const char* to_string(Live live) {
  switch (live) {
    case Live::Idle: return "idle";
    case Live::Tracking: return "tracking";
    case Live::Recording: return "recording";
  }
  return "recording";
}

bool parse_live(const std::string& text, Live& out) {
  for (Live l : {Live::Idle, Live::Tracking, Live::Recording}) {
    if (text == to_string(l)) {
      out = l;
      return true;
    }
  }
  return false;
}

namespace {

/// A person's edits are logged, always (the interface's, a remote client's); what the program changes
/// itself (a profile loading, a calibration setting the rig) has its own entries.
bool logged_origin(ChangeOrigin origin) { return origin == ChangeOrigin::Ui || origin == ChangeOrigin::Remote; }

/// Why a setting can't change in the state the engine is in (the gate), or empty when it can.
std::string locked_now(const ParamDesc& d, const Settings::StateGate& gate) {
  if (!gate || gate() <= d.live) return {};
  return d.live == Live::Idle ? "can only change while not tracking" : "can't change while recording or calibrating";
}

nlohmann::json named_to_json(const std::vector<NamedValue>& named) {
  nlohmann::json list = nlohmann::json::array();
  for (const auto& n : named) list.push_back({{"value", Settings::value_to_json(n.value)}, {"words", n.words}});
  return list;
}

/// A value from JSON, in a setting's type (JSON numbers don't say int or double).
Value value_in_type(const nlohmann::json& j, ParamType type) {
  switch (type) {
    case ParamType::Bool: return j.is_boolean() ? j.get<bool>() : false;
    case ParamType::Int: return j.is_number() ? static_cast<std::int64_t>(j.get<double>()) : std::int64_t{0};
    case ParamType::Double: return j.is_number() ? j.get<double>() : 0.0;
    case ParamType::Choice:
    case ParamType::Text: return j.is_string() ? j.get<std::string>() : std::string();
  }
  return 0.0;
}

std::vector<NamedValue> named_from_json(const nlohmann::json& j, ParamType type) {
  std::vector<NamedValue> out;
  if (!j.is_array()) return out;
  for (const auto& n : j) {
    if (!n.is_object() || !n.contains("value")) continue;
    out.push_back({value_in_type(n["value"], type), n.value("words", std::string())});
  }
  return out;
}

}  // namespace

nlohmann::json describe(const ParamDesc& d) {
  nlohmann::json j = {{"path", d.path},
                      {"label", d.label},
                      {"type", to_string(d.type)},
                      {"default", Settings::value_to_json(d.default_value)},
                      {"units", d.units},
                      {"help", d.help},
                      {"live", to_string(d.live)}};
  if (d.min < d.max) j["range"] = {d.min, d.max};
  if (d.internal) j["internal"] = true;
  if (d.with_image) j["with_image"] = true;
  if (!d.standard.empty()) j["standard"] = d.standard;
  if (!d.modes.empty()) {
    nlohmann::json modes = nlohmann::json::array();
    for (const auto& m : d.modes) modes.push_back({{"width", m.width}, {"height", m.height}, {"frame_rate", m.frame_rate}});
    j["modes"] = std::move(modes);
  }
  if (!d.auto_command.empty()) j["auto_command"] = d.auto_command;
  if (!d.family.empty()) j["family"] = d.family;
  if (d.turns) j["turns"] = true;
  if (!d.lead.empty()) j["lead"] = d.lead;
  if (!d.words.empty()) j["words"] = d.words;
  if (d.simulation) j["simulation"] = true;
  if (!d.section.empty()) j["section"] = d.section;
  if (!d.choices.empty()) j["choices"] = d.choices;
  if (!d.preview.empty()) j["preview"] = to_json(d.preview);
  if (!d.path_kind.empty()) j["path_kind"] = d.path_kind;
  if (!d.file_types.empty()) j["file_types"] = d.file_types;
  if (!d.base.empty()) {
    j["base"] = d.base;
    j["eye"] = eye_key(d.eye);
  }
  if (d.typed) j["typed"] = true;
  if (d.shown_offset != 0.0) j["shown_offset"] = d.shown_offset;
  if (!d.points.empty()) j["points"] = d.points;
  if (!d.named.empty()) j["named"] = named_to_json(d.named);
  if (d.group) {
    const GroupDesc& g = *d.group;
    nlohmann::json parts = nlohmann::json::array();
    for (const auto& [part, path] : g.parts) parts.push_back({{"part", part}, {"path", path}});
    nlohmann::json gj = {{"path", g.path}, {"kind", to_string(g.kind)}, {"label", g.label}, {"help", g.help},
                         {"parts", std::move(parts)}};
    if (!g.base.empty()) gj["base"] = g.base;
    if (g.camera >= 0) gj["camera"] = g.camera;
    if (!g.aim.empty()) gj["aim"] = g.aim;
    if (g.eye_camera >= 0) gj["eye_camera"] = eye_key(g.eye_camera);
    if (!g.named.empty()) gj["named"] = named_to_json(g.named);
    j["group"] = std::move(gj);
    j["part"] = d.part;
  }
  return j;
}

ParamDesc param_from_json(const nlohmann::json& j) {
  if (!j.is_object() || !j.contains("path") || !j["path"].is_string() || !j.contains("type") || !j["type"].is_string()) {
    throw std::invalid_argument("a setting needs a path and a type");
  }
  ParamDesc d;
  d.path = j["path"].get<std::string>();
  d.label = j.value("label", std::string());
  const std::string type = j["type"].get<std::string>();
  if (type == "bool") d.type = ParamType::Bool;
  else if (type == "int") d.type = ParamType::Int;
  else if (type == "double") d.type = ParamType::Double;
  else if (type == "choice") d.type = ParamType::Choice;
  else if (type == "text") d.type = ParamType::Text;
  else throw std::invalid_argument("unknown setting type " + type);
  d.units = j.value("units", std::string());
  d.help = j.value("help", std::string());
  d.internal = j.value("internal", false);
  d.with_image = j.value("with_image", false);
  d.standard = j.value("standard", std::string());
  if (j.contains("modes") && j["modes"].is_array()) {
    for (const auto& m : j["modes"]) d.modes.push_back({m.value("width", 0), m.value("height", 0), m.value("frame_rate", 0.0)});
  }
  d.auto_command = j.value("auto_command", std::string());
  d.family = j.value("family", std::string());
  d.turns = j.value("turns", false);
  d.lead = j.value("lead", std::string());
  d.words = j.value("words", std::vector<std::string>());
  d.simulation = j.value("simulation", false);
  d.section = j.value("section", std::string());
  if (const auto it = j.find("live"); it != j.end()) {
    if (!it->is_string() || !parse_live(it->get<std::string>(), d.live)) throw std::invalid_argument("unknown live " + it->dump());
  }
  if (j.contains("range") && j["range"].is_array() && j["range"].size() == 2) {
    d.min = j["range"][0].get<double>();
    d.max = j["range"][1].get<double>();
  }
  if (j.contains("choices")) d.choices = j["choices"].get<std::vector<std::string>>();
  // The default, in the declared type (JSON numbers don't say int or double).
  const nlohmann::json def = j.value("default", nlohmann::json());
  switch (d.type) {
    case ParamType::Bool:
      d.default_value = def.is_boolean() ? def.get<bool>() : false;
      break;
    case ParamType::Int:
      d.default_value = def.is_number() ? static_cast<std::int64_t>(def.get<double>()) : std::int64_t{0};
      break;
    case ParamType::Double:
      d.default_value = def.is_number() ? def.get<double>() : 0.0;
      break;
    case ParamType::Choice:
    case ParamType::Text:
      d.default_value = def.is_string() ? def.get<std::string>() : (d.choices.empty() ? std::string() : d.choices.front());
      break;
  }
  if (j.contains("preview")) d.preview = preview_from_json(j["preview"]);
  d.path_kind = j.value("path_kind", std::string());
  if (j.contains("file_types") && j["file_types"].is_array()) d.file_types = j["file_types"].get<std::vector<std::string>>();
  if (j.contains("base") && j["base"].is_string()) {
    d.base = j["base"].get<std::string>();
    d.eye = j.value("eye", std::string("left")) == "right" ? 1 : 0;
  }
  d.typed = j.value("typed", false);
  d.shown_offset = j.value("shown_offset", 0.0);
  if (j.contains("points") && j["points"].is_array()) d.points = j["points"].get<std::vector<std::string>>();
  if (j.contains("named")) d.named = named_from_json(j["named"], d.type);
  if (j.contains("group") && j["group"].is_object()) {
    const auto& gj = j["group"];
    auto g = std::make_shared<GroupDesc>();
    g->path = gj.value("path", std::string());
    g->base = gj.value("base", std::string());
    g->kind = group_kind_from_string(gj.value("kind", std::string("rectangle")));
    g->label = gj.value("label", std::string());
    g->help = gj.value("help", std::string());
    if (gj.contains("parts") && gj["parts"].is_array()) {
      for (const auto& p : gj["parts"]) g->parts.emplace_back(p.value("part", std::string()), p.value("path", std::string()));
    }
    g->camera = gj.value("camera", -1);
    g->aim = gj.value("aim", std::string());
    if (gj.contains("eye_camera")) g->eye_camera = gj["eye_camera"] == "right" ? 1 : 0;
    // A group's named values are in its parts' type (they're all numbers of one type).
    if (gj.contains("named")) g->named = named_from_json(gj["named"], d.type);
    d.group = std::move(g);
    d.part = j.value("part", std::string());
  }
  return d;
}

namespace {

/// A name without a dot is a setting under the same prefix as `path`.
std::string sibling(const std::string& name, const std::string& path) {
  if (name.empty() || name.find('.') != std::string::npos) return name;
  const auto dot = path.rfind('.');
  return dot == std::string::npos ? name : path.substr(0, dot + 1) + name;
}

}  // namespace

Preview::Preview(const char* shorthand) : Preview(std::string(shorthand ? shorthand : "")) {}

Preview::Preview(const std::string& shorthand) {
  const std::string& s = shorthand;
  if (s.empty()) return;
  if (s == "threshold-below") {
    *this = tint_below();
  } else if (s == "threshold-above") {
    *this = tint_above();
  } else if (s == "edge-band") {
    *this = tint_band("threshold");
  } else {
    throw std::invalid_argument("Preview: no shorthand named \"" + s + "\"");
  }
}

Preview Preview::tint(Test test, std::string level, std::string width, std::uint32_t color) {
  Preview p;
  p.kind = Kind::Tint;
  p.test = test;
  p.level = std::move(level);
  p.width = std::move(width);
  p.color = color;
  return p;
}

Preview Preview::circle_of(Size size, std::string center, std::uint32_t color, std::string setting, std::string label) {
  Preview p;
  p.kind = Kind::Circle;
  p.circle = {std::move(setting), size};
  p.center = std::move(center);
  p.color = color;
  p.label = std::move(label);
  return p;
}

Preview Preview::zoom(std::string center, std::string fallback, std::string level_output, std::string level_field, double window_mm,
                      std::uint32_t color) {
  Preview p;
  p.kind = Kind::Zoom;
  p.center = std::move(center);
  p.fallback = std::move(fallback);
  p.level_output = std::move(level_output);
  p.level_field = std::move(level_field);
  p.window_mm = window_mm;
  p.color = color;
  return p;
}

Preview Preview::range(Circle min, Circle max, std::string center, std::uint32_t color) {
  Preview p;
  p.kind = Kind::Range;
  p.min = std::move(min);
  p.max = std::move(max);
  p.center = std::move(center);
  p.color = color;
  return p;
}

Preview Preview::resolved(const std::string& path) const {
  Preview p = *this;
  p.level = sibling(p.level, path);
  p.width = sibling(p.width, path);
  p.blur = sibling(p.blur, path);
  p.circle.setting = sibling(p.circle.setting, path);
  p.min.setting = sibling(p.min.setting, path);
  p.max.setting = sibling(p.max.setting, path);
  return p;
}

const char* to_string(Preview::Test test) {
  switch (test) {
    case Preview::Test::Below: return "below";
    case Preview::Test::Above: return "above";
    case Preview::Test::Band: return "band";
  }
  return "below";
}

const char* to_string(Preview::Size size) {
  switch (size) {
    case Preview::Size::Radius: return "radius";
    case Preview::Size::Diameter: return "diameter";
    case Preview::Size::Area: return "area";
  }
  return "radius";
}

nlohmann::json to_json(const Preview& p) {
  using Json = nlohmann::json;
  if (p.empty()) return nullptr;
  auto circle = [](const Preview::Circle& c) {
    Json j = {{"size", to_string(c.size)}};
    if (!c.setting.empty()) j["setting"] = c.setting;
    return j;
  };
  Json j = Json::object();
  switch (p.kind) {
    case Preview::Kind::Tint:
      j["tint"] = to_string(p.test);
      if (!p.level.empty()) j["level"] = p.level;
      if (p.test == Preview::Test::Band && !p.width.empty()) j["width"] = p.width;
      if (!p.blur.empty()) j["blur"] = p.blur;
      break;
    case Preview::Kind::Circle:
      j["circle"] = circle(p.circle);
      if (!p.label.empty()) j["label"] = p.label;
      break;
    case Preview::Kind::Range: j["range"] = {{"min", circle(p.min)}, {"max", circle(p.max)}}; break;
    case Preview::Kind::Zoom:
      j["zoom"] = {{"window_mm", p.window_mm}, {"level", {{"output", p.level_output}, {"field", p.level_field}}}};
      if (!p.keep_output.empty()) j["zoom"]["keep"] = {{"output", p.keep_output}, {"shrink", p.keep_shrink}};
      if (!p.drop_center.empty()) j["zoom"]["drop"] = {{"center", p.drop_center}, {"radius", p.drop_radius}};
      if (!p.fallback.empty()) j["zoom"]["fallback"] = p.fallback;
      if (p.mark != 0) j["zoom"]["mark"] = p.mark;
      if (!p.blur.empty()) j["blur"] = p.blur;
      break;
    case Preview::Kind::None: break;
  }
  if (p.kind != Preview::Kind::Tint && !p.center.empty()) j["center"] = p.center;
  char color[16];
  std::snprintf(color, sizeof color, "#%08X", static_cast<unsigned>(p.color));
  j["color"] = color;
  return j;
}

Preview preview_from_json(const nlohmann::json& j) {
  Preview p;
  if (!j.is_object()) return p;
  auto size = [](const std::string& s) {
    return s == "diameter" ? Preview::Size::Diameter : s == "area" ? Preview::Size::Area : Preview::Size::Radius;
  };
  auto circle = [&](const nlohmann::json& c) {
    Preview::Circle out;
    if (!c.is_object()) return out;
    out.size = size(c.value("size", std::string("radius")));
    out.setting = c.value("setting", std::string());
    return out;
  };
  if (j.contains("tint")) {
    p.kind = Preview::Kind::Tint;
    const std::string t = j.value("tint", std::string("below"));
    p.test = t == "above" ? Preview::Test::Above : t == "band" ? Preview::Test::Band : Preview::Test::Below;
    p.level = j.value("level", std::string());
    p.width = j.value("width", std::string());
    p.blur = j.value("blur", std::string());
  } else if (j.contains("circle")) {
    p.kind = Preview::Kind::Circle;
    p.circle = circle(j["circle"]);
    p.label = j.value("label", std::string());
  } else if (j.contains("range")) {
    p.kind = Preview::Kind::Range;
    p.min = circle(j["range"].value("min", nlohmann::json()));
    p.max = circle(j["range"].value("max", nlohmann::json()));
  } else if (j.contains("zoom") && j["zoom"].is_object()) {
    const nlohmann::json& z = j["zoom"];
    p.kind = Preview::Kind::Zoom;
    p.window_mm = z.value("window_mm", 0.0);
    p.fallback = z.value("fallback", std::string());
    p.mark = z.value("mark", 0u);
    if (z.contains("level") && z["level"].is_object()) {
      p.level_output = z["level"].value("output", std::string());
      p.level_field = z["level"].value("field", std::string());
    }
    if (z.contains("keep") && z["keep"].is_object()) {
      p.keep_output = z["keep"].value("output", std::string());
      p.keep_shrink = z["keep"].value("shrink", std::string());
    }
    if (z.contains("drop") && z["drop"].is_object()) {
      p.drop_center = z["drop"].value("center", std::string());
      p.drop_radius = z["drop"].value("radius", std::string());
    }
    p.blur = j.value("blur", std::string());
  } else {
    return p;
  }
  p.center = j.value("center", std::string());
  const std::string color = j.value("color", std::string());
  if (color.size() == 9 && color[0] == '#') p.color = static_cast<std::uint32_t>(std::stoul(color.substr(1), nullptr, 16));
  return p;
}

std::string to_display_string(const Value& v) {
  std::ostringstream s;
  std::visit(
      [&](const auto& x) {
        using T = std::decay_t<decltype(x)>;
        if constexpr (std::is_same_v<T, bool>) {
          s << (x ? "true" : "false");
        } else {
          s << x;
        }
      },
      v);
  return s.str();
}

const Value& SettingsSnapshot::value(int index) const {
  if (index < 0 || index >= static_cast<int>(values_.size())) {
    throw std::out_of_range("SettingsSnapshot: setting not declared");
  }
  return values_[static_cast<std::size_t>(index)];
}

const ParamDesc& SettingsSnapshot::desc(int index) const { return descs_->at(static_cast<std::size_t>(index)); }

int SettingsSnapshot::index_of(const std::string& path) const {
  for (std::size_t i = 0; i < descs_->size() && i < values_.size(); ++i) {
    if ((*descs_)[i].path == path) return static_cast<int>(i);
  }
  return -1;
}

Settings::Settings() : descs_(std::make_shared<std::vector<ParamDesc>>()) { publish_locked(); }
Settings::~Settings() = default;

namespace {
thread_local bool scope_with_image = false;  // Settings::WithImage
thread_local bool scope_turns = false;       // Settings::AsTurns
thread_local std::string scope_lead;         // Settings::AsTurns, its lead
thread_local bool scope_simulation = false;  // Settings::AsSimulation
thread_local std::string scope_section;      // Settings::section
}  // namespace

int Settings::declare(ParamDesc desc) {
  if (desc.label.empty()) {
    auto dot = desc.path.rfind('.');
    desc.label = dot == std::string::npos ? desc.path : desc.path.substr(dot + 1);
  }
  // The preview's sibling names, as full paths (under the base path's prefix if per eye).
  desc.preview = desc.preview.resolved(desc.base.empty() ? desc.path : desc.base);
  const bool standard = !desc.standard.empty();
  const std::string standard_path = standard ? desc.path : std::string();
  if (scope_with_image) desc.with_image = true;
  if (scope_turns && desc.type == ParamType::Choice) {
    desc.turns = true;
    desc.lead = scope_lead;
  }
  if (scope_simulation && !desc.with_image) {
    desc.simulation = true;
    if (desc.section.empty()) desc.section = scope_section;
  }
  std::unique_lock lock(mutex_);
  for (std::size_t i = 0; i < descs_->size(); ++i) {
    if ((*descs_)[i].path == desc.path) {
      if ((*descs_)[i].type != desc.type) {
        throw std::invalid_argument("Settings: " + desc.path + " declared again with another type");
      }
      return static_cast<int>(i);
    }
  }
  Value v = desc.default_value;
  if (std::string err = validate(desc, v); !err.empty()) {
    throw std::invalid_argument("Settings: default of " + desc.path + " is invalid: " + err);
  }
  SettingsChange change;
  int index = 0;
  {
    auto descs = std::make_shared<std::vector<ParamDesc>>(*descs_);
    descs->push_back(std::move(desc));
    descs_ = std::move(descs);
    values_.push_back(std::move(v));
    ++schema_;
    index = static_cast<int>(values_.size() - 1);
    if (descs_->back().path.rfind("rig.", 0) == 0) {
      rig_indices_.push_back(static_cast<std::size_t>(index));
      rig_dirty_ = true;
    }
    publish_locked();
    change.version = version_;
    change.schema = true;
  }
  lock.unlock();
  // What the core declares as common to a kind of component is what it promises (D538): a standard's settings are stable.
  if (standard) mark(standard_path, Mark::Stable);
  notify(change);
  return index;
}

namespace {
// The view a step is being declared for (Settings::ViewScope): its eye and its rank.
thread_local int scope_eye = -1;
thread_local int scope_rank = 0;
}  // namespace

Settings::WithImage::WithImage() : was_(scope_with_image) { scope_with_image = true; }
Settings::WithImage::~WithImage() { scope_with_image = was_; }

Settings::AsTurns::AsTurns(std::string lead) : was_(scope_turns), was_lead_(scope_lead) {
  scope_turns = true;
  scope_lead = std::move(lead);
}
Settings::AsTurns::~AsTurns() {
  scope_turns = was_;
  scope_lead = was_lead_;
}

Settings::AsSimulation::AsSimulation() : was_(scope_simulation), was_section_(scope_section) { scope_simulation = true; }
Settings::AsSimulation::~AsSimulation() {
  scope_simulation = was_;
  scope_section = was_section_;
}
void Settings::section(const std::string& name) { scope_section = name; }

Settings::ViewScope::ViewScope(int eye, int rank) : eye_(scope_eye), rank_(scope_rank) {
  scope_eye = eye;
  scope_rank = rank;
}
Settings::ViewScope::~ViewScope() {
  scope_eye = eye_;
  scope_rank = rank_;
}

std::string Settings::view_suffix(int eye, int rank) {
  return std::string(eye == 0 ? ".left" : ".right") + (rank > 0 ? "_" + std::to_string(rank + 1) : "");
}

bool Settings::is_other_view_path(const std::string& path) {
  const auto dot = path.rfind('.');
  if (dot == std::string::npos) return false;
  const std::string tail = path.substr(dot + 1);
  for (const std::string eye : {"left_", "right_"}) {
    if (tail.size() > eye.size() && tail.compare(0, eye.size(), eye) == 0 &&
        std::all_of(tail.begin() + static_cast<std::ptrdiff_t>(eye.size()), tail.end(),
                    [](unsigned char c) { return std::isdigit(c) != 0; })) {
      return true;
    }
  }
  return false;
}

std::array<int, 2> Settings::declare_per_eye(ParamDesc desc) {
  std::array<int, 2> out{};
  if (desc.label.empty()) {
    auto dot = desc.path.rfind('.');
    desc.label = dot == std::string::npos ? desc.path : desc.path.substr(dot + 1);
  }
  for (int eye = 0; eye < 2; ++eye) {
    ParamDesc d = desc;
    d.base = desc.path;
    d.eye = eye;
    d.view = scope_eye == eye ? scope_rank : 0;
    d.path = desc.path + view_suffix(eye, d.view);
    const std::string path = d.path;
    const bool fresh = d.view > 0 && index_of(path) < 0;
    out[static_cast<std::size_t>(eye)] = declare(std::move(d));
    // A view's own setting starts as the eye's first view has it.
    if (fresh) {
      const int first = index_of(desc.path + view_suffix(eye, 0));
      if (first >= 0) (void)set(path, snapshot()->value(first), ChangeOrigin::Code);
    }
  }
  return out;
}

int Settings::declare_double(std::string path, double def, double min, double max, std::string units,
                             std::string help, Live live) {
  ParamDesc d;
  d.path = std::move(path);
  d.type = ParamType::Double;
  d.default_value = def;
  d.min = min;
  d.max = max;
  d.units = std::move(units);
  d.help = std::move(help);
  d.live = live;
  return declare(std::move(d));
}

int Settings::declare_int(std::string path, std::int64_t def, std::int64_t min, std::int64_t max,
                          std::string units, std::string help, Live live) {
  ParamDesc d;
  d.path = std::move(path);
  d.type = ParamType::Int;
  d.default_value = def;
  d.min = static_cast<double>(min);
  d.max = static_cast<double>(max);
  d.units = std::move(units);
  d.help = std::move(help);
  d.live = live;
  return declare(std::move(d));
}

int Settings::declare_bool(std::string path, bool def, std::string help, Live live, std::vector<std::string> words) {
  ParamDesc d;
  d.path = std::move(path);
  d.type = ParamType::Bool;
  d.default_value = def;
  d.help = std::move(help);
  d.live = live;
  if (words.size() == 2) d.words = std::move(words);
  return declare(std::move(d));
}

int Settings::declare_choice(std::string path, std::string def, std::vector<std::string> choices,
                             std::string help, Live live) {
  ParamDesc d;
  d.path = std::move(path);
  d.type = ParamType::Choice;
  d.default_value = std::move(def);
  d.choices = std::move(choices);
  d.help = std::move(help);
  d.live = live;
  return declare(std::move(d));
}

int Settings::declare_text(std::string path, std::string def, std::string help, Live live) {
  ParamDesc d;
  d.path = std::move(path);
  d.type = ParamType::Text;
  d.default_value = std::move(def);
  d.help = std::move(help);
  d.live = live;
  return declare(std::move(d));
}

int Settings::declare_folder(std::string path, std::string def, std::string help, Live live) {
  ParamDesc d;
  d.path = std::move(path);
  d.type = ParamType::Text;
  d.default_value = std::move(def);
  d.help = std::move(help);
  d.live = live;
  d.path_kind = "folder";
  return declare(std::move(d));
}

int Settings::declare_file(std::string path, std::string def, std::vector<std::string> file_types, std::string help,
                           Live live) {
  ParamDesc d;
  d.path = std::move(path);
  d.type = ParamType::Text;
  d.default_value = std::move(def);
  d.help = std::move(help);
  d.live = live;
  d.path_kind = "file";
  d.file_types = std::move(file_types);
  return declare(std::move(d));
}

void Settings::declare_group(GroupDesc group) {
  if (group.parts.empty()) throw std::invalid_argument("Settings: group " + group.path + " has no parts");
  SettingsChange change;
  {
    std::unique_lock lock(mutex_);
    auto find = [&](const std::vector<ParamDesc>& descs, const std::string& path) -> int {
      for (std::size_t i = 0; i < descs.size(); ++i) {
        if (descs[i].path == path) return static_cast<int>(i);
      }
      return -1;
    };
    // Per-eye parts: one group per suffix the first part has (".left", ".right", ".left_2"…).
    std::vector<std::string> suffixes;
    const std::string& first = group.parts.front().second;
    for (const auto& d : *descs_) {
      if (d.base == first) suffixes.push_back(d.path.substr(first.size()));
    }
    const bool per_eye = !suffixes.empty();
    if (!per_eye) suffixes.emplace_back();
    auto descs = std::make_shared<std::vector<ParamDesc>>(*descs_);
    // The same group declared again (each step that shares the settings declares it): nothing new.
    auto same = [](const GroupDesc& a, const GroupDesc& b) {
      return a.path == b.path && a.kind == b.kind && a.label == b.label && a.help == b.help && a.parts == b.parts &&
             a.camera == b.camera && a.eye_camera == b.eye_camera && a.aim == b.aim && a.named == b.named;
    };
    bool changed = false;
    int complete = 0;
    for (const auto& suffix : suffixes) {
      auto g = std::make_shared<GroupDesc>(group);
      g->path = group.path + suffix;
      g->base = per_eye ? group.path : std::string();
      std::vector<int> index;
      for (auto& [part, path] : g->parts) {
        path += suffix;
        index.push_back(find(*descs, path));
      }
      if (std::find(index.begin(), index.end(), -1) != index.end()) {
        // A view whose parts aren't all declared yet (another step declares the rest): covered
        // when the group is declared again. Not a per-eye group: a mistake.
        if (!per_eye) throw std::invalid_argument("Settings: group " + g->path + ": a part isn't declared");
        continue;
      }
      ++complete;
      bool known = true;
      for (int i : index) {
        const auto& had = (*descs)[static_cast<std::size_t>(i)].group;
        if (!had || !same(*had, *g)) known = false;
      }
      if (known) continue;
      changed = true;
      const std::shared_ptr<const GroupDesc> shared = g;
      for (std::size_t k = 0; k < index.size(); ++k) {
        ParamDesc& d = (*descs)[static_cast<std::size_t>(index[k])];
        d.group = shared;
        d.part = g->parts[k].first;
      }
    }
    if (complete == 0) throw std::invalid_argument("Settings: group " + group.path + ": its parts aren't declared");
    if (!changed) return;
    descs_ = std::move(descs);
    ++schema_;
    publish_locked();
    change.version = version_;
    change.schema = true;
  }
  notify(change);
}

std::vector<std::string> Settings::expand_locked(const std::string& path) const {
  std::vector<std::string> out;
  for (const auto& d : *descs_) {
    if (d.path == path) return {path};
    if (d.base == path) out.push_back(d.path);
    else if (d.group && (d.group->path == path || d.group->base == path)) out.push_back(d.path);
  }
  return out;
}

std::string Settings::set(const std::vector<std::pair<std::string, Value>>& asked, ChangeOrigin origin) {
  // What a person's change brings with it, in the same change (set_brings).
  std::vector<std::pair<std::string, Value>> values = asked;
  if (origin == ChangeOrigin::Ui || origin == ChangeOrigin::Remote) {
    Brings brings;
    {
      std::lock_guard lock(mutex_);
      brings = brings_;
    }
    if (brings) {
      for (auto& [path, v] : brings(asked)) {
        const bool said = std::any_of(values.begin(), values.end(), [&](const auto& pv) { return pv.first == path; });
        if (!said) values.emplace_back(std::move(path), std::move(v));
      }
    }
  }
  std::string message;
  SettingsChange change;
  {
    std::lock_guard lock(mutex_);
    auto find = [&](const std::string& path) -> int {
      for (std::size_t i = 0; i < descs_->size(); ++i) {
        if ((*descs_)[i].path == path) return static_cast<int>(i);
      }
      return -1;
    };
    // Every value first: known, valid, allowed now.
    std::vector<Value> next = values_;
    std::vector<int> touched;
    for (const auto& [path, value] : values) {
      std::vector<std::string> paths;
      if (find(path) >= 0) {
        paths.push_back(path);
      } else {
        for (const auto& d : *descs_) {
          if (d.base == path) paths.push_back(d.path);
        }
      }
      if (paths.empty()) return "unknown setting " + path;
      for (const auto& p : paths) {
        const int i = find(p);
        const ParamDesc& d = (*descs_)[static_cast<std::size_t>(i)];
        Value v = value;
        if (std::string err = validate(d, v); !err.empty()) return p + " " + err;
        if (std::string err = locked_now(d, state_gate_); !err.empty()) return p + " " + err;
        next[static_cast<std::size_t>(i)] = std::move(v);
        if (std::find(touched.begin(), touched.end(), i) == touched.end()) touched.push_back(i);
      }
    }
    // Then each group touched, as a whole.
    std::vector<const GroupDesc*> groups;
    for (int i : touched) {
      const auto& g = (*descs_)[static_cast<std::size_t>(i)].group;
      if (g && std::find(groups.begin(), groups.end(), g.get()) == groups.end()) groups.push_back(g.get());
    }
    for (const GroupDesc* g : groups) {
      std::vector<Value> parts;
      for (const auto& [part, path] : g->parts) {
        const int i = find(path);
        if (i >= 0) parts.push_back(next[static_cast<std::size_t>(i)]);
      }
      if (parts.size() != g->parts.size()) continue;
      if (g->kind == GroupKind::Range && parts.size() == 2) {
        auto num = [](const Value& v) {
          if (const auto* d = std::get_if<double>(&v)) return *d;
          if (const auto* n = std::get_if<std::int64_t>(&v)) return static_cast<double>(*n);
          return 0.0;
        };
        if (num(parts[0]) > num(parts[1])) return g->path + ": the smallest must not be above the largest";
      }
      if (g->check) {
        if (std::string err = g->check(parts); !err.empty()) return g->path + " " + err;
      }
    }
    // Then all of them, as one change.
    bool interactive = false;
    std::string listed;
    for (int i : touched) {
      const auto k = static_cast<std::size_t>(i);
      if (values_[k] == next[k]) continue;
      values_[k] = next[k];
      const std::string& path = (*descs_)[k].path;
      change.values.emplace_back(path, values_[k]);
      if (std::find(editing_.begin(), editing_.end(), path) != editing_.end()) interactive = true;
      listed += (listed.empty() ? "" : ", ") + path + " = " + to_display_string(values_[k]);
    }
    if (change.values.empty()) return {};
    publish_locked();
    change.version = version_;
    change.origin = origin;
    if (logged_origin(origin) && !interactive) {
      message = (change.values.size() == 1 ? "setting " : "settings ") + listed + " (" + origin_name(origin) + ")";
    }
  }
  if (!message.empty()) log(message);
  notify(change);
  return {};
}

int Settings::index_of(const std::string& path) const {
  std::lock_guard lock(mutex_);
  for (std::size_t i = 0; i < descs_->size(); ++i) {
    if ((*descs_)[i].path == path) return static_cast<int>(i);
  }
  return -1;
}

std::string Settings::validate(const ParamDesc& d, Value& v) const {
  // Accept ints for doubles and whole doubles for ints: JSON and sliders don't care.
  if (d.type == ParamType::Double && v.index() == 1) v = static_cast<double>(std::get<std::int64_t>(v));
  if (d.type == ParamType::Int && v.index() == 2) {
    double x = std::get<double>(v);
    if (x != std::floor(x)) return "must be a whole number";
    v = static_cast<std::int64_t>(x);
  }
  ParamType expected = d.type == ParamType::Choice ? ParamType::Text : d.type;
  if (type_of(v) != expected) return "wrong type";
  if ((d.type == ParamType::Int || d.type == ParamType::Double) && d.min < d.max) {
    double x = d.type == ParamType::Int ? static_cast<double>(std::get<std::int64_t>(v)) : std::get<double>(v);
    if (std::isnan(x)) return "must be a number";
    if (x < d.min || x > d.max) {
      std::ostringstream s;
      s << "must be between " << d.min << " and " << d.max;
      return s.str();
    }
  }
  if (d.type == ParamType::Choice) {
    const auto& s = std::get<std::string>(v);
    if (std::find(d.choices.begin(), d.choices.end(), s) == d.choices.end()) return "not one of the allowed values";
  }
  if (d.check) return d.check(v);
  return {};
}

std::string Settings::set(const std::string& path, const Value& value, ChangeOrigin origin) {
  // The base path of a per-eye setting changes both eyes.
  std::vector<std::string> eyes;
  {
    std::lock_guard lock(mutex_);
    bool exact = false;
    for (const auto& d : *descs_) {
      if (d.path == path) exact = true;
      if (d.base == path) eyes.push_back(d.path);
    }
    if (exact) eyes.clear();
  }
  for (const auto& e : eyes) {
    if (std::string err = set(e, value, origin); !err.empty()) return err;
  }
  if (!eyes.empty()) return {};
  // A person's change that brings others with it: one change, all of them (set_brings).
  if (origin == ChangeOrigin::Ui || origin == ChangeOrigin::Remote) {
    Brings brings;
    {
      std::lock_guard lock(mutex_);
      brings = brings_;
    }
    if (brings && !brings({{path, value}}).empty()) return set(std::vector<std::pair<std::string, Value>>{{path, value}}, origin);
  }

  std::string message;
  SettingsChange change;
  {
    std::lock_guard lock(mutex_);
    std::size_t i = 0;
    for (; i < descs_->size(); ++i) {
      if ((*descs_)[i].path == path) break;
    }
    if (i == descs_->size()) return "unknown setting " + path;
    const ParamDesc& d = (*descs_)[i];
    Value v = value;
    if (std::string err = validate(d, v); !err.empty()) return path + " " + err;
    if (std::string err = locked_now(d, state_gate_); !err.empty()) return path + " " + err;
    if (values_[i] == v) return {};
    values_[i] = std::move(v);
    publish_locked();
    change.version = version_;
    change.origin = origin;
    change.values.emplace_back(path, values_[i]);
    bool interactive = std::find(editing_.begin(), editing_.end(), path) != editing_.end();
    if (logged_origin(origin) && !interactive) {
      message = std::string("setting ") + path + " = " + to_display_string(values_[i]) + " (" + origin_name(origin) + ")";
    }
  }
  if (!message.empty()) log(message);
  notify(change);
  return {};
}

std::string Settings::set_json(const std::string& path, const nlohmann::json& j, ChangeOrigin origin) {
  Value v;
  if (j.is_boolean()) {
    v = j.get<bool>();
  } else if (j.is_number_integer()) {
    v = j.get<std::int64_t>();
  } else if (j.is_number()) {
    v = j.get<double>();
  } else if (j.is_string()) {
    v = j.get<std::string>();
  } else {
    return path + ": unsupported value";
  }
  return set(path, v, origin);
}

void Settings::begin_edit(const std::string& path) {
  {
    std::lock_guard lock(mutex_);
    // A group's path: all its parts (a dragged rectangle moves them together).
    std::vector<std::string> paths = expand_locked(path);
    if (paths.empty()) paths.push_back(path);
    for (const auto& p : paths) {
      if (std::find(editing_.begin(), editing_.end(), p) == editing_.end()) editing_.push_back(p);
    }
  }
  log("edit started " + path);
}

void Settings::end_edit(const std::string& path) {
  std::string message;
  {
    std::lock_guard lock(mutex_);
    std::vector<std::string> paths = expand_locked(path);
    if (paths.empty()) paths.push_back(path);
    for (const auto& p : paths) editing_.erase(std::remove(editing_.begin(), editing_.end(), p), editing_.end());
    std::string listed;
    for (std::size_t i = 0; i < descs_->size(); ++i) {
      if (std::find(paths.begin(), paths.end(), (*descs_)[i].path) != paths.end()) {
        listed += (listed.empty() ? "" : ", ") + (*descs_)[i].path + " = " + to_display_string(values_[i]);
      }
    }
    if (!listed.empty()) message = "edit finished " + listed;
  }
  if (!message.empty()) log(message);
}

SettingsSnapshotPtr Settings::snapshot() const {
  std::lock_guard lock(mutex_);
  return snapshot_;
}

void Settings::mark(const std::string& prefix, Mark mark) {
  std::lock_guard lock(mutex_);
  for (auto& m : marks_) {
    if (m.first == prefix) {
      m.second = mark;
      return;
    }
  }
  marks_.emplace_back(prefix, mark);
}

Mark Settings::mark_of(const std::string& path) const {
  std::lock_guard lock(mutex_);
  Mark found = Mark::Changing;
  std::size_t longest = 0;
  for (const auto& [prefix, mark] : marks_) {
    if (prefix.size() >= longest && path.compare(0, prefix.size(), prefix) == 0) {
      found = mark;
      longest = prefix.size();
    }
  }
  return found;
}

std::vector<std::pair<std::string, Mark>> Settings::marks() const {
  std::lock_guard lock(mutex_);
  return marks_;
}

std::vector<ParamDesc> Settings::descriptors() const {
  std::lock_guard lock(mutex_);
  return *descs_;
}

void Settings::set_event_sink(EventSink sink) {
  std::lock_guard lock(mutex_);
  sink_ = std::move(sink);
}

void Settings::set_state_gate(StateGate gate) {
  std::lock_guard lock(mutex_);
  state_gate_ = std::move(gate);
}

void Settings::set_brings(Brings brings) {
  std::lock_guard lock(mutex_);
  brings_ = std::move(brings);
}

void Settings::reset_to_defaults(const std::function<bool(const std::string&)>& keep) {
  SettingsChange change;
  change.origin = ChangeOrigin::Profile;
  {
    std::lock_guard lock(mutex_);
    for (std::size_t i = 0; i < descs_->size(); ++i) {
      const ParamDesc& d = (*descs_)[i];
      if (keep && keep(d.path)) continue;
      if (values_[i] != d.default_value) {
        values_[i] = d.default_value;
        change.values.emplace_back(d.path, d.default_value);
      }
    }
    if (change.values.empty()) return;
    publish_locked();
    change.version = version_;
  }
  notify(change);
}

nlohmann::json Settings::value_to_json(const Value& v) {
  return std::visit([](const auto& x) { return nlohmann::json(x); }, v);
}

nlohmann::json Settings::to_json() const {
  std::lock_guard lock(mutex_);
  nlohmann::json j = nlohmann::json::object();
  for (std::size_t i = 0; i < descs_->size(); ++i) j[(*descs_)[i].path] = value_to_json(values_[i]);
  return j;
}

std::vector<std::string> Settings::load_json(const nlohmann::json& values, ChangeOrigin origin) {
  std::vector<std::string> problems;
  if (!values.is_object()) {
    problems.emplace_back("settings must be a JSON object");
    return problems;
  }
  for (const auto& [path, v] : values.items()) {
    if (retired(path)) continue;
    if (std::string err = set_json(path, v, origin); !err.empty()) problems.push_back(err);
  }
  return problems;
}

std::vector<std::string> Settings::editing() const {
  std::lock_guard lock(mutex_);
  return editing_;
}

int Settings::on_change(ChangeListener listener) {
  std::unique_lock lock(listeners_mutex_);
  const int id = next_listener_++;
  listeners_[id] = std::move(listener);
  return id;
}

void Settings::remove_change_listener(int id) {
  std::unique_lock lock(listeners_mutex_);  // waits for calls in progress
  listeners_.erase(id);
}

void Settings::notify(const SettingsChange& change) {
  std::shared_lock lock(listeners_mutex_);
  for (const auto& [id, listener] : listeners_) listener(change);
}

void Settings::publish_locked() {
  auto snap = std::make_shared<SettingsSnapshot>();
  snap->version_ = ++version_;
  snap->schema_ = schema_;
  snap->descs_ = descs_;
  snap->values_ = values_;
  // The rig the rig.* settings say: decoded again only when one of them changed (or was declared).
  bool rig_changed = rig_dirty_ || !snapshot_;
  for (std::size_t k = 0; !rig_changed && k < rig_indices_.size(); ++k) {
    rig_changed = values_[rig_indices_[k]] != snapshot_->values_[rig_indices_[k]];
  }
  rig_dirty_ = false;
  snap->rig_ = rig_changed ? make_rig(*snap) : snapshot_->rig_;
  snapshot_ = std::move(snap);
}

void Settings::log(const std::string& message) {
  EventSink sink;
  {
    std::lock_guard lock(mutex_);
    sink = sink_;
  }
  if (sink) sink(message);
}

}  // namespace oi
