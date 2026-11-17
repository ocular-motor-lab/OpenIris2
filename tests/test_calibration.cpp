// Calibration (PLUGINS-SPEC 8): procedures, models and calibrated data, end to end on synthetic
// eyes that look at the targets they're shown.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <random>
#include <sstream>
#include <thread>

#include "openiris/calibration.hpp"
#include "openiris/head_angles.hpp"
#include "openiris/clock.hpp"
#include "openiris/plugin_catalog.hpp"
#include "openiris/rig.hpp"
#include "openiris/synthetic.hpp"
#include "openiris/tracker.hpp"

using namespace oi;

namespace {

double time_scale() {
  const char* s = std::getenv("OI_TEST_TIME_SCALE");
  return s ? std::max(1.0, std::atof(s)) : 1.0;
}

bool wait_for(const std::function<bool()>& done, double seconds) {
  const double end = now() + seconds * time_scale();
  while (now() < end) {
    if (done()) return true;
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  return done();
}

}  // namespace

TEST_CASE("grid targets: center first, then rows from the top, spanning the amplitude") {
  const auto t = grid_targets(3, 10);
  REQUIRE(t.size() == 9);
  CHECK(t[0].h == 0);
  CHECK(t[0].v == 0);
  CHECK(t[1].h == -10);
  CHECK(t[1].v == 10);
  CHECK(t[8].h == 10);
  CHECK(t[8].v == -10);
  CHECK(grid_targets(5, 12).size() == 25);
}

TEST_CASE("targets are Fick angles: drawn where that line of sight meets the screen, and back (PLUGINS-SPEC 8.3)") {
  using Catch::Matchers::WithinAbs;
  constexpr double kPi = 3.14159265358979323846, d = 600;
  double x = 0, y = 0;
  // Straight across and straight up: the plain tangents.
  REQUIRE(fick_to_screen(15, 0, d, x, y));
  CHECK_THAT(x, WithinAbs(d * std::tan(15 * kPi / 180), 1e-9));
  CHECK_THAT(y, WithinAbs(0, 1e-9));
  REQUIRE(fick_to_screen(0, 15, d, x, y));
  CHECK_THAT(x, WithinAbs(0, 1e-9));
  CHECK_THAT(y, WithinAbs(d * std::tan(15 * kPi / 180), 1e-9));
  // A corner: the vertical is the Fick elevation, so the target sits higher than straight up's,
  // by 1 / cos h (3.5 % at 15°: 5.7 mm at 600 mm).
  REQUIRE(fick_to_screen(15, 15, d, x, y));
  CHECK_THAT(x, WithinAbs(d * std::tan(15 * kPi / 180), 1e-9));
  CHECK_THAT(y, WithinAbs(d * std::tan(15 * kPi / 180) / std::cos(15 * kPi / 180), 1e-9));
  // That point's line of sight is 15° up from the horizontal plane: the Fick elevation, asin of
  // the direction's up component.
  const double up = y / std::sqrt(x * x + y * y + d * d);
  CHECK_THAT(std::asin(up) * 180 / kPi, WithinAbs(15, 1e-9));
  // And back, everywhere a target goes.
  for (double h : {-30.0, -12.5, 0.0, 7.0, 25.0}) {
    for (double v : {-20.0, -3.0, 0.0, 9.5, 20.0}) {
      REQUIRE(fick_to_screen(h, v, d, x, y));
      double h2 = 0, v2 = 0;
      screen_to_fick(x, y, d, h2, v2);
      CHECK_THAT(h2, WithinAbs(h, 1e-9));
      CHECK_THAT(v2, WithinAbs(v, 1e-9));
    }
  }
  CHECK_FALSE(fick_to_screen(95, 0, d, x, y));  // behind the subject
}

TEST_CASE("the model store replaces, clears and counts versions") {
  ModelStore store;
  const auto v0 = store.version();
  store.set({"oi/model/gaze_pupil", "fitted", "test", kNaN, "", {{"a", 1}}, {}});
  CHECK(store.version() > v0);
  REQUIRE(store.get("oi/model/gaze_pupil"));
  CHECK(store.get("oi/model/gaze_pupil")->values["a"] == 1);
  store.set({"oi/model/gaze_pupil", "fitted", "test", kNaN, "", {{"a", 2}}, {}});
  CHECK(store.get("oi/model/gaze_pupil")->values["a"] == 2);
  CHECK(store.all().size() == 1);
  store.clear("oi/model/gaze_pupil");
  CHECK_FALSE(store.get("oi/model/gaze_pupil"));
}

TEST_CASE("calibration plugins describe their procedures in the catalog") {
  Tracker t;  // registers the built-in plugins
  const auto gaze = describe_plugins("gaze.pupil");
  REQUIRE(gaze.size() == 1);
  CHECK(gaze[0]["kind"] == "calibration");
  REQUIRE(gaze[0].contains("procedures"));
  CHECK(gaze[0]["procedures"][0]["outputs"][0]["id"] == "oi/model/gaze_pupil");
  bool reads_model = false;
  for (const auto& i : gaze[0]["inputs"]) reads_model = reads_model || i["id"] == "oi/model/gaze_pupil";
  CHECK(reads_model);
}

TEST_CASE("a procedure needs tracking, and a plugin in use") {
  Tracker t;
  REQUIRE_THROWS_AS(t.commands().invoke("calibration.start", {{"plugin", "gaze.eye_model"}}), CommandError);
  t.commands().invoke("calibration.set", {{"plugins", Json::array()}});
  t.set_analysis(Json::array({"blinks.status"}));  // no gaze calibration: no saccades (PLUGINS-SPEC 7)
  t.commands().invoke("tracking.start");
  REQUIRE_THROWS_AS(t.commands().invoke("calibration.start", {{"plugin", "gaze.eye_model"}}), CommandError);
  t.commands().invoke("tracking.stop");
}

TEST_CASE("a 9-point gaze calibration on synthetic eyes gives gaze in degrees") {
  Tracker t;
  t.commands().invoke("calibration.set", {{"plugins", Json::array({"gaze.pupil"})}});
  // Short phases, so the test is quick: the synthetic subject gets to a target in 0.15 s.
  t.commands().invoke("settings.set", {{"path", "calibration.gaze.pupil.settle"}, {"value", 0.3}});
  t.commands().invoke("settings.set", {{"path", "calibration.gaze.pupil.collect"}, {"value", 0.25}});
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 100; }, 5.0));

  // Uncalibrated: no gaze.
  {
    const auto s = t.latest_sample();
    REQUIRE(s);
    CHECK_FALSE(s->read<out::GazeAngles>(Eye::Left).good());
  }

  const Json started = t.commands().invoke("calibration.start", {{"plugin", "gaze.pupil"}, {"procedure", "grid"}});
  CHECK(started["active"] == true);
  CHECK(started["targets"] == 9);
  REQUIRE(wait_for([&] { return t.calibration_status()["active"] == false; }, 20.0));
  const Json result = t.calibration_status()["result"];
  INFO(result.dump());
  REQUIRE(result["ok"] == true);

  const auto model = t.models().get("oi/model/gaze_pupil");
  REQUIRE(model);
  CHECK(model->source == "fitted");
  CHECK(!model->wall_time.empty());
  for (const char* eye : {"left", "right"}) {
    INFO(eye);
    // On targets left out of the fit: small but not zero.
    CHECK(model->quality[std::string(eye) + "_left_out_deg"].get<double>() < 0.3);
  }

  // The subject now looks somewhere new: the calibrated gaze says where.
  t.source()->show_target(true, 6.0, -4.0, kFarAway);
  std::this_thread::sleep_for(std::chrono::milliseconds(400));
  const auto s = t.latest_sample();
  REQUIRE(s);
  for (int e = 0; e < kEyeCount; ++e) {
    INFO("eye " << e);
    const auto gaze = s->read<out::GazeAngles>(kEyes[static_cast<std::size_t>(e)]);
    REQUIRE(gaze.good());
    CHECK_THAT(gaze->h, Catch::Matchers::WithinAbs(6.0, 0.5));
    CHECK_THAT(gaze->v, Catch::Matchers::WithinAbs(-4.0, 0.5));
  }
  // The same calibration gives both eyes together and the vergence (PLUGINS-SPEC 20): the
  // synthetic eyes look at the same point, so they don't converge.
  const auto both = s->read<out::GazeConjugateAngles>();
  REQUIRE(both.good());
  CHECK_THAT(both->h, Catch::Matchers::WithinAbs(6.0, 0.5));
  CHECK_THAT(both->v, Catch::Matchers::WithinAbs(-4.0, 0.5));
  const auto vergence = s->read<out::GazeVergence>();
  REQUIRE(vergence.good());
  CHECK_THAT(vergence->h, Catch::Matchers::WithinAbs(0.0, 0.5));
  CHECK_THAT(vergence->v, Catch::Matchers::WithinAbs(0.0, 0.5));
  CHECK(std::isnan(vergence->t));  // no torsion measured
  CHECK(s->read<out::GazeConjugateScreenPoint>().good());

  // Forgetting the model stops the calibrated data.
  t.commands().invoke("models.reset", {{"id", "oi/model/gaze_pupil"}});
  CHECK_FALSE(t.models().get("oi/model/gaze_pupil"));
  t.commands().invoke("tracking.stop");
}

TEST_CASE("both eyes together and the vergence, from a calibration's per-eye gaze") {
  // PLUGINS-SPEC 20: what every per-eye calibration gives, through BothEyesGaze.
  Settings settings;
  Declarations d(settings, "calibration.test.", "test", 0);
  BothEyesGaze both;
  both.declare(d, true);
  const auto layout = SampleLayout::build({d.take()}, {Eye::Left, Eye::Right});
  using G = BothEyesGaze::EyeGaze;
  {
    // Converging 4 deg, the left eye 1 deg higher, the tops of the eyes turned 2 deg toward each
    // other (the left eye clockwise, the right counterclockwise, as the subject sees them).
    auto s = SampleBlock::make(layout);
    both.write(*s, {G{.status = Status::Good, .h = 3, .v = 1.5, .torsion = 1, .x = 30, .y = 10},
                    G{.status = Status::Good, .h = -1, .v = 0.5, .torsion = -1, .x = -10, .y = 6}});
    const auto c = s->read<out::GazeConjugateAngles>();
    REQUIRE(c.good());
    CHECK(c->h == 1.0);
    CHECK(c->v == 1.0);
    const auto v = s->read<out::GazeVergence>();
    REQUIRE(v.good());
    CHECK(v->h == 4.0);  // left minus right: converging is positive
    CHECK(v->v == 1.0);  // the left eye higher is positive
    CHECK(v->t == 2.0);  // incyclovergence is positive
    const auto p = s->read<out::GazeConjugateScreenPoint>();
    REQUIRE(p.good());
    CHECK(p->point.x == 10.0);
    CHECK(p->point.y == 8.0);
  }
  {
    // The left eye lost (a blink): both together is the right eye's, no vergence.
    auto s = SampleBlock::make(layout);
    both.write(*s, {G{.status = Status::NoPupil}, G{.status = Status::Good, .h = -1, .v = 0.5, .x = -10, .y = 6}});
    REQUIRE(s->read<out::GazeConjugateAngles>().good());
    CHECK(s->read<out::GazeConjugateAngles>()->h == -1.0);
    CHECK(s->read<out::GazeConjugateScreenPoint>()->point.x == -10.0);
    CHECK(s->read<out::GazeVergence>().status() == Status::NoPupil);
  }
  {
    // Torsion in one eye only: h and v vergence, no torsional.
    auto s = SampleBlock::make(layout);
    both.write(*s, {G{.status = Status::Good, .h = 1, .v = 0, .torsion = 3}, G{.status = Status::Good, .h = 0, .v = 0}});
    REQUIRE(s->read<out::GazeVergence>().good());
    CHECK(std::isnan(s->read<out::GazeVergence>()->t));
    CHECK_FALSE(s->read<out::GazeConjugateScreenPoint>().good());  // no screen points given
  }
  {
    // Neither eye: nothing.
    auto s = SampleBlock::make(layout);
    both.write(*s, {G{.status = Status::NotMeasured}, G{.status = Status::NoPupil}});
    CHECK_FALSE(s->read<out::GazeConjugateAngles>().good());
    CHECK_FALSE(s->read<out::GazeVergence>().good());
  }
}

TEST_CASE("the eye model is the default calibration") {
  Tracker t;
  CHECK(t.calibration_config().size() == 1);
  CHECK(t.calibration_config()[0]["step"] == "gaze.eye_model");
}

TEST_CASE("a procedure can be stopped, and nothing is fitted") {
  Tracker t;
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 50; }, 5.0));
  t.commands().invoke("calibration.start", {{"plugin", "gaze.eye_model"}, {"procedure", "grid"}});
  REQUIRE(wait_for([&] { return t.calibration_status().value("phase", "") != "waiting"; }, 5.0));
  const Json stopped = t.commands().invoke("calibration.stop");
  CHECK(stopped["active"] == false);
  CHECK(stopped["result"]["message"] == "stopped");
  CHECK_FALSE(t.models().get("oi/model/eye"));
  t.commands().invoke("tracking.stop");
}

namespace {

Quaternion head_q(double yaw, double pitch, double roll) { return quaternion_from_euler_zyx(head_euler_from_ypr(yaw, pitch, roll)); }

/// head.pose declared after a test step that provides what it reads (PLUGINS-SPEC 8.12 part 3).
struct HeadPoseBench {
  Settings settings;
  CalibrationPluginPtr plugin;
  Out<out::HeadTrackerPose> tracker;
  Out<out::HeadCameraPose> camera;
  Out<out::HeadMoved> moved;
  Out<out::GazeDirection> gaze;
  SampleLayoutPtr layout;
  ModelStore models;

  explicit HeadPoseBench(bool cameras_on_head) {
    register_builtin_calibrations();
    plugin = CalibrationRegistry::instance().create("head.pose");
    for (const int c : {0, 1}) {
      declare_camera_rig(settings, c);
      CameraRig rig;
      rig.head_fixed = cameras_on_head;
      set_camera_rig(settings, c, rig, ChangeOrigin::Code);
    }
    Declarations given(settings, "test.", "test.given", 0);
    tracker = given.provide<out::HeadTrackerPose>();
    camera = given.provide<out::HeadCameraPose>();
    moved = given.provide<out::HeadMoved>();
    gaze = given.provide<out::GazeDirection>();
    Declarations pose(settings, "calibration.head.pose.", "head.pose", 1);
    plugin->declare(pose);
    layout = SampleLayout::build({given.take(), pose.take()}, {Eye::Left, Eye::Right});
  }
  [[nodiscard]] std::unique_ptr<SampleBlock> blank() const {
    auto b = SampleBlock::make(layout);
    b->info.views[0].camera = 0;
    b->info.views[1].camera = 1;
    return b;
  }
  [[nodiscard]] std::unique_ptr<SampleBlock> with_tracker(double yaw, double pitch, double roll, Vec3 at) const {
    auto b = blank();
    auto& o = b->write(tracker, 0, Status::Good);
    o.quaternion = head_q(yaw, pitch, roll);
    o.euler = head_euler_from_ypr(yaw, pitch, roll);
    o.position = at;
    return b;
  }
};

}  // namespace

TEST_CASE("head pose: a tracker's heading zeroed by a gaze calibration's one target, gravity's up kept") {
  HeadPoseBench bench(true);
  auto& plugin = *bench.plugin;
  CHECK(plugin.joins("gaze.eye_model", "one_point"));
  CHECK(plugin.joins("gaze.pupil", "one_point"));
  CHECK_FALSE(plugin.joins("gaze.eye_model", "grid"));
  CHECK(plugin.procedures(*bench.settings.snapshot()).empty());  // no procedure of its own
  std::vector<TaggedSample> samples(20);
  // No tracker: nothing to take, and the run stays the gaze calibration's alone.
  for (auto& t : samples) t.sample = bench.blank();
  CHECK_FALSE(plugin.fit("one_point", samples, bench.models, *bench.settings.snapshot()).ok);
  // At rest: turned 40° right, 5° chin down, right ear 2° down, somewhere in the tracker's space.
  for (auto& t : samples) t.sample = bench.with_tracker(40, -5, 2, {.x = 100, .y = 50, .z = 20});
  auto r = plugin.fit("one_point", samples, bench.models, *bench.settings.snapshot());
  REQUIRE(r.ok);
  REQUIRE(r.models.size() == 1);
  CHECK(r.models[0].id == "oi/model/head");
  CHECK_THAT(r.models[0].values["yaw_deg"].get<double>(), Catch::Matchers::WithinAbs(-40, 1e-9));  // right-hand: + left
  for (auto& m : r.models) bench.models.set(m);
  // Then turned 50° right, 10 mm along the tracker's x: in the world, 10° right of the heading at
  // rest; pitch and roll still from gravity; the move turned into the head's axes at rest.
  auto s = bench.with_tracker(50, -5, 2, {.x = 110, .y = 50, .z = 20});
  s->write(bench.gaze, 0, Status::Good).direction = {.x = 1, .y = 0, .z = 0};  // the left eye straight ahead in the head
  plugin.apply(*s, bench.models, *bench.settings.snapshot());
  const auto o = s->read<out::HeadOrientation>();
  const auto p = s->read<out::HeadPosition>();
  REQUIRE(o.good());
  REQUIRE(p.good());
  double yaw = 0, pitch = 0, roll = 0;
  ypr_from_head_euler(o->euler, yaw, pitch, roll);
  CHECK_THAT(yaw, Catch::Matchers::WithinAbs(10, 1e-9));
  CHECK_THAT(pitch, Catch::Matchers::WithinAbs(-5, 1e-9));
  CHECK_THAT(roll, Catch::Matchers::WithinAbs(2, 1e-9));
  constexpr double kRad = 3.14159265358979323846 / 180;
  CHECK_THAT(p->position.x, Catch::Matchers::WithinAbs(10 * std::cos(40 * kRad), 1e-9));
  CHECK_THAT(p->position.y, Catch::Matchers::WithinAbs(10 * std::sin(40 * kRad), 1e-9));
  CHECK_THAT(p->position.z, Catch::Matchers::WithinAbs(0, 1e-9));
  // Gaze in the world, the cameras on the head: the head's orientation times the eye's.
  const auto world = s->read<out::GazeWorld>(Eye::Left);
  REQUIRE(world.good());
  CHECK_THAT(world->h, Catch::Matchers::WithinAbs(10, 1e-9));
  CHECK_THAT(world->v, Catch::Matchers::WithinAbs(-5, 1e-9));
  CHECK_FALSE(s->read<out::GazeWorld>(Eye::Right).good());  // no gaze for that eye
}

TEST_CASE("head pose: a webcam's view of the face, through where the rig says the camera is") {
  HeadPoseBench bench(false);
  CameraRig webcam;  // in front of the subject, 600 mm away, 15° below, facing the face
  webcam.head_fixed = false;
  webcam.mirror = false;
  webcam.distance = 600;
  webcam.elevation = -15;
  set_camera_rig(bench.settings, 0, webcam, ChangeOrigin::Code);
  auto s = bench.blank();
  auto& c = s->write(bench.camera, 0, Status::Good);
  c.euler = head_euler_from_ypr(0, 0, 0);  // facing the camera
  c.quaternion = head_q(0, 0, 0);
  c.position = head_position_from_camera(0, 0, 600);  // on its axis, 600 mm away
  c.camera = 0;
  bench.plugin->apply(*s, bench.models, *bench.settings.snapshot());
  const auto o = s->read<out::HeadOrientation>();
  const auto p = s->read<out::HeadPosition>();
  REQUIRE(o.good());
  REQUIRE(p.good());
  double yaw = 0, pitch = 0, roll = 0;
  ypr_from_head_euler(o->euler, yaw, pitch, roll);
  INFO("yaw " << yaw << " pitch " << pitch << " roll " << roll << "; at " << p->position.x << ", " << p->position.y
              << ", " << p->position.z);
  // Facing a camera 15° below: chin 15° down (the camera aims 10.4 mm in front of the head: 0.3°).
  CHECK_THAT(yaw, Catch::Matchers::WithinAbs(0, 1e-9));
  CHECK_THAT(pitch, Catch::Matchers::WithinAbs(-15, 0.5));
  CHECK_THAT(roll, Catch::Matchers::WithinAbs(0, 1e-9));
  CHECK(std::hypot(p->position.x, p->position.y, p->position.z) < 12.0);
  CHECK_FALSE(s->read<out::GazeWorld>(Eye::Left).good());  // the cameras on the world: not given
}

TEST_CASE("head pose: in a chin rest, from where the eye models found the head and how far it has moved") {
  HeadPoseBench bench(false);
  auto s = bench.blank();
  bench.plugin->apply(*s, bench.models, *bench.settings.snapshot());
  CHECK_FALSE(s->read<out::HeadOrientation>().good());  // no eye model yet: not measured
  Model eye;
  eye.id = "oi/model/eye";
  eye.values = {{"head", {{"left_mm", 2.0}, {"up_mm", -1.0}, {"roll_deg", 3.0}, {"eye_distance_mm", 62.0}}}};
  bench.models.set(eye);
  s = bench.blank();
  bench.plugin->apply(*s, bench.models, *bench.settings.snapshot());
  auto o = s->read<out::HeadOrientation>();
  auto p = s->read<out::HeadPosition>();
  REQUIRE(o.good());
  CHECK_THAT(p->position.y, Catch::Matchers::WithinAbs(2, 1e-12));
  CHECK_THAT(p->position.z, Catch::Matchers::WithinAbs(-1, 1e-12));
  CHECK_THAT(o->euler.x, Catch::Matchers::WithinAbs(3, 1e-9));
  // Then moved since (oi/head/moved, the head and not the cameras): added; held while not measured.
  s = bench.blank();
  s->set(bench.moved, 0, {.left = 0.5, .up = 0.2, .roll = 1.0, .moved = 1.0, .what = 0, .range = 0}, Status::Good);
  bench.plugin->apply(*s, bench.models, *bench.settings.snapshot());
  p = s->read<out::HeadPosition>();
  o = s->read<out::HeadOrientation>();
  CHECK_THAT(p->position.y, Catch::Matchers::WithinAbs(2.5, 1e-12));
  CHECK_THAT(p->position.z, Catch::Matchers::WithinAbs(-0.8, 1e-12));
  CHECK_THAT(o->euler.x, Catch::Matchers::WithinAbs(4, 1e-9));
  s = bench.blank();
  bench.plugin->apply(*s, bench.models, *bench.settings.snapshot());
  CHECK_THAT(s->read<out::HeadPosition>()->position.y, Catch::Matchers::WithinAbs(2.5, 1e-12));
  // Cameras on the head and no tracker (goggles): the head isn't measured.
  HeadPoseBench goggles(true);
  goggles.models.set(eye);
  s = goggles.blank();
  goggles.plugin->apply(*s, goggles.models, *goggles.settings.snapshot());
  CHECK_FALSE(s->read<out::HeadOrientation>().good());
}

TEST_CASE("gaze.pupil before a grid: one target places an average eye's map (PLUGINS-SPEC 8.8)") {
  Tracker t;
  t.commands().invoke("calibration.set", {{"plugins", Json::array({"gaze.pupil"})}});
  // The synthetic eyes' rig: 150 px per unit sine of an average eye (10.4 mm): 0.0693 mm per pixel.
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 100; }, 5.0));
  // No grid yet: one target is enough.
  const Json list = t.calibration_list();
  for (const auto& p : list["plugins"]) {
    for (const auto& proc : p["procedures"]) CHECK(proc["ready"] == true);
  }
  t.commands().invoke("calibration.start", {{"plugin", "gaze.pupil"}, {"procedure", "one_point"}});
  REQUIRE(wait_for([&] { return t.calibration_status()["active"] == false; }, 10.0));
  INFO(t.calibration_status().dump());
  REQUIRE(t.calibration_status()["result"]["ok"] == true);
  const auto model = t.models().get("oi/model/gaze_pupil");
  REQUIRE(model);
  CHECK(model->values["default"] == true);
  CHECK(model->values["drift"].empty());  // nothing to compare with yet
  // The truth: where the synthetic eyes look.
  for (const auto& [h, v] : std::vector<std::pair<double, double>>{{6.0, -4.0}, {-8.0, 5.0}}) {
    t.source()->show_target(true, h, v, kFarAway);
    std::this_thread::sleep_for(std::chrono::milliseconds(400));
    const auto s = t.latest_sample();
    REQUIRE(s);
    for (int e = 0; e < kEyeCount; ++e) {
      INFO("eye " << e << " looking at " << h << ", " << v);
      const auto gaze = s->read<out::GazeAngles>(kEyes[static_cast<std::size_t>(e)]);
      REQUIRE(gaze.good());
      CHECK_THAT(gaze->h, Catch::Matchers::WithinAbs(h, 0.3));
      CHECK_THAT(gaze->v, Catch::Matchers::WithinAbs(v, 0.3));
      CHECK(gaze->basis == gaze_basis::kAverage);  // said in the data (PLUGINS-SPEC 8.8)
    }
    const auto both = s->read<out::GazeConjugateAngles>();
    REQUIRE(both.good());
    CHECK(both->basis == gaze_basis::kAverage);
  }
  // And in the data file: the word, in its column next to h and v.
  const std::filesystem::path data =
      std::filesystem::temp_directory_path() / ("openiris2-test-basis-" + std::to_string(std::random_device{}()));
  t.settings().set("recording.folder", data.string());
  const std::string folder = t.commands().invoke("recording.start", {{"name", "basis"}}).at("folder").get<std::string>();
  REQUIRE(wait_for([&] { return t.stats().recorder.framesets_written > 50; }, 5.0));
  t.commands().invoke("recording.stop");
  t.commands().invoke("tracking.stop");
  std::ifstream in(std::filesystem::path(folder) / "basis_samples.tsv");
  std::string header, row;
  REQUIRE(std::getline(in, header));
  REQUIRE(std::getline(in, row));
  auto cells = [](const std::string& line) {
    std::vector<std::string> out;
    std::stringstream ss(line);
    std::string cell;
    while (std::getline(ss, cell, '\t')) out.push_back(cell);
    return out;
  };
  const auto names = cells(header), values = cells(row);
  for (const char* column : {"left_gaze_angles_basis", "right_gaze_angles_basis", "gaze_conjugate_angles_basis"}) {
    INFO(column);
    const auto it = std::find(names.begin(), names.end(), column);
    REQUIRE(it != names.end());
    const auto i = static_cast<std::size_t>(it - names.begin());
    REQUIRE(i < values.size());
    CHECK(values[i] == "average");
  }
  std::error_code ec;
  std::filesystem::remove_all(data, ec);
}

namespace {
// A calibration that gives one gaze for both eyes, as a webcam network's does (gaze.embedding),
// fixed: for the traces' test.
class JointGazeForTest : public CalibrationPlugin {
 public:
  [[nodiscard]] std::string name() const override { return "test.both_eyes"; }
  void declare(Declarations& d) override {
    d.describe("Both eyes (test)", "For tests", "One gaze for both eyes (tests).", "Writes 3°, -2°.");
    out_ = d.provide<out::GazeConjugateAngles>();
  }
  [[nodiscard]] std::vector<ProcedureInfo> procedures(const SettingsSnapshot&) const override { return {}; }
  FitResult fit(const std::string&, const std::vector<TaggedSample>&, const ModelStore&, const SettingsSnapshot&) override {
    return {};
  }
  void apply(SampleBlock& s, const ModelStore&, const SettingsSnapshot&) override {
    auto& g = s.write(out_, 0, Status::Good);
    g.h = 3;
    g.v = -2;
  }

 private:
  Out<out::GazeConjugateAngles> out_;
};
}  // namespace

TEST_CASE("the traces carry the gaze for both eyes, for the Calibrate tab's plot") {
  CalibrationRegistry::instance().add({"test.both_eyes", "One gaze for both eyes (tests).", [] { return std::make_unique<JointGazeForTest>(); }});
  Tracker t;
  t.settings().set("source.synthetic.frame_rate", 500.0);
  t.set_calibration(Json::array({"test.both_eyes"}));
  REQUIRE(t.plugin_problems().empty());
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 50; }, 5.0));
  const auto traces = t.trace_since(-1e300, 200);
  t.commands().invoke("tracking.stop");
  const auto at = std::find(traces.names.begin(), traces.names.end(), "gaze_conjugate_angles_h");
  REQUIRE(at != traces.names.end());
  const auto& h = traces.columns[static_cast<std::size_t>(at - traces.names.begin())];
  REQUIRE_FALSE(h.empty());
  CHECK(h.back() == 3.0f);
}

TEST_CASE("the gaze basis: how each sample's gaze was made, its values as the definitions list them (PLUGINS-SPEC 8.8)") {
  using namespace gaze_basis;
  GazeRange grid;  // a ±10° grid
  grid.add(-10, -10);
  grid.add(10, 10);
  CHECK(grid.to_json() == Json{{"h", {-10.0, 10.0}}, {"v", {-10.0, 10.0}}});
  CHECK(GazeRange::from_json(grid.to_json()).h_max == 10);
  const GazeRange none;
  CHECK(none.to_json().is_null());
  CHECK(of(true, false, 0, 0, none) == kAverage);
  CHECK(of(true, true, 30, 0, grid) == kAverage);  // an average eye has no range
  CHECK(of(false, false, 10.9, -10.9, grid) == kFitted);
  CHECK(of(false, false, 11.1, 0, grid) == kFittedOutside);
  CHECK(of(false, false, 0, -11.1, grid) == kFittedOutside);
  CHECK(of(false, true, 0, 0, grid) == kFallback);
  CHECK(of(false, true, 0, 20, grid) == kFallbackOutside);
  CHECK(of(false, false, 40, 40, none) == kFitted);  // no range recorded: never outside
  CHECK(of(false, false, 5, 5, grid, true) == kTaught);  // fitted to another tracker's gaze
  CHECK(of(false, false, 12, 0, grid, true) == kTaughtOutside);
  // An eye's own targets are lopsided (PLUGINS-SPEC 8.12): the left eye's on a ±10° grid at 600 mm
  // go from about −7° to +13°: outside at −8.5° already, not at +13.5°.
  GazeRange left;
  left.add(-7.06, -10);
  left.add(12.89, 10);
  CHECK(of(false, false, -8.5, 0, left) == kFittedOutside);
  CHECK(of(false, false, 13.5, 0, left) == kFitted);
  // The constants are the definitions' values, in order, for each eye and both together.
  for (const OutputDef* def : {&out::GazeAngles::def(), &out::GazeConjugateAngles::def()}) {
    INFO(def->id);
    const FieldDef* basis = nullptr;
    for (const auto& f : def->fields) {
      if (f.id == "basis") basis = &f;
    }
    REQUIRE(basis);
    REQUIRE(basis->values.size() == 8);
    CHECK(basis->values[kFitted] == "fitted");
    CHECK(basis->values[kFittedOutside] == "fitted, outside");
    CHECK(basis->values[kFallback] == "fallback");
    CHECK(basis->values[kFallbackOutside] == "fallback, outside");
    CHECK(basis->values[kTaught] == "taught");
    CHECK(basis->values[kTaughtOutside] == "taught, outside");
    CHECK(basis->values[kAverage] == "average");
    CHECK(basis->values[kByHand] == "by hand");
  }
}
