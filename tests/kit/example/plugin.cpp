// The example plugin's registration. OI_PLUGIN makes the module's entry points, and its body runs once, when the
// program loads the module. The plugin's outputs and profiles (its outputs/ and profiles/ folders) are registered
// with it, so the body registers only the steps.
#include "example.hpp"
#include "openiris/plugin.hpp"

OI_PLUGIN(kit_example, OI_PLUGIN_VERSION, OI_PLUGIN_DESCRIPTION) {
  // A family this plugin adds, a function of the tracker: declared before the steps that are in it.
  oi::declare_family({"value", "give a number (the SDK's example)", {}}, plugin);
  kit_example::register_constant_step();
  kit_example::register_model_step();
}
