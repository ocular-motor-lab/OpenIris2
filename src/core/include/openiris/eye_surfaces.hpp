// The geometry of a rendered eye (docs/spec/RENDERED-EYE-SPEC.md 2, docs/spec/SPECIES-SPEC.md 2): the surfaces the ray tracer draws, in the
// optical frame (x along the optic axis, the origin the eye's rest center B), in millimeters. The defaults are Le Grand's eye as the renderer has
// always drawn it; `from_population` draws any eye population's globe (the cornea, the limbus, the sclera, the entrance pupil, the iris's plane)
// with the same code, and its lens (the surfaces P3 and P4 reflect from, and the two indices) from its `optics`. What an entry does not say (the
// posterior cornea, the lids, the lashes, the face) is Le Grand's, scaled with the eye by `s`, so a species' eye is the same eye drawn smaller or
// larger, not a different one (SPECIES-SPEC 3).
#pragma once

#include <cmath>

#include "openiris/eye_population.hpp"

namespace oi {

struct EyeSurfaces {
  double r1 = 7.8, c1 = 5.7;     ///< Anterior cornea: its radius and its center's distance from B.
  double r2 = 6.5, c2 = 6.45;    ///< Posterior cornea.
  double iris_x = 9.9;           ///< The iris and pupil plane, at the anterior lens's vertex.
  double r3 = 10.2, c3 = -0.3;   ///< Anterior lens.
  double r4 = 6.0, c4 = 11.9;    ///< Posterior lens (concave toward the cornea: its back cap).
  double n_lens = 1.42;          ///< The lens's index for refraction (the uniform lens's: the one that gives it the real power).
  double n_cortex = 1.386;       ///< The lens's index at its surfaces, where P3 and P4 reflect (Gullstrand's exact eye's cortex): lower than n_lens.
  double limbus_r = 5.85;        ///< The cornea's edge: half the iris's width, white to white.
  double limbus_x = 5.7 + std::sqrt(7.8 * 7.8 - 5.85 * 5.85);  ///< The limbus's plane, where the cornea's sphere is limbus_r wide.
  double sclera_r = std::sqrt(limbus_x * limbus_x + limbus_r * limbus_r);  ///< The globe: the sphere about B through the limbus (R).
  double iris_r = 5.5;           ///< The iris's root, where its plane meets the posterior cornea.
  double entrance_pupil_x = 10.4;  ///< The entrance pupil, where a camera facing the eye aims.
  double lid_r = 13.8;           ///< The eyelids' sphere, head-fixed, just outside the corneal apex.
  double face_x = 6.0;           ///< The face around the eye, a plane.
  double orbit_h = 0.0, orbit_v = 0.0;  ///< The direction the orbit opens in the head (deg from straight ahead: temporal, up): the lids and the face are in its frame.
  double s = 1.0;                ///< What is not the species' is drawn at this scale: the globe's radius over Le Grand's (lids, lashes, face, lens).

  /// The globe an eye population describes (PLUGINS-SPEC 8.5.4, version 2): the cornea's center and radius, the limbus's width, the pupil's offset
  /// behind the limbus's plane and the iris's plane at `optics.lens_depth`, the lens from `optics` (its radii and thickness, its two indices);
  /// everything else Le Grand's, scaled by `s` = the globe's radius over Le Grand's. The `le-grand` population gives the defaults back within a
  /// few hundredths of a millimeter.
  [[nodiscard]] static EyeSurfaces from_population(const EyePopulation& population);
};

}  // namespace oi
