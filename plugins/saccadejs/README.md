# saccadejs: webcam gaze on the screen

Gaze on the screen from a webcam with the eye network of [SaccadeJS](https://saccade.jspsych.org)
(de Leeuw et al.), run by ONNX Runtime ([models/saccadejs](../../models/saccadejs/README.md);
[PLUGINS-SPEC 16](../../docs/spec/PLUGINS-SPEC.md#16-learned-models)).

- **`eyes.saccadejs`** (frame-set stage): cuts a strip spanning both eyes from the face mesh of
  `face.mediapipe`, prepares it exactly as the network was trained, and gives 128 numbers that
  describe how the eyes look (`oi/eyes/embedding`) with how usable the frame is.
- **`gaze.ridge`** (calibration): a ridge regression, fitted on this subject while they look at
  targets, from those numbers to where they look on the screen (`oi/gaze/binocular_screen_point`).

Needs the `mediapipe` plugin for the face mesh. Built only with ONNX Runtime, which CMake downloads
(`OPENIRIS_WITH_ONNXRUNTIME`). Settings and outputs: [docs/plugins.md](../../docs/plugins.md#eyessaccadejs).

| File | |
|---|---|
| `plugin.cpp` | the registration |
| `saccadejs.hpp`, `stages_saccadejs.cpp` | the stage, and its preprocessing (OpenCV's x86 arithmetic, written out) |
| `calibration_ridge.cpp` | the calibration |
| `tests/test_saccadejs.cpp`, `tests/data` | checked byte for byte against SaccadeJS's own reference images and kernel (MIT) |
