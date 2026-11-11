// The varjo plugin (docs/spec/VARJO-SPEC.md, PLUGINS-SPEC 17): Varjo headsets. The source "varjo"
// (the headset's eye cameras, or a simulated headset), head.varjo (the head's pose with each
// frame) and eyes.varjo (Varjo's own gaze and pupil, beside OpenIris's).
#include <nlohmann/json.hpp>

#include "openiris/plugin.hpp"
#include "openiris/source.hpp"
#include "varjo.hpp"

OI_PLUGIN(varjo, OI_CORE_VERSION, "Varjo headsets: the eye cameras, the head's pose with each frame, Varjo's own gaze") {
  oi::SourceRegistry::instance().add(
      {"varjo",
       "Use a Varjo headset's eye cameras (Windows, Varjo Base running), with the head's pose from the headset's "
       "tracking; or a simulated headset, on any computer (source.varjo.input). Its settings are source.varjo.*; "
       "the headset opens when tracking starts.",
       [](const nlohmann::json&) { return oi::varjo::make_source(); },
       [] { return nlohmann::json{{"headset", oi::varjo::headset_supported()}, {"simulated", true}}; },
       "Varjo headset",
       oi::varjo::headset_supported() ? "The eye cameras of a Varjo headset, with the head's pose; or a simulated one"
                                      : "Simulated here: this build has no Varjo SDK (Windows only)"});
  oi::varjo::register_stages();
}
