# D72. The saccade threshold is 30 degrees per second by default

- **Date:** 2026-11-11
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 7](../spec/PLUGINS-SPEC.md#7-analysis-components)

`saccades.velocity`'s threshold, in deg/s since the plugin reads gaze angles ([D71](071-saccades-read-the-binocular-gaze.md)), is 30°/s by default (the PI), the common value for real eyes. The synthetic eyes' smooth movement reaches about 70°/s, so the tests that use them set 100°/s. The default was written into the spec and built on 2026-11-11, together with the change to the gaze of both eyes.
