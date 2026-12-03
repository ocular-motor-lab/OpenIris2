# The example plugin of OpenIris 2's SDK: the folder an author copies to start a plugin (share/openiris2/example
# in the SDK), and what OpenIris 2's own test of the SDK builds (tests/kit). Build it with the SDK of the
# OpenIris 2 it is for:
#
#   cmake -S <this folder> -B build -DCMAKE_PREFIX_PATH=<the SDK>
#   cmake --build build
#   cmake --install build          # into the user's plugins folder: Settings, Plugins shows it
cmake_minimum_required(VERSION 3.24)
project(OpenIris2KitExample VERSION 1.0.0 LANGUAGES CXX)

find_package(OpenIris2 REQUIRED)
if(NOT TARGET OpenIris2::onnxruntime)
  message(FATAL_ERROR "this example runs a network: it needs an OpenIris 2 SDK with ONNX Runtime")
endif()

# The module openiris-kit_example, with its outputs/ and profiles/ folders, and its models/ folder
# when it is installed.
openiris2_add_plugin(kit_example
  DESCRIPTION "The SDK's example: two steps writing their own outputs, one running a network, and a profile"
  ENTRY plugin.cpp
  SOURCES example_stage.cpp model_stage.cpp
  LIBRARIES OpenIris2::onnxruntime
  INCLUDE_DIRECTORIES ${CMAKE_CURRENT_SOURCE_DIR})
