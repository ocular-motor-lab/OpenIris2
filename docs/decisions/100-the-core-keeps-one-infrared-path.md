# D100. The core keeps one infrared path that tracks and calibrates

- **Date:** 2026-11-11
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 21.2](../spec/PLUGINS-SPEC.md#212-what-stays-in-the-core)
- **Was cited as:** PLUGINS-SPEC 21.10 decision 5 (before the log)

Decision 5 of the 2026-11-11 decisions of section 21. The draft asked what stays in the core (21.2): one infrared path that tracks and calibrates, plus the sources that play files, synthetic eyes and webcams? Or a core that's only the engine, with even the pupil step a plugin that can't be turned off. Decided: the core keeps one infrared path that tracks and calibrates (`pupil.centroid` and its first pass, `glints.blob`, `gaze.eye_model`; at the time also `iris.manual`), with the engine and the sources that play files, synthetic eyes and webcams. The path has grown since (`eyelids.edges`, `torsion.iris`, the head steps); 21.2's table is the current list. A plain build tracks, calibrates and measures torsion, and the live path's reference speed is the core's.
