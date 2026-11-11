# The dpi plugin: dual Purkinje imaging (docs/spec/DPI-SPEC.md), after Ryan Ressmeyer's OpenIrisDPI.
# Its outputs (outputs/dpi) are compiled into the core with the others. Needs nothing beyond the core.
oi_add_plugin(dpi
  TITLE "DPI"
  DESCRIPTION "Dual Purkinje imaging: P1, the pupil, P4 and P4 − P1 (Ryan Ressmeyer's method)"
  GIVES glints.p1 pupil.hull dpi.p4 gaze.dpi
  ENTRY plugin.cpp
  SOURCES stages_dpi.cpp calibration_dpi.cpp
  INCLUDE_DIRECTORIES ${CMAKE_CURRENT_SOURCE_DIR}
  TESTS tests/test_dpi.cpp)

# Tests on the rendered eyes' DPI setup, when that plugin is built too (its code is linked into
# openiris_tests with the other plugins').
if(NOT DEFINED OPENIRIS_PLUGIN_RENDERED OR OPENIRIS_PLUGIN_RENDERED)
  set_property(GLOBAL APPEND PROPERTY OI_PLUGIN_TESTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_dpi_rendered.cpp)
endif()
