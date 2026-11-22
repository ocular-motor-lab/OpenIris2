// gaze.dpi, the 3D eye model with P1 and P4, on the synthetic eyes that show P4 (DPI-SPEC 9,
// PLUGINS-SPEC 8.8.2): calibrated in the tracker with the plugin's profile "Synthetic DPI rig
// (basic)". The eye model's own tests are in tests/test_eye_model.cpp.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <chrono>
#include <cmath>
#include <functional>
#include <thread>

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

TEST_CASE("gaze.dpi: P1 and P4 on the DPI synthetic eyes") {
  Tracker t;
  REQUIRE(t.load_profile("Synthetic DPI rig (basic)").empty());  // calibrated by gaze.dpi
  REQUIRE(t.plugin_problems().empty());
  set(t, "calibration.gaze.dpi.settle", 0.3);
  set(t, "calibration.gaze.dpi.collect", 0.3);
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 100; }, 5.0));
  const Json result = run_procedure(t, "gaze.dpi", "grid");
  INFO(result.dump());
  REQUIRE(result["ok"] == true);
  WARN("gaze.dpi: " << result["message"].get<std::string>());
  const auto model = t.models().get("oi/model/eye");
  REQUIRE(model);
  // The eye model with the DPI signal (DPI-SPEC 9): P4's sphere and P1's weight fitted per eye.
  for (const char* eye : {"left", "right"}) {
    INFO(eye << ": " << model->values.dump());
    REQUIRE(model->values[eye].contains("signal"));
    const Json& signal = model->values[eye]["signal"];
    CHECK(signal["radius_mm"].get<double>() > 0);
    CHECK(std::abs(signal["p1_weight"].get<double>() - 1.0) < 0.1);
  }
  t.source()->subject()->look_at({4.0, -3.0}, kFarAway);
  std::this_thread::sleep_for(std::chrono::milliseconds(400));
  const auto s = t.latest_sample();
  REQUIRE(s);
  const auto gaze = s->read<out::GazeAngles>(Eye::Left);
  REQUIRE(gaze.good());
  CHECK_THAT(gaze->h, WithinAbs(4.0, 0.5));
  CHECK_THAT(gaze->v, WithinAbs(-3.0, 0.5));
  t.commands().invoke("tracking.stop");
}
