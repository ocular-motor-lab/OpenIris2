# The sam plugin: the iris in videos of eyes in visible light with SAM 2.1 (sam.iris.segment), the head's
# movement from the skin around each eye (sam.head.skin), and rough eye angles from the iris
# (sam.gaze.model_fit). Needs ONNX Runtime, which runs the network, and OpenCV's core and imgproc. Its model
# files (models/sam2/*.onnx, about 155 MB) aren't in the repository: they're made from Meta's
# checkpoint with export_onnx.py (README.md).
if(NOT OPENIRIS_HAVE_ONNXRUNTIME)
  message(STATUS "OpenIris 2: no ONNX Runtime, no sam plugin (iris in videos)")
  return()
endif()
if(NOT (OPENIRIS_WITH_OPENCV AND OpenCV_FOUND))
  message(STATUS "OpenIris 2: no OpenCV, no sam plugin (iris in videos)")
  return()
endif()
if(TARGET opencv_imgproc)
  set(_oi_sam_opencv opencv_core opencv_imgproc)
else()
  set(_oi_sam_opencv opencv_world)
endif()
oi_add_plugin(sam
  TITLE "Iris in videos (SAM 2.1)"
  DESCRIPTION "The iris in videos of eyes in visible light with SAM 2.1, the head from the skin around the eyes, and rough eye angles (slow: for files)"
  GIVES sam.iris.segment sam.head.skin sam.gaze.model_fit
  ENTRY plugin.cpp
  SOURCES stages_sam.cpp stages_skin.cpp calibration_iris.cpp fit.cpp skin.cpp
  LIBRARIES onnxruntime::onnxruntime ${_oi_sam_opencv}
  INCLUDE_DIRECTORIES ${CMAKE_CURRENT_SOURCE_DIR}
  TESTS tests/test_sam.cpp)

if(WIN32 AND OPENIRIS_ONNXRUNTIME_DLL AND TARGET oi_onnxruntime_dlls)
  add_dependencies(oi_plugin_sam oi_onnxruntime_dlls)
endif()
