# The mediapipe plugin: face.mediapipe and iris.mediapipe, the webcam stages, with MediaPipe's
# networks (models/mediapipe) run by OpenCV's dnn module; the head pose needs calib3d. Minimal
# OpenCV builds leave both out: then there's no plugin, and no face tracking.
set(_oi_mediapipe_opencv "")
if(OPENIRIS_WITH_OPENCV AND OpenCV_FOUND)
  if(TARGET opencv_dnn AND TARGET opencv_calib3d)
    set(_oi_mediapipe_opencv opencv_core opencv_imgproc opencv_dnn opencv_calib3d)
  elseif(TARGET opencv_world)
    # OpenCV's Windows package: every module in one library, opencv_world. It has dnn and calib3d
    # if their headers came with it.
    get_target_property(_ocv_includes opencv_world INTERFACE_INCLUDE_DIRECTORIES)
    find_file(_oi_ocv_dnn_h opencv2/dnn.hpp PATHS ${_ocv_includes} ${OpenCV_INCLUDE_DIRS} NO_DEFAULT_PATH)
    find_file(_oi_ocv_calib3d_h opencv2/calib3d.hpp PATHS ${_ocv_includes} ${OpenCV_INCLUDE_DIRS} NO_DEFAULT_PATH)
    if(_oi_ocv_dnn_h AND _oi_ocv_calib3d_h)
      set(_oi_mediapipe_opencv opencv_world)
    endif()
  endif()
endif()
if(NOT _oi_mediapipe_opencv)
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
  LIBRARIES ${_oi_mediapipe_opencv}
  INCLUDE_DIRECTORIES ${CMAKE_CURRENT_SOURCE_DIR}
  TESTS tests/test_face.cpp)
