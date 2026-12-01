// A program that shows the calibration targets (PLUGINS-SPEC 8.3, issue #4): the engine leads, the program draws each
// target where the events say and learns when the run ended. The events, who shows the targets, and what stops a run.
#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <thread>

#include "rig_support.hpp"
#include "openiris/calibration.hpp"
#include "openiris/clock.hpp"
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

/// What a program reads: the data of the calibration's events that have some, in order.
std::vector<Json> calibration_data(const Tracker& t) {
  std::vector<Json> out;
  for (const auto& e : t.recent_events()) {
    if (e.source == "calibration" && e.data.is_object() && e.data.contains("event")) out.push_back(e.data);
  }
  return out;
}

/// A tracker on synthetic eyes with the regression calibration (its 9 targets, the center again last) and short phases, tracking.
void ready(Tracker& t, double settle = 0.25, double collect = 0.15) {
  test::use_rig_of_source(t);
  t.commands().invoke("calibration.set", {{"steps", Json::array({"oi.gaze.regression"})}});
  t.commands().invoke("settings.set", {{"path", "calibration.gaze.regression.settle"}, {"value", settle}});
  t.commands().invoke("settings.set", {{"path", "calibration.gaze.regression.collect"}, {"value", collect}});
  t.commands().invoke("settings.set", {{"path", "calibration.first_settle"}, {"value", 0.3}});
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 100; }, 5.0));
}

}  // namespace

TEST_CASE("a program shows the targets: an event for each one, one for the end, and the status says who shows them", "[slow]") {
  Tracker t;
  ready(t);
  Json procedure;
  const Json list = t.commands().invoke("calibration.list");
  for (const auto& p : list["calibrations"][0]["procedures"]) {
    if (p["id"] == "grid") procedure = p;
  }
  REQUIRE(procedure.contains("targets"));

  const Json started = t.commands().invoke("calibration.start", {{"component", "oi.gaze.regression"}, {"procedure", "grid"},
                                                                  {"shown_by", "program"}});
  CHECK(started["active"] == true);
  CHECK(started["shown_by"] == "program");
  CHECK(t.commands().invoke("calibration.status")["shown_by"] == "program");
  REQUIRE(wait_for([&] { return t.calibration_status()["active"] == false; }, 20.0));
  const Json result = t.calibration_status()["result"];
  INFO(result.dump());
  REQUIRE(result["ok"] == true);

  // The targets as the run shows them: the procedure's, then the center again last (PLUGINS-SPEC 8.12), each once, in order.
  const std::vector<Json> data = calibration_data(t);
  std::vector<Json> shown;
  for (const auto& d : data) {
    if (d["event"] == "target") shown.push_back(d);
  }
  Json expected = procedure["targets"];
  expected.push_back({0.0, 0.0});
  REQUIRE(shown.size() == expected.size());
  for (std::size_t k = 0; k < shown.size(); ++k) {
    INFO("target " << k);
    CHECK(shown[k]["target"] == static_cast<int>(k));  // from 0, as calibration.status counts
    CHECK(shown[k]["targets"] == static_cast<int>(expected.size()));
    CHECK(shown[k]["at"] == expected[k]);
    CHECK(shown[k]["seen_by"] == "both");
  }

  // The end is the last of them, once, and by then the status says it is over.
  REQUIRE(data.back()["event"] == "end");
  CHECK(std::count_if(data.begin(), data.end(), [](const Json& d) { return d["event"] == "end"; }) == 1);
  CHECK(data.back()["ended"] == "done");
  CHECK(data.back()["ok"] == true);
  CHECK(data.back()["component"] == "oi.gaze.regression");
  CHECK(data.back()["procedure"] == "grid");
  CHECK(data.back()["models"] == result["models"]);
  CHECK_FALSE(data.back()["models"].empty());

  // Each target's moment is on the set time, and the next one comes a settle and a collect later (0.25 and 0.15 s); the first has
  // calibration.first_settle more (0.3 s).
  std::vector<double> times;
  for (const auto& e : t.recent_events()) {
    if (e.source == "calibration" && e.data.is_object() && e.data.value("event", "") == "target") times.push_back(e.time);
  }
  REQUIRE(times.size() == shown.size());
  for (std::size_t k = 1; k < times.size(); ++k) {
    INFO("target " << k);
    const double wanted = k == 1 ? 0.7 : 0.4;
    CHECK(times[k] - times[k - 1] > wanted - 0.05);
    CHECK(times[k] - times[k - 1] < wanted + 0.2);
  }
  t.commands().invoke("tracking.stop");
}

TEST_CASE("a program follows a run that repeats the grid: the events say each target's pass, the center once more at the very end, and the end has the estimate", "[slow]") {
  Tracker t;
  ready(t, 0.25, 0.12);
  t.commands().invoke("settings.set", {{"path", "calibration.gaze.regression.repeats"}, {"value", 3}});
  Json procedure;
  const Json list = t.commands().invoke("calibration.list");
  for (const auto& p : list["calibrations"][0]["procedures"]) {
    if (p["id"] == "grid") procedure = p;
  }
  CHECK(procedure["repeats"] == 3);
  CHECK(procedure["repeats_setting"] == "calibration.gaze.regression.repeats");
  CHECK(procedure["targets"].size() == 9);  // one pass: what the interfaces draw as rings; the run shows it three times

  const Json started = t.commands().invoke("calibration.start", {{"component", "oi.gaze.regression"}, {"procedure", "grid"},
                                                                  {"shown_by", "program"}});
  CHECK(started["targets"] == 28);  // 3 passes of 9, and the center again last, once
  CHECK(started["passes"] == 3);
  REQUIRE(wait_for([&] { return t.calibration_status()["active"] == false; }, 60.0));
  const Json result = t.calibration_status()["result"];
  INFO(result.dump());
  REQUIRE(result["ok"] == true);

  std::vector<Json> shown;
  const std::vector<Json> data = calibration_data(t);
  for (const auto& d : data) {
    if (d["event"] == "target") shown.push_back(d);
  }
  REQUIRE(shown.size() == 28);
  for (std::size_t k = 0; k < shown.size(); ++k) {
    INFO("target " << k);
    CHECK(shown[k]["target"] == static_cast<int>(k));
    CHECK(shown[k]["targets"] == 28);
    CHECK(shown[k]["passes"] == 3);
    CHECK(shown[k]["pass"] == std::min<int>(2, static_cast<int>(k) / 9));  // the center again last is in the last pass
    // The whole grid again in the same order; the center at the end once, not at every pass's end.
    CHECK(shown[k]["at"] == (k == 27 ? procedure["targets"][0] : procedure["targets"][k % 9]));
  }
  // The end says how well the calibration would do on a look it was not fitted on.
  REQUIRE(data.back()["event"] == "end");
  const Json& estimate = data.back()["estimate"];
  CHECK(estimate["estimated"] == true);
  CHECK(estimate["method"] == "leave_one_pass_out");
  CHECK(estimate["passes"] == 3);
  CHECK(estimate == result["estimate"]);
  t.commands().invoke("tracking.stop");
}

TEST_CASE("an interface shows the targets unless the run says a program does; the events are the same", "[slow]") {
  Tracker t;
  ready(t);
  const Json started = t.commands().invoke("calibration.start", {{"component", "oi.gaze.regression"}, {"procedure", "one_point"}});
  CHECK(started["shown_by"] == "interface");
  REQUIRE(wait_for([&] { return t.calibration_status()["active"] == false; }, 20.0));
  const std::vector<Json> data = calibration_data(t);
  REQUIRE(data.size() == 2);  // the one target and the end
  CHECK(data[0]["event"] == "target");
  CHECK(data[0]["targets"] == 1);
  CHECK(data[1]["event"] == "end");
  CHECK_FALSE(t.calibration_status().contains("shown_by"));  // nothing running: no one is showing anything
  t.commands().invoke("tracking.stop");
}

TEST_CASE("shown_by is refused when it is not known, or the procedure shows no targets", "[slow]") {
  Tracker t;
  ready(t);
  CHECK_THROWS_AS(t.commands().invoke("calibration.start", {{"component", "oi.gaze.regression"}, {"procedure", "grid"},
                                                            {"shown_by", "the engine"}}),
                  CommandError);
  CHECK_THROWS_AS(t.commands().invoke("calibration.start", {{"component", "oi.gaze.regression"}, {"procedure", "grid"},
                                                            {"shown_by", 3}}),
                  CommandError);
  CHECK(t.calibration_status()["active"] == false);
  // The eye model has procedures with no targets: placed by hand on a frame, refined from eye movements.
  t.commands().invoke("calibration.set", {{"steps", Json::array({"oi.gaze.eye_model"})}});
  bool refused = false;
  try {
    t.commands().invoke("calibration.start", {{"component", "oi.gaze.eye_model"}, {"procedure", "by_hand"}, {"shown_by", "program"}});
  } catch (const CommandError& e) {
    refused = std::string(e.what()).find("no targets") != std::string::npos;
  }
  CHECK(refused);
  CHECK(t.calibration_status()["active"] == false);
  t.commands().invoke("tracking.stop");
}

TEST_CASE("a run a program shows ends with calibration.stop as well: an end event that says stopped, no models", "[slow]") {
  Tracker t;
  ready(t, 0.5, 0.5);
  t.commands().invoke("calibration.start", {{"component", "oi.gaze.regression"}, {"procedure", "grid"}, {"shown_by", "program"}});
  REQUIRE(wait_for([&] { return !calibration_data(t).empty(); }, 5.0));  // the first target is up
  t.commands().invoke("calibration.stop");
  const std::vector<Json> data = calibration_data(t);
  REQUIRE(data.size() >= 2);
  CHECK(data.back()["event"] == "end");
  CHECK(data.back()["ended"] == "stopped");
  CHECK(data.back()["ok"] == false);
  CHECK(data.back()["models"].empty());
  const Json status = t.calibration_status();
  CHECK(status["active"] == false);
  CHECK(status["result"]["ok"] == false);
  CHECK(status["result"]["message"] == "stopped");
  CHECK(t.models().all().empty());
  t.commands().invoke("tracking.stop");
}
