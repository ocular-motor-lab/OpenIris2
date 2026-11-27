// The spinnaker plugin (PLUGINS-SPEC 17): Teledyne cameras through Teledyne's Spinnaker SDK,
// as the source "spinnaker" (the command source.spinnaker; spinnaker.list lists the cameras).
#include <stdexcept>

#include <nlohmann/json.hpp>

#if defined(OI_SPINNAKER_DLL)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

#include "openiris/plugin.hpp"
#include "openiris/source.hpp"
#include "spinnaker.hpp"
#include "spinnaker_plan.hpp"

OI_PLUGIN(spinnaker, OI_CORE_VERSION, OI_PLUGIN_DESCRIPTION) {
  using nlohmann::json;
#if defined(OI_SPINNAKER_DLL)
  // On Windows the SDK's DLL is delay-loaded (CMakeLists.txt): see that it's there, without
  // running it, so a computer without the SDK gets the plugin not loaded, with the reason,
  // rather than a crash when a camera is first listed.
  if (HMODULE dll = LoadLibraryExW(OI_SPINNAKER_DLL, nullptr, LOAD_LIBRARY_AS_DATAFILE)) {
    FreeLibrary(dll);
  } else {
    throw std::runtime_error("the Spinnaker SDK isn't installed (no Spinnaker_v140.dll on PATH): install it from Teledyne");
  }
#endif
  oi::SourceRegistry::instance().add(
      {"spinnaker",
       "Use Teledyne cameras (Spinnaker SDK): one, or several wired so one triggers all the others. Their settings "
       "are source.spinnaker.*; the cameras open when tracking starts.",
       [](const json&, int cameras) { return oi::make_spinnaker_source(cameras); },
       [] {
         json devices = json::array();
         for (const auto& c : oi::list_spinnaker_cameras()) {
           devices.push_back({{"title", c.model}, {"detail", "serial " + c.serial}, {"serial", c.serial}, {"model", c.model}});
         }
         return json{{"available", oi::spinnaker_available()}, {"devices", devices}};
       },
       "Teledyne cameras",
       "Spinnaker: one camera, or several triggered together",
       {},
       1,
       oi::spinnaker::kMaxSpinCameras,
       [](const json&) { return oi::spinnaker::templates(); }});
}
