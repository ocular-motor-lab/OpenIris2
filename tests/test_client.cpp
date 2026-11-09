// The client an interface talks to (ENGINE-SPEC 6), here with the engine in the same process.
#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <functional>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "openiris/clock.hpp"
#include "openiris/engine.hpp"
#include "openiris/local_client.hpp"

using namespace oi;

namespace {

bool wait_for(const std::function<bool()>& done, double seconds) {
  const double end = now() + seconds;
  while (now() < end) {
    if (done()) return true;
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
  return done();
}

}  // namespace

TEST_CASE("client: commands go through the engine's registry, and say why they're refused") {
  Engine e;
  LocalClient c(e);
  CHECK(c.local());
  CHECK(c.call("source.synthetic").at("source") == "synthetic");
  CHECK_THROWS_AS(c.call("no.such.command"), CommandError);
  CHECK_THROWS_AS(c.call("recording.start"), CommandError);  // not while idle
  CHECK(c.available("tracking.start"));
  CHECK_FALSE(c.available("recording.stop"));
  CHECK_FALSE(c.available("no.such.command"));
}

TEST_CASE("client: run() doesn't wait; its replies come from poll(), in order, on the caller's thread") {
  Engine e;
  e.tracker().settings().set("source.synthetic.frame_rate", 500.0);
  LocalClient c(e);
  std::vector<std::string> replies;
  const auto caller = std::this_thread::get_id();
  bool same_thread = true;
  auto note = [&](const std::string& name) {
    return [&, name](const Client::Reply& r) {
      same_thread = same_thread && std::this_thread::get_id() == caller;
      replies.push_back(name + (r.ok ? ": ok" : ": " + r.error));
    };
  };
  c.run("tracking.start", {}, note("start"));
  c.run("recording.stop", {}, note("stop recording"));  // refused: not recording
  c.run("event.add", {{"message", "hello"}}, note("event"));
  c.run("event.add", {{"message", "no reply wanted"}});
  REQUIRE(wait_for([&] { return c.status().state == State::Tracking; }, 5.0));
  CHECK(replies.empty());  // nothing until poll()
  REQUIRE(wait_for([&] {
    c.poll();
    return replies.size() == 3;
  }, 5.0));
  CHECK(same_thread);
  CHECK(replies[0] == "start: ok");
  CHECK(replies[1].rfind("stop recording: ", 0) == 0);
  CHECK(replies[1] != "stop recording: ok");
  CHECK(replies[2] == "event: ok");
  c.call("tracking.stop");
  CHECK(c.status().state == State::Idle);
}

TEST_CASE("client: queries are the commands' replies, fresh after a command and after poll()") {
  Engine e;
  LocalClient c(e);
  const auto list = c.query("pipeline.list");
  CHECK(list->at("in_use") == e.tracker().pipeline_config());
  CHECK(c.query("pipeline.list") == list);  // the same reply until something changes
  CHECK(c.query("analysis.list")->at("running") == e.tracker().analysis_config());
  CHECK(c.query("calibration.list")->at("in_use") == e.tracker().calibration_config());
  CHECK(c.query("source.describe")->at("id") == e.tracker().source_contract().at("id"));
  CHECK(c.query("status")->at("state") == "idle");
  CHECK(c.query("status")->contains("clients"));  // the engine's status
  CHECK_THROWS_AS(c.query("tracking.start"), std::invalid_argument);

  // A command through the client: the next query sees what it changed.
  c.call("pipeline.set", {{"slot", "glints"}, {"stage", ""}});
  const auto after = c.query("pipeline.list");
  CHECK(after != list);
  CHECK(after->at("in_use") == e.tracker().pipeline_config());
  CHECK(after->at("in_use") != list->at("in_use"));

  // A change made elsewhere (a remote client, the tracker directly) shows after poll().
  e.tracker().set_pipeline_stage("glints", "glints.blob");
  CHECK(c.query("pipeline.list") == after);
  c.poll();
  CHECK(c.query("pipeline.list")->at("in_use") == list->at("in_use"));
}

TEST_CASE("client: the status is the tracker's statistics") {
  Engine e;
  LocalClient c(e);
  CHECK(c.status().state == State::Idle);
  c.call("tracking.start");
  CHECK(c.status().state == State::Tracking);
  CHECK(c.status().source == "synthetic");
  c.call("tracking.stop");
}

TEST_CASE("client: going away with commands waiting doesn't hang or run them") {
  Engine e;
  {
    LocalClient c(e);
    c.run("tracking.start");
    for (int i = 0; i < 100; ++i) c.run("event.add", {{"message", "queued " + std::to_string(i)}});
  }  // waits for the command running, drops the rest
  const State st = e.tracker().state();
  CHECK((st == State::Idle || st == State::Tracking));
  e.tracker().stop();
  CHECK(e.tracker().state() == State::Idle);
}

TEST_CASE("client: asking a query doesn't log it; changing something does") {
  Engine e;
  LocalClient c(e);
  auto commands_logged = [&] {
    int n = 0;
    for (const auto& ev : e.tracker().recent_events()) n += ev.source == "command" ? 1 : 0;
    return n;
  };
  const int before = commands_logged();
  for (int frame = 0; frame < 20; ++frame) {
    c.poll();
    for (const char* q : {"status", "pipeline.list", "analysis.list", "calibration.list", "calibration.status",
                          "models.list", "profile.list", "recording.outputs", "source.describe", "plugins.describe"}) {
      CHECK(c.query(q));
    }
  }
  CHECK(commands_logged() == before);
  // recording.outputs with parameters changes the record list: logged.
  c.call("recording.outputs", {{"outputs", {"oi/pupil/*"}}});
  CHECK(commands_logged() == before + 1);
  CHECK(c.query("recording.outputs")->at("outputs") == Json::array({"oi/pupil/*"}));
}
