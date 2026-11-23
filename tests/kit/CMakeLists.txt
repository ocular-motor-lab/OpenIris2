# An example plugin built outside OpenIris 2 with its plugin kit (PLUGINS-SPEC 22.2): not part of
# OpenIris 2's build. The test "plugin kit: …" (tests/CMakeLists.txt, run.cmake) configures and
# builds it against the build being tested, then runs kit_check, which loads its module. A plugin
# of a lab's own, in its own repository, is built the same way:
#
#   cmake -S <its folder> -B <its build> -DOpenIris2_DIR=<OpenIris 2's build folder>
cmake_minimum_required(VERSION 3.24)
project(OpenIris2KitExample VERSION 1.0.0 LANGUAGES CXX)

find_package(OpenIris2 REQUIRED)

# The module openiris-kit_example, with its outputs/ and profiles/ folders.
openiris2_add_plugin(kit_example
  DESCRIPTION "The plugin kit's example: one eye step writing its own output, and a profile"
  ENTRY plugin.cpp
  SOURCES example_stage.cpp
  INCLUDE_DIRECTORIES ${CMAKE_CURRENT_SOURCE_DIR})

# The check: links the plugin's code, to read its output's type, and loads its module.
add_executable(kit_check kit_check.cpp)
target_link_libraries(kit_check PRIVATE oi_plugin_kit_example OpenIris2::core)
target_compile_definitions(kit_check PRIVATE KIT_PLUGINS_DIR="$<TARGET_FILE_DIR:openiris-kit_example>")
set_target_properties(kit_check PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin$<0:>)  # one folder, any configuration
if(WIN32)  # no rpath on Windows: the core's DLL beside the check (the app has its own beside it)
  add_custom_command(TARGET kit_check POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_RUNTIME_DLLS:kit_check> $<TARGET_FILE_DIR:kit_check>
    COMMAND_EXPAND_LISTS)
endif()
