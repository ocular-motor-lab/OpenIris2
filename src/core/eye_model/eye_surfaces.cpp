#include "openiris/eye_surfaces.hpp"

#include "openiris/eye_model.hpp"

namespace oi {

namespace {

/// The surfaces of a globe whose cornea has the radius `r1` at its vertex (its center `c1` from B), the limbus's plane the one where the sphere (`c1`, `r1`) is as
/// wide as the ring of radius `limbus_r`, inside the sclera's sphere of radius `sclera_r`, with the entrance pupil at `entrance_x`, the iris (and the lens's front)
/// in the plane `iris_x`, and the lens `lens` behind it. The cornea and the lens have the human eye's conic constants. What none of those say (the posterior
/// cornea, the lids, the face) is Le Grand's, scaled with the globe. The one place the surfaces' relations are written, for a population's eye and an eye
/// model's alike.
EyeSurfaces assemble(double c1, double r1, double limbus_r, double sclera_r, double entrance_x, double iris_x, const EyeLens& lens) {
  const EyeSurfaces le;  // Le Grand's: what an entry does not say
  EyeSurfaces g;
  // The globe: the sclera's sphere about B, and the cornea's sphere, which meets it at the limbus, where it is as wide as the iris.
  g.c1 = c1;
  g.r1 = r1;
  const double apex = g.c1 + g.r1;
  g.limbus_r = limbus_r;
  g.limbus_x = g.c1 + std::sqrt(g.r1 * g.r1 - g.limbus_r * g.limbus_r);
  g.sclera_r = sclera_r;
  g.s = g.sclera_r / le.sclera_r;
  g.entrance_pupil_x = entrance_x;
  g.iris_x = iris_x;
  g.iris_r = g.limbus_r * (le.iris_r / le.limbus_r);
  // The posterior cornea: Le Grand's thickness (scaled with the cornea's radius), and the sphere that meets the iris's plane at the iris's root, as Le
  // Grand's does (the chamber's angle: the limbus): through the posterior apex and the ring where the iris starts.
  const double thickness_cornea = ((le.c1 + le.r1) - (le.c2 + le.r2)) * (g.r1 / le.r1);
  const double posterior_apex = apex - thickness_cornea;
  g.c2 = (g.iris_x * g.iris_x + g.iris_r * g.iris_r - posterior_apex * posterior_apex) / (2.0 * (g.iris_x - posterior_apex));
  g.r2 = posterior_apex - g.c2;
  // The lens (PLUGINS-SPEC 8.5.4): the front surface at the iris's plane with its radius, the back vertex `thickness` behind it, the back surface's center on
  // the cornea's side of its vertex, and the two indices.
  g.r3 = lens.front_radius_mm;
  g.c3 = g.iris_x - g.r3;
  g.r4 = lens.back_radius_mm;
  g.c4 = g.iris_x - lens.thickness_mm + g.r4;
  g.n_lens = lens.index;
  g.n_cortex = lens.cortex_index;
  // The lids' sphere and the face's plane, at the same distances from the apex, scaled.
  g.lid_r = apex + (le.lid_r - (le.c1 + le.r1)) * g.s;
  g.face_x = apex - ((le.c1 + le.r1) - le.face_x) * g.s;
  return g;
}

}  // namespace

EyeLens EyeLens::of(const EyePopulation& p) {
  return {.thickness_mm = p.mm(p.optics.lens_thickness),
          .front_radius_mm = p.mm(p.optics.lens_front_radius),
          .back_radius_mm = p.mm(p.optics.lens_back_radius),
          .index = p.optics.lens_index.mean,
          .cortex_index = p.optics.cortex_index.mean};
}

EyeSurfaces EyeSurfaces::from_population(const EyePopulation& p) {
  const double c1 = p.mm(p.cornea_offset), r1 = p.mm(p.cornea_radius);
  const double limbus_r = p.iris_radius.mean * p.radius_mm;
  // The entrance pupil behind the limbus's plane as the entry says; the iris lies at the lens's front, `lens_depth` behind the apex.
  const double entrance_x = c1 + std::sqrt(r1 * r1 - limbus_r * limbus_r) - p.mm(p.pupil_offset);
  EyeSurfaces g = assemble(c1, r1, limbus_r, p.radius_mm, entrance_x, c1 + r1 - p.mm(p.optics.lens_depth), EyeLens::of(p));
  // The orbit opens where the entry says; the lids and the face are in its frame.
  g.orbit_h = p.orbit_h_deg;
  g.orbit_v = p.orbit_v_deg;
  return g;
}

bool EyeSurfaces::from_eye(const EyeShape& shape, double iris_mm, const EyeLens& lens, EyeSurfaces& out) {
  const double limbus_r = 0.5 * iris_mm;
  const double limbus_x = EyeShape::limbus_depth_mm(shape.cornea_offset_mm, shape.cornea_radius_mm, iris_mm);
  const double iris_x = real_pupil_distance_mm(shape);
  if (!std::isfinite(limbus_x) || !std::isfinite(iris_x) || !(limbus_r > 0)) return false;
  EyeSurfaces g = assemble(shape.cornea_offset_mm, shape.cornea_radius_mm, limbus_r, std::hypot(limbus_x, limbus_r), shape.pupil_distance_mm, iris_x, lens);
  // The iris behind the posterior cornea, which is behind the anterior, a lens with a thickness, radii and indices above one. (A radius too small for a ray through the pupil to meet the surface is the tracer's to say: no image.)
  const bool eye = std::isfinite(g.c2) && std::isfinite(g.r2) && g.iris_x < g.c2 + g.r2 && g.c2 + g.r2 < g.c1 + g.r1 && lens.thickness_mm > 0 &&
                   lens.front_radius_mm > 0 && lens.back_radius_mm > 0 && lens.index > 1.0 && lens.cortex_index > 1.0;
  if (!eye) return false;
  out = g;
  return true;
}

}  // namespace oi
