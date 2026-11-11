#include "openiris/plugin_loader.hpp"

#include <algorithm>
#include <cstring>
#include <mutex>
#include <set>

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
#include "openiris/log.hpp"
#include "openiris/pipeline.hpp"
#include "openiris/plugin.hpp"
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
  PluginContext context{m.name, m.file, {}};
  current() = m.name;
  const int rc = register_plugin(&context);
  current() = "core";
  if (rc != 0) {
    m.status = context.refused ? "refused" : "failed";
    m.reason = context.error.empty() ? "its registration failed" : context.error;
  }
}

/// What a plugin registered, from the registries' stamps.
std::vector<std::string> provided_by(const std::string& plugin) {
  std::vector<std::string> out;
  auto add = [&](const auto& registry, const auto& list) {
    for (const auto& x : list) {
      if (registry.plugin_of(x.name) == plugin) out.push_back(x.name);
    }
  };
  add(SourceRegistry::instance(), SourceRegistry::instance().sources());
  add(FrameSetStageRegistry::instance(), FrameSetStageRegistry::instance().stages());
  add(StageRegistry::instance(), StageRegistry::instance().stages());
  add(CalibrationRegistry::instance(), CalibrationRegistry::instance().plugins());
  add(AnalysisRegistry::instance(), AnalysisRegistry::instance().plugins());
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
    log_info("plugins", what + " (" + from + "): " + (provides.empty() ? "registered nothing" : join(provides)));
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
  m.name = file.stem().string();
  if (m.name.rfind(kModulePrefix, 0) == 0) m.name = m.name.substr(std::strlen(kModulePrefix));

  // The module stays loaded even if refused: unloading code that already ran (its static
  // initializers) isn't worth the risk, and it costs only memory.
#if defined(_WIN32)
  // Its own folder is searched for the libraries it needs (ONNX Runtime next to it, for example).
  HMODULE handle = LoadLibraryExW(file.wstring().c_str(), nullptr,
                                  LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
  if (handle == nullptr && GetLastError() == ERROR_MOD_NOT_FOUND) {
    // A library it needs isn't there: also look on PATH, where vendor SDKs put theirs (the
    // Spinnaker installer adds its bin64 folder; packages can't ship its DLLs). Its own folder
    // still comes first.
    handle = LoadLibraryExW(file.wstring().c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
  }
  if (handle == nullptr) {
    m.status = "failed";
    m.reason = "Windows couldn't load it: " + windows_error(GetLastError());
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

bool plugins_built_in() {
#if defined(OPENIRIS_BUILTIN_PLUGINS)
  return true;
#else
  return false;
#endif
}

void load_plugins() {
  static std::once_flag once;
  std::call_once(once, [] {
    std::lock_guard lock(loader_mutex());
    // The core's own, first: a plugin may replace one of them, by registering the same name.
    register_builtin_stages();
    register_builtin_calibrations();
    register_builtin_analysis();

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
      run_registration(m, builtin[i].register_plugin);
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
        PluginModule m = load_module_locked(file);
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
  modules().push_back(m);
  log_module(m);
  return m;
}

std::vector<PluginModule> plugin_modules() {
  std::lock_guard lock(loader_mutex());
  return modules();
}

nlohmann::json plugin_modules_json() {
  std::lock_guard lock(loader_mutex());
  nlohmann::json out = nlohmann::json::array();
  for (const auto& m : modules()) {
    nlohmann::json j = {{"name", m.name},       {"version", m.version},       {"description", m.description},
                        {"file", m.file.string()}, {"status", m.status},     {"reason", m.reason},
                        {"core_build", m.core_build}};
    j["provides"] = (m.status == "loaded" || m.status == "built in") ? provided_by(m.name) : std::vector<std::string>{};
    out.push_back(std::move(j));
  }
  return out;
}

std::string plugins_not_loaded_note() {
  std::lock_guard lock(loader_mutex());
  std::vector<std::string> failed;
  bool any = false;
  for (const auto& m : modules()) {
    any = true;
    if (m.status == "refused" || m.status == "failed") failed.push_back(m.name + ", " + m.reason);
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
