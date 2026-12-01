// The webcam plugin (PLUGINS-SPEC 4, 16, 17): everything for a camera that sees the whole face.
// Three of Google's MediaPipe networks run by OpenCV's DNN module: webcam.face.mediapipe finds the face, its
// landmarks and the head pose in the whole image; webcam.eyes.mediapipe gives each eye its image from the
// landmarks; webcam.iris.mediapipe measures the iris and the eyelids in each eye's image. With ONNX
// Runtime, SaccadeJS's eye network too (register_saccadejs.cpp): webcam.eyes.saccadejs turns the eyes into
// 128 numbers, and the calibration webcam.gaze.embedding maps them to the screen.
#include "face.hpp"
#include "openiris/plugin.hpp"
#include "saccadejs.hpp"

OI_PLUGIN(webcam, OI_CORE_VERSION, OI_PLUGIN_DESCRIPTION) {
  oi::register_face_stages();
  oi::register_saccadejs();
}
