#include "openiris/families.hpp"

#include <algorithm>
#include <map>
#include <mutex>

#include "openiris/glint_search.hpp"
#include "openiris/output_store.hpp"
#include "openiris/plugin.hpp"
#include "openiris/plugin_loader.hpp"
#include "openiris/smoothing.hpp"

namespace oi {

NameRefused::NameRefused(const std::string& what) : std::runtime_error(what) {}
NameRefused::~NameRefused() = default;

namespace {

using Json = nlohmann::json;

struct Declared {
  Family family;
  std::string by;  // "core", or a plugin's name
};

// Process-wide, as the registries of components are.
std::mutex& names_mutex() {
  static std::mutex m;
  return m;
}
std::vector<Declared>& families() {
  static std::vector<Declared> list;
  return list;
}
/// Every component's ID, whatever its kind: a profile's steps are one namespace (steps.hpp).
struct Claim {
  std::string kind;
  std::string plugin;
};
std::map<std::string, Claim>& claims() {
  static std::map<std::string, Claim> map;
  return map;
}

const Declared* find_locked(const std::string& name) {
  for (const auto& d : families()) {
    if (d.family.name == name) return &d;
  }
  return nullptr;
}

/// A shared setting of the pupil's or the glints' family: a gray level or a size of the subject's eye, adjusted watching it.
FamilySetting eye_setting(const char* name, const char* label, ParamType type, Value def, double min, double max, const char* units,
                          std::string help, Preview preview, Mark mark = Mark::Changing) {
  FamilySetting s;
  s.area = "pipeline";
  s.per_eye = true;
  s.mark = mark;
  s.desc.path = name;
  s.desc.label = label;
  s.desc.type = type;
  s.desc.default_value = std::move(def);
  s.desc.min = min;
  s.desc.max = max;
  s.desc.units = units;
  s.desc.help = std::move(help);
  s.desc.preview = std::move(preview);
  return s;
}

}  // namespace

std::vector<Family> core_families() {
  // The pupil's: what both pupil steps read (the one that finds it and the one that measures it). The previews (UI-SPEC 8.2):
  // the pixels the threshold selects, on the image smoothed as the steps smooth it. The two thresholds are promised (#62, docs/interfaces.md): their names, types and units only grow.
  std::vector<FamilySetting> pupil = {
      eye_setting("threshold", "Pupil threshold", ParamType::Double, 60.0, 0, 255, "gray level", "Pixels darker than this are pupil.",
                  Preview::tint_below().smoothed_by("pipeline.pupil.blur"), Mark::Stable),
      // In mm at the eye (settings-in-mm): the 4 px it was, at the scale the defaults were made at (kSizeDefaultsMmPerPx).
      eye_setting("min_radius", "Smallest pupil radius", ParamType::Double, 4 * kSizeDefaultsMmPerPx, 0.05, 20, "mm",
                  "Smallest pupil radius accepted, in mm at the eye, as the globe in view scales it (the head's pose, the "
                  "calibration's and the slip's). The largest is the iris's: the subject's iris width "
                  "(set in Calibrate) over the pixel size at the eye.",
                  Preview{}),  // no preview: not a subject parameter, not on every eye all the time (the PI, 2026-11-30)
      eye_setting("blur", "Pupil smoothing", ParamType::Int, std::int64_t{0}, 0, kMaxBlur, "px",
                  "Smoothing before the pupil threshold, for grainy images: the radius of a binomial kernel (about a "
                  "Gaussian of σ = √(radius / 2) px). 0: none. Glints are still found on the image as it is.",
                  Preview{}),  // no preview: its effect shows in the threshold's tint, which is made on the smoothed image (the PI, 2026-12-01)
  };
  pupil[0].desc.auto_command = "pupil.measure_threshold";  // the Eyes view's Auto (Tracker::measure_pupil_thresholds)
  std::vector<FamilySetting> glints = {
      eye_setting("threshold", "Glint threshold", ParamType::Double, 230.0, 1, 255, "gray level",
                  "Pixels at least this bright can be glints.", Preview::tint_above(), Mark::Stable),
  };
  glints[0].desc.auto_command = "glints.reset_threshold";  // the Eyes view's Auto (Tracker::reset_glint_thresholds)
  return {
      {"cameras", "deliver the cameras' frames", {}},
      {"image", "the pictures steps read", {}},
      {"eyes", "find the eyes in a whole frame", {}},
      {"face", "find the face", {}},
      {"pupil_approx", "find where the pupil is", {}},
      {"pupil", "measure the pupil", std::move(pupil)},
      {"glints", "find the lights' reflections on the cornea", std::move(glints)},
      {"p4", "find the reflection from the back of the lens", {}},
      {"iris", "find the iris", {}},
      {"eyelids", "find the eyelids", {}},
      {"torsion", "measure the eye's turn about the line of sight", {}},
      {"eye", "where the eye is and how it is turned", {}},
      {"head", "where the head is and how it is turned", {}},
      {"gaze", "where the eyes look", {}},
      {"target", "what the subject is asked to look at", {}},
  };
}

std::string family_setting_path(const Family& family, const FamilySetting& setting) {
  return setting.area + "." + family.name + "." + setting.desc.path;
}

Json family_json(const Family& family) {
  Json settings = Json::array();
  for (const auto& s : family.settings) {
    ParamDesc d = s.desc;
    d.path = family_setting_path(family, s);
    d.family = family.name;
    Json j = describe(d);
    j["per_eye"] = s.per_eye;
    j["mark"] = to_string(s.mark);
    settings.push_back(std::move(j));
  }
  return {{"name", family.name}, {"function", family.function}, {"settings", std::move(settings)}};
}

FamilyRegistry::FamilyRegistry() {
  for (auto& f : core_families()) families().push_back({std::move(f), "core"});
}

FamilyRegistry& FamilyRegistry::instance() {
  static FamilyRegistry r;
  return r;
}

void FamilyRegistry::declare(Family family) {
  const std::string by = registering_plugin();  // before this registry's lock: it takes the loader's
  if (!id_part(family.name)) {
    throw NameRefused(by + " declares the family \"" + family.name + "\": a family's name is lowercase letters, digits and underscores");
  }
  // A shared setting is at <area>.<family>.<name>: one part each, so it is in no component's address.
  for (const auto& s : family.settings) {
    if (!id_part(s.area) || !id_part(s.desc.path)) {
      throw NameRefused(by + " declares the family \"" + family.name + "\" with the shared setting \"" + s.area + "." + family.name + "." +
                        s.desc.path + "\": its area and its name are each lowercase letters, digits and underscores");
    }
  }
  // A new one: a setting's address leaves the core's `oi` out, so a plugin and a family never share a name (PLUGINS-SPEC
  // 25.3). Asked before this registry's lock: it takes the loader's.
  const bool a_plugins_name = family.name == id_owner(by) || plugin_known(family.name);
  std::lock_guard lock(names_mutex());
  if (const Declared* there = find_locked(family.name)) {
    if (family_json(there->family) == family_json(family)) return;  // the same record
    throw NameRefused("the family \"" + family.name + "\" is declared differently by " + there->by + " (\"" + there->family.function +
                      "\", " + std::to_string(there->family.settings.size()) + " shared settings) and " + by + " (\"" + family.function +
                      "\", " + std::to_string(family.settings.size()) + " shared settings)");
  }
  if (a_plugins_name) {
    throw NameRefused(by + " declares the family \"" + family.name + "\", which is a plugin's name: no family is named like a plugin");
  }
  families().push_back({std::move(family), by});
}

std::optional<Family> FamilyRegistry::find(const std::string& name) const {
  std::lock_guard lock(names_mutex());
  const Declared* d = find_locked(name);
  return d != nullptr ? std::optional<Family>(d->family) : std::nullopt;
}

std::vector<Family> FamilyRegistry::all() const {
  std::lock_guard lock(names_mutex());
  std::vector<Family> out;
  for (const auto& d : families()) out.push_back(d.family);
  return out;
}

std::string FamilyRegistry::declared_by(const std::string& name) const {
  std::lock_guard lock(names_mutex());
  const Declared* d = find_locked(name);
  return d != nullptr ? d->by : std::string();
}

void FamilyRegistry::forget(const std::string& plugin) {
  std::lock_guard lock(names_mutex());
  std::erase_if(families(), [&](const Declared& d) { return d.by == plugin; });
  std::erase_if(claims(), [&](const auto& c) { return c.second.plugin == plugin; });
}

void declare_family(Family family, PluginContext& plugin) {
  try {
    FamilyRegistry::instance().declare(std::move(family));
  } catch (const NameRefused&) {
    plugin.refused = true;
    throw;
  }
}

std::string id_owner(const std::string& plugin) { return plugin == "core" ? "oi" : plugin; }

bool id_part(std::string_view part) {
  return !part.empty() && std::all_of(part.begin(), part.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_'; });
}

std::string component_id(const std::string& plugin, const std::string& family, const std::string& method) {
  return id_owner(plugin) + "." + family + (method.empty() ? "" : "." + method);
}

std::string_view without_oi(std::string_view id) { return id.substr(0, 3) == "oi." ? id.substr(3) : id; }

std::string settings_address(std::string_view area, std::string_view step) {
  return std::string(area) + "." + std::string(without_oi(step)) + ".";
}

bool output_id_formed(std::string_view output_id) {
  int parts = 0;
  for (std::size_t from = 0; from <= output_id.size();) {
    const auto slash = std::min(output_id.find('/', from), output_id.size());
    if (!id_part(output_id.substr(from, slash - from))) return false;
    ++parts;
    from = slash + 1;
  }
  return parts == 2 || parts == 3;
}

std::string output_family(std::string_view output_id) {
  const auto first = output_id.find('/');
  if (first == std::string_view::npos) return {};
  const auto second = output_id.find('/', first + 1);
  return std::string(output_id.substr(first + 1, second == std::string_view::npos ? second : second - first - 1));
}

std::string output_id_problem(std::string_view output_id, bool families_here) {
  const std::string id(output_id);
  if (!output_id_formed(output_id)) {
    return "\"" + id + "\" is not an output's ID: <library>/<family> or <library>/<family>/<what>, each part lowercase letters, digits and underscores";
  }
  if (const std::string family = output_family(output_id); families_here && FamilyRegistry::instance().declared_by(family).empty()) {
    return id + ": \"" + family + "\" is not a declared family (the core's are in families.hpp; a plugin declares its own with declare_family, before its outputs are registered)";
  }
  return {};
}

std::vector<std::string> settings_problems(const std::string& id, const std::string& address, const std::vector<ParamDesc>& settings) {
  std::vector<std::string> problems;
  for (const auto& d : settings) {
    const std::string& path = d.base.empty() ? d.path : d.base;  // a per-eye setting: without the eye's suffix
    if (path.rfind(address, 0) == 0) continue;
    if (d.family.empty()) {
      problems.push_back(id + " declares the setting " + path + ", which is neither under its address (" + address +
                         ") nor a family's shared setting, declared from the family's record (families.hpp)");
      continue;
    }
    // As the family's record declares it: there, of its type, and per eye or not.
    const auto family = FamilyRegistry::instance().find(d.family);
    const auto shared = family ? std::find_if(family->settings.begin(), family->settings.end(), [&](const FamilySetting& s) {
      return family_setting_path(*family, s) == path;
    }) : std::vector<FamilySetting>::const_iterator{};
    if (!family || shared == family->settings.end()) {
      problems.push_back(id + " declares the setting " + path + " as shared by the family \"" + d.family + "\", which declares no such setting");
    } else if (shared->desc.type != d.type || shared->per_eye != !d.base.empty()) {
      problems.push_back(id + " declares the setting " + path + " another way than its family \"" + d.family +
                         "\" does (its type, or one for each eye): a shared setting is declared from the family's record");
    }
  }
  return problems;
}

std::vector<std::string> promise_problems(const std::string& id, const ComponentDeclaration& declared) {
  static const std::string kRule = ", which is not stable: what is stable requires only stable outputs (docs/interfaces.md)";
  std::vector<std::string> problems;
  if (declared.mark == Mark::Stable) {
    for (const auto& in : declared.inputs) {
      if (!in.required || in.def == nullptr || mark_of(*in.def) == Mark::Stable) continue;
      problems.push_back(id + " is marked stable and requires " + in.def->id + kRule);
    }
  }
  // A procedure's own mark (a calibration's): under a stable component, and what it lists read as an input is. It names its
  // inputs by ID, so each is looked up: among the component's own inputs, then among the outputs registered.
  for (const auto& p : declared.procedures) {
    if (p.mark != Mark::Stable) continue;
    const std::string what = id + "'s procedure " + p.id + " is marked stable and ";
    if (declared.mark != Mark::Stable) problems.push_back(what + id + " is not: a procedure is promised under a stable component");
    for (const auto& in : p.inputs) {
      const auto own = std::find_if(declared.inputs.begin(), declared.inputs.end(), [&](const DeclaredInput& i) { return i.def != nullptr && i.def->id == in.id; });
      const OutputDef* def = own != declared.inputs.end() ? own->def : OutputCatalog::instance().find(in.id);
      if (def == nullptr) {
        problems.push_back(what + "lists " + in.id + ", which is no output: not one the component reads, nor one registered");
      } else if (in.required && mark_of(*def) != Mark::Stable) {
        problems.push_back(what + "needs " + in.id + kRule);
      }
    }
  }
  return problems;
}

std::string register_component(const char* kind, const char* area, const std::string& plugin, const std::string& family,
                               const std::string& method, const std::function<void(Declarations&)>& declare) {
  const std::string id = component_id(plugin, family, method);
  const std::string what = std::string("the ") + kind + " " + id + " (registered by " + plugin + ")";
  if (!id_part(id_owner(plugin)) || !id_part(family) || !(method.empty() || id_part(method))) {
    throw NameRefused(what + ": each part of an ID is lowercase letters, digits and underscores");
  }
  // The core names every method; a plugin's only component of a family may have none.
  if (method.empty() && plugin == "core") throw NameRefused(what + ": a component of the core has a method (<who>.<family>.<method>)");
  if (FamilyRegistry::instance().declared_by(family).empty()) {
    throw NameRefused(what + ": \"" + family + "\" is not a declared family (the core's are in families.hpp; a plugin declares its own with declare_family)");
  }
  // What it declares, on settings of its own: each under its address, or a family's shared one.
  if (declare) {
    Settings scratch;
    const std::string address = settings_address(area, id);
    Declarations d(scratch, address, id, 0);
    declare(d);
    if (const auto problems = settings_problems(id, address, scratch.descriptors()); !problems.empty()) {
      throw NameRefused(what + ": " + problems.front());
    }
    // What its marks promise: a stable component, and a stable procedure of it, require only stable outputs.
    if (const auto problems = promise_problems(id, d.declaration()); !problems.empty()) throw NameRefused(what + ": " + problems.front());
  }
  std::lock_guard lock(names_mutex());
  if (const auto it = claims().find(id); it != claims().end()) {
    throw NameRefused(what + ": that ID is taken by the " + it->second.kind + " registered by " + it->second.plugin +
                      " (no two components share an ID, whatever their kinds)");
  }
  claims()[id] = {kind, plugin};
  return id;
}

std::string component_kind_of(const std::string& id) {
  std::lock_guard lock(names_mutex());
  const auto it = claims().find(id);
  return it == claims().end() ? std::string() : it->second.kind;
}

std::array<int, 2> declare_family_setting(Settings& settings, const std::string& family, const std::string& name, bool per_eye) {
  const auto record = FamilyRegistry::instance().find(family);
  const auto setting = record ? std::find_if(record->settings.begin(), record->settings.end(), [&](const FamilySetting& s) { return s.desc.path == name; })
                              : std::vector<FamilySetting>::const_iterator{};
  if (!record || setting == record->settings.end()) {
    throw NameRefused("the family \"" + family + "\" declares no shared setting \"" + name + "\"");
  }
  if (setting->per_eye != per_eye) {
    throw NameRefused(family_setting_path(*record, *setting) + " is " + (setting->per_eye ? "a per-eye setting" : "one setting for both eyes") +
                      ": it is read as its family declares it");
  }
  ParamDesc d = setting->desc;
  d.path = family_setting_path(*record, *setting);
  d.family = record->name;
  if (setting->mark == Mark::Stable) settings.mark(d.path, Mark::Stable);
  if (per_eye) return settings.declare_per_eye(std::move(d));
  const int index = settings.declare(std::move(d));
  return {index, index};
}

}  // namespace oi
