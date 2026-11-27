# D48. Plugins are modules loaded when a program starts

- **Date:** 2026-11-10
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 17](../spec/PLUGINS-SPEC.md#17-loading-plugins), [PLUGINS-SPEC 21.2](../spec/PLUGINS-SPEC.md#212-what-stays-in-the-core)

Plugins are modules loaded when a program starts (from `OPENIRIS_PLUGINS`, next to the program, then the user's plugins folder), or built in for tests and packages; one `OI_PLUGIN` registration either way. The core is a shared library ([17](../spec/PLUGINS-SPEC.md#17-loading-plugins)). (What stays in the core: 2026-11-11, [21.2](../spec/PLUGINS-SPEC.md#212-what-stays-in-the-core).)
