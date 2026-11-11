// The mediapipe plugin (PLUGINS-SPEC 4, 17): webcams, with three of Google's MediaPipe networks run by
// OpenCV's DNN module. face.mediapipe finds the face, its landmarks and the head pose in the whole
// image; eyes.mediapipe gives each eye its image from the landmarks; iris.mediapipe measures the
// iris and the eyelids in each eye's image.
#include "face.hpp"
#include "openiris/plugin.hpp"

OI_PLUGIN(mediapipe, OI_CORE_VERSION, "Webcams: face, head pose, irises and eyelids with MediaPipe's networks (OpenCV DNN)") {
  oi::register_face_stages();
}
