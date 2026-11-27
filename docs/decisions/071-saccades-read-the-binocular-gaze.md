# D71. Saccades read the gaze of both eyes together, always

- **Date:** 2026-11-11
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 7](../spec/PLUGINS-SPEC.md#7-analysis-components)

`saccades.velocity` (the `events` plugin) requires the gaze of both eyes together (`oi/gaze/conjugate_angles`, [20](../spec/PLUGINS-SPEC.md#20-gaze-each-eye-both-together-and-vergence)), always: not the pupil's center in pixels, and not each eye's gaze. The PI: "saccades should always use the binocular gaze". Its threshold is in deg/s, its amplitudes and peak speeds in degrees, and its events are for both eyes (`"eye": "both"`), not per eye.

The first form of the decision, written the same day (2026-11-11), had the plugin require each eye's gaze angles (`oi/gaze/angles`) rather than the pupil's center in pixels, so that the threshold could be in deg/s and the amplitudes in degrees; it left open whether the webcam network, which gives gaze only for both eyes together, could be read. The PI's correction made the plugin read the eyes together in every profile, which settled that question: the webcam network gives that gaze directly, the 3D eye model and the per-eye regressions give it from their two eyes (or from the one eye measured).

Consequences, all built the same day: every gaze calibration gives that gaze, from one target on ([8.8](../spec/PLUGINS-SPEC.md#88-one-target-and-a-model-from-the-start)), and until one has run there are no saccades. The SaccadeJS profile gets saccades too: it names `saccades.velocity` alone, since it has no pupil for blinks. The latency test, which has no gaze calibration, names no analysis. The golden recording carries an eye model, so it keeps a saccade (its golden data was rewritten). Events carry `"eye": "both"`, `amplitude_deg`, `speed_deg_s` and `peak_speed_deg_s`. The threshold's default is [D72](072-saccade-threshold-30-degrees-per-second.md).
