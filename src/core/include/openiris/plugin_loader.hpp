// Loading plugins (PLUGINS-SPEC 17): the core's own plugins, the ones built in, then the modules
// found in the plugins folders (app_folders.hpp), each checked against this core before any of its
// code runs. Once per process: what's loaded stays loaded until the program ends.
#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include <nlohmann/json_fwd.hpp>

namespace oi {

/// One plugin as the loader found it.
struct PluginModule {
  std::string name;            ///< "saccadejs" (from its information; the file's name if unreadable)
  std::string version;         ///< The plugin's own version.
  std::string description;
  std::filesystem::path file;  ///< The module; empty when built in.
  /// "loaded", "built in", "refused" (built for another core or compiler), "failed" (the system
  /// couldn't load it, or its registration failed), "skipped" (a plugin of that name came first).
  std::string status;
  std::string reason;      ///< Why it isn't loaded.
  std::string core_build;  ///< The core's build it was built with.
};

/// Registers the core's own stages, calibrations and analysis plugins, then the built-in plugins,
/// then loads the modules in plugin_folders(), logging what it finds. Once per process (later calls
/// return at once); thread-safe. Called by every Tracker; call it before using the registries
/// without one.
void load_plugins();

/// Loads one module (tests, or a tool that names one), with the same checks. A plugin of the same
/// name already loaded makes it "skipped".
PluginModule load_plugin_module(const std::filesystem::path& file);

/// What load_plugins() and load_plugin_module() found, in order.
[[nodiscard]] std::vector<PluginModule> plugin_modules();

/// The same as JSON, for plugins.describe and engine.describe: for each, its name, version,
/// description, file, status, reason, the core build it was built with, and what it registered
/// (`provides`: stage, source, calibration and analysis names).
[[nodiscard]] nlohmann::json plugin_modules_json();

/// For an error about something no plugin provides: " (didn't load: saccadejs, built for another
/// version of the core)", or " (no plugins found in …)", or empty if every plugin found loaded.
[[nodiscard]] std::string plugins_not_loaded_note();

/// The plugin whose registration is running ("core" outside any): what registries stamp on what
/// they're given.
[[nodiscard]] std::string registering_plugin();

/// True if the plugins are built into the core (OPENIRIS_BUILTIN_PLUGINS): it then loads no modules.
[[nodiscard]] bool plugins_built_in();

}  // namespace oi
