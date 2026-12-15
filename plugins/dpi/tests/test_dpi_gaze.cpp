// oi.gaze.eye_model, the 3D eye model with P1 and P4, on the synthetic eyes that show P4 (P4-SPEC 9,
// PLUGINS-SPEC 8.8.2): calibrated in the tracker with the profile "Synthetic DPI rig
// (basic)". The eye model's own tests are in tests/test_eye_model.cpp.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <array>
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

TEST_CASE("oi.gaze.eye_model: P1 and P4 on the synthetic eyes with P4", "[slow]") {
  Tracker t;
  REQUIRE(t.load_profile("Synthetic DPI rig (basic)").empty());  // calibrated by oi.gaze.eye_model
  REQUIRE(t.plugin_problems().empty());
  // The synthetic subject's head does not move between targets: the rig says so (a tolerance of 0 holds a dimension, so the grid's wander of the head, PLUGINS-SPEC 8.5.3, has nothing to tell).
  for (const char* dimension : {"y", "z", "roll"}) set(t, std::string("rig.head_tolerance.") + dimension, 0.0);
  set(t, "calibration.gaze.eye_model.settle", 0.3);
  set(t, "calibration.gaze.eye_model.collect", 0.3);
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 100; }, 5.0));
  const Json result = run_procedure(t, "oi.gaze.eye_model", "grid");
  INFO(result.dump());
  REQUIRE(result["ok"] == true);
  WARN("oi.gaze.eye_model: " << result["message"].get<std::string>());
  const auto model = t.models().get("oi/eye/model");
  REQUIRE(model);
  // The eye model with P4 (P4-SPEC 9): P4 in the model's one fit, its gain A4 (what the fitted cornea and lens make of the turn) and
  // its zero in the record, next to the population's.
  for (const char* eye : {"left", "right"}) {
    INFO(eye << ": " << model->values.dump());
    REQUIRE(model->values[eye].contains("p4"));
    const Json& p4 = model->values[eye]["p4"];
    CHECK(p4["lens_mm"]["thickness"].get<double>() > 0);
    CHECK(p4["lens_mm"]["back_radius"].get<double>() > 0);
    CHECK(p4.contains("population_lens_mm"));  // the population's, next to the eye's
    CHECK(p4.contains("residual_px"));         // what P1 and P4 leave at the targets, visible
  }
  {
    // What it fits on, for people to watch (Calibration::signal_points): P4 − P1 first, then P1, P4
    // and the pupil, at each target and on every frame of the run.
    const Json names = Json::array({"P4 − P1", "P1", "P4", "pupil"});
    const Json points = t.commands().invoke("calibration.points", Json::object());
    CHECK(points["signal_points"] == names);
    REQUIRE_FALSE(points["targets"].empty());
    bool p4_moved = false;
    double first_x = kNaN;
    for (const auto& target : points["targets"]) {
      REQUIRE(target.contains("signal"));
      const Json& frame = target["signal"]["left"][0];
      REQUIRE(frame.size() == 8);
      // P4 − P1 is P4 minus P1.
      CHECK_THAT(frame[0].get<double>(), WithinAbs(frame[4].get<double>() - frame[2].get<double>(), 1e-9));
      CHECK_THAT(frame[1].get<double>(), WithinAbs(frame[5].get<double>() - frame[3].get<double>(), 1e-9));
      if (std::isnan(first_x)) first_x = frame[0].get<double>();
      p4_moved = p4_moved || std::abs(frame[0].get<double>() - first_x) > 1;
    }
    CHECK(p4_moved);  // across the targets
    const Json all = t.commands().invoke("calibration.signal", Json::object());
    CHECK(all["names"] == names);
    CHECK(all["count"].get<std::size_t>() > result["samples"].get<std::size_t>());
  }
  t.source()->subject()->look_at({4.0, -3.0}, kFarAway);
  std::this_thread::sleep_for(std::chrono::milliseconds(400));
  const auto s = t.latest_sample();
  REQUIRE(s);
  const auto gaze = s->read<out::EyeAngles>(Eye::Left);
  REQUIRE(gaze.good());
  CHECK_THAT(gaze->h, WithinAbs(4.0, 0.5));
  CHECK_THAT(gaze->v, WithinAbs(-3.0, 0.5));

  // The eye model's point on the screen, by the same code as oi.gaze.eye_model (issue #117): the subject looks at a place on the
  // rig's screen, each eye from its own place; each eye's point and both eyes' against it (0.5° at the screen's distance).
  const double distance = target_distance(*t.settings().snapshot());
  const Target at{-5.0, 3.0};
  t.source()->subject()->look_at(at, distance);
  std::this_thread::sleep_for(std::chrono::milliseconds(400));
  const auto on = t.latest_sample();
  REQUIRE(on);
  double tx = 0, ty = 0;
  REQUIRE(fick_to_screen(at.h, at.v, distance, tx, ty));
  const double limit = distance * std::tan(0.5 * kRadPerDeg);
  std::array<double, kEyeCount> off{};
  for (const Eye eye : kEyes) {
    INFO(to_string(eye) << " eye");
    const auto point = on->read<out::GazeScreenPoint>(eye);
    REQUIRE(point.good());
    off[static_cast<std::size_t>(index(eye))] = std::hypot(point->point.x - tx, point->point.y - ty);
    CHECK(off[static_cast<std::size_t>(index(eye))] < limit);
  }
  const auto both = on->read<out::GazeConjugateScreenPoint>();
  REQUIRE(both.good());
  const double both_off = std::hypot(both->point.x - tx, both->point.y - ty);
  CHECK(both_off < limit);
  WARN("oi.gaze.eye_model on the synthetic eyes with P4, looking at (" << at.h << "°, " << at.v << "°) on the screen at " << distance
       << " mm: the point on the screen is " << off[0] << " mm (left eye), " << off[1] << " mm (right eye) and " << both_off
       << " mm (both eyes) from the place looked at");
  t.commands().invoke("tracking.stop");
}

TEST_CASE("oi.gaze.eye_model: the eye model's second stage is there too, with P4 as the signal (PLUGINS-SPEC 8.5.3, D547)", "[slow]") {
  Tracker t;
  REQUIRE(t.load_profile("Synthetic DPI rig (basic)").empty());
  REQUIRE(t.plugin_problems().empty());
  set(t, "calibration.gaze.eye_model.settle", 0.3);
  set(t, "calibration.gaze.eye_model.collect", 0.3);
  set(t, "calibration.gaze.eye_model.second_stage", "linear");
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 100; }, 5.0));
  const Json result = run_procedure(t, "oi.gaze.eye_model", "grid");
  INFO(result.dump());
  REQUIRE(result["ok"] == true);
  const auto model = t.models().get("oi/eye/model");
  REQUIRE(model);
  for (const char* eye : {"left", "right"}) {
    INFO(eye << ": " << model->values[eye].dump());
    REQUIRE(model->values[eye].contains("second_stage"));  // chosen: in the record, fitted or why not
    const Json& stage = model->values[eye]["second_stage"];
    CHECK(stage["order"] == "linear");
    CHECK(stage.contains("applied"));
    if (stage["applied"] == true) CHECK(stage["terms"].size() == 2);  // P4's signal has no pupil size: no term of it
  }
  t.source()->subject()->look_at({4.0, -3.0}, kFarAway);
  std::this_thread::sleep_for(std::chrono::milliseconds(400));
  const auto s = t.latest_sample();
  REQUIRE(s);
  const auto gaze = s->read<out::EyeAngles>(Eye::Left);
  const auto own = s->read<out::EyeModelAngles>(Eye::Left);
  REQUIRE(gaze.good());
  REQUIRE(own.good());  // both gazes are in the sample
  CHECK_THAT(gaze->h, WithinAbs(4.0, 0.5));
  // Not checked: that the model's own gaze (`own`) is within 0.5 deg too. The basic synthetic eyes have no optics: P1 and P4 are drawn where fixed
  // linear rules put them (P4 - P1 = 0.4 x the pupil's displacement + an offset), so what the second stage corrects here is the model's mismatch with
  // that rule. With spheres the model could imitate the rule (P1/P4 residual 0.24/0.35 px); with the conic surfaces (D619) it cannot (1.05/1.04 px, the
  // model's gaze 3.16 deg for 4). The model's own accuracy on eyes that do have optics is checked on the rendered eyes (test_dpi_rendered.cpp,
  // "oi.gaze.eye_model calibrates from P1 and P4 with the profile": the model's error at the targets under 0.3 deg).
  t.commands().invoke("tracking.stop");
}
