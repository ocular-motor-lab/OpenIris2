// The eye model in 3D, through the camera's lens (PLUGINS-SPEC 8.5.3), and the fit with priors it's
// fitted with.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <algorithm>
#include <cmath>
#include <random>
#include <vector>

#include "openiris/eye_model.hpp"
#include "openiris/geometry.hpp"
#include "openiris/prior_fit.hpp"
#include "openiris/rendered_eye.hpp"
#include "openiris/rig.hpp"

using namespace oi;
using Catch::Matchers::WithinAbs;

namespace {
constexpr double kPi = 3.14159265358979323846;
double angle_deg(const Vec3& a, const Vec3& b) { return std::atan2(norm(cross(a, b)), dot(a, b)) * 180 / kPi; }
}  // namespace

TEST_CASE("a fit with priors: held, flat and in between, and how much each owes the data") {
  // y = a + b x, measured at x = 0..9 with a spread of 0.1: a's prior strong, b's none.
  std::vector<double> xs, ys;
  for (int k = 0; k < 10; ++k) {
    xs.push_back(k);
    ys.push_back(2.0 + 0.5 * k);
  }
  auto line = [&](const std::vector<double>& v, std::vector<double>& r) {
    r.clear();
    for (std::size_t k = 0; k < xs.size(); ++k) r.push_back((v[0] + v[1] * xs[k] - ys[k]) / 0.1);
    return true;
  };
  std::vector<PriorParameter> p = {{.name = "a", .value = 0, .mean = 0, .width = 1e-3}, {.name = "b", .value = 0}};
  REQUIRE(fit_with_priors(p, line));
  CHECK(std::abs(p[0].value) < 0.01);  // held near its mean: the data barely move it
  CHECK(p[0].from_data < 0.01);
  CHECK(p[1].from_data == 1.0);  // no prior: all the data's
  // With a loose prior on a, the data give both.
  p = {{.name = "a", .value = 0, .mean = 0, .width = 100}, {.name = "b", .value = 0}};
  REQUIRE(fit_with_priors(p, line));
  CHECK_THAT(p[0].value, WithinAbs(2.0, 1e-6));
  CHECK_THAT(p[1].value, WithinAbs(0.5, 1e-6));
  CHECK(p[0].from_data > 0.99);
  // Held: where it starts, whatever the data.
  p = {{.name = "a", .value = 1.5, .mean = 0, .width = 0}, {.name = "b", .value = 0}};
  REQUIRE(fit_with_priors(p, line));
  CHECK(p[0].value == 1.5);
  CHECK(p[0].spread == 0.0);
  // Only their product seen (y = a b x): one prior tells them apart, and the other is the data's.
  auto product = [&](const std::vector<double>& v, std::vector<double>& r) {
    r.clear();
    for (std::size_t k = 0; k < xs.size(); ++k) r.push_back((v[0] * v[1] * xs[k] - 1.2 * xs[k]) / 0.1);
    return true;
  };
  p = {{.name = "size", .value = 1, .mean = 1, .width = 0.01}, {.name = "depth", .value = 1, .mean = 1, .width = 10}};
  REQUIRE(fit_with_priors(p, product));
  CHECK_THAT(p[0].value * p[1].value, WithinAbs(1.2, 1e-4));
  CHECK_THAT(p[0].value, WithinAbs(1.0, 0.01));  // its strong prior keeps it
  CHECK(p[0].from_data < 0.1);
  CHECK(p[1].from_data > 0.9);
}

TEST_CASE("the eye in 3D: through the camera's pinhole and back exactly") {
  Eye3D eye;
  eye.center = {.x = 2, .y = 31, .z = -1};
  eye.shape = EyeShape{}.scaled_to(11.0);
  eye.kappa_h = 4.5;
  eye.kappa_v = 1.0;
  CameraRig rig = camera_facing(CameraRig{}, eye.center, 60, 8, -20);
  rig.focal_length = 12;
  rig.pixel_size = 4.8;
  rig.sensor_width = 800;
  rig.sensor_height = 600;
  for (const bool mirror : {true, false}) {
    rig.mirror = mirror;
    eye.camera = rig_camera(rig);
    std::mt19937 rng(3);
    std::uniform_real_distribution<double> u(-25, 25);
    for (int i = 0; i < 200; ++i) {
      const Vec3 line = fick_direction(u(rng), u(rng));
      const double torsion = u(rng) / 5;
      double x = 0, y = 0;
      REQUIRE(eye_project(eye, line, torsion, x, y));
      Vec3 axis;
      REQUIRE(eye_pupil_axis(eye, x, y, axis));
      const Vec3 want = pupil_axis_of(eye, line, torsion);
      CHECK(angle_deg(axis, want) < 1e-9);
      CHECK(angle_deg(line_of_sight(axis, eye.kappa_h, eye.kappa_v, torsion), line) < 1e-9);
    }
  }
}

TEST_CASE("the eye in 3D against the rendered eyes: the pupil seen through the cornea", "[rendered]") {
  // Le Grand's eye where the rendered eyes put it, the rig's camera as they place it: where the
  // model says the pupil shows, and the pupil's axis back from where it does show.
  RenderedEyeParams p;
  p.motion = 0;
  p.torsion = 0;
  for (const Eye e : kEyes) {
    INFO(to_string(e));
    const int camera = index(e);
    Eye3D eye;
    eye.center = rendered_subject_eye(p, e);
    eye.kappa_h = e == Eye::Left ? p.kappa : -p.kappa;  // nasal: to the subject's right for the left eye
    eye.camera = rig_camera(rendered_camera_rig(p, camera));
    REQUIRE(eye.camera.lens.known);
    double worst_px = 0, worst_deg = 0;
    for (double h = -20; h <= 20; h += 10) {
      for (double v = -15; v <= 15; v += 15) {
        const RenderedEyeTruth t = rendered_eye_truth(p, camera, e, rendered_eye_looking(e, 0, h, v, p));
        if (!std::isfinite(t.pupil_x)) continue;
        double x = 0, y = 0;
        REQUIRE(eye_project(eye, t.gaze, listing_torsion(t.orientation), x, y));
        worst_px = std::max(worst_px, std::hypot(x - t.pupil_x, y - t.pupil_y));
        Vec3 axis;
        REQUIRE(eye_pupil_axis(eye, t.pupil_x, t.pupil_y, axis));
        worst_deg = std::max(worst_deg, angle_deg(axis, t.optical_axis));
      }
    }
    WARN(to_string(e) << " eye: the pupil within " << worst_px << " px of where the cornea shows it, the pupil's axis back "
                      << "within " << worst_deg << "° over ±20° × ±15°");
    CHECK(worst_deg < 2.0);

    // What a grid would fit (its center, its size and kappa, each with its prior) to where the
    // rendered pupils show on a 5 × 5 grid: what's left is what a sphere can't say of the pupil
    // seen through the cornea.
    std::vector<std::pair<RenderedEyeTruth, Vec3>> seen;
    for (double h = -20; h <= 20; h += 10) {
      for (double v = -15; v <= 15; v += 7.5) {
        const RenderedEyeTruth t = rendered_eye_truth(p, camera, e, rendered_eye_looking(e, 0, h, v, p));
        if (std::isfinite(t.pupil_x)) seen.emplace_back(t, t.gaze);
      }
    }
    std::vector<PriorParameter> q = {
        {.name = "x", .value = eye.center.x, .mean = eye.center.x, .width = 2, .step = 1e-3},
        {.name = "y", .value = eye.center.y, .mean = eye.center.y, .width = 10, .step = 1e-3},
        {.name = "z", .value = eye.center.z, .mean = eye.center.z, .width = 10, .step = 1e-3},
        {.name = "size", .value = 10.4, .mean = 10.4, .width = 1, .step = 1e-3},
        {.name = "kappa_h", .value = eye.kappa_h, .mean = eye.kappa_h, .width = 2, .step = 1e-3},
        {.name = "kappa_v", .value = 0, .mean = 0, .width = 2, .step = 1e-3}};
    auto with = [&](const std::vector<double>& v) {
      Eye3D m = eye;
      m.center = {.x = v[0], .y = v[1], .z = v[2]};
      m.shape = EyeShape{}.scaled_to(v[3]);
      m.kappa_h = v[4];
      m.kappa_v = v[5];
      return m;
    };
    constexpr double kPx = 0.5;  // how well a pupil's center is found
    REQUIRE(fit_with_priors(q, [&](const std::vector<double>& v, std::vector<double>& r) {
      r.clear();
      const Eye3D m = with(v);
      for (const auto& [t, line] : seen) {
        double x = 0, y = 0;
        if (!eye_project(m, line, listing_torsion(t.orientation), x, y)) return false;
        r.push_back((x - t.pupil_x) / kPx);
        r.push_back((y - t.pupil_y) / kPx);
      }
      return true;
    }));
    const Eye3D fitted = with({q[0].value, q[1].value, q[2].value, q[3].value, q[4].value, q[5].value});
    double gaze_worst = 0;
    for (const auto& [t, line] : seen) {
      Vec3 axis;
      REQUIRE(eye_pupil_axis(fitted, t.pupil_x, t.pupil_y, axis));
      gaze_worst = std::max(gaze_worst, angle_deg(line_of_sight(axis, fitted.kappa_h, fitted.kappa_v, listing_torsion(t.orientation)), line));
    }
    WARN(to_string(e) << " eye fitted: depth " << q[0].value - eye.center.x << " mm (" << q[0].from_data << " the data's), size "
                      << q[3].value << " mm (" << q[3].from_data << "), kappa " << q[4].value << ", " << q[5].value
                      << "; gaze within " << gaze_worst << "°");
    CHECK(gaze_worst < 0.5);
  }
}
