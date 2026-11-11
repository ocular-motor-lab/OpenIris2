// The events plugin (PLUGINS-SPEC 21): saccades and blinks, as analysis on the samples.
#include "openiris/plugin.hpp"

#include "events.hpp"

OI_PLUGIN(events, OI_CORE_VERSION, OI_PLUGIN_DESCRIPTION) { oi::register_event_analysis(); }
