// The Purkinje images of an eye model, traced through the eye's surfaces (src/core/eye_model/eye_purkinje.cpp, eye_trace.cpp): the surfaces an eye model makes, and
// where P1 and P4 of a light show in its camera. The tracer is the renderer's, so the renders do not check it: these check it against what the optics say alone,
// the first-order optics (`purkinje_of`, a different calculation: matrices, not rays), the mirror's law for P1 (`eye_glint`, a different code), and what a head's
// move must leave alone.
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>

#include "openiris/eye_model.hpp"
#include "openiris/eye_population.hpp"
#include "openiris/eye_purkinje.hpp"
#include "openiris/eye_surfaces.hpp"
#include "openiris/rig.hpp"

using namespace oi;
using Catch::Approx;

namespace {

const EyePopulation& human() {
  const EyePopulation* p = EyePopulations::instance().find("human");
  REQUIRE(p != nullptr);
  return *p;
}

/// The human eye at `center` seen by a camera `distance` mm away at (azimuth, elevation), its lens focal length `focal_px`.
Eye3D eye_seen(const Vec3& center, double distance, double azimuth, double elevation, double focal_px) {
  Eye3D eye;
  eye.rest_center = center;
  eye.shape = human().shape();
  eye.vertical_to_horizontal_ratio = human().vertical_to_horizontal_ratio.mean;
  eye.iris_mm = human().iris_mm();
  CameraRig rig = camera_facing(CameraRig{}, eye.rest_center, distance, azimuth, elevation);
  rig.focal_px = focal_px;
  rig.sensor_width = 1600;
  rig.sensor_height = 1200;
  eye.camera = rig_camera(rig);
  REQUIRE(eye.camera.lens.known);
  return eye;
}

EyeSurfaces surfaces_of(const Eye3D& eye) {
  EyeSurfaces g;
  REQUIRE(EyeSurfaces::from_eye(eye.shape, eye.iris_mm, EyeLens::of(human()), g));
  return g;
}

}  // namespace

TEST_CASE("eye surfaces from an eye model: a population's own eye comes back, the iris where the cornea shows the pupil", "[eye-purkinje]") {
  for (const std::string& name : EyePopulations::instance().names()) {
    CAPTURE(name);
    const EyePopulation& p = *EyePopulations::instance().find(name);
    EyeSurfaces model;
    REQUIRE(EyeSurfaces::from_eye(p.shape(), p.iris_mm(), EyeLens::of(p), model));
    const EyeSurfaces drawn = EyeSurfaces::from_population(p);
    // The globe and the cornea are the same numbers; the lens is the entry's.
    CHECK(model.c1 == Approx(drawn.c1).epsilon(1e-12));
    CHECK(model.r1 == Approx(drawn.r1).epsilon(1e-12));
    CHECK(model.limbus_x == Approx(drawn.limbus_x).epsilon(1e-9));
    CHECK(model.sclera_r == Approx(drawn.sclera_r).epsilon(1e-9));
    CHECK(model.entrance_pupil_x == Approx(drawn.entrance_pupil_x).epsilon(1e-9));
    CHECK(model.r3 == Approx(drawn.r3).epsilon(1e-12));
    CHECK(model.r4 == Approx(drawn.r4).epsilon(1e-12));
    CHECK(model.n_lens == Approx(drawn.n_lens).epsilon(1e-12));
    CHECK(model.c4 - model.r4 == Approx(model.iris_x - p.mm(p.optics.lens_thickness)).epsilon(1e-12));
    // The iris is where the entrance pupil puts it (the cornea as one surface), not where the entry's lens depth does: the two agree within a tenth of the
    // cornea's own thickness's effect (the entry's lens depth is the one that makes its pupil, to that approximation).
    CHECK(std::abs(model.iris_x - drawn.iris_x) < 0.12 * drawn.s);
    CHECK(model.iris_x == Approx(real_pupil_distance_mm(p.shape())).epsilon(1e-12));
  }
}

TEST_CASE("eye surfaces from an eye model: what is no eye is refused", "[eye-purkinje]") {
  const EyePopulation& p = human();
  EyeSurfaces g;
  CHECK(EyeSurfaces::from_eye(p.shape(), p.iris_mm(), EyeLens::of(p), g));
  CHECK_FALSE(EyeSurfaces::from_eye(p.shape(), 2.0 * p.shape().cornea_radius_mm + 1.0, EyeLens::of(p), g));  // an iris wider than the cornea's sphere
  EyeLens thin = EyeLens::of(p);
  thin.thickness_mm = 0.0;
  CHECK_FALSE(EyeSurfaces::from_eye(p.shape(), p.iris_mm(), thin, g));
  EyeLens flat = EyeLens::of(p);
  flat.back_radius_mm = 0.0;
  CHECK_FALSE(EyeSurfaces::from_eye(p.shape(), p.iris_mm(), flat, g));
  EyeLens air = EyeLens::of(p);
  air.index = 1.0;
  CHECK_FALSE(EyeSurfaces::from_eye(p.shape(), p.iris_mm(), air, g));
}

TEST_CASE("P1 through the shared tracer is the cornea's mirror: the same pixel as the closed form", "[eye-purkinje]") {
  Eye3D eye = eye_seen({.x = 2, .y = 31, .z = -1}, 60, 8, -20, 12 / 4.8e-3);
  const EyeSurfaces g = surfaces_of(eye);
  const std::vector<Vec3> lights = {eye.camera.position() + 25.0 * eye.camera.right(), eye.camera.position() - 40.0 * eye.camera.down()};
  int n = 0;
  for (const double h : {0.0, 6.0, -9.0, 12.0}) {
    for (const double v : {0.0, 5.0, -7.0}) {
      const Vec3 axis = pupil_axis_of(eye, fick_direction(h, v), 0.0);
      for (const Vec3& light : lights) {
        double x = 0, y = 0, gx = 0, gy = 0;
        if (!eye_glint(eye, axis, light, gx, gy, true)) continue;  // off the cornea's cap: the tracer's P1 is the cornea's, so not there either
        INFO("turned (" << h << ", " << v << ")");
        REQUIRE(eye_purkinje(eye, g, axis, light, 0, x, y));
        CHECK(x == Approx(gx).margin(2e-4));
        CHECK(y == Approx(gy).margin(2e-4));
        ++n;
      }
    }
  }
  CHECK(n >= 12);
}

TEST_CASE("P1 and P4 of a distant light, from a distant camera, are where the first-order optics put them", "[eye-purkinje]") {
  // The matrices of `purkinje_of` give the images' depth behind the apex and how far each moves across the axis per radian of the light's direction (P1 +r/2, P4
  // inverted); the traced rays, with the light and the camera 2 m away and the light 0.04 rad off the axis, must give the same up to the aberration of that angle and
  // the distances' perspective (a few tenths of a percent). The eye model's lens is the population's, and the eye's iris where its entrance pupil puts it (the entry's
  // own lens depth differs a little: the optics are compared on the eye model's surfaces, so the matrices take theirs).
  const EyePopulation& p = human();
  Eye3D eye = eye_seen({.x = 0, .y = 0, .z = 0}, 2000, 0, 0, 40000);
  const EyeSurfaces g = surfaces_of(eye);
  const double apex = g.c1 + g.r1;
  const Purkinje pk = purkinje_of({.cornea_radius_mm = g.r1,
                                   .cornea_offset_mm = g.c1,
                                   .lens_depth_mm = apex - g.iris_x,
                                   .lens_thickness_mm = p.mm(p.optics.lens_thickness),
                                   .lens_front_radius_mm = g.r3,
                                   .lens_back_radius_mm = g.r4,
                                   .lens_index = g.n_lens},
                                  eye.shape.pupil_distance_mm);
  REQUIRE(pk.valid());
  const Vec3 axis{.x = 1, .y = 0, .z = 0};  // straight at the camera, which looks along -x from +x
  const double alpha = 0.04;
  // The light 2 m away, `alpha` rad off the axis along the camera's right.
  const Vec3 across = eye.camera.right();
  const Vec3 light = eye.camera.position() + 2000.0 * std::tan(alpha) * across;
  // The eye's axis is the direction to the camera and the light's angle is measured from it: the angle at the eye between the axis and the light.
  const Vec3 to_light = unit(light - eye_center_at(eye, axis)), axis_dir = unit(eye.camera.position() - eye_center_at(eye, axis));
  const double angle = std::acos(dot(to_light, axis_dir));
  const Vec3 axis_here = axis_dir;
  for (const int k : {0, 3}) {
    CAPTURE(k);
    double x = 0, y = 0;
    REQUIRE(eye_purkinje(eye, g, axis_here, light, k, x, y));
    // Where the first-order image is: its depth behind the apex on the axis, its height gain × angle toward the light's side.
    const double depth = k == 0 ? pk.p1_depth_mm : pk.p4_depth_mm, gain = k == 0 ? pk.p1_gain_mm : pk.p4_gain_mm;
    const Vec3 side = unit(to_light - dot(to_light, axis_dir) * axis_dir);
    const Vec3 image = eye_center_at(eye, axis_here) + (apex - depth) * axis_dir + (gain * angle) * side;
    double px = 0, py = 0;
    REQUIRE(eye.camera.project(image, px, py));
    // The same image straight on the axis, to measure the deviation against the displacement (px).
    double ax = 0, ay = 0;
    REQUIRE(eye.camera.project(eye_center_at(eye, axis_here) + (apex - depth) * axis_dir, ax, ay));
    const double moved = std::hypot(px - ax, py - ay);
    CHECK(moved > 2.0);  // a displacement worth measuring
    CHECK(std::hypot(x - px, y - py) < 0.01 * moved + 0.05);
  }
}

TEST_CASE("P1 and P4 do not change when the eye, the camera and the light move together", "[eye-purkinje]") {
  // The head's place is nothing to the optics: only where the eye is against the camera and the light shows.
  const Vec3 a{.x = 2, .y = 31, .z = -1}, shift{.x = 17, .y = -23, .z = 11};
  Eye3D eye = eye_seen(a, 60, 8, -20, 12 / 4.8e-3);
  Eye3D moved = eye;
  moved.rest_center = eye.rest_center + shift;
  moved.camera.frame_from_camera.translation = eye.camera.frame_from_camera.translation + shift;
  const EyeSurfaces g = surfaces_of(eye);
  const Vec3 light = eye.camera.position() + 25.0 * eye.camera.right();
  for (const double h : {0.0, 7.0, -8.0}) {
    const Vec3 axis = pupil_axis_of(eye, fick_direction(h, 3.0), 0.0);
    for (const int k : {0, 3}) {
      double x = 0, y = 0, mx = 0, my = 0;
      REQUIRE(eye_purkinje(eye, g, axis, light, k, x, y));
      REQUIRE(eye_purkinje(moved, g, axis, light + shift, k, mx, my));
      CHECK(mx == Approx(x).margin(1e-6));
      CHECK(my == Approx(y).margin(1e-6));
    }
  }
}

TEST_CASE("P4 follows the lens: a thicker lens or a different back radius moves it, and the light moves it", "[eye-purkinje]") {
  Eye3D eye = eye_seen({.x = 2, .y = 31, .z = -1}, 60, 8, -20, 12 / 4.8e-3);
  const Vec3 light = eye.camera.position() + 25.0 * eye.camera.right();
  const Vec3 axis = pupil_axis_of(eye, fick_direction(5.0, 2.0), 0.0);
  auto p4 = [&](double thickness, double back, const Vec3& l, double& x, double& y) {
    EyeLens lens = EyeLens::of(human());
    lens.thickness_mm = thickness;
    lens.back_radius_mm = back;
    EyeSurfaces g;
    REQUIRE(EyeSurfaces::from_eye(eye.shape, eye.iris_mm, lens, g));
    REQUIRE(eye_purkinje(eye, g, axis, l, 3, x, y));
  };
  const double t = human().mm(human().optics.lens_thickness), b = human().mm(human().optics.lens_back_radius);
  double x0, y0, x1, y1, x2, y2, x3, y3;
  p4(t, b, light, x0, y0);
  p4(t + 0.3, b, light, x1, y1);
  p4(t, b + 0.5, light, x2, y2);
  p4(t, b, light + 20.0 * eye.camera.right(), x3, y3);
  CHECK(std::hypot(x1 - x0, y1 - y0) > 0.5);  // px: what a fit can tell
  CHECK(std::hypot(x2 - x0, y2 - y0) > 0.5);
  CHECK(std::hypot(x3 - x0, y3 - y0) > 2.0);  // P4 follows the light's place (the old model, a point on the pupil's axis, did not)
}

TEST_CASE("the pupil through the cornea: straight on nothing moves it, from the side it moves about a pixel, and the cornea as one surface agrees", "[eye-purkinje]") {
  // Looking straight on, the entrance pupil is where the iris shows: the refraction moves nothing.
  {
    const Eye3D eye = eye_seen({.x = 0, .y = 0, .z = 0}, 343, 0, 0, 12865);
    const Vec3 axis = unit(eye.camera.position() - eye_center_at(eye, Vec3{.x = 1, .y = 0, .z = 0}));
    double dx = 1, dy = 1;
    REQUIRE(eye_pupil_refraction(eye, axis, 0.0, kNaN, dx, dy));
    CHECK(std::abs(dx) < 1e-3);
    CHECK(std::abs(dy) < 1e-3);
  }
  // The camera 29° off the axis, as the DPI rig's is: the tracer's pupil is a pixel or so from the entrance pupil's straight image (a few hundredths of a
  // millimeter), and where the engine's other refraction, the cornea as one surface (what the iris's pattern is drawn with), puts it, to a fraction of a pixel.
  for (const double elevation : {29.0, -29.0, 15.0}) {
    CAPTURE(elevation);
    const Eye3D eye = eye_seen({.x = 0, .y = 0, .z = 0}, 343, 0, elevation, 12865);
    const Vec3 axis{.x = 1, .y = 0, .z = 0};
    double dx = 0, dy = 0, x0 = 0, y0 = 0;
    REQUIRE(eye_pupil_refraction(eye, axis, 0.0, kNaN, dx, dy));
    REQUIRE(eye.camera.project(eye_on_axis(eye, axis, eye.shape.pupil_distance_mm), x0, y0));
    const double moved = std::hypot(dx, dy);
    CHECK(moved > 0.1);
    CHECK(moved < 3.0);
    double x = x0, y = y0;
    REQUIRE(eye_show_through_cornea(eye, axis, eye_on_axis(eye, axis, real_pupil_distance_mm(eye.shape)), x, y));
    CHECK(std::hypot((x - x0) - dx, (y - y0) - dy) < 0.4);
    // The pupil off the axis by its decentration (a third of a millimeter): the ray is aimed at where the pupil is, and the bend is not quite the same (a fraction of a
    // pixel, more from below: the cornea bends the ray by where on the iris it is aimed).
    Eye3D off = eye;
    off.pupil_decentration_h = 2.0;
    off.pupil_decentration_v = 3.5;
    double ox = 0, oy = 0;
    REQUIRE(eye_pupil_refraction(off, axis, 0.0, kNaN, ox, oy));
    CHECK(std::hypot(ox - dx, oy - dy) < 1.0);
    CHECK(std::hypot(ox - dx, oy - dy) > 0.0);
  }
}
