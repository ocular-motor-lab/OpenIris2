// The varjo plugin (docs/spec/VARJO-SPEC.md, PLUGINS-SPEC 17): Varjo headsets. The source "varjo":
// the headset's eye cameras, or a simulated headset, which also gives the head's pose with each frame
// and Varjo's own gaze and pupil, beside OpenIris's (VARJO-SPEC 10).
#include <nlohmann/json.hpp>

#include "openiris/plugin.hpp"
#include "openiris/source.hpp"
#include "varjo.hpp"

OI_PLUGIN(varjo, OI_CORE_VERSION, OI_PLUGIN_DESCRIPTION) {
  oi::SourceRegistry::instance().add(
      {"varjo",
       "Use a Varjo headset's eye cameras (Windows, Varjo Base running), giving the head's pose from the headset's "
       "tracking with each frame, and Varjo's own gaze and pupil; or a simulated headset, on any computer "
       "(source.varjo.input). Its settings are source.varjo.*; the headset opens when tracking starts.",
       [](const nlohmann::json&, int) { return oi::varjo::make_source(); },
       [] { return nlohmann::json{{"headset", oi::varjo::headset_supported()}, {"simulated", true}}; },
       "Varjo headset",
       oi::varjo::headset_supported() ? "The eye cameras of a Varjo headset, with the head's pose; or a simulated one"
                                      : "Simulated here: this build has no Varjo SDK (Windows only)",
       {},
       2,  // a headset has an eye camera for each eye
       2,
       [](const nlohmann::json&) {
         // A real headset's cameras aren't known yet (VARJO-SPEC question 6): the rig's defaults, not calibrated; the simulated one's
         // are exact.
         oi::RigTemplate real;
         real.name = "Varjo headset";
         real.description = "An eye camera for each eye, 50 mm in front of it: the rig's defaults, not calibrated";
         real.cameras = {oi::default_camera_rig(0), oi::default_camera_rig(1)};
         real.sees = {"left eye", "right eye"};
         oi::RigTemplate simulated = real;
         simulated.name = "Simulated Varjo headset";
         simulated.description = "The simulated headset's cameras, exactly as it draws them";
         simulated.cameras = {oi::varjo::simulated_camera_rig(0), oi::varjo::simulated_camera_rig(1)};
         return std::vector<oi::RigTemplate>{real, simulated};
       }});
}
