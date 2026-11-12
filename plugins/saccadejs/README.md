# saccadejs: webcam gaze on the screen

Gaze on the screen from a webcam with the eye network of [SaccadeJS](https://saccade.jspsych.org)
(de Leeuw et al.), run by ONNX Runtime ([models/saccadejs](../../models/saccadejs/README.md);
[PLUGINS-SPEC 16](../../docs/spec/PLUGINS-SPEC.md#16-learned-models)).

- **`eyes.saccadejs`** (frame-set stage): cuts a strip spanning both eyes from the face mesh of
  `face.mediapipe`, prepares it exactly as the network was trained, and gives 128 numbers that
  describe how the eyes look (`oi/eyes/embedding`) with how usable the frame is. The strip is its
  one image of both eyes (PLUGINS-SPEC 19.4): the eyes aren't split, and no eye step runs on it.
- **`gaze.embedding`** (calibration, [docs](../../docs/plugins.md#gazeembedding)): SaccadeJS's ridge
  regression maps those numbers to where the subject looks on the screen
  (`oi/gaze/conjugate_screen_point`), fitted while they look at targets. It's the core's regression
  (`gaze_regression.hpp`), set up as SaccadeJS fits it. On an OMLab Mobile recording it can be
  fitted with no targets, to ARKit's gaze in each frame: *Calibrate on the reference tracker*
  ([OMLAB-SPEC 5.1](../../docs/spec/OMLAB-SPEC.md#51-arkit-as-the-teacher)).

Off at first: turn it on in Settings, Plugins ([PLUGINS-SPEC 21](../../docs/spec/PLUGINS-SPEC.md#21-turning-plugins-on-and-off)).

Needs the `mediapipe` plugin for the face mesh. Built only with ONNX Runtime, which CMake downloads
(`OPENIRIS_WITH_ONNXRUNTIME`). Settings and outputs: [docs/plugins.md](../../docs/plugins.md#eyessaccadejs).

| File | |
|---|---|
| `plugin.cpp` | the registration |
| `saccadejs.hpp`, `stages_saccadejs.cpp` | the stage, and its preprocessing (OpenCV's x86 arithmetic, written out) |
| `tests/test_saccadejs.cpp`, `tests/data` | checked byte for byte against SaccadeJS's own reference images (MIT); `data/ridge_case.json`, its kernel, checks the regression behind `gaze.embedding` (`tests/test_regression.cpp`) |
