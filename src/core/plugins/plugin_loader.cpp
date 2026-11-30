#include "openiris/plugin_loader.hpp"

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <mutex>
#include <set>
#include <sstream>

#include <nlohmann/json.hpp>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <dlfcn.h>
#endif

#include "openiris/analysis.hpp"
#include "openiris/app_folders.hpp"
#include "openiris/calibration.hpp"
#include "openiris/families.hpp"
#include "openiris/log.hpp"
#include "openiris/playback.hpp"
#include "openiris/pipeline.hpp"
#include "openiris/plugin.hpp"
#include "openiris/profiles.hpp"
#include "openiris/source.hpp"

namespace oi {

namespace fs = std::filesystem;

namespace {

#if defined(_WIN32)
constexpr const char* kModuleExtension = ".dll";
#elif defined(__APPLE__)
constexpr const char* kModuleExtension = ".dylib";
#else
constexpr const char* kModuleExtension = ".so";
#endif
constexpr const char* kModulePrefix = "openiris-";

// Process-wide, like the modules themselves (SPEC 7.5).
std::recursive_mutex& loader_mutex() {
  static std::recursive_mutex m;
  return m;
}
std::vector<PluginModule>& modules() {
  static std::vector<PluginModule> list;
  return list;
}
std::vector<fs::path>& folders_searched() {
  static std::vector<fs::path> list;
  return list;
}
std::string& current() {
  static std::string name = "core";
  return name;
}

using Json = nlohmann::json;

/// Which plugins someone turned on or off on this computer (plugins_file()).
Json& choices() {
  static Json j = Json::object();
  return j;
}

const ShippedPlugin* shipped(const std::string& name) {
  int count = 0;
  const ShippedPlugin* list = shipped_plugins(count);
  for (int i = 0; i < count; ++i) {
    if (name == list[i].name) return &list[i];
  }
  return nullptr;
}

/// What a shipped plugin says it gives.
std::vector<std::string> gives_of(const ShippedPlugin& p) {
  std::vector<std::string> out;
  std::istringstream in(p.gives);
  for (std::string id; in >> id;) out.push_back(id);
  return out;
}

/// Whether a plugin is on at first: a shipped one as it says, an added one on.
bool on_at_first(const std::string& name) {
  const ShippedPlugin* s = shipped(name);
  return s == nullptr || s->on_at_first;
}

/// Whether a plugin is on: as chosen on this computer, else as it is at first.
bool chosen_on(const std::string& name) {
  if (plugins_all_on()) return true;
  const Json& c = choices();
  if (const auto it = c.find(name); it != c.end() && it->is_boolean()) return it->get<bool>();
  return on_at_first(name);
}

Json read_choices() {
  const fs::path file = plugins_file();
  if (file.empty() || plugins_all_on()) return Json::object();
  std::ifstream in(file);
  if (!in) return Json::object();
  Json j = Json::parse(in, nullptr, false);
  if (!j.is_object()) {
    log_warning("plugins", file.string() + " isn't a JSON object: every plugin is as it is at first");
    return Json::object();
  }
  return j;
}

/// Keeps a choice in plugins_file(): only what differs from how the plugin is at first.
void save_choice(const std::string& name, bool on) {
  if (plugins_all_on()) return;
  const fs::path file = plugins_file();
  if (file.empty()) return;
  Json j = read_choices();  // as on the disk now: another program may have changed it
  if (on == on_at_first(name)) {
    j.erase(name);
  } else {
    j[name] = on;
  }
  choices() = j;
  std::error_code ec;
  fs::create_directories(file.parent_path(), ec);
  const fs::path tmp = fs::path(file).concat(".tmp");
  {
    std::ofstream out(tmp, std::ios::trunc);
    out << j.dump(2) << '\n';
    if (!out) {
      log_warning("plugins", "couldn't write " + tmp.string() + ": the choice lasts until the program ends");
      return;
    }
  }
  fs::rename(tmp, file, ec);
  if (ec) log_warning("plugins", "couldn't write " + file.string() + ": " + ec.message());
}

/// A plugin's components while it's off (taken out of the registries), by plugin.
struct Parked {
  std::vector<SourceInfo> sources;
  std::vector<FrameSetStageInfo> frame_set_stages;
  std::vector<StageInfo> eye_stages;
  std::vector<CalibrationInfo> calibrations;
  std::vector<AnalysisInfo> analysis;
  std::vector<FileReaderInfo> file_readers;
  std::vector<PluginProfile> profiles;
};
std::map<std::string, Parked>& parked() {
  static std::map<std::string, Parked> map;
  return map;
}

void park(const std::string& name) {
  if (parked().count(name) != 0) return;
  parked()[name] = Parked{SourceRegistry::instance().take_out(name), FrameSetStageRegistry::instance().take_out(name),
                          StageRegistry::instance().take_out(name), CalibrationRegistry::instance().take_out(name),
                          AnalysisRegistry::instance().take_out(name), FileReaderRegistry::instance().take_out(name),
                          ProfileRegistry::instance().take_out(name)};
}

void unpark(const std::string& name) {
  const auto it = parked().find(name);
  if (it == parked().end()) return;
  Parked& p = it->second;
  SourceRegistry::instance().put_back(std::move(p.sources), name);
  FrameSetStageRegistry::instance().put_back(std::move(p.frame_set_stages), name);
  StageRegistry::instance().put_back(std::move(p.eye_stages), name);
  CalibrationRegistry::instance().put_back(std::move(p.calibrations), name);
  AnalysisRegistry::instance().put_back(std::move(p.analysis), name);
  FileReaderRegistry::instance().put_back(std::move(p.file_readers), name);
  ProfileRegistry::instance().put_back(std::move(p.profiles), name);
  parked().erase(it);
}

/// What the core knows of a plugin without its module: shipped or added, its title.
void describe(PluginModule& m) {
  const ShippedPlugin* s = shipped(m.name);
  m.shipped = s != nullptr;
  m.title = s != nullptr ? s->title : m.name;
  if (s != nullptr) m.description = s->description;
}

/// A module's plugin name, from its file: openiris-<name>.
std::string name_of_file(const fs::path& file) {
  std::string name = file.stem().string();
  if (name.rfind(kModulePrefix, 0) == 0) name = name.substr(std::strlen(kModulePrefix));
  return name;
}

PluginModule* module_named(const std::string& name) {
  for (auto& m : modules()) {
    if (m.name == name && m.status != "skipped") return &m;
  }
  return nullptr;
}

/// Why a module built as `info` can't run in this core; empty if it can. The API version is
/// checked first: only then is the rest of the structure known to be there.
std::string refusal(const OiPluginInfo* info) {
  if (info == nullptr) return "it gives no information about itself";
  if (info->api_version != OI_PLUGIN_API_VERSION) {
    return "built for plugin API " + std::to_string(info->api_version) + "; this OpenIris 2 has " +
           std::to_string(OI_PLUGIN_API_VERSION) + ": rebuild it with this version of OpenIris 2";
  }
  if (info->name == nullptr || *info->name == '\0') return "it has no name";
  if (info->core_abi == nullptr || std::strcmp(info->core_abi, OI_CORE_ABI) != 0) {
    std::string built = info->core_build != nullptr && *info->core_build != '\0' ? std::string(", ") + info->core_build : "";
    return std::string("built for another version of the core (core fingerprint ") +
           (info->core_abi != nullptr ? info->core_abi : "none") + built + "; this core " + OI_CORE_ABI + ", " +
           OI_CORE_BUILD + "): rebuild it with this version of OpenIris 2";
  }
  if (info->compiler == nullptr || std::strcmp(info->compiler, OI_COMPILER_ID) != 0) {
    return std::string("built with ") + (info->compiler != nullptr ? info->compiler : "an unknown compiler") +
           "; this core with " + OI_COMPILER_ID + ": build it with the same compiler";
  }
  return {};
}

bool already_there(const std::string& name, std::string& where) {
  for (const auto& m : modules()) {
    if (m.name == name && (m.status == "loaded" || m.status == "built in")) {
      where = m.file.empty() ? "built in" : m.file.string();
      return true;
    }
  }
  return false;
}

/// Runs a plugin's registration, stamping what it registers with its name.
void run_registration(PluginModule& m, OiPluginRegisterFn register_plugin) {
  // The core's own names: what a plugin registers is stamped and named with its name (PLUGINS-SPEC 25.2), so one named `oi`
  // or `core` would pass as the core.
  if (m.name == "oi" || m.name == "core") {
    m.status = "refused";
    m.reason = "\"" + m.name + "\" is the core's name: no plugin has it";
    return;
  }
  // A setting's address leaves the core's `oi` out, so a plugin is never named like a family (PLUGINS-SPEC 25.3).
  if (const std::string by = FamilyRegistry::instance().declared_by(m.name); !by.empty()) {
    m.status = "refused";
    m.reason = "it is named like the family \"" + m.name + "\" (declared by " + by + "): no plugin is named like a family";
    return;
  }
  PluginContext context{m.name, m.file, {}};
  current() = m.name;
  const int rc = register_plugin(&context);
  current() = "core";
  if (rc != 0) {
    m.status = context.refused ? "refused" : "failed";
    m.reason = context.error.empty() ? "its registration failed" : context.error;
    // The components it registered before it failed are taken out, their IDs free again, with the families it declared: a
    // refusal comes in the middle of a registration, and half a plugin's steps are not offered. What has a name stays as it
    // always did (a source or a file reader it registered, which may have replaced the core's of that name), and so do its
    // output definitions (the catalog takes none back). The registries still say who gave each (plugin_of), for the message
    // that names the plugins that didn't load.
    (void)FrameSetStageRegistry::instance().take_out(m.name);
    (void)StageRegistry::instance().take_out(m.name);
    (void)CalibrationRegistry::instance().take_out(m.name);
    (void)AnalysisRegistry::instance().take_out(m.name);
    FamilyRegistry::instance().forget(m.name);
  }
}

/// What a plugin registered, from the registries' stamps (or what was taken out, while it's off).
std::vector<std::string> provided_by(const std::string& plugin) {
  std::vector<std::string> out;
  if (const auto it = parked().find(plugin); it != parked().end()) {
    auto names = [&](const auto& list) {
      for (const auto& x : list) out.push_back(key_of(x));
    };
    names(it->second.sources);
    names(it->second.frame_set_stages);
    names(it->second.eye_stages);
    names(it->second.calibrations);
    names(it->second.analysis);
    names(it->second.file_readers);
    return out;
  }
  auto add = [&](const auto& registry, const auto& list) {
    for (const auto& x : list) {
      if (registry.plugin_of(key_of(x)) == plugin) out.push_back(key_of(x));
    }
  };
  add(SourceRegistry::instance(), SourceRegistry::instance().all());
  add(FrameSetStageRegistry::instance(), FrameSetStageRegistry::instance().all());
  add(StageRegistry::instance(), StageRegistry::instance().all());
  add(CalibrationRegistry::instance(), CalibrationRegistry::instance().all());
  add(AnalysisRegistry::instance(), AnalysisRegistry::instance().all());
  add(FileReaderRegistry::instance(), FileReaderRegistry::instance().all());
  return out;
}

std::string join(const std::vector<std::string>& v) {
  std::string s;
  for (const auto& x : v) s += (s.empty() ? "" : ", ") + x;
  return s;
}

void log_module(const PluginModule& m) {
  const std::string what = m.name + (m.version.empty() ? "" : " " + m.version);
  const std::string from = m.file.empty() ? "built in" : m.file.string();
  if (m.status == "loaded" || m.status == "built in") {
    const auto provides = provided_by(m.name);
    log_info("plugins", what + " (" + from + "): " + (provides.empty() ? "registered nothing" : join(provides)) +
                            (m.on ? "" : "; off, so none of it is offered"));
  } else if (m.status == "not loaded") {
    log_info("plugins", m.name + " (" + from + ") is off: not loaded");
  } else if (m.status == "skipped") {
    log_info("plugins", what + " (" + from + ") skipped: " + m.reason);
  } else {
    log_warning("plugins", what + " (" + from + ") not loaded: " + m.reason);
  }
}

#if defined(_WIN32)
std::string windows_error(DWORD code) {
  char* text = nullptr;
  FormatMessageA(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr,
                 code, 0, reinterpret_cast<LPSTR>(&text), 0, nullptr);
  std::string s = text != nullptr ? text : "error " + std::to_string(code);
  if (text != nullptr) LocalFree(text);
  while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == '.')) s.pop_back();
  return s;
}
#endif

PluginModule load_module_locked(const fs::path& file) {
  PluginModule m;
  m.file = file;
  m.name = name_of_file(file);

  // The module stays loaded even if refused: unloading code that already ran (its static
  // initializers) isn't worth the risk, and it costs only memory.
#if defined(_WIN32)
  // No message boxes from Windows while loading: a file that isn't a library, or one built for
  // another processor, otherwise opens a dialog and the program waits on it (forever where nobody
  // sees it). The module fails instead, with the reason, like any other.
  DWORD previous_mode = 0;
  SetThreadErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX, &previous_mode);
  // Its own folder is searched for the libraries it needs (ONNX Runtime next to it, for example).
  HMODULE handle = LoadLibraryExW(file.wstring().c_str(), nullptr,
                                  LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
  if (handle == nullptr && GetLastError() == ERROR_MOD_NOT_FOUND) {
    // A library it needs isn't there: also look on PATH, where vendor SDKs put theirs (the
    // Spinnaker installer adds its bin64 folder; packages can't ship its DLLs). Its own folder
    // still comes first.
    handle = LoadLibraryExW(file.wstring().c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
  }
  const DWORD load_error = GetLastError();
  SetThreadErrorMode(previous_mode, nullptr);
  if (handle == nullptr) {
    m.status = "failed";
    m.reason = "Windows couldn't load it: " + windows_error(load_error);
    return m;
  }
  auto info_fn = reinterpret_cast<OiPluginInfoFn>(reinterpret_cast<void*>(GetProcAddress(handle, "oi_plugin_info")));
  auto register_fn =
      reinterpret_cast<OiPluginRegisterFn>(reinterpret_cast<void*>(GetProcAddress(handle, "oi_plugin_register")));
#else
  void* handle = dlopen(file.c_str(), RTLD_NOW | RTLD_LOCAL);
  if (handle == nullptr) {
    const char* e = dlerror();
    m.status = "failed";
    m.reason = std::string("the system couldn't load it: ") + (e != nullptr ? e : "unknown error");
    return m;
  }
  auto info_fn = reinterpret_cast<OiPluginInfoFn>(dlsym(handle, "oi_plugin_info"));
  auto register_fn = reinterpret_cast<OiPluginRegisterFn>(dlsym(handle, "oi_plugin_register"));
#endif
  if (info_fn == nullptr || register_fn == nullptr) {
    m.status = "failed";
    m.reason = "not an OpenIris 2 plugin (it has no oi_plugin_info and oi_plugin_register)";
    return m;
  }
  const OiPluginInfo* info = info_fn();
  if (std::string why = refusal(info); !why.empty()) {
    m.status = "refused";
    m.reason = std::move(why);
    if (info != nullptr && info->api_version == OI_PLUGIN_API_VERSION && info->name != nullptr && *info->name) {
      m.name = info->name;
      m.version = info->version != nullptr ? info->version : "";
      m.core_build = info->core_build != nullptr ? info->core_build : "";
    }
    return m;
  }
  m.name = info->name;
  m.version = info->version != nullptr ? info->version : "";
  m.description = info->description != nullptr ? info->description : "";
  m.core_build = info->core_build != nullptr ? info->core_build : "";
  if (std::string where; already_there(m.name, where)) {
    m.status = "skipped";
    m.reason = "the plugin " + m.name + " is already loaded (" + where + ")";
    return m;
  }
  m.status = "loaded";
  run_registration(m, register_fn);
  return m;
}

/// The modules in a folder, by name, so the order doesn't depend on the file system.
std::vector<fs::path> modules_in(const fs::path& folder) {
  std::vector<fs::path> out;
  std::error_code ec;
  if (!fs::is_directory(folder, ec)) return out;
  for (const auto& entry : fs::directory_iterator(folder, ec)) {
    const fs::path& p = entry.path();
    if (p.filename().string().rfind(kModulePrefix, 0) == 0 && p.extension() == kModuleExtension &&
        entry.is_regular_file(ec)) {
      out.push_back(p);
    }
  }
  std::sort(out.begin(), out.end());
  return out;
}

}  // namespace

std::string registering_plugin() {
  std::lock_guard lock(loader_mutex());
  return current();
}

bool plugin_known(const std::string& name) {
  if (shipped(name) != nullptr) return true;
  std::lock_guard lock(loader_mutex());
  if (current() == name && name != "core") return true;
  return std::any_of(modules().begin(), modules().end(), [&](const PluginModule& m) { return m.name == name; });
}

bool plugins_built_in() {
#if defined(OPENIRIS_BUILTIN_PLUGINS)
  return true;
#else
  return false;
#endif
}

fs::path plugins_file() {
  const fs::path folder = preferences_folder();
  return folder.empty() ? fs::path() : folder / "plugins.json";
}

namespace {
std::atomic<bool> g_all_on{false};
}  // namespace

bool plugins_all_on() {
  if (g_all_on.load()) return true;
  const char* v = std::getenv("OPENIRIS_PLUGINS_ALL_ON");
  return v != nullptr && *v != '\0' && std::string(v) != "0";
}

void set_plugins_all_on() { g_all_on = true; }

void load_plugins() {
  static std::once_flag once;
  std::call_once(once, [] {
    std::lock_guard lock(loader_mutex());
    choices() = read_choices();
    if (plugins_all_on()) log_info("plugins", "every plugin is on ($OPENIRIS_PLUGINS_ALL_ON)");
    // The core's own, first. (A plugin may replace a source of the core's, by registering the same name; a component's ID
    // starts with what registers it, so no plugin has one of the core's.)
    register_builtin_sources();
    register_builtin_stages();
    register_builtin_calibrations();

    int count = 0;
    const BuiltinPlugin* builtin = builtin_plugins(count);
    for (int i = 0; i < count; ++i) {
      const OiPluginInfo* info = builtin[i].info();
      PluginModule m;
      m.name = info->name;
      m.version = info->version;
      m.description = info->description;
      m.core_build = info->core_build;
      m.status = "built in";
      describe(m);
      m.on = chosen_on(m.name);
      run_registration(m, builtin[i].register_plugin);
      // Built in, it's always registered: off only takes its components out of the lists.
      if (!m.on) park(m.name);
      modules().push_back(m);
      log_module(m);
    }
    if (plugins_built_in()) {
      // A static core can't be shared with a module: a module would bring its own copy.
      log_info("plugins", "plugins are built in: no modules are loaded");
      return;
    }

    folders_searched() = plugin_folders();
    std::string where;
    for (const auto& f : folders_searched()) where += (where.empty() ? "" : ", ") + f.string();
    log_info("plugins", "looking for plugins in " + where);
    for (const auto& folder : folders_searched()) {
      for (const auto& file : modules_in(folder)) {
        // An off plugin's module isn't opened (PLUGINS-SPEC 21.3): no SDK loaded, nothing registered.
        if (const std::string name = name_of_file(file); !chosen_on(name)) {
          if (module_named(name) != nullptr) continue;  // a copy of one already found
          PluginModule m;
          m.name = name;
          m.file = file;
          m.status = "not loaded";
          m.on = false;
          describe(m);
          modules().push_back(m);
          log_module(m);
          continue;
        }
        PluginModule m = load_module_locked(file);
        describe(m);
        modules().push_back(m);
        log_module(m);
      }
    }
  });
}

PluginModule load_plugin_module(const fs::path& file) {
  load_plugins();
  std::lock_guard lock(loader_mutex());
  PluginModule m = load_module_locked(file);
  describe(m);
  modules().push_back(m);
  log_module(m);
  return m;
}

PluginModule set_plugin_on(const std::string& name, bool on) {
  load_plugins();
  std::lock_guard lock(loader_mutex());
  if (name == "core") throw std::invalid_argument("the core can't be turned off");
  PluginModule* m = module_named(name);
  if (m == nullptr) throw std::invalid_argument("no plugin named \"" + name + "\"");
  if (on && m->status == "not loaded") {
    PluginModule loaded = load_module_locked(m->file);
    describe(loaded);
    *m = std::move(loaded);
    log_module(*m);
  } else if (on) {
    unpark(name);
  } else if (m->status == "loaded" || m->status == "built in") {
    park(name);
  }
  m->on = on;
  save_choice(name, on);
  log_info("plugins", m->title + (on ? " turned on" : " turned off"));
  return *m;
}

bool plugin_on(const std::string& name) {
  std::lock_guard lock(loader_mutex());
  const PluginModule* m = module_named(name);
  return m == nullptr || m->on;
}

std::string plugin_giving(const std::string& id) {
  for (const std::string& p : {SourceRegistry::instance().plugin_of(id), FrameSetStageRegistry::instance().plugin_of(id),
                               StageRegistry::instance().plugin_of(id), CalibrationRegistry::instance().plugin_of(id),
                               AnalysisRegistry::instance().plugin_of(id), FileReaderRegistry::instance().plugin_of(id)}) {
    if (!p.empty()) return p;
  }
  int count = 0;
  const ShippedPlugin* list = shipped_plugins(count);
  for (int i = 0; i < count; ++i) {
    for (const auto& g : gives_of(list[i])) {
      if (g == id) return list[i].name;
    }
  }
  return {};
}

std::string plugin_title(const std::string& name) {
  {
    std::lock_guard lock(loader_mutex());
    if (const PluginModule* m = module_named(name); m != nullptr && !m->title.empty()) return m->title;
  }
  const ShippedPlugin* s = shipped(name);
  return s != nullptr ? s->title : name;
}

std::vector<PluginModule> plugin_modules() {
  std::lock_guard lock(loader_mutex());
  return modules();
}

nlohmann::json plugin_modules_json() {
  std::lock_guard lock(loader_mutex());
  nlohmann::json out = nlohmann::json::array();
  for (const auto& m : modules()) {
    nlohmann::json j = {{"name", m.name},
                        {"title", m.title.empty() ? m.name : m.title},
                        {"version", m.version},
                        {"description", m.description},
                        {"file", m.file.string()},
                        {"status", m.status},
                        {"reason", m.reason},
                        {"core_build", m.core_build},
                        {"on", m.on},
                        {"shipped", m.shipped}};
    std::vector<std::string> provides;
    if (m.status == "loaded" || m.status == "built in") {
      provides = provided_by(m.name);
    } else if (const ShippedPlugin* s = shipped(m.name)) {
      provides = gives_of(*s);
    }
    j["components"] = provides;
    out.push_back(std::move(j));
  }
  return out;
}

std::string plugins_not_loaded_note(const std::string& id) {
  if (!id.empty()) {
    if (const std::string p = plugin_giving(id); !p.empty() && p != "core" && !plugin_on(p)) {
      return " (it comes from " + plugin_title(p) + ", which is off: turn it on in Settings, Plugins)";
    }
  }
  std::lock_guard lock(loader_mutex());
  std::vector<std::string> failed;
  bool any = false;
  for (const auto& m : modules()) {
    any = true;
    if (m.on && (m.status == "refused" || m.status == "failed")) failed.push_back(m.name + ", " + m.reason);
  }
  if (!failed.empty()) {
    std::string s;
    for (const auto& f : failed) s += (s.empty() ? "" : "; ") + f;
    return " (plugins that didn't load: " + s + ")";
  }
  if (!any && !plugins_built_in()) {
    std::string where;
    for (const auto& f : folders_searched()) where += (where.empty() ? "" : ", ") + f.string();
    return " (no plugins found" + (where.empty() ? std::string() : " in " + where) + ")";
  }
  return {};
}

}  // namespace oi
