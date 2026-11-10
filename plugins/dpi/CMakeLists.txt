# The dpi plugin: dual Purkinje imaging (docs/spec/DPI-SPEC.md), after Ryan Ressmeyer's OpenIrisDPI.
# Its outputs (outputs/dpi) are compiled into the core with the others. Needs nothing beyond the core.
oi_add_plugin(dpi
  ENTRY plugin.cpp
  SOURCES stages_dpi.cpp calibration_dpi.cpp
  INCLUDE_DIRECTORIES ${CMAKE_CURRENT_SOURCE_DIR}
  TESTS tests/test_dpi.cpp)
