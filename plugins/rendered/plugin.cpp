// The rendered plugin (PLUGINS-SPEC 17): synthetic eyes from a physical eye model, ray traced, with
// exact ground truth (RENDERED-EYE-SPEC), as the source "rendered" (the command source.rendered).
#include <nlohmann/json.hpp>

#include "openiris/plugin.hpp"
#include "openiris/source.hpp"
#include "rendered_eye.hpp"

OI_PLUGIN(rendered, OI_CORE_VERSION, OI_PLUGIN_DESCRIPTION) {
  oi::SourceRegistry::instance().add(
      {"rendered",
       "Use realistic synthetic eyes: a physical eye model (Le Grand's eye, iris, lids, lashes), ray traced, with "
       "exact ground truth (RENDERED-EYE-SPEC). Their settings are source.rendered.*.",
       [](const nlohmann::json&) { return std::make_unique<oi::RenderedEyeSource>(); },
       {},
       "Realistic synthetic eyes",
       "A ray-traced eye: refraction, Purkinje images, iris, lids; exact ground truth",
       &oi::rendered_rig_preview});
}
