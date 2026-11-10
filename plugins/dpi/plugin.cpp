// The dpi plugin (docs/spec/DPI-SPEC.md, PLUGINS-SPEC 17): dual Purkinje imaging. glints.p1 finds P1,
// pupil.hull the pupil, dpi.p4 finds P4 and the DPI signal P4 − P1, and gaze.dpi turns it into gaze.
// The method is Ryan Ressmeyer's, from his OpenIrisDPI plugin for OpenIris, re-implemented.
#include "dpi.hpp"
#include "openiris/plugin.hpp"

OI_PLUGIN(dpi, OI_CORE_VERSION, "Dual Purkinje imaging: P1, the pupil, P4 and P4 − P1 (Ryan Ressmeyer's method)") {
  oi::register_dpi_stages();
  oi::register_dpi_calibration();
}
