# mediapipe: webcams

Face tracking with a camera that sees the whole face, with three of Google's MediaPipe networks run
by OpenCV's DNN module ([models/mediapipe](../../models/mediapipe/README.md)).

- **`face.mediapipe`** (frame-set stage): finds the face, its 468-point mesh and the head's pose.
- **`eyes.mediapipe`** (frame-set stage, *Eye regions*): gives each eye its image from the mesh,
  its region as four corners ([PLUGINS-SPEC 4.1](../../docs/spec/PLUGINS-SPEC.md#41-views), 19.4).
- **`iris.mediapipe`** (eye stage): the iris and the eyelids in each eye's region; the
  iris center can stand in for the pupil's.

Used by the built-in Webcam profiles. Built only with OpenCV's `dnn` and `calib3d` modules (a
minimal OpenCV can leave them out: [building](../../docs/building.md#a-minimal-opencv-from-source)).
Settings and outputs: [docs/plugins.md](../../docs/plugins.md#facemediapipe).

| File | |
|---|---|
| `plugin.cpp` | the registration |
| `face.hpp`, `stages_face.cpp` | the three stages, and the pieces they're made of (head pose, the One Euro filter, `FaceFinder` for tests and timing) |
| `tests/test_face.cpp` | the head pose, and the networks on a face photo (`OPENIRIS_FACE_IMAGE`) when there is one |
