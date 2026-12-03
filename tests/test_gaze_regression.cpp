// The gaze calibrations by regression (PLUGINS-SPEC 8.6): oi.gaze.regression on synthetic eyes in the
// tracker, with a drift check; and oi.gaze.regression with stand-in producers: a camera slip isn't gaze (the
// declared invariance), a lost glint uses the fit without it, and a profile without glints fits the
// pupil alone; and a one-target fit on its own thread beside apply() on the live ones (a fit writes nothing apply() reads).
// (The eye model's P4 option, and the gaze from it, are tested in plugins/dpi/tests/test_dpi_gaze.cpp.)
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <atomic>
#include <chrono>
#include <cmath>
#include <functional>
#include <mutex>
#include <thread>

#include "rig_support.hpp"
#include "openiris/calibration.hpp"
#include "openiris/clock.hpp"
#include "openiris/outputs.hpp"
#include "openiris/simulated_subject.hpp"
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
  t.commands().invoke("calibration.start", {{"component", plugin}, {"procedure", procedure}});
  REQUIRE(wait_for([&] { return t.calibration_status()["active"] == false; }, 40.0));
  return t.calibration_status()["result"];
}

}  // namespace

TEST_CASE("oi.gaze.regression: synthetic eyes calibrated in the tracker, then a drift check", "[slow]") {
  Tracker t;
  test::use_rig_of_source(t);  // the rig is the profile's: this test's source draws with its own
  t.commands().invoke("calibration.set", {{"steps", Json::array({"oi.gaze.regression"})}});
  set(t, "calibration.gaze.regression.settle", 0.3);
  set(t, "calibration.gaze.regression.collect", 0.25);
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 100; }, 5.0));
  const Json result = run_procedure(t, "oi.gaze.regression", "grid");
  INFO(result.dump());
  REQUIRE(result["ok"] == true);
  WARN("oi.gaze.regression: " << result["message"].get<std::string>());
  const auto model = t.models().get("oi/gaze/regression_model");
  REQUIRE(model);
  for (const char* eye : {"left", "right"}) {
    INFO(eye);
    CHECK(model->quality[std::string(eye) + "_left_out_deg"].get<double>() < 0.5);
    CHECK(model->values["groups"][eye]["variants"].size() == 2);  // with the glint, and without
  }
  CHECK(model->values["basis"] == "fitted");  // a grid's model: said once, in the record (PLUGINS-SPEC 8.8)
  CHECK(model->values["inputs"][0]["output"] == "oi/pupil/center");
  CHECK(model->values["inputs"][1]["output"] == "oi/glints");

  t.source()->subject()->look_at({6.0, -4.0}, kFarAway);
  std::this_thread::sleep_for(std::chrono::milliseconds(400));
  auto s = t.latest_sample();
  REQUIRE(s);
  for (const Eye eye : kEyes) {
    INFO(to_string(eye));
    const auto gaze = s->read<out::EyeAngles>(eye);
    REQUIRE(gaze.good());
    CHECK_THAT(gaze->h, WithinAbs(6.0, 0.5));
    CHECK_THAT(gaze->v, WithinAbs(-4.0, 0.5));
    const auto screen = s->read<out::GazeScreenPoint>(eye);
    REQUIRE(screen.good());
    // The Fick angles' line of sight on the screen at its default distance, 600 mm from the cornea's tip (13.5 mm more from the
    // eyes' centers, which the head's frame is built on; PLUGINS-SPEC 8.3), from the eye's
    // place, 31.5 mm to its side (8.12): the eye to the subject's left sees the screen from there.
    const double hr = gaze->h * kRadPerDeg, vr = gaze->v * kRadPerDeg;
    const double side = eye == Eye::Left ? -31.5 : 31.5;  // its x on the screen: right is +x
    const double distance = 600.0 + typical_cornea_tip_mm();
    CHECK_THAT(screen->point.x, WithinAbs(side + distance * std::tan(hr), 1e-6));
    CHECK_THAT(screen->point.y, WithinAbs(distance * std::tan(vr) / std::cos(hr), 1e-6));
  }

  // A drift check: one look at the center re-zeroes the map and records how far off it was.
  const Json drift = run_procedure(t, "oi.gaze.regression", "one_point");
  INFO(drift.dump());
  REQUIRE(drift["ok"] == true);
  WARN(drift["message"].get<std::string>());
  const auto after = t.models().get("oi/gaze/regression_model");
  REQUIRE(after);
  REQUIRE(after->values["drift"].size() == 2);  // one per eye
  CHECK(after->values["drift"][0]["error_deg"].get<double>() < 0.5);
  t.commands().invoke("tracking.stop");
}

TEST_CASE("oi.gaze.regression: a camera slip isn't gaze, a lost glint falls back, and no glint stage fits the pupil alone") {
  register_builtin_calibrations();
  Settings settings;
  Declarations net(settings, "pipeline.test.", "oi.test.eye", 0);
  const auto pupil = net.provide<out::PupilCenter>();
  const auto glints = net.provide<out::Glints>();
  auto plugin = CalibrationRegistry::instance().create("oi.gaze.regression");
  REQUIRE(plugin);
  Declarations cd(settings, "calibration.gaze.regression.", "oi.gaze.regression", 1);
  plugin->declare(cd);
  // 3 mm at 0.05 mm/px, the defaults: copies shifted by 60 px.
  REQUIRE(std::get<double>(settings.snapshot()->value(settings.index_of("calibration.gaze.regression.invariance"))) == 3.0);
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
      collected.back().eyes = {procs[0].targets[k], procs[0].targets[k]};  // each eye along the target's line (far away)
    }
  }
  ModelStore models;
  const FitResult r = plugin->fit("grid", collected, Models(&models), *snap);
  INFO(r.message);
  REQUIRE(r.ok);
  WARN("oi.gaze.regression with a glint: " << r.message);
  REQUIRE(r.models[0].values["invariance"]["applied"] == true);
  CHECK(r.models[0].values["basis"] == "fitted");
  REQUIRE(r.models[0].values["groups"]["left"]["variants"].size() == 2);  // with the glint, and without
  models.set(r.models[0]);

  // A 15 px slip, looking at (4, -3): still right.
  auto s = SampleBlock::make(layout);
  eye(*s, 4, -3, 15, -10, true);
  plugin->apply(*s, Models(&models), *snap);
  auto gaze = s->read<out::EyeAngles>(Eye::Left);
  REQUIRE(gaze.good());
  CHECK_THAT(gaze->h, WithinAbs(4.0, 0.3));
  CHECK_THAT(gaze->v, WithinAbs(-3.0, 0.3));
  CHECK(s->read<out::EyeAngles>(Eye::Left).header->quality == 1.0f);

  // The glint lost, no slip: the fallback model without it, marked by a lower quality.
  auto lost = SampleBlock::make(layout);
  eye(*lost, 4, -3, 0, 0, false);
  plugin->apply(*lost, Models(&models), *snap);
  gaze = lost->read<out::EyeAngles>(Eye::Left);
  REQUIRE(gaze.good());
  CHECK_THAT(gaze->h, WithinAbs(4.0, 0.3));
  CHECK(gaze.header->quality < 1.0f);

  // Beyond the grid's targets (±10°) by more than 1° is outside: the record has the range, so a reader works it out.
  CHECK(r.models[0].values["groups"]["left"]["range_deg"]["h"][1].get<double>() >= 10.0);

  // No pupil (required): no gaze.
  auto none = SampleBlock::make(layout);
  plugin->apply(*none, Models(&models), *snap);
  CHECK_FALSE(none->read<out::EyeAngles>(Eye::Left).good());

  // A profile with no glint stage: the pupil alone, one fit, at full quality.
  Settings plain_settings;
  Declarations plain_net(plain_settings, "pipeline.test.", "oi.test.eye", 0);
  const auto plain_pupil = plain_net.provide<out::PupilCenter>();
  auto plain = CalibrationRegistry::instance().create("oi.gaze.regression");
  Declarations pd(plain_settings, "calibration.gaze.regression.", "oi.gaze.regression", 1);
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
      pupil_only.back().eyes = {procs[0].targets[k], procs[0].targets[k]};  // each eye along the target's line
    }
  }
  ModelStore plain_models;
  const FitResult pr = plain->fit("grid", pupil_only, Models(&plain_models), *plain_snap);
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
  plain->apply(*look, Models(&plain_models), *plain_snap);
  gaze = look->read<out::EyeAngles>(Eye::Left);
  REQUIRE(gaze.good());
  CHECK_THAT(gaze->h, WithinAbs(4.0, 0.1));
  CHECK_THAT(gaze->v, WithinAbs(-3.0, 0.1));
  CHECK(gaze.header->quality == 1.0f);
}

// The fit runs off the live thread while apply() runs on it (PLUGINS-SPEC 8.1; the engine holds its apply lock around apply() and
// not around fit()): a one-target fit has to leave what apply() keeps of the model in effect as it was. Under ThreadSanitizer
// (a build with -fsanitize=thread) a write that reaches it is reported as a race; without, it shows as a gaze the model in effect
// doesn't give, or a drift the fit doesn't find.
TEST_CASE("oi.gaze.regression: a one-target fit touches nothing apply() keeps, on this thread or another") {
  register_builtin_calibrations();
  Settings settings;
  Declarations net(settings, "pipeline.test.", "oi.test.eye", 0);
  const auto pupil = net.provide<out::PupilCenter>();
  auto plugin = CalibrationRegistry::instance().create("oi.gaze.regression");
  REQUIRE(plugin);
  Declarations cd(settings, "calibration.gaze.regression.", "oi.gaze.regression", 1);
  plugin->declare(cd);
  const auto layout = SampleLayout::build({net.take(), cd.take()}, {Eye::Left, Eye::Right});
  const auto snap = settings.snapshot();

  // The pupil moves 12 px per degree: a grid of frames, then the probe's frame, and a look at the center with the pupil 24 px off
  // (2° of drift).
  auto frame = [&](double h, double v, double px_off) {
    auto s = SampleBlock::make(layout);
    for (int view = 0; view < 2; ++view) {
      s->info.views[static_cast<std::size_t>(view)].tracked = true;
      s->set(pupil, view, {.center = {320 + 12 * h + px_off, 240 - 12 * v}}, Status::Good, 1.0);
    }
    return s;
  };
  auto procs = plugin->procedures(*snap);
  std::erase_if(procs, [](const ProcedureInfo& p) { return p.id != "grid"; });
  REQUIRE(procs.size() == 1);
  std::vector<TaggedSample> grid;
  for (std::size_t k = 0; k < procs[0].targets.size(); ++k) {
    for (int f = 0; f < 10; ++f) {
      grid.push_back({static_cast<int>(k), procs[0].targets[k], std::shared_ptr<const SampleBlock>(frame(procs[0].targets[k].h, procs[0].targets[k].v, 0))});
      grid.back().eyes = {procs[0].targets[k], procs[0].targets[k]};
    }
  }
  std::vector<TaggedSample> center;
  for (int f = 0; f < 10; ++f) {
    center.push_back({0, Target{0, 0}, std::shared_ptr<const SampleBlock>(frame(0, 0, 24))});
    center.back().eyes = {Target{0, 0}, Target{0, 0}};
  }
  ModelStore store;
  const FitResult grid_fit = plugin->fit("grid", grid, Models(&store), *snap);
  REQUIRE(grid_fit.ok);
  store.set(grid_fit.models[0]);
  ModelStore other;  // an equal model that isn't the one in effect: what a result's points apply (fit_collected)
  other.set(grid_fit.models[0]);

  // The gaze the model in effect gives the probe, on the same thread.
  auto probe = frame(4, -3, 0);
  auto gaze_of = [&](SampleBlock& s, ModelStore& models, Eye eye) {
    plugin->apply(s, Models(&models), *snap);
    const auto g = s.read<out::EyeAngles>(eye);
    REQUIRE(g.good());
    return std::array<double, 2>{g->h, g->v};
  };
  const auto before = gaze_of(*probe, store, Eye::Left);
  CHECK_THAT(before[0], WithinAbs(4.0, 0.1));
  CHECK_THAT(before[1], WithinAbs(-3.0, 0.1));

  // A fit that isn't put in effect (a run stopped while fitting drops it) leaves the gaze as it was.
  const FitResult one = plugin->fit("one_point", center, Models(&store), *snap);
  REQUIRE(one.ok);
  REQUIRE(one.models.size() == 1);
  CHECK_THAT(one.models[0].values["groups"]["left"]["offset"][0].get<double>(), WithinAbs(-2.0, 0.05));
  CHECK_THAT(one.models[0].values["drift"][0]["error_deg"].get<double>(), WithinAbs(2.0, 0.05));
  const auto unchanged = gaze_of(*probe, store, Eye::Left);
  CHECK(unchanged == before);
  // Put in effect, it moves it by the drift.
  ModelStore corrected;
  corrected.set(one.models[0]);
  const auto moved = gaze_of(*probe, corrected, Eye::Left);
  CHECK_THAT(moved[0], WithinAbs(before[0] - 2.0, 0.05));
  CHECK_THAT(moved[1], WithinAbs(before[1], 0.05));

  // On two threads: the live loop and a result's points take turns at apply() under one lock, as the engine does (Tracker's
  // apply_mutex_), and the fit runs under none, on a model in effect or one that isn't.
  std::mutex apply_mutex;
  std::atomic<bool> done{false};
  std::atomic<int> applied{0}, wrong_gaze{0}, wrong_fit{0};
  auto applier = [&](ModelStore& models) {
    auto s = frame(4, -3, 0);
    while (!done) {
      {
        std::lock_guard lock(apply_mutex);
        plugin->apply(*s, Models(&models), *snap);
      }
      for (const Eye eye : kEyes) {
        const auto g = s->read<out::EyeAngles>(eye);
        if (!g.good() || g->h != before[0] || g->v != before[1]) ++wrong_gaze;
      }
      ++applied;
    }
  };
  std::thread live(applier, std::ref(store)), points(applier, std::ref(other));
  std::thread fitter([&] {
    for (int round = 0; round < 20000 && (round < 300 || applied < 4000); ++round) {
      const FitResult r = plugin->fit("one_point", center, Models(round % 2 ? &other : &store), *snap);
      if (!r.ok || r.models.size() != 1 || std::abs(r.models[0].values["drift"][0]["error_deg"].get<double>() - 2.0) > 0.05) ++wrong_fit;
    }
    done = true;
  });
  fitter.join();
  live.join();
  points.join();
  CHECK(applied >= 300);
  CHECK(wrong_gaze == 0);
  CHECK(wrong_fit == 0);
}
