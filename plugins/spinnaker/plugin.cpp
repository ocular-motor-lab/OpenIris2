// The spinnaker plugin (PLUGINS-SPEC 17): Teledyne cameras through Teledyne's Spinnaker SDK,
// as the source "spinnaker" (the command source.spinnaker; spinnaker.list lists the cameras).
#include <nlohmann/json.hpp>

#include "openiris/plugin.hpp"
#include "openiris/source.hpp"
#include "spinnaker.hpp"

OI_PLUGIN(spinnaker, OI_CORE_VERSION, OI_PLUGIN_DESCRIPTION) {
  using nlohmann::json;
  oi::SourceRegistry::instance().add(
      {"spinnaker",
       "Use Teledyne cameras (Spinnaker SDK): one, or two wired so one triggers the other. Their settings are "
       "source.spinnaker.*; the cameras open when tracking starts.",
       [](const json&) { return oi::make_spinnaker_source(); },
       [] {
         json devices = json::array();
         for (const auto& c : oi::list_spinnaker_cameras()) {
           devices.push_back({{"title", c.model}, {"detail", "serial " + c.serial}, {"serial", c.serial}, {"model", c.model}});
         }
         return json{{"available", oi::spinnaker_available()}, {"devices", devices}};
       },
       "Teledyne cameras",
       "Spinnaker: one camera, or two triggered together"});
}
