// The whole engine with synthetic eyes: live path, recording, playback of a recording.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <filesystem>
#include <fstream>
#include <random>
#include <regex>
#include <set>
#include <stdexcept>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include <nlohmann/json.hpp>

#include "openiris/clock.hpp"
#include "openiris/component_catalog.hpp"
#include "openiris/latency.hpp"
#include "openiris/outputs.hpp"
#include "openiris/pipeline.hpp"
#include "openiris/synthetic.hpp"
#include "openiris/plugin_loader.hpp"
#include "openiris/tracker.hpp"
#include "openiris/version.hpp"
#include "openiris/video_source.hpp"
#include "test_family.hpp"

using namespace oi;
namespace fs = std::filesystem;

namespace {

fs::path temp_folder(const std::string& name) {
  static std::mt19937_64 rng(std::random_device{}());
  fs::path p = fs::temp_directory_path() / ("openiris2-test-" + name + "-" + std::to_string(rng()));
  fs::create_directories(p);
  return p;
}

// OI_TEST_TIME_SCALE stretches time limits, for slow builds (sanitizers) and slow machines.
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

// Prints a step marker immediately (stderr is unbuffered), so a CI log shows how far a test got.
void step(const std::string& what) { std::fprintf(stderr, "[step] %s\n", what.c_str()); }

// Aborts a test that runs far too long, printing the engine's state first: a hang then shows up
// in the CI log with its context instead of as a bare timeout.
class Watchdog {
 public:
  Watchdog(const Tracker& t, double seconds) : tracker_(t) {
    thread_ = std::thread([this, seconds] {
      std::unique_lock lock(m_);
      if (!cv_.wait_for(lock, std::chrono::duration<double>(seconds * time_scale()), [&] { return done_; })) {
        std::fprintf(stderr, "WATCHDOG: test still running after %.0f s. Engine status:\n%s\n", seconds * time_scale(),
                     tracker_.stats_json().dump(2).c_str());
        std::fflush(stderr);
        std::abort();
      }
    });
  }
  ~Watchdog() {
    {
      std::lock_guard lock(m_);
      done_ = true;
    }
    cv_.notify_all();
    thread_.join();
  }

 private:
  const Tracker& tracker_;
  std::mutex m_;
  std::condition_variable cv_;
  bool done_ = false;
  std::thread thread_;
};

// Removes a temporary folder without throwing: on Windows a file still open elsewhere can't be
// deleted, and a leftover temporary folder mustn't fail a test.
void remove_folder(const fs::path& p) {
  std::error_code ec;
  fs::remove_all(p, ec);
}

std::size_t count_lines(const fs::path& p) {
  std::ifstream in(p);
  std::size_t n = 0;
  std::string line;
  while (std::getline(in, line)) ++n;
  return n;
}

std::vector<std::string> split_tabs(const std::string& line) {
  std::vector<std::string> cells;
  std::stringstream s(line);
  std::string cell;
  while (std::getline(s, cell, '\t')) cells.push_back(cell);
  return cells;
}

}  // namespace

TEST_CASE("the tracker starts, tracks synthetic eyes in real time, and stops") {
  Tracker t;
  Watchdog dog(t, 90);
  t.settings().set("source.cameras.synthetic.frame_rate", 500.0);
  t.commands().invoke("tracking.start");
  REQUIRE(t.state() == State::Tracking);
  REQUIRE(wait_for([&] { return t.stats().live_processed > 200; }, 5.0));
  auto s = t.latest_sample();
  REQUIRE(s);
  REQUIRE(s->read<out::PupilCenter>(Eye::Left).good());
  REQUIRE(s->read<out::PupilCenter>(Eye::Right).good());
  const auto st = t.stats();
  REQUIRE(st.pool_exhausted == 0);
  // Generous: CI machines are small shared VMs with fewer cores than our spinning threads. The
  // benchmark measures the real target on the reference machine.
  REQUIRE(st.latency.median < 0.05);
  t.commands().invoke("tracking.stop");
  REQUIRE(t.state() == State::Idle);
}

TEST_CASE("offline pacing processes every frame set") {
  Tracker t;
  Watchdog dog(t, 90);
  std::atomic<std::uint64_t> samples{0};
  t.on_sample([&](const SampleRef&) { samples.fetch_add(1); });
  t.commands().invoke("tracking.start", {{"pacing", "as_fast_as_possible"}});
  REQUIRE(wait_for([&] { return samples.load() >= 2000; }, 10.0));
  t.commands().invoke("tracking.stop");
  const auto st = t.stats();
  REQUIRE(st.live_skipped == 0);
  REQUIRE(st.unpaired == 0);  // offline, no frame is lost waiting for its partner
  REQUIRE(st.camera_gaps.size() == 2);
  REQUIRE(st.camera_gaps[0] == 0);
  REQUIRE(st.live_processed == st.framesets);
}

TEST_CASE("a mark is a log entry: with the frame it was made on while tracking, without one while idle") {
  const fs::path dir = fs::temp_directory_path() / ("openiris-test-marks-" + std::to_string(std::random_device{}()));
  start_log(dir, "marks");
  Tracker t;
  t.settings().set("source.cameras.synthetic.frame_rate", 250.0);
  t.commands().invoke("event.add", {{"message", "mark while idle"}});
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 20; }, 5.0));
  t.commands().invoke("event.add", {{"message", "mark while tracking"}, {"source", "stimulus"}});
  t.commands().invoke("tracking.stop");
  Json idle, tracking;
  std::ifstream in(log_path());
  for (std::string line; std::getline(in, line);) {
    const Json l = Json::parse(line, nullptr, false);
    if (!l.is_object()) continue;
    if (l["message"] == "mark while idle") idle = l;
    if (l["message"] == "mark while tracking") tracking = l;
  }
  REQUIRE_FALSE(idle.is_null());
  CHECK(idle["category"] == "mark");
  CHECK_FALSE(idle.contains("frame"));  // no timeline: the frame it would name is a past run's
  REQUIRE_FALSE(tracking.is_null());
  CHECK(tracking["category"] == "mark");
  CHECK(tracking["data"]["from"] == "stimulus");
  CHECK(tracking["frame"].get<std::uint64_t>() > 0);
  CHECK(tracking.contains("host_time"));
  // What the pipeline found isn't in the log: the record list picks which types a recording keeps.
  CHECK(record_list_has({"*"}, "saccade_start"));
  CHECK(record_list_has({"saccade_*"}, "saccade_start"));
  CHECK_FALSE(record_list_has({"oi/pupil/*"}, "saccade_start"));
  std::error_code ec;
  fs::remove_all(dir, ec);
}

TEST_CASE("one command chooses a source by its ID, and one lists a source's devices (PLUGINS-SPEC 25.6)") {
  Tracker t;
  // A tracker starts with the basic synthetic eyes, made by the registry and told their ID.
  CHECK(t.source()->id() == "oi.cameras.synthetic");
  CHECK(t.stats().source == "oi.cameras.synthetic");
  CHECK(t.source_contract().at("id") == "oi.cameras.synthetic");
  // Chosen by ID: its settings are under the address the ID gives, and the profile's source object is what was given.
  CHECK(t.commands().invoke("source.set", {{"type", "oi.cameras.rendered"}}).at("source") == "oi.cameras.rendered");
  CHECK(t.source()->id() == "oi.cameras.rendered");
  CHECK(t.source()->settings_prefix() == "source.cameras.rendered.");
  CHECK(t.settings().index_of("source.cameras.rendered.camera0.exposure") >= 0);
  CHECK(t.commands().invoke("source.describe").at("camera_type").at("type") == "oi.cameras.rendered");  // the profile's
  CHECK(t.commands().invoke("pipeline.list").at("steps").at("source").at("component") == "oi.cameras.rendered");
  // The type is needed, and is a source's ID: no earlier name is one, and a step's ID is no source's.
  auto refused = [&](const Json& params) {
    try {
      t.commands().invoke("source.set", params);
    } catch (const CommandError& e) {
      return std::string(e.what());
    }
    return std::string("accepted");
  };
  CHECK(refused(Json::object()).find("give the source") != std::string::npos);
  CHECK(refused({{"type", "synthetic"}}).find("unknown source type \"synthetic\"") != std::string::npos);
  CHECK(refused({{"type", "oi.pupil.centroid"}}).find("unknown source type") != std::string::npos);
  // A source that plays a person's files is opened with the playback commands, and one a tool makes is not chosen.
  CHECK(refused({{"type", "oi.cameras.video"}, {"files", {"a.mp4"}}}).find("playback.videos") != std::string::npos);
  CHECK(refused({{"type", "oi.cameras.recording"}, {"folder", "x"}}).find("playback.open") != std::string::npos);
  CHECK(refused({{"type", "oi.cameras.latency"}}).find("made by its own tool") != std::string::npos);
  // Its source object holds its type and what the type says it reads: the command refuses a key it does not read (a
  // webcam's device is its setting). A profile that has such a key loads, and says so (test_profiles.cpp).
  const std::string stray = refused({{"type", "oi.cameras.webcam"}, {"device", 1}});
  CHECK(stray.find("takes no \"device\"") != std::string::npos);
  CHECK(stray.find("source.cameras.webcam.") != std::string::npos);
  CHECK(refused({{"type", "oi.cameras.samples"}, {"frame_rte", 500}}).find("holds its type and \"files\", \"frame_rate\"") != std::string::npos);
  CHECK(t.source()->id() == "oi.cameras.rendered");  // nothing changed by the refusals
  // A source made by hand that was told no ID is refused before anything changes.
  try {
    t.use_source(std::make_unique<SyntheticEyeSource>());
    FAIL("used a source that was told no ID");
  } catch (const CommandError& e) {
    CHECK(std::string(e.what()).find("told no ID") != std::string::npos);
  }
  CHECK(t.source()->id() == "oi.cameras.rendered");
  // No command of a kind of source is left.
  for (const char* gone : {"source.synthetic", "source.samples", "source.webcam", "source.rendered"}) {
    INFO(gone);
    CHECK_FALSE(t.commands().available(gone));
  }
  // Its devices: refused for a source that lists none, and for an ID that is no source's.
  CHECK_THROWS_WITH(t.commands().invoke("source.devices", {{"type", "oi.cameras.synthetic"}}), Catch::Matchers::ContainsSubstring("lists no devices"));
  CHECK_THROWS_WITH(t.commands().invoke("source.devices", {{"type", "nonesuch"}}), Catch::Matchers::ContainsSubstring("unknown source type"));
  CHECK_THROWS_AS(t.commands().invoke("source.devices"), CommandError);
}

TEST_CASE("commands refuse actions in the wrong state") {
  Tracker t;
  REQUIRE_THROWS_AS(t.commands().invoke("recording.start"), CommandError);
  REQUIRE_THROWS_AS(t.commands().invoke("playback.pause"), CommandError);
  t.commands().invoke("tracking.start");
  REQUIRE_THROWS_AS(t.commands().invoke("source.set", {{"type", "oi.cameras.synthetic"}}), CommandError);
  REQUIRE_THROWS_AS(t.commands().invoke("playback.pause"), CommandError);  // synthetic can't seek
  t.commands().invoke("tracking.stop");
}

TEST_CASE("a recording keeps every frame set and plays back as a seekable source") {
  const fs::path data = temp_folder("session");
  std::string folder;
  std::uint64_t written = 0;
  {
    Tracker t;
    Watchdog dog(t, 60);
    t.settings().set("source.cameras.synthetic.frame_rate", 500.0);
    t.settings().set("recording.folder", data.string());
    step("record: start tracking");
    t.commands().invoke("tracking.start");
    folder = t.commands().invoke("recording.start", {{"name", "test"}}).at("folder").get<std::string>();
    t.commands().invoke("event.add", {{"message", "stimulus on"}});
    step("record: waiting for 300 frame sets");
    REQUIRE(wait_for([&] { return t.stats().recorder.framesets_written > 300; }, 5.0));
    step("record: stopping");
    t.commands().invoke("recording.stop");
    t.commands().invoke("tracking.stop");
    step("record: stopped");
  }

  // The sidecar's summary is written when the recording closes.
  nlohmann::json side;
  {
    std::ifstream in(fs::path(folder) / "test_samples.json");
    side = nlohmann::json::parse(in);
  }
  REQUIRE(side["summary"]["framesets_dropped_by_recording"] == 0);
  // The exact build that made it (SPEC 5.1).
  REQUIRE(side["software"]["version"] == std::string(oi::version()));
  REQUIRE(side["software"]["build"] == oi::build_id());
  REQUIRE(side["software"]["commit"] == std::string(oi::git_commit()));
  // And the plugins that were loaded, with the core build each was built with (PLUGINS-SPEC 17.7).
  REQUIRE(side["plugins"].is_array());
  for (const auto& m : oi::plugin_modules()) {
    if (m.status != "loaded" && m.status != "built in") continue;
    bool listed = false;
    for (const auto& p : side["plugins"]) listed = listed || (p["name"] == m.name && p["built_with"] == m.core_build);
    REQUIRE(listed);
  }
  written = side["summary"]["framesets_recorded"].get<std::uint64_t>();
  REQUIRE(written > 300);
  // Only the columns of outputs the pipeline produces: the pupil and glints, not the head or iris.
  {
    std::set<std::string> names;
    for (const auto& c : side["columns"]) names.insert(c["name"].get<std::string>());
    REQUIRE(names.count("frame_number"));
    REQUIRE(names.count("left_pupil_center_x"));
    REQUIRE(names.count("left_glints_1_position_x"));
    REQUIRE_FALSE(names.count("head_orientation_quaternion_w"));
    REQUIRE_FALSE(names.count("head_angles_h"));
    REQUIRE_FALSE(names.count("left_iris_center_x"));
  }
  REQUIRE(side["conventions"].contains("quaternion_order"));
  // Pixels, clocks and signs (#96, SPEC 9.1, 9.5): each camera's mounting and what its hw_timestamp is, the time of day at host_time 0, a sign for every column.
  {
    REQUIRE(side["source"]["cameras"].size() == 2);
    for (const auto& cam : side["source"]["cameras"]) {
      CHECK(cam["rotation"] == 0);  // the rig's rotation: the frames turned this much clockwise before anything saw them
      CHECK(cam["mirror"].is_boolean());
      CHECK(cam["clock"] == "simulated");  // the synthetic eyes' time from 0
    }
    // "2026-11-27T14:32:07.250-08:00": the time of day with milliseconds and its UTC offset, at host_time = 0, and the times it started and stopped on the same form.
    const std::regex time_of_day(R"(^\d{4}-\d\d-\d\dT\d\d:\d\d:\d\d\.\d{3}[+-]\d\d:\d\d$)");
    for (const char* key : {"started", "finished", "host_time_zero"}) {
      INFO(key << " = " << side[key]);
      REQUIRE(side[key].is_string());
      CHECK(std::regex_match(side[key].get<std::string>(), time_of_day));
    }
    CHECK(side["started"].get<std::string>() >= side["host_time_zero"].get<std::string>());  // the program started before the recording did
    for (const auto& c : side["columns"]) {
      INFO(c["name"]);
      CHECK(c.contains("signs"));
      CHECK(c.contains("units"));
    }
    for (const auto& c : side["columns"]) {
      if (c["name"] == "left_pupil_center_x") CHECK(c["signs"] == "+ right");
      if (c["name"] == "left_pupil_center_y") CHECK(c["signs"] == "+ down");
      if (c["name"] == "host_time") CHECK(c["units"] == "s");
      if (c["name"] == "left_pupil_center_x") CHECK(c["decimals"] == 4);  // px: what the file is rounded to
      if (c["name"] == "left_pupil_center_status") CHECK_FALSE(c.contains("decimals"));
    }
  }

  // frames.tsv: a header and one line per camera per recorded frame set.
  REQUIRE(count_lines(fs::path(folder) / "test_frames.tsv") == 1 + 2 * written);
  // The session's log has the event.
  {
    std::ifstream ev(fs::path(folder) / "test_log.jsonl");
    std::stringstream ss;
    ss << ev.rdbuf();
    REQUIRE(ss.str().find("stimulus on") != std::string::npos);
  }

  // Play it back as fast as possible, without looping: every recorded frame set is tracked.
  Tracker t;
  Watchdog dog(t, 60);
  step("playback: opening the recording");
  t.commands().invoke("playback.open", {{"path", folder}, {"loop", false}});
  REQUIRE(t.source()->capabilities().seekable);
  REQUIRE(t.source()->frame_count() == static_cast<std::int64_t>(written));
  CHECK(t.source()->cameras()[0].clock == CameraClock::Simulated);  // a played recording's camera has the clock it was recorded with
  std::atomic<std::uint64_t> good{0};
  t.on_sample([&](const SampleRef& s) {
    if (s->read<out::PupilCenter>(Eye::Left).good() && s->read<out::PupilCenter>(Eye::Right).good()) good.fetch_add(1);
  });
  step("playback: start");
  t.commands().invoke("tracking.start", {{"pacing", "as_fast_as_possible"}});
  REQUIRE(wait_for([&] { return t.stats().live_processed >= written; }, 10.0));
  step("playback: stopping");
  t.commands().invoke("tracking.stop");
  step("playback: stopped");
  REQUIRE(good.load() == written);
  remove_folder(data);
}

TEST_CASE("pausing a recording keeps re-processing the same frame") {
  const fs::path data = temp_folder("pause");
  std::string folder;
  {
    Tracker t;
    t.settings().set("source.cameras.synthetic.frame_rate", 200.0);
    t.settings().set("recording.folder", data.string());
    t.commands().invoke("tracking.start");
    folder = t.commands().invoke("recording.start", {{"name", "p"}}).at("folder").get<std::string>();
    REQUIRE(wait_for([&] { return t.stats().recorder.framesets_written > 100; }, 5.0));
    t.commands().invoke("tracking.stop");
  }
  Tracker t;
  Watchdog dog(t, 60);
  t.commands().invoke("playback.open", {{"path", folder}});
  t.commands().invoke("tracking.start");
  t.commands().invoke("playback.pause");
  t.commands().invoke("playback.seek", {{"position", 50}});
  REQUIRE(wait_for([&] {
    auto s = t.latest_sample();
    return s && s->info.source_position == 50;
  }, 3.0));
  const auto before = t.stats().live_processed;
  std::this_thread::sleep_for(std::chrono::milliseconds(300));
  auto s = t.latest_sample();
  REQUIRE(s->info.source_position == 50);               // still the same frame
  REQUIRE(t.stats().live_processed > before + 3);  // but processed again and again
  t.commands().invoke("tracking.stop");
  remove_folder(data);
}

TEST_CASE("starting and stopping many times never hangs or leaks frames") {
  Tracker t;
  Watchdog dog(t, 90);
  t.settings().set("source.cameras.synthetic.frame_rate", 1000.0);
  for (int i = 0; i < 40; ++i) {
    t.start(i % 2 == 0 ? Pacing::RealTime : Pacing::AsFastAsPossible);
    std::this_thread::sleep_for(std::chrono::milliseconds(5 + (i % 7) * 3));
    t.stop();
    REQUIRE(t.state() == State::Idle);
  }
  const auto st = t.stats();
  // After stopping, only the frames kept for display are out of the pool.
  REQUIRE(st.pool_in_use <= 2);
}

TEST_CASE("the live helper hands every frame set back (no lost wakeups)", "[slow]") {
  Tracker t;
  Watchdog dog(t, 90);
  std::atomic<std::uint64_t> both{0};
  t.on_sample([&](const SampleRef& s) {
    if (s->view_info(Eye::Left)->tracked && s->view_info(Eye::Right)->tracked) both.fetch_add(1);
  });
  t.start(Pacing::AsFastAsPossible);
  const bool done = wait_for([&] { return both.load() >= 10000; }, 60.0);
  INFO("frame sets with both eyes: " << both.load() << ", state " << to_string(t.state()));
  REQUIRE(done);
  t.stop();
}

namespace {
// An eye step that fails on the left eye; on the right eye it takes a while first.
class ThrowsOnLeftStage : public Stage {
 public:
  void declare(Declarations& d) override { d.describe("Throws on the left eye", "For tests", "For a test.", "Writes nothing."); }
  void process(ViewContext& v) override {
    if (v.eye() == Eye::Left) throw std::runtime_error("the left eye's step failed");
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    right_done = true;
  }
  static inline std::atomic<bool> right_done{false};
};
}  // namespace

TEST_CASE("an eye's step that throws: tracking goes to its error state once the other eye is done with the frame") {
  // The left eye on the live thread, the right eye on the helper, on the same frame set and sample:
  // the live thread lets go of them (and says why tracking failed) only after the helper is done.
  declare_test_family();
  StageRegistry::instance().add({"test", "throws_on_left", "Throws on the left eye (tests).", [] { return std::make_unique<ThrowsOnLeftStage>(); }});
  ThrowsOnLeftStage::right_done = false;
  Tracker t;
  Watchdog dog(t, 90);
  t.add_step("oi.test.throws_on_left");
  REQUIRE(t.plugin_problems().empty());
  t.start(Pacing::AsFastAsPossible);
  REQUIRE(wait_for([&] { return t.state() == State::Error; }, 10.0));
  CHECK(ThrowsOnLeftStage::right_done);
  const auto st = t.stats();
  CHECK(st.error == "live: the left eye's step failed");
  CHECK_FALSE(st.finished);
  CHECK_FALSE(t.wait_until_finished(0.1));
  // The failed run waits for a stop (the cameras are still held); Start is not offered until then, and works after.
  CHECK_FALSE(t.commands().available("tracking.start"));
  CHECK(t.commands().available("tracking.stop"));
  t.commands().invoke("tracking.stop");
  REQUIRE(t.state() == State::Idle);
  REQUIRE(t.commands().available("tracking.start"));
  t.remove_step("oi.test.throws_on_left");
  t.commands().invoke("tracking.start");
  CHECK(t.state() == State::Tracking);
  t.commands().invoke("tracking.stop");
  CHECK(t.state() == State::Idle);
}

TEST_CASE("a start that fails leaves the engine idle, the source closed and the rig editable, and Start works again once fixed") {
  Tracker t;
  // The rig says one camera and the source was made with two: Start refuses (the source is opened, then let go).
  REQUIRE(t.settings().set("rig.cameras", std::int64_t{1}, ChangeOrigin::Code).empty());
  CHECK_THROWS_WITH(t.commands().invoke("tracking.start"), Catch::Matchers::ContainsSubstring("the rig has 1 camera and the source 2"));
  CHECK(t.state() == State::Idle);
  CHECK(t.commands().available("tracking.start"));
  CHECK(t.settings().set("rig.cameras", std::int64_t{2}, ChangeOrigin::Code).empty());
  t.commands().invoke("tracking.start");
  CHECK(t.state() == State::Tracking);
  t.commands().invoke("tracking.stop");
  CHECK(t.state() == State::Idle);
}

TEST_CASE("processing a recording tracks every frame set into a new session and finishes") {
  const fs::path data = temp_folder("process");
  std::string folder;
  std::uint64_t recorded = 0;
  {
    Tracker t;
    t.settings().set("source.cameras.synthetic.frame_rate", 500.0);
    t.settings().set("recording.folder", data.string());
    t.commands().invoke("tracking.start");
    folder = t.commands().invoke("recording.start", {{"name", "orig"}}).at("folder").get<std::string>();
    REQUIRE(wait_for([&] { return t.stats().recorder.framesets_written > 400; }, 5.0));
    t.commands().invoke("tracking.stop");
    std::ifstream in(fs::path(folder) / "orig_samples.json");
    recorded = nlohmann::json::parse(in)["summary"]["framesets_recorded"].get<std::uint64_t>();
  }
  Tracker t;
  t.settings().set("recording.folder", data.string());
  // A recording plays back with no flip (its frames are flipped back already): the rig it opens with.
  for (int c = 0; c < 8; ++c) REQUIRE(t.settings().set("rig.camera" + std::to_string(c) + ".mirror", false).empty());
  const std::uint64_t version = t.settings().snapshot()->version();
  const std::string out = t.commands().invoke("processing.run", {{"path", folder}, {"name", "proc"}}).at("folder").get<std::string>();
  REQUIRE(t.wait_until_finished(30.0 * time_scale()));
  REQUIRE(t.stats().finished);
  t.commands().invoke("tracking.stop");
  REQUIRE(t.state() == State::Idle);
  // One sample per recorded frame set, and no raw video in the processed session.
  REQUIRE(count_lines(fs::path(out) / "proc_samples.tsv") == 1 + recorded);
  for (const auto& file : fs::directory_iterator(out)) REQUIRE(file.path().filename().string().find("_cam") == std::string::npos);
  // Processing leaves the settings alone: the raw video setting as it was, and the settings' version too.
  REQUIRE(t.settings().to_json()["recording.raw_video"] == true);
  CHECK(t.settings().snapshot()->version() == version);
  remove_folder(data);
}

TEST_CASE("a non-looping source in real time also finishes") {
  const fs::path data = temp_folder("rtfinish");
  std::string folder;
  {
    Tracker t;
  Watchdog dog(t, 90);
    t.settings().set("source.cameras.synthetic.frame_rate", 1000.0);
    t.settings().set("recording.folder", data.string());
    t.commands().invoke("tracking.start");
    folder = t.commands().invoke("recording.start", {{"name", "f"}}).at("folder").get<std::string>();
    REQUIRE(wait_for([&] { return t.stats().recorder.framesets_written > 200; }, 5.0));
    t.commands().invoke("tracking.stop");
  }
  Tracker t;
  t.commands().invoke("playback.open", {{"path", folder}, {"loop", false}});
  t.commands().invoke("tracking.start");
  REQUIRE(t.wait_until_finished(10.0 * time_scale()));
  t.commands().invoke("tracking.stop");
  remove_folder(data);
}

TEST_CASE("random commands from several threads never crash, hang or leak", "[slow]") {
  const fs::path data = temp_folder("fuzz");
  {
    Tracker t;
    t.settings().set("source.cameras.synthetic.frame_rate", 1000.0);
    t.settings().set("recording.folder", data.string());
    t.settings().set("recording.raw_video", false);
    std::atomic<bool> stop{false};
    std::atomic<int> ran{0};
    auto worker = [&](unsigned seed) {
      std::mt19937 rng(seed);
      const std::vector<std::pair<std::string, Json>> commands = {
          {"tracking.start", Json::object()},
          {"tracking.stop", Json::object()},
          {"recording.start", {{"name", "fuzz"}}},
          {"recording.stop", Json::object()},
          {"settings.set", {{"path", "pipeline.pupil.threshold"}, {"value", 55}}},
          {"settings.set", {{"path", "pipeline.pupil.threshold"}, {"value", 65}}},
          {"settings.set", {{"path", "source.cameras.synthetic.noise"}, {"value", 4.0}}},
          {"event.add", {{"message", "fuzz"}}},
          {"status", Json::object()},
          {"playback.pause", Json::object()},
      };
      while (!stop) {
        const auto& [name, params] = commands[rng() % commands.size()];
        try {
          t.commands().invoke(name, params);
        } catch (const CommandError&) {
          // Refusals in the wrong state are expected.
        }
        ran.fetch_add(1);
        std::this_thread::sleep_for(std::chrono::microseconds(rng() % 3000));
      }
    };
    std::vector<std::thread> threads;
    for (unsigned i = 0; i < 3; ++i) threads.emplace_back(worker, 100 + i);
    std::this_thread::sleep_for(std::chrono::duration<double>(3.0 * std::min(time_scale(), 4.0)));
    stop = true;
    for (auto& th : threads) th.join();
    INFO("commands run: " << ran.load());
    REQUIRE(ran.load() > 50);  // enough to have exercised it; the point is no crash, hang or leak
    t.stop();
    REQUIRE(t.state() == State::Idle);
    // What stays held after stopping, for display: the newest frame set the cameras gave and the
    // newest one processed. The same set usually, but not when the live path was skipping sets:
    // at most two frames per camera, never more (a leak would grow).
    REQUIRE(t.stats().pool_in_use <= 2 * t.source()->cameras().size());
  }
  remove_folder(data);
}

TEST_CASE("a recording can be read while it's still being written") {
  const fs::path data = temp_folder("live-read");
  Tracker t;
  Watchdog dog(t, 90);
  t.settings().set("source.cameras.synthetic.frame_rate", 500.0);
  t.settings().set("recording.folder", data.string());
  t.settings().set("recording.video_format", "oivid");  // read below with OividReader
  t.commands().invoke("tracking.start");
  const std::string folder = t.commands().invoke("recording.start", {{"name", "lr"}}).at("folder").get<std::string>();
  REQUIRE(wait_for([&] { return t.stats().recorder.framesets_written > 200; }, 5.0));
  // Read while the writer keeps going: everything up to the last complete frame is valid.
  {
    OividReader r(fs::path(folder) / "lr_cam0.oivid");
    REQUIRE(r.size() > 0);
    FramePool pool(1, 320, 240);
    FrameRef f = pool.acquire();
    r.read(r.size() - 1, *f.writable());
    REQUIRE(f->width() == 320);
    std::ifstream side(fs::path(folder) / "lr_samples.json");
    REQUIRE(nlohmann::json::parse(side).contains("columns"));  // the first sidecar is already there
  }
  t.commands().invoke("tracking.stop");
  remove_folder(data);
}

TEST_CASE("recordings started within the same second never share a folder") {
  const fs::path data = temp_folder("unique");
  {
    Tracker t;
    Watchdog dog(t, 60);
    t.settings().set("recording.folder", data.string());
    t.settings().set("recording.raw_video", false);
    t.start();
    std::set<std::string> folders;
    for (int i = 0; i < 4; ++i) {
      folders.insert(t.start_recording("same"));
      t.stop_recording();
    }
    t.stop();
    REQUIRE(folders.size() == 4);
  }
  remove_folder(data);
}

TEST_CASE("a recording's folder is participant_session_time, and the participant is kept") {
  const fs::path data = temp_folder("participant");
  {
    Tracker t;
    Watchdog dog(t, 60);
    t.settings().set("recording.folder", data.string());
    t.settings().set("recording.raw_video", false);
    t.start();
    const fs::path anonymous = t.start_recording("baseline");
    t.stop_recording();
    REQUIRE(anonymous.filename().string().rfind("baseline_", 0) == 0);
    REQUIRE(t.settings().set("recording.participant", std::string("P012")).empty());
    const fs::path named = t.start_recording("baseline");
    t.stop_recording();
    t.stop();
    REQUIRE(named.filename().string().rfind("P012_baseline_", 0) == 0);
    // Saved with the recording's settings (the sidecar).
    bool found = false;
    for (const auto& e : fs::recursive_directory_iterator(named)) {
      if (e.path().extension() != ".json") continue;
      std::ifstream in(e.path());
      const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
      if (text.find("\"recording.participant\": \"P012\"") != std::string::npos) found = true;
    }
    REQUIRE(found);
  }
  remove_folder(data);
}

TEST_CASE("choosing a camera doesn't open it; starting does, and a missing one fails clearly") {
  if (!video_files_supported()) SKIP("built without OpenCV");
  Tracker t;
  // Index 99: no such camera. Choosing it touches no device (UI-SPEC 4), so it succeeds, also on
  // macOS without asking for camera access.
  t.commands().invoke("source.set", {{"type", "oi.cameras.webcam"}});
  t.commands().invoke("settings.set", {{"path", "source.cameras.webcam.camera0.device"}, {"value", 99}});
  REQUIRE(t.source()->id() == "oi.cameras.webcam");
  REQUIRE(t.state() == State::Idle);
#if defined(__APPLE__)
  // Starting would open the camera, and macOS would ask the user for camera access.
  SKIP("starting would trigger macOS's camera permission prompt");
#endif
  REQUIRE_THROWS_AS(t.commands().invoke("tracking.start"), CommandError);
  REQUIRE(t.state() == State::Idle);
  t.commands().invoke("source.set", {{"type", "oi.cameras.synthetic"}});  // still usable afterwards
  t.commands().invoke("tracking.start");
  t.commands().invoke("tracking.stop");
}

TEST_CASE("one camera seeing both eyes: halves by default, regions when set, kept in recordings") {
  const fs::path data = temp_folder("layout");
  std::string folder;
  {
    // The latency simulation is one camera showing two "pupils" side by side: a good stand-in.
    Tracker t;
    Watchdog dog(t, 60);
    // A camera set to see both eyes, with no regions: halves, facing the subject (the subject's
    // left eye is in the right half of the image).
    REQUIRE(t.settings().set("rig.camera0.sees", std::string("both eyes")).empty());
    REQUIRE(t.settings().set("rig.camera1.sees", std::string("nothing")).empty());
    auto h = t.eye_mapping();
    REQUIRE(h[0].camera == 0);
    REQUIRE(h[1].camera == 0);
    REQUIRE(h[0].region.x == 160);
    REQUIRE(h[1].region.x == 0);
    // A source that maps both eyes itself keeps its regions.
    t.use_source(told("oi.cameras.latency", std::make_unique<LatencySimulationSource>()));
    REQUIRE(t.settings().set("rig.camera0.mirror", false).empty());  // not behind a mirror: its halves are as it draws them
    REQUIRE(t.settings().to_json()["rig.camera0.sees"] == "both eyes");
    const auto m = t.eye_mapping();
    REQUIRE(m[0].camera == 0);
    REQUIRE(m[1].camera == 0);
    REQUIRE(m[0].region.x == 0);  // as the latency source says: left "eye" in the left half
    REQUIRE(m[1].region.x == 160);
    t.settings().set("recording.folder", data.string());
    t.start();
    folder = t.start_recording("split");
    REQUIRE(wait_for([&] {
      auto s = t.latest_sample();
      return s && s->read<out::PupilCenter>(Eye::Left).good() && s->read<out::PupilCenter>(Eye::Right).good();
    }, 5.0));
    const auto s = t.latest_sample();
    REQUIRE(s->read<out::PupilCenter>(Eye::Left)->center.x < 160);  // found in its own half, full-sensor coordinates
    REQUIRE(s->read<out::PupilCenter>(Eye::Right)->center.x > 160);
    t.stop();

    // Only the right eye, in a region.
    REQUIRE(t.settings().set("rig.camera0.sees", std::string("right eye")).empty());
    t.settings().set("eyes.right.width", std::int64_t{160});
    t.settings().set("eyes.right.height", std::int64_t{240});
    const auto c = t.eye_mapping();
    REQUIRE_FALSE(c[0].tracked());
    REQUIRE(c[1].region.width == 160);
  }
  // The recording keeps the mapping it was made with, and plays back with it.
  Tracker t;
  t.commands().invoke("playback.open", {{"path", folder}});
  const auto m = t.source()->eye_mapping();
  REQUIRE(m[0].region.x == 0);
  REQUIRE(m[1].region.width == 160);
  remove_folder(data);
}

TEST_CASE("eye regions are within what the camera sends: halves of its ROI, regions cut to it") {
  Tracker t;
  REQUIRE(t.settings().set("rig.camera0.sees", std::string("both eyes")).empty());
  REQUIRE(t.settings().set("rig.camera1.sees", std::string("nothing")).empty());
  // The camera sends part of its 320 × 240 sensor: 200 × 180 from (40, 30). The ROI stays the
  // camera's; the eye regions are where the eye steps look within it.
  t.settings().set("source.cameras.synthetic.camera0.roi.x", std::int64_t{40});
  t.settings().set("source.cameras.synthetic.camera0.roi.y", std::int64_t{30});
  t.settings().set("source.cameras.synthetic.camera0.roi.width", std::int64_t{200});
  t.settings().set("source.cameras.synthetic.camera0.roi.height", std::int64_t{180});
  auto is = [](const Rect& r, int x, int y, int w, int h) {
    INFO(r.x << ", " << r.y << ", " << r.width << " × " << r.height);
    return r.x == x && r.y == y && r.width == w && r.height == h;
  };
  // Halves of what it sends, not of the sensor (the subject's left eye on the right).
  auto m = t.eye_mapping();
  CHECK(is(m[0].region, 140, 30, 100, 180));
  CHECK(is(m[1].region, 40, 30, 100, 180));
  // A region set on the sensor (to leave out a shadow, say) stays where it was drawn, cut to what
  // the camera sends.
  t.settings().set("eyes.left.x", std::int64_t{200});
  t.settings().set("eyes.left.y", std::int64_t{0});
  t.settings().set("eyes.left.width", std::int64_t{100});
  t.settings().set("eyes.left.height", std::int64_t{100});
  m = t.eye_mapping();
  CHECK(is(m[0].region, 200, 30, 40, 70));
  // Wholly outside: ignored, the half again.
  t.settings().set("eyes.left.x", std::int64_t{260});
  t.settings().set("eyes.left.width", std::int64_t{50});
  m = t.eye_mapping();
  CHECK(is(m[0].region, 140, 30, 100, 180));
  // One camera per eye with no region: all it sends (resolved on each frame).
  REQUIRE(t.settings().set("rig.camera1.sees", std::string("right eye")).empty());
  REQUIRE(t.settings().set("rig.camera0.sees", std::string("left eye")).empty());
  t.settings().set("eyes.left.width", std::int64_t{0});
  m = t.eye_mapping();
  CHECK(m[0].region.empty());
  CHECK(m[1].region.empty());
}

TEST_CASE("each eye is tracked with its own subject parameters") {
  Tracker t;
  Watchdog dog(t, 30);
  // A threshold no pupil can pass, for the right eye only.
  REQUIRE(t.settings().set("pipeline.pupil.threshold.right", 0.0).empty());
  std::atomic<int> left_good{0};
  std::atomic<int> right_good{0};
  std::atomic<int> n{0};
  t.on_sample([&](const SampleRef& s) {
    ++n;
    if (s->read<out::PupilCenter>(Eye::Left).good()) ++left_good;
    if (s->read<out::PupilCenter>(Eye::Right).good()) ++right_good;
  });
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return n.load() > 200; }, 10.0));
  t.commands().invoke("tracking.stop");
  REQUIRE(left_good.load() > n.load() * 9 / 10);
  REQUIRE(right_good.load() == 0);
}

TEST_CASE("eye regions change while tracking") {
  Tracker t;
  Watchdog dog(t, 30);
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return static_cast<bool>(t.latest_sample()); }, 5.0));
  // A small region far from the synthetic pupil: the left pupil is lost at once.
  REQUIRE(t.settings().set("eyes.left.width", std::int64_t{20}).empty());
  REQUIRE(t.settings().set("eyes.left.height", std::int64_t{20}).empty());
  REQUIRE(wait_for([&] {
    auto s = t.latest_sample();
    return s && !s->read<out::PupilCenter>(Eye::Left).good() && s->read<out::PupilCenter>(Eye::Right).good();
  }, 5.0));
  // Back to the whole frame: found again.
  REQUIRE(t.settings().set("eyes.left.width", std::int64_t{0}).empty());
  REQUIRE(t.settings().set("eyes.left.height", std::int64_t{0}).empty());
  REQUIRE(wait_for([&] {
    auto s = t.latest_sample();
    return s && s->read<out::PupilCenter>(Eye::Left).good();
  }, 5.0));
  t.commands().invoke("tracking.stop");
}

TEST_CASE("synthetic cameras: hardware ROI, exposure and gain") {
  Tracker t;
  Watchdog dog(t, 30);
  auto& set = t.settings();
  REQUIRE(t.source()->capabilities().movable_roi);
  REQUIRE(t.source()->capabilities().exposure_control);
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return static_cast<bool>(t.latest_sample()); }, 5.0));
  auto mean = [](const Frame& f) {
    double sum = 0;
    for (int y = 0; y < f.height(); ++y) {
      for (int x = 0; x < f.width(); ++x) sum += f.at(x, y);
    }
    return sum / (f.width() * f.height());
  };
  const double base = mean(*t.latest_frames()[0]);

  // A smaller ROI: smaller frames that say where they are on the sensor, still tracked.
  REQUIRE(set.set("source.cameras.synthetic.camera0.roi.x", std::int64_t{40}).empty());
  REQUIRE(set.set("source.cameras.synthetic.camera0.roi.y", std::int64_t{20}).empty());
  REQUIRE(set.set("source.cameras.synthetic.camera0.roi.width", std::int64_t{240}).empty());
  REQUIRE(set.set("source.cameras.synthetic.camera0.roi.height", std::int64_t{200}).empty());
  REQUIRE(wait_for([&] {
    const auto f = t.latest_frames();
    return !f.empty() && f[0] && f[0]->width() == 240 && f[0]->info().roi.x == 40 && f[0]->info().roi.y == 20;
  }, 5.0));
  REQUIRE(t.latest_frames()[1]->width() == 320);  // the other camera is unchanged
  REQUIRE(wait_for([&] {
    auto s = t.latest_sample();
    return s && s->read<out::PupilCenter>(Eye::Left).good();
  }, 5.0));

  // Gain makes the image brighter.
  REQUIRE(set.set("source.cameras.synthetic.camera0.roi.width", std::int64_t{0}).empty());
  REQUIRE(set.set("source.cameras.synthetic.camera0.gain", 3.0).empty());  // ×1.41
  REQUIRE(wait_for([&] { return mean(*t.latest_frames()[0]) > base * 1.2; }, 5.0));

  // A long exposure caps the frame rate (both cameras, triggered together).
  REQUIRE(set.set("source.cameras.synthetic.camera1.exposure", 4.0).empty());  // 4 ms: at most 250 Hz
  REQUIRE(wait_for([&] { return std::abs(t.source()->cameras()[0].frame_rate - 250.0) < 1.0; }, 2.0));
  t.commands().invoke("tracking.stop");
}

TEST_CASE("synthetic cameras: changing the exposure while tracking doesn't stall the cameras", "[realtime]") {
  // Before the tracker, so they outlive it: its threads call the listener until it's destroyed.
  std::mutex m;
  std::vector<double> arrivals;
  std::atomic<std::uint64_t> frame_number{0};
  Tracker t;
  Watchdog dog(t, 30);
  t.on_sample([&](const SampleRef& s) {
    std::lock_guard lock(m);
    arrivals.push_back(s->info.times.arrival);
    frame_number = s->info.frame_number;
  });
  t.commands().invoke("tracking.start");
  // Frame numbers in the thousands: they come with time (1000 Hz), however much a loaded machine
  // lets the live path process.
  REQUIRE(wait_for([&] { return frame_number.load() > 2000; }, 10.0 * time_scale()));
  const double change = now();
  // The bug this guards against: the new period applied to the frame number from the start, so
  // the next frame was due frame_number × (2 ms - 1 ms) later, seconds away.
  const double bug_jump = static_cast<double>(frame_number.load()) * (0.002 - 0.001);
  const auto before = t.stats();
  REQUIRE(t.settings().set("source.cameras.synthetic.camera0.exposure", 2.0).empty());  // 1000 Hz → 500 Hz
  auto after_change = [&] {
    std::lock_guard lock(m);
    return std::count_if(arrivals.begin(), arrivals.end(), [&](double a) { return a >= change; });
  };
  REQUIRE(wait_for([&] { return after_change() > 200; }, 10.0 * time_scale()));
  t.commands().invoke("tracking.stop");
  // Samples kept coming after the change, with no gap anywhere near the bug's jump. A loaded
  // machine can hold a thread back for tens of milliseconds (gaps of 10-15 ms were seen), so the
  // limit is a quarter of the bug's jump (half a second), not a frame period.
  double gap = 0;
  {
    std::lock_guard lock(m);
    for (std::size_t i = 1; i < arrivals.size(); ++i) {
      if (arrivals[i] >= change) gap = std::max(gap, arrivals[i] - arrivals[i - 1]);
    }
  }
  const auto st = t.stats();
  const auto unpaired = st.unpaired - before.unpaired;
  const auto lost = (st.camera_gaps[0] - before.camera_gaps[0]) + (st.camera_gaps[1] - before.camera_gaps[1]);
  INFO("largest gap " << gap * 1e3 << " ms (the bug: " << bug_jump * 1e3 << " ms), " << after_change()
                      << " samples after the change; since the change, " << unpaired << " frames unpaired, "
                      << lost << " lost by the cameras");
  REQUIRE(bug_jump > 1.0);
  REQUIRE(gap < bug_jump / 4);
  // The cameras stayed in step (frame sets kept coming, above): every frame left without a partner
  // since the change is one whose partner the other camera lost (a grab more than 50 ms late, on a
  // loaded machine), give or take the frames sync was already holding then (at most 64 a camera).
  // On an idle machine, none.
  REQUIRE(unpaired <= lost + 64);
}

TEST_CASE("camera.center_roi: the hardware ROI moves to put the eye in its middle") {
  Tracker t;
  Watchdog dog(t, 30);
  auto& set = t.settings();
  set.set("source.cameras.synthetic.motion", 0.0);  // a still eye, near the sensor's center
  // A small ROI in the corner: the eye is outside it.
  REQUIRE(set.set("source.cameras.synthetic.camera0.roi.width", std::int64_t{120}).empty());
  REQUIRE(set.set("source.cameras.synthetic.camera0.roi.height", std::int64_t{100}).empty());
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return static_cast<bool>(t.latest_sample()); }, 5.0));
  REQUIRE_FALSE(t.latest_sample()->read<out::PupilCenter>(Eye::Left).good());

  // Works without the eye being tracked: the source looks at its whole sensor.
  const Json r = t.commands().invoke("camera.center_roi", {{"camera", 0}});
  REQUIRE(r["from"] == "full-sensor frame");
  REQUIRE(r["width"] == 120);
  SyntheticParams still;
  still.motion = 0.0;
  const auto truth = synthetic_truth(Eye::Left, 0, still);
  REQUIRE(std::abs(r["x"].get<int>() + 60 - truth.cx) < 6);
  REQUIRE(std::abs(r["y"].get<int>() + 50 - truth.cy) < 6);
  REQUIRE(wait_for([&] {
    auto s = t.latest_sample();
    return s && s->read<out::PupilCenter>(Eye::Left).good();
  }, 5.0));
  t.commands().invoke("tracking.stop");
  // A camera that doesn't exist, or can't move its ROI, is refused clearly.
  REQUIRE_THROWS_AS(t.commands().invoke("camera.center_roi", {{"camera", 5}}), CommandError);
}

TEST_CASE("camera.center_roi without a camera centers every camera and says what it did for each") {
  Tracker t;
  Watchdog dog(t, 30);
  auto& set = t.settings();
  set.set("source.cameras.synthetic.motion", 0.0);
  // Both cameras a small ROI in the corner, the eye outside it.
  for (const char* c : {"camera0", "camera1"}) {
    REQUIRE(set.set(std::string("source.cameras.synthetic.") + c + ".roi.width", std::int64_t{120}).empty());
    REQUIRE(set.set(std::string("source.cameras.synthetic.") + c + ".roi.height", std::int64_t{100}).empty());
  }
  // The second camera is mounted on its side: its ROI is in its sensor's axes and can't be centered; the first still is.
  REQUIRE(set.set("rig.camera1.rotation", std::string("90")).empty());
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return static_cast<bool>(t.latest_sample()); }, 5.0));
  Json all = t.commands().invoke("camera.center_roi");
  REQUIRE(all["cameras"].size() == 2);
  const Json& first = all["cameras"][0];
  REQUIRE(first["camera"] == 0);
  REQUIRE(first["width"] == 120);
  SyntheticParams still;
  still.motion = 0.0;
  const auto truth = synthetic_truth(Eye::Left, 0, still);
  REQUIRE(std::abs(first["x"].get<int>() + 60 - truth.cx) < 6);
  REQUIRE(std::abs(first["y"].get<int>() + 50 - truth.cy) < 6);
  const Json& second = all["cameras"][1];
  REQUIRE(second["camera"] == 1);
  REQUIRE(second.contains("error"));  // named, and the first was centered all the same
  REQUIRE_FALSE(second.contains("x"));
  // A camera that shows no single eye is left out without an error.
  REQUIRE(set.set("rig.camera1.rotation", std::string("0")).empty());
  REQUIRE(set.set("rig.camera1.sees", std::string("scene")).empty());
  all = t.commands().invoke("camera.center_roi");
  REQUIRE(all["cameras"][1].contains("skipped"));
  REQUIRE_FALSE(all["cameras"][1].contains("error"));
  REQUIRE(all["cameras"][0].contains("x"));
  t.commands().invoke("tracking.stop");
}

namespace {

/// The synthetic eyes with a camera that can't give the whole sensor: it says it can't (`refuses`), or fails with a reason (`breaks`).
class NoFullFrameSource : public SyntheticEyeSource {
 public:
  explicit NoFullFrameSource(bool breaks) : breaks_(breaks) {}
  bool grab_full_frame(int, Frame&) override {
    if (breaks_) throw std::runtime_error("the camera did not answer in time");
    return false;
  }

 private:
  bool breaks_;
};

}  // namespace

TEST_CASE("camera.center_roi looks at the frame the pipeline has first, and says where it found the eye and at which level") {
  Tracker t;
  Watchdog dog(t, 30);
  auto& set = t.settings();
  set.set("source.cameras.synthetic.motion", 0.0);
  // The synthetic eye is drawn at a scale of its own, and the rig declares a camera that would make the iris 2.4 times larger than the
  // picture: the finder does not read the rig, its limits are shares of the picture's width, and it finds the pupil all the same.
  SyntheticParams still;
  still.motion = 0.0;
  const auto truth = synthetic_truth(Eye::Left, 0, still);
  // A window with the eye in it, off its middle: no stream gap, the picture the pipeline has is looked at.
  REQUIRE(set.set("source.cameras.synthetic.camera0.roi.width", std::int64_t{240}).empty());
  REQUIRE(set.set("source.cameras.synthetic.camera0.roi.height", std::int64_t{180}).empty());
  REQUIRE(set.set("source.cameras.synthetic.camera0.roi.x", static_cast<std::int64_t>(truth.cx - 150)).empty());
  REQUIRE(set.set("source.cameras.synthetic.camera0.roi.y", static_cast<std::int64_t>(truth.cy - 110)).empty());
  // The tracking threshold is far from right for the picture: the finder does not read it.
  REQUIRE(set.set("pipeline.pupil.threshold", 250.0).empty());
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return static_cast<bool>(t.latest_sample()); }, 5.0));
  const Json r = t.commands().invoke("camera.center_roi", {{"camera", 0}});
  t.commands().invoke("tracking.stop");
  INFO(r.dump());
  REQUIRE(r["from"] == "ROI frame");
  REQUIRE(r["level"].get<double>() > 0);
  REQUIRE(r["level"].get<double>() < 255);
  REQUIRE(std::abs(r["x"].get<int>() + 120 - truth.cx) < 6);
  REQUIRE(std::abs(r["y"].get<int>() + 90 - truth.cy) < 6);
}

TEST_CASE("camera.center_roi falls back to the last sample, and tells why it can't center when there is none") {
  Tracker t;
  Watchdog dog(t, 30);
  t.use_source(test_source("no_full_frame", std::make_unique<NoFullFrameSource>(false)));
  auto& set = t.settings();
  const std::string prefix = t.source()->settings_prefix();
  set.set(prefix + "motion", 0.0);
  SyntheticParams still;
  still.motion = 0.0;
  const auto truth = synthetic_truth(Eye::Left, 0, still);
  // The pupil's center a few pixels inside the window's left edge: the pupil is cut by it, the finder says so, and the source can give no
  // whole frame: the last sample's center is what there is. (The window is 160 wide so that it fits the 320 px sensor from there.)
  REQUIRE(set.set(prefix + "camera0.roi.width", std::int64_t{160}).empty());
  REQUIRE(set.set(prefix + "camera0.roi.height", std::int64_t{160}).empty());
  REQUIRE(set.set(prefix + "camera0.roi.x", static_cast<std::int64_t>(truth.cx - 6)).empty());
  REQUIRE(set.set(prefix + "camera0.roi.y", static_cast<std::int64_t>(truth.cy - 80)).empty());
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] {
    auto s = t.latest_sample();
    return s && s->read<out::PupilCenter>(Eye::Left).good();
  }, 5.0));
  const Json r = t.commands().invoke("camera.center_roi", {{"camera", 0}});
  INFO(r.dump());
  REQUIRE(r["from"] == "last sample");
  REQUIRE_FALSE(r.contains("level"));
  // The places looked in before it, and why each gave nothing.
  REQUIRE(r["missed"].size() == 2);
  CHECK(r["missed"][0] == "ROI frame: the pupil reaches the edge of the ROI");
  CHECK(r["missed"][1] == "full-sensor frame: the source can't take one");
  REQUIRE(std::abs(r["x"].get<int>() + 80 - truth.cx) < 12);
  // The eye outside the window: nothing to go on, and each way that was tried says why it gave nothing.
  REQUIRE(set.set(prefix + "camera0.roi.x", std::int64_t{0}).empty());
  REQUIRE(set.set(prefix + "camera0.roi.y", std::int64_t{0}).empty());
  REQUIRE(set.set(prefix + "camera0.roi.width", std::int64_t{120}).empty());
  REQUIRE(set.set(prefix + "camera0.roi.height", std::int64_t{100}).empty());
  REQUIRE(wait_for([&] {
    auto s = t.latest_sample();
    return s && !s->read<out::PupilCenter>(Eye::Left).good();
  }, 5.0));
  std::string said;
  try {
    t.commands().invoke("camera.center_roi", {{"camera", 0}});
  } catch (const CommandError& e) {
    said = e.what();
  }
  t.commands().invoke("tracking.stop");
  INFO(said);
  CHECK(said.find("can't find the eye (") != std::string::npos);
  CHECK(said.find("ROI frame: ") != std::string::npos);
  CHECK(said.find("full-sensor frame: the source can't take one") != std::string::npos);
  CHECK(said.find("last sample: no pupil tracked") != std::string::npos);
}

TEST_CASE("pupil.measure_threshold: the pupil threshold declares it, and it refuses what is not a pupil threshold") {
  Tracker t;
  Watchdog dog(t, 30);
  const auto& set = t.settings();
  // The family's declaration says how it is measured: the interface draws its Auto from this, no setting is named in the app.
  const auto described = [&](const std::string& path) {
    const int i = set.index_of(path);
    REQUIRE(i >= 0);
    return set.descriptors()[static_cast<std::size_t>(i)];
  };
  CHECK(described("pipeline.pupil.threshold.left").auto_command == "pupil.measure_threshold");
  CHECK(described("pipeline.pupil.threshold.right").auto_command == "pupil.measure_threshold");
  CHECK(described("pipeline.pupil.blur.left").auto_command.empty());
  CHECK(described("pipeline.glints.threshold.left").auto_command == "glints.reset_threshold");
  CHECK(described("pipeline.glints.threshold.right").auto_command == "glints.reset_threshold");
  // Not a setting, a setting that is not measured this way, and no picture yet.
  CHECK_THROWS_AS(t.commands().invoke("pupil.measure_threshold", {{"setting", "pipeline.pupil.nothing"}}), CommandError);
  CHECK_THROWS_AS(t.commands().invoke("pupil.measure_threshold", {{"setting", "pipeline.pupil.blur.left"}}), CommandError);
  CHECK_THROWS_AS(t.commands().invoke("pupil.measure_threshold", {{"setting", "pipeline.pupil.threshold.left"}}), CommandError);
  // Without a setting, every eye's: with no camera showing anything yet, each one says so and none is written.
  const Json all = t.commands().invoke("pupil.measure_threshold", Json::object());
  REQUIRE(all["settings"].size() >= 2);
  for (const Json& one : all["settings"]) {
    INFO(one.dump());
    CHECK_FALSE(one.contains("value"));
    CHECK((one.contains("skipped") || one.contains("error")));
  }
}

TEST_CASE("glints.reset_threshold puts every eye's glint threshold back to its declared default, reading no picture") {
  Tracker t;
  Watchdog dog(t, 30);
  auto& set = t.settings();
  const auto value_of = [&](const std::string& path) { return std::get<double>(set.snapshot()->value(set.index_of(path))); };
  REQUIRE(set.set("pipeline.glints.threshold.left", 100.0).empty());
  REQUIRE(set.set("pipeline.glints.threshold.right", 180.0).empty());
  const auto declared = [&](const std::string& path) { return std::get<double>(set.descriptors()[set.index_of(path)].default_value); };
  REQUIRE(declared("pipeline.glints.threshold.left") != 100.0);
  const Json r = t.commands().invoke("glints.reset_threshold");
  REQUIRE(r["settings"].size() >= 2);
  for (const Json& one : r["settings"]) {
    INFO(one.dump());
    CHECK(one["value"] == declared(one["setting"].get<std::string>()));
    CHECK(one.contains("eye"));
  }
  CHECK(value_of("pipeline.glints.threshold.left") == declared("pipeline.glints.threshold.left"));
  CHECK(value_of("pipeline.glints.threshold.right") == declared("pipeline.glints.threshold.right"));
}

TEST_CASE("camera.center_roi names the reason a camera failed to give the whole sensor") {
  Tracker t;
  Watchdog dog(t, 30);
  t.use_source(test_source("no_full_frame", std::make_unique<NoFullFrameSource>(true)));
  const std::string prefix = t.source()->settings_prefix();
  t.settings().set(prefix + "motion", 0.0);
  REQUIRE(t.settings().set(prefix + "camera0.roi.width", std::int64_t{120}).empty());
  REQUIRE(t.settings().set(prefix + "camera0.roi.height", std::int64_t{100}).empty());
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return static_cast<bool>(t.latest_sample()); }, 5.0));
  std::string said;
  try {
    t.commands().invoke("camera.center_roi", {{"camera", 0}});
  } catch (const CommandError& e) {
    said = e.what();
  }
  t.commands().invoke("tracking.stop");
  INFO(said);
  CHECK(said.find("full-sensor frame: the camera did not answer in time") != std::string::npos);
}

TEST_CASE("what each camera sees decides which eye it tracks") {
  Tracker t;
  // From the source: one eye per camera.
  REQUIRE(t.settings().to_json()["rig.camera0.sees"] == "left eye");
  REQUIRE(t.settings().to_json()["rig.camera1.sees"] == "right eye");
  auto m = t.eye_mapping();
  REQUIRE(m[0].camera == 0);
  REQUIRE(m[1].camera == 1);
  // Swapped.
  REQUIRE(t.settings().set("rig.camera0.sees", std::string("right eye")).empty());
  REQUIRE(t.settings().set("rig.camera1.sees", std::string("left eye")).empty());
  m = t.eye_mapping();
  REQUIRE(m[0].camera == 1);
  REQUIRE(m[1].camera == 0);
  // A scene camera tracks no eye.
  REQUIRE(t.settings().set("rig.camera1.sees", std::string("scene")).empty());
  m = t.eye_mapping();
  REQUIRE_FALSE(m[0].tracked());
  REQUIRE(m[1].camera == 0);
  REQUIRE_FALSE(t.settings().set("rig.camera1.sees", std::string("a toaster")).empty());
  // Plugins can add views.
  register_camera_view("face");
  const auto views = camera_views();
  REQUIRE(std::find(views.begin(), views.end(), "face") != views.end());
  REQUIRE(views.back() == "nothing");
}

TEST_CASE("pipeline steps are added and removed, while idle or tracking (the live side is made again), not while recording") {
  Tracker t;
  const Json list = t.commands().invoke("pipeline.list");
  bool glints_available = false;
  for (const auto& a : list["available"]) glints_available = glints_available || (a["name"] == "oi.glints.blob" && a["scope"] == "eye");
  REQUIRE(glints_available);
  REQUIRE(list["in_use"]["eye"][1]["step"] == "oi.glints.blob");
  REQUIRE(list["steps"]["oi.glints.blob"]["inputs"]["oi/pupil_approx/center"]["from"] == "oi.pupil_approx.blob");
  // The eye model reads the glints, from the step that produces them (PLUGINS-SPEC 18.3).
  REQUIRE(list["steps"]["oi.gaze.eye_model"]["inputs"]["oi/glints"]["from"] == "oi.glints.blob");
  REQUIRE(list["steps"]["oi.gaze.eye_model"]["list"] == "calibration");
  t.commands().invoke("pipeline.remove", {{"step", "oi.glints.blob"}});
  REQUIRE(t.pipeline_config()["eye"].size() == 2);
  REQUIRE_THROWS_AS(t.commands().invoke("pipeline.remove", {{"step", "oi.glints.blob"}}), CommandError);
  REQUIRE_THROWS_AS(t.commands().invoke("pipeline.add", {{"component", "no.such"}}), CommandError);
  // A plugin of another kind goes in its own list.
  REQUIRE_THROWS_AS(t.set_pipeline({{"eye", {"oi.gaze.eye_model"}}}), CommandError);
  REQUIRE(t.commands().invoke("pipeline.add", {{"component", "oi.glints.blob"}})["step"] == "oi.glints.blob");
  // Added at the end, it runs where its connections say: after the first pass it reads. The eye
  // model reads its glints again.
  const Json again = t.commands().invoke("pipeline.list");
  REQUIRE(again["order"][0] == "source");  // first: it gives the cameras' model (PLUGINS-SPEC 8.14)
  REQUIRE(again["order"][1] == "oi.pupil_approx.blob");
  REQUIRE(again["steps"]["oi.glints.blob"]["inputs"]["oi/pupil_approx/center"]["from"] == "oi.pupil_approx.blob");
  REQUIRE(again["steps"]["oi.gaze.eye_model"]["inputs"]["oi/glints"]["from"] == "oi.glints.blob");
  // A second copy of a plugin is a step of its own, with its own settings.
  REQUIRE(t.add_step("oi.glints.blob") == "oi.glints.blob-2");
  REQUIRE(t.settings().index_of("pipeline.glints.blob-2.max_count") >= 0);
  REQUIRE(t.plugin_problems().empty());
  // The eye model still reads the first one's glints; connected to the second, it reads those.
  REQUIRE(t.pipeline_list()["steps"]["oi.gaze.eye_model"]["inputs"]["oi/glints"]["from"] == "oi.glints.blob");
  t.connect_step("oi.gaze.eye_model", "oi/glints", "oi.glints.blob-2");
  REQUIRE(t.pipeline_list()["steps"]["oi.gaze.eye_model"]["inputs"]["oi/glints"]["from"] == "oi.glints.blob-2");
  REQUIRE_THROWS_AS(t.connect_step("oi.gaze.eye_model", "oi/glints", "oi.pupil.centroid"), CommandError);  // no glints
  REQUIRE_THROWS_AS(t.connect_step("oi.gaze.eye_model", "oi/nothing", "oi.glints.blob"), CommandError);
  // The recording names each one's columns after its step (PLUGINS-SPEC 18.8), none twice.
  {
    const auto columns = t.record_columns();
    std::set<std::string> names;
    bool first = false, second = false;
    for (const auto& c : columns) {
      REQUIRE(names.insert(c.name).second);
      // The first step keeps the plain names; the second's name it.
      first = first || (c.output == "oi/glints" && c.step == "oi.glints.blob" && c.name.find("__") == std::string::npos);
      second = second || (c.output == "oi/glints" && c.step == "oi.glints.blob-2" && c.name.size() > 15 &&
                          c.name.substr(c.name.size() - 15) == "__glints_blob_2");
      if (c.output == "oi/pupil/center") REQUIRE(c.name.find("__") == std::string::npos);  // one producer: plain
    }
    REQUIRE(first);
    REQUIRE(second);
  }
  // Removed: what it fed connects to the first again.
  t.remove_step("oi.glints.blob-2");
  REQUIRE(t.pipeline_list()["steps"]["oi.gaze.eye_model"]["inputs"]["oi/glints"]["from"] == "oi.glints.blob");
  // While tracking they change too (the tests below); while recording they don't.
  const auto dir = fs::temp_directory_path() / "openiris2-test-pipeline-recording";
  fs::remove_all(dir);
  REQUIRE(t.settings().set("recording.folder", dir.string()).empty());
  t.commands().invoke("tracking.start");
  t.commands().invoke("recording.start");
  REQUIRE_THROWS_AS(t.commands().invoke("pipeline.remove", {{"step", "oi.glints.blob"}}), CommandError);
  t.commands().invoke("tracking.stop");
  fs::remove_all(dir);
}

TEST_CASE("torsion fits in a pipeline: it reads the pupil and the models, and without a reference says torsion isn't measured") {
  Tracker t;
  Watchdog dog(t, 90);
  t.commands().invoke("pipeline.add", {{"component", "oi.torsion.iris"}});
  REQUIRE(t.plugin_problems().empty());
  const auto plugin = describe_components("oi.torsion.iris");
  REQUIRE(plugin.size() == 1);
  std::set<std::string> inputs;
  for (const auto& in : plugin[0]["inputs"]) inputs.insert(in["id"].get<std::string>());
  REQUIRE(inputs.count("oi/pupil/center"));
  REQUIRE(inputs.count("oi/eye/model"));
  REQUIRE(inputs.count("oi/torsion/reference"));
  t.settings().set("source.cameras.synthetic.frame_rate", 500.0);
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 50; }, 5.0));
  auto s = t.latest_sample();
  REQUIRE(s);
  REQUIRE(s->read<out::PupilCenter>(Eye::Left).good());
  // Measured against the reference only (the 3D eye model's procedures set it): the rendered eyes' tests measure it.
  REQUIRE(s->read<out::TorsionAngle>(Eye::Left).status() == Status::NotMeasured);
  REQUIRE(s->read<out::TorsionAngle>(Eye::Right).status() == Status::NotMeasured);
  t.commands().invoke("tracking.stop");
}

TEST_CASE("steps that don't fit together: tracking doesn't start, and says why (PLUGINS-SPEC 3.10)") {
  Tracker t;
  REQUIRE(t.plugin_problems().empty());
  // Two plugins that provide the gaze fit (PLUGINS-SPEC 18.6): each its own.
  t.commands().invoke("calibration.set", {{"steps", Json::array({"oi.gaze.regression", "oi.gaze.eye_model"})}});
  REQUIRE(t.plugin_problems().empty());
  // A step whose input nothing produces: the problem is noted, and tracking waits for the fix.
  t.commands().invoke("calibration.set", {{"steps", Json::array({"oi.gaze.regression"})}});
  t.remove_step("oi.pupil.centroid");
  REQUIRE(t.plugin_problems() ==
          std::vector<std::string>{"oi.gaze.regression needs oi/pupil/center: no step in the profile provides it",
                                   "events.blinks.status needs oi/pupil/center: no step in the profile provides it"});
  try {
    t.commands().invoke("tracking.start");
    FAIL("tracking started");
  } catch (const CommandError& e) {
    CHECK(std::string(e.what()).find("oi.gaze.regression needs oi/pupil/center") != std::string::npos);
  }
  REQUIRE(t.state() != State::Tracking);
  t.add_step("oi.pupil.centroid");
  REQUIRE(t.plugin_problems().empty());
  // What the plugins produce comes from their declarations.
  const auto produced = t.produced_outputs();
  CHECK(std::find(produced.begin(), produced.end(), "oi/pupil/contour") != produced.end());
  CHECK(std::find(produced.begin(), produced.end(), "oi/eye/angles") != produced.end());
  CHECK(std::find(produced.begin(), produced.end(), "oi/iris/center") == produced.end());
  REQUIRE(t.declarations().size() == 7);  // the source (the cameras' model), 3 stages, oi.gaze.regression, saccades, blinks
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 10; }, 5.0));
  t.commands().invoke("tracking.stop");
}

namespace {
// Two cameras that report the given rates; never delivers a frame.
class TwoRateSource : public FrameSource {
 public:
  TwoRateSource(double a, double b) : a_(a), b_(b) {}
  [[nodiscard]] std::vector<CameraInfo> cameras() const override {
    return {{"camera A", FrameRole::Eye, 64, 48, a_}, {"camera B", FrameRole::Eye, 64, 48, b_}};
  }
  [[nodiscard]] std::array<EyeRegion, kEyeCount> eye_mapping() const override {
    return {EyeRegion{0, Rect{0, 0, 64, 48}, {}}, EyeRegion{1, Rect{0, 0, 64, 48}, {}}};
  }
  bool grab(int, Frame&) override {
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
    return !stopped_;
  }
  void start(Pacing p) override {
    pacing_ = p;
    stopped_ = false;
  }
  void stop() override { stopped_ = true; }

 private:
  double a_, b_;
  std::atomic<bool> stopped_{false};
};
}  // namespace

TEST_CASE("all cameras must run at the same frame rate: start refuses otherwise, and says why") {
  Tracker t;
  t.use_source(test_source("two_rates", std::make_unique<TwoRateSource>(500.0, 30.0)));
  try {
    t.start();
    FAIL("started with cameras at 500 and 30 Hz");
  } catch (const CommandError& e) {
    const std::string m = e.what();
    REQUIRE(m.find("same frame rate") != std::string::npos);
    REQUIRE(m.find("camera B") != std::string::npos);
  }
  REQUIRE(t.state() == State::Idle);
  // Rates that differ only by what drivers round (within 1%) are the same rate.
  t.use_source(test_source("two_rates", std::make_unique<TwoRateSource>(500.0, 499.9)));
  t.start();
  REQUIRE((t.state() == State::Tracking));
  t.stop();
}

namespace {
// Six cameras at 1 Hz, so the pool is the smallest (64 frames), each giving 20 frames and then
// ending, as a replay does. Camera 0 is late with every frame: it gives it only once the other
// cameras have stopped asking for frames for 20 ms, that is, once they've gone as far ahead as the
// engine lets them. It counts the most frames the others held at once waiting for camera 0's
// partners (frames they took with numbers camera 0 hadn't given yet).
class LateCameraSource : public FrameSource {
 public:
  static constexpr int kCameras = 6;
  static constexpr std::uint64_t kFrames = 20;
  [[nodiscard]] std::vector<CameraInfo> cameras() const override {
    std::vector<CameraInfo> c;
    for (int i = 0; i < kCameras; ++i) c.push_back({"camera " + std::to_string(i), FrameRole::Eye, 64, 48, 1.0});
    return c;
  }
  [[nodiscard]] std::array<EyeRegion, kEyeCount> eye_mapping() const override {
    return {EyeRegion{0, Rect{0, 0, 64, 48}, {}}, EyeRegion{1, Rect{0, 0, 64, 48}, {}}};
  }
  bool grab(int camera, Frame& frame) override {
    std::uint64_t n = 0;
    if (camera == 0) {
      while (true) {
        {
          std::lock_guard lock(m_);
          if (stopped_ || given_[0] >= kFrames) return false;
          if (now() - last_other_ >= 0.02) {
            n = ++given_[0];
            break;
          }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
      }
    } else {
      std::lock_guard lock(m_);
      auto& g = given_[static_cast<std::size_t>(camera)];
      if (stopped_ || g >= kFrames) return false;
      n = ++g;
      last_other_ = now();
      std::uint64_t held = 0;
      for (int c = 1; c < kCameras; ++c) held += given_[static_cast<std::size_t>(c)] - std::min(given_[static_cast<std::size_t>(c)], given_[0]);
      most_held_ = std::max(most_held_, held);
    }
    frame.resize(64, 48);
    for (int y = 0; y < 48; ++y) std::memset(frame.mutable_row(y), 128, 64);
    auto& info = frame.mutable_info();
    info.camera = camera;
    info.role = FrameRole::Eye;
    info.frame_number = n;
    info.hw_timestamp = static_cast<double>(n);
    info.host_timestamp = now();
    info.roi = Rect{0, 0, 64, 48};
    info.source_position = -1;
    return true;
  }
  void start(Pacing p) override {
    pacing_ = p;
    std::lock_guard lock(m_);
    stopped_ = false;
    given_ = {};
    most_held_ = 0;
    last_other_ = now();
  }
  void stop() override {
    std::lock_guard lock(m_);
    stopped_ = true;
  }
  [[nodiscard]] std::uint64_t most_held() const {
    std::lock_guard lock(m_);
    return most_held_;
  }

 private:
  mutable std::mutex m_;
  bool stopped_ = false;
  std::array<std::uint64_t, kCameras> given_{};
  std::uint64_t most_held_ = 0;
  double last_other_ = 0.0;
};
}  // namespace

TEST_CASE("offline, the cameras ahead of a late one leave room in the pool: a replay of many cameras never stalls") {
  // Six cameras 16 frames ahead of a late one would hold 80 frames waiting for its partners, more
  // than the 64-frame pool: the late camera would find no free frame and every camera would wait
  // for ever (a replay of a six-camera recording that had lost frames stalled this way).
  Tracker t;
  Watchdog dog(t, 90);
  auto source = test_source("late_camera", std::make_unique<LateCameraSource>());
  LateCameraSource* src = source.get();
  t.use_source(std::move(source));
  t.start(Pacing::AsFastAsPossible);
  const auto pool = t.stats().pool_capacity;
  const bool finished = t.wait_until_finished(20.0 * time_scale());
  const auto st = t.stats();
  INFO("frame sets " << st.framesets << " of " << LateCameraSource::kFrames << ", pool " << pool
                     << " frames, most held waiting for the late camera " << src->most_held());
  REQUIRE(pool == 64);
  REQUIRE(finished);
  REQUIRE(st.framesets == LateCameraSource::kFrames);
  REQUIRE(st.unpaired == 0);
  // The frames waiting for the late camera's partners never took more than half the pool.
  REQUIRE(src->most_held() > 0);
  REQUIRE(src->most_held() * 2 <= pool);
  t.stop();
}

namespace {
// Five cameras triggered together, as Teledyne cameras are (one leads, the others take a frame on
// each of its exposures): every camera's frame k is the same moment, numbered k. Some frames are
// lost on the way, given as (camera, number): a camera's dropped frame.
class TriggeredCamerasSource : public FrameSource {
 public:
  static constexpr int kCameras = 5;
  static constexpr std::uint64_t kFrames = 200;
  explicit TriggeredCamerasSource(std::set<std::pair<int, std::uint64_t>> lost) : lost_(std::move(lost)) {}
  [[nodiscard]] std::vector<CameraInfo> cameras() const override {
    std::vector<CameraInfo> c;
    for (int i = 0; i < kCameras; ++i) c.push_back({"camera " + std::to_string(i), FrameRole::Eye, 64, 48, 500.0});
    return c;
  }
  [[nodiscard]] std::array<EyeRegion, kEyeCount> eye_mapping() const override {
    return {EyeRegion{0, Rect{0, 0, 64, 48}, {}}, EyeRegion{1, Rect{0, 0, 64, 48}, {}}};
  }
  bool grab(int camera, Frame& frame) override {
    auto& next = next_[static_cast<std::size_t>(camera)];  // only this camera's thread touches it
    while (true) {
      if (stopped_ || next >= kFrames) return false;
      const std::uint64_t n = next++;
      if (lost_.count({camera, n}) > 0) continue;
      frame.resize(64, 48);
      for (int y = 0; y < 48; ++y) std::memset(frame.mutable_row(y), 128, 64);
      auto& info = frame.mutable_info();
      info.camera = camera;
      info.role = FrameRole::Eye;
      info.frame_number = n;
      info.hw_timestamp = static_cast<double>(n) / 500.0;
      info.host_timestamp = now();
      info.roi = Rect{0, 0, 64, 48};
      info.source_position = -1;
      return true;
    }
  }
  void start(Pacing p) override {
    pacing_ = p;
    next_ = {};
    stopped_ = false;
  }
  void stop() override { stopped_ = true; }

 private:
  std::set<std::pair<int, std::uint64_t>> lost_;
  std::array<std::uint64_t, kCameras> next_{};
  std::atomic<bool> stopped_{false};
};
}  // namespace

TEST_CASE("five triggered cameras: a frame set for each number every camera gave; each lost frame unpairs its partners") {
  // The five-camera bar on Teledyne cameras (one leader, four followers): a frame set is complete
  // when every camera's frame of that trigger has arrived. A frame whose partner one camera lost
  // is unpaired, never matched with another trigger's frame.
  const std::set<std::pair<int, std::uint64_t>> lost = {
      {2, 0},                    // a follower's first frame
      {1, 10},                   // one frame of one camera
      {3, 50}, {3, 51}, {3, 52},  // three in a row
      {0, 100}, {4, 100},        // the leader's and a follower's of the same trigger
      {4, 150}, {1, 151},        // two cameras, neighbouring triggers
  };
  std::set<std::uint64_t> numbers;  // the triggers some camera lost
  for (const auto& [camera, n] : lost) numbers.insert(n);
  // Of each, the frames the other cameras gave are unpaired.
  std::uint64_t unpaired = 0;
  for (const auto n : numbers) {
    for (int c = 0; c < TriggeredCamerasSource::kCameras; ++c) unpaired += lost.count({c, n}) == 0 ? 1 : 0;
  }
  // A camera's gaps: the frames it lost after its first.
  std::array<std::uint64_t, TriggeredCamerasSource::kCameras> gaps{};
  for (const auto& [camera, n] : lost) gaps[static_cast<std::size_t>(camera)] += n > 0 ? 1 : 0;

  Tracker t;
  Watchdog dog(t, 90);
  t.use_source(test_source("triggered_cameras", std::make_unique<TriggeredCamerasSource>(lost)));
  t.start(Pacing::AsFastAsPossible);
  const bool finished = t.wait_until_finished(20.0 * time_scale());
  const auto st = t.stats();
  INFO("frame sets " << st.framesets << ", unpaired " << st.unpaired);
  REQUIRE(finished);
  CHECK(st.framesets == TriggeredCamerasSource::kFrames - numbers.size());
  CHECK(st.unpaired == unpaired);
  REQUIRE(st.camera_gaps.size() == static_cast<std::size_t>(TriggeredCamerasSource::kCameras));
  for (int c = 0; c < TriggeredCamerasSource::kCameras; ++c) {
    INFO("camera " << c);
    CHECK(st.camera_gaps[static_cast<std::size_t>(c)] == gaps[static_cast<std::size_t>(c)]);
    CHECK(st.grabbed[static_cast<std::size_t>(c)] ==
          TriggeredCamerasSource::kFrames - static_cast<std::uint64_t>(std::count_if(
                                                 lost.begin(), lost.end(), [&](const auto& l) { return l.first == c; })));
  }
  t.stop();
}

TEST_CASE("a webcam's camera and image size are its settings: source.set chooses it and takes nothing else for it") {
  if (!video_files_supported()) SKIP("built without OpenCV");
  Tracker t;
  t.commands().invoke("source.set", {{"type", "oi.cameras.webcam"}});
  t.commands().invoke("settings.set", {{"path", "source.cameras.webcam.camera0.device"}, {"value", 2}});
  t.commands().invoke("settings.set", {{"path", "source.cameras.webcam.camera0.size.width"}, {"value", 640}});
  const auto snap = t.settings().snapshot();
  CHECK(std::get<std::int64_t>(snap->value(t.settings().index_of("source.cameras.webcam.camera0.device"))) == 2);
  CHECK(std::get<std::int64_t>(snap->value(t.settings().index_of("source.cameras.webcam.camera0.size.width"))) == 640);
  // Choosing the webcam doesn't open it: no camera is touched until tracking starts.
  CHECK(t.state() == State::Idle);
}

TEST_CASE("the record list chooses which outputs' columns a recording keeps") {
  const fs::path data = temp_folder("record-list");
  std::string folder;
  {
    Tracker t;
    Watchdog dog(t, 60);
    t.settings().set("recording.folder", data.string());
    t.settings().set("recording.raw_video", false);
    t.commands().invoke("recording.outputs", {{"outputs", {"oi/pupil/*"}}});
    CHECK(t.record_outputs() == std::vector<std::string>{"oi/pupil/*"});
    t.commands().invoke("tracking.start");
    folder = t.commands().invoke("recording.start", {{"name", "list"}}).at("folder").get<std::string>();
    REQUIRE(wait_for([&] { return t.stats().recorder.samples_written > 50; }, 5.0));
    t.commands().invoke("recording.stop");
    t.commands().invoke("tracking.stop");
  }
  std::string header;
  {
    std::ifstream in(fs::path(folder) / "list_samples.tsv");
    std::getline(in, header);
  }
  auto has = [&](const std::string& name) { return ("\t" + header + "\t").find("\t" + name + "\t") != std::string::npos; };
  CHECK(has("frame_number"));    // timing: always
  CHECK(has("left_pupil_center_x"));    // oi/pupil/center
  CHECK(has("left_pupil_size_area"));   // oi/pupil/size
  CHECK_FALSE(has("left_glints_1_position_x"));
  CHECK_FALSE(has("head_orientation_quaternion_w"));
  CHECK_FALSE(has("head_angles_h"));
  CHECK_FALSE(has("left_eye_angles_h"));
  nlohmann::json side;
  {
    std::ifstream in(fs::path(folder) / "list_samples.json");
    side = nlohmann::json::parse(in);
  }
  CHECK(side["record"]["outputs"] == nlohmann::json::array({"oi/pupil/*"}));
  CHECK(record_list_has({"*"}, "oi/head/orientation"));
  CHECK_FALSE(record_list_has({"oi/pupil/center"}, "oi/pupil/size"));
}

TEST_CASE("unsaved changes: what differs from the profile as loaded or saved") {
  if (!video_files_supported()) SKIP("built without OpenCV: no webcams");
  Tracker t;
  const auto folder = fs::temp_directory_path() / "oi_unsaved_test";
  fs::remove_all(folder);
  t.commands().invoke("settings.set", {{"path", "profiles.folder"}, {"value", folder.string()}});
  t.load_profile("Webcam (MediaPipe)");
  CHECK(t.unsaved_changes().empty());
  // The session's name and participant change every recording: not a change to the profile.
  t.commands().invoke("settings.set", {{"path", "recording.participant"}, {"value", "S01"}});
  CHECK(t.unsaved_changes().empty());
  t.commands().invoke("settings.set", {{"path", "source.cameras.standard.camera0.device"}, {"value", 1}});
  const auto changes = t.unsaved_changes();
  REQUIRE(changes.size() == 1);
  CHECK(changes[0] == "source.cameras.standard.camera0.device");
  // Choosing the standard cameras again gives the rig their own two cameras (a webcam has one, so it changed nothing).
  t.commands().invoke("source.set", {{"type", "oi.cameras.standard"}});
  INFO(Json(t.unsaved_changes()).dump());
  CHECK(t.unsaved_changes() == std::vector<std::string>{"rig.cameras", "source.cameras.standard.camera0.device"});
  // Saved: nothing unsaved, and loading it again gives the camera chosen.
  t.save_profile("My webcam");
  CHECK(t.unsaved_changes().empty());
  t.load_profile("Webcam (MediaPipe)");
  t.load_profile("My webcam");
  CHECK(t.unsaved_changes().empty());
  CHECK(t.commands().invoke("settings.get", {{"path", "source.cameras.standard.camera0.device"}}) == 1);
  t.commands().invoke("pipeline.remove", {{"step", "webcam.iris.mediapipe"}});
  // The steps that read its outputs aren't connected to it any more: changed too.
  CHECK(t.unsaved_changes() == std::vector<std::string>{"analysis", "calibration", "pipeline"});
  fs::remove_all(folder);
}

TEST_CASE("the display's frames are the ones its sample was measured on") {
  Tracker t;
  Watchdog dog(t, 30);
  t.settings().set("source.cameras.synthetic.frame_rate", 1000.0);
  CHECK_FALSE(t.latest_display().sample);
  CHECK(t.latest_display().frames.empty());
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return static_cast<bool>(t.latest_display().sample); }, 5.0));
  // The sync thread sets the newest frames before the live path processes them, so latest_frames()
  // is often a frame ahead of latest_sample(); the display pairs them.
  int checked = 0;
  int mismatched = 0;
  const double end = now() + 0.5;
  while (now() < end) {
    const Display d = t.latest_display();
    REQUIRE(d.sample);
    REQUIRE_FALSE(d.frames.empty());
    for (const auto& f : d.frames) {
      REQUIRE(f);
      if (f->info().frame_number != d.sample->info.frame_number) ++mismatched;
    }
    for (const auto& v : d.sample->info.views) {
      if (!v.tracked) continue;
      REQUIRE(v.camera >= 0);
      REQUIRE(static_cast<std::size_t>(v.camera) < d.frames.size());
      if (d.frames[static_cast<std::size_t>(v.camera)]->info().frame_number != v.frame_number) ++mismatched;
    }
    ++checked;
  }
  CHECK(checked > 100);
  CHECK(mismatched == 0);
  t.commands().invoke("tracking.stop");
}

TEST_CASE("status says the playback position, the recording's start and the engine's clock") {
  const fs::path data = temp_folder("status");
  std::string folder;
  {
    Tracker t;
    Watchdog dog(t, 60);
    t.settings().set("source.cameras.synthetic.frame_rate", 200.0);
    t.settings().set("recording.folder", data.string());
    const double t0 = now();
    nlohmann::json s = t.commands().invoke("status");
    CHECK(s.at("now").get<double>() >= t0);
    CHECK(s.at("now").get<double>() <= now());
    CHECK(s.at("recording_started").is_null());
    CHECK(s.at("seekable") == false);
    for (const char* key : {"queued", "written", "dropped", "samples", "events", "data_dropped", "raw_bytes",
                            "stored_bytes", "queue_depth", "queue_peak", "queue_capacity"}) {
      CHECK(s.at("recorder").contains(key));
    }

    t.commands().invoke("tracking.start");
    const double before = now();
    folder = t.commands().invoke("recording.start", {{"name", "status"}}).at("folder").get<std::string>();
    const double after = now();
    s = t.commands().invoke("status");
    REQUIRE(s.at("recording_started").is_number());
    CHECK(s.at("recording_started").get<double>() >= before);
    CHECK(s.at("recording_started").get<double>() <= after);
    CHECK(t.stats().recording_started == s.at("recording_started").get<double>());
    REQUIRE(wait_for([&] { return t.stats().recorder.framesets_written > 60; }, 5.0));
    t.commands().invoke("recording.stop");
    CHECK(t.commands().invoke("status").at("recording_started").is_null());
    t.commands().invoke("tracking.stop");
  }

  // Played back, the recording is seekable: the playback bar's position, pause and length.
  Tracker t;
  Watchdog dog(t, 60);
  t.commands().invoke("playback.open", {{"path", folder}});
  t.commands().invoke("tracking.start");
  t.commands().invoke("playback.pause");
  t.commands().invoke("playback.seek", {{"position", 20}});
  REQUIRE(wait_for([&] { return t.commands().invoke("status").at("position") == 20; }, 3.0));
  const nlohmann::json s = t.commands().invoke("status");
  CHECK(s.at("seekable") == true);
  CHECK(s.at("paused") == true);
  CHECK(s.at("frame_count").get<std::int64_t>() > 20);
  t.commands().invoke("tracking.stop");
  remove_folder(data);
}

TEST_CASE("the version command and build id say which build this is (SPEC 5.1)") {
  Tracker t;
  const Json v = t.commands().invoke("version");
  const std::string version = v["version"];
  REQUIRE(version == std::string(oi::version()));
  // MAJOR.MINOR.PATCH
  REQUIRE(std::count(version.begin(), version.end(), '.') == 2);
  const std::string build = v["build"];
  REQUIRE(build.rfind(version, 0) == 0);
  if (!oi::git_commit().empty()) {
    REQUIRE(oi::git_commit().size() == 7);
    REQUIRE(build == version + "+" + std::string(oi::git_commit()) + (oi::built_dirty() ? ".dirty" : ""));
  } else {
    REQUIRE(build == version);
  }
}

namespace {
// Two live cameras that go quiet on cue (a camera unplugged, a headset taken off) and come back:
// grab() waits, as a real camera's does, until a frame comes or the run stops.
class QuietSource : public FrameSource {
 public:
  std::atomic<bool> quiet{false};
  [[nodiscard]] std::vector<CameraInfo> cameras() const override {
    return {{"camera 0", FrameRole::Eye, 64, 48, 100.0}, {"camera 1", FrameRole::Eye, 64, 48, 100.0}};
  }
  [[nodiscard]] std::array<EyeRegion, kEyeCount> eye_mapping() const override {
    return {EyeRegion{0, Rect{0, 0, 64, 48}, {}}, EyeRegion{1, Rect{0, 0, 64, 48}, {}}};
  }
  [[nodiscard]] std::string when_no_frames() const override { return "the test's cameras are quiet"; }
  bool grab(int camera, Frame& frame) override {
    do {
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
      if (stopped_) return false;
    } while (quiet);
    frame.resize(64, 48);
    for (int y = 0; y < 48; ++y) std::memset(frame.mutable_row(y), 128, 64);
    auto& info = frame.mutable_info();
    info.camera = camera;
    info.role = FrameRole::Eye;
    info.frame_number = ++given_[static_cast<std::size_t>(camera)];
    info.hw_timestamp = static_cast<double>(info.frame_number) / 100.0;
    info.host_timestamp = now();
    info.roi = Rect{0, 0, 64, 48};
    info.source_position = -1;
    return true;
  }
  void start(Pacing p) override {
    pacing_ = p;
    stopped_ = false;
  }
  void stop() override { stopped_ = true; }

 private:
  std::atomic<bool> stopped_{false};
  std::array<std::atomic<std::uint64_t>, 2> given_{};
};

bool has_event(const Tracker& t, const std::string& words = {}) {
  for (const auto& e : t.recent_events()) {
    if (e.source == "cameras" && e.message.find(words) != std::string::npos) return true;
  }
  return false;
}
}  // namespace

TEST_CASE("live cameras that go quiet are said to, with the source's reason, and so is their coming back (SPEC 15.2)",
          "[realtime]") {
  Tracker t;
  auto source = test_source("quiet", std::make_unique<QuietSource>());
  QuietSource* src = source.get();
  t.use_source(std::move(source));
  t.start(Pacing::RealTime);
  std::this_thread::sleep_for(std::chrono::milliseconds(400));
  auto st = t.stats();
  REQUIRE(st.no_frames_s.size() == 2);
  CHECK(st.no_frames_s[0] < 0.5);
  CHECK(st.no_frames_hint == "the test's cameras are quiet");
  CHECK_FALSE(has_event(t));
  // Quiet: the stats count the seconds at once; past 2 s, an event, with the source's reason.
  src->quiet = true;
  std::this_thread::sleep_for(std::chrono::milliseconds(2600));
  st = t.stats();
  CHECK(st.no_frames_s[0] > 2.0);
  CHECK(st.no_frames_s[1] > 2.0);
  CHECK(has_event(t, "camera 0: no frames for 2 s"));
  CHECK(has_event(t, "the test's cameras are quiet"));
  CHECK_FALSE(has_event(t, "frames again"));
  // Back: said once, and the count starts again.
  src->quiet = false;
  std::this_thread::sleep_for(std::chrono::milliseconds(600));
  CHECK(has_event(t, "camera 1: frames again, after"));
  CHECK(t.stats().no_frames_s[0] < 0.5);
  t.stop();
  // Stopped: nothing counted.
  const auto stopped = t.stats().no_frames_s;
  CHECK((stopped.empty() || stopped[0] == 0.0));
}

// ---- Changes to what the steps run on, while tracking (the live side made again; the cameras keep grabbing) ----

TEST_CASE("a camera's mounting changes while tracking: the frames turn, the numbering goes on, the models are forgotten") {
  Tracker t;
  Watchdog dog(t, 90);
  t.settings().set("source.cameras.synthetic.frame_rate", 200.0);
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 50; }, 5.0));
  int width = 0, height = 0;
  std::uint64_t before = 0;
  {
    const auto frames = t.latest_frames();
    REQUIRE(!frames.empty());
    width = frames[0]->width();
    height = frames[0]->height();
    before = frames[0]->info().frame_number;
    CHECK(frames[0]->info().rotation == 0);
  }
  REQUIRE(width != height);
  // The remounting by a person (the interface).
  const double started = now();
  REQUIRE(t.settings().set("rig.camera0.rotation", std::string("90"), ChangeOrigin::Ui).empty());
  WARN("the rotation took effect in " << 1000 * (now() - started) << " ms");
  REQUIRE(t.camera_rotation(0) == 90);
  REQUIRE(t.state() == State::Tracking);
  const std::uint64_t processed = t.stats().live_processed;
  REQUIRE(wait_for([&] { return t.stats().live_processed > processed + 50; }, 5.0));
  {
    const auto frames = t.latest_frames();
    REQUIRE(!frames.empty());
    CHECK(frames[0]->width() == height);
    CHECK(frames[0]->height() == width);
    CHECK(frames[0]->info().rotation == 90);
    CHECK(frames[0]->info().frame_number > before);  // the cameras never stopped
  }
  const auto cams = t.camera_infos();
  CHECK(cams[0].width == height);
  CHECK(cams[0].height == width);
  // The other direction again, and it still stops cleanly.
  REQUIRE(t.settings().set("rig.camera0.rotation", std::string("0"), ChangeOrigin::Ui).empty());
  const std::uint64_t again = t.stats().live_processed;
  REQUIRE(wait_for([&] { return t.stats().live_processed > again + 20; }, 5.0));
  CHECK(t.latest_frames()[0]->width() == width);
  t.commands().invoke("tracking.stop");
  REQUIRE(t.state() == State::Idle);
}

TEST_CASE("a camera's mirror changes while tracking: the frames flip at once, the numbering goes on, the models are forgotten; a recording stores them flipped back") {
  const fs::path data = temp_folder("mirror");
  std::string folder;
  {
    Tracker t;
    Watchdog dog(t, 90);
    t.settings().set("source.cameras.synthetic.frame_rate", 200.0);
    t.settings().set("recording.folder", data.string());
    REQUIRE(t.settings().to_json()["rig.camera0.mirror"] == true);
    t.commands().invoke("tracking.start");
    REQUIRE(wait_for([&] { return t.stats().live_processed > 50; }, 5.0));
    // Behind a mirror (the rig's default): the synthetic eye's picture arrives mirrored and the grab flips it back, so the pupil of the
    // left eye is where the corrected image has it: the flipped x of where it is drawn.
    std::uint64_t before = 0;
    {
      const auto frames = t.latest_frames();
      REQUIRE(!frames.empty());
      CHECK(frames[0]->info().mirrored);
      before = frames[0]->info().frame_number;
    }
    REQUIRE(t.settings().set("rig.camera0.mirror", false, ChangeOrigin::Ui).empty());
    REQUIRE(t.state() == State::Tracking);
    CHECK_FALSE(t.camera_mirror(0));
    const std::uint64_t processed = t.stats().live_processed;
    REQUIRE(wait_for([&] { return t.stats().live_processed > processed + 50; }, 5.0));
    {
      const auto frames = t.latest_frames();
      REQUIRE(!frames.empty());
      CHECK_FALSE(frames[0]->info().mirrored);
      CHECK(frames[0]->info().frame_number > before);  // the cameras never stopped
    }
    // And back; this time recorded.
    REQUIRE(t.settings().set("rig.camera0.mirror", true, ChangeOrigin::Ui).empty());
    const std::uint64_t again = t.stats().live_processed;
    REQUIRE(wait_for([&] { return t.stats().live_processed > again + 20; }, 5.0));
    folder = t.start_recording("flipped");
    REQUIRE(wait_for([&] { return t.stats().recorder.framesets_written > 20; }, 5.0));
    t.commands().invoke("tracking.stop");
  }
  // Played back, the camera is not behind a mirror: the recorded frames are flipped back already, so they flip no further.
  Tracker t;
  t.commands().invoke("playback.open", {{"path", folder}});
  CHECK(t.settings().to_json()["rig.camera0.mirror"] == false);
  CHECK(t.settings().to_json()["rig.camera0.rotation"] == "0");
  remove_folder(data);
}

TEST_CASE("the steps change while tracking: a step removed is gone from the next samples, a bad change leaves the run as it was") {
  Tracker t;
  Watchdog dog(t, 90);
  t.settings().set("source.cameras.synthetic.frame_rate", 200.0);
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 50; }, 5.0));
  const std::uint64_t n = t.stats().live_processed;
  const double before = now();
  t.commands().invoke("pipeline.remove", {{"step", "oi.glints.blob"}});
  WARN("the live side was made again in " << 1000 * (now() - before) << " ms");
  REQUIRE(t.state() == State::Tracking);
  REQUIRE(wait_for([&] { return t.stats().live_processed > n + 50; }, 5.0));
  {
    const auto s = t.latest_sample();
    REQUIRE(s);
    CHECK(s->read<out::PupilCenter>(Eye::Left).good());  // what stayed still tracks
    CHECK_FALSE(s->read<out::Glints>(Eye::Left).good());  // what was removed doesn't
  }
  // A step that isn't there is refused, and the run goes on as before.
  const std::uint64_t m = t.stats().live_processed;
  CHECK_THROWS_AS(t.commands().invoke("pipeline.set", {{"eye", Json::array({"no.such.step"})}}), CommandError);
  REQUIRE(t.state() == State::Tracking);
  REQUIRE(wait_for([&] { return t.stats().live_processed > m + 50; }, 5.0));
  // And one back.
  t.commands().invoke("pipeline.add", {{"component", "oi.glints.blob"}});
  const std::uint64_t k = t.stats().live_processed;
  const bool went_on = wait_for([&] { return t.stats().live_processed > k + 50; }, 5.0);
  if (!went_on) UNSCOPED_INFO("stuck: " << t.stats_json().dump());
  REQUIRE(went_on);
  CHECK(t.latest_sample()->read<out::Glints>(Eye::Left).good());
  t.commands().invoke("tracking.stop");
  REQUIRE(t.state() == State::Idle);
}

TEST_CASE("what the steps run on doesn't change while recording") {
  Tracker t;
  Watchdog dog(t, 90);
  t.settings().set("source.cameras.synthetic.frame_rate", 100.0);
  const auto dir = fs::temp_directory_path() / "openiris2-test-rebuild-recording";
  fs::remove_all(dir);
  REQUIRE(t.settings().set("recording.folder", dir.string()).empty());
  t.commands().invoke("tracking.start");
  t.commands().invoke("recording.start");
  REQUIRE(t.state() == State::Recording);
  CHECK_THROWS_AS(t.commands().invoke("pipeline.remove", {{"step", "oi.glints.blob"}}), CommandError);
  CHECK_FALSE(t.settings().set("rig.camera0.rotation", std::string("180"), ChangeOrigin::Ui).empty());  // refused by its level
  CHECK(t.camera_rotation(0) == 0);
  t.commands().invoke("tracking.stop");
  fs::remove_all(dir);
}

namespace {
// Cameras that give flat frames the moment they are asked, and a live path that is slower than they are: the source
// writes an output of its own for each frame set (PLUGINS-SPEC 9.1) and takes 300 µs to, as slow steps do. Offline
// the cameras then always come faster than the live path takes frame sets.
class SlowToTakeSource : public FrameSource {
 public:
  [[nodiscard]] std::vector<CameraInfo> cameras() const override {
    return {{"camera A", FrameRole::Eye, 64, 48, 1000.0}, {"camera B", FrameRole::Eye, 64, 48, 1000.0}};
  }
  [[nodiscard]] std::array<EyeRegion, kEyeCount> eye_mapping() const override {
    EyeRegion left{0, Rect{0, 0, 64, 48}, {}};
    EyeRegion right{1, Rect{0, 0, 64, 48}, {}};
    right.eye = Eye::Right;
    return {left, right};
  }
  void declare(Declarations& d) override { head_ = d.provide<out::HeadTrackerPose>("What the hardware says."); }
  void write(const FrameSet&, SampleBlock& sample) override {
    std::this_thread::sleep_for(std::chrono::microseconds(300));
    auto& o = sample.write(head_, 0, Status::Good);
    o.euler = {.z = 0, .y = 0, .x = 0};
    o.quaternion = {1, 0, 0, 0};
  }
  void start(Pacing p) override {
    pacing_ = p;
    stopped_ = false;
    next_ = {0, 0};
  }
  void stop() override { stopped_ = true; }
  bool grab(int camera, Frame& frame) override {
    if (stopped_) return false;
    auto& n = next_[static_cast<std::size_t>(camera)];
    frame.resize(64, 48);
    std::fill(frame.mutable_data(), frame.mutable_data() + 64 * 48, std::uint8_t{128});
    auto& info = frame.mutable_info();
    info.camera = camera;
    info.frame_number = n;
    info.hw_timestamp = static_cast<double>(n) * 0.001;
    info.host_timestamp = now();
    info.roi = Rect{0, 0, 64, 48};
    ++n;
    return !stopped_;
  }

 private:
  Out<out::HeadTrackerPose> head_;
  std::atomic<bool> stopped_{false};
  std::array<std::uint64_t, 2> next_{0, 0};
};
}  // namespace

TEST_CASE("the steps change again while the live side still replays the frame sets held for the last change") {
  // Sync holds the frame sets it makes while the live side is made again, and the new live thread replays them
  // before it takes any other, until a replay finds none held. Offline, with cameras faster than the live path, it
  // never does: changing the steps once more then waited for a replay that did not end (it ran until the test's
  // watchdog, or until a run of luck).
  Tracker t;
  Watchdog dog(t, 60);
  t.use_source(test_source("slow_to_take", std::make_unique<SlowToTakeSource>()));
  std::mutex mutex;
  std::vector<std::uint64_t> sequences;
  t.on_sample([&](const SampleRef& s) {
    std::lock_guard lock(mutex);
    sequences.push_back(s->info.sequence);
  });
  auto count = [&] {
    std::lock_guard lock(mutex);
    return sequences.size();
  };
  t.commands().invoke("tracking.start", {{"pacing", "as_fast_as_possible"}});
  REQUIRE(wait_for([&] { return count() >= 200; }, 10.0));
  for (int change = 0; change < 6; ++change) {
    // Changing the steps (taking one off, putting it back) while the replay of the last change is going on.
    const double began = now();
    t.commands().invoke("pipeline.remove", {{"step", "oi.glints.blob"}});
    t.commands().invoke("pipeline.add", {{"component", "oi.glints.blob"}});
    INFO("change " << change << " took " << now() - began << " s");
    CHECK(now() - began < 5.0 * time_scale());
    const std::size_t then = count();
    REQUIRE(wait_for([&] { return count() >= then + 200; }, 10.0));
  }
  t.commands().invoke("tracking.stop");
  std::lock_guard lock(mutex);
  for (std::size_t i = 1; i < sequences.size(); ++i) {
    if (sequences[i] != sequences[i - 1] + 1) {
      FAIL("a frame set is missing or out of order: " << sequences[i - 1] << " then " << sequences[i] << " at sample " << i);
    }
  }
}

TEST_CASE("the steps change while tracking offline: no frame set is missing from the samples, in order (gapless)") {
  Tracker t;
  Watchdog dog(t, 90);
  std::mutex mutex;
  std::vector<std::uint64_t> sequences;
  t.on_sample([&](const SampleRef& s) {
    std::lock_guard lock(mutex);
    sequences.push_back(s->info.sequence);
  });
  auto count = [&] {
    std::lock_guard lock(mutex);
    return sequences.size();
  };
  t.commands().invoke("tracking.start", {{"pacing", "as_fast_as_possible"}});
  REQUIRE(wait_for([&] { return count() >= 500; }, 10.0));
  t.commands().invoke("pipeline.remove", {{"step", "oi.glints.blob"}});
  const std::size_t at = count();
  REQUIRE(wait_for([&] { return count() >= at + 500; }, 10.0));
  t.commands().invoke("pipeline.add", {{"component", "oi.glints.blob"}});
  const std::size_t then = count();
  REQUIRE(wait_for([&] { return count() >= then + 500; }, 10.0));
  t.commands().invoke("tracking.stop");
  const auto st = t.stats();
  CHECK(st.live_skipped == 0);
  CHECK(st.unpaired == 0);
  CHECK(st.live_processed == st.framesets);
  std::lock_guard lock(mutex);
  REQUIRE(sequences.size() > 1500);
  for (std::size_t i = 1; i < sequences.size(); ++i) {
    if (sequences[i] != sequences[i - 1] + 1) {
      FAIL("a frame set is missing or out of order: " << sequences[i - 1] << " then " << sequences[i] << " at sample " << i);
    }
  }
}

namespace {
// Two cameras taking every frame together, the second's clock running `rate` times the first's (real cameras: a few parts per
// million apart); from frame `jump_at` on, the second's frames are `jump` seconds late besides (a follower a trigger out of step).
class DriftingClocksSource : public FrameSource {
 public:
  DriftingClocksSource(double rate, std::uint64_t jump_at, double jump) : rate_(rate), jump_at_(jump_at), jump_(jump) {}
  [[nodiscard]] std::vector<CameraInfo> cameras() const override {
    return {{"camera A", FrameRole::Eye, 64, 48, 1000.0}, {"camera B", FrameRole::Eye, 64, 48, 1000.0}};
  }
  [[nodiscard]] std::array<EyeRegion, kEyeCount> eye_mapping() const override {
    EyeRegion left{0, Rect{0, 0, 64, 48}, {}};
    EyeRegion right{1, Rect{0, 0, 64, 48}, {}};
    right.eye = Eye::Right;
    return {left, right};
  }
  void start(Pacing p) override {
    pacing_ = p;
    stopped_ = false;
    next_ = {0, 0};
  }
  void stop() override { stopped_ = true; }
  bool grab(int camera, Frame& frame) override {
    if (stopped_) return false;
    auto& n = next_[static_cast<std::size_t>(camera)];
    frame.resize(64, 48);
    std::fill(frame.mutable_data(), frame.mutable_data() + 64 * 48, std::uint8_t{128});
    auto& info = frame.mutable_info();
    info.camera = camera;
    info.frame_number = n;
    const double taken = static_cast<double>(n) * 0.001;  // the moment both took it
    // Each camera's own clock, with an epoch of its own: the second's runs at `rate` times the first's.
    info.hw_timestamp = camera == 0 ? 100.0 + taken : 5000.0 + taken * rate_ + (n >= jump_at_ ? jump_ : 0.0);
    info.host_timestamp = now();
    info.roi = Rect{0, 0, 64, 48};
    ++n;
    return !stopped_;
  }

 private:
  double rate_;
  std::uint64_t jump_at_;
  double jump_;
  std::atomic<bool> stopped_{false};
  std::array<std::uint64_t, 2> next_{0, 0};
};

// Runs `source` offline until it has made `sets` frame sets and at least `seconds` have passed (the check is said once a second).
bool said_not_in_step(std::unique_ptr<FrameSource> source, std::uint64_t sets, double seconds) {
  Tracker t;
  t.use_source(std::move(source));
  t.commands().invoke("tracking.start", {{"pacing", "as_fast_as_possible"}});
  const double began = now();
  REQUIRE(wait_for([&] { return t.stats().framesets >= sets && now() - began >= seconds; }, 60.0));
  t.commands().invoke("tracking.stop");
  return has_event(t, "not in step");
}
}  // namespace

TEST_CASE("cameras whose clocks drift apart slowly are in step; a frame a few periods off its partner is not (D544)") {
  // 300 ppm: 9 ms apart over the 30 000 sets, past a period (1 ms) after 3 s of the cameras' time; real cameras drift 7 ppm.
  SECTION("drifting clocks") {
    CHECK_FALSE(said_not_in_step(test_source("drifting", std::make_unique<DriftingClocksSource>(1.0003, ~std::uint64_t{0}, 0.0)), 30000, 2.5));
  }
  SECTION("drifting clocks, and then the second camera 5 ms late") {
    CHECK(said_not_in_step(test_source("drifting_jump", std::make_unique<DriftingClocksSource>(1.0003, 15000, 0.005)), 30000, 2.5));
  }
}

TEST_CASE("swapping which eye each camera sees while tracking: the views, their eyes and what is found follow") {
  Tracker t;
  Watchdog dog(t, 30);
  REQUIRE(t.settings().to_json()["rig.camera0.sees"] == "left eye");
  REQUIRE(t.settings().to_json()["rig.camera1.sees"] == "right eye");
  t.commands().invoke("tracking.start");
  auto camera_of = [&](Eye e) {
    const auto s = t.latest_sample();
    if (!s) return -2;
    const int v = s->layout().view_of(e);
    return v < 0 ? -1 : s->layout().view_eye(v) == e ? v : -3;
  };
  REQUIRE(wait_for([&] { return static_cast<bool>(t.latest_sample()); }, 10.0));
  const int left_view = camera_of(Eye::Left);
  const int right_view = camera_of(Eye::Right);
  REQUIRE(left_view >= 0);
  REQUIRE(right_view >= 0);
  // The frames of camera 0 (the first view) carry the view's pupil center in its own half.
  t.commands().invoke("settings.set", {{"path", "rig.camera0.sees"}, {"value", "right eye"}});
  t.commands().invoke("settings.set", {{"path", "rig.camera1.sees"}, {"value", "left eye"}});
  // The views are made again: each eye's view is its new camera's, and both are found.
  REQUIRE(wait_for([&] {
    const auto s = t.latest_sample();
    const auto* l = s ? s->view_info(Eye::Left) : nullptr;
    const auto* r = s ? s->view_info(Eye::Right) : nullptr;
    return l && r && l->camera == 1 && r->camera == 0 && s->read<out::PupilCenter>(Eye::Left).good() && s->read<out::PupilCenter>(Eye::Right).good();
  }, 10.0));
  t.commands().invoke("tracking.stop");
}

TEST_CASE("swapping which eye each camera sees while idle: tracking starts with the views swapped") {
  Tracker t;
  Watchdog dog(t, 30);
  t.commands().invoke("settings.set", {{"path", "rig.camera0.sees"}, {"value", "right eye"}});
  t.commands().invoke("settings.set", {{"path", "rig.camera1.sees"}, {"value", "left eye"}});
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] {
    const auto s = t.latest_sample();
    const auto* l = s ? s->view_info(Eye::Left) : nullptr;
    const auto* r = s ? s->view_info(Eye::Right) : nullptr;
    return l && r && l->camera == 1 && r->camera == 0 && s->read<out::PupilCenter>(Eye::Left).good() && s->read<out::PupilCenter>(Eye::Right).good();
  }, 10.0));
  t.commands().invoke("tracking.stop");
}

TEST_CASE("what a camera sees changed while idle: the recording's columns and the eyes' declarations follow at once") {
  Tracker t;
  auto has_eye = [&](int eye) {
    for (const auto& c : t.record_columns()) {
      if (c.eye == eye && c.output == "oi/pupil/center") return true;  // a view's output: an eye with no view has none
    }
    return false;
  };
  REQUIRE(has_eye(0));
  REQUIRE(has_eye(1));
  t.commands().invoke("settings.set", {{"path", "rig.camera1.sees"}, {"value", "nothing"}});
  CHECK(has_eye(0));
  CHECK_FALSE(has_eye(1));
  t.commands().invoke("settings.set", {{"path", "rig.camera0.sees"}, {"value", "right eye"}});
  CHECK_FALSE(has_eye(0));
  CHECK(has_eye(1));
}

namespace {

// A hiccup of the live thread, on the left eye's 600th frame set (tests): 20 ms, ten periods at 500 Hz.
std::atomic<int> stall_sets{0};
class Stall : public Stage {
 public:
  void declare(Declarations& d) override {
    d.describe("Stall (tests)", "For tests", "Sleeps once.", "Sleeps 20 ms on the 600th frame set.");
    (void)d.require<out::ImageEye>("The eye's image.");
  }
  void process(ViewContext& v) override {
    if (v.view == 0 && stall_sets.fetch_add(1) == 600) std::this_thread::sleep_for(std::chrono::milliseconds(20));
  }
};

struct Hiccup {
  TrackerStats stats;
  std::vector<std::uint64_t> sequences;  // of the samples, in the order they were made
  double longest_wait = 0;               // s: the longest a frame set waited for the live thread
};

/// 500 Hz in real time, one hiccup of the live thread in the middle, `lag` s of lag allowed (engine.live_lag).
Hiccup run_with_hiccup(double lag) {
  static const bool registered = [] {
    declare_test_family();
    StageRegistry::instance().add({"test", "stall", "", [] { return std::make_unique<Stall>(); }});
    return true;
  }();
  (void)registered;
  stall_sets = 0;
  Tracker t;
  Watchdog dog(t, 60);
  t.settings().set("source.cameras.synthetic.frame_rate", 500.0);
  REQUIRE(t.settings().set("engine.live_lag", lag).empty());
  t.add_step("oi.test.stall");
  REQUIRE(t.plugin_problems().empty());
  std::mutex mutex;
  Hiccup out;
  t.on_sample([&](const SampleRef& s) {
    std::lock_guard lock(mutex);
    out.sequences.push_back(s->info.sequence);
    out.longest_wait = std::max(out.longest_wait, s->info.times.process_start - s->info.times.arrival);
  });
  t.start();
  REQUIRE(wait_for([&] { return stall_sets.load() > 1100; }, 20.0));
  t.stop();  // what waits in the line is processed first: the counts are whole after it
  out.stats = t.stats();
  std::lock_guard lock(mutex);
  return out;
}

}  // namespace

TEST_CASE("a hiccup of the live thread costs late samples, not missing ones, within the lag allowed (engine.live_lag)", "[realtime]") {
  // No lag allowed: one slot, the frame sets that came during the hiccup but the newest are skipped.
  const Hiccup one_slot = run_with_hiccup(0.0);
  INFO("skipped " << one_slot.stats.live_skipped);
  CHECK(one_slot.stats.live_skipped >= 5);

  // 100 ms allowed (51 sets at 500 Hz): they wait, in order, and the live thread catches up.
  const Hiccup lagging = run_with_hiccup(0.1);
  INFO("skipped " << lagging.stats.live_skipped << ", longest wait " << lagging.longest_wait);
  CHECK(lagging.stats.live_skipped == 0);
  CHECK(lagging.stats.live_processed == lagging.stats.framesets);
  CHECK(lagging.longest_wait > 0.010);  // the late samples say how late they are
  REQUIRE(lagging.sequences.size() > 1000);
  for (std::size_t i = 1; i < lagging.sequences.size(); ++i) {
    if (lagging.sequences[i] != lagging.sequences[i - 1] + 1) {
      FAIL("a frame set is missing or out of order: " << lagging.sequences[i - 1] << " then " << lagging.sequences[i]);
    }
  }
}
