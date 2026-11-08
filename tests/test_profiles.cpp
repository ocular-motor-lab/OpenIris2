#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <random>

#include <nlohmann/json.hpp>

#include "openiris/profiles.hpp"
#include "openiris/video_source.hpp"
#include "openiris/tracker.hpp"

using namespace oi;
namespace fs = std::filesystem;

namespace {

fs::path temp_folder(const std::string& name) {
  static std::mt19937_64 rng(std::random_device{}());
  fs::path p = fs::temp_directory_path() / ("openiris2-test-" + name + "-" + std::to_string(rng()));
  fs::create_directories(p);
  return p;
}

void remove_folder(const fs::path& p) {
  std::error_code ec;
  fs::remove_all(p, ec);
}

double setting(Tracker& t, const char* path) { return t.settings().to_json().at(path).get<double>(); }

}  // namespace

TEST_CASE("every built-in profile is valid and loads") {
  Tracker t;
  for (const auto& p : built_in_profiles()) {
    INFO(p["name"].get<std::string>());
    REQUIRE(validate_profile(p).empty());
    // The sample videos are on the developer's machine, not on CI.
    if (p["source"].value("type", "") == "samples" && (!video_files_supported() || find_sample_videos().empty())) continue;
    const auto problems = t.load_profile(p["name"]);
    REQUIRE(problems.empty());
    REQUIRE(t.current_profile() == p["name"].get<std::string>());
  }
}

TEST_CASE("loading a profile applies its settings over the defaults") {
  Tracker t;
  t.settings().set("pipeline.pupil.threshold", 77.0);  // not in the profile: back to the default
  t.load_profile("Synthetic eyes, 250 Hz, noisy");
  REQUIRE(setting(t, "source.synthetic.frame_rate") == 250.0);
  REQUIRE(setting(t, "source.synthetic.noise") == 8.0);
  REQUIRE(setting(t, "pipeline.pupil.threshold") == 60.0);
}

TEST_CASE("a saved profile loads back the same setup, and machine settings stay put") {
  const fs::path dir = temp_folder("profiles");
  {
    Tracker t;
    t.settings().set("profiles.folder", dir.string());
    t.settings().set("recording.folder", (dir / "data").string());
    t.settings().set("pipeline.pupil.threshold", 52.0);
    t.settings().set("source.synthetic.noise", 5.0);
    const std::string file = t.save_profile("My rig", "test rig");
    REQUIRE(fs::exists(file));

    std::ifstream in(file);
    const auto j = nlohmann::json::parse(in);
    REQUIRE(validate_profile(j).empty());
    REQUIRE_FALSE(j["settings"].contains("recording.folder"));  // machine setting, not saved
    REQUIRE(j["pipeline"]["pupil"] == "pupil.centroid");

    t.load_profile("Synthetic eyes, 1000 Hz");
    REQUIRE(setting(t, "pipeline.pupil.threshold") == 60.0);
    const auto list = t.profiles();
    REQUIRE(std::any_of(list.begin(), list.end(), [](const auto& p) { return p.name == "My rig" && !p.built_in; }));
    t.load_profile("My rig");
    REQUIRE(setting(t, "pipeline.pupil.threshold") == 52.0);
    REQUIRE(setting(t, "source.synthetic.noise") == 5.0);
    REQUIRE(t.settings().to_json()["recording.folder"] == (dir / "data").string());
  }
  remove_folder(dir);
}

TEST_CASE("bad names and bad profiles are refused, leaving the setup unchanged") {
  const fs::path dir = temp_folder("badprofiles");
  {
    Tracker t;
    t.settings().set("profiles.folder", dir.string());
    REQUIRE_THROWS_AS(t.save_profile("Synthetic eyes, 1000 Hz"), CommandError);  // built-in name
    REQUIRE_THROWS_AS(t.save_profile("../escape"), CommandError);
    REQUIRE_THROWS_AS(t.save_profile(""), CommandError);
    REQUIRE_THROWS_AS(t.load_profile("does not exist"), CommandError);

    // A profile naming a stage that doesn't exist.
    std::ofstream(dir / "broken.json") << R"({"openiris2_profile": 1, "name": "Broken",
      "pipeline": {"pupil": "no.such.stage"}, "settings": {"pipeline.pupil.threshold": 10}})";
    t.settings().set("pipeline.pupil.threshold", 61.0);
    REQUIRE_THROWS_AS(t.load_profile("Broken"), CommandError);
    REQUIRE(setting(t, "pipeline.pupil.threshold") == 61.0);  // untouched
    REQUIRE(t.pipeline_config()["pupil"] == "pupil.centroid");

    // Unknown settings in a profile are reported, not fatal.
    std::ofstream(dir / "old.json") << R"({"openiris2_profile": 1, "name": "Old",
      "settings": {"pipeline.pupil.threshold": 58, "a.removed.setting": 3}})";
    const auto problems = t.load_profile("Old");
    REQUIRE(problems.size() == 1);
    REQUIRE(setting(t, "pipeline.pupil.threshold") == 58.0);
  }
  remove_folder(dir);
}

TEST_CASE("profiles can't be loaded while tracking") {
  Tracker t;
  t.start();
  REQUIRE_THROWS_AS(t.load_profile("Synthetic eyes, 1000 Hz"), CommandError);
  t.stop();
}
