# The dpi plugin: the profiles of dual Purkinje imaging (docs/spec/P4-SPEC.md), after Ryan Ressmeyer's OpenIrisDPI: the synthetic DPI rigs (the basic synthetic
# eyes and the rendered eyes' dpi bench, with P4) and the DPI binocular rig (two Teledyne cameras). It has no code of its own: P4 (oi.p4.blob, oi.eye.center,
# oi/p4...) and the eye model's reading of them are the core's (D597), and the plugin gives no components, so it only brings its profiles (PLUGINS-SPEC 22.4), as other_eyes
# does. Off until someone turns it on in Settings, Plugins. The tests that run those profiles are its own.
oi_add_plugin(dpi
  TITLE "DPI"
  DESCRIPTION "Dual Purkinje imaging: profiles that track P1 and P4 (Ryan Ressmeyer's method), on synthetic eyes and on two Teledyne cameras"
  ENTRY plugin.cpp
  SOURCES
  TESTS tests/test_dpi.cpp tests/test_dpi_gaze.cpp tests/test_dpi_rendered.cpp)
