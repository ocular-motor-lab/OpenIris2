add_executable(openiris_tests
  test_frame.cpp
  test_settings.cpp
  test_state_commands.cpp
  test_pupil.cpp
  test_profiles.cpp
  test_recording.cpp
  test_tracker.cpp)
target_link_libraries(openiris_tests PRIVATE openiris::core openiris_warnings Catch2::Catch2WithMain)

include(${catch2_SOURCE_DIR}/extras/Catch.cmake)
catch_discover_tests(openiris_tests)
