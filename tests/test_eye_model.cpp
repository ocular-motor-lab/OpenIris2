// The eye model (PLUGINS-SPEC 8.5): its geometry, its fits on eyes made by the same geometry, and
// end to end on synthetic eyes that look at the targets they're shown.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <chrono>
#include <cmath>
#include <functional>
#include <random>
#include <set>
#include <thread>

#include "openiris/calibration.hpp"
#include "openiris/clock.hpp"
#include "openiris/eye_model.hpp"
#include "openiris/rig.hpp"
#include "openiris/plugin_catalog.hpp"
#include "openiris/tracker.hpp"

using namespace oi;
using Catch::Matchers::WithinAbs;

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

TEST_CASE("a grid fits the eye and the camera, corrects what's left, and one target re-places it") {
  for (const bool glints : {false, true}) {
    INFO((glints ? "pupil-to-glint vector" : "pupil"));
    Bench bench;
    bench.settings.set("calibration.gaze.eye_model.use_glints", glints);
    for (const char* path : {"rig.camera0.elevation", "rig.camera1.elevation"}) bench.settings.set(path, -15.0);  // roughly where it is
    // Not a typical eye, a camera below and to the side, and a pixel size the settings don't know.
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
    t.source()->show_target(true, h, v);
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
  // Beyond the grid's ±10° by more than 1°: the model extrapolates, and the data says so.
  t.source()->show_target(true, 14, 0);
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
  t.source()->show_target(true, 6.0, -4.0);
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
