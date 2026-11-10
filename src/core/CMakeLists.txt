# Output types (PLUGINS-SPEC 3.10, 11.1): the definition files in docs/outputs become C++ structs,
# generated at build time by a small tool built first. Other libraries of definitions can be added
# to OPENIRIS_OUTPUT_DEFINITION_DIRS.
set(OPENIRIS_OUTPUT_DEFINITION_DIRS ${PROJECT_SOURCE_DIR}/docs/outputs CACHE STRING
  "Folders of output definition files (JSON) to generate C++ types from")
add_executable(openiris_outputs_gen gen/outputs_gen.cpp)
target_link_libraries(openiris_outputs_gen PRIVATE nlohmann_json::nlohmann_json openiris_warnings)
set(OI_DEFINITION_FILES)
foreach(dir IN LISTS OPENIRIS_OUTPUT_DEFINITION_DIRS)
  file(GLOB_RECURSE _defs CONFIGURE_DEPENDS ${dir}/*.json)
  list(APPEND OI_DEFINITION_FILES ${_defs})
endforeach()
set(OI_GENERATED_DIR ${CMAKE_CURRENT_BINARY_DIR}/generated)
add_custom_command(
  OUTPUT ${OI_GENERATED_DIR}/openiris/outputs.hpp ${OI_GENERATED_DIR}/outputs.cpp
  COMMAND openiris_outputs_gen ${OI_GENERATED_DIR}/openiris/outputs.hpp ${OI_GENERATED_DIR}/outputs.cpp
          ${OPENIRIS_OUTPUT_DEFINITION_DIRS}
  DEPENDS openiris_outputs_gen ${OI_DEFINITION_FILES}
  COMMENT "Generating output types from the definition files"
  VERBATIM)

# The same definitions as JSON, for outputs.describe (an interface on another computer reads them
# from the engine, ENGINE-SPEC 5.7).
oi_embed_output_definitions(${OI_GENERATED_DIR}/output_definitions_data.h output_definitions_json
  ${OPENIRIS_OUTPUT_DEFINITION_DIRS})

add_library(openiris_core STATIC
  ${OI_GENERATED_DIR}/outputs.cpp
  src/output_definitions.cpp
  src/monitor.cpp
  src/sample_codec.cpp
  src/output_store.cpp
  src/analysis.cpp
  src/calibration.cpp
  src/camera_video.cpp
  src/commands.cpp
  src/frame.cpp
  src/frameset.cpp
  src/latency.cpp
  src/log.cpp
  src/model_files.cpp
  src/pipeline.cpp
  src/playback.cpp
  src/plugin_catalog.cpp
  src/profiles.cpp
  src/recording.cpp
  src/settings.cpp
  src/spinnaker_source.cpp
  src/stages_face.cpp
  src/stages_fixed.cpp
  src/stages_glints.cpp
  src/stages_pupil.cpp
  src/stages_torsion.cpp
  src/calibration_eye.cpp
  src/calibration_ridge.cpp
  src/state.cpp
  src/synthetic.cpp
  src/thread_util.cpp
  src/tracker.cpp
  src/video_source.cpp)
add_library(openiris::core ALIAS openiris_core)

# The version and git commit (SPEC 5.1), refreshed at every build.
set(OI_VERSION_CPP ${CMAKE_CURRENT_BINARY_DIR}/version_info.cpp)
add_custom_target(openiris_version
  COMMAND ${CMAKE_COMMAND} -DSOURCE_DIR=${PROJECT_SOURCE_DIR} -DOUTPUT=${OI_VERSION_CPP}
          -DVERSION=${PROJECT_VERSION} -P ${PROJECT_SOURCE_DIR}/cmake/Version.cmake
  BYPRODUCTS ${OI_VERSION_CPP}
  COMMENT "Version ${PROJECT_VERSION} and git commit" VERBATIM)
target_sources(openiris_core PRIVATE ${OI_VERSION_CPP})
add_dependencies(openiris_core openiris_version)

target_include_directories(openiris_core PUBLIC include ${OI_GENERATED_DIR})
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

# Learned models through ONNX Runtime (PLUGINS-SPEC 16): SaccadeJS's eye network, which also needs
# OpenCV (resize, CLAHE). Without them the stage registers nothing.
target_sources(openiris_core PRIVATE src/stages_saccadejs.cpp)
if(OPENIRIS_HAVE_ONNXRUNTIME AND OPENIRIS_WITH_OPENCV AND OpenCV_FOUND)
  target_compile_definitions(openiris_core PRIVATE OPENIRIS_HAVE_ONNXRUNTIME)
  target_link_libraries(openiris_core PUBLIC onnxruntime::onnxruntime)
  if(NOT (TARGET opencv_dnn AND TARGET opencv_calib3d))  # else defined above, with face tracking
    target_compile_definitions(openiris_core PRIVATE OPENIRIS_MODELS_DIR="${PROJECT_SOURCE_DIR}/models")
  endif()
endif()

# FLIR / Teledyne cameras (spinnaker_source.cpp): only with the Spinnaker SDK installed, which is
# proprietary and needs a login to download. Without it the source says so when chosen.
option(OPENIRIS_WITH_SPINNAKER "Support FLIR cameras through the Spinnaker SDK, if it's installed" ON)
if(OPENIRIS_WITH_SPINNAKER)
  set(OPENIRIS_SPINNAKER_DIR "" CACHE PATH "Where the Spinnaker SDK is (if not in a usual place)")
  find_path(SPINNAKER_INCLUDE_DIR Spinnaker.h
    PATHS ${OPENIRIS_SPINNAKER_DIR}/include /usr/local/include/spinnaker /Applications/Spinnaker/include
          /opt/spinnaker/include "C:/Program Files/Teledyne/Spinnaker/include" "C:/Program Files/FLIR Systems/Spinnaker/include"
    NO_DEFAULT_PATH)
  find_library(SPINNAKER_LIBRARY NAMES Spinnaker Spinnaker_v140
    PATHS ${OPENIRIS_SPINNAKER_DIR}/lib /usr/local/lib /Applications/Spinnaker/lib /opt/spinnaker/lib
          "C:/Program Files/Teledyne/Spinnaker/lib64/vs2015" "C:/Program Files/FLIR Systems/Spinnaker/lib64/vs2015"
    NO_DEFAULT_PATH)
  if(SPINNAKER_INCLUDE_DIR AND SPINNAKER_LIBRARY)
    message(STATUS "Spinnaker SDK: ${SPINNAKER_LIBRARY}")
    target_compile_definitions(openiris_core PRIVATE OPENIRIS_HAVE_SPINNAKER)
    target_include_directories(openiris_core SYSTEM PRIVATE ${SPINNAKER_INCLUDE_DIR})
    target_link_libraries(openiris_core PUBLIC ${SPINNAKER_LIBRARY})
    # libSpinnaker finds its own GenApi libraries through the program's run-time search path.
    if(NOT WIN32)
      get_filename_component(_spin_lib_dir ${SPINNAKER_LIBRARY} DIRECTORY)
      target_link_options(openiris_core PUBLIC "LINKER:-rpath,${_spin_lib_dir}")
    endif()
  else()
    message(STATUS "Spinnaker SDK not found: no FLIR camera support")
  endif()
endif()
