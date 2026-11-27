# D101. On at first: one infrared path and one webcam path; off: no headsets, no DPI

- **Date:** 2026-11-11
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 21.2](../spec/PLUGINS-SPEC.md#212-what-stays-in-the-core), [PLUGINS-SPEC 21.3](../spec/PLUGINS-SPEC.md#213-on-and-off)
- **Was cited as:** PLUGINS-SPEC 21.10 decision 6 (before the log)

Decision 6 of the 2026-11-11 decisions of section 21 (see [D99](099-few-plugins-on-at-first.md)). On at first: one infrared path and one webcam path. The infrared path is the core's; the webcam path is the webcam plugin (the face, the eye regions, the iris) with `gaze.pupil` and `head.sensor` from the core, and `events` (saccades and blinks, which every infrared profile uses too). Off at first: no headsets, no DPI (`varjo`, `dpi`).

As first decided the webcam plugin was `mediapipe`, with what its profile needs (`gaze.pupil` and `head.reference`, in the core), and the Profiles list then started with five profiles (synthetic eyes twice, the sample videos, the latency test, Webcam (MediaPipe)) instead of 15. Now the Profiles list starts with 16 of the 23 built-in profiles (the core's ten, the webcam plugin's two, the Teledyne cameras' four). The plugin names changed with [D105](105-spinnaker-on-sam-and-smoothing-off.md).
