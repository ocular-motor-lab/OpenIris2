# The mediapipe plugin: face.mediapipe and iris.mediapipe, the webcam stages, with MediaPipe's
# networks (models/mediapipe) run by OpenCV's dnn module; the head pose needs calib3d. Minimal
# OpenCV builds leave both out: then there's no plugin, and no face tracking.
if(NOT (OPENIRIS_WITH_OPENCV AND OpenCV_FOUND AND TARGET opencv_dnn AND TARGET opencv_calib3d))
  message(STATUS "OpenIris 2: no OpenCV dnn and calib3d, no mediapipe plugin (webcam face tracking)")
  return()
endif()
message(STATUS "OpenIris 2: OpenCV dnn and calib3d found, mediapipe plugin (webcam face tracking)")
oi_add_plugin(mediapipe
  TITLE "Webcams (MediaPipe)"
  DESCRIPTION "Webcams: face, head pose, irises and eyelids with MediaPipe's networks (OpenCV DNN)"
  GIVES face.mediapipe eyes.mediapipe iris.mediapipe
  ON_AT_FIRST
  ENTRY plugin.cpp
  SOURCES stages_face.cpp
  LIBRARIES opencv_core opencv_imgproc opencv_dnn opencv_calib3d
  INCLUDE_DIRECTORIES ${CMAKE_CURRENT_SOURCE_DIR}
  TESTS tests/test_face.cpp)
