# webcam: everything for a camera that sees the face

One plugin for webcams (the PI, 2026-11-15: MediaPipe and SaccadeJS "should all be under openiris
webcam plugin"), on at first.

**MediaPipe's part:** face tracking with three of Google's MediaPipe networks run by OpenCV's DNN
module ([models/mediapipe](../../models/mediapipe/README.md)).

- **`webcam.face.mediapipe`** (frame-set stage): finds the face, its 468-point mesh and the head's pose.
  The head's distance and position are approximate, as in MediaPipe's own face geometry: they come from
  a generic face and an assumed field of view (`field_of_view`, 65° by default), because a webcam
  doesn't report its lens (#146, the PI, 2026-12-02: "at worst we'll misestimate distance"). A wrong
  field of view scales the distance and the position by the same share (a camera of 60° reads about
  10 % too far, one of 70° about 9 % too near); the angles hardly change.
- **`webcam.eyes.mediapipe`** (frame-set stage, *Eye regions*): gives each eye its image from the mesh,
  its region as four corners ([PLUGINS-SPEC 4.1](../../docs/spec/PLUGINS-SPEC.md#41-views), 19.4).
- **`webcam.iris.mediapipe`** (eye stage): the iris and the eyelids in each eye's region; the
  iris center can stand in for the pupil's.

**SaccadeJS's part:** gaze on the screen with the eye network of
[SaccadeJS](https://saccade.jspsych.org) (de Leeuw et al.), run by ONNX Runtime
([models/saccadejs](../../models/saccadejs/README.md);
[PLUGINS-SPEC 16](../../docs/spec/PLUGINS-SPEC.md#16-learned-models)).

- **`webcam.eyes.saccadejs`** (frame-set stage): cuts a strip spanning both eyes from the face mesh of
  `webcam.face.mediapipe`, prepares it exactly as the network was trained, and gives 128 numbers that
  describe how the eyes look (`oi/eyes/embedding`) with how usable the frame is. The strip is its
  one image of both eyes (PLUGINS-SPEC 19.4): the eyes aren't split, and no eye step runs on it.
- **`webcam.gaze.embedding`** (calibration, [docs](../../docs/plugins.md#webcamgazeembedding)): SaccadeJS's ridge
  regression maps those numbers to where the subject looks on the screen
  (`oi/gaze/conjugate_screen_point`), fitted while they look at targets. It's the core's regression
  (`gaze_regression.hpp`), set up as SaccadeJS fits it. On an OMLab Mobile recording it can be
  fitted with no targets, to ARKit's gaze in each frame: *Calibrate on the reference tracker*
  ([OMLAB-SPEC 5.1](../../docs/spec/OMLAB-SPEC.md#51-arkit-as-the-teacher)).

Its profiles, *Webcam (MediaPipe)* and *Webcam (SaccadeJS)*, are in [profiles/](profiles/README.md).

Built only with OpenCV's `dnn` and `calib3d` modules (a minimal OpenCV can leave them out:
[building](../../docs/building.md#a-minimal-opencv-from-source)). SaccadeJS's part is built only with
ONNX Runtime, which CMake downloads (`OPENIRIS_WITH_ONNXRUNTIME`); without it the plugin has
MediaPipe's part alone. Settings and outputs: [docs/plugins.md](../../docs/plugins.md#webcamfacemediapipe).

| File | |
|---|---|
| `plugin.cpp` | the registration |
| `face.hpp`, `stages_face.cpp` | MediaPipe's three stages, and the pieces they're made of (head pose, the One Euro filter, `FaceFinder` for tests and timing) |
| `saccadejs.hpp`, `stages_saccadejs.cpp`, `calibration_saccadejs.cpp` | SaccadeJS's stage, and its preprocessing (OpenCV's x86 arithmetic, written out); its calibration |
| `register_saccadejs.cpp`, `register_saccadejs_none.cpp` | SaccadeJS's registration, with ONNX Runtime and without |
| `tests/test_face.cpp` | the head pose, and the networks on a face photo (`OPENIRIS_FACE_IMAGE`) when there is one |
| `tests/test_saccadejs.cpp`, `tests/data` | checked byte for byte against SaccadeJS's own reference images (MIT); `data/ridge_case.json`, its kernel, checks the regression behind `webcam.gaze.embedding` (`tests/test_regression.cpp`) |
