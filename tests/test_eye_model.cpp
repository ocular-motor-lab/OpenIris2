// The eye model (PLUGINS-SPEC 8.5): its geometry, its fits on eyes made by the same geometry, and
// end to end on synthetic eyes that look at the targets they're shown.
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <functional>
#include <optional>
#include <random>
#include <set>
#include <sstream>
#include <thread>
#include <tuple>

#include "rig_support.hpp"
#include "openiris/calibration.hpp"
#include "openiris/calibration_estimate.hpp"
#include "openiris/calibration_file.hpp"
#include "openiris/clock.hpp"
#include "openiris/eye_model.hpp"
#include "openiris/eye_population.hpp"
#include "openiris/globe.hpp"
#include "openiris/euler.hpp"
#include "openiris/gaze_second_stage.hpp"
#include "openiris/rig.hpp"
#include "openiris/sample_codec.hpp"
#include "openiris/pipeline.hpp"
#include "openiris/component_catalog.hpp"
#include "openiris/rendered_eye.hpp"
#include "openiris/simulated_subject.hpp"
#include "openiris/stats.hpp"
#include "openiris/tracker.hpp"
#include "rendered_support.hpp"

using namespace oi;
using Catch::Matchers::WithinAbs;
namespace fs = std::filesystem;

namespace {

/// The area (px²) of a pupil of diameter `diameter_px`: the size a pupil step records.
double pupil_area_px(double diameter_px) { return kPi / 4.0 * diameter_px * diameter_px; }

bool wait_for(const std::function<bool()>& done, double seconds) {
  const char* s = std::getenv("OI_TEST_TIME_SCALE");
  const double end = now() + seconds * (s ? std::max(1.0, std::atof(s)) : 1.0);
  while (now() < end) {
    if (done()) return true;
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  return done();
}

/// Where a line from `place` (mm, the rig's frame: x forward, y right, z down) along `direction` meets a screen square to x at
/// `distance`: x right, y up, mm from its center. The ray and the plane, worked out apart from the code under test (which goes
/// through Fick angles).
Point on_plane(const Vec3& place, const Vec3& direction, double distance) {
  const double t = (distance - place.x) / direction.x;
  return Point{place.y + t * direction.y, -(place.z + t * direction.z)};
}

/// The eye model on its own: a pupil (and glints) before it, two eyes.
struct Bench {
  Settings settings;
  CalibrationPtr plugin;
  Out<out::PupilCenter> center;
  Out<out::Glints> glints;
  Out<out::IrisSize> iris;
  Out<out::PupilSize> size;
  double iris_px = 0;  // the iris's width in the samples; 0: not measured
  std::shared_ptr<const SampleLayout> layout;
  ModelStore models;

  /// `glints_connected`: the pipeline connects the glints to the eye model (its pupil-to-glint vector, PLUGINS-SPEC 8.10); else the pupil alone,
  /// the glints in the samples left unread.
  explicit Bench(bool glints_connected = false) {
    register_builtin_calibrations();
    plugin = CalibrationRegistry::instance().create("oi.gaze.eye_model");
    REQUIRE(plugin);
    // The truth these tests build is Le Grand's schematic eye, one center of rotation: the subject's population (PLUGINS-SPEC
    // 8.5.4), as a rendered source would say.
    declare_subject(settings);
    settings.set(kSubjectPopulation, std::string("le-grand"), ChangeOrigin::Code);
    Declarations stage(settings, "test.", "oi.test.pupil", 0);
    center = stage.provide<out::PupilCenter>();
    glints = stage.provide<out::Glints>();
    iris = stage.provide<out::IrisSize>();
    size = stage.provide<out::PupilSize>();
    Declarations eye(settings, "calibration.gaze.eye_model.", "oi.gaze.eye_model", 1);
    plugin->declare(eye);
    ComponentDeclaration stage_declaration = stage.take(), eye_declaration = eye.take();
    SampleLayout::Connections connections(2);  // the stage reads nothing; each input of the eye model by the rule, but the glints' when not connected
    for (const DeclaredInput& in : eye_declaration.inputs) {
      connections[1].push_back(!glints_connected && in.def == &out::Glints::def() ? SampleLayout::kUnconnected : SampleLayout::kAny);
    }
    layout = SampleLayout::build({stage_declaration, eye_declaration}, {Eye::Left, Eye::Right}, connections);
    // A camera on each eye (0 left, 1 right): the rig's defaults, at 0.07 mm per pixel, its sensor
    // 320 × 240.
    declare_rig_cameras(settings);  // the rig's count (2, the default) and every camera's settings
    for (int c = 0; c < kEyeCount; ++c) {
      CameraRig rig = default_camera_rig(c, 0.07);  // 50 mm in front of its eye, facing it
      rig.sensor_width = 320;
      rig.sensor_height = 240;
      set_camera_rig(settings, c, rig, ChangeOrigin::Code);
    }
  }

  /// A sample with each eye's pupil, and each eye's first glint (none when NaN).
  [[nodiscard]] std::shared_ptr<SampleBlock> sample(const std::array<std::array<double, 2>, 2>& pupil,
                                                    const std::array<std::array<double, 2>, 2>& glint = {{{kNaN, kNaN}, {kNaN, kNaN}}}) const {
    auto b = SampleBlock::make(layout);
    for (int e = 0; e < kEyeCount; ++e) {
      const auto i = static_cast<std::size_t>(e);
      const int view = layout->view_of(static_cast<Eye>(e));
      b->info.views[static_cast<std::size_t>(view)].tracked = true;
      b->info.views[static_cast<std::size_t>(view)].camera = e;
      b->write(center, view, Status::Good).center = {pupil[i][0], pupil[i][1]};
      auto& g = b->write(glints, view, Status::Good);
      g.glints.count = std::isnan(glint[i][0]) ? 0 : 1;
      g.glints.items[0].position = {glint[i][0], glint[i][1]};
      if (iris_px > 0) b->set(iris, view, {.diameter = iris_px}, Status::Good);
    }
    return b;
  }

  FitResult fit(const std::string& procedure, const std::vector<TaggedSample>& samples) {
    auto r = plugin->fit(procedure, samples, Models(&models), *settings.snapshot());
    if (r.ok) {
      for (auto& m : r.models) models.set(m);
    }
    return r;
  }

  /// Gaze for a sample, per eye.
  std::array<Output<out::EyeAngles>, 2> gaze(SampleBlock& s) {
    plugin->apply(s, Models(&models), *settings.snapshot());
    return {s.read<out::EyeAngles>(Eye::Left), s.read<out::EyeAngles>(Eye::Right)};
  }
};

/// Two eyes in 3D, each its own (its center, shape and alpha, and the camera that sees it): where
/// each pupil shows, and with `glints` each first glint (a light at the eye's camera), when they look
/// along a line or at a target on the screen.
struct Subject {
  std::array<Eye3D, 2> eyes;
  bool glints = false;

  /// Typical eyes where the bench's rig says, through its cameras.
  static Subject typical(const Bench& bench) {
    Subject s;
    for (int e = 0; e < 2; ++e) {
      Eye3D& eye = s.eyes[static_cast<std::size_t>(e)];
      // The typical eye is the subject's population's mean (PLUGINS-SPEC 8.5.4), where the rig says.
      const EyePopulation& pop = population_of(*bench.settings.snapshot());
      eye.rest_center = usual_eye_places()[static_cast<std::size_t>(e)];
      eye.shape = pop.shape();
      eye.vertical_to_horizontal_ratio = pop.vertical_to_horizontal_ratio.mean;
      eye.alpha_h = pop.alpha_h_of(e);
      eye.alpha_v = pop.alpha_v_deg;
      eye.iris_mm = pop.iris_mm();
      eye.camera = rig_camera(camera_rig(*bench.settings.snapshot(), e));
    }
    return s;
  }

  /// A sample with each eye looking along its own line `lines[e]` (Fick, head frame).
  [[nodiscard]] std::shared_ptr<SampleBlock> sample(const Bench& bench, const std::array<Target, 2>& lines) const {
    std::array<std::array<double, 2>, 2> p{}, g{{{kNaN, kNaN}, {kNaN, kNaN}}};
    for (std::size_t e = 0; e < 2; ++e) {
      const Vec3 line = fick_direction(lines[e].h, lines[e].v);
      REQUIRE(eye_project(eyes[e], line, 0.0, p[e][0], p[e][1]));
      if (glints) REQUIRE(eye_glint(eyes[e], pupil_axis_of(eyes[e], line, 0.0), eyes[e].camera.position(), g[e][0], g[e][1]));
    }
    return bench.sample(p, g);
  }
  /// Both eyes looking along (h, v).
  [[nodiscard]] std::shared_ptr<SampleBlock> sample(const Bench& bench, double h, double v) const {
    return sample(bench, {Target{h, v}, Target{h, v}});
  }

  /// The eyes looking at each target on the screen (at the display's distance), each from where it
  /// is, five samples each.
  [[nodiscard]] std::vector<TaggedSample> look_at(const Bench& bench, const std::vector<Target>& targets) const {
    std::vector<TaggedSample> out;
    const double distance = target_distance(*bench.settings.snapshot());
    for (std::size_t k = 0; k < targets.size(); ++k) {
      const std::array<Target, 2> lines = {eye_target(targets[k], eyes[0].rest_center, distance),
                                           eye_target(targets[k], eyes[1].rest_center, distance)};
      for (int i = 0; i < 5; ++i) {
        out.push_back({static_cast<int>(k), targets[k], sample(bench, lines)});
        out.back().eyes = lines;
      }
    }
    return out;
  }
};

}  // namespace

TEST_CASE("the eye model's geometry: a line of sight to the image and back") {
  // Straight ahead through a mirror (the default): the pupil moves right when the eye turns right,
  // up when it looks up; seen directly, it moves left.
  EyeGeometry g;
  g.center_x = 160;
  g.center_y = 120;
  double x = 0, y = 0;
  REQUIRE(eye_project(g, 10, 0, x, y));
  CHECK_THAT(x, WithinAbs(160 - 150 * std::sin(10 * kRadPerDeg), 1e-9));  // the image as a camera facing the eye has it: its right is the subject's left
  CHECK_THAT(y, WithinAbs(120, 1e-9));
  REQUIRE(eye_project(g, 0, 10, x, y));
  CHECK(y < 120);
  // Looking away from the camera: nowhere in the image.
  CHECK_FALSE(eye_project(g, 120, 0, x, y));

  // Any geometry: back where it started.
  std::mt19937 rng(7);
  std::uniform_real_distribution<double> u(-1, 1);
  for (int i = 0; i < 500; ++i) {
    EyeGeometry r;
    r.center_x = 160 + 40 * u(rng);
    r.center_y = 120 + 40 * u(rng);
    r.gain = 150 + 60 * u(rng);
    r.camera = {.azimuth = 30 * u(rng), .elevation = 30 * u(rng), .roll = 20 * u(rng)};
    r.alpha_h = 6 * u(rng);
    r.alpha_v = 3 * u(rng);
    const double h = 25 * u(rng), v = 25 * u(rng);
    double px = 0, py = 0, h2 = 0, v2 = 0;
    REQUIRE(eye_project(r, h, v, px, py));
    REQUIRE(eye_unproject(r, px, py, h2, v2));
    CHECK_THAT(h2, WithinAbs(h, 1e-9));
    CHECK_THAT(v2, WithinAbs(v, 1e-9));
  }

  // The orientation turns straight ahead into the line of sight; Fick: right is +y, up is -z.
  const Vec3 right = fick_direction(90, 0);
  CHECK_THAT(right.y, WithinAbs(1, 1e-12));
  const Vec3 d = fick_direction(20, -12);
  const Vec3 turned = rotate(fick_quaternion(20, -12, 0), {.x = 1, .y = 0, .z = 0});
  CHECK_THAT(turned.x, WithinAbs(d.x, 1e-12));
  CHECK_THAT(turned.y, WithinAbs(d.y, 1e-12));
  CHECK_THAT(turned.z, WithinAbs(d.z, 1e-12));
}

TEST_CASE("the model's camera follows the camera seen from the globe as one rotation, whatever the angles") {
  // The camera's axes and back.
  std::mt19937 rng(11);
  std::uniform_real_distribution<double> u(-1, 1);
  for (int i = 0; i < 200; ++i) {
    const EyeCamera c{.azimuth = 80 * u(rng), .elevation = 70 * u(rng), .roll = 170 * u(rng)};
    const EyeCamera back = eye_camera_of_axes(eye_camera_axes(c));
    CHECK_THAT(back.azimuth, WithinAbs(c.azimuth, 1e-9));
    CHECK_THAT(back.elevation, WithinAbs(c.elevation, 1e-9));
    CHECK_THAT(back.roll, WithinAbs(c.roll, 1e-9));
  }
  // The camera seen from the globe at the calibration, 30° below and to the side; the model's camera
  // off it by a turn of its own (a placement's zero). Then the head turns 25° to the side, 15° up and
  // 20° about its forward axis before a camera on the world: the model's camera turns as one with it.
  {
    const EyeCamera from{.azimuth = 25, .elevation = -30, .roll = 4};
    const EyeCamera model{.azimuth = 33, .elevation = -22, .roll = -6};
    const Quaternion turn = fick_quaternion(25, 15, 20);
    auto turned = [&](const EyeCameraAxes& a) {
      return EyeCameraAxes{rotate(turn, a.right), rotate(turn, a.down), rotate(turn, a.toward)};
    };
    const EyeCamera to = eye_camera_of_axes(turned(eye_camera_axes(from)));
    const EyeCameraAxes want = turned(eye_camera_axes(model)), got = eye_camera_axes(camera_turned(model, from, to));
    for (const auto& [w, g] : {std::pair{want.right, got.right}, std::pair{want.down, got.down}, std::pair{want.toward, got.toward}}) {
      CHECK_THAT(g.x, WithinAbs(w.x, 1e-9));
      CHECK_THAT(g.y, WithinAbs(w.y, 1e-9));
      CHECK_THAT(g.z, WithinAbs(w.z, 1e-9));
    }
    // Adding the angles' differences, as the model followed the head until 2026-11-20, is off.
    const EyeCamera summed{.azimuth = model.azimuth + to.azimuth - from.azimuth,
                           .elevation = model.elevation + to.elevation - from.elevation,
                           .roll = model.roll + to.roll - from.roll};
    const Vec3 s = eye_camera_axes(summed).toward;
    const double off = std::acos(std::clamp(s.x * want.toward.x + s.y * want.toward.y + s.z * want.toward.z, -1.0, 1.0)) * 180 /
                       kPi;
    WARN("the angles summed put the camera " << off << "° off");
    CHECK(off > 0.5);
    // Nothing turned: the model's camera; the model the poses' camera: where the poses put it now.
    const EyeCamera same = camera_turned(model, from, from);
    CHECK_THAT(same.azimuth, WithinAbs(model.azimuth, 1e-9));
    CHECK_THAT(same.elevation, WithinAbs(model.elevation, 1e-9));
    CHECK_THAT(same.roll, WithinAbs(model.roll, 1e-9));
    const EyeCamera poses = camera_turned(from, from, to);
    CHECK_THAT(poses.azimuth, WithinAbs(to.azimuth, 1e-9));
    CHECK_THAT(poses.elevation, WithinAbs(to.elevation, 1e-9));
    CHECK_THAT(poses.roll, WithinAbs(to.roll, 1e-9));
  }
}

TEST_CASE("the eye's orientation: Listing's law, alpha a turn fixed in the eye, and back exactly") {
  // PLUGINS-SPEC 8.5: the eye turned as Listing's law says for its line of sight, then its own
  // torsion about the line of sight, alpha fixed in it from the line of sight to the pupil's axis.
  // From the pupil's axis (and the torsion) back to the line of sight, exactly, for any gaze.
  auto angle_between = [](const Vec3& a, const Vec3& b) {
    const Vec3 c{.x = a.y * b.z - a.z * b.y, .y = a.z * b.x - a.x * b.z, .z = a.x * b.y - a.y * b.x};
    return std::atan2(std::sqrt(c.x * c.x + c.y * c.y + c.z * c.z), a.x * b.x + a.y * b.y + a.z * b.z) * 180 /
           kPi;
  };
  const Vec3 ahead{.x = 1, .y = 0, .z = 0};
  double worst_added = 0;
  for (const auto& [kh, kv] : {std::pair{5.0, 0.0}, std::pair{-5.0, 2.0}, std::pair{8.0, -3.0}}) {
    for (const double h : {-35.0, -20.0, 0.0, 15.0, 30.0}) {
      for (const double v : {-30.0, -10.0, 0.0, 20.0, 35.0}) {
        for (const double t : {-6.0, 0.0, 4.0}) {
          INFO("alpha " << kh << ", " << kv << "; gaze " << h << ", " << v << "; torsion " << t);
          const Vec3 line = fick_direction(h, v);
          const Quaternion eye = eye_orientation(line, t);
          CHECK(angle_between(rotate(eye, ahead), line) < 1e-9);
          CHECK_THAT(listing_torsion(eye), WithinAbs(t, 1e-9));
          // Listing's law: with no torsion of its own, turned about an axis in the frontal plane.
          if (t == 0.0) CHECK_THAT(eye_orientation(line, 0.0).x, WithinAbs(0.0, 1e-12));
          const Vec3 axis = rotate(quaternion_product(eye, alpha_turn(kh, kv)), ahead);
          CHECK(angle_between(line_of_sight(axis, kh, kv, t), line) < 1e-9);
          // Alpha added to the axis's angles instead, the eye obeying Listing's law: off.
          if (t == 0.0) {
            const double ah = std::atan2(axis.y, axis.x) * kDegPerRad + kh;
            const double av = std::asin(-axis.z) * kDegPerRad + kv;
            worst_added = std::max(worst_added, angle_between(fick_direction(ah, av), line));
          }
        }
      }
    }
  }
  CHECK(worst_added > 0.5);
  // Straight ahead with no torsion: the pupil's axis alpha away, as its Fick angles say.
  const Vec3 axis = rotate(alpha_turn(5.0, 2.0), ahead);
  CHECK_THAT(std::atan2(axis.y, axis.x) * kDegPerRad, WithinAbs(-5.0, 1e-12));
  CHECK_THAT(std::asin(-axis.z) * kDegPerRad, WithinAbs(-2.0, 1e-12));
  // Through the image and back.
  EyeGeometry g;
  g.center_x = 320;
  g.center_y = 240;
  g.gain = 160;
  g.camera = {.azimuth = 8, .elevation = -25, .roll = 3};
  g.alpha_h = 5;
  g.alpha_v = 1;
  for (const auto& [h, v] : {std::pair{0.0, 0.0}, std::pair{20.0, 15.0}, std::pair{-25.0, -20.0}}) {
    double x = 0, y = 0, h2 = 0, v2 = 0;
    REQUIRE(eye_project(g, h, v, x, y));
    REQUIRE(eye_unproject(g, x, y, h2, v2));
    CHECK_THAT(h2, WithinAbs(h, 1e-9));
    CHECK_THAT(v2, WithinAbs(v, 1e-9));
  }
}

TEST_CASE("a glint beyond the cornea's cap: not predicted in tracking, predicted for a fit (the PI, 2026-11-25)") {
  // The cap, out to the limbus (44.5° for an iris 11.7 mm wide on a cornea of 7.8 mm at its vertex and Q -0.26: the normal's angle where the cornea is as wide
  // as the iris), is for tracking: a reflection beyond it is the sclera's, not the cornea's. A fit's model is still being fitted, so it can't tell: there the
  // reflection is the cornea's, extended.
  Bench bench;
  CameraRig rig = camera_rig(*bench.settings.snapshot(), 0);
  rig.sensor_width = 320;
  rig.sensor_height = 240;
  Eye3D eye;
  eye.rest_center = usual_eye_places()[0];
  eye.shape = EyeShape{};
  eye.iris_mm = kTypicalIrisMm;
  eye.camera = rig_camera(rig);
  const Vec3 toward = unit(eye.camera.position() - eye.rest_center);
  const double cap = cornea_cap_rad(eye.shape, eye.iris_mm);
  for (const double deg : {20.0, 80.0}) {
    // The pupil's axis turned away from the camera by `deg`, about the vertical: the light at the camera is reflected where the cornea's normal is `deg` off it.
    const double a = deg * kRadPerDeg;
    const Vec3 axis{.x = std::cos(a) * toward.x - std::sin(a) * toward.y, .y = std::sin(a) * toward.x + std::cos(a) * toward.y, .z = toward.z};
    double x = 0, y = 0;
    INFO(deg << " deg off the camera, the cap " << cap / kRadPerDeg << " deg");
    CHECK(eye_glint(eye, axis, eye.camera.position(), x, y) == (a < cap));  // tracking: the cap
    CHECK(eye_glint(eye, axis, eye.camera.position(), x, y, false));        // a fit: the sphere's
  }
}

TEST_CASE("a grid measures the cornea from the glints when the pipeline has them, and only then (PLUGINS-SPEC 8.5.3, 8.10)") {
  // An eye bigger than the default and its cornea's center nearer the center of rotation than in
  // proportion, seen through the bench's cameras with their sensors' size given (the lens's center
  // known), a light at each camera: its glint the light's reflection on the cornea. The grid fits
  // the cornea from where the glints show.
  const EyeShape truth{.pupil_distance_mm = 11.0, .cornea_offset_mm = 5.0, .cornea_radius_mm = 7.8 * 11.0 / 10.4};
  for (const bool glints : {false, true}) {
    INFO((glints ? "the pupil and the glints (the pupil-to-glint vector)" : "the pupil alone: the glints unconnected"));
    Bench bench(glints);
    test::hold_head_still(bench.settings);  // the eyes are drawn where they are, the head still between targets
    std::array<Eye3D, 2> eyes{};
    for (int e = 0; e < 2; ++e) {
      CameraRig rig = camera_rig(*bench.settings.snapshot(), e);
      rig.sensor_width = 320;
      rig.sensor_height = 240;
      set_camera_rig(bench.settings, e, rig, ChangeOrigin::Code);
      Eye3D& eye = eyes[static_cast<std::size_t>(e)];
      eye.rest_center = usual_eye_places()[static_cast<std::size_t>(e)];
      eye.shape = truth;
      eye.alpha_h = typical_alpha_h_deg(e);
      eye.camera = rig_camera(rig);
    }
    const double distance = target_distance(*bench.settings.snapshot());
    std::vector<TaggedSample> samples;
    const auto targets = calibration_targets(9, 15, 1.0);
    for (std::size_t k = 0; k < targets.size(); ++k) {
      std::shared_ptr<SampleBlock> b = SampleBlock::make(bench.layout);
      std::array<Target, 2> lines{};
      for (int e = 0; e < kEyeCount; ++e) {
        const auto i = static_cast<std::size_t>(e);
        const Eye3D& eye = eyes[i];
        lines[i] = eye_target(targets[k], eye.rest_center, distance);
        const Vec3 line = fick_direction(lines[i].h, lines[i].v);
        double px = 0, py = 0, gx = 0, gy = 0;
        REQUIRE(eye_project(eye, line, 0.0, px, py));
        REQUIRE(eye_glint(eye, pupil_axis_of(eye, line, 0.0), eye.camera.position(), gx, gy));
        const int view = bench.layout->view_of(static_cast<Eye>(e));
        b->info.views[static_cast<std::size_t>(view)].tracked = true;
        b->info.views[static_cast<std::size_t>(view)].camera = e;
        b->write(bench.center, view, Status::Good).center = {px, py};
        auto& g = b->write(bench.glints, view, Status::Good);
        g.glints.count = 1;
        g.glints.items[0].position = {gx, gy};
      }
      for (int r = 0; r < 5; ++r) {
        samples.push_back({static_cast<int>(k), targets[k], b});
        samples.back().eyes = lines;
      }
    }
    const auto r = bench.fit("grid", samples);
    INFO(r.message);
    REQUIRE(r.ok);
    const auto m = bench.models.get("oi/eye/model");
    for (const char* key : {"left", "right"}) {
      INFO(key << ": " << m->values[key]["priors"].dump());
      const Json& fitted = m->values[key]["fitted"];
      // The cornea is the glints' to measure: with none connected the data say nothing of it.
      CHECK((std::find(fitted.begin(), fitted.end(), Json("cornea")) != fitted.end()) == glints);
      ModelEye read;
      REQUIRE(model_eye(m->values[key], read));
      if (glints) {
        // The cornea's share of the eye's size is the glints'; the depth is the rig's, held (its width 0), so the size is
        // the data's, within 0.15 mm. Gaze is right whatever the split.
        CHECK(m->values[key]["priors"]["cornea"]["from_data"].get<double>() > 0.95);
        CHECK_FALSE(m->values[key]["priors"].contains("depth"));  // held: not reported as moving
        CHECK_THAT(read.eye.shape.cornea_offset_mm / read.eye.shape.pupil_distance_mm,
                   WithinAbs(truth.cornea_offset_mm / truth.pupil_distance_mm, 0.005));
        CHECK_THAT(read.eye.shape.pupil_distance_mm, WithinAbs(truth.pupil_distance_mm, 0.15));
      }
      // The truth's pupil is 0.18 mm in front of its limbus's plane (5.0 + sqrt(8.25^2 - 5.85^2) = 10.82 against 11.0), 1.6 widths from the
      // population's offset behind it (0.46 mm, width 0.4): the prior pulls, and the gaze is off 0.036 deg instead of 0.003 (PLUGINS-SPEC 8.5.4).
      CHECK(m->quality["error_deg"][key].get<double>() < 0.05);
    }
  }
}

TEST_CASE("the pupil's size term: the pupil's center moves with its size, none at the reference size, and a pupil seen is taken back exactly") {
  Bench bench;
  Eye3D eye = Subject::typical(bench).eyes[0];
  double plain_x = 0, plain_y = 0;
  const Vec3 line = fick_direction(8.0, -5.0);
  REQUIRE(eye_project(eye, line, 0.0, plain_x, plain_y));
  // 0.06 mm to the subject's right and 0.03 down per mm of diameter at the camera's axis, and more or less as the pupil's axis is off it.
  eye.pupil_size = {.reference_mm = 4.0, .shift = {0.06, -0.03}, .slope = {{{0.003, 0.0}, {0.0, -0.002}}}};
  double x = 0, y = 0;
  // At the reference size, or with no size measured, the pupil shows where it did without the term.
  REQUIRE(eye_project(eye, line, 0.0, 4.0, x, y));
  CHECK_THAT(x, WithinAbs(plain_x, 1e-9));
  CHECK_THAT(y, WithinAbs(plain_y, 1e-9));
  REQUIRE(eye_project(eye, line, 0.0, kNaN, x, y));
  CHECK_THAT(x, WithinAbs(plain_x, 1e-9));
  // A larger pupil is farther along what the term says, a smaller one the other way, by as much: linear in the size.
  double bx = 0, by = 0, sx = 0, sy = 0;
  REQUIRE(eye_project(eye, line, 0.0, 5.0, bx, by));
  REQUIRE(eye_project(eye, line, 0.0, 3.0, sx, sy));
  CHECK(std::hypot(bx - plain_x, by - plain_y) > 0.3);  // about 0.07 mm of the pupil's center at 0.07 mm per pixel: a pixel or so
  CHECK_THAT(bx + sx, WithinAbs(2 * plain_x, 5e-3));
  CHECK_THAT(by + sy, WithinAbs(2 * plain_y, 5e-3));
  // The pupil seen at any size and gaze is taken back to the gaze it came from.
  for (const double d : {2.5, 3.3, 4.0, 5.6}) {
    for (const auto& [h, v] : std::vector<std::pair<double, double>>{{0, 0}, {12, 7}, {-14, -9}, {5, 16}}) {
      INFO(d << " mm at " << h << ", " << v);
      const Vec3 look = fick_direction(h, v);
      REQUIRE(eye_project(eye, look, 0.0, d, x, y));
      Vec3 axis;
      REQUIRE(eye_pupil_axis(eye, x, y, d, axis));
      const Vec3 want = pupil_axis_of(eye, look, 0.0);
      CHECK(std::atan2(norm(cross(axis, want)), dot(axis, want)) * 180 / kPi < 1e-7);
    }
  }
  // The term is in the eye model's record and comes back from it.
  Json record = {{"pupil_size", {{"reference_mm", 4.0}, {"shift", {0.06, -0.03}}, {"slope", {{0.003, 0.0}, {0.0, -0.002}}}}}};
  CHECK(record["pupil_size"]["slope"][1][1].get<double>() == -0.002);
}

TEST_CASE("the pupil's size term: a calibration that moves the pupil's size at each target tells it from the eye's offset; one that doesn't leaves it out") {
  const auto truth_term = [](int e) {
    return PupilSizeTerm{.reference_mm = 4.0, .shift = {e == 0 ? 0.07 : -0.05, e == 0 ? -0.03 : 0.04}, .slope = {{{0.003, 0.0}, {0.0, -0.002}}}};
  };
  // A grid of nine targets, each looked at with a pupil that goes from 3 to 5 mm (twelve frames), or at 4 mm throughout.
  auto grid = [&](Bench& bench, bool moves, bool with_size) {
    Subject truth = Subject::typical(bench);
    for (int e = 0; e < 2; ++e) truth.eyes[static_cast<std::size_t>(e)].pupil_size = truth_term(e);
    const auto rig = bench.settings.snapshot()->rig_ptr();
    const double distance = target_distance(*bench.settings.snapshot());
    std::vector<TaggedSample> samples;
    const auto targets = calibration_targets(9, 15, 1.0);
    for (std::size_t k = 0; k < targets.size(); ++k) {
      std::array<Target, 2> lines{};
      for (int e = 0; e < 2; ++e) lines[static_cast<std::size_t>(e)] = eye_target(targets[k], truth.eyes[static_cast<std::size_t>(e)].rest_center, distance);
      for (int i = 0; i < 12; ++i) {
        const double d = moves ? 3.0 + 2.0 * i / 11.0 : 4.0;
        std::shared_ptr<SampleBlock> b = SampleBlock::make(bench.layout);
        for (int e = 0; e < 2; ++e) {
          const auto n = static_cast<std::size_t>(e);
          double px = 0, py = 0;
          REQUIRE(eye_project(truth.eyes[n], fick_direction(lines[n].h, lines[n].v), 0.0, d, px, py));
          const int view = bench.layout->view_of(static_cast<Eye>(e));
          b->info.views[static_cast<std::size_t>(view)].tracked = true;
          b->info.views[static_cast<std::size_t>(view)].camera = e;
          b->write(bench.center, view, Status::Good).center = {px, py};
          auto& g = b->write(bench.glints, view, Status::Good);
          g.glints.count = 0;
          if (with_size) b->set(bench.size, view, {.area = pupil_area_px(d / eye_view(rig->camera(e), e).mm_per_px)}, Status::Good);
        }
        samples.push_back({static_cast<int>(k), targets[k], b});
        samples.back().eyes = lines;
      }
    }
    return std::pair{truth, samples};
  };
  // The gaze each eye gives where it looks along (h, v) with a pupil of `d` mm.
  auto worst_gaze = [&](Bench& bench, const Subject& truth, double d, bool with_size) {
    const auto rig = bench.settings.snapshot()->rig_ptr();
    double worst = 0;
    for (const auto& [h, v] : std::vector<std::pair<double, double>>{{7, -3}, {-12, 9}, {4, 13}, {0, 0}}) {
      std::shared_ptr<SampleBlock> b = SampleBlock::make(bench.layout);
      for (int e = 0; e < 2; ++e) {
        const auto n = static_cast<std::size_t>(e);
        double px = 0, py = 0;
        REQUIRE(eye_project(truth.eyes[n], fick_direction(h, v), 0.0, d, px, py));
        const int view = bench.layout->view_of(static_cast<Eye>(e));
        b->info.views[static_cast<std::size_t>(view)].tracked = true;
        b->info.views[static_cast<std::size_t>(view)].camera = e;
        b->write(bench.center, view, Status::Good).center = {px, py};
        b->write(bench.glints, view, Status::Good).glints.count = 0;
        if (with_size) b->set(bench.size, view, {.area = pupil_area_px(d / eye_view(rig->camera(e), e).mm_per_px)}, Status::Good);
      }
      for (const auto& g : bench.gaze(*b)) {
        REQUIRE(g.good());
        worst = std::max(worst, std::hypot(g->h - h, g->v - v));
      }
    }
    return worst;
  };

  SECTION("the pupil's size moves at each target: the term is fitted, and gaze is right at the sizes the pupil has") {
    Bench bench;
    const auto [truth, samples] = grid(bench, true, true);
    const auto r = bench.fit("grid", samples);
    INFO(r.message);
    REQUIRE(r.ok);
    const auto m = bench.models.get("oi/eye/model");
    REQUIRE(m);
    for (int e = 0; e < 2; ++e) {
      const char* key = eye_key(e);
      INFO(key << ": " << m->values[key]["priors"].dump());
      const Json& fitted = m->values[key]["fitted"];
      CHECK(std::find(fitted.begin(), fitted.end(), Json("pupil_size")) != fitted.end());
      ModelEye read;
      REQUIRE(model_eye(m->values[key], read));
      const PupilSizeTerm want = truth_term(e), &got = read.eye.pupil_size;
      CHECK(got.fitted());
      CHECK_THAT(got.shift[0], WithinAbs(want.shift[0], 0.01));
      CHECK_THAT(got.shift[1], WithinAbs(want.shift[1], 0.01));
      CHECK_THAT(got.slope[0][0], WithinAbs(want.slope[0][0], 0.002));
      CHECK_THAT(got.slope[1][1], WithinAbs(want.slope[1][1], 0.002));
      CHECK(m->quality["error_deg"][key].get<double>() < 0.15);
    }
    for (const double d : {3.0, 4.0, 5.0}) CHECK(worst_gaze(bench, truth, d, true) < 0.25);
  }

  SECTION("the same pupils without their size: the gaze is off by the size's artefact, and nothing says the term is there") {
    Bench bench;
    const auto [truth, samples] = grid(bench, true, false);
    const auto r = bench.fit("grid", samples);
    REQUIRE(r.ok);
    const auto m = bench.models.get("oi/eye/model");
    for (const char* key : {"left", "right"}) CHECK_FALSE(m->values[key].contains("pupil_size"));
    // At 5 mm and 3 mm the pupil's center is 0.07 mm off where it was at the size the eye looked at its targets: about half a degree of gaze.
    CHECK(std::max(worst_gaze(bench, truth, 3.0, false), worst_gaze(bench, truth, 5.0, false)) > 0.3);
  }

  SECTION("a pupil at one size all through: there is nothing to tell the term from the offset, so it is left out of the model") {
    Bench bench;
    const auto [truth, samples] = grid(bench, false, true);
    const auto r = bench.fit("grid", samples);
    REQUIRE(r.ok);
    const auto m = bench.models.get("oi/eye/model");
    for (const char* key : {"left", "right"}) CHECK_FALSE(m->values[key].contains("pupil_size"));
  }
}

TEST_CASE("the second stage on a synthetic eye: what the model leaves is removed beside the model's own gaze, and nothing is added where there is nothing to remove") {
  // Each eye's pupil seen through something the model has no term for: a smooth displacement across the field (px), as a cornea that
  // is not a sphere would make. The model fits what it can and leaves the rest: a systematic error across the targets' range.
  struct Seen {
    const Bench& bench;
    const Subject& subject;
    double px_per_100deg2;  // the displacement at 10° horizontal and 10° vertical
    std::shared_ptr<SampleBlock> sample(const std::array<Target, 2>& lines) const {
      std::array<std::array<double, 2>, 2> p{};
      for (std::size_t e = 0; e < 2; ++e) {
        REQUIRE(eye_project(subject.eyes[e], fick_direction(lines[e].h, lines[e].v), 0.0, p[e][0], p[e][1]));
        p[e][0] += px_per_100deg2 * lines[e].h * lines[e].v / 100.0;
        p[e][1] += px_per_100deg2 * (lines[e].h * lines[e].h - lines[e].v * lines[e].v) / 100.0;
      }
      return bench.sample(p);
    }
    std::vector<TaggedSample> look_at(const std::vector<Target>& targets) const {
      std::vector<TaggedSample> out;
      const double distance = target_distance(*bench.settings.snapshot());
      for (std::size_t k = 0; k < targets.size(); ++k) {
        const std::array<Target, 2> lines = {eye_target(targets[k], subject.eyes[0].rest_center, distance),
                                             eye_target(targets[k], subject.eyes[1].rest_center, distance)};
        for (int i = 0; i < 5; ++i) {
          out.push_back({static_cast<int>(k), targets[k], sample(lines)});
          out.back().eyes = lines;
        }
      }
      return out;
    }
  };
  // The eyes' own lines through each of these (inside the range the targets cover), what each stage gives: the eye's angles and
  // the model's own, per eye.
  struct Gazes {
    std::array<double, 2> angles{}, model{};  // the worst error against the line looked along, per eye's stage and the model's own
    double apart = 0;                         // the largest distance between the eye's angles and the model's own
  };
  const std::vector<std::pair<double, double>> inside = {{7, -3}, {-9, 8}, {4, 10}, {0, 0}, {-3, -9}};
  auto gazes = [&](Bench& bench, const Seen& seen) {
    Gazes g;
    for (const auto& [h, v] : inside) {
      auto b = seen.sample({Target{h, v}, Target{h, v}});
      bench.plugin->apply(*b, Models(&bench.models), *bench.settings.snapshot());
      for (const Eye eye : {Eye::Left, Eye::Right}) {
        const auto a = b->read<out::EyeAngles>(eye);
        const auto m = b->read<out::EyeModelAngles>(eye);
        REQUIRE(a.good());
        REQUIRE(m.good());
        g.angles[static_cast<std::size_t>(eye)] = std::max(g.angles[static_cast<std::size_t>(eye)], std::hypot(a->h - h, a->v - v));
        g.model[static_cast<std::size_t>(eye)] = std::max(g.model[static_cast<std::size_t>(eye)], std::hypot(m->h - h, m->v - v));
        g.apart = std::max(g.apart, std::hypot(a->h - m->h, a->v - m->v));
      }
    }
    return g;
  };
  const auto targets = calibration_targets(9, 12, 1.0);

  SECTION("a systematic error: the second stage brings the gaze nearer to where the eye looked, the model's own is what it was") {
    Bench on, off;
    on.settings.set("calibration.gaze.eye_model.second_stage", std::string("quadratic"));
    const Subject subject = Subject::typical(on);
    const Seen seen_on{on, subject, 1.0}, seen_off{off, subject, 1.0};
    const auto fitted_on = on.fit("grid", seen_on.look_at(targets));
    const auto fitted_off = off.fit("grid", seen_off.look_at(targets));
    INFO(fitted_on.message);
    REQUIRE(fitted_on.ok);
    REQUIRE(fitted_off.ok);
    const auto model_on = on.models.get("oi/eye/model"), model_off = off.models.get("oi/eye/model");
    for (const char* eye : {"left", "right"}) {
      INFO(eye);
      CHECK_FALSE(model_off->values[eye].contains("second_stage"));  // off: nothing in the record
      const Json& stage = model_on->values[eye]["second_stage"];
      REQUIRE(stage["applied"] == true);
      CHECK(stage["order"] == "quadratic");
      CHECK(stage["terms"].size() == 5);  // h, v, h·v, h², v²: nothing else is an input
      CHECK(stage["per_target"].size() == 9);
      // The model's own error, the stage's on the targets it was fitted on, and on the targets left out; the model's own is what it is without the stage.
      const double model_error = model_on->quality["error_deg"][eye].get<double>();
      CHECK(model_error == Catch::Approx(model_off->quality["error_deg"][eye].get<double>()));
      CHECK(stage["rms_deg"]["model"].get<double>() == Catch::Approx(model_error));
      CHECK(model_error > 0.05);  // the error the stage is for
      CHECK(stage["rms_deg"]["held_out"].get<double>() < 0.6 * model_error);
      CHECK(stage["rms_deg"]["fitted"].get<double>() <= stage["rms_deg"]["held_out"].get<double>());
      CHECK(model_on->quality["second_stage"][eye]["applied"] == true);
      CHECK(model_on->quality["second_stage"][eye]["held_out_deg"].get<double>() == Catch::Approx(stage["rms_deg"]["held_out"].get<double>()));
    }
    CHECK(fitted_on.message.find("second stage") != std::string::npos);  // said in the fit's message, not only in the record
    CHECK(fitted_off.message.find("second stage") == std::string::npos);
    const Gazes with = gazes(on, seen_on), without = gazes(off, seen_off);
    for (std::size_t e = 0; e < 2; ++e) {
      INFO("eye " << e << ": the stage's worst " << with.angles[e] << "°, the model's " << with.model[e] << "°");
      CHECK(with.angles[e] < 0.6 * with.model[e]);                        // nearer to the truth between the targets
      CHECK(with.model[e] == Catch::Approx(without.angles[e]).margin(1e-9));  // and the model's own gaze, the same with and without
    }
    CHECK(with.apart > 0.02);  // the two are two gazes
    CHECK(without.apart < 1e-12);  // with no stage they are one
    // The point on the screen is where the eye's angles point, the second stage in them, not where the model's own do (issue #117).
    {
      const double distance = target_distance(*on.settings.snapshot());
      const auto head_model = on.models.get("oi/head/model");
      REQUIRE(head_model);
      const Pose found = calibrated_head(head_model->values);
      auto b = seen_on.sample({Target{-9, 8}, Target{-9, 8}});
      on.plugin->apply(*b, Models(&on.models), *on.settings.snapshot());
      for (int e = 0; e < kEyeCount; ++e) {
        const Eye eye = kEyes[static_cast<std::size_t>(e)];
        const auto a = b->read<out::EyeAngles>(eye);
        const auto m = b->read<out::EyeModelAngles>(eye);
        const auto p = b->read<out::GazeScreenPoint>(eye);
        REQUIRE(p.good());
        Vec3 place;
        REQUIRE(model_eye_place(head_model->values, e, place));
        const Point staged = on_plane(place, rotate(found.rotation, fick_direction(a->h, a->v)), distance);
        const Point own = on_plane(place, rotate(found.rotation, fick_direction(m->h, m->v)), distance);
        CHECK_THAT(p->point.x, WithinAbs(staged.x, 1e-9));
        CHECK_THAT(p->point.y, WithinAbs(staged.y, 1e-9));
        CHECK(std::hypot(p->point.x - own.x, p->point.y - own.y) > 0.2);  // mm: the stage moved it
      }
    }
    // Beyond the range the targets covered the stage holds what it had at the edge (exactly, in the unit test): it never adds more
    // than the most it adds inside, however far out, so it does not extrapolate.
    auto added = [&](double h) {
      auto b = seen_on.sample({Target{h, 0}, Target{h, 0}});
      on.plugin->apply(*b, Models(&on.models), *on.settings.snapshot());
      const auto a = b->read<out::EyeAngles>(Eye::Left);
      const auto m = b->read<out::EyeModelAngles>(Eye::Left);
      return std::hypot(a->h - m->h, a->v - m->v);
    };
    const double most = model_on->values["left"]["second_stage"]["max_correction_deg"].get<double>();
    CHECK(most > 0.3);
    for (const double h : {15.0, 20.0, 35.0, 60.0}) CHECK(added(h) <= most + 1e-9);

    // One target after a grid re-places the eye and keeps the stage with the range, as the grid's; a record read again gives the same gaze.
    const auto drift = on.fit("one_point", seen_on.look_at({{0, 0}}));
    REQUIRE(drift.ok);
    for (const char* eye : {"left", "right"}) CHECK(on.models.get("oi/eye/model")->values[eye]["second_stage"] == model_on->values[eye]["second_stage"]);
    Bench again;
    Model copy = *model_on;
    copy.values = Json::parse(model_on->values.dump());
    again.models.set(copy);
    const Gazes read = gazes(again, Seen{again, subject, 1.0});
    for (std::size_t e = 0; e < 2; ++e) CHECK(read.angles[e] == Catch::Approx(with.angles[e]).margin(1e-9));
  }

  SECTION("no error to remove: the second stage adds next to nothing, and says how much") {
    Bench bench;
    bench.settings.set("calibration.gaze.eye_model.second_stage", std::string("quadratic"));
    const Subject subject = Subject::typical(bench);
    const Seen seen{bench, subject, 0.0};  // the model's own eye
    const auto r = bench.fit("grid", seen.look_at(targets));
    INFO(r.message);
    REQUIRE(r.ok);
    const auto model = bench.models.get("oi/eye/model");
    for (const char* eye : {"left", "right"}) {
      const Json& stage = model->values[eye]["second_stage"];
      REQUIRE(stage.contains("per_target"));  // fitted and scored; whether the model's own 0.01° had a smooth part a tenth better to take is its own
      CHECK(stage["max_correction_deg"].get<double>() < 0.05);
      CHECK(stage["large"] == false);
    }
    CHECK(gazes(bench, seen).apart < 0.05);
  }

  SECTION("a large correction is said: the model is wrong here") {
    Bench bench;
    bench.settings.set("calibration.gaze.eye_model.second_stage", std::string("quadratic"));
    bench.settings.set("calibration.gaze.eye_model.second_stage_large", 0.05);  // deg
    const Subject subject = Subject::typical(bench);
    const Seen seen{bench, subject, 1.0};
    const auto r = bench.fit("grid", seen.look_at(targets));
    REQUIRE(r.ok);
    INFO(r.message);
    CHECK(r.message.find("the model is wrong here") != std::string::npos);
    for (const char* eye : {"left", "right"}) {
      CHECK(bench.models.get("oi/eye/model")->values[eye]["second_stage"]["large"] == true);
      CHECK(bench.models.get("oi/eye/model")->quality["second_stage"][eye]["large"] == true);
    }
  }

  SECTION("too few targets for a quadratic: it is not fitted, the record says why, and the gaze is the model's own") {
    Bench bench;
    bench.settings.set("calibration.gaze.eye_model.second_stage", std::string("quadratic"));
    const Subject subject = Subject::typical(bench);
    const Seen seen{bench, subject, 1.0};
    const auto r = bench.fit("grid", seen.look_at(calibration_targets(5, 12, 1.0)));
    INFO(r.message);
    REQUIRE(r.ok);
    for (const char* eye : {"left", "right"}) {
      const Json& stage = bench.models.get("oi/eye/model")->values[eye]["second_stage"];
      CHECK(stage["applied"] == false);
      CHECK(stage["why"].get<std::string>().find("too few targets") == 0);
    }
    CHECK(r.message.find("was not applied") != std::string::npos);
    CHECK(gazes(bench, seen).apart < 1e-12);
    // A linear map of two terms can be told from five targets: fitted and scored on the targets left out (kept if it beats the model's own there).
    Bench linear;
    linear.settings.set("calibration.gaze.eye_model.second_stage", std::string("linear"));
    REQUIRE(linear.fit("grid", Seen{linear, subject, 1.0}.look_at(calibration_targets(5, 12, 1.0))).ok);
    CHECK(linear.models.get("oi/eye/model")->values["left"]["second_stage"].contains("per_target"));
  }
}

TEST_CASE("one target places a typical eye: exact when the eye is typical") {
  Bench bench;
  // A typical eye where the rig says, its camera the rig's (0.07 mm per pixel, straight ahead,
  // through a mirror).
  const Subject typical = Subject::typical(bench);
  // No model: no gaze.
  auto s = typical.sample(bench, 0, 0);
  CHECK_FALSE(bench.gaze(*s)[0].good());

  const auto r = bench.fit("one_point", typical.look_at(bench, {{0, 0}}));
  INFO(r.message);
  REQUIRE(r.ok);
  s = typical.sample(bench, 12, -7);
  const auto gaze = bench.gaze(*s);
  for (const auto& g : gaze) {
    REQUIRE(g.good());
    CHECK_THAT(g->h, WithinAbs(12, 1e-6));
    CHECK_THAT(g->v, WithinAbs(-7, 1e-6));
  }
  // The orientation and the angles agree: h and v are the quaternion's Fick angles.
  const auto ang = s->read<out::EyeAngles>(Eye::Left);
  const auto ori = s->read<out::EyeOrientation>(Eye::Left);
  REQUIRE(ang.good());
  REQUIRE(ori.good());
  const Vec3 turned = rotate(ori->quaternion, {.x = 1, .y = 0, .z = 0});
  const Vec3 line = fick_direction(ang->h, ang->v);
  CHECK_THAT(turned.x, WithinAbs(line.x, 1e-9));
  CHECK_THAT(turned.y, WithinAbs(line.y, 1e-9));
  CHECK_THAT(turned.z, WithinAbs(line.z, 1e-9));
  CHECK_THAT(ang->h, WithinAbs(12, 1e-6));
  // No torsion measured: the quaternion is the eye as Listing's law turns it (PLUGINS-SPEC 8.5), whose Fick torsion at an oblique gaze isn't
  // zero, an assumption and not a measure: the torsion angles are NaN, and so are the conjugate's and the vergence's.
  CHECK_THAT(listing_torsion(ori->quaternion), WithinAbs(0, 1e-9));
  CHECK(std::isnan(ang->t));
  CHECK(std::isnan(ang->listing_torsion));
  CHECK_THAT(euler_zyx_from_quaternion(ori->quaternion).x, WithinAbs(euler_zyx_from_quaternion(eye_orientation(fick_direction(12, -7), 0.0)).x, 1e-6));
  CHECK(std::isnan(s->read<out::GazeConjugateAngles>()->t));
  CHECK(std::isnan(s->read<out::GazeVergence>()->listing_torsion));
}

TEST_CASE("one target doesn't read the iris: the eye's depth is the rig's, whatever the iris shows") {
  // A typical eye 11 mm nearer its camera than the rig says, so its pixels are smaller (0.05 mm at
  // the pupil, not 0.07). The iris's width in the image would say so, but the fit doesn't read it
  // (the PI, 2026-11-23: the camera's calibration and the rig give the scale): with it or without
  // it, the same eye, taken for bigger than it is, as the rig puts it.
  std::array<double, 2> h_seen{};
  for (const bool iris : {false, true}) {
    INFO((iris ? "with" : "without") << " the iris's width");
    Bench bench;
    std::array<Eye3D, 2> eyes{};
    for (int e = 0; e < 2; ++e) {
      CameraRig rig = camera_rig(*bench.settings.snapshot(), e);
      rig.sensor_width = 320;
      rig.sensor_height = 240;
      set_camera_rig(bench.settings, e, rig, ChangeOrigin::Code);
      Eye3D& eye = eyes[static_cast<std::size_t>(e)];
      eye.camera = rig_camera(rig);
      const double nearer = (1.0 - 0.05 / 0.07) * (norm(eye.camera.position() - usual_eye_places()[static_cast<std::size_t>(e)]) -
                                                   EyeShape{}.pupil_distance_mm);
      eye.rest_center = usual_eye_places()[static_cast<std::size_t>(e)] + Vec3{.x = nearer, .y = 0.0, .z = 0.0};
      eye.alpha_h = typical_alpha_h_deg(e);
    }
    double mm = 0;
    (void)orthographic_view(eyes[0], mm);
    REQUIRE_THAT(mm, WithinAbs(0.05, 1e-6));
    // The iris as the camera shows it: how wide it looks, the eye looking straight ahead (Eye3D::iris_px).
    bench.iris_px = iris ? iris_width_px(eyes[0]) : 0;
    std::vector<TaggedSample> look;
    std::array<Target, 2> lines{};
    std::array<std::array<double, 2>, 2> p{};
    for (std::size_t e = 0; e < 2; ++e) {
      lines[e] = eye_target(Target{0, 0}, eyes[e].rest_center, target_distance(*bench.settings.snapshot()));
      REQUIRE(eye_project(eyes[e], fick_direction(lines[e].h, lines[e].v), 0.0, p[e][0], p[e][1]));
    }
    for (int k = 0; k < 5; ++k) {
      look.push_back({0, Target{0, 0}, bench.sample(p)});
      look.back().eyes = lines;
    }
    const auto r = bench.fit("one_point", look);
    INFO(r.message);
    REQUIRE(r.ok);
    CHECK(r.message.find("iris") == std::string::npos);
    std::array<std::array<double, 2>, 2> later{};
    for (std::size_t e = 0; e < 2; ++e) REQUIRE(eye_project(eyes[e], fick_direction(15, 8), 0.0, later[e][0], later[e][1]));
    auto s = bench.sample(later);
    const auto gaze = bench.gaze(*s);
    REQUIRE(gaze[0].good());
    h_seen[iris ? 1 : 0] = gaze[0]->h;
    CHECK(std::abs(gaze[0]->h - 15) > 4);  // the eye taken for 40% bigger than it is: one target can't tell
    // Each eye keeps the typical width, nothing measured of it (PLUGINS-SPEC 8.13).
    const auto m = bench.models.get("oi/eye/model");
    REQUIRE(m);
    for (int e = 0; e < kEyeCount; ++e) {
      Eye3D fitted;
      REQUIRE(eye_3d_from_model(m->values[eye_key(e)], fitted));
      CHECK(std::isnan(fitted.iris_px));
      CHECK_THAT(fitted.iris_mm, WithinAbs(11.7, 1e-9));  // the population's, 2 x a fraction x the scale: equal to rounding
    }
  }
  CHECK(h_seen[0] == h_seen[1]);
}

TEST_CASE("the iris's width: how it looks, through the eye and back (PLUGINS-SPEC 8.13)") {
  Bench bench;
  Eye3D eye = Subject::typical(bench).eyes[0];
  // How wide the iris looks is the limbus's width (white to white), the eye looking straight ahead:
  // the iris's edge as the eye model draws it.
  EyeInImage drawn;
  REQUIRE(eye_in_image(eye, kNoTurn, drawn));
  CHECK_THAT(iris_width_px(eye), WithinAbs(drawn.iris.major, 1e-9));
  // Wider the truer width, and back again.
  double last = 0;
  for (const double mm : {10.0, 11.7, 13.0}) {
    eye.iris_mm = mm;
    const double w = iris_width_px(eye);
    CHECK(w > last);
    last = w;
    CHECK_THAT(iris_mm_showing(eye, w), WithinAbs(mm, 1e-4));
  }
  // Nearly the limbus's width over its depth straight ahead (how the fits had it until 2026-11-22),
  // the circle's ellipse being exact.
  eye.iris_mm = 11.7;
  const Vec3 limbus = eye.rest_center + Vec3{.x = eye_outline(eye.shape, 11.7).limbus_depth_mm, .y = 0.0, .z = 0.0};
  const double pinhole = 11.7 * eye.camera.lens.f / dot(limbus - eye.camera.position(), eye.camera.forward());
  WARN("the iris 11.7 mm wide looks " << iris_width_px(eye) << " px white to white (" << pinhole << " px from its depth)");
  CHECK_THAT(iris_width_px(eye) / pinhole, WithinAbs(1.0, 0.01));
  // None so narrow or so wide: no width.
  CHECK(std::isnan(iris_mm_showing(eye, 1.0)));
  CHECK(std::isnan(iris_mm_showing(eye, 1e5)));
  // Kept: with iris_px known, iris_mm what shows it; without, as it was.
  eye.iris_px = 1.05 * iris_width_px(eye);
  REQUIRE(keep_iris(eye));
  CHECK_THAT(iris_width_px(eye), WithinAbs(eye.iris_px, 1e-3));
  CHECK(eye.iris_mm > 11.7);
  Eye3D unknown = Subject::typical(bench).eyes[0];
  REQUIRE(keep_iris(unknown));
  CHECK_THAT(unknown.iris_mm, WithinAbs(kTypicalIrisMm, 1e-9));
}

TEST_CASE("the iris's width: the fits don't read it, the eye model keeps the typical one (PLUGINS-SPEC 8.13)") {
  Bench bench;
  const Subject typical = Subject::typical(bench);
  // A step's measure, the iris 5 % wider than the typical eye's where the rig puts it: not read (the
  // PI, 2026-11-23), by one target or a grid.
  bench.iris_px = 1.05 * iris_width_px(typical.eyes[0]);
  REQUIRE(bench.fit("one_point", typical.look_at(bench, {{0, 0}})).ok);
  auto m = bench.models.get("oi/eye/model");
  REQUIRE(m);
  ModelEye left, right;
  REQUIRE(model_eye(m->values["left"], left));
  REQUIRE(model_eye(m->values["right"], right));
  for (const ModelEye* e : {&left, &right}) {
    CHECK(std::isnan(e->eye.iris_px));
    CHECK_THAT(e->eye.iris_mm, WithinAbs(kTypicalIrisMm, 1e-9));
  }
  // Other calibrations read the eye model's width (one ruler).
  CHECK(iris_width(Models(&bench.models), 0) == left.eye.iris_mm);
  REQUIRE(bench.fit("grid", typical.look_at(bench, calibration_targets(9, 10, 1.0))).ok);
  m = bench.models.get("oi/eye/model");
  ModelEye after;
  REQUIRE(model_eye(m->values["left"], after));
  CHECK(std::isnan(after.eye.iris_px));
  CHECK_THAT(after.eye.iris_mm, WithinAbs(kTypicalIrisMm, 1e-9));
  // Forgotten: the width assumed again.
  bench.models.clear_all();
  CHECK(iris_width(Models(&bench.models), 0) == kTypicalIrisMm);
  // An eye model without the width it was made with isn't an eye model (no old forms).
  ModelEye read;
  Json eye = m->values["left"];
  CHECK(model_eye(eye, read));
  eye.erase("iris_mm");
  CHECK_FALSE(model_eye(eye, read));
  // Nor one without its shape: its cornea, as well as its size.
  eye = m->values["left"];
  eye.erase("cornea_offset_mm");
  CHECK_FALSE(model_eye(eye, read));
}

TEST_CASE("a grid fits the eye, the camera where the rig says, and one target re-places it") {
  for (const bool glints : {false, true}) {
    INFO((glints ? "pupil-to-glint vector" : "pupil"));
    Bench bench(glints);
    test::hold_head_still(bench.settings);  // the eyes are drawn where they are, the head still between targets
    // Each camera below and to the side, rolled, where the rig says: the grid takes it from there
    // (PLUGINS-SPEC 8.12).
    for (const auto& [c, az, el, roll] : {std::tuple{0, 9.0, -21.0, 4.0}, std::tuple{1, -7.0, -19.0, -3.0}}) {
      // 50 mm from where a typical head's eye is, seen from it as the subject's camera is
      // (PLUGINS-SPEC 8.14): its direction and its image's turn.
      CameraRig rig = camera_rig(*bench.settings.snapshot(), c);
      rig = camera_seen_as(rig, Vec3{.x = 0, .y = c == 0 ? -31.5 : 31.5, .z = 0}, 50,
                           EyeCamera{.azimuth = az, .elevation = el, .roll = roll});
      set_camera_rig(bench.settings, c, rig, ChangeOrigin::Code);
    }
    // Not a typical eye (bigger, its iris with it, the typical eye's proportions; its alpha its own),
    // its cameras where the rig says. Nothing measures its iris: the fit takes it as the typical eye's
    // at the size it finds (PLUGINS-SPEC 8.13).
    Subject subject = Subject::typical(bench);
    subject.glints = glints;
    for (Eye3D& eye : subject.eyes) {
      eye.shape = EyeShape{}.scaled_to(11.3);
      eye.iris_mm = kTypicalIrisMm * 11.3 / EyeShape{}.pupil_distance_mm;
    }
    subject.eyes[0].alpha_h = 4.1;
    subject.eyes[0].alpha_v = 1.2;
    subject.eyes[1].alpha_h = -5.6;
    subject.eyes[1].alpha_v = 0.4;

    // ±12° (not ±15°): the camera sees the eye from 21° below and a few degrees aside, so a target 15° up has the glint's normal 47° off the pupil's axis,
    // past the aspheric cornea's edge (44.5° where the sphere's was 48.6°, D619): no glint there, as on a real eye.
    const auto r = bench.fit("grid", subject.look_at(bench, calibration_targets(9, 12, 1.0)));
    INFO(r.message);
    REQUIRE(r.ok);
    const auto model = bench.models.get("oi/eye/model");
    REQUIRE(model);
    for (const char* eye : {"left", "right"}) {
      INFO(eye);
      CHECK(model->quality["error_deg"][eye].get<double>() < 0.1);  // the model's own, at the targets
      CHECK(model->values[eye]["basis"] == "fitted");  // a grid's: said once, in the record
    }
    test::release_head(bench.settings);  // what follows is the head moving after the grid, which the rig allows
    auto check = [&](const Subject& now, double within) {
      double worst = 0;
      for (const auto& [h, v] : std::vector<std::pair<double, double>>{{7, -3}, {-12, 9}, {4, 13}}) {
        INFO(h << ", " << v);
        auto s = now.sample(bench, h, v);
        for (const auto& g : bench.gaze(*s)) {
          REQUIRE(g.good());
          worst = std::max(worst, std::hypot(g->h - h, g->v - v));
        }
      }
      CHECK(worst < within);
      return worst;
    };
    (void)check(subject, 0.15);  // the model's own: up to 0.10° on the vector (2026-11-21, no correction)

    // The cameras move against the head (a headset slipping), 1 mm across and 0.6 mm up, and nothing
    // measures it here.
    Subject slipped = subject;
    for (auto& e : slipped.eyes) {
      e.camera.frame_from_camera = Pose{.rotation = kNoTurn, .translation = {.x = 0.0, .y = -1.0, .z = -0.6}} *  // 1 mm left, 0.6 mm up
                                   e.camera.frame_from_camera;
    }
    if (glints) {
      // The glints move with the eye, but less than the cornea (the light 50 mm away, at the camera):
      // the pupil-to-glint vector follows most of the slip, not all (the pupil alone: about 5.5°
      // per mm).
      WARN("the vector after a 1.2 mm slip nothing measured: gaze within " << check(slipped, 1.5) << "°");
    } else {
      // One target puts the model back where the eye is, keeping what the grid fitted (its size and
      // depth as the priors split them, so seen from 1° further round, a little off).
      const auto grid_head = bench.models.get("oi/head/model");
      REQUIRE(grid_head);
      // The head's pose (the fit's priors beside it aside).
      auto pose = [](const Json& head) {
        return Json{{"left_mm", head["left_mm"]}, {"up_mm", head["up_mm"]}, {"roll_deg", head["roll_deg"]},
                    {"eye_distance_mm", head["eye_distance_mm"]}};
      };
      const Json calibrated = pose(grid_head->values["head"]);
      CHECK(pose(grid_head->values["at_calibration"]) == calibrated);  // a grid finds the head it is calibrated at
      CHECK(grid_head->values["at_calibration"]["by"] == "oi.gaze.eye_model: Start calibration");
      CHECK(grid_head->values["at_calibration"].contains("time"));
      CHECK_FALSE(grid_head->values.contains("corrections"));
      const auto again = bench.fit("one_point", slipped.look_at(bench, {{0, 0}}));
      REQUIRE(again.ok);
      (void)check(slipped, 0.3);
      // The correction says how far the head moved from the calibration's, and keeps the calibration's head.
      INFO(again.message);
      CHECK(again.message.find("drift corrected") == 0);
      CHECK(again.message.find("since the calibration") != std::string::npos);
      const auto corrected = bench.models.get("oi/head/model");
      REQUIRE(corrected);
      CHECK(pose(corrected->values["at_calibration"]) == calibrated);
      CHECK(corrected->values["at_calibration"]["by"] == "oi.gaze.eye_model: Start calibration");  // the calibration's, kept
      // The eyes' distance is the subject's: the calibration's posterior is a correction's prior, so it moves within
      // what the calibration knew of it (a hair, here), not freely.
      const double spread = corrected->values["at_calibration"]["priors"]["eye_distance"]["spread"].get<double>();
      CHECK(spread < 1.0);
      CHECK(std::abs(corrected->values["head"]["eye_distance_mm"].get<double>() - calibrated["eye_distance_mm"].get<double>()) < spread);
      // A sample of the head's displacement, with no slip step to compare it with.
      REQUIRE(corrected->values["corrections"].size() == 1);
      CHECK(corrected->values["corrections"][0]["slip"].is_null());
      CHECK(again.message.find("the slip step") == std::string::npos);
      CHECK(pose(corrected->values["head"]) != calibrated);
      CHECK(bench.models.get("oi/eye/model")->by == "oi.gaze.eye_model: Drift correction");
      // One target after one target: the drift is recorded each time (the first had a grid's model to compare
      // with, the second a correction's), the head moved from the calibration's, not from the correction's.
      const auto twice = bench.fit("one_point", slipped.look_at(bench, {{0, 0}}));
      REQUIRE(twice.ok);
      CHECK(pose(bench.models.get("oi/head/model")->values["at_calibration"]) == calibrated);
      REQUIRE(bench.models.get("oi/head/model")->values["corrections"].size() == 2);
      CHECK(bench.models.get("oi/eye/model")->values["drift"].size() == 4);  // two corrections, two eyes
      CHECK(twice.message.find("since the calibration") != std::string::npos);
    }
  }
}

TEST_CASE("a head that moves between targets: the grid tells each target's displacement from the eye's turn, and the eye it finds is the eye (PLUGINS-SPEC 8.5.3, D620)") {
  // The typical eyes of the grid above, the pupil and the glint, but the head is somewhere else at each target: both eyes together, a
  // few tenths of a millimetre to the side and up, the cameras and lights where they were; a person's head, slow: each target's place is the last one's
  // and a step (the steps of a head on a chin rest are a tenth or two of a millimetre). What the head does not touch (where the pupil is
  // against the glint) is the eye's turn alone, so the displacements are the fit's to find and the eye is not the one that takes them up.
  Bench bench(true);
  Subject subject = Subject::typical(bench);
  subject.glints = true;
  // Not a typical eye (bigger, the typical eye's proportions, its alpha its own), as in the grid above: the population's mean must not be the answer.
  for (Eye3D& eye : subject.eyes) {
    eye.shape = EyeShape{}.scaled_to(11.3);
    eye.iris_mm = kTypicalIrisMm * 11.3 / EyeShape{}.pupil_distance_mm;
  }
  subject.eyes[0].alpha_h = 4.1;
  subject.eyes[0].alpha_v = 1.2;
  subject.eyes[1].alpha_h = -5.6;
  subject.eyes[1].alpha_v = 0.4;
  const auto targets = calibration_targets(9, 15, 1.0);
  // The steps between one target and the next, mm: y to the right, z down. The head slides down a little and to one side as the grid goes on.
  constexpr std::array<std::array<double, 2>, 9> kStep = {{{0, 0}, {0.10, 0.25}, {0.12, -0.10}, {0.05, 0.30}, {-0.08, 0.22}, {0.14, -0.05}, {0.10, 0.28}, {-0.04, 0.18}, {0.11, 0.12}}};
  std::vector<std::array<double, 2>> head;  // each target's displacement, mm
  std::vector<TaggedSample> samples;
  for (std::size_t k = 0; k < targets.size(); ++k) {
    head.push_back({(k ? head[k - 1][0] : 0.0) + kStep[k][0], (k ? head[k - 1][1] : 0.0) + kStep[k][1]});
    Subject now = subject;
    for (Eye3D& eye : now.eyes) {
      eye.rest_center.y += head[k][0];
      eye.rest_center.z += head[k][1];
    }
    for (TaggedSample& t : now.look_at(bench, {targets[k]})) {
      t.target = static_cast<int>(k);
      samples.push_back(std::move(t));
    }
  }
  double truth_rms_y = 0, truth_rms_z = 0, mean_y = 0, mean_z = 0;
  for (const auto& d : head) {
    mean_y += d[0] / static_cast<double>(head.size());
    mean_z += d[1] / static_cast<double>(head.size());
  }
  for (const auto& d : head) {
    truth_rms_y += (d[0] - mean_y) * (d[0] - mean_y) / static_cast<double>(head.size());
    truth_rms_z += (d[1] - mean_z) * (d[1] - mean_z) / static_cast<double>(head.size());
  }
  truth_rms_y = std::sqrt(truth_rms_y);
  truth_rms_z = std::sqrt(truth_rms_z);

  const auto r = bench.fit("grid", samples);
  INFO(r.message);
  REQUIRE(r.ok);
  const auto model = bench.models.get("oi/eye/model");
  const auto head_model = bench.models.get("oi/head/model");
  REQUIRE(model);
  REQUIRE(head_model);
  // The displacements are found: how far the head wandered (rms about the mean, which the head's own place takes), said beside the tolerance that capped it.
  const Json& wander = head_model->values["head"]["wander"];
  CHECK(wander["targets"] == 9);
  CHECK_THAT(wander["y_mm"]["rms"].get<double>(), WithinAbs(truth_rms_y, 0.05));
  CHECK_THAT(wander["z_mm"]["rms"].get<double>(), WithinAbs(truth_rms_z, 0.05));
  CHECK(wander["roll_deg"]["rms"].get<double>() < 0.1);  // the head did not roll

  // The same frames with the head declared still: the rig's word is wrong, and what the glints say of the cornea goes wrong with it.
  test::hold_head_still(bench.settings);
  const auto still = bench.fit("grid", samples);
  REQUIRE(still.ok);
  const auto held = bench.models.get("oi/eye/model");
  REQUIRE(held);
  for (const char* key : {"left", "right"}) {
    INFO(key);
    const Eye3D& truth = subject.eyes[std::string(key) == "left" ? 0 : 1];
    ModelEye with, without;
    REQUIRE(model_eye(model->values[key], with));
    REQUIRE(model_eye(held->values[key], without));
    WARN(key << ": the cornea's radius " << with.eye.shape.cornea_radius_mm << " mm with the wander, " << without.eye.shape.cornea_radius_mm << " declared still, the eye's "
              << truth.shape.cornea_radius_mm << "; the size " << with.eye.shape.pupil_distance_mm << " and " << without.eye.shape.pupil_distance_mm << ", the eye's " << truth.shape.pupil_distance_mm);
    CHECK_THAT(with.eye.shape.cornea_radius_mm, WithinAbs(truth.shape.cornea_radius_mm, 0.1));
    CHECK_THAT(with.eye.shape.pupil_distance_mm, WithinAbs(truth.shape.pupil_distance_mm, 0.1));
    // A head this slow (a third of a millimetre up or down in all) leaves the still fit's cornea 0.35 to 0.45 mm off, 10 times the wander's.
    CHECK(std::abs(without.eye.shape.cornea_radius_mm - truth.shape.cornea_radius_mm) > 0.3);
  }
  // Not checked: a frame's gaze at a head that has moved. The pupil-to-glint vector moves with it (1 mm at the camera's 50 mm is 1.1°); the wander
  // keeps that out of the eye the fit finds, it does not correct gaze.
}

TEST_CASE("the eye model's point on the screen: where each eye's line of sight meets the rig's screen, and both eyes' (D548, issue #117)") {
  // A subject who looks at known places on the screen, each eye from where it is, seen exactly as the model's geometry says: after a
  // grid, each eye's point (oi/gaze/screen_point) and both eyes' (oi/gaze/conjugate_screen_point) against the place looked at, in mm.
  struct Errors {
    std::array<double, 2> eye{};  // each eye's worst, mm
    double both = 0;              // both eyes' worst, mm
    double level = 0;             // what each eye's worst would be with its angles taken as the rig's (the head level), mm
    double roll_found = 0;        // the roll the calibration found, deg
  };
  // The subject's head at `head` in the rig (rig_from_head), the eyes typical or not: fitted on a grid, then looking at places on
  // the screen that are not the grid's, some beyond it.
  auto measure = [&](const Pose& head, bool typical) {
    Bench bench;
    const double distance = target_distance(*bench.settings.snapshot());
    Subject subject = Subject::typical(bench);
    if (!typical) {  // bigger eyes, each its own alpha (as the grid's test above)
      for (Eye3D& eye : subject.eyes) {
        eye.shape = EyeShape{}.scaled_to(11.3);
        eye.iris_mm = kTypicalIrisMm * 11.3 / EyeShape{}.pupil_distance_mm;
      }
      subject.eyes[0].alpha_h = 4.1;
      subject.eyes[0].alpha_v = 1.2;
      subject.eyes[1].alpha_h = -5.6;
      subject.eyes[1].alpha_v = 0.4;
    }
    // Each eye in its head's own frame: where a typical head's is, its camera where the rig has it, seen from that head.
    std::array<Vec3, 2> in_rig{};
    for (std::size_t e = 0; e < 2; ++e) {
      in_rig[e] = head(subject.eyes[e].rest_center);
      subject.eyes[e].camera = rig_camera(camera_rig(*bench.settings.snapshot(), static_cast<int>(e))).in(inverse(head));
    }
    // Looking at a place on the screen: each eye's own line to it, in its head's axes, as gaze is.
    auto looking_at = [&](const Target& at) {
      return std::array<Target, 2>{target_in_head(at, in_rig[0], distance, head), target_in_head(at, in_rig[1], distance, head)};
    };
    std::vector<TaggedSample> grid;
    const auto targets = calibration_targets(9, 12, 1.0);
    for (std::size_t k = 0; k < targets.size(); ++k) {
      for (int i = 0; i < 5; ++i) {
        grid.push_back({static_cast<int>(k), targets[k], subject.sample(bench, looking_at(targets[k]))});
        grid.back().eyes = {eye_target(targets[k], in_rig[0], distance), eye_target(targets[k], in_rig[1], distance)};
      }
    }
    const auto r = bench.fit("grid", grid);
    INFO(r.message);
    REQUIRE(r.ok);
    const auto head_model = bench.models.get("oi/head/model");
    REQUIRE(head_model);
    Errors out;
    out.roll_found = head_model->values["head"]["roll_deg"].get<double>();
    for (const Target at : {Target{0, 0}, Target{7, -3}, Target{-9, 8}, Target{4, 10}, Target{-11, -6}, Target{16, 5}}) {
      INFO("looking at " << at.h << ", " << at.v);
      double tx = 0, ty = 0;
      REQUIRE(fick_to_screen(at.h, at.v, distance, tx, ty));
      auto s = subject.sample(bench, looking_at(at));
      bench.plugin->apply(*s, Models(&bench.models), *bench.settings.snapshot());
      double sum_x = 0, sum_y = 0;
      for (int e = 0; e < kEyeCount; ++e) {
        const Eye eye = kEyes[static_cast<std::size_t>(e)];
        const auto angles = s->read<out::EyeAngles>(eye);
        const auto point = s->read<out::GazeScreenPoint>(eye);
        REQUIRE(angles.good());
        REQUIRE(point.good());
        CHECK(point.header->quality == 1.0f);  // as its angles'
        out.eye[static_cast<std::size_t>(e)] = std::max(out.eye[static_cast<std::size_t>(e)], std::hypot(point->point.x - tx, point->point.y - ty));
        // It is the eye's angles' line, from where the head model has the eye, turned by the head the calibration found (no head
        // step here says how the head is turned): the ray and the screen's plane, worked out apart.
        Vec3 place;
        REQUIRE(model_eye_place(head_model->values, e, place));
        const Pose found = calibrated_head(head_model->values);
        const Point want = on_plane(place, rotate(found.rotation, fick_direction(angles->h, angles->v)), distance);
        CHECK_THAT(point->point.x, WithinAbs(want.x, 1e-9));
        CHECK_THAT(point->point.y, WithinAbs(want.y, 1e-9));
        const Point level = on_plane(place, fick_direction(angles->h, angles->v), distance);  // were the head taken as level
        out.level = std::max(out.level, std::hypot(level.x - tx, level.y - ty));
        sum_x += point->point.x;
        sum_y += point->point.y;
      }
      // Both eyes': the mean of the two eyes' points (PLUGINS-SPEC 20.3).
      const auto both = s->read<out::GazeConjugateScreenPoint>();
      REQUIRE(both.good());
      CHECK_THAT(both->point.x, WithinAbs(sum_x / 2, 1e-12));
      CHECK_THAT(both->point.y, WithinAbs(sum_y / 2, 1e-12));
      out.both = std::max(out.both, std::hypot(both->point.x - tx, both->point.y - ty));
    }
    // An eye whose pupil is lost has no point, for its angles' reason, and both eyes' has none either (20.3).
    auto lost = subject.sample(bench, looking_at({3, 2}));
    lost->write(bench.center, lost->layout().view_of(Eye::Left), Status::NoPupil);
    bench.plugin->apply(*lost, Models(&bench.models), *bench.settings.snapshot());
    CHECK(lost->read<out::GazeScreenPoint>(Eye::Left).status() == lost->read<out::EyeAngles>(Eye::Left).status());
    CHECK_FALSE(lost->read<out::GazeScreenPoint>(Eye::Left).good());
    CHECK(lost->read<out::GazeScreenPoint>(Eye::Right).good());
    CHECK_FALSE(lost->read<out::GazeConjugateScreenPoint>().good());
    return out;
  };

  SECTION("the head where the rig expects it, typical eyes: the point is the place looked at") {
    const Errors e = measure(Pose{}, true);
    WARN("the eye model's point on the screen, typical eyes, the head where the rig expects it: within " << e.eye[0] << " mm (left), "
                                                                                                        << e.eye[1] << " mm (right), " << e.both << " mm (both eyes)");
    for (const double mm : e.eye) CHECK(mm < 1e-6);  // the model's own geometry: exact (1e-10 mm, 2026-11-30)
    CHECK(e.both < 1e-6);
  }
  SECTION("eyes that are not typical: the point is as right as the model's gaze") {
    const Errors e = measure(Pose{}, false);
    WARN("the eye model's point on the screen, eyes that are not typical: within " << e.eye[0] << " mm (left), " << e.eye[1]
                                                                                   << " mm (right), " << e.both << " mm (both eyes)");
    // 0.29 mm at worst (2026-11-30): 0.03° at the screen's 613.5 mm, the model's own error with these eyes.
    for (const double mm : e.eye) CHECK(mm < 0.6);
    CHECK(e.both < 0.6);
  }
  SECTION("the head off and rolled, and no head step: the angles are in the head's axes as the calibration found it, and the point is turned by that head") {
    // 2 mm to the left, 1.5 mm low, rolled 4° (right ear down).
    const Pose head{.rotation = quaternion_about({.x = 1, .y = 0, .z = 0}, 4.0 * kRadPerDeg), .translation = {.x = 0, .y = -2.0, .z = 1.5}};
    const Errors e = measure(head, true);
    WARN("the eye model's point on the screen, the head 2 mm left, 1.5 mm low and rolled 4° (found: " << e.roll_found << "°): within "
         << e.eye[0] << " mm (left), " << e.eye[1] << " mm (right), " << e.both << " mm (both eyes); with the angles taken as the rig's (the head level), "
         << e.level << " mm");
    CHECK_THAT(e.roll_found, WithinAbs(4.0, 0.1));
    for (const double mm : e.eye) CHECK(mm < 0.1);  // 0.03 mm at worst (2026-11-30)
    CHECK(e.both < 0.1);
    CHECK(e.level > 5.0);  // 15 mm (1.4°): what the head's roll is worth on the screen, the reason the head found is the one taken
  }
}

TEST_CASE("the eye model on synthetic eyes: one target, then a grid", "[slow]") {
  Tracker t;
  test::use_rig_of_source(t);  // the rig is the profile's: this test's source draws with its own
  t.commands().invoke("calibration.set", {{"steps", Json::array({"oi.gaze.eye_model"})}});
  // The pupil alone: the default pipeline has the glints step, which would make it the pupil-to-glint vector (PLUGINS-SPEC 8.10).
  t.commands().invoke("pipeline.connect", {{"step", "oi.gaze.eye_model"}, {"input", "oi/glints"}, {"from", nullptr}});
  // The synthetic eyes' rig gives the pixel size: 150 px per unit sine of a typical eye.
  CHECK_THAT(eye_view(camera_rig(*t.settings().snapshot(), 0), 0).mm_per_px, WithinAbs(10.4 / 150, 1e-9));
  t.commands().invoke("settings.set", {{"path", "calibration.gaze.eye_model.settle"}, {"value", 0.3}});
  t.commands().invoke("settings.set", {{"path", "calibration.gaze.eye_model.collect"}, {"value", 0.25}});
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 100; }, 5.0));

  auto look = [&](double h, double v, double tolerance) {
    t.source()->subject()->look_at({h, v}, kFarAway);
    std::this_thread::sleep_for(std::chrono::milliseconds(400));
    const auto s = t.latest_sample();
    REQUIRE(s);
    for (int e = 0; e < kEyeCount; ++e) {
      INFO("eye " << e << " looking at " << h << ", " << v);
      const auto gaze = s->read<out::EyeAngles>(kEyes[static_cast<std::size_t>(e)]);
      REQUIRE(gaze.good());
      CHECK_THAT(gaze->h, WithinAbs(h, tolerance));
      CHECK_THAT(gaze->v, WithinAbs(v, tolerance));
    }
  };

  t.commands().invoke("calibration.start", {{"component", "oi.gaze.eye_model"}, {"procedure", "one_point"}});
  REQUIRE(wait_for([&] { return t.calibration_status()["active"] == false; }, 10.0));
  INFO(t.calibration_status().dump());
  REQUIRE(t.calibration_status()["result"]["ok"] == true);
  // Typical values only: the synthetic eye isn't quite a sphere seen from the front (its
  // camera is tilted), so roughly right; the data says it's an average eye.
  look(6, -4, 0.5);
  CHECK(t.models().get("oi/eye/model")->values["left"]["basis"] == "average");

  const Json started = t.commands().invoke("calibration.start", {{"component", "oi.gaze.eye_model"}, {"procedure", "grid"}});
  CHECK(started["targets"] == 10);  // the 9, and the center again last
  REQUIRE(wait_for([&] { return t.calibration_status()["active"] == false; }, 20.0));
  INFO(t.calibration_status().dump());
  REQUIRE(t.calibration_status()["result"]["ok"] == true);
  {
    // Its frames: at each target, where the fit puts the gaze of every frame collected there, each
    // eye's (the gaze field's points, UI-SPEC 12), from the result it says.
    const Json points = t.commands().invoke("calibration.points", Json::object());
    CHECK(points["time"] == t.calibration_status()["result"]["time"]);
    REQUIRE(points["targets"].size() == 10);
    CHECK(points["targets"][9]["at"] == points["targets"][0]["at"]);
    std::size_t frames = 0;
    for (const auto& target : points["targets"]) {
      INFO(target.dump().substr(0, 200));
      REQUIRE(target["left"].size() > 0);
      REQUIRE(target["right"].size() > 0);
      frames += target["left"].size();
    }
    CHECK(frames <= t.calibration_status()["result"]["samples"].get<std::size_t>());  // each frame once
    CHECK_FALSE(t.calibration_status()["result"].contains("targets"));  // not in the status: fetched every poll
    // What it fits on at each target, each frame (Calibration::signal_points): the pupil, as "pupil" has it.
    CHECK(points["signal_points"] == Json::array({"pupil"}));
    for (const auto& target : points["targets"]) {
      REQUIRE(target.contains("signal"));
      CHECK(target["signal"]["left"] == target["pupil"]["left"]);
    }
  }
  {
    // The whole run, every frame since it started (calibration.signal): far more than the frames
    // collected at the targets (the settles too), and followed from where it left off.
    const Json all = t.commands().invoke("calibration.signal", Json::object());
    CHECK(all["names"] == Json::array({"pupil"}));
    const auto count = all["count"].get<std::size_t>();
    CHECK(count > t.calibration_status()["result"]["samples"].get<std::size_t>());
    REQUIRE(all["t"].size() == count);
    REQUIRE(all["left"].size() == count);
    CHECK(all["left"][count / 2].size() == 2);
    CHECK(all["t"][count - 1].get<double>() - all["t"][0].get<double>() > 10 * 0.55);  // 10 targets of 0.3 + 0.25 s
    const Json rest = t.commands().invoke("calibration.signal", {{"run", all["run"]}, {"from", count - 5}});
    CHECK(rest["from"] == count - 5);
    CHECK(rest["t"].size() == 5);
    CHECK(rest["left"][4] == all["left"][count - 1]);
    const Json other = t.commands().invoke("calibration.signal", {{"run", all["run"].get<std::uint64_t>() + 7}, {"from", 3}});
    CHECK(other["from"] == 0);  // another run's: from its start
  }
  // The model's own error at the targets.
  const auto grid = t.models().get("oi/eye/model");
  REQUIRE(grid);
  for (const char* eye : {"left", "right"}) {
    INFO(eye);
    WARN("synthetic eyes, " << eye << ": the model's error at the grid's targets "
                            << grid->quality["error_deg"][eye].get<double>() << "°, at most "
                            << grid->quality["max_error_deg"][eye].get<double>() << "°");
    CHECK(grid->quality["error_deg"][eye].get<double>() < 0.3);
  }
  look(6, -4, 0.3);
  CHECK(grid->values["left"]["basis"] == "fitted");
  look(-8, 7, 0.3);
  // Beyond the grid's targets by more than 1°: the model extrapolates, and the data says so. Each
  // eye's own targets (PLUGINS-SPEC 8.12): at 600 mm the left eye's ±10° grid goes to about +13°.
  t.source()->subject()->look_at({16, 0}, kFarAway);
  std::this_thread::sleep_for(std::chrono::milliseconds(400));
  CHECK(t.latest_sample()->read<out::EyeAngles>(Eye::Left)->h > grid->values["left"]["range_deg"]["h"][1].get<double>() + 1.0);  // outside, as a reader works it out from the record

  // One target after the grid (PLUGINS-SPEC 8.8): the drift, how far the fitted model was off at
  // the target before placing the eye again. Nothing moved, so it's small, and gaze stays right.
  t.commands().invoke("calibration.start", {{"component", "oi.gaze.eye_model"}, {"procedure", "one_point"}});
  REQUIRE(wait_for([&] { return t.calibration_status()["active"] == false; }, 10.0));
  INFO(t.calibration_status().dump());
  REQUIRE(t.calibration_status()["result"]["ok"] == true);
  const auto eye = t.models().get("oi/eye/model");
  REQUIRE(eye);
  REQUIRE(eye->values["drift"].size() == 2);  // one per eye
  for (const auto& d : eye->values["drift"]) CHECK(d["error_deg"].get<double>() < 0.3);
  CHECK(eye->quality["drift_deg"].contains("left"));
  CHECK(eye->values["left"]["fitted"].size() > 1);  // what the grid fitted is kept
  look(6, -4, 0.3);
  t.commands().invoke("tracking.stop");
}

TEST_CASE("the eye model lists its settings, so the interface shows them; the iris's width is the core's") {
  Tracker t;
  const auto plugin = describe_components("oi.gaze.eye_model");
  REQUIRE(plugin.size() == 1);
  std::set<std::string> paths;
  for (const auto& st : plugin[0]["settings"]) paths.insert(st.value("path", ""));
  // No iris width setting (PLUGINS-SPEC 8.13: the typical width, assumed); the camera's place and lens
  // are the rig's.
  CHECK_FALSE(paths.count("subject.iris_mm"));
  CHECK_FALSE(paths.count("view.mm_per_px"));
  // The typed-in iris size went (decision 4).
  CHECK(describe_components("iris.manual").empty());
}

TEST_CASE("the iris's width: no setting, the typical width assumed (PLUGINS-SPEC 8.13)") {
  Tracker t;
  t.commands().invoke("calibration.set", {{"steps", Json::array()}});
  t.set_analysis(Json::array({"events.blinks.status"}));  // no gaze, so no saccades (PLUGINS-SPEC 7)
  t.commands().invoke("pipeline.set", {{"eye", {"oi.pupil_approx.blob", "oi.glints.blob", "oi.pupil.centroid", "oi.torsion.iris"}}});
  INFO(Json(t.plugin_problems()).dump());
  REQUIRE(t.plugin_problems().empty());
  // Nobody knows their own (the PI: "nobody will know their iris size ever"): no width to type, the
  // subject's, the view's or torsion's.
  const auto snap = t.settings().snapshot();
  for (int i = 0; i < snap->size(); ++i) {
    const std::string& path = snap->desc(i).path;
    INFO(path);
    CHECK(path.find("iris_mm") == std::string::npos);
    CHECK(path.find("iris_radius") == std::string::npos);
  }
  CHECK_FALSE(t.calibration_list().contains("subject"));
}

TEST_CASE("the eye model's iris width: a run keeps it, and loading the run brings it back (PLUGINS-SPEC 8.13)") {
  const fs::path data = fs::temp_directory_path() / ("openiris2-test-iris-width-" + std::to_string(std::random_device{}()));
  Tracker t;
  test::use_rig_of_source(t);  // the rig is the profile's: this test's source draws with its own
  t.commands().invoke("settings.set", {{"path", "recording.folder"}, {"value", data.string()}});
  t.commands().invoke("calibration.set", {{"steps", Json::array({"oi.gaze.eye_model"})}});
  t.commands().invoke("settings.set", {{"path", "calibration.gaze.eye_model.settle"}, {"value", 0.1}});
  t.commands().invoke("settings.set", {{"path", "calibration.gaze.eye_model.collect"}, {"value", 0.15}});
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 30; }, 5.0));
  t.commands().invoke("calibration.start", {{"component", "oi.gaze.eye_model"}, {"procedure", "one_point"}});
  REQUIRE(wait_for([&] { return t.calibration_status()["active"] == false; }, 10.0));
  REQUIRE(t.calibration_status()["result"]["ok"] == true);
  // The eye model keeps the typical width (the fit doesn't read the iris; the synthetic eyes draw the
  // typical width).
  const auto eye = t.models().get("oi/eye/model");
  REQUIRE(eye);
  INFO(t.calibration_status()["result"]["message"].get<std::string>());
  const double left = model_iris_mm(*eye, 0), right = model_iris_mm(*eye, 1);
  WARN("the synthetic eyes' iris (" << kTypicalIrisMm << " mm drawn), the eye model's: " << left << " and " << right << " mm");
  CHECK_THAT(left, Catch::Matchers::WithinRel(kTypicalIrisMm, 0.01));
  CHECK_THAT(right, Catch::Matchers::WithinRel(kTypicalIrisMm, 0.01));
  const std::string run = (data / "run.json").string();
  t.commands().invoke("calibration.save", {{"file", run}});
  CHECK_FALSE(t.calibration_status()["result"].contains("replaced"));  // its models in effect
  // Cleared: the result says its models are no longer in effect.
  t.commands().invoke("models.reset", Json::object());
  CHECK_FALSE(t.models().get("oi/eye/model"));
  REQUIRE(t.calibration_status()["result"].contains("replaced"));
  CHECK(t.calibration_status()["result"]["replaced"]["by"].is_null());
  // Loading the run brings its models back, the width with them: in effect again.
  t.commands().invoke("calibration.load", {{"file", run}});
  CHECK(model_iris_mm(*t.models().get("oi/eye/model"), 0) == left);
  CHECK_FALSE(t.calibration_status()["result"].contains("replaced"));
  t.commands().invoke("tracking.stop");
  std::error_code ec;
  fs::remove_all(data, ec);
}

// ---- The eye model placed by hand (PLUGINS-SPEC 8.8.1) ----

namespace {

/// The 3D eye model placed by hand (its Calibrate by hand) and applying it: a pupil and a glint
/// before it, two eyes, a camera on each.
struct HandBench {
  Settings settings;
  CalibrationPtr model;
  Out<out::PupilCenter> center;
  Out<out::Glints> glints;
  Out<out::IrisSize> iris;
  std::shared_ptr<const SampleLayout> layout;
  ModelStore models;

  /// `glints_connected`: the pipeline connects the glints to the eye model, which places the cornea at them (PLUGINS-SPEC 8.10); else the pupil alone,
  /// the glints in the samples left unread.
  explicit HandBench(bool glints_connected = false) {
    register_builtin_calibrations();
    model = CalibrationRegistry::instance().create("oi.gaze.eye_model");
    REQUIRE(model);
    declare_subject(settings);
    settings.set(kSubjectPopulation, std::string("le-grand"), ChangeOrigin::Code);  // the truth is Le Grand's eye
    Declarations stage(settings, "test.", "oi.test.pupil", 0);
    center = stage.provide<out::PupilCenter>();
    glints = stage.provide<out::Glints>();
    iris = stage.provide<out::IrisSize>();
    Declarations m(settings, "calibration.gaze.eye_model.", "oi.gaze.eye_model", 1);
    model->declare(m);
    ComponentDeclaration stage_declaration = stage.take(), model_declaration = m.take();
    SampleLayout::Connections connections(2);  // the stage reads nothing; each input of the eye model by the rule, but the glints'
    for (const DeclaredInput& in : model_declaration.inputs) {
      connections[1].push_back(!glints_connected && in.def == &out::Glints::def() ? SampleLayout::kUnconnected : SampleLayout::kAny);
    }
    layout = SampleLayout::build({stage_declaration, model_declaration}, {Eye::Left, Eye::Right}, connections);
    // A camera on each eye (0 left, 1 right): the rig's defaults (straight ahead, through a
    // mirror), at 0.07 mm per pixel, its sensor 320 × 240.
    declare_rig_cameras(settings);  // the rig's count (2, the default) and every camera's settings
    for (int c = 0; c < kEyeCount; ++c) {
      CameraRig rig = default_camera_rig(c, 0.07);  // 50 mm in front of its eye, facing it
      rig.sensor_width = 320;
      rig.sensor_height = 240;
      set_camera_rig(settings, c, rig, ChangeOrigin::Code);
    }
  }

  /// A sample with each eye's pupil, and each eye's glint (none when NaN).
  [[nodiscard]] std::shared_ptr<SampleBlock> sample(const std::array<std::array<double, 2>, 2>& pupil,
                                                    const std::array<std::array<double, 2>, 2>& glint = {{{kNaN, kNaN}, {kNaN, kNaN}}}) const {
    auto b = SampleBlock::make(layout);
    for (int e = 0; e < kEyeCount; ++e) {
      const auto ue = static_cast<std::size_t>(e);
      const int view = layout->view_of(static_cast<Eye>(e));
      b->info.views[static_cast<std::size_t>(view)].tracked = true;
      b->info.views[static_cast<std::size_t>(view)].camera = e;
      b->info.views[static_cast<std::size_t>(view)].region = {0, 0, 320, 240};
      b->write(center, view, Status::Good).center = {pupil[ue][0], pupil[ue][1]};
      auto& g = b->write(glints, view, Status::Good);
      g.glints.count = std::isnan(glint[ue][0]) ? 0 : 1;
      g.glints.items[0].position = {glint[ue][0], glint[ue][1]};
    }
    return b;
  }

  FitResult place(const Json& placed, const std::shared_ptr<SampleBlock>& frame) {
    auto r = model->fit("by_hand", {TaggedSample{0, Target{}, frame, placed}}, Models(&models), *settings.snapshot());
    if (r.ok) {
      for (auto& m : r.models) models.set(m);
      for (const auto& id : r.cleared) models.clear(id);
    }
    return r;
  }

  /// Gaze for a sample, per eye, from the model in effect.
  std::array<Output<out::EyeAngles>, 2> gaze(SampleBlock& s) {
    model->apply(s, Models(&models), *settings.snapshot());
    return {s.read<out::EyeAngles>(Eye::Left), s.read<out::EyeAngles>(Eye::Right)};
  }
};

/// Two typical eyes where the rig says eyes are, through the bench's cameras: where the rig puts
/// them, or, with `seen`, where each shows from its eye in that direction (not where the rig says).
std::array<Eye3D, 2> typical_eyes(const HandBench& bench, const std::optional<EyeCamera>& seen = std::nullopt) {
  std::array<Eye3D, 2> eyes{};
  const auto snap = bench.settings.snapshot();
  for (int e = 0; e < 2; ++e) {
    Eye3D& eye = eyes[static_cast<std::size_t>(e)];
    eye.rest_center = usual_eye_places()[static_cast<std::size_t>(e)];
    eye.alpha_h = typical_alpha_h_deg(e);
    CameraRig rig = camera_rig(*snap, e);
    if (seen) rig = camera_seen_as(rig, eye.rest_center, norm(Vec3{.x = rig.x, .y = rig.y, .z = rig.z} - eye.rest_center), *seen);
    eye.camera = rig_camera(rig);
  }
  return eyes;
}

std::array<std::array<double, 2>, 2> pupils_of(const std::array<Eye3D, 2>& eyes, double h, double v) {
  std::array<std::array<double, 2>, 2> p{};
  for (std::size_t e = 0; e < 2; ++e) REQUIRE(eye_project(eyes[e], fick_direction(h, v), 0.0, p[e][0], p[e][1]));
  return p;
}

/// Each eye looking at target `at` on the screen (at the display's distance), from where it is: its
/// pupil, and its line of sight (the target as the eye sees it).
std::array<std::array<double, 2>, 2> pupils_at_target(const std::array<Eye3D, 2>& eyes, const Target& at, double distance,
                                                      std::array<Target, 2>& lines) {
  std::array<std::array<double, 2>, 2> p{};
  for (std::size_t e = 0; e < 2; ++e) {
    lines[e] = eye_target(at, eyes[e].rest_center, distance);
    REQUIRE(eye_project(eyes[e], fick_direction(lines[e].h, lines[e].v), 0.0, p[e][0], p[e][1]));
  }
  return p;
}

/// Where each eye's center shows, and the pixel size at its pupil looking at the camera: what the
/// drawing for placing by hand shows of it.
Point center_px(const Eye3D& eye) {
  Point c;
  REQUIRE(eye.camera.project(eye.rest_center, c.x, c.y));
  return c;
}
double pupil_mm_per_px(const Eye3D& eye) {
  double mm = 0;
  (void)orthographic_view(eye, mm);
  return mm;
}

/// What a hand would place for these eyes: their centers and size as the drawing shows them,
/// typical alpha.
Json placement_of(const std::array<Eye3D, 2>& eyes, bool zero = false) {
  Json placed = {{"zero", zero}};
  for (std::size_t e = 0; e < 2; ++e) {
    const Point c = center_px(eyes[e]);
    placed[eye_key(e)] = {{"center", {c.x, c.y}},
                                         {"mm_per_px", pupil_mm_per_px(eyes[e])},
                                         {"shape", eye_shape_json(EyeShape{})},
                                         {"alpha_deg", {eyes[e].alpha_h, eyes[e].alpha_v}}};
  }
  return placed;
}

}  // namespace

TEST_CASE("the eye model placed by hand: exact when the globe is put where it is (PLUGINS-SPEC 8.8.1)") {
  HandBench bench;
  const auto eyes = typical_eyes(bench);
  // Placed on a frame where the eye looks somewhere unknown, not at a target.
  const auto r = bench.place(placement_of(eyes), bench.sample(pupils_of(eyes, 8, 3)));
  INFO(r.message);
  REQUIRE(r.ok);
  CHECK(r.message.find("left looking 8.0° right, 3.0° up on its frame") != std::string::npos);
  const auto m = bench.models.get("oi/eye/model");
  REQUIRE(m);
  CHECK(m->source == "by hand");
  CHECK(m->values["left"]["placed"] == Json::array({"center", "scale", "shape", "alpha"}));
  CHECK(m->values["left"]["fitted"].empty());
  CHECK(m->values["left"]["basis"] == "by_hand");  // no grid has checked it
  auto s = bench.sample(pupils_of(eyes, 12, -7));
  const auto gaze = bench.gaze(*s);
  for (const auto& g : gaze) {
    REQUIRE(g.good());
    CHECK_THAT(g->h, WithinAbs(12, 1e-6));
    CHECK_THAT(g->v, WithinAbs(-7, 1e-6));
  }
  // Torsion reads the same model (model_eye).
  ModelEye read;
  REQUIRE(model_eye(m->values["left"], read));
  CHECK_FALSE(read.glints);
  CHECK_THAT(read.geometry.center_x, WithinAbs(center_px(eyes[0]).x, 1e-9));
  CHECK_THAT(read.mm_per_px, WithinAbs(pupil_mm_per_px(eyes[0]), 1e-12));
  CHECK_THAT(read.eye.shape.cornea_offset_mm, WithinAbs(EyeShape{}.cornea_offset_mm, 1e-12));
}

TEST_CASE("the eye model placed by hand: where placing starts") {
  HandBench bench(true);  // the glints connected: the placement with glints starts the cornea at them
  const auto eyes = typical_eyes(bench);
  const auto frame_at = [&](double h, double v, bool glints) {
    const auto p = pupils_of(eyes, h, v);
    std::array<std::array<double, 2>, 2> g{{{kNaN, kNaN}, {kNaN, kNaN}}};
    if (glints) {
      // A light at the camera: its reflection on the cornea.
      for (std::size_t e = 0; e < 2; ++e) {
        REQUIRE(eye_glint(eyes[e], pupil_axis_of(eyes[e], fick_direction(h, v), 0.0), eyes[e].camera.position(), g[e][0],
                          g[e][1]));
      }
    }
    return TaggedSample{0, Target{}, bench.sample(p, g), Json()};
  };
  const auto snap = bench.settings.snapshot();
  // Nothing in effect, no glints: typical values, as if the eye looked straight ahead.
  Json w = bench.model->placing("by_hand", frame_at(0, 0, false), Models(&bench.models), *snap);
  REQUIRE(w["eyes"].contains("left"));
  CHECK(w["eyes"]["left"]["from"] == "the default eye model, looking straight ahead");
  // The drawing's orthographic start, against the eye through the lens: within half a pixel.
  CHECK_THAT(w["eyes"]["left"]["start"]["center"][0].get<double>(), WithinAbs(center_px(eyes[0]).x, 0.5));
  CHECK_THAT(w["eyes"]["left"]["start"]["mm_per_px"].get<double>(), WithinAbs(0.07, 1e-9));
  CHECK(w["eyes"]["left"]["pupil"].is_array());
  // With glints: the cornea's center at them, the globe at the typical ratio beyond, seen about
  // orthographically: within 0.8 mm for a typical eye looking 14° and 9° away (as on the rendered
  // goggles).
  w = bench.model->placing("by_hand", frame_at(14, -9, true), Models(&bench.models), *snap);
  CHECK(w["eyes"]["right"]["from"] == "the first glint (a light at the camera taken: the rig has none)");
  CHECK(std::hypot(w["eyes"]["right"]["start"]["center"][0].get<double>() - center_px(eyes[1]).x,
                   w["eyes"]["right"]["start"]["center"][1].get<double>() - center_px(eyes[1]).y) < 0.8 / 0.07);
  CHECK(w["eyes"]["right"]["glints"].size() == 1);
  // A placement by hand in effect: the next starts from it.
  Json placed = placement_of(eyes);
  placed["left"]["center"] = {140, 100};
  REQUIRE(bench.place(placed, bench.sample(pupils_of(eyes, 0, 0))).ok);
  w = bench.model->placing("by_hand", frame_at(5, 5, true), Models(&bench.models), *snap);
  CHECK(w["eyes"]["left"]["from"] == "the placement in effect");
  CHECK_THAT(w["eyes"]["left"]["start"]["center"][0].get<double>(), WithinAbs(140, 1e-9));
}

TEST_CASE("the eye model placed by hand with the zero: the camera's direction from that frame") {
  HandBench bench;
  // The camera isn't where the rig says (straight ahead): 20° below the eye and 5° to its right.
  const auto eyes = typical_eyes(bench, EyeCamera{.azimuth = 5, .elevation = -20});
  auto later = bench.sample(pupils_of(eyes, 12, -7));
  SECTION("without the zero, the rig's direction: gaze is off") {
    REQUIRE(bench.place(placement_of(eyes), bench.sample(pupils_of(eyes, 3, 2))).ok);
    const auto gaze = bench.gaze(*later);
    REQUIRE(gaze[0].good());
    CHECK(std::hypot(gaze[0]->h - 12, gaze[0]->v + 7) > 5);
  }
  SECTION("the frame is the subject looking at zero: right everywhere") {
    const auto r = bench.place(placement_of(eyes, true), bench.sample(pupils_of(eyes, 0, 0)));
    INFO(r.message);
    REQUIRE(r.ok);
    const auto m = bench.models.get("oi/eye/model");
    CHECK(m->values["left"]["placed"].back() == "zero");
    ModelEye read;
    REQUIRE(model_eye(m->values["left"], read));
    CHECK_THAT(read.geometry.camera.azimuth, WithinAbs(5, 1e-6));
    CHECK_THAT(read.geometry.camera.elevation, WithinAbs(-20, 1e-6));
    CHECK(m->quality["zero"] == true);
    const auto gaze = bench.gaze(*later);
    for (const auto& g : gaze) {
      REQUIRE(g.good());
      CHECK_THAT(g->h, WithinAbs(12, 1e-6));
      CHECK_THAT(g->v, WithinAbs(-7, 1e-6));
    }
  }
}

TEST_CASE("the eye model placed by hand: what doesn't fit is refused") {
  HandBench bench;
  const auto eyes = typical_eyes(bench);
  auto frame = bench.sample(pupils_of(eyes, 10, 0));
  SECTION("nothing placed") { CHECK_FALSE(bench.place(Json(), frame).ok); }
  SECTION("the pupil beyond the globe") {
    Json placed = placement_of(eyes);
    placed["left"]["center"] = {center_px(eyes[0]).x + 200, center_px(eyes[0]).y};  // the pupil's sphere is 149 px
    placed.erase("right");
    const auto r = bench.place(placed, frame);
    CHECK_FALSE(r.ok);
    CHECK(r.message.find("farther from the globe's center") != std::string::npos);
  }
  SECTION("a pupil's distance no eye has") {
    Json placed = placement_of(eyes);
    placed["left"]["shape"]["pupil_distance_mm"] = 3.0;
    placed.erase("right");
    CHECK_FALSE(bench.place(placed, frame).ok);
  }
  SECTION("a cornea no eye has: its center in front of the pupil") {
    Json placed = placement_of(eyes);
    placed["left"]["shape"]["cornea_offset_mm"] = 11.0;
    placed.erase("right");
    CHECK_FALSE(bench.place(placed, frame).ok);
  }
}

TEST_CASE("one target after a placement by hand moves the globe and says how far off it was") {
  HandBench bench;
  const auto eyes = typical_eyes(bench);
  Json placed = placement_of(eyes);
  placed["left"]["center"] = {center_px(eyes[0]).x + 10, center_px(eyes[0]).y};  // 10 px off: about 3.9° at 0.07 mm per pixel
  REQUIRE(bench.place(placed, bench.sample(pupils_of(eyes, 4, 4))).ok);
  // The 3D eye model's one target: the subject looks at the center of the screen, each eye from
  // where it is.
  std::vector<TaggedSample> look;
  std::array<Target, 2> lines{};
  const auto at_center = pupils_at_target(eyes, Target{0, 0}, target_distance(*bench.settings.snapshot()), lines);
  for (int i = 0; i < 5; ++i) {
    look.push_back({0, Target{0, 0}, bench.sample(at_center)});
    look.back().eyes = lines;
  }
  auto r = bench.model->fit("one_point", look, Models(&bench.models), *bench.settings.snapshot());
  INFO(r.message);
  REQUIRE(r.ok);
  for (auto& m : r.models) bench.models.set(m);
  const auto m = bench.models.get("oi/eye/model");
  CHECK(m->values["left"].contains("placed"));  // what the hand set stays, and says so
  CHECK(m->values["left"]["fitted"] == Json::array({"center"}));
  ModelEye read;
  REQUIRE(model_eye(m->values["left"], read));
  // Back where it is: the priors (the place where the hand put it, 10 mm wide) pull a hair.
  CHECK_THAT(read.geometry.center_x, WithinAbs(center_px(eyes[0]).x, 1e-3));
  REQUIRE(m->values["drift"].size() == 2);
  // 10 px is 0.7 mm at the pupil, 0.9 mm at the globe's center 50 mm away: the pupil's axis turned
  // about asin(0.9 / 10.4).
  CHECK_THAT(m->quality["drift_deg"]["left"].get<double>(), WithinAbs(std::asin(0.88 / 10.4) * kDegPerRad, 0.3));
  CHECK(m->quality["drift_deg"]["right"].get<double>() < 1e-6);
  auto s = bench.sample(pupils_of(eyes, -9, 6));
  const auto gaze = bench.gaze(*s);
  REQUIRE(gaze[0].good());
  CHECK_THAT(gaze[0]->h, WithinAbs(-9, 1e-3));
  CHECK(m->values["left"]["basis"] == "by_hand");  // and a drift correction keeps it so
}

TEST_CASE("the eye's outline: the limbus where the cornea is as wide as the iris, the globe through it") {
  // Le Grand's eye with an 11.7 mm iris, the rendered eyes': the limbus 10.86 mm in front of the
  // center of rotation, the sclera 12.34 mm around it.
  const EyeOutline o = eye_outline(EyeShape{}, 11.7);
  CHECK_THAT(o.limbus_depth_mm, WithinAbs(10.859, 1e-3));
  CHECK_THAT(o.globe_radius_mm, WithinAbs(12.335, 1e-3));
  CHECK_THAT(o.limbus_radius_mm, WithinAbs(5.85, 1e-12));
}

namespace {

/// The point of `el` at parameter t (rad from its major axis).
Point ellipse_point(const Ellipse& el, double t) {
  const double a = el.angle * kRadPerDeg, u = 0.5 * el.major * std::cos(t), v = 0.5 * el.minor * std::sin(t);
  return {el.center.x + u * std::cos(a) - v * std::sin(a), el.center.y + u * std::sin(a) + v * std::cos(a)};
}
/// How far (x, y) is from `el`'s outline, in its own terms: 0 on it.
double off_ellipse(const Ellipse& el, double x, double y) {
  const double a = el.angle * kRadPerDeg, dx = x - el.center.x, dy = y - el.center.y;
  const double u = dx * std::cos(a) + dy * std::sin(a), v = -dx * std::sin(a) + dy * std::cos(a);
  return std::hypot(u / (0.5 * el.major), v / (0.5 * el.minor)) - 1.0;
}
/// Where the camera's ray through (x, y) meets the plane through `p` across `normal`.
Vec3 ray_on_plane(const Camera& camera, double x, double y, const Vec3& p, const Vec3& normal) {
  const Vec3 o = camera.position(), d = camera.frame_from_camera.turn(camera.lens.ray(x, y));
  return o + (dot(p - o, normal) / dot(d, normal)) * d;
}

}  // namespace

TEST_CASE("a circle in 3D through the camera's pinhole: exactly an ellipse") {
  Camera camera;
  camera.lens = {.known = true, .f = 800.0, .cx = 320.0, .cy = 240.0};
  // Facing the camera on its axis: a circle f r / z wide about the lens's center.
  Ellipse el;
  REQUIRE(circle_in_image(camera, {.x = 0, .y = 0, .z = 50}, {.x = 0, .y = 0, .z = 1}, 5.0, el));
  CHECK_THAT(el.center.x, WithinAbs(320, 1e-9));
  CHECK_THAT(el.center.y, WithinAbs(240, 1e-9));
  CHECK_THAT(el.major, WithinAbs(2 * 800 * 5.0 / 50, 1e-9));
  CHECK_THAT(el.minor, WithinAbs(el.major, 1e-9));
  // Tilted and off the axis, the camera turned and moved: the circle's
  // points show on the ellipse, and the camera's rays through the ellipse meet the circle.
  {
    camera.frame_from_camera = {.rotation = quaternion_about(unit({.x = 0.3, .y = -1, .z = 0.2}), 0.4),
                                .translation = {.x = 4, .y = -7, .z = 2}};
    const Vec3 c = camera.frame_from_camera({.x = 6, .y = -3, .z = 45});
    const Vec3 n = unit({.x = 0.5, .y = 0.2, .z = -1});
    const double r = 5.85;
    REQUIRE(circle_in_image(camera, c, n, r, el));
    CHECK(el.major > el.minor);
    CHECK(el.angle >= -90);
    CHECK(el.angle < 90);
    const Vec3 e1 = unit(cross(n, {.x = 0, .y = 0, .z = 1})), e2 = cross(n, e1);
    for (int k = 0; k < 24; ++k) {
      const double t = 2 * kPi * k / 24;
      double x = 0, y = 0;
      REQUIRE(camera.project(c + r * (std::cos(t) * e1 + std::sin(t) * e2), x, y));
      CHECK_THAT(off_ellipse(el, x, y), WithinAbs(0, 1e-9));
      const Point q = ellipse_point(el, t);
      CHECK_THAT(norm(ray_on_plane(camera, q.x, q.y, c, n) - c), WithinAbs(r, 1e-9));
    }
  }
  // Edge on, or partly behind the camera: no ellipse.
  camera.frame_from_camera = {};
  CHECK_FALSE(circle_in_image(camera, {.x = 0, .y = 0, .z = 50}, unit({.x = 0, .y = 50, .z = 0}), 5.0, el));
  CHECK_FALSE(circle_in_image(camera, {.x = 0, .y = 0, .z = 3}, {.x = 1, .y = 0, .z = 0}, 5.0, el));
  camera.lens.known = false;
  CHECK_FALSE(circle_in_image(camera, {.x = 0, .y = 0, .z = 50}, {.x = 0, .y = 0, .z = 1}, 5.0, el));
}

TEST_CASE("the eye model on the image, drawn from the model and the gaze given: its center, its spheres, the iris and "
          "the meridians where its camera shows them") {
  Bench bench;
  const Subject typical = Subject::typical(bench);
  const auto rig = bench.settings.snapshot()->rig_ptr();
  // What an interface draws the eye mark with (nothing of it in the sample): the model in effect,
  // the head model, and each frame the eye's orientation.
  std::array<EyeModelOnImage, kEyeCount> on_image;
  auto draw = [&](const SampleBlock& sample, int e, const Quaternion& q, EyeInImage& out) {
    return on_image[static_cast<std::size_t>(e)](sample, sample.layout().view_of(static_cast<Eye>(e)), q, rig,
                                                  bench.models.get(out::EyeModel::kId),
                                                  bench.models.get(out::HeadModel::kId), true, out);
  };
  // No model, no gaze: nothing to draw.
  auto s = typical.sample(bench, 0, 0);
  (void)bench.gaze(*s);
  EyeInImage none;
  CHECK_FALSE(s->read<out::EyeOrientation>(Eye::Left).good());
  CHECK_FALSE(draw(*s, 0, kNoTurn, none));
  // One target places the typical eye exactly: the model on the image is the eye's, through its
  // camera (the rig's, through a mirror), the eye turned 12° and −7°.
  const auto r = bench.fit("one_point", typical.look_at(bench, {{0, 0}}));
  INFO(r.message);
  REQUIRE(r.ok);
  // Turned 12° and −7°, and 35°: all of the limbus shows.
  for (const auto& [h, v] : {std::pair{12.0, -7.0}, std::pair{35.0, 0.0}})
  for (int e = 0; e < kEyeCount; ++e) {
    s = typical.sample(bench, h, v);
    (void)bench.gaze(*s);
    INFO("eye " << e << ", turned " << h << "° and " << v << "°");
    const Eye3D& eye = typical.eyes[static_cast<std::size_t>(e)];
    const auto orientation = s->read<out::EyeOrientation>(static_cast<Eye>(e));
    REQUIRE(orientation.good());
    EyeInImage drawn_value;
    REQUIRE(draw(*s, e, orientation->quaternion, drawn_value));
    const EyeInImage* drawn = &drawn_value;
    double x = 0, y = 0;
    REQUIRE(eye.camera.project(eye.rest_center, x, y));
    CHECK_THAT(drawn->center.x, WithinAbs(x, 1e-6));
    CHECK_THAT(drawn->center.y, WithinAbs(y, 1e-6));
    const EyeOutline o = eye_outline(eye.shape, eye.iris_mm);
    const Quaternion own = quaternion_product(eye_orientation(fick_direction(h, v), 0.0), alpha_turn(eye.alpha_h, eye.alpha_v));
    const Vec3 axis = rotate(own, {.x = 1, .y = 0, .z = 0});
    const Vec3 limbus = eye.rest_center + o.limbus_depth_mm * axis;
    const Vec3 cornea = eye.rest_center + eye.shape.cornea_offset_mm * axis;
    for (int k = 0; k < 16; ++k) {
      const double t = 2 * kPi * k / 16;
      // The globe's outline: the camera's rays through it graze the sclera's sphere.
      const Point g = ellipse_point(drawn->globe, t);
      CHECK_THAT(eye_ray_distance(eye, g.x, g.y), WithinAbs(o.globe_radius_mm, 1e-6));
    }
    // The iris: its edge as it shows, the limbus, white to white, on the cornea's outer surface, so seen
    // straight: an exact ellipse, the limbus's circle through the camera. Points round it are on it,
    // and all on the one arc drawn: the globe faces the camera all round the limbus until the eye
    // turns about 59° from it (the limbus is 31° off the pupil's axis on the globe).
    Ellipse limbus_ring;
    REQUIRE(circle_in_image(eye.camera, limbus, axis, o.limbus_radius_mm, limbus_ring));
    CHECK_THAT(drawn->iris.center.x, WithinAbs(limbus_ring.center.x, 1e-9));
    CHECK_THAT(drawn->iris.major, WithinAbs(limbus_ring.major, 1e-9));
    CHECK_THAT(drawn->iris.minor, WithinAbs(limbus_ring.minor, 1e-9));
    int shown = 0;
    for (int k = 0; k < 64; ++k) {
      const double a = 2 * kPi * (k + 0.5) / 64;
      const Vec3 at = limbus + o.limbus_radius_mm * (std::cos(a) * rotate(own, {.x = 0, .y = 1, .z = 0}) +
                                                     std::sin(a) * rotate(own, {.x = 0, .y = 0, .z = 1}));
      double x = 0, y = 0;
      REQUIRE(eye.camera.project(at, x, y));
      shown += dot(at - eye.rest_center, eye.camera.position() - at) > 0 ? 1 : 0;
      CHECK(std::abs(off_ellipse(drawn->iris, x, y)) * 0.5 * drawn->iris.minor < 1e-6);
    }
    CHECK(shown == 64);
    CHECK(drawn->iris_arcs == 1);
    CHECK(drawn->iris_seen[0].to - drawn->iris_seen[0].from == 360.0);
    // The pupil inside the iris, the iris inside the globe.
    const auto pupil = s->read<out::PupilCenter>(static_cast<Eye>(e));
    CHECK(off_ellipse(drawn->iris, pupil->center.x, pupil->center.y) < -0.5);
    CHECK(off_ellipse(drawn->globe, drawn->iris.center.x, drawn->iris.center.y) < -0.3);
    // The pupil's axis, drawn from the pupil to the cornea's apex: the model's pupil where the pupil
    // is seen (one target placed the eye exactly), the apex on the line from the center through it,
    // beyond it.
    CHECK(std::hypot(drawn->pupil.x - pupil->center.x, drawn->pupil.y - pupil->center.y) < 1e-3);
    const double ax = drawn->pupil.x - drawn->center.x, ay = drawn->pupil.y - drawn->center.y;
    const double bx = drawn->apex.x - drawn->center.x, by = drawn->apex.y - drawn->center.y;
    CHECK(std::abs(ax * by - ay * bx) / std::hypot(ax, ay) < 1e-6);
    CHECK(ax * bx + ay * by > ax * ax + ay * ay);
    // The globe and the cornea in the camera's frame, for their grids: the globe's center shows at the
    // center drawn, the turn's x is the pupil's axis, the radii and the limbus the eye's, the lens the
    // camera's.
    const Pose to_camera = inverse(eye.camera.frame_from_camera);
    CHECK(norm(drawn->globe_center - to_camera(eye.rest_center)) < 1e-9);
    CHECK(norm(drawn->cornea_center - to_camera(cornea)) < 1e-9);
    CHECK(norm(rotate(eye.camera.frame_from_camera.rotation, rotate(drawn->turn, {.x = 1, .y = 0, .z = 0})) - axis) < 1e-9);
    CHECK_THAT(drawn->globe_radius, WithinAbs(o.globe_radius_mm, 1e-12));
    CHECK_THAT(drawn->cornea_radius, WithinAbs(eye.shape.cornea_radius_mm, 1e-12));
    CHECK_THAT(drawn->limbus_deg, WithinAbs(std::atan2(o.limbus_radius_mm, o.limbus_depth_mm) / kRadPerDeg, 1e-12));
    CHECK_THAT(drawn->cornea_cap_deg, WithinAbs(std::asin(o.limbus_radius_mm / eye.shape.cornea_radius_mm) / kRadPerDeg, 1e-12));
    const GridLens& lens = drawn->lens;
    CHECK_THAT(lens.fx, WithinAbs(eye.camera.lens.f, 1e-3));
    CHECK_THAT(lens.cx, WithinAbs(eye.camera.lens.cx, 1e-3));
    CHECK_THAT(lens.cx + lens.fx * drawn->globe_center.x / drawn->globe_center.z, WithinAbs(drawn->center.x, 1e-3));
    CHECK_THAT(lens.cy + lens.fy * drawn->globe_center.y / drawn->globe_center.z, WithinAbs(drawn->center.y, 1e-3));
    // The globe's grid from them: every point inside its outline.
    const auto grid = sphere_grid(drawn->globe_center, drawn->turn, drawn->globe_radius, drawn->limbus_deg, 180.0, 15.0, 3.0, lens);
    CHECK(grid.size() > 24);  // every meridian, and parallels
    for (const auto& line : grid) {
      for (const Point& q : line) CHECK(off_ellipse(drawn->globe, q.x, q.y) < 1e-5);
    }
    // The cornea's over its cap, twice as sparse: each meridian from the apex to the limbus, on the
    // limbus's ring, where every other meridian of the globe's starts (turned 35°, some turn away
    // from the camera before the limbus).
    if (h > 20) continue;
    const auto cap = sphere_grid(drawn->cornea_center, drawn->turn, drawn->cornea_radius, 0.0, drawn->cornea_cap_deg, 30.0, 3.0, lens);
    REQUIRE(cap.size() >= 12);
    for (std::size_t k = 0; k < 12; ++k) {
      CHECK_THAT(off_ellipse(limbus_ring, cap[k].back().x, cap[k].back().y), WithinAbs(0, 1e-5));
      CHECK(std::hypot(cap[k].back().x - grid[2 * k].front().x, cap[k].back().y - grid[2 * k].front().y) < 1e-6);
    }
  }
  // No pupil: no gaze, so nothing to turn it by: not drawn.
  s = bench.sample({{{kNaN, kNaN}, {kNaN, kNaN}}});
  (void)bench.gaze(*s);
  CHECK_FALSE(s->read<out::EyeOrientation>(Eye::Left).good());
}

TEST_CASE("the eye model's grid: straight looking at the camera, turned by torsion, bent when the eye turns") {
  // The eye at the origin, a camera 50 mm in front of it facing it (its image's right the subject's
  // left, down down), alpha 0 so the pupil's axis is the line of sight.
  Eye3D eye;
  eye.camera.lens = {.known = true, .f = 800.0, .cx = 320.0, .cy = 240.0};
  eye.camera.frame_from_camera = {.rotation = quaternion_from_axes({.x = 0, .y = 1, .z = 0}, {.x = 0, .y = 0, .z = -1},
                                                                   {.x = -1, .y = 0, .z = 0}),
                                  .translation = {.x = 50, .y = 0, .z = 0}};
  // The grid every 90°: four meridians (the eye's left, up, right, down) and no parallel in front.
  auto arcs_of = [](const EyeInImage& d) {
    return sphere_grid(d.globe_center, d.turn, d.globe_radius, d.limbus_deg, 180.0, 90.0, 3.0, d.lens);
  };
  // How far an arc strays from the line through its ends (px), and its direction from its first
  // point to its last (deg).
  auto bend = [](const std::vector<Point>& arc) {
    const double dx = arc.back().x - arc.front().x, dy = arc.back().y - arc.front().y, len = std::hypot(dx, dy);
    double most = 0;
    for (const Point& q : arc) most = std::max(most, std::abs((q.x - arc.front().x) * dy - (q.y - arc.front().y) * dx) / len);
    return most;
  };
  auto direction = [](const std::vector<Point>& arc) {
    return std::atan2(arc.back().y - arc.front().y, arc.back().x - arc.front().x) / kRadPerDeg;
  };
  EyeInImage ahead, rolled, turned;
  REQUIRE(eye_in_image(eye, eye_orientation(fick_direction(0, 0), 0.0), ahead));
  REQUIRE(eye_in_image(eye, eye_orientation(fick_direction(0, 0), 20.0), rolled));
  REQUIRE(eye_in_image(eye, eye_orientation(fick_direction(25, 0), 0.0), turned));
  const auto a = arcs_of(ahead), r = arcs_of(rolled), t = arcs_of(turned);
  const EyeOutline o = eye_outline(eye.shape, eye.iris_mm);
  Ellipse limbus;  // where the globe's meridians start and the cornea's end
  REQUIRE(circle_in_image(eye.camera, {.x = o.limbus_depth_mm, .y = 0, .z = 0}, {.x = 1, .y = 0, .z = 0}, o.limbus_radius_mm, limbus));
  REQUIRE(a.size() == 4);
  REQUIRE(r.size() == 4);
  REQUIRE(t.size() == 4);
  // Looking at the camera: straight, from the iris out to the globe's edge, left to the image's right
  // and up to its top.
  for (const auto& arc : a) {
    CHECK(bend(arc) < 1e-9);
    CHECK_THAT(off_ellipse(limbus, arc.front().x, arc.front().y), WithinAbs(0, 1e-9));
    CHECK_THAT(off_ellipse(ahead.globe, arc.back().x, arc.back().y), WithinAbs(0, 1e-9));
    CHECK_THAT(eye_ray_distance(eye, arc.back().x, arc.back().y), WithinAbs(eye_outline(eye.shape, eye.iris_mm).globe_radius_mm, 1e-9));
  }
  CHECK_THAT(direction(a[0]), WithinAbs(0, 1e-9));
  CHECK_THAT(direction(a[1]), WithinAbs(-90, 1e-9));
  // Torsion turns them about the line of sight, as far.
  for (int k = 0; k < 4; ++k) {
    CHECK_THAT(std::abs(std::remainder(direction(r[static_cast<std::size_t>(k)]) - direction(a[static_cast<std::size_t>(k)]), 360.0)),
               WithinAbs(20, 1e-9));
  }
  // Turned 25° to the side: the vertical meridians bend round the globe; the horizontal ones stay in
  // the plane through the camera, straight.
  CHECK(bend(t[1]) > 3);
  CHECK(bend(t[3]) > 3);
  CHECK(bend(t[0]) < 1e-9);
  CHECK(bend(t[2]) < 1e-9);
  // Every 15°: the parallels in front of the outline are whole circles about the pupil's axis, which
  // faces the camera; the meridians run along their radii.
  const auto every15 = sphere_grid(ahead.globe_center, ahead.turn, ahead.globe_radius, ahead.limbus_deg, 180.0, 15.0, 3.0, ahead.lens);
  int circles = 0;
  for (const auto& line : every15) {
    const double r0 = std::hypot(line.front().x - 320, line.front().y - 240);
    double most = 0;
    for (const Point& q : line) most = std::max(most, std::abs(std::hypot(q.x - 320, q.y - 240) - r0));
    if (most < 1e-9) ++circles;
  }
  CHECK(circles == 3);                     // 15°, 30° and 45° beyond the limbus; the 4th is behind
  CHECK(every15.size() == 24 + 3);
  // The cornea over its cap, every 90°: four meridians from its apex, on the axis, to the limbus,
  // where its sphere meets the globe's, straight while the eye faces the camera.
  const auto cap = sphere_grid(ahead.cornea_center, ahead.turn, ahead.cornea_radius, 0.0, ahead.cornea_cap_deg, 90.0, 3.0, ahead.lens);
  REQUIRE(cap.size() == 4);
  for (const auto& arc : cap) {
    CHECK(bend(arc) < 1e-9);
    CHECK(std::hypot(arc.front().x - 320, arc.front().y - 240) < 1e-9);
    CHECK_THAT(off_ellipse(limbus, arc.back().x, arc.back().y), WithinAbs(0, 1e-9));
  }
  // The iris facing the camera: all of it seen, a circle about the lens's center.
  CHECK(std::hypot(ahead.iris.center.x - 320, ahead.iris.center.y - 240) < 1e-9);
  CHECK(std::abs(ahead.iris.major - ahead.iris.minor) < 1e-9);
  // The pupil's axis at the camera: the pupil and the apex one over the other, on the lens's center.
  CHECK(std::hypot(ahead.pupil.x - 320, ahead.pupil.y - 240) < 1e-9);
  CHECK(std::hypot(ahead.apex.x - 320, ahead.apex.y - 240) < 1e-9);
  CHECK(ahead.iris_arcs == 1);
  CHECK(ahead.iris_seen[0].from == 0.0);
  CHECK(ahead.iris_seen[0].to == 360.0);
  // Turned far from the camera, the globe hides the limbus's far side: the rest drawn all the same.
  EyeInImage far;
  REQUIRE(eye_in_image(eye, eye_orientation(fick_direction(60, 0), 0.0), far));
  CHECK((std::isnan(far.iris.major) || far.iris_arcs == 0 || far.iris_seen[0].to - far.iris_seen[0].from < 360));
  CHECK(sphere_grid(far.globe_center, far.turn, far.globe_radius, far.limbus_deg, 180.0, 15.0, 3.0, far.lens).size() > 0);
}

TEST_CASE("the eye model placed by hand through the commands, on synthetic eyes") {
  const fs::path data = fs::temp_directory_path() / ("openiris2-test-by-hand-" + std::to_string(std::random_device{}()));
  Tracker t;
  test::use_rig_of_source(t);  // the rig is the profile's: this test's source draws with its own
  t.commands().invoke("settings.set", {{"path", "recording.folder"}, {"value", data.string()}});
  t.commands().invoke("calibration.set", {{"steps", Json::array({"oi.gaze.eye_model"})}});
  // No glints: the synthetic eyes' glint isn't a cornea's reflection, so placing would start the globe
  // from where it isn't; without them it starts from typical values, as one target places them.
  t.commands().invoke("pipeline.set", {{"eye", {"oi.pupil_approx.blob", "oi.pupil.centroid"}}});
  const Json list = t.calibration_list();
  bool listed = false;
  for (const auto& p : list["calibrations"]) {
    if (p["name"] != "oi.gaze.eye_model") continue;
    for (const auto& proc : p["procedures"]) {  // the third procedure of the 3D eye model
      if (proc["id"] != "by_hand") continue;
      CHECK(proc["by_hand"] == true);
      CHECK(proc["targets"].empty());
      listed = true;
    }
  }
  REQUIRE(listed);
  CHECK_THROWS(t.commands().invoke("calibration.placing"));  // nothing held
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 100; }, 5.0));
  t.source()->subject()->look_at({0, 0}, kFarAway);
  std::this_thread::sleep_for(std::chrono::milliseconds(400));

  // Stopped: nothing changes.
  t.commands().invoke("calibration.start", {{"component", "oi.gaze.eye_model"}, {"procedure", "by_hand"}});
  t.commands().invoke("calibration.stop");
  CHECK(t.calibration_status()["active"] == false);
  CHECK_FALSE(t.models().get("oi/eye/model"));
  // Stopping hides the target: the subject looks at the center again for the frame placed on.
  t.source()->subject()->look_at({0, 0}, kFarAway);
  std::this_thread::sleep_for(std::chrono::milliseconds(400));

  const Json st = t.commands().invoke("calibration.start", {{"component", "oi.gaze.eye_model"}, {"procedure", "by_hand"}});
  CHECK(st["active"] == true);
  CHECK(st["by_hand"] == true);
  CHECK(st["phase"] == "placing");
  // Nothing happens per frame meanwhile: still placing a while later.
  std::this_thread::sleep_for(std::chrono::milliseconds(200));
  CHECK(t.calibration_status()["phase"] == "placing");
  const Json w = t.commands().invoke("calibration.placing");
  CHECK(w["frame"] == st["frame"]);
  REQUIRE(w["images"].size() == 2);
  for (const auto& im : w["images"]) {
    const auto pixels = base64_decode(im["pixels"].get<std::string>());
    CHECK(pixels.size() == im["width"].get<std::size_t>() * im["height"].get<std::size_t>());
  }
  REQUIRE(w["views"].size() == 2);
  const Json eyes = w["placing"]["eyes"];
  REQUIRE(eyes.contains("left"));
  REQUIRE(eyes.contains("right"));
  // A placement that doesn't fit is refused, and the frame kept.
  Json bad = {{"left", {{"center", {0, 0}}, {"mm_per_px", 0.07}}}};
  CHECK_THROWS(t.commands().invoke("calibration.place", {{"placed", bad}}));
  CHECK(t.calibration_status()["phase"] == "placing");
  // Where it started, the frame the zero.
  Json placed = {{"zero", true}};
  for (const char* eye : {"left", "right"}) placed[eye] = eyes[eye]["start"];
  t.commands().invoke("calibration.place", {{"placed", placed}});
  const Json done = t.calibration_status();
  INFO(done.dump());
  REQUIRE(done["active"] == false);
  REQUIRE(done["result"]["ok"] == true);
  const auto m = t.models().get("oi/eye/model");
  REQUIRE(m);
  CHECK(m->source == "by hand");
  // The run: what was placed, and the zero's images in it.
  const std::string run_id = done["result"]["run"].get<std::string>();
  const RunPtr kept = t.models().run(run_id);
  REQUIRE(kept);
  CHECK(kept->head["placed"]["zero"] == true);
  REQUIRE(kept->head["images"].size() == 2);
  for (const auto& im : kept->head["images"]) {
    CHECK(im["png"].get<std::string>().rfind("iVBORw0KGgo", 0) == 0);  // a PNG's signature, in base64
  }
  // Gaze as one target would give it: the synthetic eyes aren't quite the model.
  t.source()->subject()->look_at({6.0, -4.0}, kFarAway);
  std::this_thread::sleep_for(std::chrono::milliseconds(400));
  const auto s = t.latest_sample();
  REQUIRE(s);
  for (const Eye eye : kEyes) {
    const auto gaze = s->read<out::EyeAngles>(eye);
    REQUIRE(gaze.good());
    CHECK_THAT(gaze->h, WithinAbs(6.0, 0.5));
    CHECK_THAT(gaze->v, WithinAbs(-4.0, 0.5));
  }
  CHECK(t.models().get("oi/eye/model")->values["left"]["basis"] == "by_hand");
  // Fitted again from the run: the same model.
  const Json refit = t.commands().invoke("calibration.refit", {{"run", run_id}});
  INFO(refit.dump());
  REQUIRE(refit["ok"] == true);
  ModelEye again, was;
  REQUIRE(model_eye(refit["models"][0]["values"]["left"], again));
  REQUIRE(model_eye(m->values["left"], was));
  CHECK_THAT(again.geometry.center_x, WithinAbs(was.geometry.center_x, 1e-9));
  CHECK_THROWS(t.commands().invoke("calibration.place", {{"placed", placed}}));  // nothing held now
  t.commands().invoke("tracking.stop");
  std::error_code ec;
  fs::remove_all(data, ec);
}

// ---- A grid on the rendered eyes, against the truth ----

namespace {

/// Each eye's gaze at a target, against the truth: the worst error, deg.
double gaze_error(Tracker& t, RenderedEyeSource& source, const Target& at) {
  source.subject()->look_at(at, 600.0);
  // A frame taken once the eyes were on it 0.3 s: they turn 0.15 s after it appears, in the frames'
  // time, from the source's newest frame (at most 0.1 s past the latest sample's).
  REQUIRE(oi::test::wait_frame_time(t, 0.1 + kSimulatedReactionS + 0.3));
  const auto s = t.latest_sample();
  double worst = 0;
  for (const Eye eye : kEyes) {
    const int view = s->layout().view_of(eye);
    REQUIRE(view >= 0);
    const ViewInfo& vi = s->info.views[static_cast<std::size_t>(view)];
    const auto truth = source.truth(vi.camera, eye, vi.frame_number);
    REQUIRE(truth);
    const auto gaze = s->read<out::EyeAngles>(eye);
    if (!gaze.good()) continue;  // a blink
    worst = std::max({worst, std::abs(gaze->h - truth->h), std::abs(gaze->v - truth->v)});
  }
  return worst;
}

}  // namespace

TEST_CASE("the second stage on rendered eyes: against the truth between the targets and beyond them, with the model's own beside it, reported (D547)",
          "[rendered]") {
  Tracker t;
  REQUIRE(t.load_profile("Realistic synthetic eyes, one camera per eye").empty());
  auto set = [&](const std::string& path, const Json& value) {
    t.commands().invoke("settings.set", {{"path", path}, {"value", value}});
  };
  set("calibration.gaze.eye_model.settle", 0.4);
  set("calibration.gaze.eye_model.collect", 0.3);
  set("rig.screen.distance", 600.0);
  set("source.cameras.rendered.frame_rate", 30.0);
  auto* source = dynamic_cast<RenderedEyeSource*>(t.source());
  REQUIRE(source);
  t.commands().invoke("tracking.start", {{"pacing", "as_fast_as_possible"}});
  REQUIRE(wait_for([&] { return t.stats().live_processed > 30; }, 60.0));
  // How far each gaze is from the truth where the eyes look: the stage's (oi/eye/angles) and the model's own (oi/eye/model_angles),
  // worst over both eyes, at a probe.
  struct Errors {
    double stage = 0, model = 0, added = 0;
  };
  auto probe = [&](const Target& at) {
    source->subject()->look_at(at, 600.0);
    REQUIRE(oi::test::wait_frame_time(t, 0.1 + kSimulatedReactionS + 0.3));
    const auto s = t.latest_sample();
    Errors worst;
    for (const Eye eye : kEyes) {
      const int view = s->layout().view_of(eye);
      REQUIRE(view >= 0);
      const ViewInfo& vi = s->info.views[static_cast<std::size_t>(view)];
      const auto truth = source->truth(vi.camera, eye, vi.frame_number);
      REQUIRE(truth);
      const auto gaze = s->read<out::EyeAngles>(eye);
      const auto own = s->read<out::EyeModelAngles>(eye);
      if (!gaze.good() || !own.good()) continue;  // a blink
      worst.stage = std::max(worst.stage, fick_angle_between(gaze->h, gaze->v, truth->h, truth->v));
      worst.model = std::max(worst.model, fick_angle_between(own->h, own->v, truth->h, truth->v));
      worst.added = std::max(worst.added, std::hypot(gaze->h - own->h, gaze->v - own->v));
    }
    return worst;
  };
  const std::vector<Target> between = {{6, -4}, {-8, 5}, {3, 7}, {-5, -6}, {9, 2}};
  const std::vector<Target> beyond = {{15, 8}, {-17, -5}, {20, 0}, {0, -16}};
  for (const char* order : {"linear", "quadratic"}) {
    set("calibration.gaze.eye_model.second_stage", order);
    t.commands().invoke("calibration.start", {{"component", "oi.gaze.eye_model"}, {"procedure", "grid"}});
    REQUIRE(wait_for([&] { return t.calibration_status()["active"] == false; }, 120.0));
    const Json result = t.calibration_status()["result"];
    INFO(result.dump());
    REQUIRE(result["ok"] == true);
    const auto model = t.models().get("oi/eye/model");
    REQUIRE(model);
    double most = 0;
    for (const char* eye : {"left", "right"}) {
      const Json& stage = model->values[eye]["second_stage"];
      INFO(order << " " << eye << ": " << stage.dump());
      REQUIRE(stage.contains("rms_deg"));  // fitted and scored
      most = std::max(most, stage["max_correction_deg"].get<double>());
      WARN(order << ", " << eye << (stage["applied"] == true ? " (kept)" : " (not kept)") << ": the model's " << stage["rms_deg"]["model"].get<double>() << "° at the targets, the stage's "
                 << stage["rms_deg"]["fitted"].get<double>() << "° where fitted and " << stage["rms_deg"]["held_out"].get<double>()
                 << "° on targets left out; adds up to " << stage["max_correction_deg"].get<double>() << "° (penalty " << stage["lambda"].get<double>() << ")");
    }
    Errors inside, outside;
    for (const Target& at : between) {
      const Errors e = probe(at);
      inside = {std::max(inside.stage, e.stage), std::max(inside.model, e.model), std::max(inside.added, e.added)};
    }
    for (const Target& at : beyond) {
      const Errors e = probe(at);
      outside = {std::max(outside.stage, e.stage), std::max(outside.model, e.model), std::max(outside.added, e.added)};
    }
    WARN(order << ": between the targets the stage's gaze is within " << inside.stage << "° of the truth, the model's own " << inside.model
                 << "°; beyond them " << outside.stage << "° and " << outside.model << "°; it added at most " << inside.added << "° and "
                 << outside.added << "°");
    // Never more than the most it adds inside the range, however far out: held at the edge. That is all this measurement guarantees. What the model
    // leaves on these eyes (0.1°: the pupil's noise and the refraction) is not a smooth map of the gaze that nine targets can tell, and the frames differ
    // from run to run: the penalty alone fitted noise in about half the runs; with the keep rule (a tenth better on the targets left out) 2 of 56
    // eye-fits were kept, one of them making the gaze between the targets worse (D547). So no claim here that the stage does no harm: the numbers are
    // reported, not asserted.
    CHECK(inside.added <= most + 1e-6);
    CHECK(outside.added <= most + 1e-6);
  }
  t.commands().invoke("tracking.stop");
}

TEST_CASE("a grid on rendered eyes, the iris not read: the typical eye's size, the truth's gaze; a saved run fitted "
          "again gives the same model",
          "[rendered]") {
  const fs::path data = fs::temp_directory_path() / ("openiris2-test-grid-truth-" + std::to_string(std::random_device{}()));
  Tracker t;
  REQUIRE(t.load_profile("Realistic synthetic eyes, one camera per eye").empty());
  auto set = [&](const std::string& path, const Json& value) {
    t.commands().invoke("settings.set", {{"path", path}, {"value", value}});
  };
  set("recording.folder", data.string());
  set("calibration.gaze.eye_model.settle", 0.4);
  set("calibration.gaze.eye_model.collect", 0.3);
  set("rig.screen.distance", 600.0);
  set("source.cameras.rendered.frame_rate", 30.0);  // half the profile's: half the rendering, 9 frames a target
  auto* source = dynamic_cast<RenderedEyeSource*>(t.source());
  REQUIRE(source);
  t.commands().invoke("tracking.start", {{"pacing", "as_fast_as_possible"}});  // in the frames' own time
  REQUIRE(wait_for([&] { return t.stats().live_processed > 30; }, 60.0));
  t.commands().invoke("calibration.start", {{"component", "oi.gaze.eye_model"}, {"procedure", "grid"}});
  REQUIRE(wait_for([&] { return t.calibration_status()["active"] == false; }, 120.0));
  const Json result = t.calibration_status()["result"];
  INFO(result.dump());
  REQUIRE(result["ok"] == true);
  CHECK(result["message"].get<std::string>().find("iris") == std::string::npos);  // not read (the PI, 2026-11-23)
  const std::string run = result["run"].get<std::string>();
  auto pupil_distance = [](const Json& eye_model, int e) { return eye_model["values"][eye_key(e)]["pupil_distance_mm"].get<double>(); };

  // The camera's calibration exact (the rendered eyes'), the eye where the rig puts it: the typical
  // eye's size, the truth's (Le Grand's entrance pupil, 10.4 mm), its typical iris, the truth's gaze.
  const Json first = t.models().get("oi/eye/model")->to_json();
  std::array<double, kEyeCount> pd{};
  for (int e = 0; e < kEyeCount; ++e) {
    INFO("eye " << e);
    pd[static_cast<std::size_t>(e)] = pupil_distance(first, e);
    CHECK_THAT(pd[static_cast<std::size_t>(e)], WithinAbs(10.4, 0.3));
    CHECK_THAT(first["values"][eye_key(e)]["iris_mm"].get<double>(), WithinAbs(kTypicalIrisMm, 1e-9));
  }
  double worst = 0;
  for (const Target at : {Target{6, -4}, Target{-8, 5}}) worst = std::max(worst, gaze_error(t, *source, at));
  CHECK(worst < 0.3);

  // The run fitted again: the same model.
  const Json refit = t.commands().invoke("calibration.refit", {{"run", run}});
  REQUIRE(refit["ok"] == true);
  for (const auto& m : refit["models"]) {
    if (m["id"] != "oi/eye/model") continue;
    for (int e = 0; e < kEyeCount; ++e) CHECK_THAT(pupil_distance(m, e), WithinAbs(pd[static_cast<std::size_t>(e)], 1e-6));
  }
  WARN("on rendered eyes, the grid's pupil distance " << pd[0] << ", " << pd[1] << " mm (truth 10.4); gaze within " << worst
       << "° of the truth");
  t.commands().invoke("tracking.stop");
  std::error_code ec;
  fs::remove_all(data, ec);
}

namespace {

/// The eye model on synthetic eyes, for the eyes that see the targets (PLUGINS-SPEC 20.4).
struct EyesBench {
  fs::path data = fs::temp_directory_path() / ("openiris2-test-eyes-" + std::to_string(std::random_device{}()));
  Tracker t;

  EyesBench() {
    test::use_rig_of_source(t);
    test::hold_head_still(t.settings());  // the synthetic subject's head does not move between targets
    set("recording.folder", data.string());
    t.commands().invoke("calibration.set", {{"steps", Json::array({"oi.gaze.eye_model"})}});
    set("calibration.gaze.eye_model.settle", 0.3);
    set("calibration.gaze.eye_model.collect", 0.25);
    t.commands().invoke("tracking.start");
    REQUIRE(wait_for([&] { return t.stats().live_processed > 100; }, 5.0));
  }
  ~EyesBench() {
    t.commands().invoke("tracking.stop");
    std::error_code ec;
    fs::remove_all(data, ec);
  }
  void set(const std::string& path, const Json& value) {
    t.commands().invoke("settings.set", {{"path", path}, {"value", value}});
  }

  /// A run with calibration.target_eyes `eyes`: its result, and what the store kept of it.
  std::pair<Json, Json> run(const std::string& eyes, const std::string& procedure, int targets) {
    set("calibration.target_eyes", eyes);
    const Json started =
        t.commands().invoke("calibration.start", {{"component", "oi.gaze.eye_model"}, {"procedure", procedure}});
    CHECK(started["eyes"] == eyes);
    CHECK(started["targets"] == targets);
    REQUIRE(wait_for([&] { return t.calibration_status()["active"] == false; }, 30.0));
    const Json result = t.calibration_status()["result"];
    INFO(result.dump());
    REQUIRE(result["ok"] == true);
    const RunPtr run = t.models().run(result["run"].get<std::string>());
    REQUIRE(run);
    CHECK(run->head["eyes"] == eyes);
    return {result, run->head};
  }

  /// Both eyes' gaze while the subject looks at (h, v).
  void look(double h, double v, double tolerance) {
    t.source()->subject()->look_at({h, v}, kFarAway);
    std::this_thread::sleep_for(std::chrono::milliseconds(400));
    const auto s = t.latest_sample();
    REQUIRE(s);
    for (int e = 0; e < kEyeCount; ++e) {
      INFO("eye " << e);
      const auto gaze = s->read<out::EyeAngles>(kEyes[static_cast<std::size_t>(e)]);
      REQUIRE(gaze.good());
      CHECK_THAT(gaze->h, WithinAbs(h, tolerance));
      CHECK_THAT(gaze->v, WithinAbs(v, tolerance));
    }
  }
};

}  // namespace

TEST_CASE("one eye only (PLUGINS-SPEC 20.4): its model fitted from its targets, the other eye's kept", "[slow]") {
  EyesBench b;
  const auto [both, both_file] = b.run("binocular", "grid", 10);  // the 9, and the center again last
  CHECK(both_file["target_eyes"] == Json(std::vector<std::string>(10, "both")));
  const auto eye = b.t.models().get("oi/eye/model");
  const auto head = b.t.models().get("oi/head/model");
  REQUIRE((eye && head));

  // The left eye only: fitted again; the right eye's models as they were, in the same head.
  const auto [left, left_file] = b.run("left", "grid", 10);
  CHECK(left_file["target_eyes"] == Json(std::vector<std::string>(10, "left")));
  CHECK(left["message"].get<std::string>().find("right") == std::string::npos);
  const auto eye_l = b.t.models().get("oi/eye/model");
  const auto head_l = b.t.models().get("oi/head/model");
  REQUIRE((eye_l && head_l));
  CHECK(eye_l->fitted_at > eye->fitted_at);
  CHECK(eye_l->values.contains("left"));
  CHECK(eye_l->values["right"] == eye->values["right"]);
  CHECK(head_l->values["right"] == head->values["right"]);
  CHECK(head_l->values["head"] == head->values["head"]);
  b.look(6, -4, 0.3);

  // The right eye only, one target: it's placed again, with its drift; the left's as it was. The head moves now, as the rig allows.
  test::release_head(b.t.settings());
  const auto [right, right_file] = b.run("right", "one_point", 1);
  CHECK(right_file["target_eyes"] == Json::array({"right"}));
  const auto eye_r = b.t.models().get("oi/eye/model");
  REQUIRE(eye_r);
  CHECK(eye_r->values["left"] == eye_l->values["left"]);
  REQUIRE(eye_r->values["drift"].size() == 1);
  CHECK(eye_r->values["drift"][0]["group"] == "right");
  CHECK(b.t.models().get("oi/head/model")->values["left"] == head_l->values["left"]);
  b.look(-8, 7, 0.3);
}

TEST_CASE(
    "monocular, both eyes (PLUGINS-SPEC 20.4): each target to the left eye then the right, each eye fitted from its "
    "own", "[slow]") {
  EyesBench b;
  const auto [result, file] = b.run("monocular", "grid", 20);
  // Each place twice in a row: to the left eye, then to the right; the center again last.
  REQUIRE(file["targets"].size() == 20);
  REQUIRE(file["target_eyes"].size() == 20);
  for (std::size_t k = 0; k < 20; k += 2) {
    INFO("target " << k);
    CHECK(file["targets"][k] == file["targets"][k + 1]);
    CHECK(file["target_eyes"][k] == "left");
    CHECK(file["target_eyes"][k + 1] == "right");
  }
  CHECK(file["targets"][18] == file["targets"][0]);
  // Both eyes fitted, each on its own 10 targets (all 20, if the other eye's counted).
  const auto eye = b.t.models().get("oi/eye/model");
  REQUIRE(eye);
  CHECK(eye->quality["targets"]["left"] == 10);
  CHECK(eye->quality["targets"]["right"] == 10);
  b.look(6, -4, 0.3);
}

// ---- The error estimate (PLUGINS-SPEC 8.8.6, D568): the calibration refitted without a target or a pass and scored on it ----

namespace {

/// Eyes seen through something the model has no term for (a smooth displacement of the pupil across the field, px), the pupil's
/// center jittering from frame to frame (px): a calibration that leaves a systematic error, with noise to repeat. Every look at a
/// target is `frames` frames; a run is a grid shown `repeats` times in the same order, the center again last once.
struct Wobbly {
  Bench bench;
  Subject subject = Subject::typical(bench);
  double misfit_px = 1.0;
  double jitter_px = 0.1;
  int shifted_pass = -1;     // a pass in which both pupils sit this much to the right (the head moved, a goggle slipped), px
  double shift_px = 0.0;

  std::shared_ptr<SampleBlock> frame(const std::array<Target, 2>& lines, std::mt19937& rng, double shift) const {
    std::normal_distribution<double> noise(0.0, jitter_px);
    std::array<std::array<double, 2>, 2> p{};
    for (std::size_t e = 0; e < 2; ++e) {
      REQUIRE(eye_project(subject.eyes[e], fick_direction(lines[e].h, lines[e].v), 0.0, p[e][0], p[e][1]));
      p[e][0] += misfit_px * lines[e].h * lines[e].v / 100.0 + (jitter_px > 0 ? noise(rng) : 0.0) + shift;
      p[e][1] += misfit_px * (lines[e].h * lines[e].h - lines[e].v * lines[e].v) / 100.0 + (jitter_px > 0 ? noise(rng) : 0.0);
    }
    return bench.sample(p);
  }

  /// What a run collects: `grid` shown `repeats` times, then (with more than one target) its first target again; each look's frames
  /// tagged with the target as shown (its index among those shown), its pass and each eye's direction to it.
  std::vector<TaggedSample> run(const std::vector<Target>& grid, int repeats, unsigned seed, int frames = 5) const {
    std::mt19937 rng(seed);
    std::vector<std::pair<Target, int>> shown;
    for (int pass = 0; pass < repeats; ++pass) {
      for (const Target& t : grid) shown.push_back({t, pass});
    }
    if (grid.size() > 1) shown.push_back({grid.front(), repeats - 1});
    std::vector<TaggedSample> out;
    const double distance = target_distance(*bench.settings.snapshot());
    for (std::size_t k = 0; k < shown.size(); ++k) {
      const std::array<Target, 2> lines = {eye_target(shown[k].first, subject.eyes[0].rest_center, distance),
                                           eye_target(shown[k].first, subject.eyes[1].rest_center, distance)};
      for (int i = 0; i < frames; ++i) {
        out.push_back({static_cast<int>(k), shown[k].first, frame(lines, rng, shown[k].second == shifted_pass ? shift_px : 0.0)});
        out.back().eyes = lines;
        out.back().pass = shown[k].second;
      }
    }
    return out;
  }
};

/// The error of a fit's gaze on `samples`, as the estimate scores a place: each eye's median gaze of the frames at a target against its
/// direction to it; the RMS over the places, each once, the larger eye's. `passes`: only the frames of these passes (none: all).
double scored(Bench& fitted, const std::vector<TaggedSample>& samples, const std::vector<int>& passes = {}) {
  using Key = std::pair<long long, long long>;
  std::map<Key, std::array<std::vector<double>, 4>> by_place;  // per place: the left eye's h and v, the right eye's
  std::map<Key, std::array<Target, 2>> aimed;
  for (const TaggedSample& t : samples) {
    if (!passes.empty() && std::find(passes.begin(), passes.end(), t.pass) == passes.end()) continue;
    auto b = SampleBlock::copy_of(*t.sample);
    fitted.plugin->apply(*b, Models(&fitted.models), *fitted.settings.snapshot());
    const Key key{std::llround(t.at.h * 1e5), std::llround(t.at.v * 1e5)};
    aimed[key] = t.eyes;
    for (std::size_t e = 0; e < 2; ++e) {
      const auto g = b->read<out::EyeAngles>(kEyes[e]);
      REQUIRE(g.good());
      by_place[key][2 * e].push_back(g->h);
      by_place[key][2 * e + 1].push_back(g->v);
    }
  }
  double worst = 0;
  for (std::size_t e = 0; e < 2; ++e) {
    double sum = 0;
    for (auto& [key, g] : by_place) {
      const double err = fick_angle_between(aimed[key][e].h, aimed[key][e].v, median(g[2 * e]), median(g[2 * e + 1]));
      sum += err * err;
    }
    worst = std::max(worst, std::sqrt(sum / static_cast<double>(by_place.size())));
  }
  return worst;
}

ErrorEstimate estimated(const Wobbly& w, const std::string& procedure, const std::vector<TaggedSample>& samples) {
  ModelStore before;  // none in effect when the run started
  return estimate_error(*w.bench.plugin, procedure, samples, before, *w.bench.settings.snapshot());
}

}  // namespace

TEST_CASE("the error estimate with one pass: each target left out in turn, the center's two looks together, and the corners said to be extrapolated") {
  const Wobbly w;
  const auto grid = calibration_targets(9, 12, 1.0);
  const auto samples = w.run(grid, 1, 11);
  REQUIRE(samples.size() == 10 * 5);  // the 9, and the center again last
  const ErrorEstimate est = estimated(w, "grid", samples);
  INFO(est.summary());
  REQUIRE(est.estimated);
  CHECK(est.method == "leave_one_target_out");
  CHECK(est.passes == 1);
  CHECK(est.folds == 9);  // the center, shown twice, is one target: both looks leave together
  REQUIRE(est.places.size() == 9);
  int beyond = 0;
  for (const auto& p : est.places) {
    const bool corner = std::abs(p.at.h) > 1 && std::abs(p.at.v) > 1;
    INFO("place " << p.at.h << ", " << p.at.v);
    CHECK(p.extrapolated == corner);  // a general rule: outside the others' places; the edges' middles are between their corners
    beyond += p.extrapolated ? 1 : 0;
    for (int k : {ErrorEstimate::kLeft, ErrorEstimate::kRight}) CHECK(std::isfinite(p.error_deg[static_cast<std::size_t>(k)]));
    CHECK_FALSE(std::isfinite(p.error_deg[ErrorEstimate::kBoth]));  // a per-eye calibration: no joint fit to score
  }
  CHECK(beyond == 4);
  CHECK(est.total[ErrorEstimate::kLeft].targets == 9);
  CHECK(est.total[ErrorEstimate::kRight].targets == 9);
  CHECK(est.total[ErrorEstimate::kBoth].targets == 0);
  CHECK(est.total[ErrorEstimate::kLeft].max_deg >= est.total[ErrorEstimate::kLeft].rms_deg);
  CHECK(est.per_pass.empty());
  CHECK(est.label().find("4 targets are outside the others' places") != std::string::npos);
  const Json j = est.to_json();
  CHECK(j["estimated"] == true);
  CHECK(j["method"] == "leave_one_target_out");
  CHECK(j["per_target"].size() == 9);
  CHECK(j["error_deg"].contains("left"));
  CHECK_FALSE(j["error_deg"].contains("both"));
  CHECK(j["summary"].get<std::string>().find("estimated error") == 0);
  // It reads high, as said: a fit of eight targets, where the fit's own error is of the nine. Measured on these eyes: 0.80° against 0.59°.
  Wobbly all;
  REQUIRE(all.bench.fit("grid", samples).ok);
  const double own = scored(all.bench, samples);
  CHECK(own > 0.3);
  CHECK(est.headline_deg() > own);
  CHECK(est.headline_deg() < 2.0 * own);
}

TEST_CASE("the error estimate with several passes: each pass left out in turn, a new look at the places calibrated, and the split-half at two") {
  const Wobbly w;
  const auto grid = calibration_targets(9, 12, 1.0);
  SECTION("three passes: fitted on two, scored on the third, in turn") {
    const auto samples = w.run(grid, 3, 5);
    REQUIRE(samples.size() == 28 * 5);  // 3 passes of 9, and the center again last once
    const ErrorEstimate est = estimated(w, "grid", samples);
    INFO(est.summary());
    REQUIRE(est.estimated);
    CHECK(est.method == "leave_one_pass_out");
    CHECK(est.passes == 3);
    CHECK(est.folds == 3);
    CHECK(est.places.size() == 9);
    for (const auto& p : est.places) CHECK_FALSE(p.extrapolated);  // every place was in the fit
    REQUIRE(est.per_pass.size() == 3);
    CHECK(est.label().find("3 passes") != std::string::npos);
    CHECK(est.to_json()["per_pass"].size() == 3);
    CHECK(est.to_json()["folds"] == 3);
  }
  SECTION("two passes are the split-half: fitted on one, scored on the other, each way round") {
    const auto samples = w.run(grid, 2, 9);
    const ErrorEstimate est = estimated(w, "grid", samples);
    REQUIRE(est.estimated);
    REQUIRE(est.per_pass.size() == 2);
    // Done by hand: a calibration of its own on one pass's frames, scored on the other's.
    for (int left_out = 0; left_out < 2; ++left_out) {
      std::vector<TaggedSample> train;
      for (const TaggedSample& t : samples) {
        if (t.pass != left_out) train.push_back(t);
      }
      Wobbly fresh;
      REQUIRE(fresh.bench.fit("grid", train).ok);
      const double by_hand = scored(fresh.bench, samples, {left_out});
      INFO("pass " << left_out << " left out");
      const auto& row = est.per_pass[static_cast<std::size_t>(left_out)];
      CHECK(std::max(row.rms_deg[ErrorEstimate::kLeft], row.rms_deg[ErrorEstimate::kRight]) == Catch::Approx(by_hand).margin(1e-9));
    }
  }
  SECTION("a pass in which something moved is the pass with the largest error") {
    Wobbly moved;
    moved.shifted_pass = 1;
    moved.shift_px = 3.0;
    const ErrorEstimate est = estimated(moved, "grid", moved.run(grid, 3, 21));
    REQUIRE(est.estimated);
    REQUIRE(est.per_pass.size() == 3);
    auto worst = [](const ErrorEstimate::Pass& p) { return std::max(p.rms_deg[ErrorEstimate::kLeft], p.rms_deg[ErrorEstimate::kRight]); };
    INFO(est.summary());
    CHECK(worst(est.per_pass[1]) > 1.5 * worst(est.per_pass[0]));
    CHECK(worst(est.per_pass[1]) > 1.5 * worst(est.per_pass[2]));
    CHECK(est.headline_deg() > 1.5 * estimated(w, "grid", w.run(grid, 3, 21)).headline_deg());  // and the estimate says the calibration is not to be trusted
  }
}

TEST_CASE("the error estimate tracks the error of a calibration on frames it was not fitted on") {
  // The truth: a calibration fitted on two passes, scored on a third that was never in any fit; the estimate from three passes
  // leaves each out in turn. Averaged over runs (the noise differs from look to look), they agree.
  const auto grid = calibration_targets(9, 12, 1.0);
  double estimate = 0, truth = 0;
  const int runs = 12;
  for (int r = 0; r < runs; ++r) {
    const Wobbly w;
    const ErrorEstimate est = estimated(w, "grid", w.run(grid, 3, 100 + static_cast<unsigned>(r)));
    REQUIRE(est.estimated);
    estimate += est.headline_deg() / runs;
    // A calibration of two other passes, and a fresh pass (new noise) scored on it.
    Wobbly fitted;
    REQUIRE(fitted.bench.fit("grid", w.run(grid, 2, 300 + static_cast<unsigned>(r))).ok);
    truth += scored(fitted.bench, w.run(grid, 1, 500 + static_cast<unsigned>(r))) / runs;
  }
  INFO("the estimate " << estimate << "°, the error on fresh frames " << truth << "°");
  CHECK(truth > 0.05);  // an error there is to estimate
  CHECK(estimate == Catch::Approx(truth).epsilon(0.1));  // measured on these eyes: 0.582° against 0.584°
}

TEST_CASE("a run that cannot be estimated says why, in the estimate's place") {
  const Wobbly w;
  SECTION("one target") {
    const ErrorEstimate est = estimated(w, "one_point", w.run({Target{0, 0}}, 1, 3));
    CHECK_FALSE(est.estimated);
    CHECK(est.why == "one target");
    CHECK(est.to_json() == Json({{"estimated", false}, {"why", "one target"}}));
    CHECK(est.summary() == "not estimated: one target");
  }
  SECTION("a procedure placed by hand has no targets") {
    const ErrorEstimate est = estimated(w, "by_hand", w.run(calibration_targets(9, 12, 1.0), 1, 3));
    CHECK_FALSE(est.estimated);
    CHECK(est.why == "placed by hand: no targets");
  }
  SECTION("a fit that cannot be made without a target: the eye model needs five looks, and a row has three places and a fourth look") {
    const ErrorEstimate est = estimated(w, "grid", w.run(calibration_targets(3, 12, 1.0), 1, 3));
    INFO(est.why);
    CHECK_FALSE(est.estimated);
    CHECK(est.why.find("a fit without a target said") == 0);
    CHECK(est.why.find("too few targets") != std::string::npos);  // the fit's own reason, not ours
    CHECK(est.to_json()["why"] == est.why);
  }
  SECTION("some of the fits cannot be made: those targets are not scored, and it says so") {
    // A cross: five places and the center again, six looks. Without a tip five looks are left; without the center, only the four tips.
    const ErrorEstimate est = estimated(w, "grid", w.run(calibration_targets(5, 12, 1.0), 1, 3));
    INFO(est.summary());
    REQUIRE(est.estimated);
    CHECK(est.folds == 5);
    CHECK(est.total[ErrorEstimate::kLeft].targets == 4);
    CHECK(est.note.find("1 of 5 fits could not be made") == 0);
    CHECK(est.to_json()["note"] == est.note);
    for (const auto& p : est.places) CHECK(std::isfinite(p.error_deg[ErrorEstimate::kLeft]) == (std::abs(p.at.h) > 1 || std::abs(p.at.v) > 1));
  }
  SECTION("with passes, a cross can be estimated: each pass keeps all five places") {
    const ErrorEstimate est = estimated(w, "grid", w.run(calibration_targets(5, 12, 1.0), 2, 3));
    CHECK(est.estimated);
    CHECK(est.method == "leave_one_pass_out");
  }
}

TEST_CASE("one pass of the grid: the estimate leaves each target out, is in the result and the model, and one target keeps the grid's", "[slow]") {
  EyesBench b;
  const auto [result, file] = b.run("binocular", "grid", 10);  // the 9, and the center again last
  CHECK(file["target_pass"] == Json(std::vector<int>(10, 0)));
  const Json& estimate = result["estimate"];
  INFO(estimate.dump());
  REQUIRE(estimate["estimated"] == true);
  CHECK(estimate["method"] == "leave_one_target_out");
  CHECK(estimate["folds"] == 9);
  CHECK(estimate["per_target"].size() == 9);
  CHECK(estimate["error_deg"]["left"].get<double>() < 1.0);  // synthetic eyes the model fits
  // In the model in effect (and so the record), where the interfaces read it from, beside the fit's own error.
  const auto eye = b.t.models().get("oi/eye/model");
  REQUIRE(eye);
  CHECK(eye->quality["estimate"] == estimate);
  CHECK(eye->quality.contains("error_deg"));
  // Drift correction has no targets to leave out: its result says so, and the model keeps the grid's estimate.
  const auto [correction, correction_file] = b.run("binocular", "one_point", 1);
  CHECK(correction["estimate"] == Json({{"estimated", false}, {"why", "one target"}}));
  CHECK(b.t.models().get("oi/eye/model")->quality["estimate"] == estimate);
}

TEST_CASE("repeats: the grid shown again in the same order, each pass whole; the estimate leaves each pass out, and a refit gives it back", "[slow]") {
  EyesBench b;
  b.set("calibration.gaze.eye_model.repeats", 2);
  const auto [result, file] = b.run("binocular", "grid", 19);  // 2 passes of 9, and the center again last, once
  const Json targets = file["targets"];
  REQUIRE(targets.size() == 19);
  for (std::size_t k = 0; k < 9; ++k) CHECK(targets[k] == targets[k + 9]);  // the same order
  CHECK(targets[18] == targets[0]);                                          // the center again last
  std::vector<int> passes(9, 0);
  passes.insert(passes.end(), 10, 1);
  CHECK(file["target_pass"] == Json(passes));
  const Json& estimate = result["estimate"];
  INFO(estimate.dump());
  REQUIRE(estimate["estimated"] == true);
  CHECK(estimate["method"] == "leave_one_pass_out");
  CHECK(estimate["passes"] == 2);
  CHECK(estimate["folds"] == 2);
  CHECK(estimate["per_pass"].size() == 2);
  CHECK(estimate["per_target"].size() == 9);
  CHECK(b.t.models().get("oi/eye/model")->quality["estimate"] == estimate);
  b.look(6, -4, 0.3);  // a calibration on two passes gives gaze as a calibration does
  // Fitting the run again from its frames (calibration.refit) estimates it the same way: the passes are in the record.
  const Json refit = b.t.commands().invoke("calibration.refit", {{"run", result["run"]}});
  REQUIRE(refit["ok"] == true);
  CHECK(refit["estimate"]["method"] == "leave_one_pass_out");
  CHECK(refit["estimate"]["passes"] == 2);
  CHECK(refit["estimate"]["folds"] == 2);
}
