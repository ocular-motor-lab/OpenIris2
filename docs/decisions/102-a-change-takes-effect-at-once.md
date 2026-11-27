# D102. A change of switch takes effect at once, while not tracking

- **Date:** 2026-11-11
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 21.3](../spec/PLUGINS-SPEC.md#213-on-and-off)
- **Was cited as:** PLUGINS-SPEC 21.10 decision 7 (before the log)

Decision 7 of the 2026-11-11 decisions of section 21. The draft asked *when a change takes effect*: at once while not tracking (proposed), or at the next start. Decided: at once, while not tracking (21.3). Turning a plugin on loads it then; turning one off takes its pieces out of every list then, and it isn't loaded from the next start; a module turned off stays in memory until the program ends, because a module can't be unloaded ([17.3](../spec/PLUGINS-SPEC.md#173-the-entry-points)).
