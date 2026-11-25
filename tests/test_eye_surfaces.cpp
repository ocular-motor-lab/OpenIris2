// The surfaces the renderer draws (docs/spec/SPECIES-SPEC.md 2): Le Grand's by default, any eye population's globe from `EyeSurfaces::from_population`.
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>

#include "openiris/eye_population.hpp"
#include "openiris/eye_surfaces.hpp"

using namespace oi;
using Catch::Approx;

TEST_CASE("eye surfaces: the le-grand population gives the renderer's default back", "[eye-surfaces]") {
  const EyePopulation* le_grand = EyePopulations::instance().find("le-grand");
  REQUIRE(le_grand != nullptr);
  const EyeSurfaces want;
  const EyeSurfaces got = EyeSurfaces::from_population(*le_grand);
  // Within the entry's digits and the posterior cornea's rule (the sphere through the iris's root: 6.47 against Le Grand's 6.45).
  constexpr double kTol = 0.03;
  CHECK(got.r1 == Approx(want.r1).margin(kTol));
  CHECK(got.c1 == Approx(want.c1).margin(kTol));
  CHECK(got.r2 == Approx(want.r2).margin(kTol));
  CHECK(got.c2 == Approx(want.c2).margin(kTol));
  CHECK(got.iris_x == Approx(want.iris_x).margin(kTol));
  CHECK(got.r3 == Approx(want.r3).margin(kTol));
  CHECK(got.c3 == Approx(want.c3).margin(kTol));
  CHECK(got.r4 == Approx(want.r4).margin(kTol));
  CHECK(got.c4 == Approx(want.c4).margin(kTol));
  CHECK(got.limbus_r == Approx(want.limbus_r).margin(kTol));
  CHECK(got.limbus_x == Approx(want.limbus_x).margin(kTol));
  CHECK(got.sclera_r == Approx(want.sclera_r).margin(kTol));
  CHECK(got.iris_r == Approx(want.iris_r).margin(kTol));
  CHECK(got.entrance_pupil_x == Approx(want.entrance_pupil_x).margin(kTol));
  CHECK(got.lid_r == Approx(want.lid_r).margin(kTol));
  CHECK(got.face_x == Approx(want.face_x).margin(kTol));
  CHECK(got.n_lens == Approx(want.n_lens).margin(1e-9));
  CHECK(got.n_cortex == Approx(want.n_cortex).margin(1e-9));
  CHECK(got.s == Approx(1.0).margin(1e-6));
  CHECK(got.orbit_h == 0.0);
  CHECK(got.orbit_v == 0.0);
}

TEST_CASE("eye surfaces: every population's globe is what its entry says, and its surfaces make an eye", "[eye-surfaces]") {
  const auto names = EyePopulations::instance().names();
  REQUIRE(names.size() >= 2);
  for (const std::string& name : names) {
    CAPTURE(name);
    const EyePopulation& p = *EyePopulations::instance().find(name);
    const EyeSurfaces g = EyeSurfaces::from_population(p);
    const double apex = g.c1 + g.r1;
    // The globe is the entry's radius, as typed, and the cornea's sphere meets it at the limbus's ring (the entry derives the cornea's center from them).
    CHECK(g.sclera_r == Approx(p.radius_mm).epsilon(1e-12));
    CHECK(std::hypot(g.limbus_x, g.limbus_r) == Approx(g.sclera_r).epsilon(1e-6));
    CHECK(2.0 * g.limbus_r == Approx(p.iris_mm()).epsilon(1e-9));
    CHECK(g.entrance_pupil_x == Approx(p.shape().pupil_distance_mm).epsilon(1e-9));
    CHECK(g.s == Approx(g.sclera_r / EyeSurfaces{}.sclera_r).epsilon(1e-12));
    // Order along the axis: the limbus and the iris's plane behind the apex, the posterior cornea behind the anterior one, the lens behind the iris.
    CHECK(g.limbus_x < apex);
    CHECK(g.iris_x < apex);
    CHECK(g.c2 + g.r2 < apex);
    CHECK(g.c4 - g.r4 < g.iris_x);
    // The iris's root is inside the limbus, and the posterior cornea's sphere meets the iris's plane at it (the chamber's angle).
    CHECK(g.iris_r < g.limbus_r);
    CHECK(std::sqrt(g.r2 * g.r2 - (g.iris_x - g.c2) * (g.iris_x - g.c2)) == Approx(g.iris_r).epsilon(1e-9));
    // The lids' sphere clears the apex by what Le Grand's does, scaled; the face is behind the eye's front.
    CHECK(g.lid_r - apex == Approx(0.3 * g.s).epsilon(1e-9));
    CHECK(g.face_x < g.iris_x);
    // The lens is the entry's: the front surface at the iris's plane with its radius, the back vertex `lens_thickness` behind it, the indices as given.
    CHECK(g.r3 == Approx(p.mm(p.optics.lens_front_radius)).epsilon(1e-12));
    CHECK(g.c3 == Approx(g.iris_x - p.mm(p.optics.lens_front_radius)).epsilon(1e-12));
    CHECK(g.r4 == Approx(p.mm(p.optics.lens_back_radius)).epsilon(1e-12));
    CHECK(g.c4 - g.r4 == Approx(g.iris_x - p.mm(p.optics.lens_thickness)).epsilon(1e-12));
    CHECK(g.n_lens == p.optics.lens_index.mean);
    CHECK(g.n_cortex == p.optics.cortex_index.mean);
    // The orbit opens where the entry says.
    CHECK(g.orbit_h == p.orbit_h_deg);
    CHECK(g.orbit_v == p.orbit_v_deg);
  }
}
