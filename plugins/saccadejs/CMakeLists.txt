# The saccadejs plugin: SaccadeJS's eye network (eyes.saccadejs) and its calibration gaze.embedding,
# for webcam gaze on the screen (PLUGINS-SPEC 16). Needs ONNX Runtime, which runs the network; its
# model file is models/saccadejs/eye_embedding.onnx, found through model_folders().
if(NOT OPENIRIS_HAVE_ONNXRUNTIME)
  message(STATUS "OpenIris 2: no ONNX Runtime, no saccadejs plugin (webcam gaze)")
  return()
endif()
oi_add_plugin(saccadejs
  TITLE "SaccadeJS"
  DESCRIPTION "Webcam gaze on the screen with SaccadeJS's eye network (ONNX Runtime)"
  GIVES eyes.saccadejs gaze.embedding
  ENTRY plugin.cpp
  SOURCES stages_saccadejs.cpp calibration_saccadejs.cpp
  LIBRARIES onnxruntime::onnxruntime
  INCLUDE_DIRECTORIES ${CMAKE_CURRENT_SOURCE_DIR}
  TESTS tests/test_saccadejs.cpp)

if(WIN32 AND OPENIRIS_ONNXRUNTIME_DLL)
  # ONNX Runtime's DLLs next to the plugin and next to the programs (the tests, a build with the
  # plugins built in). Otherwise Windows' own, older onnxruntime.dll in System32 is found first,
  # can't give this version's API, and the stage crashes when it's made.
  get_filename_component(_ort_lib ${OPENIRIS_ONNXRUNTIME_DLL} DIRECTORY)
  file(GLOB _ort_dlls ${_ort_lib}/*.dll)
  add_custom_target(oi_onnxruntime_dlls
    COMMAND ${CMAKE_COMMAND} -E make_directory ${OPENIRIS2_PLUGIN_OUTPUT_DIR}
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${_ort_dlls} ${OPENIRIS2_PLUGIN_OUTPUT_DIR}
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${_ort_dlls} $<TARGET_FILE_DIR:openiris_core>
    COMMENT "ONNX Runtime's DLLs next to the plugins and the programs")
  add_dependencies(oi_plugin_saccadejs oi_onnxruntime_dlls)
endif()
