// The eye's conic surfaces (src/core/eye_model/eye_trace.cpp, eye_projection.cpp, eye_optics.cpp): the cornea's and the lens's asphericity (D619). A conic with
// constant 0 is the sphere the tracer always had; a conic's points satisfy its equation and its normal is the equation's gradient; rays traced through an
// aspheric eye come out where an independently written model (the Python one the constants were fitted with, from scratch) puts them; the cornea's glint, a
// closed form on the conic, agrees with the traced one; paraxially the constants change nothing (the vertex radii give the first-order optics).
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <initializer_list>

#include "openiris/eye_model.hpp"
#include "openiris/eye_population.hpp"
#include "openiris/eye_purkinje.hpp"
#include "openiris/eye_surfaces.hpp"
#include "openiris/eye_trace.hpp"
#include "openiris/rig.hpp"

using namespace oi;
using Catch::Approx;

namespace {

/// F(p) = rho² + (1 + q) w² - 2 R w, w = vertex - x: zero on the conic.
double equation(const Conic& s, const Vec3& p) {
  const double w = s.vertex - p.x;
  return p.y * p.y + p.z * p.z + (1.0 + s.q) * w * w - 2.0 * s.radius * w;
}

/// A hand-built eye (numbers in mm): the cornea of vertex radius 7.788 whose sphere's center is 4.72 from B, a posterior cornea through the iris's root, the iris
/// plane at 9.9 which is the lens's front vertex (radius 10.2), the lens's back 3.6 behind it (radius 6.0) and the human conic constants. The same numbers the
/// golden rays below were traced with.
EyeSurfaces aspheric_eye() {
  EyeSurfaces g;
  g.c1 = 4.72;
  g.r1 = 7.788;
  g.c2 = 3.58307523459167;
  g.r2 = 8.37577091925448;
  g.iris_x = 9.9;
  g.iris_r = 5.5;
  g.c3 = g.iris_x - 10.2;
  g.r3 = 10.2;
  g.r4 = 6.0;
  g.c4 = g.iris_x - 3.6 + g.r4;
  g.n_lens = 1.42;
  g.n_cortex = 1.386;
  g.limbus_x = 9.86105475559248;
  g.q1 = -0.26;
  g.q3 = -3.13;
  g.q4 = -1.0;
  return g;
}

}  // namespace

TEST_CASE("a conic with constant 0 is the sphere: the same roots and normals", "[eye-conic]") {
  const double cx = 4.7, r = 7.8;
  const Conic sphere{.vertex = cx + r, .radius = r, .q = 0.0};
  for (const Vec3 o : {Vec3{.x = 60, .y = 1, .z = -2}, Vec3{.x = 9, .y = 0.5, .z = 0.2}, Vec3{.x = 4.7, .y = 0, .z = 0}}) {
    for (const Vec3 target : {Vec3{.x = 12, .y = 2, .z = 1}, Vec3{.x = 11, .y = -3, .z = 0.5}, Vec3{.x = 3, .y = 1, .z = -1}}) {
      const Vec3 d = unit(target - o);
      // The sphere's roots from the formula everyone knows.
      const Vec3 oc{.x = o.x - cx, .y = o.y, .z = o.z};
      const double b = dot(oc, d), disc = b * b - (dot(oc, oc) - r * r);
      double want = -1;
      if (disc >= 0) {
        if (-b - std::sqrt(disc) > 1e-9) want = -b - std::sqrt(disc);
        else if (-b + std::sqrt(disc) > 1e-9) want = -b + std::sqrt(disc);
      }
      double t = -1;
      const bool hit = eye_trace::nearest_root(o, d, sphere, t);
      CHECK(hit == (want > 0));
      if (hit && want > 0) {
        CHECK(t == Approx(want).epsilon(1e-12));
        const Vec3 p = o + t * d;
        const Vec3 n = eye_trace::normal(sphere, p), expect = (1.0 / r) * (p - Vec3{.x = cx, .y = 0, .z = 0});
        CHECK(n.x == Approx(expect.x).margin(1e-12));
        CHECK(n.y == Approx(expect.y).margin(1e-12));
        CHECK(n.z == Approx(expect.z).margin(1e-12));
      }
    }
  }
}

TEST_CASE("a conic's roots are on it and its normal is the equation's gradient", "[eye-conic]") {
  // The cornea (a prolate ellipsoid), the lens's front (a hyperboloid) and back (a paraboloid, bulging the other way).
  const EyeSurfaces g = aspheric_eye();
  for (const Conic s : {g.anterior(), g.lens_front(), g.lens_back(), g.posterior()}) {
    CAPTURE(s.vertex, s.radius, s.q);
    // A ray that crosses the surface near its vertex, from 3 mm out on the side the surface bulges toward (a hyperboloid has a second sheet farther out).
    const double side = s.radius > 0 ? 1.0 : -1.0;
    for (const double ty : {-1.5, 0.0, 0.7, 2.0}) {
      const Vec3 o{.x = s.vertex + side * 3.0, .y = 0.3, .z = -0.2}, target{.x = s.vertex - side * 0.5, .y = ty, .z = 0.4 * ty};
      const Vec3 d = unit(target - o);
      double t;
      REQUIRE(eye_trace::nearest_root(o, d, s, t));
      const Vec3 p = o + t * d;
      CHECK(std::abs(equation(s, p)) < 1e-9);
      // The normal against the gradient by differences.
      constexpr double h = 1e-6;
      const Vec3 grad{.x = (equation(s, p + Vec3{.x = h, .y = 0, .z = 0}) - equation(s, p - Vec3{.x = h, .y = 0, .z = 0})) / (2 * h),
                      .y = (equation(s, p + Vec3{.x = 0, .y = h, .z = 0}) - equation(s, p - Vec3{.x = 0, .y = h, .z = 0})) / (2 * h),
                      .z = (equation(s, p + Vec3{.x = 0, .y = 0, .z = h}) - equation(s, p - Vec3{.x = 0, .y = 0, .z = h})) / (2 * h)};
      // F is positive outside the surface (on the side it bulges toward) and negative inside: its gradient is the outward normal, whichever way it bulges.
      const Vec3 n = eye_trace::normal(s, p), gradient = unit(grad);
      CHECK(n.x == Approx(gradient.x).margin(1e-6));
      CHECK(n.y == Approx(gradient.y).margin(1e-6));
      CHECK(n.z == Approx(gradient.z).margin(1e-6));
    }
  }
}

TEST_CASE("a paraboloid met along its axis has one root", "[eye-conic]") {
  // The lens's back surface (constant -1) is a paraboloid: a ray exactly along the axis meets it once (the quadratic's leading term is 0).
  const EyeSurfaces g = aspheric_eye();
  double t = -1;
  REQUIRE(eye_trace::nearest_root(Vec3{.x = g.iris_x, .y = 0, .z = 0}, Vec3{.x = -1, .y = 0, .z = 0}, g.lens_back(), t));
  CHECK(t == Approx(3.6).epsilon(1e-12));
}

TEST_CASE("rays through an aspheric eye leave it where the independently written model has them", "[eye-conic]") {
  // Four rays from a camera 60 mm out; P1 and P4 exit points and directions, from the Python model (the one the constants were fitted with).
  struct Golden {
    Vec3 o, d, p1, d1, p4, d4;
  };
  const Golden rays[] = {
      {{.x = 60.0, .y = 0.5, .z = -0.3}, {.x = -0.999832545466126, .y = 0.010636516441129, .z = 0.0148911230175806},
       {.x = 12.432035056261, .y = 1.00604218025254, .z = 0.408459052353559}, {.x = 0.95690152050341, .y = 0.265242246703573, .z = 0.1182625495324},
       {.x = 12.4116304619998, .y = -1.1312564139779, .z = -0.463074945028843}, {.x = 0.91338239274564, .y = -0.373376476615736, .z = -0.162242446148561}},
      {{.x = 60.0, .y = -1.2, .z = 0.8}, {.x = -0.996107052133036, .y = 0.0784169381466433, .z = -0.0402681574266547},
       {.x = 11.9840195429222, .y = 2.57998144023804, .z = -1.14107155039251}, {.x = 0.68474710493633, .y = 0.664420102145026, .z = -0.299445036938181},
       {.x = 11.7340084905334, .y = -3.11884390960606, .z = 1.37302509262858}, {.x = 0.438610379904364, .y = -0.820788389151993, .z = 0.36596086522117}},
      {{.x = 60.0, .y = 0.0, .z = 0.0}, {.x = -0.999970324208021, .y = 0.00641006618082065, .z = 0.00427337745388043},
       {.x = 12.4993985546597, .y = 0.304491034906027, .z = 0.202994023270685}, {.x = 0.994834001139747, .y = 0.0844656469024901, .z = 0.0563104312683267},
       {.x = 12.4972936226946, .y = -0.339694363033301, .z = -0.226462908688867}, {.x = 0.989628250287166, .y = -0.119525773243224, .z = -0.0796838488288161}},
      {{.x = 60.0, .y = 2.0, .z = 1.0}, {.x = -0.9963420345066, .y = -0.0847950667665191, .z = 0.0105993833458149},
       {.x = 12.0753407024242, .y = -2.07869440830433, .z = 1.50983680103804}, {.x = 0.73941202761382, .y = -0.567947634371484, .z = 0.361531932243689},
       {.x = 11.8858477717672, .y = 2.46114768130202, .z = -1.82947011055244}, {.x = 0.526102431565467, .y = 0.702568349322888, .z = -0.479180494209245}}};
  const EyeSurfaces g = aspheric_eye();
  auto same = [](const Vec3& a, const Vec3& b) {
    CHECK(a.x == Approx(b.x).margin(1e-9));
    CHECK(a.y == Approx(b.y).margin(1e-9));
    CHECK(a.z == Approx(b.z).margin(1e-9));
  };
  for (const Golden& r : rays) {
    eye_trace::Path e;
    eye_trace::trace(g, g.iris_r, r.o, r.d, e, 3);
    REQUIRE(e.ok[0]);
    REQUIRE(e.ok[3]);
    same(e.eo[0], r.p1);
    same(e.ed[0], r.d1);
    same(e.eo[3], r.p4);
    same(e.ed[3], r.d4);
  }
}

TEST_CASE("the glint's closed form on the conic cornea is the traced one", "[eye-conic]") {
  // eye_glint solves the law of reflection on the conic in closed form (a point from a normal); the tracer finds P1 by Newton on the pixel. Both on the model's
  // cornea, turned far enough that the cornea is not its sphere any more (the asphericity's effect at 30 deg is about 0.1 mm: some pixels at 12 px per mm).
  const EyePopulation* human = EyePopulations::instance().find("human");
  REQUIRE(human != nullptr);
  Eye3D eye;
  eye.rest_center = {.x = 2, .y = 31, .z = -1};
  eye.shape = human->shape();
  eye.vertical_to_horizontal_ratio = human->vertical_to_horizontal_ratio.mean;
  eye.iris_mm = human->iris_mm();
  CameraRig rig = camera_facing(CameraRig{}, eye.rest_center, 60, 8, -20);
  rig.focal_px = 12 / 4.8e-3;
  rig.sensor_width = 1600;
  rig.sensor_height = 1200;
  eye.camera = rig_camera(rig);
  REQUIRE(eye.camera.lens.known);
  EyeSurfaces g;
  REQUIRE(EyeSurfaces::from_eye(eye.shape, eye.iris_mm, EyeLens::of(*human), g));
  CHECK(g.q1 == kCorneaAsphericity);  // the eye model's surfaces have the constants
  const Vec3 light = eye.camera.position() + 25.0 * eye.camera.right();
  int n = 0;
  for (const double h : {-30.0, -15.0, 0.0, 15.0, 30.0}) {
    for (const double v : {-20.0, 0.0, 20.0}) {
      const Vec3 axis = pupil_axis_of(eye, fick_direction(h, v), 0.0);
      double x = 0, y = 0, gx = 0, gy = 0;
      if (!eye_glint(eye, axis, light, gx, gy, true)) continue;
      INFO("turned (" << h << ", " << v << ")");
      REQUIRE(eye_purkinje(eye, g, axis, light, 0, x, y));
      CHECK(x == Approx(gx).margin(2e-4));
      CHECK(y == Approx(gy).margin(2e-4));
      ++n;
    }
  }
  CHECK(n >= 8);
}

TEST_CASE("paraxially the conic constants change nothing: the vertex radii give the first-order optics", "[eye-conic]") {
  // P1 and P4 of a light on the axis of an eye seen straight on are the surfaces' vertex's images: the same pixels for the sphere and the conic, to the
  // aberration of the rays a millimeter off the axis (a few hundredths of a pixel); a turn of the eye changes them by far more.
  const EyePopulation* human = EyePopulations::instance().find("human");
  REQUIRE(human != nullptr);
  Eye3D eye;
  eye.rest_center = {.x = 0, .y = 0, .z = 0};
  eye.shape = human->shape();
  eye.vertical_to_horizontal_ratio = human->vertical_to_horizontal_ratio.mean;
  eye.iris_mm = human->iris_mm();
  CameraRig rig = camera_facing(CameraRig{}, eye.rest_center, 2000, 0, 0);
  rig.focal_px = 40000;
  rig.sensor_width = 1600;
  rig.sensor_height = 1200;
  eye.camera = rig_camera(rig);
  REQUIRE(eye.camera.lens.known);
  EyeSurfaces aspheric, sphere;
  REQUIRE(EyeSurfaces::from_eye(eye.shape, eye.iris_mm, EyeLens::of(*human), aspheric));
  sphere = aspheric;
  sphere.q1 = sphere.q3 = sphere.q4 = 0.0;
  const Vec3 axis = unit(eye.camera.position() - eye_center_at(eye, {.x = 1, .y = 0, .z = 0}));
  const Vec3 light = eye.camera.position() + 2000.0 * 0.01 * eye.camera.right();
  for (const int k : {0, 3}) {
    CAPTURE(k);
    double xa, ya, xs, ys;
    REQUIRE(eye_purkinje(eye, aspheric, axis, light, k, xa, ya));
    REQUIRE(eye_purkinje(eye, sphere, axis, light, k, xs, ys));
    CHECK(std::hypot(xa - xs, ya - ys) < 0.1);
  }
}
