// Loading plugins (PLUGINS-SPEC 17): the core's own plugins, the ones built in, then the modules
// found in the plugins folders (app_folders.hpp), each checked against this core before any of its
// code runs. Once per process: what's loaded stays loaded until the program ends.
//
// Turning plugins on and off (PLUGINS-SPEC 21): which are on is per computer, in plugins_file(). An
// off plugin's module isn't opened when the program starts; turning one off while running takes its
// components out of every registry (registry.hpp), turning it on loads it or puts them back.
#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include <nlohmann/json_fwd.hpp>

namespace oi {

/// One plugin as the loader found it.
struct PluginModule {
  std::string name;            ///< "saccadejs" (from its information; the file's name if not opened)
  std::string title;           ///< For people: "SaccadeJS"; the name when it gives none.
  std::string version;         ///< The plugin's own version.
  std::string description;
  std::filesystem::path file;  ///< The module; empty when built in.
  /// "loaded", "built in", "not loaded" (it was off when the program started: its module wasn't
  /// opened), "refused" (built for another core or compiler), "failed" (the system couldn't load
  /// it, or its registration failed), "skipped" (a plugin of that name came first).
  std::string status;
  std::string reason;      ///< Why it isn't loaded.
  std::string core_build;  ///< The core's build it was built with.
  /// Shipped with OpenIris 2: built from plugins/ with this core. Otherwise added (PLUGINS-SPEC 21.1).
  bool shipped = false;
  bool on = true;  ///< On on this computer: its components are in the registries (when it loaded).
};

/// Registers the core's own stages and calibrations, then the built-in plugins,
/// then loads the modules in plugin_folders(), logging what it finds. Once per process (later calls
/// return at once); thread-safe. Called by every Tracker; call it before using the registries
/// without one.
void load_plugins();

/// Loads one module (tests, or a tool that names one), with the same checks. A plugin of the same
/// name already loaded makes it "skipped".
PluginModule load_plugin_module(const std::filesystem::path& file);

/// What load_plugins() and load_plugin_module() found, in order.
[[nodiscard]] std::vector<PluginModule> plugin_modules();

/// The same as JSON, for plugins.list and engine.describe: for each, its name, title, version,
/// description, file, status, reason, the core build it was built with, whether it's `on` and
/// `shipped`, and what it gives (`provides`: stage, source, calibration and analysis names; for one
/// not loaded, what it says it gives).
[[nodiscard]] nlohmann::json plugin_modules_json();

/// Where the choices of which plugins are on are kept: plugins.json in preferences_folder(), holding
/// only what someone chose ({"sam": true, "varjo": false}); a plugin not in it is as it is at
/// first: a shipped one as it says (ShippedPlugin::on_at_first), an added one on. Empty if the
/// system gives no home folder.
[[nodiscard]] std::filesystem::path plugins_file();

/// True after set_plugins_all_on(), or when $OPENIRIS_PLUGINS_ALL_ON is set (and not "0"): every
/// plugin is on and plugins_file() is neither read nor written, so the tests and the tools never
/// depend on what someone turned off (PLUGINS-SPEC 21.8).
[[nodiscard]] bool plugins_all_on();
/// Every plugin on, for the tests and the tools (not the app or openiris2-serve, which follow this
/// computer's choices). Before load_plugins().
void set_plugins_all_on();

/// Turns a plugin on or off on this computer, at once (PLUGINS-SPEC 21.3). On: its module is
/// loaded if it wasn't, or its components put back. Off: its components are taken out of every registry,
/// and its module isn't opened at the next start (it stays in memory until then). Saved in
/// plugins_file(). Whether it may change now (not while tracking, not one the profile uses) is the
/// caller's to check. Returns the plugin as it is then. Throws std::invalid_argument for the core
/// or a name not found.
PluginModule set_plugin_on(const std::string& name, bool on);

/// Whether a plugin is on; true for "core" and for a name not found.
[[nodiscard]] bool plugin_on(const std::string& name);

/// The plugin that gives `id` (a source's name, or the ID of a stage, a calibration or an analysis), on or
/// off: from the registries' stamps, else from what the shipped plugins say they give. Empty if none does.
[[nodiscard]] std::string plugin_giving(const std::string& id);

/// A plugin's title, for messages ("Varjo headsets"); the name if it gives none.
[[nodiscard]] std::string plugin_title(const std::string& name);

/// For an error about `id`, which no plugin on provides: " (it comes from Varjo headsets, which is off: turn
/// it on in Settings, Plugins)", or " (plugins that didn't load: saccadejs, built for another
/// version of the core)", or " (no plugins found in …)", or empty if every plugin on loaded.
[[nodiscard]] std::string plugins_not_loaded_note(const std::string& id = {});

/// The plugin whose registration is running ("core" outside any): what registries stamp on what
/// they're given.
[[nodiscard]] std::string registering_plugin();

/// True if `name` is a plugin's: one shipped with OpenIris 2 (on or off), a module found, or the one registering now. No
/// family has such a name (families.hpp).
[[nodiscard]] bool plugin_known(const std::string& name);

/// True if the plugins are built into the core (OPENIRIS_BUILTIN_PLUGINS): it then loads no modules.
[[nodiscard]] bool plugins_built_in();

}  // namespace oi
