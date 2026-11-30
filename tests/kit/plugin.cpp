// The plugin kit's example (tests/kit, PLUGINS-SPEC 22.2): its registration. Its output and its
// profile are registered by OI_PLUGIN, from what the kit made of its outputs/ and profiles/ folders.
#include "example.hpp"
#include "openiris/plugin.hpp"

OI_PLUGIN(kit_example, OI_PLUGIN_VERSION, OI_PLUGIN_DESCRIPTION) {
  // The family this plugin adds (PLUGINS-SPEC 25.1), declared before the component that is in it.
  oi::declare_family({"value", "give a number (the plugin kit's example)", {}}, plugin);
  kit_example::register_stage();
}
