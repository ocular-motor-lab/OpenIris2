// The other-eyes plugin (docs/spec/SPECIES-SPEC.md): profiles of the rendered eyes of other species. It registers nothing: the populations are the core's
// (populations/species.json) and the renderer draws them (the subject's population, subject.population); what the plugin brings is the profiles.
#include "openiris/plugin.hpp"

OI_PLUGIN(other_eyes, OI_CORE_VERSION, OI_PLUGIN_DESCRIPTION) {}
