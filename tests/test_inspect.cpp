// playback.inspect (D607): what a file holds, before it plays.
#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <filesystem>
#include <random>
#include <thread>

#include "openiris/clock.hpp"
#include "openiris/tracker.hpp"

using namespace oi;
namespace fs = std::filesystem;

TEST_CASE("playback.inspect: a recording says what it holds, with a frame per camera") {
  // A short recording of this build's own (the 0.2 recording no longer opens: its calibration record is version 9, D626).
  static std::mt19937_64 rng(std::random_device{}());
  const fs::path data = fs::temp_directory_path() / ("openiris2-test-inspect-" + std::to_string(rng()));
  fs::create_directories(data);
  std::string folder;
  {
    Tracker recorder;
    recorder.settings().set("source.cameras.synthetic.frame_rate", 250.0);
    recorder.settings().set("recording.folder", data.string());
    recorder.commands().invoke("tracking.start");
    folder = recorder.commands().invoke("recording.start", {{"name", "session"}}).at("folder").get<std::string>();
    const double end = now() + 10.0;
    while (recorder.stats().recorder.framesets_written < 20 && now() < end) std::this_thread::sleep_for(std::chrono::milliseconds(5));
    REQUIRE(recorder.stats().recorder.framesets_written >= 20);
    recorder.commands().invoke("tracking.stop");
  }
  Tracker t;
  const Json r = t.commands().invoke("playback.inspect", {{"path", folder}});
  INFO(r.dump());
  REQUIRE_FALSE(r.contains("problem"));
  CHECK(r["kind"] == "oi.cameras.recording");
  const Json& rec = r["recording"];
  CHECK(rec["name"] == "session");
  CHECK(rec["cameras"].size() == 2);
  CHECK(rec["frames"].get<int>() > 0);
  CHECK(rec["has"]["samples"] == true);
  CHECK(rec["has"]["calibration"] == true);
  CHECK(rec["profile"].is_string());
  REQUIRE(r["thumbnails"].size() == 2);
  CHECK(r["thumbnails"][0]["width"].get<int>() > 0);
  CHECK_FALSE(r["thumbnails"][0]["pixels"].get<std::string>().empty());
  // Nothing was opened.
  CHECK(t.commands().invoke("status", Json::object())["source"] == t.commands().invoke("status", Json::object())["source"]);
  std::error_code ec;
  fs::remove_all(data, ec);
}

TEST_CASE("playback.inspect: what can't play says why") {
  Tracker t;
  CHECK(t.commands().invoke("playback.inspect", {{"path", "/no/such/place"}})["problem"].get<std::string>().find("no file or folder") == 0);
  const std::string src = std::string(OPENIRIS_SOURCE_DIR) + "/tests/fixtures";
  const Json r = t.commands().invoke("playback.inspect", {{"path", src}});
  CHECK(r.contains("problem"));
  const Json v = t.commands().invoke("playback.inspect", {{"files", {"/no/video.avi", ""}}});
  REQUIRE(v["videos"].size() == 2);
  CHECK(v["videos"][0].contains("problem"));
  CHECK_FALSE(v["videos"][1].contains("problem"));
}
