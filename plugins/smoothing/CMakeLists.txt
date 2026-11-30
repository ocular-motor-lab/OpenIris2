# The smoothing plugin: gaze smoothed with zero phase, the first step that reads ahead
# (PLUGINS-SPEC 23.3, 23.8 step 3). Its output (outputs/smoothing: smoothing/gaze) goes in its
# module (PLUGINS-SPEC 18.10). Needs nothing beyond the core. Off at first: a lab adds the step to a
# profile when it wants it.
oi_add_plugin(smoothing
  TITLE "Smoothed gaze"
  DESCRIPTION "Gaze averaged over the samples just before and after each one: zero phase, a few ms late"
  GIVES smoothing.gaze.smooth
  ENTRY plugin.cpp
  SOURCES smoothing.cpp
  INCLUDE_DIRECTORIES ${CMAKE_CURRENT_SOURCE_DIR}
  TESTS tests/test_smoothing.cpp)
