#include <catch2/catch_test_macros.hpp>

#include <nlohmann/json.hpp>

#include "openiris/settings.hpp"

using namespace oi;

TEST_CASE("settings validate type and range") {
  Settings s;
  s.declare_double("a.x", 1.0, 0.0, 10.0, "px", "x");
  s.declare_int("a.n", 3, 1, 5, "", "n");
  s.declare_choice("a.mode", "fast", {"fast", "slow"}, "mode");
  s.declare_text("a.name", "abc", "name");

  REQUIRE(s.set("a.x", 5.0).empty());
  REQUIRE_FALSE(s.set("a.x", 11.0).empty());
  REQUIRE(s.set("a.x", std::int64_t{2}).empty());  // ints accepted for doubles
  REQUIRE(s.set("a.n", 4.0).empty());              // whole doubles accepted for ints
  REQUIRE_FALSE(s.set("a.n", 4.5).empty());
  REQUIRE_FALSE(s.set("a.mode", std::string("medium")).empty());
  REQUIRE(s.set("a.name", std::string("anything")).empty());
  REQUIRE_FALSE(s.set("a.unknown", 1.0).empty());

  auto snap = s.snapshot();
  REQUIRE(snap->get(s.param<double>("a.x")) == 2.0);
  REQUIRE(snap->get(s.param<int>("a.n")) == 4);
}

TEST_CASE("snapshots are immutable and versioned") {
  Settings s;
  s.declare_double("a.x", 1.0, 0.0, 10.0, "", "");
  auto before = s.snapshot();
  s.set("a.x", 3.0);
  auto after = s.snapshot();
  REQUIRE(before->get(s.param<double>("a.x")) == 1.0);
  REQUIRE(after->get(s.param<double>("a.x")) == 3.0);
  REQUIRE(after->version() > before->version());
}

TEST_CASE("static settings change only when the gate allows it") {
  Settings s;
  s.declare_double("a.rate", 100, 1, 1000, "Hz", "", /*dynamic=*/false);
  bool tracking = true;
  s.set_static_gate([&] { return !tracking; });
  REQUIRE_FALSE(s.set("a.rate", 200.0).empty());
  tracking = false;
  REQUIRE(s.set("a.rate", 200.0).empty());
}

TEST_CASE("interactive edits log the start and final value, not every step") {
  Settings s;
  s.declare_double("a.x", 1.0, 0.0, 10.0, "", "");
  std::vector<std::string> log;
  s.set_event_sink([&](const std::string& m) { log.push_back(m); });
  s.set_logging(true);
  s.begin_edit("a.x");
  for (double v = 1.0; v <= 5.0; v += 0.5) s.set("a.x", v, ChangeOrigin::Ui);
  s.end_edit("a.x");
  REQUIRE(log.size() == 2);
  REQUIRE(log[0] == "edit started a.x");
  REQUIRE(log[1] == "edit finished a.x = 5");
}

TEST_CASE("remote changes are always logged") {
  Settings s;
  s.declare_double("a.x", 1.0, 0.0, 10.0, "", "");
  std::vector<std::string> log;
  s.set_event_sink([&](const std::string& m) { log.push_back(m); });
  s.set("a.x", 2.0, ChangeOrigin::Remote);
  REQUIRE(log.size() == 1);
}

TEST_CASE("settings round-trip through JSON") {
  Settings s;
  s.declare_double("a.x", 1.0, 0.0, 10.0, "", "");
  s.declare_bool("a.on", false, "");
  s.set("a.x", 7.0);
  s.set("a.on", true);
  auto j = s.to_json();
  Settings t;
  t.declare_double("a.x", 1.0, 0.0, 10.0, "", "");
  t.declare_bool("a.on", false, "");
  auto problems = t.load_json(j, ChangeOrigin::Profile);
  REQUIRE(problems.empty());
  REQUIRE(t.to_json() == j);
}
