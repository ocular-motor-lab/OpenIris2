// The dpi plugin (docs/spec/DPI-SPEC.md, PLUGINS-SPEC 17): dual Purkinje imaging. P1 is the core's glints.blob (one glint detector for the core and DPI);
// dpi.p4 finds P4 and the DPI signal P4 − P1 (in the pupil the core's pupil.centroid finds), dpi.center the
// eye's center, and gaze.dpi turns them into gaze.
// The method is Ryan Ressmeyer's, from his OpenIrisDPI plugin for OpenIris, re-implemented. Its
// outputs (outputs/) and profiles (profiles/) are registered by OI_PLUGIN, from what the build made
// of them (PLUGINS-SPEC 18.10, 22.4).
#include "dpi.hpp"
#include "openiris/plugin.hpp"

OI_PLUGIN(dpi, OI_PLUGIN_VERSION, OI_PLUGIN_DESCRIPTION) {
  oi::register_dpi_stages();
  oi::register_dpi_calibration();
}
