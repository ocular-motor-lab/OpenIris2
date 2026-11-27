# D184. A model is an output and an input, as a measure is

- **Date:** 2026-11-18
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 3.3](../spec/PLUGINS-SPEC.md#33-models)

**A model is an output and an input, as a measure is** ([3.3](../spec/PLUGINS-SPEC.md#33-models)): the step that fits it provides it, readers require it or can use it with the same calls, connected to it as any input (from a step that runs later too); one step in a profile fits each model, and a required one nothing fits is refused at load. Steps reach models only through their handles (`Models`), not by ID; models get generated types (`out::ModelEye`). The PI: "why is model special? model should be an output of another step too", "that find by name seems wrong. It should be only inputs and outputs!"
