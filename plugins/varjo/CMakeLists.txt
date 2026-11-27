# The varjo plugin: Varjo headsets (docs/spec/VARJO-SPEC.md). The headset's eye cameras as a source,
# which also gives the head's pose that comes with each frame and Varjo's own gaze (VARJO-SPEC 10),
# plus a simulated headset with known truth. Always built: the simulated headset needs nothing. Varjo's
# Native SDK, for a real headset, is for Windows only (and isn't in this repository: it's Varjo's);
# where it's found, the plugin drives the headset too.
set(OPENIRIS_VARJO_SDK_DIR "" CACHE PATH "Where Varjo's Native SDK is (the folder with include/Varjo.h and lib/VarjoLib.lib)")
set(_varjo_sources varjo_record.cpp varjo_source.cpp)
set(_varjo_libraries "")
if(WIN32)
  find_path(VARJO_INCLUDE_DIR Varjo.h
    PATHS ${OPENIRIS_VARJO_SDK_DIR}/include ${OPENIRIS_VARJO_SDK_DIR}/varjo-sdk/include
          "C:/Program Files/Varjo/varjo-sdk/include" "C:/varjo-sdk/include"
    NO_DEFAULT_PATH)
  find_library(VARJO_LIBRARY NAMES VarjoLib
    PATHS ${OPENIRIS_VARJO_SDK_DIR}/lib ${OPENIRIS_VARJO_SDK_DIR}/varjo-sdk/lib
          "C:/Program Files/Varjo/varjo-sdk/lib" "C:/varjo-sdk/lib"
    NO_DEFAULT_PATH)
endif()
if(VARJO_INCLUDE_DIR AND VARJO_LIBRARY)
  message(STATUS "OpenIris 2: Varjo SDK found (${VARJO_LIBRARY}), varjo plugin drives headsets")
  add_library(openiris_varjo_sdk INTERFACE)
  target_include_directories(openiris_varjo_sdk SYSTEM INTERFACE ${VARJO_INCLUDE_DIR})
  # Direct3D 11, to draw calibration targets in the headset (varjo_display.cpp, VARJO-SPEC 11).
  target_link_libraries(openiris_varjo_sdk INTERFACE ${VARJO_LIBRARY} d3d11 dxgi)
  list(APPEND _varjo_sources varjo_headset.cpp varjo_display.cpp)
  list(APPEND _varjo_libraries openiris_varjo_sdk)
else()
  message(STATUS "OpenIris 2: Varjo SDK not found (Windows only), varjo plugin with the simulated headset only")
  list(APPEND _varjo_sources varjo_headset_none.cpp)
endif()

oi_add_plugin(varjo
  TITLE "Varjo headsets"
  DESCRIPTION "Varjo headsets: the eye cameras, with the head's pose and Varjo's own gaze given by the source"
  GIVES varjo
  ENTRY plugin.cpp
  SOURCES ${_varjo_sources}
  LIBRARIES ${_varjo_libraries}
  INCLUDE_DIRECTORIES ${CMAKE_CURRENT_SOURCE_DIR}
  TESTS tests/test_varjo.cpp tests/test_varjo_frame_dump.cpp)

# Varjo's DLL next to the plugin in the build, as the old plugin did, so the module loads (in
# packages only with OPENIRIS_BUNDLE_VARJO: it's Varjo's, cmake/Package.cmake). Untested: there's no
# Windows build yet.
if(VARJO_LIBRARY AND TARGET openiris-varjo)
  get_filename_component(_varjo_root ${VARJO_INCLUDE_DIR} DIRECTORY)
  if(EXISTS ${_varjo_root}/bin/VarjoLib.dll)
    add_custom_command(TARGET openiris-varjo POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_if_different ${_varjo_root}/bin/VarjoLib.dll $<TARGET_FILE_DIR:openiris-varjo>
      VERBATIM)
  endif()
endif()
