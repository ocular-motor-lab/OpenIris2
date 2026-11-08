cmake_minimum_required(VERSION 3.24)

project(OpenIris2 VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(OPENIRIS_BUILD_APP "Build the user interface (needs OpenGL)" ON)
option(OPENIRIS_BUILD_TESTS "Build the tests" ON)
option(OPENIRIS_WITH_OPENCV "Enable video file sources through OpenCV, if OpenCV is found" ON)

include(cmake/Dependencies.cmake)

# Warnings, for our own targets only.
add_library(openiris_warnings INTERFACE)
if(MSVC)
  target_compile_options(openiris_warnings INTERFACE /W4 /permissive- /utf-8)
else()
  target_compile_options(openiris_warnings INTERFACE -Wall -Wextra -Wpedantic -Wshadow -Wno-unused-parameter)
endif()

add_subdirectory(src/core)
add_subdirectory(src/remote)
add_subdirectory(src/tools)

if(OPENIRIS_BUILD_APP)
  add_subdirectory(src/app)
endif()

if(OPENIRIS_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()
