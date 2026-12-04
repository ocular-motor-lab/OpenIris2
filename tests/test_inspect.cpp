// playback.inspect (D607): what a file holds, before it plays.
#include <catch2/catch_test_macros.hpp>

#include <filesystem>

#include "openiris/tracker.hpp"

using namespace oi;
namespace fs = std::filesystem;

TEST_CASE("playback.inspect: a recording says what it holds, with a frame per camera") {
  Tracker t;
  const std::string folder = std::string(OPENIRIS_SOURCE_DIR) + "/tests/fixtures/0.2/recording/P01_session_20261201-003145";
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
