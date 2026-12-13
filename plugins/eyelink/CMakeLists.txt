# The eyelink plugin: EyeLink eye images saved as a folder of JPEGs (the EyeLink 3's with an index of
# times, the EyeLink Glasses' with the times in the file names), played in place of the cameras and
# reprocessed (SPEC 16.8), and the two profiles to process them with (profiles/, D615). Reads the pictures with OpenCV's imgcodecs: without it, no plugin.
set(_oi_eyelink_opencv "")
if(OPENIRIS_WITH_OPENCV AND OpenCV_FOUND)
  if(TARGET opencv_imgcodecs)
    set(_oi_eyelink_opencv opencv_core opencv_imgcodecs)
  elseif(TARGET opencv_world)
    set(_oi_eyelink_opencv opencv_world)
  endif()
endif()
if(NOT _oi_eyelink_opencv)
  message(STATUS "OpenIris 2: no OpenCV imgcodecs, no eyelink plugin (EyeLink eye images)")
  return()
endif()
oi_add_plugin(eyelink
  TITLE "EyeLink eye images"
  DESCRIPTION "EyeLink 3 and EyeLink Glasses eye images, saved as folders of JPEGs, in place of the cameras"
  GIVES eyelink.cameras.eyelink3 eyelink.cameras.glasses
  ON_AT_FIRST
  ENTRY plugin.cpp
  SOURCES eyelink_files.cpp eyelink_source.cpp
  LIBRARIES ${_oi_eyelink_opencv}
  INCLUDE_DIRECTORIES ${CMAKE_CURRENT_SOURCE_DIR}
  TESTS tests/test_eyelink.cpp)
