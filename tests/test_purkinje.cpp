// P1 and P4 through an eye population's cornea and lens (EyePopulation::purkinje, PLUGINS-SPEC 8.5.4): what P4 in the eye model needs, from the optics. Against the
// ray tracer: plugins/dpi/tests/test_dpi_rendered.cpp.
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>

#include "openiris/eye_population.hpp"
#include "openiris/eye_surfaces.hpp"
#include "openiris/rendered_eye.hpp"

using namespace oi;
using Catch::Approx;

namespace {
EyePopulation kind(const char* name) {
  const EyePopulation* p = EyePopulations::instance().find(name);
  REQUIRE(p != nullptr);
  return *p;
}
}  // namespace

TEST_CASE("purkinje: Le Grand's eye gives the numbers P4 was fitted with on the rendered eyes", "[purkinje]") {
  const EyePopulation le_grand = kind("le-grand");
  const Purkinje p = le_grand.purkinje();
  REQUIRE(p.valid());
  // P1: a convex mirror's focus, half the cornea's radius behind its apex, moving that much across the axis per radian of the light's angle.
  CHECK(p.p1_depth_mm == Approx(0.5 * le_grand.mm(le_grand.cornea_radius)).margin(1e-9));
  CHECK(p.p1_gain_mm == Approx(p.p1_depth_mm).margin(1e-9));
  // P4: about 4.3 mm behind the apex (the literature's Gullstrand eye has it near 4), inverted.
  CHECK(p.p4_depth_mm == Approx(4.34).margin(0.05));
  CHECK(p.p4_gain_mm < 0.0);
  // The sphere P4 - P1 turns on and how P4 follows the light: the rendered eyes gave 6.5 mm and 1.73 (fitted); the optics gives them within 2 %.
  CHECK(p.turn_radius_mm == Approx(6.43).margin(0.05));
  CHECK(p.against_p1 == Approx(1.76).margin(0.03));
  CHECK(p.eye_size_mm == Approx(le_grand.shape().pupil_distance_mm).margin(1e-9));
}

TEST_CASE("purkinje: the same eye twice the size has twice the sphere and the same ratio", "[purkinje]") {
  EyePopulation big = kind("le-grand");
  big.radius_mm *= 2.0;
  const Purkinje a = kind("le-grand").purkinje(), b = big.purkinje();
  REQUIRE(b.valid());
  CHECK(b.turn_radius_mm == Approx(2.0 * a.turn_radius_mm).margin(1e-6));
  CHECK(b.p4_depth_mm == Approx(2.0 * a.p4_depth_mm).margin(1e-6));
  CHECK(b.against_p1 == Approx(a.against_p1).margin(1e-6));
  // An eye model fitted larger or smaller than the population's typical: the sphere follows its size.
  EyeShape fitted = kind("le-grand").shape();
  fitted = fitted.scaled_to(1.1 * fitted.pupil_distance_mm);
  CHECK(a.turn_radius_for(fitted) == Approx(1.1 * a.turn_radius_mm).margin(1e-9));
}

TEST_CASE("purkinje: the lens sets them", "[purkinje]") {
  // A thinner lens (the human's 3.6 mm against Le Grand's 4.0) brings the back mirror forward: P4 is nearer the cornea and the sphere is larger.
  EyePopulation thin = kind("le-grand");
  thin.set_mm(thin.optics.lens_thickness, 3.6);
  const Purkinje a = kind("le-grand").purkinje(), b = thin.purkinje();
  REQUIRE(b.valid());
  CHECK(b.p4_depth_mm < a.p4_depth_mm);
  CHECK(b.turn_radius_mm > a.turn_radius_mm);
  CHECK(b.turn_radius_mm == Approx(6.74).margin(0.05));
  // A lens in front of the chamber's end (its front where the cornea's back is) has no image to give.
  EyePopulation shallow = kind("le-grand");
  shallow.set_mm(shallow.optics.lens_depth, 0.3);
  CHECK_FALSE(shallow.purkinje().valid());
}

TEST_CASE("purkinje: every kind of eye the program ships has a number, and says when P4 barely turns with the eye", "[purkinje]") {
  for (const std::string& name : EyePopulations::instance().names()) {
    const EyePopulation p = kind(name.c_str());
    const Purkinje pk = p.purkinje();
    INFO(name << ": turn radius " << pk.turn_radius_mm << " mm, against P1 " << pk.against_p1);
    CHECK(pk.valid());
    // P4's image is a real optical image behind the cornea's apex, and inverted: it moves against P1 with the light.
    CHECK(pk.p4_depth_mm > 0.0);
    CHECK(pk.p4_gain_mm < 0.0);
    CHECK(pk.against_p1 > 1.0);
  }
}

namespace {

/// P1 and P4 as the ray tracer draws an eye of kind `pop` (its globe and its lens, `EyeSurfaces::from_population`), one camera far away on the pupil's axis (alpha 0, one
/// center of rotation): P4 - P1 across the image as the eye turns by 8° with the light fixed (mm per radian), and P1's and P4's across it as the light turns by 4° with
/// the eye fixed. `found` is false when the tracer finds no P1 or P4.
struct Traced {
  bool found = false;
  double turn = 0.0;   ///< signed with the image's x, the same for every kind
  double g1 = 0.0, g4 = 0.0;
};
Traced trace(const EyePopulation& pop) {
  RenderedEyeParams p;
  p.setup = RenderedSetup::Custom;
  p.lights = RenderedLights::Custom;
  p.rig = RenderedCameraRig::OneEye;
  p.rig_eye = Eye::Left;
  p.width = 640;
  p.height = 480;
  p.noise = 0;
  p.motion = 0;
  p.blinks = 0;
  p.torsion = 0;
  p.geometry = EyeSurfaces::from_population(pop);
  // The paraxial optics it is compared with (`pop.purkinje()`) know the surfaces' radii at their vertices and nothing of their asphericity, so the eye drawn
  // here is the vertices' spheres; what the conic constants do to P1 and P4 is tested in test_eye_conic.cpp.
  p.geometry.q1 = p.geometry.q3 = p.geometry.q4 = 0.0;
  p.population = pop.name;
  p.alpha = 0.0;
  p.vertical_to_horizontal_ratio = 1.0;
  p.ipd = pop.mm(pop.eye_distance);
  p.pupil_diameter = 0.5 * (pop.mm(pop.pupil_min) + pop.mm(pop.pupil_max));
  p.pupil_variation = 0;
  p.led_radius = 0.02 * p.ipd;
  const double far = 40.0 * p.geometry.sclera_r;
  auto truth = [&](double gaze_h, double light_az) {
    RenderedCameraParams& cam = p.cameras[0];
    cam.mirror = false;
    cam.posed = true;
    cam.position = {.x = far, .y = 0.5 * p.ipd, .z = 0.0};
    cam.forward = {.x = -1, .y = 0, .z = 0};
    cam.right = {.x = 0, .y = 1, .z = 0};
    cam.down = {.x = 0, .y = 0, .z = -1};
    cam.distance = far;
    cam.pixel_size = 6.0;
    cam.focal_length = 6.0e-3 * (640.0 * (far - p.geometry.c1 - p.geometry.r1) / (4.0 * p.geometry.sclera_r));
    cam.roi = {};
    cam.leds = 1;
    cam.led[0] = {.azimuth = light_az, .elevation = 0.0, .distance = far};
    return rendered_eye_truth(p, 0, Eye::Left, rendered_eye_looking(Eye::Left, 0.0, gaze_h, 0.0, p));
  };
  const auto a = truth(-4.0, 3.0), b = truth(4.0, 3.0), c = truth(0.0, 1.0), d = truth(0.0, 5.0);
  Traced out;
  for (const auto* t : {&a, &b, &c, &d}) {
    if (!t->purkinje[0][0].found || !t->purkinje[0][3].found) return out;
  }
  const double mm = 0.25 * (a.mm_per_px + b.mm_per_px + c.mm_per_px + d.mm_per_px);
  const double turn = 8.0 * kRadPerDeg, light = 4.0 * kRadPerDeg;
  out.turn = (((b.purkinje[0][3].x - b.purkinje[0][0].x) - (a.purkinje[0][3].x - a.purkinje[0][0].x)) * mm) / turn;
  out.g1 = (d.purkinje[0][0].x - c.purkinje[0][0].x) * mm / light;
  out.g4 = (d.purkinje[0][3].x - c.purkinje[0][3].x) * mm / light;
  out.found = true;
  return out;
}

}  // namespace

TEST_CASE("purkinje: the ray tracer draws the numbers the optics give, for every kind of eye", "[purkinje][rendered]") {
  // The image's x runs the same way for every kind: P1's image moves with the light, so the sign of its motion says which way is which.
  for (const std::string& name : EyePopulations::instance().names()) {
    const EyePopulation pop = kind(name.c_str());
    const Purkinje pk = pop.purkinje();
    const Traced t = trace(pop);
    INFO(name);
    REQUIRE(t.found);
    REQUIRE(pk.valid());
    const double sign = t.g1 >= 0.0 ? 1.0 : -1.0;  // P1 follows the light the same way in every eye: this sign makes the image's x the light's direction
    const double turn = sign * t.turn, g1 = sign * t.g1, g4 = sign * t.g4;
    const double k = (g1 - g4) / g1;
    INFO("traced: sphere " << turn << " mm, P1 gain " << g1 << ", P4 gain " << g4 << ", k " << k);
    INFO("optics: sphere " << pk.turn_radius_mm << " mm, P1 gain " << pk.p1_gain_mm << ", P4 gain " << pk.p4_gain_mm << ", k " << pk.against_p1);
    // Paraxial against a ray tracer: the sphere within 0.1 mm and 3 %, the gains within 0.1 mm and 4 %, the ratio within 0.2.
    CHECK(std::abs(std::abs(turn) - std::abs(pk.turn_radius_mm)) < 0.1 + 0.03 * std::abs(pk.turn_radius_mm));
    CHECK(std::abs(g1 - pk.p1_gain_mm) < 0.1 + 0.04 * pk.p1_gain_mm);
    CHECK(std::abs(g4 - pk.p4_gain_mm) < 0.15 + 0.04 * std::abs(pk.p4_gain_mm));
    CHECK(std::abs(k - pk.against_p1) < 0.2);
  }
}
