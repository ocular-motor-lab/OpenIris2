// The eye model (PLUGINS-SPEC 8.5): its geometry, its fits on eyes made by the same geometry, and
// end to end on synthetic eyes that look at the targets they're shown.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <functional>
#include <random>
#include <set>
#include <thread>
#include <tuple>

#include "openiris/calibration.hpp"
#include "openiris/calibration_file.hpp"
#include "openiris/clock.hpp"
#include "openiris/eye_model.hpp"
#include "openiris/rig.hpp"
#include "openiris/sample_codec.hpp"
#include "openiris/plugin_catalog.hpp"
#include "openiris/tracker.hpp"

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

/// A vector turned by a quaternion.
Vec3 rotate(const Quaternion& q, const Vec3& v) {
  // v' = v + 2w (u × v) + 2 u × (u × v), u = (x, y, z)
  const double cx = q.y * v.z - q.z * v.y, cy = q.z * v.x - q.x * v.z, cz = q.x * v.y - q.y * v.x;
  const double dx = q.y * cz - q.z * cy, dy = q.z * cx - q.x * cz, dz = q.x * cy - q.y * cx;
  return {.x = v.x + 2 * (q.w * cx + dx), .y = v.y + 2 * (q.w * cy + dy), .z = v.z + 2 * (q.w * cz + dz)};
}

/// The eye model on its own: a pupil (and glints) before it, two eyes.
struct Bench {
  Settings settings;
  CalibrationPluginPtr plugin;
  Out<out::PupilCenter> center;
  Out<out::Glints> glints;
  Out<out::IrisSize> iris;
  double iris_px = 0;  // the iris's width in the samples; 0: not measured
  std::shared_ptr<const SampleLayout> layout;
  ModelStore models;

  Bench() {
    register_builtin_calibrations();
    plugin = CalibrationRegistry::instance().create("gaze.eye_model");
    REQUIRE(plugin);
    Declarations stage(settings, "test.", "test.pupil", 0);
    center = stage.provide<out::PupilCenter>();
    glints = stage.provide<out::Glints>();
    iris = stage.provide<out::IrisSize>();
    Declarations eye(settings, "calibration.gaze.eye_model.", "gaze.eye_model", 1);
    plugin->declare(eye);
    layout = SampleLayout::build({stage.take(), eye.take()}, {Eye::Left, Eye::Right});
    // A camera on each eye (0 left, 1 right): the rig's defaults, at 0.07 mm per pixel.
    for (int c = 0; c < kEyeCount; ++c) {
      declare_camera_rig(settings, c);
      CameraRig rig;
      rig.focal_length = rig.focal_length_for(0.07);
      set_camera_rig(settings, c, rig, ChangeOrigin::Code);
    }
  }

  /// A sample with each eye's pupil at (x, y), and a glint at (gx, gy).
  [[nodiscard]] std::shared_ptr<SampleBlock> sample(const std::array<std::array<double, 2>, 2>& pupil, double gx = 100,
                                                    double gy = 80) const {
    auto b = SampleBlock::make(layout);
    for (int e = 0; e < kEyeCount; ++e) {
      const int view = layout->view_of(static_cast<Eye>(e));
      b->info.views[static_cast<std::size_t>(view)].tracked = true;
      b->info.views[static_cast<std::size_t>(view)].camera = e;
      b->write(center, view, Status::Good).center = {pupil[static_cast<std::size_t>(e)][0],
                                                     pupil[static_cast<std::size_t>(e)][1]};
      auto& g = b->write(glints, view, Status::Good);
      g.glints.count = 1;
      g.glints.items[0].position = {gx, gy};
      if (iris_px > 0) b->set(iris, view, {.diameter = iris_px}, Status::Good);
    }
    return b;
  }

  FitResult fit(const std::string& procedure, const std::vector<TaggedSample>& samples) {
    auto r = plugin->fit(procedure, samples, models, *settings.snapshot());
    if (r.ok) {
      for (auto& m : r.models) models.set(m);
    }
    return r;
  }

  /// Gaze for a sample, per eye.
  std::array<Output<out::GazeAngles>, 2> gaze(SampleBlock& s) {
    plugin->apply(s, models, *settings.snapshot());
    return {s.read<out::GazeAngles>(Eye::Left), s.read<out::GazeAngles>(Eye::Right)};
  }
};

/// Two eyes, each with its own geometry: where each pupil (or pupil-to-glint vector) is when they
/// look at (h, v).
struct Subject {
  std::array<EyeGeometry, 2> eyes;
  bool glints = false;
  double gx = 100, gy = 80;  // the glint, when the pupil-to-glint vector is the input

  [[nodiscard]] std::array<std::array<double, 2>, 2> pupils(double h, double v) const {
    std::array<std::array<double, 2>, 2> p{};
    for (std::size_t e = 0; e < 2; ++e) {
      REQUIRE(eye_project(eyes[e], h, v, p[e][0], p[e][1]));
      if (glints) {
        p[e][0] += gx;
        p[e][1] += gy;
      }
    }
    return p;
  }

  [[nodiscard]] std::vector<TaggedSample> look_at(const Bench& bench, const std::vector<Target>& targets) const {
    std::vector<TaggedSample> out;
    for (std::size_t k = 0; k < targets.size(); ++k) {
      for (int i = 0; i < 5; ++i) {
        out.push_back({static_cast<int>(k), targets[k], bench.sample(pupils(targets[k].h, targets[k].v), gx, gy)});
        out.back().eyes = {targets[k], targets[k]};  // each eye looks along the target's line (far away)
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
  CHECK_THAT(x, WithinAbs(160 + 150 * std::sin(10 * 3.14159265358979323846 / 180), 1e-9));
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

TEST_CASE("one target places a typical eye: exact when the eye is typical") {
  Bench bench;
  // The settings' starting values: 0.07 mm per pixel, the camera straight ahead, through a mirror.
  Subject typical;
  for (std::size_t e = 0; e < 2; ++e) {
    typical.eyes[e].center_x = 150 + 20.0 * static_cast<double>(e);
    typical.eyes[e].center_y = 110;
    typical.eyes[e].gain = EyePopulation::pupil_distance_mm / 0.07;
    typical.eyes[e].kappa_h = e == 0 ? EyePopulation::kappa_nasal_deg : -EyePopulation::kappa_nasal_deg;
  }
  // No model: no gaze.
  auto s = bench.sample(typical.pupils(0, 0));
  CHECK_FALSE(bench.gaze(*s)[0].good());

  const auto r = bench.fit("one_point", typical.look_at(bench, {{0, 0}}));
  INFO(r.message);
  REQUIRE(r.ok);
  s = bench.sample(typical.pupils(12, -7));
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
  CHECK_THAT(ori->euler.x, WithinAbs(0, 1e-12));
}

TEST_CASE("one target with the iris's width: the eye's size in the image from the iris") {
  // A typical eye with smaller pixels than the setting says (0.05 mm/px, not 0.07).
  Subject typical;
  for (std::size_t e = 0; e < 2; ++e) {
    typical.eyes[e].center_x = 160;
    typical.eyes[e].center_y = 120;
    typical.eyes[e].gain = EyePopulation::pupil_distance_mm / 0.05;
    typical.eyes[e].kappa_h = e == 0 ? EyePopulation::kappa_nasal_deg : -EyePopulation::kappa_nasal_deg;
  }
  for (const bool iris : {false, true}) {
    INFO((iris ? "with" : "without") << " the iris's width");
    Bench bench;
    bench.iris_px = iris ? 11.7 / 0.05 : 0;  // a typical iris
    const auto r = bench.fit("one_point", typical.look_at(bench, {{0, 0}}));
    INFO(r.message);
    REQUIRE(r.ok);
    CHECK((r.message.find("from the iris") != std::string::npos) == iris);
    auto s = bench.sample(typical.pupils(15, 8));
    const auto gaze = bench.gaze(*s);
    REQUIRE(gaze[0].good());
    if (iris) {
      CHECK_THAT(gaze[0]->h, WithinAbs(15, 1e-6));
      CHECK_THAT(gaze[0]->v, WithinAbs(8, 1e-6));
    } else {
      CHECK(std::abs(gaze[0]->h - 15) > 4);  // the eye taken for 40% bigger than it is
    }
  }
}

TEST_CASE("a grid fits the eye, the camera where the rig says, corrects what's left, and one target re-places it") {
  for (const bool glints : {false, true}) {
    INFO((glints ? "pupil-to-glint vector" : "pupil"));
    Bench bench;
    bench.settings.set("calibration.gaze.eye_model.use_glints", glints);
    // Not a typical eye, a camera below and to the side, and a pixel size the settings don't know. The
    // cameras are where the rig says: the grid takes their direction from it (PLUGINS-SPEC 8.12).
    for (const auto& [c, az, el, roll] : {std::tuple{0, 9.0, -21.0, 4.0}, std::tuple{1, -7.0, -19.0, -3.0}}) {
      const std::string p = camera_rig_prefix(c);
      bench.settings.set(p + "azimuth", az);
      bench.settings.set(p + "elevation", el);
      bench.settings.set(p + "roll", roll);
    }
    Subject subject;
    subject.glints = glints;
    const double mm_per_px = 0.062;
    const double radius = (11.3 - (glints ? EyePopulation::cornea_offset_mm : 0.0));
    subject.eyes[0] = {.center_x = 140, .center_y = 130, .gain = radius / mm_per_px,
                       .camera = {.azimuth = 9, .elevation = -21, .roll = 4}, .kappa_h = 4.1, .kappa_v = 1.2};
    subject.eyes[1] = {.center_x = 175, .center_y = 125, .gain = radius / mm_per_px,
                       .camera = {.azimuth = -7, .elevation = -19, .roll = -3}, .kappa_h = -5.6, .kappa_v = 0.4};

    const auto r = bench.fit("grid", subject.look_at(bench, grid_targets(3, 15)));
    INFO(r.message);
    REQUIRE(r.ok);
    const auto correction = bench.models.get("oi/model/gaze_correction");
    REQUIRE(correction);
    for (const char* eye : {"left", "right"}) {
      INFO(eye);
      CHECK(correction->quality["model_error_deg"][eye].get<double>() < 0.1);
      CHECK(correction->quality["error_deg"][eye].get<double>() < 0.05);
    }
    auto check = [&](double gx, double gy) {
      for (const auto& [h, v] : std::vector<std::pair<double, double>>{{7, -3}, {-12, 9}, {4, 13}}) {
        INFO(h << ", " << v);
        Subject moved = subject;
        moved.gx = gx;
        moved.gy = gy;
        auto s = bench.sample(moved.pupils(h, v), gx, gy);
        for (const auto& g : bench.gaze(*s)) {
          REQUIRE(g.good());
          CHECK_THAT(g->h, WithinAbs(h, 0.1));
          CHECK_THAT(g->v, WithinAbs(v, 0.1));
        }
      }
    };
    check(100, 80);

    // The camera moves relative to the head (a headset slipping): everything shifts in the image.
    Subject slipped = subject;
    for (auto& e : slipped.eyes) {
      e.center_x += 12;
      e.center_y -= 7;
    }
    if (glints) {
      // The glints move with the eye: the pupil-to-glint vector doesn't change.
      check(112, 73);
    } else {
      // One target puts the model back where the eye is, keeping what the grid fitted.
      const auto again = bench.fit("one_point", slipped.look_at(bench, {{0, 0}}));
      REQUIRE(again.ok);
      CHECK(bench.models.get("oi/model/gaze_correction") == correction);
      subject = slipped;
      check(100, 80);
    }
  }
}

TEST_CASE("the eye model on synthetic eyes: one target, then a grid") {
  Tracker t;
  t.commands().invoke("calibration.set", {{"plugins", Json::array({"gaze.eye_model"})}});
  // The synthetic eyes' rig gives the pixel size: 150 px per unit sine of a typical eye.
  CHECK_THAT(camera_rig(*t.settings().snapshot(), 0).mm_per_px(), WithinAbs(10.4 / 150, 1e-9));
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

  t.commands().invoke("calibration.start", {{"plugin", "gaze.eye_model"}, {"procedure", "one_point"}});
  REQUIRE(wait_for([&] { return t.calibration_status()["active"] == false; }, 10.0));
  INFO(t.calibration_status().dump());
  REQUIRE(t.calibration_status()["result"]["ok"] == true);
  // Typical values only: the synthetic eye isn't quite a sphere seen from the front (its
  // camera is tilted), so roughly right; the data says it's an average eye.
  look(6, -4, 0.5);
  CHECK(t.latest_sample()->read<out::GazeAngles>(Eye::Left)->basis == gaze_basis::kAverage);

  const Json started = t.commands().invoke("calibration.start", {{"plugin", "gaze.eye_model"}, {"procedure", "grid"}});
  CHECK(started["targets"] == 9);
  REQUIRE(wait_for([&] { return t.calibration_status()["active"] == false; }, 20.0));
  INFO(t.calibration_status().dump());
  REQUIRE(t.calibration_status()["result"]["ok"] == true);
  const auto correction = t.models().get("oi/model/gaze_correction");
  REQUIRE(correction);
  for (const char* eye : {"left", "right"}) {
    INFO(eye);
    CHECK(correction->quality["error_deg"][eye].get<double>() < 0.3);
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
  t.commands().invoke("calibration.start", {{"plugin", "gaze.eye_model"}, {"procedure", "one_point"}});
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

TEST_CASE("the iris's width typed in: the eye model gets the pixel size from it, on synthetic eyes") {
  Tracker t;
  t.commands().invoke("pipeline.add", {{"plugin", "iris.manual"}});
  t.commands().invoke("calibration.set", {{"plugins", Json::array({"gaze.eye_model"})}});
  REQUIRE(t.plugin_problems().empty());
  // A wrong pixel size; synthetic eyes turn the pupil 150 px per unit sine, a typical eye (10.4 mm)
  // at 0.0693 mm/px, where a typical iris (11.7 mm) is 168.8 px wide.
  const CameraRig rig = camera_rig(*t.settings().snapshot(), 0);
  for (const char* path : {"rig.camera0.focal_length", "rig.camera1.focal_length"}) {
    t.commands().invoke("settings.set", {{"path", path}, {"value", rig.focal_length_for(0.1)}});
  }
  t.commands().invoke("settings.set", {{"path", "pipeline.iris.manual.diameter.left"}, {"value", 11.7 / (10.4 / 150)}});
  t.commands().invoke("settings.set", {{"path", "pipeline.iris.manual.diameter.right"}, {"value", 11.7 / (10.4 / 150)}});
  t.commands().invoke("settings.set", {{"path", "calibration.gaze.eye_model.settle"}, {"value", 0.3}});
  t.commands().invoke("settings.set", {{"path", "calibration.gaze.eye_model.collect"}, {"value", 0.25}});
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 100; }, 5.0));
  {
    const auto s = t.latest_sample();
    REQUIRE(s);
    const auto iris = s->read<out::IrisSize>(Eye::Left);
    REQUIRE(iris.good());
    CHECK_THAT(iris->diameter, WithinAbs(11.7 / (10.4 / 150), 1e-9));
  }
  t.commands().invoke("calibration.start", {{"plugin", "gaze.eye_model"}, {"procedure", "one_point"}});
  REQUIRE(wait_for([&] { return t.calibration_status()["active"] == false; }, 10.0));
  INFO(t.calibration_status().dump());
  REQUIRE(t.calibration_status()["result"]["ok"] == true);
  t.source()->show_target(true, 6.0, -4.0, kFarAway);
  std::this_thread::sleep_for(std::chrono::milliseconds(400));
  const auto s = t.latest_sample();
  REQUIRE(s);
  for (int e = 0; e < kEyeCount; ++e) {
    INFO("eye " << e);
    const auto gaze = s->read<out::GazeAngles>(kEyes[static_cast<std::size_t>(e)]);
    REQUIRE(gaze.good());
    CHECK_THAT(gaze->h, WithinAbs(6.0, 0.5));
    CHECK_THAT(gaze->v, WithinAbs(-4.0, 0.5));
  }
  // Not set for an eye: not measured.
  t.commands().invoke("settings.set", {{"path", "pipeline.iris.manual.diameter.right"}, {"value", 0.0}});
  std::this_thread::sleep_for(std::chrono::milliseconds(100));
  CHECK(t.latest_sample()->read<out::IrisSize>(Eye::Right).status() == Status::NotMeasured);
  t.commands().invoke("tracking.stop");
}

TEST_CASE("the eye model lists its settings, so the interface shows them") {
  Tracker t;
  const auto plugin = describe_plugins("gaze.eye_model");
  REQUIRE(plugin.size() == 1);
  std::set<std::string> paths;
  for (const auto& st : plugin[0]["settings"]) paths.insert(st.value("path", ""));
  CHECK(paths.count("view.iris_mm"));  // the subject's; the camera's place and lens are the rig's
  CHECK_FALSE(paths.count("view.mm_per_px"));
  const auto iris = describe_plugins("iris.manual");
  REQUIRE(iris.size() == 1);
  // It works on any view: it doesn't need a step that finds the eye regions (a face stage's views).
  for (const auto& in : iris[0]["inputs"]) CHECK(in["id"] != "views");
}

// ---- The eye model placed by hand (PLUGINS-SPEC 8.8.1) ----

namespace {

/// The 3D eye model placed by hand (its Calibrate by hand) and applying it: a pupil and a glint
/// before it, two eyes, a camera on each.
struct HandBench {
  Settings settings;
  CalibrationPluginPtr model;
  Out<out::PupilCenter> center;
  Out<out::Glints> glints;
  Out<out::IrisSize> iris;
  std::shared_ptr<const SampleLayout> layout;
  ModelStore models;

  HandBench() {
    register_builtin_calibrations();
    model = CalibrationRegistry::instance().create("gaze.eye_model");
    REQUIRE(model);
    Declarations stage(settings, "test.", "test.pupil", 0);
    center = stage.provide<out::PupilCenter>();
    glints = stage.provide<out::Glints>();
    iris = stage.provide<out::IrisSize>();
    Declarations m(settings, "calibration.gaze.eye_model.", "gaze.eye_model", 1);
    model->declare(m);
    layout = SampleLayout::build({stage.take(), m.take()}, {Eye::Left, Eye::Right});
    // A camera on each eye (0 left, 1 right): the rig's defaults (straight ahead, through a
    // mirror), at 0.07 mm per pixel.
    for (int c = 0; c < kEyeCount; ++c) {
      declare_camera_rig(settings, c);
      CameraRig rig;
      rig.focal_length = rig.focal_length_for(0.07);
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
    auto r = model->fit("by_hand", {TaggedSample{0, Target{}, frame, placed}}, models, *settings.snapshot());
    if (r.ok) {
      for (auto& m : r.models) models.set(m);
      for (const auto& id : r.cleared) models.clear(id);
    }
    return r;
  }

  /// Gaze for a sample, per eye, from the model in effect.
  std::array<Output<out::GazeAngles>, 2> gaze(SampleBlock& s) {
    model->apply(s, models, *settings.snapshot());
    return {s.read<out::GazeAngles>(Eye::Left), s.read<out::GazeAngles>(Eye::Right)};
  }
};

/// Two typical eyes, 0.07 mm per pixel; the camera seen from them where `camera` says.
std::array<EyeGeometry, 2> typical_eyes(EyeCamera camera = {}) {
  std::array<EyeGeometry, 2> eyes{};
  for (std::size_t e = 0; e < 2; ++e) {
    eyes[e].center_x = 150 + 20.0 * static_cast<double>(e);
    eyes[e].center_y = 110;
    eyes[e].gain = EyePopulation::pupil_distance_mm / 0.07;
    eyes[e].camera = camera;
    eyes[e].kappa_h = e == 0 ? EyePopulation::kappa_nasal_deg : -EyePopulation::kappa_nasal_deg;
  }
  return eyes;
}

std::array<std::array<double, 2>, 2> pupils_of(const std::array<EyeGeometry, 2>& eyes, double h, double v) {
  std::array<std::array<double, 2>, 2> p{};
  for (std::size_t e = 0; e < 2; ++e) REQUIRE(eye_project(eyes[e], h, v, p[e][0], p[e][1]));
  return p;
}

/// What a hand would place for these eyes: their centers and size, typical kappa.
Json placement_of(const std::array<EyeGeometry, 2>& eyes, bool zero = false) {
  Json placed = {{"zero", zero}};
  for (std::size_t e = 0; e < 2; ++e) {
    placed[e == 0 ? "left" : "right"] = {{"center", {eyes[e].center_x, eyes[e].center_y}},
                                         {"mm_per_px", EyePopulation::pupil_distance_mm / eyes[e].gain},
                                         {"pupil_distance_mm", EyePopulation::pupil_distance_mm},
                                         {"kappa_deg", {eyes[e].kappa_h, eyes[e].kappa_v}}};
  }
  return placed;
}

}  // namespace

TEST_CASE("the eye model placed by hand: exact when the globe is put where it is (PLUGINS-SPEC 8.8.1)") {
  HandBench bench;
  const auto eyes = typical_eyes();
  // Placed on a frame where the eye looks somewhere unknown, not at a target.
  const auto r = bench.place(placement_of(eyes), bench.sample(pupils_of(eyes, 8, 3)));
  INFO(r.message);
  REQUIRE(r.ok);
  CHECK(r.message.find("left looking 8.0° right, 3.0° up on its frame") != std::string::npos);
  const auto m = bench.models.get("oi/model/eye");
  REQUIRE(m);
  CHECK(m->source == "by hand");
  CHECK(m->values["left"]["placed"] == Json::array({"center", "scale", "pupil_distance", "kappa"}));
  CHECK(m->values["left"]["fitted"].empty());
  auto s = bench.sample(pupils_of(eyes, 12, -7));
  const auto gaze = bench.gaze(*s);
  for (const auto& g : gaze) {
    REQUIRE(g.good());
    CHECK_THAT(g->h, WithinAbs(12, 1e-6));
    CHECK_THAT(g->v, WithinAbs(-7, 1e-6));
    CHECK(g->basis == gaze_basis::kByHand);  // no grid has checked it
  }
  // Torsion reads the same model (eye_geometry_from_model).
  EyeGeometry g;
  double mm = 0;
  bool vector = true;
  REQUIRE(eye_geometry_from_model(m->values["left"], g, mm, vector));
  CHECK_FALSE(vector);
  CHECK_THAT(g.center_x, WithinAbs(150, 1e-12));
  CHECK_THAT(mm, WithinAbs(0.07, 1e-12));
}

TEST_CASE("the eye model placed by hand: where placing starts") {
  HandBench bench;
  const auto eyes = typical_eyes();
  const auto frame_at = [&](double h, double v, bool glints) {
    const auto p = pupils_of(eyes, h, v);
    std::array<std::array<double, 2>, 2> g{{{kNaN, kNaN}, {kNaN, kNaN}}};
    if (glints) {
      // A light at the camera: its glint is where the cornea's center is in the image, 5.7 mm
      // along the pupil's axis.
      for (std::size_t e = 0; e < 2; ++e) {
        const double k = EyePopulation::cornea_offset_mm / EyePopulation::pupil_distance_mm;
        g[e] = {eyes[e].center_x + k * (p[e][0] - eyes[e].center_x), eyes[e].center_y + k * (p[e][1] - eyes[e].center_y)};
      }
    }
    return TaggedSample{0, Target{}, bench.sample(p, g), Json()};
  };
  const auto snap = bench.settings.snapshot();
  // Nothing in effect, no glints: typical values, as if the eye looked straight ahead.
  Json w = bench.model->placing("by_hand", frame_at(0, 0, false), bench.models, *snap);
  REQUIRE(w["eyes"].contains("left"));
  CHECK(w["eyes"]["left"]["from"] == "typical values, the eye looking straight ahead");
  CHECK_THAT(w["eyes"]["left"]["start"]["center"][0].get<double>(), WithinAbs(150, 1e-6));
  CHECK_THAT(w["eyes"]["left"]["start"]["mm_per_px"].get<double>(), WithinAbs(0.07, 1e-9));
  CHECK(w["eyes"]["left"]["pupil"].is_array());
  // With glints: the cornea's center at them, the globe at the typical ratio beyond: exact for a
  // typical eye, wherever it looks.
  w = bench.model->placing("by_hand", frame_at(14, -9, true), bench.models, *snap);
  CHECK(w["eyes"]["right"]["from"] == "the glints (a light at the camera taken: the rig has none)");
  CHECK_THAT(w["eyes"]["right"]["start"]["center"][0].get<double>(), WithinAbs(170, 1e-6));
  CHECK_THAT(w["eyes"]["right"]["start"]["center"][1].get<double>(), WithinAbs(110, 1e-6));
  CHECK(w["eyes"]["right"]["glints"].size() == 1);
  // A placement by hand in effect: the next starts from it.
  Json placed = placement_of(eyes);
  placed["left"]["center"] = {140, 100};
  REQUIRE(bench.place(placed, bench.sample(pupils_of(eyes, 0, 0))).ok);
  w = bench.model->placing("by_hand", frame_at(5, 5, true), bench.models, *snap);
  CHECK(w["eyes"]["left"]["from"] == "the placement in effect");
  CHECK_THAT(w["eyes"]["left"]["start"]["center"][0].get<double>(), WithinAbs(140, 1e-9));
}

TEST_CASE("the eye model placed by hand with the zero: the camera's direction from that frame") {
  HandBench bench;
  // The camera isn't where the rig says (straight ahead): 20° below the eye and 5° to its right.
  const auto eyes = typical_eyes({.azimuth = 5, .elevation = -20});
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
    CHECK_THAT(m->values["left"]["camera"]["azimuth"].get<double>(), WithinAbs(5, 1e-6));
    CHECK_THAT(m->values["left"]["camera"]["elevation"].get<double>(), WithinAbs(-20, 1e-6));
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
  const auto eyes = typical_eyes();
  auto frame = bench.sample(pupils_of(eyes, 10, 0));
  SECTION("nothing placed") { CHECK_FALSE(bench.place(Json(), frame).ok); }
  SECTION("the pupil beyond the globe") {
    Json placed = placement_of(eyes);
    placed["left"]["center"] = {150 + 200, 110};  // 200 px from the pupil: the pupil's sphere is 149 px
    placed.erase("right");
    const auto r = bench.place(placed, frame);
    CHECK_FALSE(r.ok);
    CHECK(r.message.find("farther from the globe's center") != std::string::npos);
  }
  SECTION("a pupil's distance no eye has") {
    Json placed = placement_of(eyes);
    placed["left"]["pupil_distance_mm"] = 3.0;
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
  const auto eyes = typical_eyes();
  Json placed = placement_of(eyes);
  placed["left"]["center"] = {160, 110};  // 10 px off: about 3.9° at 0.07 mm per pixel
  REQUIRE(bench.place(placed, bench.sample(pupils_of(eyes, 4, 4))).ok);
  // The 3D eye model's one target: the subject looks at the center.
  std::vector<TaggedSample> look;
  for (int i = 0; i < 5; ++i) {
    look.push_back({0, Target{0, 0}, bench.sample(pupils_of(eyes, 0, 0))});
    look.back().eyes = {Target{0, 0}, Target{0, 0}};  // each eye straight ahead (far away)
  }
  auto r = bench.model->fit("one_point", look, bench.models, *bench.settings.snapshot());
  INFO(r.message);
  REQUIRE(r.ok);
  for (auto& m : r.models) bench.models.set(m);
  const auto m = bench.models.get("oi/model/eye");
  CHECK(m->values["left"].contains("placed"));  // what the hand set stays, and says so
  CHECK(m->values["left"]["fitted"] == Json::array({"center"}));
  CHECK_THAT(m->values["left"]["center_px"]["x"].get<double>(), WithinAbs(150, 1e-6));
  REQUIRE(m->values["drift"].size() == 2);
  CHECK_THAT(m->quality["drift_deg"]["left"].get<double>(), WithinAbs(std::asin(10 * 0.07 / 10.4) * 180 / 3.14159265358979, 0.2));
  CHECK(m->quality["drift_deg"]["right"].get<double>() < 1e-6);
  auto s = bench.sample(pupils_of(eyes, -9, 6));
  const auto gaze = bench.gaze(*s);
  REQUIRE(gaze[0].good());
  CHECK_THAT(gaze[0]->h, WithinAbs(-9, 1e-6));
  CHECK(gaze[0]->basis == gaze_basis::kByHand);
}

TEST_CASE("the eye model drawn for placing it: the iris's ellipse and the globe") {
  // Le Grand's eye with an 11.7 mm iris, the rendered eyes': the limbus 10.86 mm in front of the
  // center of rotation, the sclera 12.34 mm around it.
  const EyeOutline o = eye_outline(11.7);
  CHECK_THAT(o.limbus_depth_mm, WithinAbs(10.859, 1e-3));
  CHECK_THAT(o.globe_radius_mm, WithinAbs(12.335, 1e-3));
  // Looking at the camera: the pupil on the center, the iris a circle.
  EyeDrawing d = eye_drawing(100, 80, 0.05, 10.4, 100, 80, 11.7);
  REQUIRE(d.valid);
  CHECK_THAT(d.limbus_major, WithinAbs(5.85 / 0.05, 1e-9));
  CHECK_THAT(d.limbus_minor, WithinAbs(d.limbus_major, 1e-9));
  CHECK_THAT(d.globe_r, WithinAbs(12.335 / 0.05, 0.05));
  // Turned 30° to the image's right: narrower along the turn by cos 30°, the cornea and the limbus
  // on the axis.
  const double off = 10.4 * 0.5 / 0.05;
  d = eye_drawing(100, 80, 0.05, 10.4, 100 + off, 80, 11.7);
  REQUIRE(d.valid);
  CHECK_THAT(d.turned_deg, WithinAbs(30, 1e-9));
  CHECK_THAT(d.limbus_minor / d.limbus_major, WithinAbs(std::cos(30 * 3.14159265358979 / 180), 1e-9));
  CHECK_THAT(d.limbus_x, WithinAbs(100 + off * o.limbus_depth_mm / 10.4, 1e-9));
  CHECK_THAT(d.cornea_x, WithinAbs(100 + off * 5.7 / 10.4, 1e-9));
  CHECK_THAT(std::cos(d.limbus_angle), WithinAbs(0, 1e-9));  // the major axis up and down
  // The pupil beyond the pupil's sphere: no eye puts it there.
  CHECK_FALSE(eye_drawing(100, 80, 0.05, 10.4, 100 + 300, 80, 11.7).valid);
}

TEST_CASE("the eye model placed by hand through the commands, on synthetic eyes") {
  const fs::path data = fs::temp_directory_path() / ("openiris2-test-by-hand-" + std::to_string(std::random_device{}()));
  Tracker t;
  t.commands().invoke("settings.set", {{"path", "recording.folder"}, {"value", data.string()}});
  // The synthetic cameras' own rig, whatever an earlier test kept for them on this computer.
  for (int c = 0; c < kEyeCount; ++c) t.commands().invoke("rig.reset", {{"camera", c}});
  t.commands().invoke("calibration.set", {{"plugins", Json::array({"gaze.eye_model"})}});
  // No glints: the synthetic eyes' glint isn't a cornea's reflection, so placing would start the globe
  // from where it isn't; without them it starts from typical values, as one target places them.
  t.commands().invoke("pipeline.set", {{"eye", {"pupil.centroid.approx", "pupil.centroid"}}});
  const Json list = t.calibration_list();
  bool listed = false;
  for (const auto& p : list["plugins"]) {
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
  t.commands().invoke("calibration.start", {{"plugin", "gaze.eye_model"}, {"procedure", "by_hand"}});
  t.commands().invoke("calibration.stop");
  CHECK(t.calibration_status()["active"] == false);
  CHECK_FALSE(t.models().get("oi/model/eye"));
  // Stopping hides the target: the subject looks at the center again for the frame placed on.
  t.source()->show_target(true, 0, 0, kFarAway);
  std::this_thread::sleep_for(std::chrono::milliseconds(400));

  const Json st = t.commands().invoke("calibration.start", {{"plugin", "gaze.eye_model"}, {"procedure", "by_hand"}});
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
  CHECK_THAT(refit["models"][0]["values"]["left"]["center_px"]["x"].get<double>(),
             WithinAbs(m->values["left"]["center_px"]["x"].get<double>(), 1e-9));
  CHECK_THROWS(t.commands().invoke("calibration.place", {{"placed", placed}}));  // nothing held now
  t.commands().invoke("tracking.stop");
  std::error_code ec;
  fs::remove_all(data, ec);
}
