cmake_minimum_required(VERSION 3.24)
# A library that several of our libraries link (the core) goes on a program's link line once, where
# the linker allows it, instead of once per library: Apple's linker warned "ignoring duplicate
# libraries" (CMake 3.29 and 3.31; older CMake ignores this).
foreach(_policy CMP0156 CMP0179)
  if(POLICY ${_policy})
    cmake_policy(SET ${_policy} NEW)
  endif()
endforeach()

project(OpenIris2 VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
# Nothing of ours is exported (static libraries and programs).
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(OPENIRIS_BUILD_APP "Build the user interface (needs OpenGL)" ON)
option(OPENIRIS_BUILD_TESTS "Build the tests" ON)
option(OPENIRIS_WITH_OPENCV "Enable video file sources through OpenCV, if OpenCV is found" ON)
option(OPENIRIS_WITH_LSL "Build openiris2-lsl, the Lab Streaming Layer bridge (downloads liblsl)" ON)

include(cmake/Dependencies.cmake)
include(cmake/Embed.cmake)

# Warnings, for our own targets only.
add_library(openiris_warnings INTERFACE)
if(MSVC)
  target_compile_options(openiris_warnings INTERFACE /W4 /permissive- /utf-8)
else()
  target_compile_options(openiris_warnings INTERFACE -Wall -Wextra -Wpedantic -Wshadow -Wno-unused-parameter)
endif()

# Every program (the app, the tools, the tests) goes in build/bin, not in a copy of the source tree.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

add_subdirectory(src/core)
add_subdirectory(src/remote)
add_subdirectory(src/client)
add_subdirectory(src/tools)

if(OPENIRIS_BUILD_APP)
  add_subdirectory(src/app)
endif()

if(OPENIRIS_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()
