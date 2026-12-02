# The spinnaker plugin: Teledyne cameras (one, or several triggered together) through Teledyne's
# Spinnaker SDK, which is proprietary and needs a login to download. Built only where the SDK is
# installed; on a computer without it the module doesn't load, and the log says so. How the cameras
# are arranged (spinnaker_plan.hpp) and how the whole sensor is taken in tiles (spinnaker_scan.hpp) need no SDK: their tests run on every
# computer.
set_property(GLOBAL APPEND PROPERTY OI_PLUGIN_TESTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_spinnaker_plan.cpp
                                                    ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_spinnaker_scan.cpp)
set(OPENIRIS_SPINNAKER_DIR "" CACHE PATH "Where the Spinnaker SDK is (if not in a usual place)")
find_path(SPINNAKER_INCLUDE_DIR Spinnaker.h
  PATHS ${OPENIRIS_SPINNAKER_DIR}/include /usr/local/include/spinnaker /Applications/Spinnaker/include
        /opt/spinnaker/include "C:/Program Files/Teledyne/Spinnaker/include" "C:/Program Files/FLIR Systems/Spinnaker/include"
  NO_DEFAULT_PATH)
find_library(SPINNAKER_LIBRARY NAMES Spinnaker Spinnaker_v140
  PATHS ${OPENIRIS_SPINNAKER_DIR}/lib /usr/local/lib /Applications/Spinnaker/lib /opt/spinnaker/lib
        "C:/Program Files/Teledyne/Spinnaker/lib64/vs2015" "C:/Program Files/FLIR Systems/Spinnaker/lib64/vs2015"
  NO_DEFAULT_PATH)
if(NOT (SPINNAKER_INCLUDE_DIR AND SPINNAKER_LIBRARY))
  message(STATUS "OpenIris 2: Spinnaker SDK not found, no spinnaker plugin (Teledyne cameras)")
  return()
endif()
message(STATUS "OpenIris 2: Spinnaker SDK found (${SPINNAKER_LIBRARY}), spinnaker plugin")

add_library(openiris_spinnaker_sdk INTERFACE)
target_include_directories(openiris_spinnaker_sdk SYSTEM INTERFACE ${SPINNAKER_INCLUDE_DIR})
target_link_libraries(openiris_spinnaker_sdk INTERFACE ${SPINNAKER_LIBRARY})
if(WIN32)
  # Spinnaker.h includes windows.h, whose min/max macros break std::min/std::max.
  target_compile_definitions(openiris_spinnaker_sdk INTERFACE NOMINMAX)
  # The SDK's DLL loads when a camera is first listed or opened, not with the plugin: once loaded,
  # its own cleanup at exit can wait for a thread Windows has already ended, and the program never
  # exits (about half the time). The plugin checks at load that the DLL is there (plugin.cpp).
  get_filename_component(_spin_name ${SPINNAKER_LIBRARY} NAME_WE)
  target_link_options(openiris_spinnaker_sdk INTERFACE /DELAYLOAD:${_spin_name}.dll)
  target_link_libraries(openiris_spinnaker_sdk INTERFACE delayimp)
  target_compile_definitions(openiris_spinnaker_sdk INTERFACE OI_SPINNAKER_DLL=L"${_spin_name}.dll")
endif()
if(NOT WIN32)
  # libSpinnaker finds its own GenApi libraries through the run-time search path.
  get_filename_component(_spin_lib_dir ${SPINNAKER_LIBRARY} DIRECTORY)
  target_link_options(openiris_spinnaker_sdk INTERFACE "LINKER:-rpath,${_spin_lib_dir}")
endif()

oi_add_plugin(spinnaker
  TITLE "Teledyne cameras"
  DESCRIPTION "Teledyne (FLIR) cameras through the Spinnaker SDK"
  GIVES spinnaker.cameras
  ON_AT_FIRST ENTRY plugin.cpp SOURCES spinnaker_source.cpp LIBRARIES openiris_spinnaker_sdk)

# A check of the cameras without the user interface, through the plugin.
add_executable(openiris2-spinnaker openiris2-spinnaker.cpp)
target_link_libraries(openiris2-spinnaker PRIVATE openiris::core openiris_warnings)
add_dependencies(openiris2-spinnaker openiris_plugins)
