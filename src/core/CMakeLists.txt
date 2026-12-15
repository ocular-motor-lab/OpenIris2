# Output types (PLUGINS-SPEC 3.10, 11.1): the definition files in docs/outputs become C++ structs,
# generated at build time by a small tool built first. Other libraries of definitions can be added
# to OPENIRIS_OUTPUT_DEFINITION_DIRS: compiled into the core, so each one's family must be one the
# core declares (core_families(), families.hpp), or the catalog refuses it when the program starts
# (PLUGINS-SPEC 25.7).
set(OPENIRIS_OUTPUT_DEFINITION_DIRS ${PROJECT_SOURCE_DIR}/docs/outputs CACHE STRING
  "Folders of output definition files (JSON) to generate C++ types from")
add_executable(openiris_outputs_gen gen/outputs_gen.cpp)
target_link_libraries(openiris_outputs_gen PRIVATE nlohmann_json::nlohmann_json openiris_warnings)
# A plugin's own outputs (plugins/<name>/outputs) are generated with the plugin and registered when
# it loads (PLUGINS-SPEC 18.10, oi_add_plugin in plugins/CMakeLists.txt), not compiled in here.
set(OI_OUTPUT_DIRS ${OPENIRIS_OUTPUT_DEFINITION_DIRS})
set(OI_DEFINITION_FILES)
foreach(dir IN LISTS OI_OUTPUT_DIRS)
  file(GLOB_RECURSE _defs CONFIGURE_DEPENDS ${dir}/*.json)
  list(APPEND OI_DEFINITION_FILES ${_defs})
endforeach()
set(OI_GENERATED_DIR ${CMAKE_CURRENT_BINARY_DIR}/generated)
set(OPENIRIS2_GENERATED_DIR ${OI_GENERATED_DIR} PARENT_SCOPE)  # for the SDK (cmake/Sdk.cmake)
add_custom_command(
  OUTPUT ${OI_GENERATED_DIR}/openiris/outputs.hpp ${OI_GENERATED_DIR}/outputs.cpp
  COMMAND openiris_outputs_gen ${OI_GENERATED_DIR}/openiris/outputs.hpp ${OI_GENERATED_DIR}/outputs.cpp
          openiris/outputs.hpp oi_core_output_definitions ${OI_OUTPUT_DIRS}
  DEPENDS openiris_outputs_gen ${OI_DEFINITION_FILES}
  COMMENT "Generating output types from the definition files"
  VERBATIM)

# The same definitions as JSON, for outputs.describe (an interface on another computer reads them
# from the engine, ENGINE-SPEC 5.7).
oi_embed_output_definitions(${OI_GENERATED_DIR}/output_definitions_data.h output_definitions_json
  ${OI_OUTPUT_DIRS})

# The core (PLUGINS-SPEC 17.1): a shared library that the programs and the plugin modules share, or
# static when the plugins are built into it (OPENIRIS_BUILTIN_PLUGINS).
if(OPENIRIS_BUILTIN_PLUGINS)
  set(OI_CORE_LIBRARY_TYPE STATIC)
else()
  set(OI_CORE_LIBRARY_TYPE SHARED)
endif()
add_library(openiris_core ${OI_CORE_LIBRARY_TYPE}
  ${OI_GENERATED_DIR}/outputs.cpp
  output/output_definitions.cpp
  output/monitor.cpp
  output/sample_codec.cpp
  output/output_store.cpp
  engine/analysis.cpp
  config/app_folders.cpp
  calibration/calibration.cpp
  sources/camera_video.cpp
  engine/commands.cpp
  base/frame.cpp
  base/frameset.cpp
  base/rotated_square.cpp
  engine/latency.cpp
  base/log.cpp
  engine/lookahead.cpp
  config/model_files.cpp
  engine/past.cpp
  engine/pipeline.cpp
  calibration/prior_fit.cpp
  engine/step_image.cpp
  engine/step_timing.cpp
  engine/debug_image.cpp
  recording/playback.cpp
  recording/inspect.cpp
  plugins/component_catalog.cpp
  plugins/families.cpp
  plugins/plugin_loader.cpp
  config/profiles.cpp
  calibration/regression.cpp
  eye_model/rig.cpp
  recording/recording.cpp
  sources/rendered_eye.cpp
  config/settings.cpp
  config/standard_settings.cpp
  eye_model/slip.cpp
  stages/smoothing.cpp
  stages/stages_glints.cpp
  stages/stages_p4.cpp
  stages/stages_eyelids.cpp
  stages/stages_pupil.cpp
  stages/pupil_shape.cpp
  stages/stages_torsion.cpp
  stages/iris_pattern.cpp
  calibration/iris_fit.cpp
  stages/iris_limbus.cpp
  stages/cameras.cpp
  stages/dot_grid.cpp
  calibration/calibration_runs.cpp
  eye_model/eye_optics.cpp
  eye_model/eye_surfaces.cpp
  eye_model/eye_trace.cpp
  eye_model/eye_purkinje.cpp
  eye_model/eye_portrait.cpp
  stages/glint_find.cpp
  stages/glint_pattern.cpp
  stages/glint_search.cpp
  calibration/calibration_background.cpp
  eye_model/eye_population.cpp
  eye_model/eye_places.cpp
  eye_model/eye_image.cpp
  eye_model/eye_model.cpp
  eye_model/eye_model_fit.cpp
  eye_model/eye_projection.cpp
  eye_model/eye_shape.cpp
  eye_model/eye_view.cpp
  eye_model/globe.cpp
  eye_model/calibration_eye.cpp
  eye_model/eye_p4.cpp
  eye_model/gaze_second_stage.cpp
  stages/stages_head.cpp
  calibration/calibration_regression.cpp
  calibration/calibration_file.cpp
  calibration/calibration_estimate.cpp
  stages/stages_slip_estimator.cpp
  calibration/fixations.cpp
  calibration/targets_file.cpp
  engine/state.cpp
  engine/steps.cpp
  sources/simulated_subject.cpp
  plugins/source_registry.cpp
  sources/synthetic.cpp
  base/thread_util.cpp
  sources/standard_cameras.cpp
  engine/tracker.cpp
  sources/video_source.cpp)
add_library(openiris::core ALIAS openiris_core)
# The core's profiles (profiles/, PLUGINS-SPEC 22.4), one file each, compiled in as
# oi_plugin_profiles_core() the way a plugin's are.
openiris2_plugin_profiles(openiris_core core ${CMAKE_CURRENT_SOURCE_DIR}/profiles _oi_core_profiles)

# The version and git commit (SPEC 5.1), refreshed at every build; the same build id for plugins.
set(OI_VERSION_CPP ${CMAKE_CURRENT_BINARY_DIR}/version_info.cpp)
add_custom_target(openiris_version
  COMMAND ${CMAKE_COMMAND} -DSOURCE_DIR=${PROJECT_SOURCE_DIR} -DOUTPUT=${OI_VERSION_CPP}
          -DHEADER=${OI_GENERATED_DIR}/openiris/build_id.h
          -DVERSION=${PROJECT_VERSION} -P ${PROJECT_SOURCE_DIR}/cmake/Version.cmake
  BYPRODUCTS ${OI_VERSION_CPP} ${OI_GENERATED_DIR}/openiris/build_id.h
  COMMENT "Version ${PROJECT_VERSION} and git commit" VERBATIM)
target_sources(openiris_core PRIVATE ${OI_VERSION_CPP})

# The core's fingerprint, which a plugin module must match (PLUGINS-SPEC 17.4), refreshed at every
# build from the headers.
add_custom_target(openiris_core_abi
  COMMAND ${CMAKE_COMMAND} -DHEADERS=${CMAKE_CURRENT_SOURCE_DIR}/include/interface/openiris
          -DGENERATED=${OI_GENERATED_DIR}/openiris/outputs.hpp
          -DOUTPUT=${OI_GENERATED_DIR}/openiris/core_abi.h -P ${PROJECT_SOURCE_DIR}/cmake/CoreAbi.cmake
  BYPRODUCTS ${OI_GENERATED_DIR}/openiris/core_abi.h
  DEPENDS ${OI_GENERATED_DIR}/openiris/outputs.hpp
  COMMENT "The core's fingerprint, for plugins" VERBATIM)

# The headers are in three folders, each with the openiris/ prefix, so no #include names its folder (D576):
#   include/interface   what a plugin may include (PLUGINS-SPEC 22.2): carried by the SDK, hashed by the fingerprint
#   include/engine      what a program that runs the engine or a test of a plugin includes (tracker.hpp…): carried, not hashed
#   include/internal    the core's own: not carried
# What a plugin compiles against, without linking the core (the plugins built into it can't link it): the interface alone.
add_library(openiris_core_api INTERFACE)
target_include_directories(openiris_core_api INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/include/interface ${OI_GENERATED_DIR})
find_package(Threads REQUIRED)
target_link_libraries(openiris_core_api INTERFACE nlohmann_json::nlohmann_json Threads::Threads)
add_custom_target(openiris_generated DEPENDS ${OI_GENERATED_DIR}/openiris/outputs.hpp)
add_dependencies(openiris_generated openiris_version openiris_core_abi)
add_dependencies(openiris_core openiris_generated)

target_link_libraries(openiris_core
  PUBLIC openiris_core_api
  PRIVATE openiris_zstd openiris_warnings)
# The programs, the tests and the core itself see all three folders.
target_include_directories(openiris_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include/engine ${CMAKE_CURRENT_SOURCE_DIR}/include/internal)
if(OPENIRIS_BUILTIN_PLUGINS)
  target_compile_definitions(openiris_core PRIVATE OPENIRIS_BUILTIN_PLUGINS)
else()
  # Every function of the core is there for the plugins: exported on Windows too, without a macro
  # on each class (PLUGINS-SPEC 17.9). Global variables would need OI_CORE_API; there are none.
  set_target_properties(openiris_core PROPERTIES
    CXX_VISIBILITY_PRESET default
    VISIBILITY_INLINES_HIDDEN OFF
    WINDOWS_EXPORT_ALL_SYMBOLS ON)
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    # Calls inside the core (the live path) stay direct, as in a static library.
    target_link_options(openiris_core PRIVATE "LINKER:-Bsymbolic-functions")
    if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
      target_compile_options(openiris_core PRIVATE -fno-semantic-interposition)
    endif()
  endif()
endif()

# The models of every plugin are found through one lookup (app_folders.cpp, PLUGINS-SPEC 17.6);
# its last resort is the source tree's models folder, only on the computer it was built on.
# And the eye model database (populations/, PLUGINS-SPEC 8.5.4): found the same way. Likewise the
# sample videos: the source tree's sample-videos (video_source.cpp), on that computer.
target_compile_definitions(openiris_core PRIVATE
  OPENIRIS_MODELS_DIR="${PROJECT_SOURCE_DIR}/models"
  OPENIRIS_POPULATIONS_DIR="${PROJECT_SOURCE_DIR}/populations"
  OPENIRIS_SOURCE_DIR="${PROJECT_SOURCE_DIR}")

if(OPENIRIS_WITH_OPENCV AND OpenCV_FOUND)
  target_compile_definitions(openiris_core PRIVATE OPENIRIS_HAVE_OPENCV)
  target_include_directories(openiris_core PRIVATE ${OpenCV_INCLUDE_DIRS})
  target_link_libraries(openiris_core PRIVATE ${OpenCV_LIBS})
  if(WIN32)
    # OpenCV's DLLs next to the programs, so they run from the build folder without OpenCV on PATH:
    # the ones the core links, and the FFmpeg plugin OpenCV loads by name to read videos.
    list(GET OpenCV_LIBS 0 _ocv_first)
    get_target_property(_ocv_dll ${_ocv_first} IMPORTED_LOCATION_RELEASE)
    if(_ocv_dll)
      get_filename_component(_ocv_bin ${_ocv_dll} DIRECTORY)
      file(GLOB _ocv_ffmpeg ${_ocv_bin}/opencv_videoio_ffmpeg*.dll)
    endif()
    add_custom_command(TARGET openiris_core POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_RUNTIME_DLLS:openiris_core> ${_ocv_ffmpeg}
              $<TARGET_FILE_DIR:openiris_core>
      COMMAND_EXPAND_LISTS)
  endif()
endif()

if(WIN32)
  target_link_libraries(openiris_core PRIVATE winmm)
endif()

if(APPLE)
  # The camera permission dialog and the standard cameras' backend (sources/camera_permission_mac.mm, camera_standard_mac.mm), the Objective-C++ files. No project language is
  # added (enabling OBJCXX makes GLFW's .m files build as C++): the file is a C++ one compiled as Objective-C++, only here;
  # the other platforms and the plugin SDK are untouched.
  target_sources(openiris_core PRIVATE sources/camera_permission_mac.mm sources/camera_standard_mac.mm sources/camera_uvc_mac.cpp)
  set_source_files_properties(sources/camera_permission_mac.mm sources/camera_standard_mac.mm PROPERTIES LANGUAGE CXX COMPILE_OPTIONS "-x;objective-c++;-fobjc-arc")
  target_link_libraries(openiris_core PRIVATE "-framework AVFoundation" "-framework Foundation" "-framework CoreMedia" "-framework CoreVideo" "-framework IOKit" "-framework CoreFoundation")
elseif(WIN32)
  # The standard cameras' backend on Windows: Media Foundation (sources/camera_standard_windows.cpp).
  target_sources(openiris_core PRIVATE sources/camera_standard_windows.cpp)
  target_link_libraries(openiris_core PRIVATE mf mfplat mfreadwrite mfuuid ole32)
else()
  target_sources(openiris_core PRIVATE sources/camera_standard_other.cpp)
endif()
