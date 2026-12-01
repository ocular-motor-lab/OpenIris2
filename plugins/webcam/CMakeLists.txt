# The webcam plugin: everything for a camera that sees the whole face.
#   - MediaPipe's networks (models/mediapipe) run by OpenCV's dnn module: webcam.face.mediapipe (the face,
#     its mesh and the head's pose; calib3d), webcam.eyes.mediapipe (each eye's image), webcam.iris.mediapipe.
#   - SaccadeJS's eye network (models/saccadejs) run by ONNX Runtime: webcam.eyes.saccadejs and its
#     calibration webcam.gaze.embedding, for gaze on the screen (PLUGINS-SPEC 16). Only with ONNX Runtime.
# Minimal OpenCV builds leave dnn and calib3d out: then there's no plugin, and no face tracking.
set(_oi_webcam_opencv "")
if(OPENIRIS_WITH_OPENCV AND OpenCV_FOUND)
  if(TARGET opencv_dnn AND TARGET opencv_calib3d)
    set(_oi_webcam_opencv opencv_core opencv_imgproc opencv_dnn opencv_calib3d)
  elseif(TARGET opencv_world)
    # OpenCV's Windows package: every module in one library, opencv_world. It has dnn and calib3d
    # if their headers came with it.
    get_target_property(_ocv_includes opencv_world INTERFACE_INCLUDE_DIRECTORIES)
    find_file(_oi_ocv_dnn_h opencv2/dnn.hpp PATHS ${_ocv_includes} ${OpenCV_INCLUDE_DIRS} NO_DEFAULT_PATH)
    find_file(_oi_ocv_calib3d_h opencv2/calib3d.hpp PATHS ${_ocv_includes} ${OpenCV_INCLUDE_DIRS} NO_DEFAULT_PATH)
    if(_oi_ocv_dnn_h AND _oi_ocv_calib3d_h)
      set(_oi_webcam_opencv opencv_world)
    endif()
  endif()
endif()
if(NOT _oi_webcam_opencv)
  message(STATUS "OpenIris 2: no OpenCV dnn and calib3d, no webcam plugin (face tracking)")
  return()
endif()

set(_gives webcam.face.mediapipe webcam.eyes.mediapipe webcam.iris.mediapipe)
set(_sources stages_face.cpp)
set(_libraries ${_oi_webcam_opencv})
set(_tests tests/test_face.cpp)
if(OPENIRIS_HAVE_ONNXRUNTIME)
  message(STATUS "OpenIris 2: webcam plugin, with SaccadeJS (ONNX Runtime)")
  list(APPEND _gives webcam.eyes.saccadejs webcam.gaze.embedding)
  list(APPEND _sources stages_saccadejs.cpp calibration_saccadejs.cpp register_saccadejs.cpp)
  list(APPEND _libraries onnxruntime::onnxruntime)
  list(APPEND _tests tests/test_saccadejs.cpp)
else()
  message(STATUS "OpenIris 2: webcam plugin, without SaccadeJS (no ONNX Runtime)")
  list(APPEND _sources register_saccadejs_none.cpp)
endif()

oi_add_plugin(webcam
  TITLE "Webcam"
  DESCRIPTION "Webcams: the face, the head's pose, irises and eyelids (MediaPipe), and gaze on the screen (SaccadeJS)"
  GIVES ${_gives}
  ON_AT_FIRST
  ENTRY plugin.cpp
  SOURCES ${_sources}
  LIBRARIES ${_libraries}
  INCLUDE_DIRECTORIES ${CMAKE_CURRENT_SOURCE_DIR}
  TESTS ${_tests})

if(OPENIRIS_HAVE_ONNXRUNTIME AND WIN32 AND OPENIRIS_ONNXRUNTIME_DLL)
  # ONNX Runtime's DLLs next to the plugin and next to the programs (the tests, a build with the
  # plugins built in). Otherwise Windows' own, older onnxruntime.dll in System32 is found first,
  # can't give this version's API, and SaccadeJS's stage would crash when it's made.
  get_filename_component(_ort_lib ${OPENIRIS_ONNXRUNTIME_DLL} DIRECTORY)
  file(GLOB _ort_dlls ${_ort_lib}/*.dll)
  add_custom_target(oi_onnxruntime_dlls
    COMMAND ${CMAKE_COMMAND} -E make_directory ${OPENIRIS2_PLUGIN_OUTPUT_DIR}
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${_ort_dlls} ${OPENIRIS2_PLUGIN_OUTPUT_DIR}
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${_ort_dlls} $<TARGET_FILE_DIR:openiris_core>
    COMMENT "ONNX Runtime's DLLs next to the plugins and the programs")
  add_dependencies(oi_plugin_webcam oi_onnxruntime_dlls)
endif()
