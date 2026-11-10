# MediaPipe networks for face tracking

Face tracking with a webcam (the `face.mediapipe` stage, `src/core/src/stages_face.cpp`) uses three
neural networks from Google's [MediaPipe](https://github.com/google-ai-edge/mediapipe), licensed
under the Apache License 2.0 (copy in `LICENSE-Apache-2.0.txt`). They run with OpenCV's DNN
module. These are the files of OpenIris (`source/BasicPlugins/Webcam/Models`), modified from the
originals: converted to ONNX and rewritten so that OpenCV reads them.

| File | MediaPipe network | Input | Output |
| --- | --- | --- | --- |
| `face_detection_short_range.onnx` | BlazeFace short range (faces within ~2 m) | 128×128 RGB in [-1, 1], letterboxed | 896 anchors: box, 6 keypoints, score |
| `face_landmark.onnx` | Face mesh | 192×192 RGB in [0, 1], face upright, 1.5× the face | 468 points (fractions of the input), face score |
| `iris_landmark.onnx` | Iris landmark | 64×64 RGB in [0, 1], a left eye, 2.3× the corner distance | 71 eye contour and brow points, 5 iris points (center first), in input pixels |

OpenIris 2 gives them grayscale images, as three equal channels.

## Where they come from

- `face_detection_short_range` and `iris_landmark`: the TFLite files from MediaPipe's asset bucket
  (`https://storage.googleapis.com/mediapipe-assets/<name>.tflite`), converted to ONNX with
  [tflite2onnx](https://github.com/zhenhuaw-me/tflite2onnx) 0.4.1.
- `face_landmark`: the float ONNX export by Qualcomm AI Hub Models, release v0.65.0
  (`mediapipe_face-onnx-float.zip`, Apache License 2.0), MediaPipe's face mesh ported through
  [MediaPipePyTorch](https://github.com/zmurez/MediaPipePyTorch).

Each was then rewritten with OpenIris's `convert_for_opencv.py` for the ONNX reader of OpenCV 4.1.1;
the outputs were checked against ONNX Runtime.

## Where OpenIris 2 looks for them

`$OPENIRIS_MODELS/mediapipe`, then the copy installed with the program (inside `OpenIris2.app` on
macOS, next to the program on Windows and Linux: see `docs/building.md`, "Packages"), then
`./models/mediapipe`, then this folder of the source tree.
