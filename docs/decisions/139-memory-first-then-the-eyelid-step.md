# D139. The core's window of the past first, then the eyelid step on it

- **Date:** 2026-11-15
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 23.8](../spec/PLUGINS-SPEC.md#238-built-in-this-order)
- **Was cited as:** PLUGINS-SPEC 24.8 decision 4 (before the log)

The draft asked for the order. The core would keep the last seconds of a step's numbers for any step that asks (23.3's window of the past), instead of each step keeping its own. Either build that service first, with torsion's patterns moved there, and write the eyelid step on it, so that the eyelids are its first test (the PI wanted them to test it, and the step's needs are small); or write the step now with its own short memory, and move it onto the service once the service exists.

The PI: *"Memory first"*. The core's window of the past came first (the second step of 23.8: the core keeps the last seconds of a step's numbers for any step that asks), then the step written on it. Section 23.8 noted that this step needs no streams and, of 23.7, only the question of who sets a window ([D135](135-the-step-declares-its-own-window.md)); the roadmap had the eyelids wait for it. Tests of the window: `test_past.cpp`.
