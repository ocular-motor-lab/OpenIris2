# D105. The rest of what is on at first: spinnaker and omlab on; sam and smoothing off

- **Date:** 2026-11-11
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 21.2](../spec/PLUGINS-SPEC.md#212-what-stays-in-the-core), [PLUGINS-SPEC 21.3](../spec/PLUGINS-SPEC.md#213-on-and-off)
- **Was cited as:** PLUGINS-SPEC 21.10 decision 10 (before the log)

Decision 10 of the 2026-11-11 decisions of section 21: `spinnaker` on (the infrared path's real cameras; where Spinnaker isn't installed it only says so in the Plugins tab, *Can't load*), and `omlab`; off, `sam` and `smoothing`. As first decided, `rendered` (for testing) and `saccadejs` (the second webcam path) were off too, which with [D101](101-infrared-and-webcam-paths-at-first.md) left on at first the core, `mediapipe`, `events` and `spinnaker`, and off `varjo`, `dpi`, `rendered` and `saccadejs`.

Two of those changed afterwards. SaccadeJS went into the webcam plugin on 2026-11-15 (the PI: "saccade js and mediapipe should all be under openiris webcam plugin"; MediaPipe and SaccadeJS became one plugin, `webcam`, commit 85a95c0), so SaccadeJS is on wherever ONNX Runtime is built in. Whether that is wanted, or whether SaccadeJS's steps should be off until asked for (a plugin is a set), was left as an open question (now 21.9). The rendered eyes went into the core on 2026-11-16 ([D154](154-rendered-eyes-in-the-core.md)).
