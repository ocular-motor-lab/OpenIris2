# saccadejs: webcam gaze on the screen

Gaze on the screen from a webcam with the eye network of [SaccadeJS](https://saccade.jspsych.org)
(de Leeuw et al.), run by ONNX Runtime ([models/saccadejs](../../models/saccadejs/README.md);
[PLUGINS-SPEC 16](../../docs/spec/PLUGINS-SPEC.md#16-learned-models)).

- **`eyes.saccadejs`** (frame-set stage): cuts a strip spanning both eyes from the face mesh of
  `face.mediapipe`, prepares it exactly as the network was trained, and gives 128 numbers that
  describe how the eyes look (`oi/eyes/embedding`) with how usable the frame is. The strip is its
  one image of both eyes (PLUGINS-SPEC 19.4): the eyes aren't split, and no eye step runs on it.
The core's calibration [`gaze.embedding`](../../docs/plugins.md#gazeembedding) (SaccadeJS's ridge
regression) maps those numbers to where the subject looks on
the screen (`oi/gaze/binocular_screen_point`), fitted while they look at targets.

Needs the `mediapipe` plugin for the face mesh. Built only with ONNX Runtime, which CMake downloads
(`OPENIRIS_WITH_ONNXRUNTIME`). Settings and outputs: [docs/plugins.md](../../docs/plugins.md#eyessaccadejs).

| File | |
|---|---|
| `plugin.cpp` | the registration |
| `saccadejs.hpp`, `stages_saccadejs.cpp` | the stage, and its preprocessing (OpenCV's x86 arithmetic, written out) |
| `tests/test_saccadejs.cpp`, `tests/data` | checked byte for byte against SaccadeJS's own reference images (MIT); `data/ridge_case.json`, its kernel, checks the regression behind `gaze.embedding` (`tests/test_regression.cpp`) |
