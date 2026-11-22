// The eye model (PLUGINS-SPEC 8.5): its geometry, its fits on eyes made by the same geometry, and
// end to end on synthetic eyes that look at the targets they're shown.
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
#include <thread>
#include <tuple>

#include "openiris/calibration.hpp"
#include "openiris/calibration_file.hpp"
#include "openiris/clock.hpp"
#include "openiris/eye_model.hpp"
#include "openiris/globe.hpp"
#include "openiris/head_angles.hpp"
#include "openiris/rig.hpp"
#include "openiris/sample_codec.hpp"
#include "openiris/pipeline.hpp"
#include "openiris/component_catalog.hpp"
#include "openiris/rendered_eye.hpp"
#include "openiris/tracker.hpp"
#include "rendered_support.hpp"

using namespace oi;
using Catch::Matchers::WithinAbs;
namespace fs = std::filesystem;

namespace {

bool wait_for(const std::function<bool()>& done, double seconds) {
  const char* s = std::getenv("OI_TEST_TIME_SCALE");
  const double end = now() + seconds * (s ? std::max(1.0, std::atof(s)) : 1.0);
  while (now() < end) {
    if (done()) return true;
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  return done();
}

/// The eye model on its own: a pupil (and glints) before it, two eyes.
struct Bench {
  Settings settings;
  CalibrationPtr plugin;
  Out<out::PupilCenter> center;
  Out<out::Glints> glints;
  Out<out::IrisSize> iris;
  double iris_px = 0;  // the iris's width in the samples; 0: not measured
  std::shared_ptr<const SampleLayout> layout;
  ModelStore models;

  Bench() {
    register_builtin_calibrations();
    declare_subject(settings);  // the subject's iris width, the core's (PLUGINS-SPEC 8.13)
    plugin = CalibrationRegistry::instance().create("gaze.eye_model");
    REQUIRE(plugin);
    Declarations stage(settings, "test.", "test.pupil", 0);
    center = stage.provide<out::PupilCenter>();
    glints = stage.provide<out::Glints>();
    iris = stage.provide<out::IrisSize>();
    (void)stage.provide<out::ModelCamera>(); // and the cameras' model, as the source gives it (PLUGINS-SPEC 8.14)
    Declarations eye(settings, "calibration.gaze.eye_model.", "gaze.eye_model", 1);
    plugin->declare(eye);
    layout = SampleLayout::build({stage.take(), eye.take()}, {Eye::Left, Eye::Right});
    // The cameras' model, as the core keeps it (PLUGINS-SPEC 8.14): made again when the rig changes.
    settings.on_change([this](const SettingsChange&) { models.give(camera_model(*settings.snapshot(), "typed in")); });
    // A camera on each eye (0 left, 1 right): the rig's defaults, at 0.07 mm per pixel, its sensor
    // 320 × 240.
    for (int c = 0; c < kEyeCount; ++c) {
      declare_camera_rig(settings, c);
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
  std::array<Output<out::GazeAngles>, 2> gaze(SampleBlock& s) {
    plugin->apply(s, Models(&models), *settings.snapshot());
    return {s.read<out::GazeAngles>(Eye::Left), s.read<out::GazeAngles>(Eye::Right)};
  }
};

/// Two eyes in 3D, each its own (its center, shape and kappa, and the camera that sees it): where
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
      eye.center = usual_eye_places()[static_cast<std::size_t>(e)];
      eye.kappa_h = typical_kappa_h_deg(e);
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
      const std::array<Target, 2> lines = {eye_target(targets[k], eyes[0].center, distance),
                                           eye_target(targets[k], eyes[1].center, distance)};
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
  CHECK_THAT(x, WithinAbs(160 + 150 * std::sin(10 * kRadPerDeg), 1e-9));
  CHECK_THAT(y, WithinAbs(120, 1e-9));
  REQUIRE(eye_project(g, 0, 10, x, y));
  CHECK(y < 120);
  g.camera.direct_view = true;
  REQUIRE(eye_project(g, 10, 0, x, y));
  CHECK(x < 160);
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
    r.camera = {.azimuth = 30 * u(rng), .elevation = 30 * u(rng), .roll = 20 * u(rng), .direct_view = u(rng) > 0};
    r.kappa_h = 6 * u(rng);
    r.kappa_v = 3 * u(rng);
    const double h = 25 * u(rng), v = 25 * u(rng);
    double px = 0, py = 0, h2 = 0, v2 = 0;
    REQUIRE(eye_project(r, h, v, px, py));
    REQUIRE(eye_unproject(r, px, py, h2, v2));
    CHECK_THAT(h2, WithinAbs(h, 1e-9));
    CHECK_THAT(v2, WithinAbs(v, 1e-9));
  }

  // The orientation turns straight ahead into the line of sight; Fick: right is -y, up is +z.
  const Vec3 right = fick_direction(90, 0);
  CHECK_THAT(right.y, WithinAbs(-1, 1e-12));
  const Vec3 d = fick_direction(20, -12);
  const Vec3 turned = rotate(fick_quaternion(20, -12, 0), {.x = 1, .y = 0, .z = 0});
  CHECK_THAT(turned.x, WithinAbs(d.x, 1e-12));
  CHECK_THAT(turned.y, WithinAbs(d.y, 1e-12));
  CHECK_THAT(turned.z, WithinAbs(d.z, 1e-12));
}

TEST_CASE("the model's camera follows the camera seen from the globe as one rotation, whatever the angles") {
  // The camera's axes and back, through a mirror and seen directly.
  std::mt19937 rng(11);
  std::uniform_real_distribution<double> u(-1, 1);
  for (int i = 0; i < 200; ++i) {
    const EyeCamera c{.azimuth = 80 * u(rng), .elevation = 70 * u(rng), .roll = 170 * u(rng), .direct_view = i % 2 == 0};
    const EyeCamera back = eye_camera_of_axes(eye_camera_axes(c), c.direct_view);
    CHECK_THAT(back.azimuth, WithinAbs(c.azimuth, 1e-9));
    CHECK_THAT(back.elevation, WithinAbs(c.elevation, 1e-9));
    CHECK_THAT(back.roll, WithinAbs(c.roll, 1e-9));
  }
  // The camera seen from the globe at the calibration, 30° below and to the side; the model's camera
  // off it by a turn of its own (a placement's zero). Then the head turns 25° to the side, 15° up and
  // 20° about its forward axis before a camera on the world: the model's camera turns as one with it.
  for (const bool direct : {false, true}) {
    INFO((direct ? "seen directly" : "through a mirror"));
    const EyeCamera from{.azimuth = 25, .elevation = -30, .roll = 4, .direct_view = direct};
    const EyeCamera model{.azimuth = 33, .elevation = -22, .roll = -6, .direct_view = direct};
    const Quaternion turn = fick_quaternion(25, 15, 20);
    auto turned = [&](const EyeCameraAxes& a) {
      return EyeCameraAxes{rotate(turn, a.right), rotate(turn, a.down), rotate(turn, a.toward)};
    };
    const EyeCamera to = eye_camera_of_axes(turned(eye_camera_axes(from)), direct);
    const EyeCameraAxes want = turned(eye_camera_axes(model)), got = eye_camera_axes(camera_turned(model, from, to));
    for (const auto& [w, g] : {std::pair{want.right, got.right}, std::pair{want.down, got.down}, std::pair{want.toward, got.toward}}) {
      CHECK_THAT(g.x, WithinAbs(w.x, 1e-9));
      CHECK_THAT(g.y, WithinAbs(w.y, 1e-9));
      CHECK_THAT(g.z, WithinAbs(w.z, 1e-9));
    }
    // Adding the angles' differences, as the model followed the head until 2026-11-20, is off.
    const EyeCamera summed{.azimuth = model.azimuth + to.azimuth - from.azimuth,
                           .elevation = model.elevation + to.elevation - from.elevation,
                           .roll = model.roll + to.roll - from.roll, .direct_view = direct};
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

TEST_CASE("the eye's orientation: Listing's law, kappa a turn fixed in the eye, and back exactly") {
  // PLUGINS-SPEC 8.5: the eye turned as Listing's law says for its line of sight, then its own
  // torsion about the line of sight, kappa fixed in it from the line of sight to the pupil's axis.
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
          INFO("kappa " << kh << ", " << kv << "; gaze " << h << ", " << v << "; torsion " << t);
          const Vec3 line = fick_direction(h, v);
          const Quaternion eye = eye_orientation(line, t);
          CHECK(angle_between(rotate(eye, ahead), line) < 1e-9);
          CHECK_THAT(listing_torsion(eye), WithinAbs(t, 1e-9));
          // Listing's law: with no torsion of its own, turned about an axis in the frontal plane.
          if (t == 0.0) CHECK_THAT(eye_orientation(line, 0.0).x, WithinAbs(0.0, 1e-12));
          const Vec3 axis = rotate(quaternion_product(eye, kappa_turn(kh, kv)), ahead);
          CHECK(angle_between(line_of_sight(axis, kh, kv, t), line) < 1e-9);
          // Kappa added to the axis's angles instead, the eye obeying Listing's law: off.
          if (t == 0.0) {
            const double ah = std::atan2(-axis.y, axis.x) * kDegPerRad + kh;
            const double av = std::asin(axis.z) * kDegPerRad + kv;
            worst_added = std::max(worst_added, angle_between(fick_direction(ah, av), line));
          }
        }
      }
    }
  }
  CHECK(worst_added > 0.5);
  // Straight ahead with no torsion: the pupil's axis kappa away, as its Fick angles say.
  const Vec3 axis = rotate(kappa_turn(5.0, 2.0), ahead);
  CHECK_THAT(std::atan2(-axis.y, axis.x) * kDegPerRad, WithinAbs(-5.0, 1e-12));
  CHECK_THAT(std::asin(axis.z) * kDegPerRad, WithinAbs(-2.0, 1e-12));
  // Through the image and back.
  EyeGeometry g;
  g.center_x = 320;
  g.center_y = 240;
  g.gain = 160;
  g.camera = {.azimuth = 8, .elevation = -25, .roll = 3, .direct_view = false};
  g.kappa_h = 5;
  g.kappa_v = 1;
  for (const auto& [h, v] : {std::pair{0.0, 0.0}, std::pair{20.0, 15.0}, std::pair{-25.0, -20.0}}) {
    double x = 0, y = 0, h2 = 0, v2 = 0;
    REQUIRE(eye_project(g, h, v, x, y));
    REQUIRE(eye_unproject(g, x, y, h2, v2));
    CHECK_THAT(h2, WithinAbs(h, 1e-9));
    CHECK_THAT(v2, WithinAbs(v, 1e-9));
  }
}

TEST_CASE("a grid measures the cornea from the glints, on the pupil and on the vector (PLUGINS-SPEC 8.5.3)") {
  // An eye bigger than the default and its cornea's center nearer the center of rotation than in
  // proportion, seen through the bench's cameras with their sensors' size given (the lens's center
  // known), a light at each camera: its glint the light's reflection on the cornea. The grid fits
  // the cornea from where the glints show.
  const EyeShape truth{.pupil_distance_mm = 11.0, .cornea_offset_mm = 5.0, .cornea_radius_mm = 7.8 * 11.0 / 10.4};
  for (const bool vector : {false, true}) {
    INFO((vector ? "pupil-to-glint vector" : "pupil"));
    Bench bench;
    bench.settings.set("calibration.gaze.eye_model.use_glints", vector);
    std::array<Eye3D, 2> eyes{};
    for (int e = 0; e < 2; ++e) {
      CameraRig rig = camera_rig(*bench.settings.snapshot(), e);
      rig.sensor_width = 320;
      rig.sensor_height = 240;
      set_camera_rig(bench.settings, e, rig, ChangeOrigin::Code);
      Eye3D& eye = eyes[static_cast<std::size_t>(e)];
      eye.center = usual_eye_places()[static_cast<std::size_t>(e)];
      eye.shape = truth;
      eye.kappa_h = typical_kappa_h_deg(e);
      eye.camera = rig_camera(rig);
    }
    const double distance = target_distance(*bench.settings.snapshot());
    std::vector<TaggedSample> samples;
    const auto targets = grid_targets(3, 15);
    for (std::size_t k = 0; k < targets.size(); ++k) {
      std::shared_ptr<SampleBlock> b = SampleBlock::make(bench.layout);
      std::array<Target, 2> lines{};
      for (int e = 0; e < kEyeCount; ++e) {
        const auto i = static_cast<std::size_t>(e);
        const Eye3D& eye = eyes[i];
        lines[i] = eye_target(targets[k], eye.center, distance);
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
    const auto m = bench.models.get("oi/model/eye");
    for (const char* key : {"left", "right"}) {
      INFO(key << ": " << m->values[key]["priors"].dump());
      const Json& fitted = m->values[key]["fitted"];
      CHECK(std::find(fitted.begin(), fitted.end(), Json("cornea")) != fitted.end());
      ModelEye read;
      REQUIRE(model_eye(m->values[key], read));
      // The cornea's share of the eye's size is the glints'; the size and the depth trade off 50 mm
      // from the camera, so the priors split them (the depth mostly its prior's), the size within
      // 0.15 mm. Gaze is right whatever the split.
      CHECK(m->values[key]["priors"]["cornea"]["from_data"].get<double>() > 0.95);
      CHECK(m->values[key]["priors"]["depth"]["from_data"].get<double>() < 0.5);
      CHECK_THAT(read.eye.shape.cornea_offset_mm / read.eye.shape.pupil_distance_mm,
                 WithinAbs(truth.cornea_offset_mm / truth.pupil_distance_mm, 0.005));
      CHECK_THAT(read.eye.shape.pupil_distance_mm, WithinAbs(truth.pupil_distance_mm, 0.15));
      CHECK(m->quality["error_deg"][key].get<double>() < 0.02);
    }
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
  // Direction and orientation agree with the angles.
  const auto dir = s->read<out::GazeDirection>(Eye::Left);
  const auto ori = s->read<out::GazeEyeOrientation>(Eye::Left);
  REQUIRE(dir.good());
  REQUIRE(ori.good());
  const Vec3 turned = rotate(ori->quaternion, {.x = 1, .y = 0, .z = 0});
  CHECK_THAT(turned.y, WithinAbs(dir->direction.y, 1e-9));
  CHECK_THAT(ori->euler.z, WithinAbs(12, 1e-6));
  // No torsion measured: the eye as Listing's law turns it (PLUGINS-SPEC 8.5), whose Fick torsion
  // at an oblique gaze isn't zero.
  CHECK_THAT(listing_torsion(ori->quaternion), WithinAbs(0, 1e-9));
  CHECK_THAT(ori->euler.x, WithinAbs(euler_zyx_from_quaternion(eye_orientation(fick_direction(12, -7), 0.0)).x, 1e-6));
}

TEST_CASE("one target with the iris's width: the eye's depth from the iris") {
  // A typical eye 11 mm nearer its camera than the rig says, so its pixels are smaller (0.05 mm at
  // the pupil, not 0.07): the iris's width in the image says so, clearly against the depth's prior.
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
      eye.center = usual_eye_places()[static_cast<std::size_t>(e)] + Vec3{.x = nearer, .y = 0.0, .z = 0.0};
      eye.kappa_h = typical_kappa_h_deg(e);
    }
    double mm = 0;
    (void)orthographic_view(eyes[0], mm);
    REQUIRE_THAT(mm, WithinAbs(0.05, 1e-6));
    // The iris as the camera shows it, its limbus's depth.
    const Vec3 limbus = eyes[0].center + Vec3{.x = eye_outline(EyeShape{}, 11.7).limbus_depth_mm, .y = 0.0, .z = 0.0};
    bench.iris_px = iris ? 11.7 * eyes[0].camera.lens.f / dot(limbus - eyes[0].camera.position(), eyes[0].camera.forward()) : 0;
    std::vector<TaggedSample> look;
    std::array<Target, 2> lines{};
    std::array<std::array<double, 2>, 2> p{};
    for (std::size_t e = 0; e < 2; ++e) {
      lines[e] = eye_target(Target{0, 0}, eyes[e].center, target_distance(*bench.settings.snapshot()));
      REQUIRE(eye_project(eyes[e], fick_direction(lines[e].h, lines[e].v), 0.0, p[e][0], p[e][1]));
    }
    for (int k = 0; k < 5; ++k) {
      look.push_back({0, Target{0, 0}, bench.sample(p)});
      look.back().eyes = lines;
    }
    const auto r = bench.fit("one_point", look);
    INFO(r.message);
    REQUIRE(r.ok);
    CHECK((r.message.find("from the iris") != std::string::npos) == iris);
    std::array<std::array<double, 2>, 2> later{};
    for (std::size_t e = 0; e < 2; ++e) REQUIRE(eye_project(eyes[e], fick_direction(15, 8), 0.0, later[e][0], later[e][1]));
    auto s = bench.sample(later);
    const auto gaze = bench.gaze(*s);
    REQUIRE(gaze[0].good());
    if (iris) {
      // The depth's prior gives way to the iris: about right.
      CHECK_THAT(gaze[0]->h, WithinAbs(15, 0.3));
      CHECK_THAT(gaze[0]->v, WithinAbs(8, 0.3));
    } else {
      CHECK(std::abs(gaze[0]->h - 15) > 4);  // the eye taken for 40% bigger than it is
    }
    // Each eye records the width it was made with (PLUGINS-SPEC 8.13).
    const auto m = bench.models.get("oi/model/eye");
    REQUIRE(m);
    for (int e = 0; e < kEyeCount; ++e) CHECK(model_iris_mm(*m, e) == 11.7);
  }
}

TEST_CASE("the iris's width: each model records the one it was made with, and a model in effect's is used (PLUGINS-SPEC 8.13)") {
  Bench bench;
  const Subject typical = Subject::typical(bench);
  bench.iris_px = 11.7 / 0.05;
  // A width set for each eye: each eye's pixel size is its width over the iris's 234 px.
  REQUIRE(bench.settings.set("subject.iris_mm.left", 12.0).empty());
  REQUIRE(bench.settings.set("subject.iris_mm.right", 11.0).empty());
  CHECK(subject_iris_mm(*bench.settings.snapshot(), 0) == 12.0);
  REQUIRE(bench.fit("one_point", typical.look_at(bench, {{0, 0}})).ok);
  auto m = bench.models.get("oi/model/eye");
  REQUIRE(m);
  CHECK(model_iris_mm(*m, 0) == 12.0);
  CHECK(model_iris_mm(*m, 1) == 11.0);
  // The iris's width in the image against each eye's own: the wider one is farther, its pixel size
  // larger (the eye's depth, held by its prior, gives only some way).
  ModelEye left, right;
  REQUIRE(model_eye(m->values["left"], left));
  REQUIRE(model_eye(m->values["right"], right));
  CHECK(left.mm_per_px > right.mm_per_px);
  // It holds the width: the lock names it, and a calibration reads its width, not the setting.
  const auto locks = iris_locks(bench.models);
  CHECK(locks[0].locked());
  CHECK(locks[0].model == "oi/model/eye");
  CHECK(locks[0].mm == 12.0);
  CHECK(iris_lock_reason(locks[0]) ==
        "Locked: the eye model was made with it. Clear the calibration, or reset that model, to change it.");
  REQUIRE(bench.settings.set("subject.iris_mm", 13.0).empty());  // both eyes (the plugin alone: no lock here)
  CHECK(iris_width(*bench.settings.snapshot(), Models(&bench.models), 0) == 12.0);
  REQUIRE(bench.fit("grid", typical.look_at(bench, grid_targets(3, 10))).ok);
  m = bench.models.get("oi/model/eye");
  CHECK(model_iris_mm(*m, 0) == 12.0);
  CHECK(model_iris_mm(*m, 1) == 11.0);
  // Forgotten: the setting again.
  bench.models.clear_all();
  CHECK_FALSE(iris_locks(bench.models)[0].locked());
  CHECK(iris_width(*bench.settings.snapshot(), Models(&bench.models), 0) == 13.0);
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

TEST_CASE("a grid fits the eye, the camera where the rig says, corrects what's left, and one target re-places it") {
  for (const bool glints : {false, true}) {
    INFO((glints ? "pupil-to-glint vector" : "pupil"));
    Bench bench;
    bench.settings.set("calibration.gaze.eye_model.use_glints", glints);
    // The correction chosen (none by default): gaze then reads corrected, the model's own error kept.
    REQUIRE(bench.settings.set("calibration.gaze.eye_model.correction", std::string("quadratic")).empty());
    // Each camera below and to the side, rolled, where the rig says: the grid takes it from there
    // (PLUGINS-SPEC 8.12).
    for (const auto& [c, az, el, roll] : {std::tuple{0, 9.0, -21.0, 4.0}, std::tuple{1, -7.0, -19.0, -3.0}}) {
      // 50 mm from where a typical head's eye is, seen from it as the subject's camera is
      // (PLUGINS-SPEC 8.14): its direction and its image's turn.
      CameraRig rig = camera_rig(*bench.settings.snapshot(), c);
      rig = camera_seen_as(rig, Vec3{.x = 0, .y = c == 0 ? 31.5 : -31.5, .z = 0}, 50,
                           EyeCamera{.azimuth = az, .elevation = el, .roll = roll});
      set_camera_rig(bench.settings, c, rig, ChangeOrigin::Code);
    }
    // Not a typical eye (bigger, its iris too, as the subject's width says; its kappa its own), its
    // cameras where the rig says.
    Subject subject = Subject::typical(bench);
    subject.glints = glints;
    for (Eye3D& eye : subject.eyes) {
      eye.shape = EyeShape{}.scaled_to(11.3);
      eye.iris_mm = kTypicalIrisMm * 11.3 / EyeShape{}.pupil_distance_mm;
    }
    REQUIRE(bench.settings.set("subject.iris_mm", subject.eyes[0].iris_mm).empty());
    subject.eyes[0].kappa_h = 4.1;
    subject.eyes[0].kappa_v = 1.2;
    subject.eyes[1].kappa_h = -5.6;
    subject.eyes[1].kappa_v = 0.4;

    const auto r = bench.fit("grid", subject.look_at(bench, grid_targets(3, 15)));
    INFO(r.message);
    REQUIRE(r.ok);
    const auto correction = bench.models.get("oi/model/gaze_correction");
    REQUIRE(correction);
    const auto model = bench.models.get("oi/model/eye");
    REQUIRE(model);
    for (const char* eye : {"left", "right"}) {
      INFO(eye);
      CHECK(model->quality["error_deg"][eye].get<double>() < 0.1);
      CHECK(correction->quality["model_error_deg"][eye] == model->quality["error_deg"][eye]);
      CHECK(correction->quality["error_deg"][eye].get<double>() < 0.05);
    }
    auto check = [&](const Subject& now, double within) {
      double worst = 0;
      for (const auto& [h, v] : std::vector<std::pair<double, double>>{{7, -3}, {-12, 9}, {4, 13}}) {
        INFO(h << ", " << v);
        auto s = now.sample(bench, h, v);
        for (const auto& g : bench.gaze(*s)) {
          REQUIRE(g.good());
          CHECK(g->basis == gaze_basis::kCorrected);
          worst = std::max(worst, std::hypot(g->h - h, g->v - v));
        }
      }
      CHECK(worst < within);
      return worst;
    };
    (void)check(subject, 0.1);

    // The cameras move against the head (a headset slipping), 1 mm across and 0.6 mm up, and nothing
    // measures it here.
    Subject slipped = subject;
    for (auto& e : slipped.eyes) {
      e.camera.frame_from_camera = Pose{.rotation = kNoTurn, .translation = {.x = 0.0, .y = 1.0, .z = 0.6}} *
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
      const auto again = bench.fit("one_point", slipped.look_at(bench, {{0, 0}}));
      REQUIRE(again.ok);
      CHECK(bench.models.get("oi/model/gaze_correction") == correction);
      (void)check(slipped, 0.3);
    }
  }
}

TEST_CASE("the eye model on synthetic eyes: one target, then a grid") {
  Tracker t;
  t.commands().invoke("calibration.set", {{"steps", Json::array({"gaze.eye_model"})}});
  // The synthetic eyes' rig gives the pixel size: 150 px per unit sine of a typical eye.
  CHECK_THAT(eye_view(camera_rig(*t.settings().snapshot(), 0), 0).mm_per_px, WithinAbs(10.4 / 150, 1e-9));
  t.commands().invoke("settings.set", {{"path", "calibration.gaze.eye_model.settle"}, {"value", 0.3}});
  t.commands().invoke("settings.set", {{"path", "calibration.gaze.eye_model.collect"}, {"value", 0.25}});
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 100; }, 5.0));

  auto look = [&](double h, double v, double tolerance) {
    t.source()->show_target(true, h, v, kFarAway);
    std::this_thread::sleep_for(std::chrono::milliseconds(400));
    const auto s = t.latest_sample();
    REQUIRE(s);
    for (int e = 0; e < kEyeCount; ++e) {
      INFO("eye " << e << " looking at " << h << ", " << v);
      const auto gaze = s->read<out::GazeAngles>(kEyes[static_cast<std::size_t>(e)]);
      REQUIRE(gaze.good());
      CHECK_THAT(gaze->h, WithinAbs(h, tolerance));
      CHECK_THAT(gaze->v, WithinAbs(v, tolerance));
    }
  };

  t.commands().invoke("calibration.start", {{"component", "gaze.eye_model"}, {"procedure", "one_point"}});
  REQUIRE(wait_for([&] { return t.calibration_status()["active"] == false; }, 10.0));
  INFO(t.calibration_status().dump());
  REQUIRE(t.calibration_status()["result"]["ok"] == true);
  // Typical values only: the synthetic eye isn't quite a sphere seen from the front (its
  // camera is tilted), so roughly right; the data says it's an average eye.
  look(6, -4, 0.5);
  CHECK(t.latest_sample()->read<out::GazeAngles>(Eye::Left)->basis == gaze_basis::kAverage);

  const Json started = t.commands().invoke("calibration.start", {{"component", "gaze.eye_model"}, {"procedure", "grid"}});
  CHECK(started["targets"] == 9);
  REQUIRE(wait_for([&] { return t.calibration_status()["active"] == false; }, 20.0));
  INFO(t.calibration_status().dump());
  REQUIRE(t.calibration_status()["result"]["ok"] == true);
  // The model alone (no correction unless chosen): its own error at the targets.
  CHECK_FALSE(t.models().get("oi/model/gaze_correction"));
  const auto grid = t.models().get("oi/model/eye");
  REQUIRE(grid);
  for (const char* eye : {"left", "right"}) {
    INFO(eye);
    WARN("synthetic eyes, " << eye << ": the model's error at the grid's targets "
                            << grid->quality["error_deg"][eye].get<double>() << "°, at most "
                            << grid->quality["max_error_deg"][eye].get<double>() << "°");
    CHECK(grid->quality["error_deg"][eye].get<double>() < 0.3);
  }
  look(6, -4, 0.3);
  CHECK(t.latest_sample()->read<out::GazeAngles>(Eye::Left)->basis == gaze_basis::kFitted);
  look(-8, 7, 0.3);
  // Beyond the grid's targets by more than 1°: the model extrapolates, and the data says so. Each
  // eye's own targets (PLUGINS-SPEC 8.12): at 600 mm the left eye's ±10° grid goes to about +13°.
  t.source()->show_target(true, 16, 0, kFarAway);
  std::this_thread::sleep_for(std::chrono::milliseconds(400));
  CHECK(t.latest_sample()->read<out::GazeAngles>(Eye::Left)->basis == gaze_basis::kFittedOutside);

  // One target after the grid (PLUGINS-SPEC 8.8): the drift, how far the fitted model was off at
  // the target before placing the eye again. Nothing moved, so it's small, and gaze stays right.
  t.commands().invoke("calibration.start", {{"component", "gaze.eye_model"}, {"procedure", "one_point"}});
  REQUIRE(wait_for([&] { return t.calibration_status()["active"] == false; }, 10.0));
  INFO(t.calibration_status().dump());
  REQUIRE(t.calibration_status()["result"]["ok"] == true);
  const auto eye = t.models().get("oi/model/eye");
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
  const auto plugin = describe_components("gaze.eye_model");
  REQUIRE(plugin.size() == 1);
  std::set<std::string> paths;
  for (const auto& st : plugin[0]["settings"]) paths.insert(st.value("path", ""));
  // The subject's iris width is the core's, declared once (PLUGINS-SPEC 8.13); the camera's place and
  // lens are the rig's.
  CHECK_FALSE(paths.count("subject.iris_mm"));
  CHECK_FALSE(paths.count("view.mm_per_px"));
  // The typed-in iris size went (decision 4).
  CHECK(describe_components("iris.manual").empty());
}

TEST_CASE("the iris's true width: one setting, the core's, whatever the profile (PLUGINS-SPEC 8.13)") {
  Tracker t;
  t.commands().invoke("calibration.set", {{"steps", Json::array()}});
  t.set_analysis(Json::array({"blinks.status"}));  // no gaze, so no saccades (PLUGINS-SPEC 7)
  t.commands().invoke("pipeline.set", {{"eye", {"pupil.centroid.approx", "glints.blob", "pupil.centroid", "torsion.iris"}}});
  INFO(Json(t.plugin_problems()).dump());
  REQUIRE(t.plugin_problems().empty());
  const auto snap = t.settings().snapshot();
  for (const char* eye : {"left", "right"}) {
    const int i = t.settings().index_of(std::string("subject.iris_mm.") + eye);
    REQUIRE(i >= 0);
    CHECK(std::get<double>(snap->value(i)) == 11.7);
    CHECK(snap->desc(i).label == "Iris width");
  }
  // No old names: the view's, nor torsion's own.
  for (int i = 0; i < snap->size(); ++i) {
    const std::string& path = snap->desc(i).path;
    INFO(path);
    CHECK(path.rfind("view.iris_mm", 0) != 0);
    CHECK(path.find("iris_radius_mm") == std::string::npos);
    CHECK(path.find("iris_radius_px") == std::string::npos);
  }
  // The subject's, not the setup's: changing it isn't a change to the profile.
  const auto before = t.unsaved_changes();
  t.commands().invoke("settings.set", {{"path", "subject.iris_mm.left"}, {"value", 12.2}});
  CHECK(t.unsaved_changes() == before);
  // Calibrate shows it, per eye, unlocked with nothing calibrated.
  const Json iris = t.calibration_list()["subject"]["iris_mm"];
  CHECK(iris["left"]["mm"] == 12.2);
  CHECK(iris["right"]["mm"] == 11.7);
  CHECK_FALSE(iris["left"].contains("locked"));
}

TEST_CASE("the iris's width locked while calibrated, cleared, and loaded back with the calibration (PLUGINS-SPEC 8.13)") {
  const fs::path data = fs::temp_directory_path() / ("openiris2-test-iris-lock-" + std::to_string(std::random_device{}()));
  Tracker t;
  t.commands().invoke("settings.set", {{"path", "recording.folder"}, {"value", data.string()}});
  t.commands().invoke("calibration.set", {{"steps", Json::array({"gaze.eye_model"})}});
  t.commands().invoke("settings.set", {{"path", "calibration.gaze.eye_model.settle"}, {"value", 0.1}});
  t.commands().invoke("settings.set", {{"path", "calibration.gaze.eye_model.collect"}, {"value", 0.15}});
  t.commands().invoke("settings.set", {{"path", "subject.iris_mm.left"}, {"value", 12.4}});
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 30; }, 5.0));
  t.commands().invoke("calibration.start", {{"component", "gaze.eye_model"}, {"procedure", "one_point"}});
  REQUIRE(wait_for([&] { return t.calibration_status()["active"] == false; }, 10.0));
  REQUIRE(t.calibration_status()["result"]["ok"] == true);
  const auto eye = t.models().get("oi/model/eye");
  REQUIRE(eye);
  CHECK(model_iris_mm(*eye, 0) == 12.4);
  CHECK(model_iris_mm(*eye, 1) == 11.7);
  // Its saved run keeps the subject's settings with the rig's (fitting it again uses them).
  const std::string run = t.calibration_status()["result"]["file"].get<std::string>();
  {
    std::ifstream in(run);
    const Json content = Json::parse(in);
    CHECK(content["settings"]["subject.iris_mm.left"] == 12.4);
  }
  // Locked: it says why, and keeps the width.
  Json list = t.calibration_list();
  REQUIRE(list["subject"]["iris_mm"]["left"].contains("locked"));
  CHECK(list["subject"]["iris_mm"]["left"]["locked"]["model"] == "oi/model/eye");
  CHECK(list["subject"]["iris_mm"]["left"]["locked"]["reason"] ==
        "Locked: the eye model was made with it. Clear the calibration, or reset that model, to change it.");
  try {
    t.commands().invoke("settings.set", {{"path", "subject.iris_mm.left"}, {"value", 11.0}});
    FAIL("a locked width changed");
  } catch (const CommandError& e) {
    CHECK(std::string(e.what()).find("Locked: the eye model was made with it.") != std::string::npos);
  }
  CHECK_THROWS_AS(t.commands().invoke("settings.set", {{"path", "subject.iris_mm"}, {"value", 11.0}}), CommandError);
  CHECK_THROWS_AS(t.commands().invoke("settings.set", {{"values", {{"subject.iris_mm.right", 11.0}}}}), CommandError);
  CHECK(subject_iris_mm(*t.settings().snapshot(), 0) == 12.4);
  // The same width is no change.
  t.commands().invoke("settings.set", {{"path", "subject.iris_mm.left"}, {"value", 12.4}});
  // Cleared: unlocked, and it can change.
  t.commands().invoke("models.reset", Json::object());  // Clear the calibration
  CHECK(t.models().all().empty());
  list = t.calibration_list();
  CHECK_FALSE(list["subject"]["iris_mm"]["left"].contains("locked"));
  t.commands().invoke("settings.set", {{"path", "subject.iris_mm"}, {"value", 11.2}});
  CHECK(subject_iris_mm(*t.settings().snapshot(), 0) == 11.2);
  // Loading its run brings back its width, locked.
  t.commands().invoke("calibration.load", {{"file", run}});
  CHECK(subject_iris_mm(*t.settings().snapshot(), 0) == 12.4);
  CHECK(subject_iris_mm(*t.settings().snapshot(), 1) == 11.7);
  CHECK(t.calibration_list()["subject"]["iris_mm"]["right"].contains("locked"));
  // Resetting the model that holds it unlocks it too.
  t.commands().invoke("models.reset", {{"id", "oi/model/eye"}});
  t.commands().invoke("settings.set", {{"path", "subject.iris_mm.right"}, {"value", 11.9}});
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

  HandBench() {
    register_builtin_calibrations();
    declare_subject(settings);  // the subject's iris width, the core's (PLUGINS-SPEC 8.13)
    model = CalibrationRegistry::instance().create("gaze.eye_model");
    REQUIRE(model);
    Declarations stage(settings, "test.", "test.pupil", 0);
    center = stage.provide<out::PupilCenter>();
    glints = stage.provide<out::Glints>();
    iris = stage.provide<out::IrisSize>();
    (void)stage.provide<out::ModelCamera>(); // and the cameras' model, as the source gives it (PLUGINS-SPEC 8.14)
    Declarations m(settings, "calibration.gaze.eye_model.", "gaze.eye_model", 1);
    model->declare(m);
    layout = SampleLayout::build({stage.take(), m.take()}, {Eye::Left, Eye::Right});
    // The cameras' model, as the core keeps it (PLUGINS-SPEC 8.14): made again when the rig changes.
    settings.on_change([this](const SettingsChange&) { models.give(camera_model(*settings.snapshot(), "typed in")); });
    // A camera on each eye (0 left, 1 right): the rig's defaults (straight ahead, through a
    // mirror), at 0.07 mm per pixel, its sensor 320 × 240.
    for (int c = 0; c < kEyeCount; ++c) {
      declare_camera_rig(settings, c);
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
  std::array<Output<out::GazeAngles>, 2> gaze(SampleBlock& s) {
    model->apply(s, Models(&models), *settings.snapshot());
    return {s.read<out::GazeAngles>(Eye::Left), s.read<out::GazeAngles>(Eye::Right)};
  }
};

/// Two typical eyes where the rig says eyes are, through the bench's cameras: where the rig puts
/// them, or, with `seen`, where each shows from its eye in that direction (not where the rig says).
std::array<Eye3D, 2> typical_eyes(const HandBench& bench, const std::optional<EyeCamera>& seen = std::nullopt) {
  std::array<Eye3D, 2> eyes{};
  const auto snap = bench.settings.snapshot();
  for (int e = 0; e < 2; ++e) {
    Eye3D& eye = eyes[static_cast<std::size_t>(e)];
    eye.center = usual_eye_places()[static_cast<std::size_t>(e)];
    eye.kappa_h = typical_kappa_h_deg(e);
    CameraRig rig = camera_rig(*snap, e);
    if (seen) rig = camera_seen_as(rig, eye.center, norm(Vec3{.x = rig.x, .y = rig.y, .z = rig.z} - eye.center), *seen);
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
    lines[e] = eye_target(at, eyes[e].center, distance);
    REQUIRE(eye_project(eyes[e], fick_direction(lines[e].h, lines[e].v), 0.0, p[e][0], p[e][1]));
  }
  return p;
}

/// Where each eye's center shows, and the pixel size at its pupil looking at the camera: what the
/// drawing for placing by hand shows of it.
Point center_px(const Eye3D& eye) {
  Point c;
  REQUIRE(eye.camera.project(eye.center, c.x, c.y));
  return c;
}
double pupil_mm_per_px(const Eye3D& eye) {
  double mm = 0;
  (void)orthographic_view(eye, mm);
  return mm;
}

/// What a hand would place for these eyes: their centers and size as the drawing shows them,
/// typical kappa.
Json placement_of(const std::array<Eye3D, 2>& eyes, bool zero = false) {
  Json placed = {{"zero", zero}};
  for (std::size_t e = 0; e < 2; ++e) {
    const Point c = center_px(eyes[e]);
    placed[e == 0 ? "left" : "right"] = {{"center", {c.x, c.y}},
                                         {"mm_per_px", pupil_mm_per_px(eyes[e])},
                                         {"shape", eye_shape_json(EyeShape{})},
                                         {"kappa_deg", {eyes[e].kappa_h, eyes[e].kappa_v}}};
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
  const auto m = bench.models.get("oi/model/eye");
  REQUIRE(m);
  CHECK(m->source == "by hand");
  CHECK(m->values["left"]["placed"] == Json::array({"center", "scale", "shape", "kappa"}));
  CHECK(m->values["left"]["fitted"].empty());
  auto s = bench.sample(pupils_of(eyes, 12, -7));
  const auto gaze = bench.gaze(*s);
  for (const auto& g : gaze) {
    REQUIRE(g.good());
    CHECK_THAT(g->h, WithinAbs(12, 1e-6));
    CHECK_THAT(g->v, WithinAbs(-7, 1e-6));
    CHECK(g->basis == gaze_basis::kByHand);  // no grid has checked it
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
  HandBench bench;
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
    const auto m = bench.models.get("oi/model/eye");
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

TEST_CASE("the eye model placed by hand: what doesn't fit is refused, and a grid's correction goes") {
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
  SECTION("a grid's correction goes: by hand is an alternative to the grid") {
    Model correction;
    correction.id = "oi/model/gaze_correction";
    correction.values = {{"left", {{"terms", 3}}}};
    bench.models.set(correction);
    const auto r = bench.place(placement_of(eyes), frame);
    REQUIRE(r.ok);
    CHECK(r.cleared == std::vector<std::string>{"oi/model/gaze_correction"});
    CHECK_FALSE(bench.models.get("oi/model/gaze_correction"));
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
  const auto m = bench.models.get("oi/model/eye");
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
  CHECK(gaze[0]->basis == gaze_basis::kByHand);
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
  camera.lens = {.known = true, .mirrored = false, .f = 800.0, .cx = 320.0, .cy = 240.0};
  // Facing the camera on its axis: a circle f r / z wide about the lens's center.
  Ellipse el;
  REQUIRE(circle_in_image(camera, {.x = 0, .y = 0, .z = 50}, {.x = 0, .y = 0, .z = 1}, 5.0, el));
  CHECK_THAT(el.center.x, WithinAbs(320, 1e-9));
  CHECK_THAT(el.center.y, WithinAbs(240, 1e-9));
  CHECK_THAT(el.major, WithinAbs(2 * 800 * 5.0 / 50, 1e-9));
  CHECK_THAT(el.minor, WithinAbs(el.major, 1e-9));
  // Tilted and off the axis, the camera turned and moved, direct and through a mirror: the circle's
  // points show on the ellipse, and the camera's rays through the ellipse meet the circle.
  for (const bool mirrored : {false, true}) {
    INFO("mirrored " << mirrored);
    camera.lens.mirrored = mirrored;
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
  const auto rig = std::make_shared<const Rig>(rig_from_values(bench.models.get(out::ModelCamera::kId)->values));
  // What an interface draws the eye mark with (nothing of it in the sample): the model in effect,
  // the head model, and each frame the eye's orientation.
  std::array<EyeModelOnImage, kEyeCount> on_image;
  auto draw = [&](const SampleBlock& sample, int e, const Quaternion& q, EyeInImage& out) {
    return on_image[static_cast<std::size_t>(e)](sample, sample.layout().view_of(static_cast<Eye>(e)), q, rig,
                                                  bench.models.get(out::ModelEye::kId),
                                                  bench.models.get(out::ModelHead::kId), true, out);
  };
  // No model, no gaze: nothing to draw.
  auto s = typical.sample(bench, 0, 0);
  (void)bench.gaze(*s);
  EyeInImage none;
  CHECK_FALSE(s->read<out::GazeEyeOrientation>(Eye::Left).good());
  CHECK_FALSE(draw(*s, 0, kNoTurn, none));
  // One target places the typical eye exactly: the model on the image is the eye's, through its
  // camera (the rig's, through a mirror), the eye turned 12° and −7°.
  const auto r = bench.fit("one_point", typical.look_at(bench, {{0, 0}}));
  INFO(r.message);
  REQUIRE(r.ok);
  // Turned 12° and −7°, all of the iris shows (each point's ray enters the cornea well inside its
  // cap); turned 35°, the limbus hides some of it.
  for (const auto& [h, v] : {std::pair{12.0, -7.0}, std::pair{35.0, 0.0}})
  for (int e = 0; e < kEyeCount; ++e) {
    s = typical.sample(bench, h, v);
    (void)bench.gaze(*s);
    INFO("eye " << e << ", turned " << h << "° and " << v << "°");
    const Eye3D& eye = typical.eyes[static_cast<std::size_t>(e)];
    const auto orientation = s->read<out::GazeEyeOrientation>(static_cast<Eye>(e));
    REQUIRE(orientation.good());
    EyeInImage drawn_value;
    REQUIRE(draw(*s, e, orientation->quaternion, drawn_value));
    const EyeInImage* drawn = &drawn_value;
    double x = 0, y = 0;
    REQUIRE(eye.camera.project(eye.center, x, y));
    CHECK_THAT(drawn->center.x, WithinAbs(x, 1e-6));
    CHECK_THAT(drawn->center.y, WithinAbs(y, 1e-6));
    const EyeOutline o = eye_outline(eye.shape, eye.iris_mm);
    const Quaternion own = quaternion_product(eye_orientation(fick_direction(h, v), 0.0), kappa_turn(eye.kappa_h, eye.kappa_v));
    const Vec3 axis = rotate(own, {.x = 1, .y = 0, .z = 0});
    const Vec3 limbus = eye.center + o.limbus_depth_mm * axis;
    const Vec3 cornea = eye.center + eye.shape.cornea_offset_mm * axis;
    for (int k = 0; k < 16; ++k) {
      const double t = 2 * kPi * k / 16;
      // The globe's outline: the camera's rays through it graze the sclera's sphere.
      const Point g = ellipse_point(drawn->globe, t);
      CHECK_THAT(eye_ray_distance(eye, g.x, g.y), WithinAbs(o.globe_radius_mm, 1e-6));
    }
    // The iris: its edge on its own plane, behind the limbus, where the cornea shows it. Points of it
    // between those the ellipse was fitted through are on it too, within a tenth of a pixel, and on
    // the arc drawn; turned 14° from the camera, the limbus hides some of it: those, refracted
    // through the cornea's whole sphere, are on the ellipse too, off the arc.
    const Vec3 plane = eye.center + real_pupil_distance_mm(eye.shape) * axis;
    const double root = o.limbus_radius_mm / cornea_magnification(eye.shape);
    const double ea = drawn->iris.angle * kRadPerDeg;
    int shown = 0;
    for (int k = 0; k < 64; ++k) {
      const double a = 2 * kPi * (k + 0.5) / 64;
      const Vec3 across = std::cos(a) * rotate(own, {.x = 0, .y = 1, .z = 0}) + std::sin(a) * rotate(own, {.x = 0, .y = 0, .z = 1});
      double x = 0, y = 0;
      REQUIRE(eye.camera.project(eye.center + eye.shape.pupil_distance_mm * axis + o.limbus_radius_mm * across, x, y));
      const double sx = x, sy = y;
      const bool seen = eye_show_through_cornea(eye, axis, plane + root * across, x, y);
      if (!seen) {
        x = sx;
        y = sy;
        // Not even through the cornea's whole sphere (turned far): hidden, not on the ring drawn.
        if (!eye_show_through_cornea(eye, axis, plane + root * across, x, y, true)) continue;
      }
      shown += seen ? 1 : 0;
      // Refraction bends the ring off an ellipse the more the eye turns: within a tenth of a pixel
      // turned 12°; turned 35° (40° from the right eye's camera, with kappa), next to the part whose
      // rays would pass the cornea's outline, up to 0.6 px.
      CHECK(std::abs(off_ellipse(drawn->iris, x, y)) * 0.5 * drawn->iris.minor < (h < 20 ? 0.1 : 0.75));
      const double dx = x - drawn->iris.center.x, dy = y - drawn->iris.center.y;
      const double t = std::atan2((-dx * std::sin(ea) + dy * std::cos(ea)) / (0.5 * drawn->iris.minor),
                                  (dx * std::cos(ea) + dy * std::sin(ea)) / (0.5 * drawn->iris.major)) / kRadPerDeg;
      // On an arc seen when seen, off them when not: half a degree at their ends; turned 35°, an
      // arc's end next to the part past the cornea's outline up to 4° short (the search for a point
      // so near the outline can fail where it does show, and the arc's end is found by halving).
      double nearest = 360.0;  // how far it is past the nearest arc's end (negative: inside it)
      for (int k = 0; k < drawn->iris_arcs; ++k) {
        const auto& arc = drawn->iris_seen[static_cast<std::size_t>(k)];
        const double ahead = std::fmod(std::fmod(t - arc.from, 360.0) + 360.0, 360.0), length = arc.to - arc.from;
        nearest = std::min(nearest, ahead <= length ? -std::min(ahead, length - ahead) : std::min(ahead - length, 360.0 - ahead));
      }
      const double ends = h < 20 ? 0.5 : 5.0;
      if (seen) CHECK(nearest <= ends);
      else CHECK(nearest >= -ends);
    }
    double arcs = 0;
    for (int k = 0; k < drawn->iris_arcs; ++k) arcs += drawn->iris_seen[static_cast<std::size_t>(k)].to - drawn->iris_seen[static_cast<std::size_t>(k)].from;
    UNSCOPED_INFO("shown " << shown << " of 64, " << drawn->iris_arcs << " arcs, " << arcs << "°");
    if (h < 20) {
      CHECK(shown == 64);
      CHECK(drawn->iris_arcs == 1);
      CHECK(arcs == 360);
    } else {
      CHECK(shown > 16);
      CHECK(shown < 64);
      CHECK(arcs < 360);
      CHECK_THAT(arcs, WithinAbs(360.0 * shown / 64, 360.0 / 16));  // as much of it as the points seen
    }
    // The limbus's ring, where the cornea's grid ends (not drawn: the iris is, behind it).
    Ellipse limbus_ring;
    REQUIRE(circle_in_image(eye.camera, limbus, axis, o.limbus_radius_mm, limbus_ring));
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
    CHECK(norm(drawn->globe_center - to_camera(eye.center)) < 1e-9);
    CHECK(norm(drawn->cornea_center - to_camera(cornea)) < 1e-9);
    CHECK(norm(rotate(eye.camera.frame_from_camera.rotation, rotate(drawn->turn, {.x = 1, .y = 0, .z = 0})) - axis) < 1e-9);
    CHECK_THAT(drawn->globe_radius, WithinAbs(o.globe_radius_mm, 1e-12));
    CHECK_THAT(drawn->cornea_radius, WithinAbs(eye.shape.cornea_radius_mm, 1e-12));
    CHECK_THAT(drawn->limbus_deg, WithinAbs(std::atan2(o.limbus_radius_mm, o.limbus_depth_mm) / kRadPerDeg, 1e-12));
    CHECK_THAT(drawn->cornea_cap_deg, WithinAbs(cornea_cap_rad(eye.shape, eye.iris_mm) / kRadPerDeg, 1e-12));
    const GridLens& lens = drawn->lens;
    CHECK_THAT(lens.fx, WithinAbs(eye.camera.lens.mirrored ? -eye.camera.lens.f : eye.camera.lens.f, 1e-3));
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
  CHECK_FALSE(s->read<out::GazeEyeOrientation>(Eye::Left).good());
}

TEST_CASE("the eye model's grid: straight looking at the camera, turned by torsion, bent when the eye turns") {
  // The eye at the origin, a camera 50 mm in front of it facing it (its image's right the subject's
  // left, down down), kappa 0 so the pupil's axis is the line of sight.
  Eye3D eye;
  eye.camera.lens = {.known = true, .mirrored = false, .f = 800.0, .cx = 320.0, .cy = 240.0};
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
  // The iris facing the camera: all of it seen, a circle about the lens's center, the ellipse through
  // it exact to the refraction's own tolerance.
  CHECK(std::hypot(ahead.iris.center.x - 320, ahead.iris.center.y - 240) < 1e-4);
  CHECK(std::abs(ahead.iris.major - ahead.iris.minor) < 1e-4);
  CHECK(ahead.iris_fit_px < 1e-4);
  // The pupil's axis at the camera: the pupil and the apex one over the other, on the lens's center.
  CHECK(std::hypot(ahead.pupil.x - 320, ahead.pupil.y - 240) < 1e-9);
  CHECK(std::hypot(ahead.apex.x - 320, ahead.apex.y - 240) < 1e-9);
  CHECK(ahead.iris_arcs == 1);
  CHECK(ahead.iris_seen[0].from == 0.0);
  CHECK(ahead.iris_seen[0].to == 360.0);
  // Turned far from the camera, the iris mostly behind the sclera: the rest drawn all the same.
  EyeInImage far;
  REQUIRE(eye_in_image(eye, eye_orientation(fick_direction(60, 0), 0.0), far));
  CHECK((std::isnan(far.iris.major) || far.iris_arcs == 0 || far.iris_seen[0].to - far.iris_seen[0].from < 360));
  CHECK(sphere_grid(far.globe_center, far.turn, far.globe_radius, far.limbus_deg, 180.0, 15.0, 3.0, far.lens).size() > 0);
}

TEST_CASE("the eye model placed by hand through the commands, on synthetic eyes") {
  const fs::path data = fs::temp_directory_path() / ("openiris2-test-by-hand-" + std::to_string(std::random_device{}()));
  Tracker t;
  t.commands().invoke("settings.set", {{"path", "recording.folder"}, {"value", data.string()}});
  // The synthetic cameras' own rig, whatever an earlier test kept for them on this computer.
  for (int c = 0; c < kEyeCount; ++c) t.commands().invoke("rig.reset", {{"camera", c}});
  t.commands().invoke("calibration.set", {{"steps", Json::array({"gaze.eye_model"})}});
  // No glints: the synthetic eyes' glint isn't a cornea's reflection, so placing would start the globe
  // from where it isn't; without them it starts from typical values, as one target places them.
  t.commands().invoke("pipeline.set", {{"eye", {"pupil.centroid.approx", "pupil.centroid"}}});
  const Json list = t.calibration_list();
  bool listed = false;
  for (const auto& p : list["calibrations"]) {
    if (p["name"] != "gaze.eye_model") continue;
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
  t.source()->show_target(true, 0, 0, kFarAway);
  std::this_thread::sleep_for(std::chrono::milliseconds(400));

  // Stopped: nothing changes.
  t.commands().invoke("calibration.start", {{"component", "gaze.eye_model"}, {"procedure", "by_hand"}});
  t.commands().invoke("calibration.stop");
  CHECK(t.calibration_status()["active"] == false);
  CHECK_FALSE(t.models().get("oi/model/eye"));
  // Stopping hides the target: the subject looks at the center again for the frame placed on.
  t.source()->show_target(true, 0, 0, kFarAway);
  std::this_thread::sleep_for(std::chrono::milliseconds(400));

  const Json st = t.commands().invoke("calibration.start", {{"component", "gaze.eye_model"}, {"procedure", "by_hand"}});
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
  const auto m = t.models().get("oi/model/eye");
  REQUIRE(m);
  CHECK(m->source == "by hand");
  // The file: what was placed, and the zero's images beside it.
  const fs::path file = done["result"]["file"].get<std::string>();
  const Json content = read_calibration_file(file);
  CHECK(content["placed"]["zero"] == true);
  REQUIRE(content["images"].size() == 2);
  for (const auto& im : content["images"]) {
    const fs::path png = file.parent_path() / im["file"].get<std::string>();
    REQUIRE(fs::exists(png));
    std::ifstream in(png, std::ios::binary);
    char sig[8] = {};
    in.read(sig, 8);
    CHECK(std::string(sig + 1, 3) == "PNG");
  }
  // Gaze as one target would give it: the synthetic eyes aren't quite the model.
  t.source()->show_target(true, 6.0, -4.0, kFarAway);
  std::this_thread::sleep_for(std::chrono::milliseconds(400));
  const auto s = t.latest_sample();
  REQUIRE(s);
  for (const Eye eye : kEyes) {
    const auto gaze = s->read<out::GazeAngles>(eye);
    REQUIRE(gaze.good());
    CHECK_THAT(gaze->h, WithinAbs(6.0, 0.5));
    CHECK_THAT(gaze->v, WithinAbs(-4.0, 0.5));
    CHECK(gaze->basis == gaze_basis::kByHand);
  }
  // Fitted again from the file: the same model.
  const Json refit = t.commands().invoke("calibration.refit", {{"file", file.string()}});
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

// ---- The iris's true width against the truth (PLUGINS-SPEC 8.13) ----

namespace {

/// The rendered eyes' iris as wide in the image as the truth makes it (11.7 mm at the pupil's pixel
/// size, looking straight ahead): what a step that finds the iris gives (SAM's), for the eye model.
std::array<double, kEyeCount> g_truth_iris_px{};

class TruthIrisStage : public Stage {
 public:
  [[nodiscard]] std::string name() const override { return "test.iris_truth"; }
  void declare(Declarations& d) override {
    d.describe("Iris (the truth's)", "The rendered eyes' iris width", "For tests.", "oi/iris/size from the truth.");
    size_ = d.provide<out::IrisSize>("The truth's width, per eye.");
  }
  void process(ViewContext& v) override {
    const double px = g_truth_iris_px[static_cast<std::size_t>(index(v.eye()))];
    if (px > 0) v.set(size_, {.diameter = px}, Status::Good);
    else v.write(size_, Status::NotMeasured);
  }

 private:
  Out<out::IrisSize> size_;
};

void register_truth_iris() {
  static bool done = false;
  if (done) return;
  done = true;
  StageRegistry::instance().add({"test.iris_truth", "The rendered eyes' iris width, from the truth.",
                                 [] { return std::make_unique<TruthIrisStage>(); }});
}

/// Each eye's gaze at a target, against the truth: the worst error, deg.
double gaze_error(Tracker& t, RenderedEyeSource& source, const Target& at) {
  source.show_target(true, at.h, at.v, 600.0);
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
    const auto gaze = s->read<out::GazeAngles>(eye);
    if (!gaze.good()) continue;  // a blink
    worst = std::max({worst, std::abs(gaze->h - truth->h), std::abs(gaze->v - truth->v)});
  }
  return worst;
}

}  // namespace

TEST_CASE("the iris's width on rendered eyes: a grid with the true width gives the true pupil distance; 10 % wider "
          "against the rig's distances, the eye bigger and farther as their priors split it, the same gaze; a saved run "
          "fitted again uses its own width",
          "[rendered]") {
  register_truth_iris();
  const fs::path data = fs::temp_directory_path() / ("openiris2-test-iris-truth-" + std::to_string(std::random_device{}()));
  Tracker t;
  REQUIRE(t.load_profile("Realistic synthetic eyes, one camera per eye").empty());
  auto set = [&](const std::string& path, const Json& value) {
    t.commands().invoke("settings.set", {{"path", path}, {"value", value}});
  };
  set("recording.folder", data.string());
  set("calibration.gaze.eye_model.settle", 0.4);
  set("calibration.gaze.eye_model.collect", 0.3);
  set("calibration.display.distance", 600.0);
  set("source.rendered.frame_rate", 30.0);  // half the profile's: half the rendering, 9 frames a target
  (void)t.add_step("test.iris_truth");
  INFO(Json(t.plugin_problems()).dump());
  REQUIRE(t.plugin_problems().empty());
  auto* source = dynamic_cast<RenderedEyeSource*>(t.source());
  REQUIRE(source);
  const RenderedEyeParams p = source->params();
  for (const Eye eye : kEyes) {
    const RenderedEyeTruth straight = rendered_eye_truth(p, index(eye), eye, rendered_eye_looking(eye, 0, 0, 0, p));
    g_truth_iris_px[static_cast<std::size_t>(index(eye))] = 11.7 / straight.mm_per_px;
  }
  t.commands().invoke("tracking.start", {{"pacing", "as_fast_as_possible"}});  // in the frames' own time
  REQUIRE(wait_for([&] { return t.stats().live_processed > 30; }, 60.0));
  auto grid = [&] {
    t.commands().invoke("calibration.start", {{"component", "gaze.eye_model"}, {"procedure", "grid"}});
    REQUIRE(wait_for([&] { return t.calibration_status()["active"] == false; }, 120.0));
    INFO(t.calibration_status().dump());
    REQUIRE(t.calibration_status()["result"]["ok"] == true);
    return t.calibration_status()["result"]["file"].get<std::string>();
  };
  auto pupil_distance = [](const Json& eye_model, int e) { return eye_model["values"][e == 0 ? "left" : "right"]["pupil_distance_mm"].get<double>(); };

  // The true width (the rendered eyes': 11.7 mm, the setting's default): the truth's pupil distance,
  // 10.4 mm, and the truth's gaze.
  const std::string run = grid();
  const Json first = t.models().get("oi/model/eye")->to_json();
  std::array<double, kEyeCount> pd{};
  for (int e = 0; e < kEyeCount; ++e) {
    pd[static_cast<std::size_t>(e)] = pupil_distance(first, e);
    INFO("eye " << e);
    CHECK(first["values"][e == 0 ? "left" : "right"]["iris_mm"] == 11.7);
    CHECK_THAT(pd[static_cast<std::size_t>(e)], WithinAbs(10.4, 0.3));  // Le Grand's entrance pupil, the rendered eyes'
  }
  double worst = 0;
  for (const Target at : {Target{6, -4}, Target{-8, 5}}) worst = std::max(worst, gaze_error(t, *source, at));
  CHECK(worst < 0.3);

  // 10 % wider: the same image says the eye is 10 % bigger and 10 % farther, against the rig's
  // distances (the depth's prior, 2 mm): the two split it, the eye bigger by part of the 10 %, and
  // gaze the same.
  t.commands().invoke("models.reset", Json::object());
  set("subject.iris_mm", 11.7 * 1.1);
  (void)grid();
  const Json wider = t.models().get("oi/model/eye")->to_json();
  double worst_wider = 0;
  for (const Target at : {Target{6, -4}, Target{-8, 5}}) worst_wider = std::max(worst_wider, gaze_error(t, *source, at));
  for (int e = 0; e < kEyeCount; ++e) {
    INFO("eye " << e);
    CHECK_THAT(wider["values"][e == 0 ? "left" : "right"]["iris_mm"].get<double>(), WithinAbs(11.7 * 1.1, 1e-9));
    const double bigger = pupil_distance(wider, e) / pd[static_cast<std::size_t>(e)];
    CHECK(bigger > 1.02);
    CHECK(bigger < 1.1);
  }
  CHECK(worst_wider < 0.3);

  // The first run fitted again: its own width (11.7), not today's setting (12.87).
  const Json refit = t.commands().invoke("calibration.refit", {{"file", run}});
  REQUIRE(refit["ok"] == true);
  for (const auto& m : refit["models"]) {
    if (m["id"] != "oi/model/eye") continue;
    for (int e = 0; e < kEyeCount; ++e) {
      CHECK(m["values"][e == 0 ? "left" : "right"]["iris_mm"] == 11.7);
      CHECK_THAT(pupil_distance(m, e), WithinAbs(pd[static_cast<std::size_t>(e)], 1e-6));
    }
  }
  WARN("on rendered eyes, the grid's pupil distance " << pd[0] << ", " << pd[1] << " mm with the true width (truth 10.4), "
       << pupil_distance(wider, 0) << ", " << pupil_distance(wider, 1) << " mm with it 10 % wider; gaze within " << worst
       << "° and " << worst_wider << "° of the truth");
  t.commands().invoke("tracking.stop");
  std::error_code ec;
  fs::remove_all(data, ec);
}

TEST_CASE("rendered eyes: the grid's correction, chosen, against the model alone, between the targets and beyond them",
          "[rendered]") {
  // What a correction on the model's errors at a grid's targets buys and costs: a ±10° grid on the
  // realistic rendered eyes (the pupil seen through the cornea, which the model doesn't include),
  // with no correction, linear and quadratic; then gaze between the targets and beyond them, to 20°.
  register_truth_iris();
  Tracker t;
  REQUIRE(t.load_profile("Realistic synthetic eyes, one camera per eye").empty());
  auto set = [&](const std::string& path, const Json& value) {
    t.commands().invoke("settings.set", {{"path", path}, {"value", value}});
  };
  set("calibration.gaze.eye_model.settle", 0.4);
  set("calibration.gaze.eye_model.collect", 0.3);
  set("calibration.gaze.eye_model.amplitude", 10.0);
  set("calibration.display.distance", 600.0);
  set("source.rendered.frame_rate", 30.0);  // half the profile's: half the rendering, 9 frames a target
  (void)t.add_step("test.iris_truth");
  REQUIRE(t.plugin_problems().empty());
  auto* source = dynamic_cast<RenderedEyeSource*>(t.source());
  REQUIRE(source);
  const RenderedEyeParams p = source->params();
  for (const Eye eye : kEyes) {
    const RenderedEyeTruth straight = rendered_eye_truth(p, index(eye), eye, rendered_eye_looking(eye, 0, 0, 0, p));
    g_truth_iris_px[static_cast<std::size_t>(index(eye))] = 11.7 / straight.mm_per_px;
  }
  t.commands().invoke("tracking.start", {{"pacing", "as_fast_as_possible"}});  // in the frames' own time
  REQUIRE(wait_for([&] { return t.stats().live_processed > 30; }, 60.0));
  const std::vector<Target> between{{5, 5}, {-5, 5}, {5, -5}, {-5, -5}, {0, 7}, {7, 0}, {0, -7}, {-7, 0}};
  const std::vector<Target> beyond{{15, 0}, {-15, 0}, {20, 0}, {-20, 0}, {0, 15}, {0, -15}, {15, 12}, {-15, -12}};
  struct Errors {
    double targets = 0;  // at the targets, the worse eye: the model's own, or with the correction
    double between = 0, beyond = 0;
  };
  auto measure = [&](const std::string& correction) {
    t.commands().invoke("models.reset", Json::object());
    set("calibration.gaze.eye_model.correction", correction);
    t.commands().invoke("calibration.start", {{"component", "gaze.eye_model"}, {"procedure", "grid"}});
    REQUIRE(wait_for([&] { return t.calibration_status()["active"] == false; }, 120.0));
    INFO(t.calibration_status().dump());
    REQUIRE(t.calibration_status()["result"]["ok"] == true);
    const auto fitted = t.models().get(correction == "none" ? "oi/model/eye" : "oi/model/gaze_correction");
    REQUIRE(fitted);
    Errors out;
    for (const char* eye : {"left", "right"}) out.targets = std::max(out.targets, fitted->quality["error_deg"][eye].get<double>());
    for (const Target& at : between) out.between = std::max(out.between, gaze_error(t, *source, at));
    for (const Target& at : beyond) out.beyond = std::max(out.beyond, gaze_error(t, *source, at));
    return out;
  };
  const Errors model = measure("none");
  const Errors linear = measure("linear");
  const Errors quadratic = measure("quadratic");
  WARN("a ±10° grid on the rendered eyes, the worse eye's h or v error: at the targets (RMS) the model alone "
       << model.targets << "°, linear " << linear.targets << "°, quadratic " << quadratic.targets
       << "°; between them (worst) " << model.between << "°, " << linear.between << "°, " << quadratic.between
       << "°; beyond, to 20° (worst) " << model.beyond << "°, " << linear.beyond << "°, " << quadratic.beyond << "°");
  // Measured 2026-11-21, the worse eye: at the targets 0.134° (the model), 0.115° (linear), 0.077°
  // (quadratic); between them 0.21°, 0.25°, 0.31°; beyond, to 20°, 0.23°, 0.31°, 0.44°. The
  // correction looks better where it was fitted and is worse everywhere else: on these eyes the
  // model's errors are small and the correction fits the targets' noise. On real eyes, whose errors
  // the model may miss more, it can do better; the model's own error is always reported beside it.
  CHECK(model.between < 0.5);
  CHECK(model.beyond < 1.5);
  t.commands().invoke("tracking.stop");
}

