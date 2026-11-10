// The mediapipe plugin (PLUGINS-SPEC 4, 17): webcams, with three of Google's MediaPipe networks run by
// OpenCV's DNN module. face.mediapipe finds the face, the head pose and each eye's region in the
// whole image; iris.mediapipe measures the iris and the eyelids in each eye's region.
#include "face.hpp"
#include "openiris/plugin.hpp"

OI_PLUGIN(mediapipe, OI_CORE_VERSION, "Webcams: face, head pose, irises and eyelids with MediaPipe's networks (OpenCV DNN)") {
  oi::register_face_stages();
}
