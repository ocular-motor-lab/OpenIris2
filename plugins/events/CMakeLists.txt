# The events plugin: saccades from the eyes' speed and blinks from the pupil being lost, as analysis
# on the samples (PLUGINS-SPEC 7, 21). No dependencies. On at first: every infrared profile runs
# them, as the default analysis.
oi_add_plugin(events
  TITLE "Saccades and blinks"
  DESCRIPTION "Saccades from the eyes' speed and blinks from the pupil being lost, live, as events"
  GIVES events.saccades.velocity events.blinks.status
  ON_AT_FIRST
  ENTRY plugin.cpp
  SOURCES events.cpp
  INCLUDE_DIRECTORIES ${CMAKE_CURRENT_SOURCE_DIR}
  TESTS tests/test_events.cpp)
