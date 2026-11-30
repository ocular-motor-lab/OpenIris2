// The events plugin (PLUGINS-SPEC 21): saccades and blinks, as analysis on the samples.
#include "openiris/plugin.hpp"

#include "events.hpp"

OI_PLUGIN(events, OI_CORE_VERSION, OI_PLUGIN_DESCRIPTION) {
  // The families this plugin adds (PLUGINS-SPEC 25.1).
  oi::declare_family({"saccades", "detect saccades", {}}, plugin);
  oi::declare_family({"blinks", "detect blinks", {}}, plugin);
  oi::register_event_analysis();
}
