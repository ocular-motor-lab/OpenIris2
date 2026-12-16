// The eye model in 3D, through the camera's lens (PLUGINS-SPEC 8.5.3), and the fit with priors it's
// fitted with.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <algorithm>
#include <cmath>
#include <random>
#include <vector>

#include "openiris/eye_model.hpp"
#include "openiris/eye_p4.hpp"
#include "openiris/eye_population.hpp"
#include "openiris/eye_surfaces.hpp"
#include "openiris/geometry.hpp"
#include "openiris/prior_fit.hpp"
#include "openiris/rendered_eye.hpp"
#include "openiris/rig.hpp"

using namespace oi;
using Catch::Matchers::WithinAbs;

namespace {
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

TEST_CASE("a fit leaves out an outlier far from the model and from the rest, and says which; not a model that misses everything") {
  // A point (x, y) at x = 0..9 on y = 2 + 0.5 x, each a group of two residuals (x and y), one of them 40 spread off.
  std::vector<double> xs, ys;
  for (int k = 0; k < 10; ++k) {
    xs.push_back(k);
    ys.push_back(2.0 + 0.5 * k + (k % 2 ? 0.05 : -0.05));  // noise: the median group is about 0.5 spread
  }
  const double off = 4.0;
  ys[6] += off;
  std::vector<ResidualGroup> groups(xs.size(), ResidualGroup{.size = 1, .set = 0});
  auto line = [&](double slope_error) {
    return [&, slope_error](const std::vector<double>& v, const std::vector<char>& skip, std::vector<double>& r) {
      r.clear();
      for (std::size_t k = 0; k < xs.size(); ++k) r.push_back(skip[k] ? 0.0 : (v[0] + (v[1] + slope_error * xs[k]) * xs[k] - ys[k]) / 0.1);
      return true;
    };
  };
  std::vector<PriorParameter> p = {{.name = "a", .value = 0}, {.name = "b", .value = 0}};
  std::vector<ClippedGroup> dropped;
  REQUIRE(fit_with_clipping(p, groups, line(0.0), dropped));
  REQUIRE(dropped.size() == 1);
  CHECK(dropped[0].group == 6);
  CHECK(dropped[0].length > 5.0);
  CHECK_THAT(p[0].value, WithinAbs(2.0, 0.1));  // the line without it
  CHECK_THAT(p[1].value, WithinAbs(0.5, 0.02));
  // Without the outlier nothing is left out, and with fewer than six of a kind there is nothing to tell an outlier from.
  ys[6] -= off;
  p = {{.name = "a", .value = 0}, {.name = "b", .value = 0}};
  REQUIRE(fit_with_clipping(p, groups, line(0.0), dropped));
  CHECK(dropped.empty());
  ys[6] += off;
  groups.resize(5);
  p = {{.name = "a", .value = 0}, {.name = "b", .value = 0}};
  auto five = [&](const std::vector<double>& v, const std::vector<char>& skip, std::vector<double>& r) {
    r.clear();
    for (std::size_t k = 0; k < 5; ++k) r.push_back(skip[k] ? 0.0 : (v[0] + v[1] * xs[k] - ys[k]) / 0.1);
    return true;
  };
  ys[3] += off;
  REQUIRE(fit_with_clipping(p, groups, five, dropped));
  CHECK(dropped.empty());
  ys[3] -= off;
  // A model that misses every group alike (a curve fitted by a line) is not a set of outliers: each is far from the model, none from
  // the rest.
  groups.assign(xs.size(), ResidualGroup{.size = 1, .set = 0});
  ys[6] -= off;
  p = {{.name = "a", .value = 0}, {.name = "b", .value = 0}};
  REQUIRE(fit_with_clipping(p, groups, line(0.1), dropped));  // data on y = 2 + 0.5 x, the model bent by 0.1 x²: ends 10 spread off
  CHECK(dropped.empty());
}

TEST_CASE("the eye in 3D: through the camera's pinhole and back exactly") {
  Eye3D eye;
  eye.rest_center = {.x = 2, .y = 31, .z = -1};
  eye.shape = EyeShape{}.scaled_to(11.0);
  eye.alpha_h = 4.5;
  eye.alpha_v = 1.0;
  CameraRig rig = camera_facing(CameraRig{}, eye.rest_center, 60, 8, -20);
  rig.focal_px = 12 / 4.8e-3;  // a 12 mm lens on 4.8 µm pixels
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
      CHECK(angle_deg(line_of_sight(axis, eye.alpha_h, eye.alpha_v, torsion), line) < 1e-9);
    }
  }
}

TEST_CASE("alpha and kappa are what a model keeps: the pupil's decentration is alpha less kappa, and a record gives it back") {
  Eye3D eye;
  eye.rest_center = {.x = 2, .y = 31, .z = -1};
  eye.shape = EyeShape{}.scaled_to(11.0);
  eye.iris_mm = 11.8;
  eye.alpha_h = 4.5;
  eye.alpha_v = 1.0;
  eye.pupil_decentration_h = 2.0;
  eye.pupil_decentration_v = 3.5;
  CameraRig rig = camera_facing(CameraRig{}, eye.rest_center, 60, 8, -20);
  rig.focal_px = 12 / 4.8e-3;
  rig.sensor_width = 800;
  rig.sensor_height = 600;
  eye.camera = rig_camera(rig);

  // Kappa is the line of sight from the pupil's axis: alpha from the model's axis, less where the pupil sits off it.
  CHECK_THAT(eye.kappa_h(), WithinAbs(2.5, 1e-12));
  CHECK_THAT(eye.kappa_v(), WithinAbs(-2.5, 1e-12));

  // The record has alpha and kappa, and no decentration of its own; read back, the decentration is what it was.
  const nlohmann::json record = eye_3d_json(eye);
  CHECK(record.contains("alpha_deg"));
  CHECK(record.contains("kappa_deg"));
  CHECK_FALSE(record.contains("pupil_decentration_deg"));
  CHECK_THAT(record["alpha_deg"]["h"].get<double>(), WithinAbs(4.5, 1e-12));
  CHECK_THAT(record["kappa_deg"]["h"].get<double>(), WithinAbs(2.5, 1e-12));
  CHECK_THAT(record["kappa_deg"]["v"].get<double>(), WithinAbs(-2.5, 1e-12));
  Eye3D back;
  REQUIRE(eye_3d_from_model(record, back));
  CHECK_THAT(back.alpha_h, WithinAbs(4.5, 1e-12));
  CHECK_THAT(back.alpha_v, WithinAbs(1.0, 1e-12));
  CHECK_THAT(back.pupil_decentration_h, WithinAbs(2.0, 1e-12));
  CHECK_THAT(back.pupil_decentration_v, WithinAbs(3.5, 1e-12));
  CHECK_THAT(back.kappa_h(), WithinAbs(2.5, 1e-12));

  // A model without kappa (the pupil alone is fitted): the pupil is on the axis and kappa is alpha.
  nlohmann::json alone = record;
  alone.erase("kappa_deg");
  Eye3D on_axis;
  REQUIRE(eye_3d_from_model(alone, on_axis));
  CHECK(on_axis.pupil_decentration_h == 0.0);
  CHECK(on_axis.pupil_decentration_v == 0.0);
  CHECK_THAT(on_axis.kappa_h(), WithinAbs(4.5, 1e-12));
}

TEST_CASE("the pupil's decentration is a turn of the pupil about the cornea's center, fixed in the eye, and the image gives the axis back with it taken off") {
  Eye3D eye;
  eye.rest_center = {.x = 2, .y = 31, .z = -1};
  eye.shape = EyeShape{}.scaled_to(11.0);
  eye.alpha_h = 4.5;
  eye.alpha_v = 1.0;
  CameraRig rig = camera_facing(CameraRig{}, eye.rest_center, 60, 8, -20);
  rig.focal_px = 12 / 4.8e-3;
  rig.sensor_width = 800;
  rig.sensor_height = 600;
  eye.camera = rig_camera(rig);
  const double reach = eye.shape.pupil_distance_mm - eye.shape.cornea_offset_mm;

  // None: the pupil is on the axis, where it was.
  CHECK(norm(eye_pupil_shift(eye, fick_direction(10, 5), 0.0)) == 0.0);

  // 2° to the right and 3.5° up, with no alpha and the eye straight ahead: the pupil on its sphere about the cornea's center, turned as Fick says.
  Eye3D plain = eye;
  plain.alpha_h = plain.alpha_v = 0.0;
  plain.pupil_decentration_h = 2.0;
  plain.pupil_decentration_v = 3.5;
  const Vec3 ahead = eye_pupil_shift(plain, fick_direction(0, 0), 0.0);
  const Vec3 turned = fick_direction(2.0, 3.5);
  CHECK(norm(ahead - reach * (turned - Vec3{.x = 1, .y = 0, .z = 0})) < 1e-12);
  CHECK(ahead.y > 0);  // to the subject's right
  CHECK(ahead.z < 0);  // and up (z is down)
  // Fixed in the eye: the same length at any gaze, and turned with it.
  for (const double h : {-30.0, 10.0, 25.0}) {
    CAPTURE(h);
    const Vec3 shift = eye_pupil_shift(plain, fick_direction(h, 0), 0.0);
    CHECK(std::abs(norm(shift) - norm(ahead)) < 1e-12);
    CHECK(norm(shift - ahead) > 0.01);
  }

  // Through the camera and back, with the pupil's size term too: the axis is the model's, the decentration taken off.
  eye.pupil_decentration_h = 2.0;
  eye.pupil_decentration_v = 3.5;
  eye.pupil_size = {.reference_mm = 4.0, .shift = {0.03, -0.02}, .slope = {}};
  std::mt19937 rng(5);
  std::uniform_real_distribution<double> u(-25, 25);
  for (int i = 0; i < 100; ++i) {
    const Vec3 line = fick_direction(u(rng), u(rng));
    const double torsion = i % 2 == 0 ? 0.0 : u(rng) / 25;  // the image does not say the torsion: taken off at 0, so exact at 0 and within a few hundredths of a degree at 1°
    for (const double diameter : {kNaN, 5.5}) {
      double x = 0, y = 0, x0 = 0, y0 = 0;
      REQUIRE(eye_project(eye, line, torsion, diameter, x, y));
      Eye3D bare = eye;
      bare.pupil_decentration_h = bare.pupil_decentration_v = 0.0;
      bare.pupil_size = {};
      REQUIRE(eye_project(bare, line, torsion, x0, y0));
      CHECK(std::hypot(x - x0, y - y0) > 1.0);  // px: the decentration is seen
      Vec3 axis;
      REQUIRE(eye_pupil_axis(eye, x, y, diameter, axis));
      CHECK(angle_deg(axis, pupil_axis_of(eye, line, torsion)) < (torsion == 0.0 ? 1e-6 : 0.05));
    }
  }
}

TEST_CASE("the eye's two centers: a turn up shows less of the pupil's motion than the same turn aside (PLUGINS-SPEC 8.5.3)") {
  Eye3D eye;
  eye.rest_center = {.x = 2, .y = 31, .z = -1};
  eye.shape = EyeShape{}.scaled_to(11.0);
  eye.alpha_h = 4.5;
  eye.alpha_v = 1.0;
  const double s = eye.shape.pupil_distance_mm;

  // A vertical-to-horizontal ratio of 1 is the sphere: the pupil's axis is the point on the sphere about the center, as it was.
  CameraRig rig = camera_facing(CameraRig{}, eye.rest_center, 60, 8, -20);
  rig.focal_px = 12 / 4.8e-3;
  rig.sensor_width = 800;
  rig.sensor_height = 600;
  eye.camera = rig_camera(rig);
  {
    double x = 0, y = 0;
    Vec3 axis, on_sphere;
    REQUIRE(eye_project(eye, fick_direction(12, -7), 0.0, x, y));
    REQUIRE(eye_pupil_axis(eye, x, y, axis));
    REQUIRE(eye_sphere_point(eye, x, y, s, on_sphere));
    CHECK(norm(axis - on_sphere / s) < 1e-12);
  }

  // The law: the globe's center follows the horizontal part of the visual axis; the pupil's reach is s / ρ
  // aside, s up and down. With no alpha the visual axis is the pupil's.
  Eye3D plain = eye;
  plain.alpha_h = plain.alpha_v = 0.0;
  plain.vertical_to_horizontal_ratio = 0.8;
  const double d = axes_offset_mm(plain);
  CHECK_THAT(d, WithinAbs(s * (1 / 0.8 - 1), 1e-12));
  const Vec3 ahead{.x = 1, .y = 0, .z = 0};
  const Vec3 aside = fick_direction(20, 0), up = fick_direction(0, 20);
  CHECK(norm(eye_center_at(plain, ahead) - plain.rest_center) < 1e-12);
  CHECK_THAT(eye_center_at(plain, aside).y - plain.rest_center.y, WithinAbs(d * aside.y, 1e-12));  // sideways toward the gaze, d · v_y
  CHECK_THAT(eye_center_at(plain, up).y - plain.rest_center.y, WithinAbs(0.0, 1e-12));              // not for a turn up
  CHECK_THAT(eye_center_at(plain, up).z - plain.rest_center.z, WithinAbs(0.0, 1e-12));
  const double reach_aside = std::abs(eye_on_axis(plain, aside, s).y - plain.rest_center.y);
  const double reach_up = std::abs(eye_on_axis(plain, up, s).z - plain.rest_center.z);
  CHECK_THAT(reach_aside, WithinAbs(s / 0.8 * std::sin(20 * kPi / 180), 1e-9));
  CHECK_THAT(reach_up, WithinAbs(s * std::sin(20 * kPi / 180), 1e-9));
  CHECK_THAT(reach_up / reach_aside, WithinAbs(0.8, 1e-9));  // the vertical to horizontal ratio is ρ

  // The kinematics is about the visual axis, not the pupil's (the PI: "the kinematics should be done with regard
  // to the visual axis"): alpha turns the pupil's axis off it, yet looking straight ahead the globe is at rest,
  // and the translation follows the line of sight, not the pupil's axis.
  eye.vertical_to_horizontal_ratio = 0.8;
  CHECK(norm(eye_center_at(eye, pupil_axis_of(eye, ahead, 0.0)) - eye.rest_center) < 1e-9);
  const Vec3 line = fick_direction(20, 5);
  const Vec3 axis_there = pupil_axis_of(eye, line, 0.0);
  CHECK_THAT(eye_center_at(eye, axis_there).y - eye.rest_center.y, WithinAbs(d * line.y, 1e-9));
  CHECK(std::abs(axis_there.y - line.y) > 0.05);  // alpha: the two axes are well apart, and the center followed the line of sight

  // Listing's primary position pitched up (locked at 0 in the model for now): the eye at rest looks along it, its
  // torsion zero there, and the globe's center is at rest there.
  Eye3D pitched = eye;
  pitched.primary_pitch_deg = 7.0;
  const Vec3 primary = fick_direction(0, 7.0);
  CHECK(norm(eye_center_at(pitched, pupil_axis_of(pitched, primary, 0.0)) - pitched.rest_center) < 1e-9);
  CHECK_THAT(listing_torsion(eye_orientation(primary, 0.0, 7.0), 7.0), WithinAbs(0.0, 1e-9));
  const Vec3 elsewhere = fick_direction(-15, 12);
  CHECK_THAT(listing_torsion(eye_orientation(elsewhere, 3.0, 7.0), 7.0), WithinAbs(3.0, 1e-9));
  CHECK(angle_deg(line_of_sight(pupil_axis_of(pitched, elsewhere, 2.0), pitched.alpha_h, pitched.alpha_v, 2.0, 7.0), elsewhere) < 1e-9);

  // Through the camera and back, exactly, whatever the gaze: the ellipsoid's inverse.
  for (const bool mirror : {true, false}) {
    rig.mirror = mirror;
    eye.camera = rig_camera(rig);
    std::mt19937 rng(5);
    std::uniform_real_distribution<double> u(-25, 25);
    for (int i = 0; i < 200; ++i) {
      const Vec3 line = fick_direction(u(rng), u(rng));
      const double torsion = u(rng) / 5;
      double x = 0, y = 0;
      REQUIRE(eye_project(eye, line, torsion, x, y));
      Vec3 axis;
      REQUIRE(eye_pupil_axis(eye, x, y, axis));
      CHECK(angle_deg(axis, pupil_axis_of(eye, line, torsion)) < 1e-9);
      CHECK(angle_deg(line_of_sight(axis, eye.alpha_h, eye.alpha_v, torsion), line) < 1e-9);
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
    eye.rest_center = rendered_subject_eye(p, e);
    eye.alpha_h = e == Eye::Left ? p.alpha : -p.alpha;  // nasal: to the subject's right for the left eye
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

    // What a grid would fit (its center, its size and alpha, each with its prior) to where the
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
        {.name = "x", .value = eye.rest_center.x, .mean = eye.rest_center.x, .width = 2, .step = 1e-3},
        {.name = "y", .value = eye.rest_center.y, .mean = eye.rest_center.y, .width = 10, .step = 1e-3},
        {.name = "z", .value = eye.rest_center.z, .mean = eye.rest_center.z, .width = 10, .step = 1e-3},
        {.name = "size", .value = 10.4, .mean = 10.4, .width = 1, .step = 1e-3},
        {.name = "alpha_h", .value = eye.alpha_h, .mean = eye.alpha_h, .width = 2, .step = 1e-3},
        {.name = "alpha_v", .value = 0, .mean = 0, .width = 2, .step = 1e-3}};
    auto with = [&](const std::vector<double>& v) {
      Eye3D m = eye;
      m.rest_center = {.x = v[0], .y = v[1], .z = v[2]};
      m.shape = EyeShape{}.scaled_to(v[3]);
      m.alpha_h = v[4];
      m.alpha_v = v[5];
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
      gaze_worst = std::max(gaze_worst, angle_deg(line_of_sight(axis, fitted.alpha_h, fitted.alpha_v, listing_torsion(t.orientation)), line));
    }
    WARN(to_string(e) << " eye fitted: depth " << q[0].value - eye.rest_center.x << " mm (" << q[0].from_data << " the data's), size "
                      << q[3].value << " mm (" << q[3].from_data << "), alpha " << q[4].value << ", " << q[5].value
                      << "; gaze within " << gaze_worst << "°");
    CHECK(gaze_worst < 0.5);
  }
}

TEST_CASE("the eye in 3D against the rendered eyes with two centers: the same law in the model and the truth", "[rendered]") {
  // A rendered eye turning about two axes (vertical_to_horizontal_ratio 0.8: the globe moves with the visual axis, as the eye model says) is
  // where the eye model with the same ratio puts its pupil, as near as with one center; the model of one center, off by
  // the pupil's reach.
  RenderedEyeParams p;
  p.motion = 0;
  p.torsion = 0;
  p.vertical_to_horizontal_ratio = 0.8;
  auto worst = [&](double ratio, double& worst_deg) {
    double worst_px = 0;
    worst_deg = 0;
    for (const Eye e : kEyes) {
      const int camera = index(e);
      Eye3D eye;
      eye.rest_center = rendered_subject_eye(p, e);
      eye.alpha_h = e == Eye::Left ? p.alpha : -p.alpha;
      eye.vertical_to_horizontal_ratio = ratio;
      eye.camera = rig_camera(rendered_camera_rig(p, camera));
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
    }
    return worst_px;
  };
  double deg_same = 0, deg_one = 0;
  const double px_same = worst(0.8, deg_same), px_one = worst(1.0, deg_one);
  WARN("two centers: the pupil within " << px_same << " px, its axis back within " << deg_same << "°; one center: " << px_one
                                        << " px, " << deg_one << "°");
  CHECK(deg_same < 2.0);
  CHECK(px_same < px_one);  // the model with the truth's ratio is nearer than the sphere
}

TEST_CASE("an eye population: read from its JSON, and the sizes an eye has are shares of its own radius (PLUGINS-SPEC 8.5.4)") {
  const auto& all = EyePopulations::instance();
  const EyePopulation* human = all.find("human");
  const EyePopulation* le_grand = all.find("le-grand");
  REQUIRE(human);
  REQUIRE(le_grand);
  CHECK(all.find("no such population") == nullptr);
  // An entry as its JSON says it, and back.
  CHECK(EyePopulation::from_json(human->to_json()).to_json() == human->to_json());
  CHECK_THROWS(EyePopulation::from_json(nlohmann::json{{"name", "empty"}}));
  // Le Grand's entry is the constants the model has had: the typical eye, one center, an iris 11.7 mm wide, the eyes 63 mm apart.
  const EyeShape typical = le_grand->shape();
  CHECK_THAT(typical.pupil_distance_mm, WithinAbs(10.4, 1e-12));
  CHECK_THAT(typical.cornea_offset_mm, WithinAbs(5.7, 1e-12));
  CHECK_THAT(typical.cornea_radius_mm, WithinAbs(7.8, 1e-12));
  CHECK_THAT(le_grand->iris_mm(), WithinAbs(11.7, 1e-12));
  CHECK_THAT(le_grand->eye_distance_mm(), WithinAbs(63.0, 1e-12));
  CHECK(le_grand->vertical_to_horizontal_ratio.sd == 0.0);  // held: one center
  // The human's: R is the globe's, the sclera's radius (ORNL's model has 11.5 mm), the vertical reach below the horizontal.
  CHECK_THAT(human->radius_mm, WithinAbs(11.44, 0.01));
  CHECK(human->vertical_to_horizontal_ratio.mean < 1.0);
  // The limbus's plane holds the iris, the cornea's sphere goes through its ring, and the pupil as the camera sees it is a little behind: for every
  // population, whatever its numbers (PLUGINS-SPEC 8.5.4).
  for (const EyePopulation* p : {human, le_grand}) {
    const EyeShape shape = p->shape();
    const double limbus = p->limbus_depth_mm(), half_iris = 0.5 * p->iris_mm();
    CHECK_THAT(limbus * limbus + half_iris * half_iris, WithinAbs(p->globe_radius_mm() * p->globe_radius_mm(), 1e-9));  // the ring is on the globe
    CHECK_THAT(p->globe_radius_mm(), WithinAbs(p->radius_mm, 1e-9));  // and the scale of the program's entries is the globe's radius
    CHECK_THAT((limbus - shape.cornea_offset_mm) * (limbus - shape.cornea_offset_mm) + half_iris * half_iris,
               WithinAbs(shape.cornea_radius_mm * shape.cornea_radius_mm, 1e-9));  // and on the cornea's sphere
    CHECK_THAT(limbus - shape.pupil_distance_mm, WithinAbs(p->mm(p->pupil_offset), 1e-12));
    CHECK(p->mm(p->pupil_offset) > 0.0);  // behind the plane
  }
  // An iris wider than the globe, or than the cornea's sphere, is no eye.
  auto wide = human->to_json();
  wide["iris_radius"]["mean"] = 1.2;
  CHECK_THROWS(EyePopulation::from_json(wide));
  auto flat = human->to_json();
  flat["cornea_radius"]["mean"] = 0.4;  // smaller than the iris's half width
  CHECK_THROWS(EyePopulation::from_json(flat));
  CHECK(human->pupil_min.mean < human->pupil_max.mean);
  // A size an eye has is a share of its radius: a mouse's pupil is 1.3 mm from its center, no human's.
  CHECK(EyeShape::pupil_in_range(1.29, 1.6));
  CHECK_FALSE(EyeShape::pupil_in_range(1.29, human->radius_mm));
  CHECK(EyeShape::pupil_in_range(human->shape().pupil_distance_mm, human->radius_mm));
  // And its cornea's center can sit where it does on such an eye.
  EyeShape mouse{.pupil_distance_mm = 1.29, .cornea_offset_mm = 0.7, .cornea_radius_mm = 1.0};
  CHECK(mouse.plausible());
}

TEST_CASE("the Berkeley eyes: the typical emmetropic and the -2.75 D myopic eye's optics, each with the spread of its individual eyes") {
  // populations/berkeley-eye-models.json, made by scripts/berkeley_populations.py from the authors' table (Hastings, Tiruveedhula & Roorda, J Vis
  // 2024: eyes fitted to measured wavefront aberrations): the means are the representative eye's, the spreads the sample SD of 28 or 20 eyes.
  const auto& all = EyePopulations::instance();
  const EyePopulation* human = all.find("human");
  REQUIRE(human);
  CHECK(all.names().front() == "human");  // the default stays the human
  struct Eye {
    const char* name;
    double cornea, cornea_sd, depth, depth_sd, thickness, thickness_sd, front, front_sd, back, back_sd, axial_sd_rel;
  };
  // In mm, from the table: the cornea's two meridians' mean radius, the cornea's and the aqueous's thickness, the lens.
  const Eye eyes[] = {
      {"berkeley-emmetropic", 7.6925, 0.355, 4.040, 0.418, 3.958, 0.417, 11.545, 1.986, 5.456, 0.512, 0.0376},
      {"berkeley-myopic", 7.7965, 0.335, 4.015, 0.365, 3.807, 0.360, 11.072, 2.540, 5.356, 0.443, 0.0408},
  };
  for (const Eye& want : eyes) {
    INFO(want.name);
    const EyePopulation* p = all.find(want.name);
    REQUIRE(p);
    const auto mm = [&](double fraction) { return fraction * p->radius_mm; };
    CHECK_THAT(mm(p->cornea_radius.mean), WithinAbs(want.cornea, 0.001));
    CHECK_THAT(mm(p->cornea_radius.sd), WithinAbs(want.cornea_sd, 0.002));
    CHECK_THAT(mm(p->optics.lens_depth.mean), WithinAbs(want.depth, 0.001));
    CHECK_THAT(mm(p->optics.lens_depth.sd), WithinAbs(want.depth_sd, 0.002));
    CHECK_THAT(mm(p->optics.lens_thickness.mean), WithinAbs(want.thickness, 0.001));
    CHECK_THAT(mm(p->optics.lens_thickness.sd), WithinAbs(want.thickness_sd, 0.002));
    CHECK_THAT(mm(p->optics.lens_front_radius.mean), WithinAbs(want.front, 0.001));
    CHECK_THAT(mm(p->optics.lens_front_radius.sd), WithinAbs(want.front_sd, 0.003));
    CHECK_THAT(mm(p->optics.lens_back_radius.mean), WithinAbs(want.back, 0.001));
    CHECK_THAT(mm(p->optics.lens_back_radius.sd), WithinAbs(want.back_sd, 0.002));
    CHECK_THAT(p->radius_sd_rel, WithinAbs(want.axial_sd_rel, 0.0005));  // the globe's spread is the axial length's
    CHECK(p->pupil_offset.sd > 0.0);                                      // and the pupil's depth has the spread of the eyes' own
    // The lens's two indices: the uniform one that gives the model's lens its power (the Gullstrand and Le Grand lens has 1.42), the cortex's.
    CHECK(p->optics.lens_index.mean > 1.41);
    CHECK(p->optics.lens_index.mean < 1.43);
    CHECK_THAT(p->optics.cortex_index.mean, WithinAbs(1.371, 1e-9));
    // What the table does not hold is the human's, in mm: the iris, the eyes' distance, the pupil's range, alpha, and the cornea's apex from the center.
    CHECK_THAT(p->iris_mm(), WithinAbs(human->iris_mm(), 1e-4));
    CHECK_THAT(p->eye_distance_mm(), WithinAbs(human->eye_distance_mm(), 1e-3));
    CHECK_THAT(mm(p->pupil_max.mean), WithinAbs(human->pupil_max.mean * human->radius_mm, 1e-4));
    CHECK_THAT(p->alpha_h_deg, WithinAbs(human->alpha_h_deg, 1e-12));
    CHECK_THAT(p->shape().cornea_offset_mm + p->shape().cornea_radius_mm, WithinAbs(human->shape().cornea_offset_mm + human->shape().cornea_radius_mm, 1e-3));
    // It is an eye like any other: the ring on the globe, the cornea's sphere through it, the pupil a little behind the limbus's plane, and a P4.
    const EyeShape shape = p->shape();
    const double limbus = p->limbus_depth_mm(), half_iris = 0.5 * p->iris_mm();
    CHECK_THAT(limbus * limbus + half_iris * half_iris, WithinAbs(p->radius_mm * p->radius_mm, 1e-9));
    CHECK_THAT(limbus - shape.pupil_distance_mm, WithinAbs(mm(p->pupil_offset.mean), 1e-12));
    CHECK(mm(p->pupil_offset.mean) > 0.0);
    const Purkinje purkinje = p->purkinje();
    CHECK(std::isfinite(purkinje.p4_depth_mm));
    CHECK(purkinje.p4_depth_mm > 3.0);  // the image of the lens's back, a few mm behind the apex near the lens (the human's is 4.3)
    CHECK(purkinje.p4_depth_mm < 8.0);
    // The rendered eye of the entry has the lens as the entry says: the iris at the lens's front, the two radii, the uniform index.
    const EyeSurfaces drawn = EyeSurfaces::from_population(*p);
    CHECK_THAT(drawn.r3, WithinAbs(want.front, 0.001));
    CHECK_THAT(drawn.r4, WithinAbs(want.back, 0.001));
    CHECK_THAT(drawn.n_lens, WithinAbs(p->optics.lens_index.mean, 1e-12));
    CHECK_THAT((drawn.c1 + drawn.r1) - drawn.iris_x, WithinAbs(want.depth, 0.001));
    CHECK(drawn.r2 > 5.5);  // its posterior cornea is derived, not the models' (6.6): through the iris's root, about 6.15 for these deeper irises
    CHECK(drawn.r2 < 7.5);
    // The pupil's depth behind the apex is about 3.4 mm in these eyes, against the human entry's 3.07 (the model's lens sits 0.4 mm deeper).
    CHECK_THAT(mm(p->pupil_offset.mean) + (p->mm(p->cornea_radius) - std::sqrt(p->mm(p->cornea_radius) * p->mm(p->cornea_radius) - half_iris * half_iris)),
               WithinAbs(3.46, 0.05));
  }
}

TEST_CASE("a kind of eye gives the defaults before a calibration: its typical eye and where its eyes are") {
  for (const std::string& name : EyePopulations::instance().names()) {
    const EyePopulation& pop = *EyePopulations::instance().find(name);
    INFO(name);
    for (const int eye : {0, 1}) {
      const Eye3D typical = pop.typical_eye(eye);
      CHECK_THAT(typical.shape.pupil_distance_mm, WithinAbs(pop.shape().pupil_distance_mm, 1e-12));
      CHECK_THAT(typical.iris_mm, WithinAbs(pop.iris_mm(), 1e-12));
      CHECK_THAT(typical.alpha_h, WithinAbs(eye == 0 ? pop.alpha_h_deg : -pop.alpha_h_deg, 1e-12));  // nasal: the left eye's to the right
      CHECK_THAT(typical.vertical_to_horizontal_ratio, WithinAbs(pop.vertical_to_horizontal_ratio.mean, 1e-12));
    }
    const EyePlaces places = usual_eye_places(pop.eye_distance_mm());
    CHECK_THAT(places[1].y - places[0].y, WithinAbs(pop.eye_distance_mm(), 1e-12));  // the left eye is on the left: -y
    CHECK_THAT(places[0].y + places[1].y, WithinAbs(0.0, 1e-12));
  }
  // The human's and Le Grand's eyes are the 63 mm the head model has always had (to 0.02 mm); a mouse's are not.
  CHECK_THAT(usual_eye_places(EyePopulations::instance().human().eye_distance_mm())[0].y, WithinAbs(usual_eye_places()[0].y, 0.02));  // 5.34 x 11.8 = 63.01
  if (const EyePopulation* mouse = EyePopulations::instance().find("mouse")) CHECK(mouse->eye_distance_mm() < 20.0);
}

TEST_CASE("an edited eye population is kept whole in the settings, and the program's come from its database file") {
  // The database: the file the program ships (populations/eye-models.json), the human first, the default.
  const auto names = EyePopulations::instance().names();
  REQUIRE(names.size() >= 2);
  CHECK(names.front() == "human");
  CHECK(std::find(names.begin(), names.end(), "le-grand") != names.end());

  Settings settings;
  declare_subject(settings);
  // Selecting one by name; the default is the human.
  CHECK(population_of(*settings.snapshot()).name == "human");
  REQUIRE(settings.set(kSubjectPopulation, std::string("le-grand")).empty());
  CHECK(population_of(*settings.snapshot()).name == "le-grand");

  // An edited copy: the radius in mm, every part a fraction of it, so the radius moves the parts with it.
  EyePopulation copy = edited_copy_of(*EyePopulations::instance().find("human"));
  CHECK(copy.name == "human (edited)");
  CHECK(copy.based_on == "human");
  CHECK(edited_copy_of(copy).based_on == "human");  // an edit of an edit is still of the human
  const double pupil_mm = copy.shape().pupil_distance_mm;
  copy.radius_mm *= 1.1;
  CHECK_THAT(copy.shape().pupil_distance_mm, WithinAbs(1.1 * pupil_mm, 1e-12));
  const double offset_mm = copy.mm(copy.pupil_offset);
  const double globe_mm = copy.globe_radius_mm(), center_mm = copy.mm(copy.cornea_offset);
  copy.set_mm(copy.cornea_radius, 8.0);  // a part: its own fraction only; the globe keeps its radius, and the cornea's center follows
  CHECK_THAT(copy.cornea_radius.mean * copy.radius_mm, WithinAbs(8.0, 1e-12));
  CHECK_THAT(copy.shape().cornea_radius_mm, WithinAbs(8.0, 1e-12));
  CHECK_THAT(copy.globe_radius_mm(), WithinAbs(globe_mm, 1e-12));  // R changes only when R is typed (the PI, 2026-11-24)
  CHECK(std::abs(copy.mm(copy.cornea_offset) - center_mm) > 0.1);   // the cornea's center moved, to keep the sphere through the iris's ring on the globe
  CHECK_THAT(copy.mm(copy.pupil_offset), WithinAbs(offset_mm, 1e-12));  // the offset behind the plane is its own number
  CHECK_THAT(copy.shape().pupil_distance_mm, WithinAbs(copy.limbus_depth_mm() - offset_mm, 1e-12));
  CHECK_THAT(copy.limbus_depth_mm(), WithinAbs(std::sqrt(globe_mm * globe_mm - 0.25 * copy.iris_mm() * copy.iris_mm()), 1e-9));  // the ring stays on the globe
  REQUIRE(settings.set(kSubjectPopulationEdited, copy.to_json().dump()).empty());
  REQUIRE(settings.set(kSubjectPopulation, std::string(kEditedPopulation)).empty());
  const EyePopulation read = population_of(*settings.snapshot());
  CHECK(read.name == "human (edited)");
  CHECK_THAT(read.radius_mm, WithinAbs(copy.radius_mm, 1e-12));
  CHECK_THAT(read.cornea_radius.mean, WithinAbs(copy.cornea_radius.mean, 1e-12));
  // Text that is no entry: the human, not a crash.
  REQUIRE(settings.set(kSubjectPopulationEdited, std::string("{\"name\": 3")).empty());
  CHECK(population_of(*settings.snapshot()).name == "human");
}

TEST_CASE("an eye population's globe radius is typed: the cornea's center follows the cornea and the iris, never the other way round") {
  const EyePopulation human = *EyePopulations::instance().find("human");
  const double globe = human.globe_radius_mm();
  CHECK_THAT(globe, WithinAbs(human.radius_mm, 1e-12));
  // The ring of the iris's width is on the globe, and the cornea's sphere goes through it, whatever is typed.
  auto ring_on_globe = [&](const EyePopulation& p) {
    const double half = 0.5 * p.iris_mm(), c1 = p.mm(p.cornea_offset), rc = p.mm(p.cornea_radius);
    const double plane = c1 + std::sqrt(rc * rc - half * half);
    return std::hypot(plane, half);
  };
  CHECK_THAT(ring_on_globe(human), WithinAbs(globe, 1e-9));
  EyePopulation wide = human;
  wide.set_mm(wide.iris_radius, 0.5 * 12.5);  // a wider iris: the cornea's center moves, R does not
  CHECK_THAT(wide.globe_radius_mm(), WithinAbs(globe, 1e-12));
  CHECK_THAT(ring_on_globe(wide), WithinAbs(globe, 1e-9));
  CHECK(std::abs(wide.mm(wide.cornea_offset) - human.mm(human.cornea_offset)) > 0.1);
  EyePopulation steep = human;
  steep.set_mm(steep.cornea_radius, 7.2);  // a steeper cornea
  CHECK_THAT(steep.globe_radius_mm(), WithinAbs(globe, 1e-12));
  CHECK_THAT(ring_on_globe(steep), WithinAbs(globe, 1e-9));
  // Typing R scales the whole eye, the cornea's center with it.
  EyePopulation big = human;
  big.radius_mm = 1.25 * globe;
  CHECK_THAT(big.mm(big.cornea_offset), WithinAbs(1.25 * human.mm(human.cornea_offset), 1e-9));
  CHECK_THAT(ring_on_globe(big), WithinAbs(1.25 * globe, 1e-9));
  // The center is derived: an entry that says otherwise is refused, one that says it right is read, one that leaves it out is too.
  nlohmann::json j = human.to_json();
  CHECK_FALSE(j["cornea_offset"].contains("mean"));
  CHECK_THAT(EyePopulation::from_json(j).mm(EyePopulation::from_json(j).cornea_offset), WithinAbs(human.mm(human.cornea_offset), 1e-12));
  j["cornea_offset"]["mean"] = human.cornea_offset.mean;
  CHECK_NOTHROW(EyePopulation::from_json(j));
  j["cornea_offset"]["mean"] = human.cornea_offset.mean + 0.05;
  CHECK_THROWS(EyePopulation::from_json(j));
  // An iris as wide as the cornea's sphere has no cornea's center.
  nlohmann::json bad = human.to_json();
  bad["iris_radius"]["mean"] = bad["cornea_radius"]["mean"];
  CHECK_THROWS(EyePopulation::from_json(bad));
}

TEST_CASE("an eye population's lens (optics) is required and has to let the rays through the pupil meet both surfaces") {
  const nlohmann::json human = EyePopulations::instance().find("human")->to_json();
  REQUIRE(human.contains("optics"));
  // The lens of Gullstrand and Le Grand, in units of the radius: 3.6 mm thick, its front 3.6 mm behind the apex, radii 10.2 and 6.0 mm.
  const EyePopulation read = EyePopulation::from_json(human);
  CHECK_THAT(read.optics.lens_thickness.mean * read.radius_mm, WithinAbs(3.6, 1e-9));
  CHECK_THAT(read.optics.lens_back_radius.mean * read.radius_mm, WithinAbs(6.0, 1e-9));
  CHECK_THAT(read.optics.cortex_index.mean, WithinAbs(1.386, 1e-12));
  // The posterior surface's center, from the rest center: D - (depth + thickness - back radius), D the apex's distance (PLUGINS-SPEC 8.5.4).
  const double d_apex = read.shape().apex_mm();
  const double c4 = d_apex - (read.optics.lens_depth.mean + read.optics.lens_thickness.mean - read.optics.lens_back_radius.mean) * read.radius_mm;
  CHECK(c4 > d_apex - read.cornea_radius.mean * read.radius_mm);  // nearer the apex than the cornea's center of curvature (6.6 mm apart for Le Grand's eye)
  // No optics: refused. A radius at or below the largest pupil's: refused. A lens that doesn't close (the radii allow less than the thickness) is not.
  auto without = human;
  without.erase("optics");
  CHECK_THROWS(EyePopulation::from_json(without));
  auto narrow = human;
  narrow["optics"]["lens_back_radius"]["mean"] = 0.5 * human["pupil_max"]["mean"].get<double>() * 0.9;
  CHECK_THROWS(EyePopulation::from_json(narrow));
  auto open_lens = human;
  open_lens["optics"]["lens_thickness"]["mean"] = 2.0;  // twice the radius, far more than the radii allow
  CHECK_NOTHROW(EyePopulation::from_json(open_lens));
  // The species file's entries load with theirs.
  for (const char* name : {"rhesus-macaque", "common-marmoset", "domestic-cat", "mouse"}) {
    const EyePopulation* species = EyePopulations::instance().find(name);
    if (species) CHECK(species->optics.lens_thickness.mean > 0);
  }
}

TEST_CASE("P1 and P4 on a frame: the line of sight and the eye's shift, from two measurements with the lights not collimated (D597)") {
  // The model shows P1 (the cornea's reflection of a light 25 mm from the camera) and P4 (the cornea's and the lens's) for an eye turned (h, v) and moved (a, b) mm
  // across its camera's view; run backwards on those four numbers, it gives all four back, the eye as placed (no shift) being where it starts. P4 − P1 with a weight of
  // 1, which holds for a light at infinity, would give the shift as gaze here.
  const EyePopulation* human = EyePopulations::instance().find("human");
  REQUIRE(human != nullptr);
  Eye3D eye;
  eye.rest_center = {.x = 2, .y = 31, .z = -1};
  eye.shape = human->shape();
  eye.vertical_to_horizontal_ratio = human->vertical_to_horizontal_ratio.mean;
  CameraRig rig = camera_facing(CameraRig{}, eye.rest_center, 60, 8, -20);
  rig.focal_px = 12 / 4.8e-3;
  rig.sensor_width = 800;
  rig.sensor_height = 600;
  eye.camera = rig_camera(rig);
  REQUIRE(eye.camera.lens.known);
  const std::vector<Vec3> lights = {eye.camera.position() + 25.0 * eye.camera.right()};
  const std::vector<PriorParameter> lens = eye_p4::parameters(*human);
  std::vector<double> values;
  for (const PriorParameter& q : lens) values.push_back(q.value);
  const auto seen_for = [&](double h, double v, double a, double b, eye_p4::Seen& out) {
    Eye3D moved = eye;
    moved.rest_center = eye.rest_center + a * eye.camera.right() + b * eye.camera.down();
    const Vec3 axis = pupil_axis_of(moved, fick_direction(h, v), 0.0);
    double x = 0, y = 0;
    if (!eye_glint(moved, axis, lights[0], x, y, false)) return false;
    out.p1 = {x, y};
    return eye_p4::shown(*human, moved, lights, axis, values, out.p4);
  };
  // The model's values with one target at the center: the lens of the eye, and nothing taken up from the target (P1 and P4 there are the model's own: nothing is left).
  eye_p4::Seen center;
  REQUIRE(seen_for(0.0, 0.0, 0.0, 0.0, center));
  eye_p4::Json model;
  std::string message;
  const eye_p4::Placed placed{eye, lights, {0.0, 0.0}};
  REQUIRE(eye_p4::place({eye_p4::Target{0.0, 0.0, center}}, placed, *human, eye_p4::Json(nullptr), model, message));
  CHECK(model["residual_px"]["p4"].get<double>() < 1e-6);
  CHECK(model["residual_px"]["p1"].get<double>() < 1e-6);
  struct Case {
    double h, v, a, b;
  };
  for (const Case c : {Case{0, 0, 0, 0}, Case{8, -5, 0, 0}, Case{-10, 6, 1.5, -1.0}, Case{4, 3, -2.0, 2.5}}) {
    INFO("turned (" << c.h << ", " << c.v << ") deg, moved (" << c.a << ", " << c.b << ") mm");
    eye_p4::Seen seen;
    REQUIRE(seen_for(c.h, c.v, c.a, c.b, seen));
    eye_p4::Solved solved;
    REQUIRE(eye_p4::gaze(seen, placed, model, solved));
    CHECK_THAT(solved.h, WithinAbs(c.h, 0.02));
    CHECK_THAT(solved.v, WithinAbs(c.v, 0.02));
    CHECK_THAT(solved.shift_mm.x, WithinAbs(c.a, 0.02));
    CHECK_THAT(solved.shift_mm.y, WithinAbs(c.b, 0.02));
  }
}
