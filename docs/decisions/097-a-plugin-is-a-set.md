# D97. A plugin is a set, turned on and off as a whole

- **Date:** 2026-11-11
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 21.1](../spec/PLUGINS-SPEC.md#211-what-a-plugin-is)
- **Was cited as:** PLUGINS-SPEC 21.10 decision 2 (before the log)

Decision 2 of the 2026-11-11 decisions of section 21. The draft asked it as *how fine: whole plugins (proposed), or each step on its own?* Decided: a plugin is a set, turned on and off as a whole (21.1): its steps, calibrations, analysis and sources together, never one step on its own. Which pieces make each set matters the more for it (the draft's question 7, the names of the new plugins `torsion`, `head`, `regression` and `events`, answered by [D103](103-torsion-stays-in-the-core.md) and [D104](104-saccades-and-blinks-an-analysis-plugin.md)). On 2026-11-21 the PI refined the words: a plugin gives components, a step is a component in use ([D232](232-plugins-and-their-components.md)).
