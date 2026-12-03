// The SDK's example plugin (tests/kit/example): two steps, kit_example.value.constant and
// kit_example.value.model, each writing an output of its own. Registered by plugin.cpp.
#pragma once

namespace kit_example {
void register_constant_step();  // example_stage.cpp
void register_model_step();     // model_stage.cpp
}  // namespace kit_example
