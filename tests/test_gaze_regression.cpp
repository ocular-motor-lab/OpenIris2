// gaze.regression (PLUGINS-SPEC 8.6): presets on synthetic eyes in the tracker (the pupil; DPI on
// the DPI synthetic eyes), a drift check, and with stand-in producers: a camera slip isn't gaze
// (the declared invariance), and a missing optional input uses its fallback model.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <chrono>
#include <cmath>
#include <filesystem>
#include <functional>
#include <random>
#include <thread>

#include "openiris/calibration.hpp"
#include "openiris/clock.hpp"
#include "openiris/outputs.hpp"
#include "openiris/tracker.hpp"

using namespace oi;
using Json = nlohmann::json;
using Catch::Matchers::WithinAbs;

namespace {

bool wait_for(const std::function<bool()>& done, double seconds) {
  const double end = now() + seconds;
  while (now() < end) {
    if (done()) return true;
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  return done();
}

void set(Tracker& t, const std::string& path, const Json& value) {
  t.commands().invoke("settings.set", {{"path", path}, {"value", value}});
}

// Runs a procedure to the end and returns its result.
Json run_procedure(Tracker& t, const std::string& procedure) {
  t.commands().invoke("calibration.start", {{"plugin", "gaze.regression"}, {"procedure", procedure}});
  REQUIRE(wait_for([&] { return t.calibration_status()["active"] == false; }, 40.0));
  return t.calibration_status()["result"];
}

}  // namespace

TEST_CASE("gaze.regression, pupil preset: synthetic eyes calibrated in the tracker, then a drift check") {
  Tracker t;
  t.commands().invoke("calibration.set", {{"plugins", Json::array({"gaze.regression"})}});
  set(t, "calibration.gaze.regression.settle", 0.3);
  set(t, "calibration.gaze.regression.collect", 0.25);
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 100; }, 5.0));
  const Json result = run_procedure(t, "grid");
  INFO(result.dump());
  REQUIRE(result["ok"] == true);
  WARN("pupil preset: " << result["message"].get<std::string>());
  const auto model = t.models().get("oi/model/gaze_regression");
  REQUIRE(model);
  for (const char* eye : {"left", "right"}) {
    INFO(eye);
    CHECK(model->quality[std::string(eye) + "_left_out_deg"].get<double>() < 0.5);
    CHECK(model->values["groups"][eye]["variants"].size() == 1);  // the pupil only: no optional input
  }
  CHECK(model->values["inputs"][0]["output"] == "oi/pupil/center");

  t.source()->show_target(true, 6.0, -4.0);
  std::this_thread::sleep_for(std::chrono::milliseconds(400));
  auto s = t.latest_sample();
  REQUIRE(s);
  for (const Eye eye : kEyes) {
    INFO(to_string(eye));
    const auto gaze = s->read<out::GazeAngles>(eye);
    REQUIRE(gaze.good());
    CHECK_THAT(gaze->h, WithinAbs(6.0, 0.5));
    CHECK_THAT(gaze->v, WithinAbs(-4.0, 0.5));
    const auto screen = s->read<out::GazeScreenPoint>(eye);
    REQUIRE(screen.good());
    CHECK_THAT(screen->point.x, WithinAbs(600 * std::tan(gaze->h * 3.14159265358979 / 180), 1e-6));
  }

  // A drift check: one look at the center re-zeroes the map and records how far off it was.
  const Json drift = run_procedure(t, "drift");
  INFO(drift.dump());
  REQUIRE(drift["ok"] == true);
  WARN(drift["message"].get<std::string>());
  const auto after = t.models().get("oi/model/gaze_regression");
  REQUIRE(after);
  REQUIRE(after->values["drift"].size() == 2);  // one per eye
  CHECK(after->values["drift"][0]["error_deg"].get<double>() < 0.5);
  t.commands().invoke("tracking.stop");
}

TEST_CASE("gaze.regression, dpi preset: P4 - P1 on the DPI synthetic eyes") {
  Tracker t;
  REQUIRE(t.load_profile("Synthetic eyes, DPI").empty());
  t.commands().invoke("calibration.set", {{"plugins", Json::array({"gaze.regression"})}});
  set(t, "calibration.gaze.regression.preset", "dpi");  // declared again: it reads dpi/p4_p1 now
  set(t, "calibration.gaze.regression.settle", 0.3);
  set(t, "calibration.gaze.regression.collect", 0.3);
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 100; }, 5.0));
  const Json result = run_procedure(t, "grid");
  INFO(result.dump());
  REQUIRE(result["ok"] == true);
  WARN("dpi preset: " << result["message"].get<std::string>());
  const auto model = t.models().get("oi/model/gaze_regression");
  REQUIRE(model);
  CHECK(model->values["inputs"][0]["output"] == "dpi/p4_p1");
  t.source()->show_target(true, 4.0, -3.0);
  std::this_thread::sleep_for(std::chrono::milliseconds(400));
  const auto s = t.latest_sample();
  REQUIRE(s);
  const auto gaze = s->read<out::GazeAngles>(Eye::Left);
  REQUIRE(gaze.good());
  CHECK_THAT(gaze->h, WithinAbs(4.0, 0.5));
  CHECK_THAT(gaze->v, WithinAbs(-3.0, 0.5));
  t.commands().invoke("tracking.stop");
}

TEST_CASE("gaze.regression: a preset chosen in Settings or by a profile changes what it reads") {
  namespace fs = std::filesystem;
  const fs::path dir = fs::temp_directory_path() / ("openiris2-test-regression-" + std::to_string(std::random_device{}()));
  fs::create_directories(dir);
  auto reads = [](Tracker& t) {
    std::vector<std::string> ids;
    for (const auto& d : t.declarations()) {
      if (d.plugin != "gaze.regression") continue;
      for (const auto& in : d.inputs) ids.push_back(in.def->id);
    }
    return ids;
  };
  {
    Tracker t;
    t.settings().set("profiles.folder", dir.string());
    t.commands().invoke("calibration.set", {{"plugins", Json::array({"gaze.regression"})}});
    CHECK(reads(t) == std::vector<std::string>{"oi/pupil/center"});
    set(t, "calibration.gaze.regression.preset", "pupil and glint");
    CHECK(reads(t) == std::vector<std::string>{"oi/pupil/center", "oi/glints/points"});
    t.save_profile("Regression preset");
  }
  Tracker t;
  t.settings().set("profiles.folder", dir.string());
  REQUIRE(t.load_profile("Regression preset").empty());
  CHECK(reads(t) == std::vector<std::string>{"oi/pupil/center", "oi/glints/points"});
  std::error_code ec;
  fs::remove_all(dir, ec);
}

TEST_CASE("gaze.regression, pupil and glint: a camera slip isn't gaze, and a lost glint falls back") {
  register_builtin_calibrations();
  Settings settings;
  Declarations net(settings, "pipeline.test.", "test.eye", 0);
  const auto pupil = net.provide<out::PupilCenter>();
  const auto glints = net.provide<out::GlintsPoints>();
  auto plugin = CalibrationRegistry::instance().create("gaze.regression");
  REQUIRE(plugin);
  {
    Declarations first(settings, "calibration.gaze.regression.", "gaze.regression", 1);
    plugin->declare(first);  // declares the settings, so the preset can be chosen
  }
  REQUIRE(settings.set("calibration.gaze.regression.preset", std::string("pupil and glint")).empty());
  REQUIRE(settings.set("calibration.gaze.regression.mm_per_px", 0.05).empty());  // 3 mm: 60 px
  Declarations cd(settings, "calibration.gaze.regression.", "gaze.regression", 1);
  plugin->declare(cd);
  const auto layout = SampleLayout::build({net.take(), cd.take()}, {Eye::Left, Eye::Right});
  const auto snap = settings.snapshot();

  // The pupil moves 12 px per degree, P1 5; a slip moves both.
  auto eye = [&](SampleBlock& s, double h, double v, double sx, double sy, bool glint) {
    for (int view = 0; view < 2; ++view) {
      s.set(pupil, view, {.center = {320 + 12 * h + sx, 240 - 12 * v + sy}}, Status::Good, 1.0);
      auto& g = s.write(glints, view, glint ? Status::Good : Status::Failed, 1.0);
      g.glints.count = glint ? 1 : 0;
      g.glints.items[0].position = {330 + 5 * h + sx, 250 - 5 * v + sy};
    }
  };
  const auto procs = plugin->procedures(*snap);
  REQUIRE(procs[0].id == "grid");
  std::vector<TaggedSample> collected;
  for (std::size_t k = 0; k < procs[0].targets.size(); ++k) {
    for (int f = 0; f < 10; ++f) {
      auto s = SampleBlock::make(layout);
      eye(*s, procs[0].targets[k].h, procs[0].targets[k].v, 0, 0, true);
      collected.push_back({static_cast<int>(k), procs[0].targets[k], std::shared_ptr<const SampleBlock>(std::move(s))});
    }
  }
  ModelStore models;
  const FitResult r = plugin->fit("grid", collected, models, *snap);
  INFO(r.message);
  REQUIRE(r.ok);
  WARN("pupil and glint preset: " << r.message);
  REQUIRE(r.models[0].values["invariance"]["applied"] == true);
  REQUIRE(r.models[0].values["groups"]["left"]["variants"].size() == 2);  // with the glint, and without
  models.set(r.models[0]);

  // A 15 px slip, looking at (4, -3): still right.
  auto s = SampleBlock::make(layout);
  eye(*s, 4, -3, 15, -10, true);
  plugin->apply(*s, models, *snap);
  auto gaze = s->read<out::GazeAngles>(Eye::Left);
  REQUIRE(gaze.good());
  CHECK_THAT(gaze->h, WithinAbs(4.0, 0.3));
  CHECK_THAT(gaze->v, WithinAbs(-3.0, 0.3));
  CHECK(s->read<out::GazeAngles>(Eye::Left).header->quality == 1.0f);

  // The glint lost, no slip: the fallback model without it, marked by a lower quality.
  auto lost = SampleBlock::make(layout);
  eye(*lost, 4, -3, 0, 0, false);
  plugin->apply(*lost, models, *snap);
  gaze = lost->read<out::GazeAngles>(Eye::Left);
  REQUIRE(gaze.good());
  CHECK_THAT(gaze->h, WithinAbs(4.0, 0.3));
  CHECK(gaze.header->quality < 1.0f);

  // No pupil (required): no gaze.
  auto none = SampleBlock::make(layout);
  plugin->apply(*none, models, *snap);
  CHECK_FALSE(none->read<out::GazeAngles>(Eye::Left).good());
}
