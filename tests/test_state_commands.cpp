#include <catch2/catch_test_macros.hpp>

#include "openiris/commands.hpp"
#include "openiris/state.hpp"

using namespace oi;

TEST_CASE("only allowed transitions happen") {
  StateMachine m;
  REQUIRE(m.state() == State::Idle);
  REQUIRE_FALSE(m.transition(State::Recording));
  REQUIRE(m.transition(State::Starting));
  REQUIRE(m.transition(State::Tracking));
  REQUIRE(m.transition(State::Recording));
  REQUIRE_FALSE(m.transition(State::Calibrating));
  REQUIRE(m.transition(State::Tracking));
  REQUIRE(m.transition(State::Stopping));
  REQUIRE(m.transition(State::Idle));
}

TEST_CASE("any state can fail, and errors recover through idle") {
  StateMachine m;
  m.transition(State::Starting);
  m.fail("camera unplugged");
  REQUIRE(m.state() == State::Error);
  REQUIRE(m.last_error() == "camera unplugged");
  REQUIRE(m.transition(State::Idle));
}

TEST_CASE("listeners see every transition") {
  StateMachine m;
  std::vector<std::pair<State, State>> seen;
  m.on_change([&](State a, State b) { seen.emplace_back(a, b); });
  m.transition(State::Starting);
  m.transition(State::Tracking);
  REQUIRE(seen.size() == 2);
  REQUIRE(seen[1].second == State::Tracking);
}

TEST_CASE("commands run only in their allowed states") {
  StateMachine m;
  CommandRegistry r(m);
  int runs = 0;
  r.add({"recording.start", "", StateSet{State::Tracking}, [&](const Json&) {
           ++runs;
           return Json::object();
         }});
  REQUIRE_THROWS_AS(r.invoke("recording.start"), CommandError);
  REQUIRE_FALSE(r.available("recording.start"));
  m.transition(State::Starting);
  m.transition(State::Tracking);
  REQUIRE(r.available("recording.start"));
  r.invoke("recording.start");
  REQUIRE(runs == 1);
  REQUIRE_THROWS_AS(r.invoke("no.such.command"), CommandError);
}

TEST_CASE("command failures become CommandErrors") {
  StateMachine m;
  CommandRegistry r(m);
  r.add({"boom", "", StateSet::all(), [](const Json&) -> Json { throw std::runtime_error("nope"); }});
  REQUIRE_THROWS_AS(r.invoke("boom"), CommandError);
}
