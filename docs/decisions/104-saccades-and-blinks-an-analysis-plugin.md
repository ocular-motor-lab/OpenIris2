# D104. Saccades and blinks are an analysis plugin, shipped and on at first

- **Date:** 2026-11-11
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 21.2](../spec/PLUGINS-SPEC.md#212-what-stays-in-the-core)
- **Was cited as:** PLUGINS-SPEC 21.10 decision 9 (before the log)

Decision 9 of the 2026-11-11 decisions of section 21: saccades and blinks are an analysis plugin, `events`, shipped and on at first (the name was "to confirm"). What a lab may never use (saccades and blinks, where it may want its own) doesn't belong in the core, where it can't be removed; every infrared profile uses it too ([D101](101-infrared-and-webcam-paths-at-first.md)). The default analysis is every analysis that says it runs by default: `events`' two, none when it's off.
