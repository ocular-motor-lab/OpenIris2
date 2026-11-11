#include "openiris/settings.hpp"

#include <unordered_map>
#include <algorithm>
#include <cmath>
#include <sstream>
#include <stdexcept>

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

nlohmann::json describe(const ParamDesc& d) {
  nlohmann::json j = {{"path", d.path},
                      {"label", d.label},
                      {"type", to_string(d.type)},
                      {"default", Settings::value_to_json(d.default_value)},
                      {"units", d.units},
                      {"help", d.help},
                      {"live", d.dynamic},
                      {"role", d.role == ParamRole::Subject ? "subject" : "advanced"}};
  if (d.min < d.max) j["range"] = {d.min, d.max};
  if (!d.choices.empty()) j["choices"] = d.choices;
  if (!d.preview.empty()) j["preview"] = to_json(d.preview);
  if (!d.base.empty()) {
    j["base"] = d.base;
    j["eye"] = d.eye == 0 ? "left" : "right";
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
  d.dynamic = j.value("live", true);
  d.role = j.value("role", std::string("advanced")) == "subject" ? ParamRole::Subject : ParamRole::Advanced;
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
  if (j.contains("base") && j["base"].is_string()) {
    d.base = j["base"].get<std::string>();
    d.eye = j.value("eye", std::string("left")) == "right" ? 1 : 0;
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
  } else if (s == "size-area") {
    *this = range({{}, Size::Area}, {"max_radius", Size::Radius}, "oi/pupil/center");
  } else if (s == "size-radius") {
    *this = range({"min_area", Size::Area}, {{}, Size::Radius}, "oi/pupil/center");
  } else if (s == "iris-diameter") {
    *this = circle_of(Size::Diameter, "oi/pupil/center");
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

Preview Preview::circle_of(Size size, std::string center, std::uint32_t color, std::string setting) {
  Preview p;
  p.kind = Kind::Circle;
  p.circle = {std::move(setting), size};
  p.center = std::move(center);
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
      break;
    case Preview::Kind::Circle: j["circle"] = circle(p.circle); break;
    case Preview::Kind::Range: j["range"] = {{"min", circle(p.min)}, {"max", circle(p.max)}}; break;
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
  } else if (j.contains("circle")) {
    p.kind = Preview::Kind::Circle;
    p.circle = circle(j["circle"]);
  } else if (j.contains("range")) {
    p.kind = Preview::Kind::Range;
    p.min = circle(j["range"].value("min", nlohmann::json()));
    p.max = circle(j["range"].value("max", nlohmann::json()));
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

Settings::Settings() : descs_(std::make_shared<std::vector<ParamDesc>>()) { publish_locked(); }
Settings::~Settings() = default;

int Settings::declare(ParamDesc desc) {
  if (desc.label.empty()) {
    auto dot = desc.path.rfind('.');
    desc.label = dot == std::string::npos ? desc.path : desc.path.substr(dot + 1);
  }
  // The preview's sibling names, as full paths (under the base path's prefix if per eye).
  desc.preview = desc.preview.resolved(desc.base.empty() ? desc.path : desc.base);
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
    publish_locked();
    change.version = version_;
    change.schema = true;
    index = static_cast<int>(values_.size() - 1);
  }
  lock.unlock();
  notify(change);
  return index;
}

namespace {
// The view a step is being declared for (Settings::ViewScope): its eye and its rank.
thread_local int scope_eye = -1;
thread_local int scope_rank = 0;
}  // namespace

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
                             std::string help, bool dynamic) {
  ParamDesc d;
  d.path = std::move(path);
  d.type = ParamType::Double;
  d.default_value = def;
  d.min = min;
  d.max = max;
  d.units = std::move(units);
  d.help = std::move(help);
  d.dynamic = dynamic;
  return declare(std::move(d));
}

int Settings::declare_int(std::string path, std::int64_t def, std::int64_t min, std::int64_t max,
                          std::string units, std::string help, bool dynamic) {
  ParamDesc d;
  d.path = std::move(path);
  d.type = ParamType::Int;
  d.default_value = def;
  d.min = static_cast<double>(min);
  d.max = static_cast<double>(max);
  d.units = std::move(units);
  d.help = std::move(help);
  d.dynamic = dynamic;
  return declare(std::move(d));
}

int Settings::declare_bool(std::string path, bool def, std::string help, bool dynamic) {
  ParamDesc d;
  d.path = std::move(path);
  d.type = ParamType::Bool;
  d.default_value = def;
  d.help = std::move(help);
  d.dynamic = dynamic;
  return declare(std::move(d));
}

int Settings::declare_choice(std::string path, std::string def, std::vector<std::string> choices,
                             std::string help, bool dynamic) {
  ParamDesc d;
  d.path = std::move(path);
  d.type = ParamType::Choice;
  d.default_value = std::move(def);
  d.choices = std::move(choices);
  d.help = std::move(help);
  d.dynamic = dynamic;
  return declare(std::move(d));
}

int Settings::declare_text(std::string path, std::string def, std::string help, bool dynamic) {
  ParamDesc d;
  d.path = std::move(path);
  d.type = ParamType::Text;
  d.default_value = std::move(def);
  d.help = std::move(help);
  d.dynamic = dynamic;
  return declare(std::move(d));
}

int Settings::index_of(const std::string& requested) const {
  const std::string path = current_setting_path(requested);  // an older name still works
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

std::string Settings::set(const std::string& requested, const Value& value, ChangeOrigin origin) {
  const std::string path = current_setting_path(requested);  // an older name still works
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
    if (!d.dynamic && static_gate_ && !static_gate_()) return path + " can only change while not tracking";
    if (values_[i] == v) return {};
    values_[i] = std::move(v);
    publish_locked();
    change.version = version_;
    change.origin = origin;
    change.values.emplace_back(path, values_[i]);
    bool interactive = std::find(editing_.begin(), editing_.end(), path) != editing_.end();
    if (origin == ChangeOrigin::Remote || (logging_ && !interactive)) {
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

void Settings::begin_edit(const std::string& requested) {
  const std::string path = current_setting_path(requested);
  bool log_it = false;
  {
    std::lock_guard lock(mutex_);
    if (std::find(editing_.begin(), editing_.end(), path) == editing_.end()) editing_.push_back(path);
    log_it = logging_;
  }
  if (log_it) log("edit started " + path);
}

void Settings::end_edit(const std::string& requested) {
  const std::string path = current_setting_path(requested);
  std::string message;
  {
    std::lock_guard lock(mutex_);
    editing_.erase(std::remove(editing_.begin(), editing_.end(), path), editing_.end());
    if (logging_) {
      for (std::size_t i = 0; i < descs_->size(); ++i) {
        if ((*descs_)[i].path == path) message = "edit finished " + path + " = " + to_display_string(values_[i]);
      }
    }
  }
  if (!message.empty()) log(message);
}

SettingsSnapshotPtr Settings::snapshot() const {
  std::lock_guard lock(mutex_);
  return snapshot_;
}

std::vector<ParamDesc> Settings::descriptors() const {
  std::lock_guard lock(mutex_);
  return *descs_;
}

void Settings::set_event_sink(EventSink sink) {
  std::lock_guard lock(mutex_);
  sink_ = std::move(sink);
}

void Settings::set_static_gate(StaticGate gate) {
  std::lock_guard lock(mutex_);
  static_gate_ = std::move(gate);
}

void Settings::set_logging(bool on) {
  std::lock_guard lock(mutex_);
  logging_ = on;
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

std::string current_setting_path(const std::string& path) {
  // Every old name, exactly: renaming by prefix would turn a current name into a wrong one
  // (calibration.gaze. was gaze.poly's, and is the start of calibration.gaze.eye_model.).
  static const std::unordered_map<std::string, std::string> kRenamed = {
      {"calibration.eye.mm_per_px", "calibration.gaze.eye_model.mm_per_px"},
      {"calibration.eye.iris_mm", "calibration.gaze.eye_model.iris_mm"},
      {"calibration.eye.direct_view", "calibration.gaze.eye_model.direct_view"},
      {"calibration.eye.camera_azimuth", "calibration.gaze.eye_model.camera_azimuth"},
      {"calibration.eye.camera_elevation", "calibration.gaze.eye_model.camera_elevation"},
      {"calibration.eye.use_glints", "calibration.gaze.eye_model.use_glints"},
      {"calibration.eye.grid", "calibration.gaze.eye_model.grid"},
      {"calibration.eye.amplitude", "calibration.gaze.eye_model.amplitude"},
      {"calibration.eye.settle", "calibration.gaze.eye_model.settle"},
      {"calibration.eye.collect", "calibration.gaze.eye_model.collect"},
      {"calibration.gaze.grid", "calibration.gaze.poly.grid"},
      {"calibration.gaze.amplitude", "calibration.gaze.poly.amplitude"},
      {"calibration.gaze.settle", "calibration.gaze.poly.settle"},
      {"calibration.gaze.collect", "calibration.gaze.poly.collect"},
      {"calibration.gaze.use_glints", "calibration.gaze.poly.use_glints"},
      {"calibration.gain.horizontal", "calibration.gaze.gain.horizontal"},
      {"calibration.gain.vertical", "calibration.gaze.gain.vertical"},
      {"calibration.gain.mirror", "calibration.gaze.gain.mirror"},
      {"calibration.gain.collect", "calibration.gaze.gain.collect"},
      {"calibration.head.collect", "calibration.head.reference.collect"},
      {"calibration.ridge.targets", "calibration.gaze.ridge.targets"},
      {"calibration.ridge.amplitude", "calibration.gaze.ridge.amplitude"},
      {"calibration.ridge.settle", "calibration.gaze.ridge.settle"},
      {"calibration.ridge.collect", "calibration.gaze.ridge.collect"},
      {"calibration.ridge.lambda", "calibration.gaze.ridge.lambda"},
      {"calibration.ridge.weighting", "calibration.gaze.ridge.weighting"},
      {"analysis.saccades.threshold", "analysis.saccades.velocity.threshold"},
      {"analysis.saccades.min_duration", "analysis.saccades.velocity.min_duration"},
      {"analysis.saccades.window", "analysis.saccades.velocity.window"},
      {"analysis.blinks.min_duration", "analysis.blinks.status.min_duration"},
      {"analysis.blinks.max_duration", "analysis.blinks.status.max_duration"},
  };
  const auto it = kRenamed.find(path);
  return it == kRenamed.end() ? path : it->second;
}

nlohmann::json with_current_setting_paths(const nlohmann::json& values) {
  if (!values.is_object()) return values;
  nlohmann::json out = nlohmann::json::object();
  for (const auto& [path, value] : values.items()) out[current_setting_path(path)] = value;
  return out;
}

}  // namespace oi
