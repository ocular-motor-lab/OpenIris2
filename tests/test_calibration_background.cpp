// The luminance behind a calibration's targets (src/core/include/internal/openiris/calibration_background.hpp; the PI, 2026-11-25): a setting of the calibration, varied
// during each target's dwell on request, kept in the run with the pupil sizes it covered.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <functional>
#include <thread>

#include "rig_support.hpp"
#include "openiris/calibration_background.hpp"
#include "openiris/clock.hpp"
#include "openiris/tracker.hpp"

using namespace oi;
using Catch::Matchers::WithinAbs;

namespace {

bool wait_for(const std::function<bool()>& done, double seconds) {
  const auto end = std::chrono::steady_clock::now() + std::chrono::duration<double>(seconds);
  while (!done() && std::chrono::steady_clock::now() < end) std::this_thread::sleep_for(std::chrono::milliseconds(5));
  return done();
}

void set(Tracker& t, const std::string& path, const Json& value) { t.commands().invoke("settings.set", {{"path", path}, {"value", value}}); }

}  // namespace

TEST_CASE("calibration background: off it stays where it is; a sweep goes from the darkest to the brightest and back; steps hold each level") {
  CalibrationBackground off;
  off.level = 0.3;
  CHECK_THAT(off.at(0.0), WithinAbs(0.3, 1e-12));
  CHECK_THAT(off.at(5.0), WithinAbs(0.3, 1e-12));
  CHECK(off.dwell_seconds() == 0.0);

  CalibrationBackground sweep;
  sweep.variation = CalibrationBackground::Variation::Sweep;
  sweep.min = 0.1;
  sweep.max = 0.9;
  sweep.period = 8.0;
  CHECK_THAT(sweep.at(0.0), WithinAbs(0.1, 1e-12));  // from the darkest, so a target starts where the last one ended
  CHECK_THAT(sweep.at(2.0), WithinAbs(0.5, 1e-12));
  CHECK_THAT(sweep.at(4.0), WithinAbs(0.9, 1e-12));
  CHECK_THAT(sweep.at(8.0), WithinAbs(0.1, 1e-12));
  CHECK(sweep.dwell_seconds() == 8.0);  // a target is collected for a whole cycle

  CalibrationBackground steps;
  steps.variation = CalibrationBackground::Variation::Steps;
  steps.min = 0.0;
  steps.max = 1.0;
  steps.period = 6.0;
  steps.steps = 3;  // each held 2 s
  CHECK_THAT(steps.at(0.0), WithinAbs(0.0, 1e-12));
  CHECK_THAT(steps.at(1.9), WithinAbs(0.0, 1e-12));
  CHECK_THAT(steps.at(2.1), WithinAbs(0.5, 1e-12));
  CHECK_THAT(steps.at(5.9), WithinAbs(1.0, 1e-12));
  CHECK_THAT(steps.at(6.1), WithinAbs(0.0, 1e-12));  // again
}

TEST_CASE("calibration background: a run sweeps it during each target, collects a whole cycle, and keeps it with the pupil sizes covered", "[slow]") {
  Tracker t;
  test::use_rig_of_source(t);  // the rig is the profile's: this test's source draws with its own
  t.commands().invoke("calibration.set", {{"steps", Json::array({"oi.gaze.regression"})}});
  set(t, "calibration.gaze.regression.settle", 0.3);
  set(t, "calibration.gaze.regression.collect", 0.25);
  set(t, "calibration.background_variation", "sweep");
  set(t, "calibration.background_min", 0.2);
  set(t, "calibration.background_max", 0.8);
  set(t, "calibration.background_period", 1.6);
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 100; }, 5.0));
  t.commands().invoke("calibration.start", {{"component", "oi.gaze.regression"}, {"procedure", "one_point"}});
  // The luminance the status says while the run shows its target: what the desktop's target window draws.
  double lowest = 1.0, highest = 0.0;
  const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(30);
  while (std::chrono::steady_clock::now() < end) {
    const Json st = t.calibration_status();
    if (st.value("active", false) == false) break;
    if (st.contains("background") && st["background"].is_number()) {
      lowest = std::min(lowest, st["background"].get<double>());
      highest = std::max(highest, st["background"].get<double>());
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(15));
  }
  const Json result = t.calibration_status()["result"];
  INFO(result.dump());
  REQUIRE(result["ok"] == true);
  CHECK(lowest < 0.3);   // from the darkest
  CHECK(highest > 0.7);  // to the brightest
  const RunPtr run = t.models().run(result["run"].get<std::string>());
  REQUIRE(run);
  const Json& kept = run->head["background"];
  INFO(kept.dump());
  CHECK(kept["variation"] == "sweep");
  CHECK_THAT(kept["period_s"].get<double>(), WithinAbs(1.6, 1e-12));
  CHECK(run->head["collect"].get<double>() >= 1.6 - 1e-9);  // a whole cycle, more than the procedure's 0.25 s
  // The pupil sizes it covered, per eye: the drawn synthetic pupil does not follow the display, so the run says its size's effect cannot be told.
  REQUIRE(kept.contains("pupil"));
  REQUIRE(kept["pupil"].contains("left"));
  CHECK(kept["pupil"]["left"]["range_mm"].is_number());
  CHECK(kept.contains("warning"));
  CHECK(result["message"].get<std::string>().find("cannot be told") != std::string::npos);
}

TEST_CASE("calibration background: off by default it is the one level, and the run still keeps it") {
  Tracker t;
  test::use_rig_of_source(t);  // the rig is the profile's: this test's source draws with its own
  t.commands().invoke("calibration.set", {{"steps", Json::array({"oi.gaze.regression"})}});
  set(t, "calibration.gaze.regression.settle", 0.3);
  set(t, "calibration.gaze.regression.collect", 0.25);
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 100; }, 5.0));
  t.commands().invoke("calibration.start", {{"component", "oi.gaze.regression"}, {"procedure", "one_point"}});
  REQUIRE(wait_for([&] { return t.calibration_status()["active"] == false; }, 30.0));
  const Json result = t.calibration_status()["result"];
  INFO(result.dump());
  REQUIRE(result["ok"] == true);
  const RunPtr run = t.models().run(result["run"].get<std::string>());
  REQUIRE(run);
  CHECK(run->head["background"]["variation"] == "off");
  CHECK_THAT(run->head["background"]["level"].get<double>(), WithinAbs(0.5, 1e-12));
  CHECK_FALSE(run->head["background"].contains("warning"));  // nothing was asked of the pupil
  CHECK(run->head["collect"].get<double>() < 1.0);           // the procedure's own, not a cycle
}
