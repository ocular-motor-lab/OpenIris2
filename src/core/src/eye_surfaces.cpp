#include "openiris/eye_surfaces.hpp"

namespace oi {

EyeSurfaces EyeSurfaces::from_population(const EyePopulation& p) {
  const EyeSurfaces le;  // Le Grand's: what an entry does not say
  EyeSurfaces g;
  // The globe, from the entry: the sclera's sphere about B is the scale R, as typed; the cornea's sphere (its radius, and its center which the entry derives from R,
  // the cornea's radius and the iris's width) meets it at the limbus, where it is as wide as the iris.
  g.c1 = p.mm(p.cornea_offset);
  g.r1 = p.mm(p.cornea_radius);
  const double apex = g.c1 + g.r1;
  g.limbus_r = p.iris_radius.mean * p.radius_mm;
  g.limbus_x = g.c1 + std::sqrt(g.r1 * g.r1 - g.limbus_r * g.limbus_r);
  g.sclera_r = p.radius_mm;
  g.s = g.sclera_r / le.sclera_r;
  g.entrance_pupil_x = g.limbus_x - p.mm(p.pupil_offset);
  g.iris_x = apex - p.mm(p.optics.lens_depth);  // the iris lies at the lens's front, behind the cornea and the chamber
  g.iris_r = g.limbus_r * (le.iris_r / le.limbus_r);
  // The posterior cornea: Le Grand's thickness (scaled with the cornea's radius), and the sphere that meets the iris's plane at the iris's root, as Le
  // Grand's does (the chamber's angle: the limbus): through the posterior apex and the ring where the iris starts.
  const double thickness_cornea = ((le.c1 + le.r1) - (le.c2 + le.r2)) * (g.r1 / le.r1);
  const double posterior_apex = apex - thickness_cornea;
  g.c2 = (g.iris_x * g.iris_x + g.iris_r * g.iris_r - posterior_apex * posterior_apex) / (2.0 * (g.iris_x - posterior_apex));
  g.r2 = posterior_apex - g.c2;
  // The lens, from the entry's `optics` (PLUGINS-SPEC 8.5.4): the front surface at the iris's plane with its radius, the back vertex `lens_thickness`
  // behind it, the back surface's center on the cornea's side of its vertex, and the two indices. The surfaces need not close into a lens: rays through
  // the pupil only need both radii above the largest pupil's.
  g.r3 = p.mm(p.optics.lens_front_radius);
  g.c3 = g.iris_x - g.r3;
  g.r4 = p.mm(p.optics.lens_back_radius);
  g.c4 = g.iris_x - p.mm(p.optics.lens_thickness) + g.r4;
  g.n_lens = p.optics.lens_index.mean;
  g.n_cortex = p.optics.cortex_index.mean;
  // The orbit opens where the entry says; the lids and the face are in its frame.
  g.orbit_h = p.orbit_h_deg;
  g.orbit_v = p.orbit_v_deg;
  // The lids' sphere and the face's plane, at the same distances from the apex, scaled.
  g.lid_r = apex + (le.lid_r - (le.c1 + le.r1)) * g.s;
  g.face_x = apex - ((le.c1 + le.r1) - le.face_x) * g.s;
  return g;
}

}  // namespace oi
