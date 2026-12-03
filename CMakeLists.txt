cmake_minimum_required(VERSION 3.24)
# A library that several of our libraries link (the core) goes on a program's link line once, where
# the linker allows it, instead of once per library: Apple's linker warned "ignoring duplicate
# libraries" (CMake 3.29 and 3.31; older CMake ignores this).
foreach(_policy CMP0156 CMP0179)
  if(POLICY ${_policy})
    cmake_policy(SET ${_policy} NEW)
  endif()
endforeach()

project(OpenIris2 VERSION 0.2.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
# Nothing of ours is exported but the core's functions, for the plugins (src/core/CMakeLists.txt),
# and the plugins' two entry points (openiris/plugin.hpp).
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)
# The core is a shared library, and plugins are modules: everything linked into them must be.
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# Visual Studio's generator compiles a target's files one at a time unless asked: /MP compiles them
# in parallel, a compiler per processor, ours and the downloaded dependencies' (docs/building.md,
# "Windows"). Ninja schedules every file itself.
if(MSVC AND CMAKE_GENERATOR MATCHES "^Visual Studio")
  add_compile_options($<$<COMPILE_LANGUAGE:C,CXX>:/MP>)
endif()

option(OPENIRIS_BUILD_APP "Build the user interface (needs OpenGL)" ON)
option(OPENIRIS_BUILD_TESTS "Build the tests" ON)
option(OPENIRIS_WITH_OPENCV "Enable video file sources through OpenCV, if OpenCV is found" ON)
option(OPENIRIS_WITH_LSL "Build openiris2-lsl, the Lab Streaming Layer bridge (downloads liblsl)" ON)
option(OPENIRIS_BUILTIN_PLUGINS "Build the plugins into the core instead of as modules loaded at start-up (PLUGINS-SPEC 17.2)" OFF)

include(cmake/Dependencies.cmake)
include(cmake/Embed.cmake)

# Every program (the app, the tools, the tests) goes in build/bin, not in a copy of the source tree.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

# Every plugin module; the programs depend on it, so building one builds the modules it loads.
add_custom_target(openiris_plugins)
# How a plugin is built, here and outside OpenIris 2 with the plugin SDK (PLUGINS-SPEC 22.2), with
# what it builds against here; and the warnings for our own targets.
if(APPLE)
  set(OPENIRIS2_MODULE_SUFFIX .dylib)  # what the loader looks for (plugin_loader.cpp)
elseif(WIN32)
  set(OPENIRIS2_MODULE_SUFFIX .dll)
else()
  set(OPENIRIS2_MODULE_SUFFIX .so)
endif()
# Where the modules go: next to the programs (bin/<config>/plugins with Visual Studio).
get_property(_oi_multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(_oi_multi_config)
  set(OPENIRIS2_PLUGIN_OUTPUT_DIR ${CMAKE_BINARY_DIR}/bin/$<CONFIG>/plugins)
else()
  set(OPENIRIS2_PLUGIN_OUTPUT_DIR ${CMAKE_BINARY_DIR}/bin/plugins)
endif()
set(OPENIRIS2_CORE openiris_core)
set(OPENIRIS2_CORE_API openiris_core_api)
set(OPENIRIS2_OUTPUTS_GEN openiris_outputs_gen)
include(cmake/OpenIris2Plugin.cmake)
add_subdirectory(src/core)
add_subdirectory(plugins)
add_subdirectory(src/remote)
add_subdirectory(src/client)
add_subdirectory(src/tools)

if(OPENIRIS_BUILD_APP)
  add_subdirectory(src/app)
endif()

# `cmake --install` and `package`: a copy that runs on another computer (docs/building.md).
include(cmake/Package.cmake)
# The plugin SDK, for plugins built outside OpenIris 2 (PLUGINS-SPEC 22.2): the component OpenIris2_sdk.
include(cmake/Sdk.cmake)

if(OPENIRIS_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()

foreach(_program openiris2 openiris2-bench openiris2-process openiris2-serve openiris2-convert openiris2-latency
                 openiris2-webcam openiris_tests)
  if(TARGET ${_program})
    add_dependencies(${_program} openiris_plugins)
  endif()
endforeach()
