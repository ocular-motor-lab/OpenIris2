// The plugin kit's example (tests/kit, PLUGINS-SPEC 22.2): its registration. Its output and its
// profile are registered by OI_PLUGIN, from what the kit made of its outputs/ and profiles/ folders.
#include "example.hpp"
#include "openiris/plugin.hpp"

OI_PLUGIN(kit_example, OI_PLUGIN_VERSION, OI_PLUGIN_DESCRIPTION) { kit_example::register_stage(); }
