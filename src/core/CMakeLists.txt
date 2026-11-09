add_library(openiris_core STATIC
  src/analysis.cpp
  src/calibration.cpp
  src/commands.cpp
  src/frame.cpp
  src/frameset.cpp
  src/latency.cpp
  src/log.cpp
  src/pipeline.cpp
  src/plugin_catalog.cpp
  src/profiles.cpp
  src/recording.cpp
  src/settings.cpp
  src/stages_face.cpp
  src/stages_fixed.cpp
  src/stages_glints.cpp
  src/stages_pupil.cpp
  src/state.cpp
  src/synthetic.cpp
  src/thread_util.cpp
  src/tracker.cpp
  src/video_source.cpp)
add_library(openiris::core ALIAS openiris_core)

target_include_directories(openiris_core PUBLIC include)
target_link_libraries(openiris_core
  PUBLIC nlohmann_json::nlohmann_json
  PRIVATE openiris_zstd openiris_warnings)

find_package(Threads REQUIRED)
target_link_libraries(openiris_core PUBLIC Threads::Threads)

if(OPENIRIS_WITH_OPENCV AND OpenCV_FOUND)
  target_compile_definitions(openiris_core PRIVATE OPENIRIS_HAVE_OPENCV)
  target_include_directories(openiris_core PRIVATE ${OpenCV_INCLUDE_DIRS})
  target_link_libraries(openiris_core PRIVATE ${OpenCV_LIBS})
  # Face tracking (webcams) needs two more modules, which minimal OpenCV builds leave out.
  if(TARGET opencv_dnn AND TARGET opencv_calib3d)
    target_compile_definitions(openiris_core PRIVATE OPENIRIS_HAVE_OPENCV_DNN
      OPENIRIS_MODELS_DIR="${PROJECT_SOURCE_DIR}/models")
    target_link_libraries(openiris_core PRIVATE opencv_dnn opencv_calib3d)
  endif()
endif()

if(WIN32)
  target_link_libraries(openiris_core PRIVATE winmm)
endif()
