# The omlab plugin: OMLab Mobile's recordings (docs/spec/OMLAB-SPEC.md), played in place of the
# cameras and reprocessed (SPEC 16.8), with ARKit's gaze, the demos' targets and ARKit's eye values
# given with each frame. Reads the video with OpenCV's videoio: without it, no plugin.
set(_oi_omlab_opencv "")
if(OPENIRIS_WITH_OPENCV AND OpenCV_FOUND)
  if(TARGET opencv_videoio)
    set(_oi_omlab_opencv opencv_core opencv_videoio)
  elseif(TARGET opencv_world)
    set(_oi_omlab_opencv opencv_world)
  endif()
endif()
if(NOT _oi_omlab_opencv)
  message(STATUS "OpenIris 2: no OpenCV videoio, no omlab plugin (OMLab Mobile recordings)")
  return()
endif()
oi_add_plugin(omlab
  TITLE "OMLab Mobile recordings"
  DESCRIPTION "OMLab Mobile's recordings in place of the cameras, with ARKit's gaze and the demos' targets"
  GIVES omlab.cameras
  ON_AT_FIRST
  ENTRY plugin.cpp
  SOURCES omlab_files.cpp omlab_source.cpp
  LIBRARIES ${_oi_omlab_opencv}
  INCLUDE_DIRECTORIES ${CMAKE_CURRENT_SOURCE_DIR}
  TESTS tests/test_omlab.cpp)
