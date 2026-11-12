// The gaze calibrations by regression (PLUGINS-SPEC 8.6): gaze.pupil on synthetic eyes in the
// tracker, with a drift check; gaze.dpi on the DPI synthetic eyes; and gaze.pupil with stand-in
// producers: a camera slip isn't gaze (the declared invariance), a lost glint uses the fit without
// it, and a profile without glints fits the pupil alone.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <chrono>
#include <cmath>
#include <functional>
#include <thread>

#include "openiris/calibration.hpp"
#include "openiris/clock.hpp"
#include "openiris/outputs.hpp"
#include "openiris/tracker.hpp"

using namespace oi;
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
Json run_procedure(Tracker& t, const std::string& plugin, const std::string& procedure) {
  t.commands().invoke("calibration.start", {{"plugin", plugin}, {"procedure", procedure}});
  REQUIRE(wait_for([&] { return t.calibration_status()["active"] == false; }, 40.0));
  return t.calibration_status()["result"];
}

}  // namespace

TEST_CASE("gaze.pupil: synthetic eyes calibrated in the tracker, then a drift check") {
  Tracker t;
  t.commands().invoke("calibration.set", {{"plugins", Json::array({"gaze.pupil"})}});
  set(t, "calibration.gaze.pupil.settle", 0.3);
  set(t, "calibration.gaze.pupil.collect", 0.25);
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 100; }, 5.0));
  const Json result = run_procedure(t, "gaze.pupil", "grid");
  INFO(result.dump());
  REQUIRE(result["ok"] == true);
  WARN("gaze.pupil: " << result["message"].get<std::string>());
  const auto model = t.models().get("oi/model/gaze_pupil");
  REQUIRE(model);
  for (const char* eye : {"left", "right"}) {
    INFO(eye);
    CHECK(model->quality[std::string(eye) + "_left_out_deg"].get<double>() < 0.5);
    CHECK(model->values["groups"][eye]["variants"].size() == 2);  // with the glint, and without
  }
  CHECK(model->values["inputs"][0]["output"] == "oi/pupil/center");
  CHECK(model->values["inputs"][1]["output"] == "oi/glints");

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
    CHECK(gaze->basis == gaze_basis::kFitted);
    const auto screen = s->read<out::GazeScreenPoint>(eye);
    REQUIRE(screen.good());
    CHECK_THAT(screen->point.x, WithinAbs(600 * std::tan(gaze->h * 3.14159265358979 / 180), 1e-6));
  }

  // A drift check: one look at the center re-zeroes the map and records how far off it was.
  const Json drift = run_procedure(t, "gaze.pupil", "one_point");
  INFO(drift.dump());
  REQUIRE(drift["ok"] == true);
  WARN(drift["message"].get<std::string>());
  const auto after = t.models().get("oi/model/gaze_pupil");
  REQUIRE(after);
  REQUIRE(after->values["drift"].size() == 2);  // one per eye
  CHECK(after->values["drift"][0]["error_deg"].get<double>() < 0.5);
  t.commands().invoke("tracking.stop");
}

TEST_CASE("gaze.dpi: P1 and P4 on the DPI synthetic eyes") {
  Tracker t;
  REQUIRE(t.load_profile("Synthetic eyes, DPI").empty());  // calibrated by gaze.dpi
  REQUIRE(t.plugin_problems().empty());
  set(t, "calibration.gaze.dpi.settle", 0.3);
  set(t, "calibration.gaze.dpi.collect", 0.3);
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 100; }, 5.0));
  const Json result = run_procedure(t, "gaze.dpi", "grid");
  INFO(result.dump());
  REQUIRE(result["ok"] == true);
  WARN("gaze.dpi: " << result["message"].get<std::string>());
  const auto model = t.models().get("oi/model/gaze_dpi");
  REQUIRE(model);
  // P1 and P4 as two points (PLUGINS-SPEC 8.10, decision 13), with the shift rule.
  CHECK(model->values["inputs"][0]["output"] == "dpi/p1");
  CHECK(model->values["inputs"][1]["output"] == "dpi/p4");
  CHECK(model->values["invariance"]["applied"] == true);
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

TEST_CASE("gaze.pupil: a camera slip isn't gaze, a lost glint falls back, and no glint stage fits the pupil alone") {
  register_builtin_calibrations();
  Settings settings;
  Declarations net(settings, "pipeline.test.", "test.eye", 0);
  const auto pupil = net.provide<out::PupilCenter>();
  const auto glints = net.provide<out::Glints>();
  auto plugin = CalibrationRegistry::instance().create("gaze.pupil");
  REQUIRE(plugin);
  Declarations cd(settings, "calibration.gaze.pupil.", "gaze.pupil", 1);
  plugin->declare(cd);
  // 3 mm at 0.05 mm/px, the defaults: copies shifted by 60 px.
  REQUIRE(std::get<double>(settings.snapshot()->value(settings.index_of("calibration.gaze.pupil.invariance"))) == 3.0);
  const auto layout = SampleLayout::build({net.take(), cd.take()}, {Eye::Left, Eye::Right});
  const auto snap = settings.snapshot();

  // The pupil moves 12 px per degree, P1 5; a slip moves both.
  auto eye = [&](SampleBlock& s, double h, double v, double sx, double sy, bool glint) {
    for (int view = 0; view < 2; ++view) {
      s.info.views[static_cast<std::size_t>(view)].tracked = true;  // the camera filmed it this frame
      s.set(pupil, view, {.center = {320 + 12 * h + sx, 240 - 12 * v + sy}}, Status::Good, 1.0);
      auto& g = s.write(glints, view, glint ? Status::Good : Status::Failed, 1.0);
      g.glints.count = glint ? 1 : 0;
      g.glints.items[0].position = {330 + 5 * h + sx, 250 - 5 * v + sy};
    }
  };
  auto procs = plugin->procedures(*snap);
  // The grid (one target comes first in the list).
  std::erase_if(procs, [](const ProcedureInfo& p) { return p.id != "grid"; });
  REQUIRE(procs.size() == 1);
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
  WARN("gaze.pupil with a glint: " << r.message);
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
  CHECK(gaze->basis == gaze_basis::kFitted);  // a grid's model, inside its targets (PLUGINS-SPEC 8.8)

  // The glint lost, no slip: the fallback model without it, marked by a lower quality.
  auto lost = SampleBlock::make(layout);
  eye(*lost, 4, -3, 0, 0, false);
  plugin->apply(*lost, models, *snap);
  gaze = lost->read<out::GazeAngles>(Eye::Left);
  REQUIRE(gaze.good());
  CHECK_THAT(gaze->h, WithinAbs(4.0, 0.3));
  CHECK(gaze.header->quality < 1.0f);
  CHECK(gaze->basis == gaze_basis::kFallback);

  // Beyond the grid's targets (±10°) by more than 1°: outside, with the glint and without.
  auto far = SampleBlock::make(layout);
  eye(*far, 15, 0, 0, 0, true);
  plugin->apply(*far, models, *snap);
  CHECK(far->read<out::GazeAngles>(Eye::Left)->basis == gaze_basis::kFittedOutside);
  auto far_lost = SampleBlock::make(layout);
  eye(*far_lost, 15, 0, 0, 0, false);
  plugin->apply(*far_lost, models, *snap);
  CHECK(far_lost->read<out::GazeAngles>(Eye::Left)->basis == gaze_basis::kFallbackOutside);

  // No pupil (required): no gaze.
  auto none = SampleBlock::make(layout);
  plugin->apply(*none, models, *snap);
  CHECK_FALSE(none->read<out::GazeAngles>(Eye::Left).good());

  // A profile with no glint stage: the pupil alone, one fit, at full quality.
  Settings plain_settings;
  Declarations plain_net(plain_settings, "pipeline.test.", "test.eye", 0);
  const auto plain_pupil = plain_net.provide<out::PupilCenter>();
  auto plain = CalibrationRegistry::instance().create("gaze.pupil");
  Declarations pd(plain_settings, "calibration.gaze.pupil.", "gaze.pupil", 1);
  plain->declare(pd);
  const auto plain_layout = SampleLayout::build({plain_net.take(), pd.take()}, {Eye::Left, Eye::Right});
  const auto plain_snap = plain_settings.snapshot();
  std::vector<TaggedSample> pupil_only;
  for (std::size_t k = 0; k < procs[0].targets.size(); ++k) {
    for (int f = 0; f < 10; ++f) {
      auto p = SampleBlock::make(plain_layout);
      for (int view = 0; view < 2; ++view) {
        p->info.views[static_cast<std::size_t>(view)].tracked = true;
        p->set(plain_pupil, view, {.center = {320 + 12 * procs[0].targets[k].h, 240 - 12 * procs[0].targets[k].v}},
               Status::Good, 1.0);
      }
      pupil_only.push_back({static_cast<int>(k), procs[0].targets[k], std::shared_ptr<const SampleBlock>(std::move(p))});
    }
  }
  ModelStore plain_models;
  const FitResult pr = plain->fit("grid", pupil_only, plain_models, *plain_snap);
  INFO(pr.message);
  REQUIRE(pr.ok);
  REQUIRE(pr.models[0].values["inputs"].size() == 1);
  REQUIRE(pr.models[0].values["groups"]["left"]["variants"].size() == 1);
  plain_models.set(pr.models[0]);
  auto look = SampleBlock::make(plain_layout);
  for (int view = 0; view < 2; ++view) {
    look->info.views[static_cast<std::size_t>(view)].tracked = true;
    look->set(plain_pupil, view, {.center = {320 + 12 * 4.0, 240 + 12 * 3.0}}, Status::Good, 1.0);
  }
  plain->apply(*look, plain_models, *plain_snap);
  gaze = look->read<out::GazeAngles>(Eye::Left);
  REQUIRE(gaze.good());
  CHECK_THAT(gaze->h, WithinAbs(4.0, 0.1));
  CHECK_THAT(gaze->v, WithinAbs(-3.0, 0.1));
  CHECK(gaze.header->quality == 1.0f);
}
