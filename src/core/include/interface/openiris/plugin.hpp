// Plugins as modules (PLUGINS-SPEC 17): what a plugin writes to register its components, and the entry
// points the build makes from it. In one source file of the plugin:
//
//   #include "openiris/plugin.hpp"
//
//   OI_PLUGIN(webcam, OI_PLUGIN_VERSION, OI_PLUGIN_DESCRIPTION) {
//     FrameSetStageRegistry::instance().add({"eyes", "saccadejs", …});   // the family and the method: webcam.eyes.saccadejs
//   }
//
// A component registers with its family and its method, and the core composes its ID with the plugin's name first
// (PLUGINS-SPEC 25.2, families.hpp). A family the plugin adds is declared first, in the body: declare_family. The
// plugin's own outputs (its outputs/ folder) are checked before the body for what does not need its families (one that
// clashes with a definition already registered refuses the module before it registers anything), and registered after
// it, when the families they are in are declared; one a component of the body gives or reads is registered when that
// component is.
//
// Built as a module (the default), that's the module's two exported C functions,
// oi_plugin_info() and oi_plugin_register(); built in (OPENIRIS_BUILTIN_PLUGINS, which defines
// OI_PLUGIN_BUILTIN), the same code becomes oi_plugin_info_webcam() and
// oi_plugin_register_webcam(), listed in the core's built-in plugins. Either way the core runs
// the body once, before the first profile is applied (load_plugins(), plugin_loader.hpp); what it
// registers is stamped with the plugin's name. Throwing from the body, or setting plugin.error,
// says it failed.
#pragma once

#include <cstdint>
#include <exception>
#include <filesystem>
#include <string>
#include <vector>
#include <version>  // the standard library's macros, for OI_COMPILER_ID

#include "openiris/build_id.h"  // generated at build time: OI_CORE_BUILD
#include "openiris/core_abi.h"  // generated at build time: OI_CORE_ABI
#include "openiris/families.hpp"      // Family: a module's own families (PLUGINS-SPEC 25.1)
#include "openiris/output_types.hpp"  // OutputDef: a module's own outputs (PLUGINS-SPEC 18.10)

/// The version of the entry points and of OiPluginInfo: raised whenever either changes, so a core
/// never reads a module's info in a layout it doesn't know (PLUGINS-SPEC 17.4).
#define OI_PLUGIN_API_VERSION 2

#if defined(_WIN32)
#define OI_PLUGIN_EXPORT __declspec(dllexport)
#else
#define OI_PLUGIN_EXPORT __attribute__((visibility("default")))
#endif

#define OI_STRINGIFY2_(x) #x
#define OI_STRINGIFY_(x) OI_STRINGIFY2_(x)

// The compiler and standard library, which must be the core's (C++ has no stable binary interface
// between compilers or standard libraries). Major versions only: within one, compilers keep it.
// Apple's compilers have no version here at all: Xcode's clang changes its major every release and
// its libc++ keeps its ABI (OI_STDLIB_NAME_ says which), so a plugin built with any Xcode loads
// (PLUGINS-SPEC 17.4). Not tested across Xcode versions.
#if defined(__clang__) && defined(__apple_build_version__)
#define OI_COMPILER_NAME_ "AppleClang"
#elif defined(__clang__)
#define OI_COMPILER_NAME_ "Clang " OI_STRINGIFY_(__clang_major__)
#elif defined(__GNUC__)
#define OI_COMPILER_NAME_ "GCC " OI_STRINGIFY_(__GNUC__)
#elif defined(_MSC_VER) && _MSC_VER >= 1900 && _MSC_VER < 2000
#define OI_COMPILER_NAME_ "MSVC 19"  // Visual Studio 2015 to 2022 share one binary interface
#elif defined(_MSC_VER)
#define OI_COMPILER_NAME_ "MSVC " OI_STRINGIFY_(_MSC_VER)
#else
#define OI_COMPILER_NAME_ "unknown compiler"
#endif
#if defined(_LIBCPP_VERSION)
#define OI_STDLIB_NAME_ ", libc++ ABI " OI_STRINGIFY_(_LIBCPP_ABI_VERSION)
#elif defined(__GLIBCXX__) && defined(_GLIBCXX_DEBUG)
#define OI_STDLIB_NAME_ ", libstdc++ (debug mode)"
#elif defined(__GLIBCXX__)
#define OI_STDLIB_NAME_ ", libstdc++"
#elif defined(_MSVC_STL_VERSION) && defined(_DEBUG)
#define OI_STDLIB_NAME_ ", MSVC STL, debug runtime"
#elif defined(_MSVC_STL_VERSION)
#define OI_STDLIB_NAME_ ", MSVC STL"
#else
#define OI_STDLIB_NAME_ ""
#endif
/// "AppleClang, libc++ ABI 1" or "GCC 13, libstdc++": compared as text with the core's.
#define OI_COMPILER_ID OI_COMPILER_NAME_ OI_STDLIB_NAME_

// A test may build a module for another core on purpose (tests/plugins).
#if !defined(OI_PLUGIN_CORE_ABI)
#define OI_PLUGIN_CORE_ABI OI_CORE_ABI
#endif
#if !defined(OI_PLUGIN_BUILT_FOR_API)
#define OI_PLUGIN_BUILT_FOR_API OI_PLUGIN_API_VERSION
#endif

extern "C" {

/// What a module says about itself, in plain C, read before any of its C++ runs.
struct OiPluginInfo {
  std::uint32_t api_version;  ///< OI_PLUGIN_API_VERSION it was built with. Always first.
  const char* name;           ///< "saccadejs": unique; what profiles' error messages name.
  const char* version;        ///< The plugin's own version.
  const char* description;    ///< One line, for people.
  const char* core_abi;       ///< OI_CORE_ABI of the core headers it was built with.
  const char* compiler;       ///< OI_COMPILER_ID it was built with.
  const char* core_build;     ///< The core's build it was built with ("0.1.0+b427aaf").
};

}  // extern "C"

namespace oi {

/// What the core gives a plugin's registration.
struct PluginContext {
  std::string name;            ///< The plugin's name, as in its OiPluginInfo.
  std::filesystem::path file;  ///< The module's file; empty when built in.
  std::string error;           ///< Set by the plugin to say why it failed (or throw).
  /// Set when a name it gives is refused (NameRefused: a family declared as another record, a component's ID or settings,
  /// an output defined another way than one already there or whose ID is not an output's): the loader then says it was
  /// refused, not that it failed.
  bool refused = false;
};

/// A module's own output definitions (PLUGINS-SPEC 18.10), when the build gives the module some
/// (OI_PLUGIN_OUTPUTS_FN, set by oi_add_plugin). OI_PLUGIN checks them before the plugin's body
/// and registers them after it, all or none: the body declares the families they are in
/// (PLUGINS-SPEC 25.7). Each throws OutputClash, marking the module refused: the check for a
/// definition that differs from one already registered, that is in oi/, or whose ID has not an
/// output's form (the body then never runs: nothing was registered); the registration also for one
/// whose family nobody declared.
void check_plugin_outputs(const std::vector<OutputDef>& defs, PluginContext& plugin);
void register_plugin_outputs(std::vector<OutputDef> defs, PluginContext& plugin);

/// Registers a module's own profiles (PLUGINS-SPEC 22.4, profiles.hpp): `json` is the JSON array
/// its build made from its `profiles/` folder. OI_PLUGIN does it after the plugin's body, when the
/// build gives the module profiles (OI_PLUGIN_PROFILES_FN, set by openiris2_add_plugin). One that
/// isn't a valid profile fails the plugin; one whose name is taken (by the core's, or an earlier
/// plugin's) is left out, with a line in the log naming both.
void register_plugin_profiles(const char* json, PluginContext& plugin);

/// Declares a family the plugin adds (PLUGINS-SPEC 25.1), in its body, before the components of that family: its name, what
/// it does in words, and the settings its members share. A name declared before is the same record, or the module is
/// refused, the reason naming both (FamilyRegistry::declare).
void declare_family(Family family, PluginContext& plugin);

/// Runs a plugin's body, turning an exception into an error (nothing may cross the C entry point).
inline int run_plugin_body(PluginContext& context, void (*body)(PluginContext&)) noexcept {
  try {
    body(context);
  } catch (const NameRefused& e) {
    context.refused = true;
    context.error = e.what();
  } catch (const std::exception& e) {
    context.error = e.what();
  } catch (...) {
    context.error = "unknown exception";
  }
  return context.error.empty() ? 0 : 1;
}

}  // namespace oi

using OiPluginInfoFn = const OiPluginInfo* (*)();
using OiPluginRegisterFn = int (*)(oi::PluginContext*);

namespace oi {
/// A plugin built into the core (OPENIRIS_BUILTIN_PLUGINS): the build lists them all
/// (builtin_plugins.cpp, generated by plugins/CMakeLists.txt).
struct BuiltinPlugin {
  OiPluginInfoFn info;
  OiPluginRegisterFn register_plugin;
};
/// The built-in plugins, `count` of them (none when plugins are modules).
const BuiltinPlugin* builtin_plugins(int& count);

/// A plugin shipped with OpenIris 2 (PLUGINS-SPEC 21.1): built from plugins/ with this core, as its
/// oi_add_plugin describes it. The core knows these without opening their modules, so one that's
/// off is still listed, with what it gives.
struct ShippedPlugin {
  const char* name;
  const char* title;        ///< For people: "Realistic synthetic eyes".
  const char* description;  ///< One line.
  bool on_at_first;         ///< On until someone turns it off (PLUGINS-SPEC 21.3).
  const char* gives;        ///< What it registers, separated by spaces: "webcam.face.mediapipe webcam.eyes.mediapipe".
};
/// The shipped plugins, `count` of them (generated by plugins/CMakeLists.txt).
const ShippedPlugin* shipped_plugins(int& count);
}  // namespace oi

#if defined(OI_PLUGIN_BUILTIN)
#define OI_PLUGIN_FN_(what, NAME) oi_plugin_##what##_##NAME
#define OI_PLUGIN_API_
#else
#define OI_PLUGIN_FN_(what, NAME) oi_plugin_##what
#define OI_PLUGIN_API_ OI_PLUGIN_EXPORT
#endif

// A module's own outputs: oi_add_plugin names the function its definitions' generated code has.
#if defined(OI_PLUGIN_OUTPUTS_FN)
std::vector<::oi::OutputDef> OI_PLUGIN_OUTPUTS_FN();
#define OI_PLUGIN_OUTPUTS_CHECK_(plugin) ::oi::check_plugin_outputs(OI_PLUGIN_OUTPUTS_FN(), plugin)
#define OI_PLUGIN_OUTPUTS_(plugin) ::oi::register_plugin_outputs(OI_PLUGIN_OUTPUTS_FN(), plugin)
#else
#define OI_PLUGIN_OUTPUTS_CHECK_(plugin) ((void)(plugin))
#define OI_PLUGIN_OUTPUTS_(plugin) ((void)(plugin))
#endif
// And its own profiles (PLUGINS-SPEC 22.4): the function its build made from its profiles/ folder.
#if defined(OI_PLUGIN_PROFILES_FN)
const char* OI_PLUGIN_PROFILES_FN();
#define OI_PLUGIN_PROFILES_(plugin) ::oi::register_plugin_profiles(OI_PLUGIN_PROFILES_FN(), plugin)
#else
#define OI_PLUGIN_PROFILES_(plugin) ((void)(plugin))
#endif

/// Declares a plugin and opens its registration function, whose parameter is `plugin`
/// (oi::PluginContext&). NAME is an identifier ("saccadejs"); VERSION and DESCRIPTION are text.
/// The module's own output definitions are checked before the body and registered after it
/// (PLUGINS-SPEC 18.10), its own profiles last (PLUGINS-SPEC 22.4).
#define OI_PLUGIN(NAME, VERSION, DESCRIPTION) OI_PLUGIN_(NAME, VERSION, DESCRIPTION)  // expands NAME first
#define OI_PLUGIN_(NAME, VERSION, DESCRIPTION)                                                                    \
  static void oi_plugin_body_(::oi::PluginContext& plugin);                                                    \
  static void oi_plugin_run_(::oi::PluginContext& plugin) {                                                    \
    OI_PLUGIN_OUTPUTS_CHECK_(plugin);                                                                          \
    oi_plugin_body_(plugin);                                                                                   \
    if (plugin.error.empty()) OI_PLUGIN_OUTPUTS_(plugin);                                                      \
    if (plugin.error.empty()) OI_PLUGIN_PROFILES_(plugin);                                                     \
  }                                                                                                            \
  extern "C" OI_PLUGIN_API_ const ::OiPluginInfo* OI_PLUGIN_FN_(info, NAME)() {                                \
    static const ::OiPluginInfo info = {OI_PLUGIN_BUILT_FOR_API, #NAME,           VERSION,       DESCRIPTION,    \
                                        OI_PLUGIN_CORE_ABI,      OI_COMPILER_ID, OI_CORE_BUILD};                \
    return &info;                                                                                              \
  }                                                                                                            \
  extern "C" OI_PLUGIN_API_ int OI_PLUGIN_FN_(register, NAME)(::oi::PluginContext * context) {                 \
    return ::oi::run_plugin_body(*context, &oi_plugin_run_);                                                   \
  }                                                                                                            \
  static void oi_plugin_body_([[maybe_unused]] ::oi::PluginContext& plugin)
