# The saccadejs plugin: SaccadeJS's eye network (eyes.saccadejs) and its calibration (gaze.ridge),
# webcam gaze on the screen (PLUGINS-SPEC 16). Needs ONNX Runtime, which runs the network; its
# model file is models/saccadejs/eye_embedding.onnx, found through model_folders().
if(NOT OPENIRIS_HAVE_ONNXRUNTIME)
  message(STATUS "OpenIris 2: no ONNX Runtime, no saccadejs plugin (webcam gaze)")
  return()
endif()
oi_add_plugin(saccadejs
  ENTRY plugin.cpp
  SOURCES stages_saccadejs.cpp calibration_ridge.cpp
  LIBRARIES onnxruntime::onnxruntime
  INCLUDE_DIRECTORIES ${CMAKE_CURRENT_SOURCE_DIR}
  TESTS tests/test_saccadejs.cpp)
