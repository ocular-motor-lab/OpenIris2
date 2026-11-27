# D154. The rendered eyes are in the core, beside the basic synthetic eyes

- **Date:** 2026-11-16
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 21.2](../spec/PLUGINS-SPEC.md#212-what-stays-in-the-core)

On 2026-11-16 the PI: *"have all the rendered sources code in the core … then it is just the profiles themselves that are separated into core and advanced"*. The rendered eyes (the realistic synthetic eyes, ray traced) had been a plugin, `rendered`, decided off at first by [D105](105-spinnaker-on-sam-and-smoothing-off.md) (decision 10 of 21.10: "`rendered` (for testing) and `saccadejs` off"). They moved back into the core beside the basic synthetic eyes (commit ebe3578, "The rendered eyes in the core again"): the renderer is `src/core/src/rendered_eye.cpp` (`openiris/rendered_eye.hpp`); the core registers the source `rendered` with its rig previews (`register_builtin_sources`), so it can't be turned off; the core's profiles became files in `src/core/profiles` (its four and the five realistic rigs, `realistic_*.json`), compiled in as a plugin's are; `openiris2-render` is in `src/tools`; the plugin kit's `OpenIris2::rendered` is gone (the code is in `OpenIris2::core`); the tests of plugins on and off use DPI (off at first) where they used rendered.

The aim is the first step to one synthetic source with a model to choose (`source.rendered.model`: `ray traced` or `simple`). Not built: the basic eyes' tests moved to the rendered source and the basic eyes removed; the profiles split into core and advanced.

From RENDERED-EYE-SPEC (the status line): the rendered eyes were built on 2026-11-09 as `source.rendered` in the core ([D453](453-rendered-eyes-ray-traced-le-grands-eye.md)), and tested. From 2026-11-10 they were the plugin `rendered` (commit 38dc108, "Rendered eyes as the plugin "rendered" (plugins/rendered)"; as agreed for the plugins, PLUGINS-SPEC 17: the renderer is about 2,000 lines of ray tracing that only tests and validation use; `plugins/rendered` held `rendered_eye.hpp/.cpp`, `openiris2-render` and the tests, and the core no longer knew the type). From 2026-11-16 they are in the core again, as this entry says.
