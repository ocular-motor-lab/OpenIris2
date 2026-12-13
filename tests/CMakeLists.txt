add_executable(openiris_tests
  test_environment.cpp
  test_analysis.cpp
  test_calibration.cpp
  test_program_targets.cpp
  test_camera_video.cpp
  test_client.cpp
  test_color.cpp
  test_engine.cpp
  test_eye_3d.cpp
  test_eye_model.cpp
  test_second_stage.cpp
  test_eyelids.cpp
  test_fixations.cpp
  test_targets_file.cpp
  test_axes.cpp
  test_conventions.cpp
  test_frame.cpp
  test_trace_time.cpp
  test_set_time.cpp
  test_fixtures.cpp
  test_frameset_stages.cpp
  test_gaze_regression.cpp
  test_calibration_file.cpp
  test_golden.cpp
  test_interfaces.cpp
  test_log.cpp
  test_model_files.cpp
  test_latency.cpp
  test_output_store.cpp
  test_parallax.cpp
  test_past.cpp
  test_lookahead.cpp
  test_step_timing.cpp
  test_playback.cpp
  test_sample_codec.cpp
  test_simulated_subject.cpp
  test_settings.cpp
  test_slip.cpp
  test_drift_correction.cpp
  test_shm.cpp
  test_shm_c.c
  test_state_commands.cpp
  test_component_catalog.cpp
  test_names.cpp
  test_debug_images.cpp
  test_plugins.cpp
  test_inspect.cpp
  test_plugins_on.cpp
  test_pupil.cpp
  test_pupil_shape.cpp
  test_pupil_shape_rendered.cpp
  test_pupil_rendered.cpp
  test_profiles.cpp
  test_recording.cpp
  test_camera_report.cpp
  test_standard_settings.cpp
  test_regression.cpp
  test_rendered_eye.cpp
  test_eye_surfaces.cpp
  test_eye_purkinje.cpp
  test_eye_conic.cpp
  test_eye_portrait.cpp
  test_purkinje.cpp
  test_p4.cpp
  test_calibration_background.cpp
  test_rendered_eyelids.cpp
  test_eye_by_hand.cpp
  test_eye_region.cpp
  test_glint_pattern.cpp
  test_iris_limbus.cpp
  test_cameras.cpp
  test_camera_target.cpp
  test_standard_cameras.cpp
  test_rig.cpp
  test_rig_cameras.cpp
  test_remote.cpp
  test_remote_client.cpp
  test_tracker.cpp
  test_torsion_real.cpp
  test_iris_fit.cpp
  test_video.cpp)
target_link_libraries(openiris_tests PRIVATE openiris::core openiris::remote openiris::client openiris_asio openiris_zstd openiris_warnings
  Catch2::Catch2WithMain)
# OpenCV writes the color video test_color.cpp plays.
if(OPENIRIS_WITH_OPENCV AND OpenCV_FOUND)
  target_compile_definitions(openiris_tests PRIVATE OPENIRIS_TEST_HAVE_OPENCV)
  target_include_directories(openiris_tests PRIVATE ${OpenCV_INCLUDE_DIRS})
  target_link_libraries(openiris_tests PRIVATE ${OpenCV_LIBS})
endif()

# The plugins' own tests (plugins/<name>/tests), with the plugins' code linked in so they can test
# its pieces; the plugins themselves are loaded as modules, as in the programs (PLUGINS-SPEC 17).
get_property(_plugin_tests GLOBAL PROPERTY OI_PLUGIN_TESTS)
target_sources(openiris_tests PRIVATE ${_plugin_tests})
get_property(_plugin_libraries GLOBAL PROPERTY OI_PLUGIN_OBJECT_LIBRARIES)
target_link_libraries(openiris_tests PRIVATE ${_plugin_libraries})
add_subdirectory(plugins)
if(TARGET oi_plugin_spinnaker)
  target_compile_definitions(openiris_tests PRIVATE OPENIRIS_TEST_HAVE_SPINNAKER)
endif()
if(TARGET openiris_test_plugins)
  add_dependencies(openiris_tests openiris_test_plugins)
  # Multi-config generators (Visual Studio, Xcode) put each configuration's modules in a folder of
  # its own (modules/Release, modules/Debug): the tests look in theirs.
  get_property(_multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
  if(_multi_config)
    set(_test_modules "${OI_TEST_PLUGINS_DIR}/$<CONFIG>")
  else()
    set(_test_modules "${OI_TEST_PLUGINS_DIR}")
  endif()
  target_compile_definitions(openiris_tests PRIVATE OPENIRIS_TEST_PLUGINS_DIR="${_test_modules}"
    OPENIRIS_MODULE_SUFFIX="${OPENIRIS2_MODULE_SUFFIX}")
endif()

# The plugins' tests share the tests' own headers (rendered_support.hpp, rig_support.hpp).
target_include_directories(openiris_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(openiris_tests PRIVATE OPENIRIS_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
  OPENIRIS_TESTS_EXE="$<TARGET_FILE:openiris_tests>"  # a test starts it again (test_plugins_on.cpp)
  OPENIRIS_OUTPUTS_GEN="$<TARGET_FILE:openiris_outputs_gen>")  # the fixtures' output definition files go through it (test_fixtures.cpp)
add_dependencies(openiris_tests openiris_outputs_gen)

# The plugin SDK (PLUGINS-SPEC 22.2): installed, moved, and a plugin outside this build (tests/kit)
# built against it and loaded. Not when the plugins are built in (there's no SDK then), nor without
# ONNX Runtime (the example runs a network).
if(NOT OPENIRIS_BUILTIN_PLUGINS AND OPENIRIS_HAVE_ONNXRUNTIME)
  add_test(NAME "plugin kit: a plugin built outside OpenIris 2 against the installed SDK loads and runs"
           COMMAND ${CMAKE_COMMAND} -DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}/kit -DBUILD=${CMAKE_CURRENT_BINARY_DIR}/kit
                   -DFROM=${CMAKE_BINARY_DIR} -DREPO=${CMAKE_SOURCE_DIR} -DSDK=${CMAKE_CURRENT_BINARY_DIR}/kit-sdk
                   "-DGENERATOR=${CMAKE_GENERATOR}" "-DPLATFORM=${CMAKE_GENERATOR_PLATFORM}"
                   "-DMAKE_PROGRAM=${CMAKE_MAKE_PROGRAM}" -DCXX=${CMAKE_CXX_COMPILER} -DCONFIG=$<CONFIG>
                   -P ${CMAKE_CURRENT_SOURCE_DIR}/kit/run.cmake)
  set_tests_properties("plugin kit: a plugin built outside OpenIris 2 against the installed SDK loads and runs"
                       PROPERTIES LABELS full)
endif()

find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_Interpreter_FOUND)
  target_compile_definitions(openiris_tests PRIVATE
    OPENIRIS_TEST_PYTHON="${Python3_EXECUTABLE}"
    OPENIRIS_PYTHON_CLIENT_DIR="${CMAKE_SOURCE_DIR}/clients/python")
endif()

# The layers of the core's headers (src/core/include/{interface,engine,internal}, D576): an interface header includes only
# interface ones, an engine one no internal one, and the plugins of this repository include only the interface's.
if(Python3_Interpreter_FOUND)
  add_test(NAME "header layers: the interface includes only itself and the plugins use only it"
           COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/check-public-headers.py)
  set_tests_properties("header layers: the interface includes only itself and the plugins use only it" PROPERTIES LABELS quick)
endif()

# The manual (docs/manual): its reference pages are made from the engine's own declarations and must
# be current; the names it uses must exist; every example in it runs, against an engine of its own
# (scripts/manual.py). Serial: the examples use the shared-memory channel's default name, and the
# engines they start should not compete with the other tests for the machine.
if(Python3_Interpreter_FOUND)
  foreach(_step "check|the reference is current, the names and rules hold, the links lead somewhere"
                "examples|every example of every page runs"
                "media --check|the media follow their rules")
    string(REPLACE "|" ";" _step "${_step}")
    list(GET _step 0 _what)
    list(GET _step 1 _title)
    separate_arguments(_what)
    add_test(NAME "manual: ${_title}"
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/manual.py ${_what}
                     --serve $<TARGET_FILE:openiris2-serve>)
    set(_label quick)
    if(_what STREQUAL "examples")
      set(_label full)  # starts an engine and runs every example: 20 s
    endif()
    set_tests_properties("manual: ${_title}" PROPERTIES RUN_SERIAL TRUE TIMEOUT 600 LABELS ${_label})
  endforeach()

  # The other-eyes plugin's profiles are what make_profiles.py writes (#134): it runs into a scratch folder and the result is compared with the
  # committed profiles. Nothing is written into the source tree; no engine is started.
  add_test(NAME "other_eyes: make_profiles.py writes the committed profiles"
           COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_SOURCE_DIR}/plugins/other_eyes/tests/test_make_profiles.py)
  set_tests_properties("other_eyes: make_profiles.py writes the committed profiles" PROPERTIES LABELS quick)

  # The live channels' fixtures (tests/fixtures/channels, #138): what each release's engine sent over JSON-RPC, UDP and shared memory,
  # replayed against an engine of this build (scripts/channel_fixtures.py). Each engine has its own home folder, ports and
  # shared-memory name, so these run beside the other tests. The calibration transcript runs a calibration (about 12 s): full.
  add_test(NAME "channels: a stable reply, notification, datagram and the shared memory keep what each release sent"
           COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/channel_fixtures.py check
                   --serve $<TARGET_FILE:openiris2-serve>)
  set_tests_properties("channels: a stable reply, notification, datagram and the shared memory keep what each release sent"
                       PROPERTIES TIMEOUT 300 LABELS quick)
  add_test(NAME "channels: the replies of a calibration run keep what each release sent"
           COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/channel_fixtures.py check --full
                   --serve $<TARGET_FILE:openiris2-serve>)
  set_tests_properties("channels: the replies of a calibration run keep what each release sent"
                       PROPERTIES TIMEOUT 600 LABELS full)

  # The MATLAB client's tests (clients/matlab/test_*.m), against an engine of their own. Where MATLAB is not installed
  # the script says so and exits 77, which ctest reports as skipped: a test MATLAB did not run is never one it passed.
  # Real Psychtoolbox is not needed, and not tried (stand-ins in clients/matlab/test/fake_psychtoolbox).
  add_test(NAME "matlab: the client follows a calibration its program draws, and the older client test"
           COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/matlab_tests.py
                   --serve $<TARGET_FILE:openiris2-serve>)
  set_tests_properties("matlab: the client follows a calibration its program draws, and the older client test"
                       PROPERTIES RUN_SERIAL TRUE TIMEOUT 600 LABELS full SKIP_RETURN_CODE 77)
endif()

include(${catch2_SOURCE_DIR}/extras/Catch.cmake)
# Two kinds of tests run alone (CTest gives each all the parallel level it runs at): those on the
# rendered eyes, which ray trace on every core, and those that run in real time ([realtime]: frames
# per second, a calibration's timing), which would measure how busy the machine is beside the
# others rather than the code. ("[.timing]" is a hidden benchmark's tag, not these.)
#
# The quick set, the label `quick`, is what to run before every commit (`ctest -L quick -j8`): every
# test that is neither one of those two kinds nor tagged [slow] (over about 3 s on its own). `ctest`
# without a label runs every test; the ones that are not quick are labeled `full`.
catch_discover_tests(openiris_tests TEST_SPEC "~[rendered]~[realtime]~[slow]" TEST_LIST openiris_quick_tests PROPERTIES LABELS quick)
catch_discover_tests(openiris_tests TEST_SPEC "[slow]~[rendered]~[realtime]" TEST_LIST openiris_slow_tests PROPERTIES LABELS full)
catch_discover_tests(openiris_tests TEST_SPEC "[rendered],[realtime]" TEST_LIST openiris_alone_tests PROPERTIES PROCESSORS 64 LABELS full)

if(OPENIRIS_WITH_LSL)
  # A separate program: liblsl can't share one with the engine's networking.
  add_executable(openiris_lsl_tests test_lsl_bridge.cpp)
  target_link_libraries(openiris_lsl_tests PRIVATE openiris_lsl_bridge Catch2::Catch2WithMain)
  catch_discover_tests(openiris_lsl_tests)
endif()
