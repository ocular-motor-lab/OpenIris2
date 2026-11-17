// The smoothing plugin (PLUGINS-SPEC 23.8, step 3): gaze smoothed with zero phase.
#include "openiris/plugin.hpp"

#include "smoothing.hpp"

OI_PLUGIN(smoothing, OI_CORE_VERSION, OI_PLUGIN_DESCRIPTION) { oi::register_smoothing_steps(); }
