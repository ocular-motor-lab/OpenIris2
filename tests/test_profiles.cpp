#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <random>

#include <nlohmann/json.hpp>

#include "openiris/profiles.hpp"
#include "openiris/source.hpp"
#include "openiris/video_source.hpp"
#include "openiris/tracker.hpp"
#include "openiris/settings.hpp"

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

double setting(Tracker& t, const std::string& path) { return t.settings().to_json().at(path).get<double>(); }

}  // namespace

TEST_CASE("every built-in profile is valid and loads") {
  Tracker t;
  for (const auto& p : built_in_profiles()) {
    INFO(p["name"].get<std::string>());
    REQUIRE(validate_profile(p).empty());
    // The sample videos are on the developer's machine, not on CI.
    if (p["source"].value("type", "") == "samples" && (!video_files_supported() || find_sample_videos().empty())) continue;
    // A webcam may not be there (CI), and opening one can ask the user for permission.
    if (p["source"].value("type", "") == "webcam") continue;
    // FLIR cameras need the spinnaker plugin, which needs the SDK (the cameras open only at Start).
    if (p["source"].value("type", "") == "spinnaker" && SourceRegistry::instance().find("spinnaker") == nullptr) continue;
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
  REQUIRE(setting(t, "pipeline.pupil.threshold.left") == 60.0);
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
    // Its steps, each with its connections (PLUGINS-SPEC 18.8).
    REQUIRE(j["pipeline"]["eye"][0]["step"] == "pupil.centroid.approx");
    bool pupil = false;
    for (const auto& s : j["pipeline"]["eye"]) pupil = pupil || s["step"] == "pupil.centroid";
    REQUIRE(pupil);
    REQUIRE(j["calibration"][0]["inputs"]["oi/pupil/center"] == "pupil.centroid");

    t.load_profile("Synthetic eyes, 1000 Hz");
    REQUIRE(setting(t, "pipeline.pupil.threshold.left") == 60.0);
    const auto list = t.profiles();
    REQUIRE(std::any_of(list.begin(), list.end(), [](const auto& p) { return p.name == "My rig" && !p.built_in; }));
    t.load_profile("My rig");
    REQUIRE(setting(t, "pipeline.pupil.threshold.left") == 52.0);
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
      "pipeline": {"eye": ["no.such.stage"]}, "settings": {"pipeline.pupil.threshold": 10}})";
    t.settings().set("pipeline.pupil.threshold", 61.0);
    const Json before = t.pipeline_config();
    REQUIRE_THROWS_AS(t.load_profile("Broken"), CommandError);
    REQUIRE(setting(t, "pipeline.pupil.threshold.left") == 61.0);  // untouched
    REQUIRE(t.pipeline_config() == before);
    // One in the old form, with slots: not a valid profile, saying why, and not loaded.
    const Json slots = Json::parse(R"({"openiris2_profile": 1, "name": "Slots", "pipeline": {"pupil": "pupil.centroid"}})");
    const auto why = validate_profile(slots);
    REQUIRE(why.size() == 1);
    REQUIRE(why[0].find("there are no slots") != std::string::npos);
    std::ofstream(dir / "slots.json") << slots.dump();
    REQUIRE_THROWS_AS(t.load_profile("Slots"), CommandError);
    REQUIRE(t.pipeline_config() == before);

    // Unknown settings in a profile are reported, not fatal.
    std::ofstream(dir / "old.json") << R"({"openiris2_profile": 1, "name": "Old",
      "settings": {"pipeline.pupil.threshold": 58, "a.removed.setting": 3}})";
    const auto problems = t.load_profile("Old");
    REQUIRE(problems.size() == 1);
    REQUIRE(setting(t, "pipeline.pupil.threshold.left") == 58.0);
  }
  remove_folder(dir);
}

TEST_CASE("profiles can't be loaded while tracking") {
  Tracker t;
  t.start();
  REQUIRE_THROWS_AS(t.load_profile("Synthetic eyes, 1000 Hz"), CommandError);
  t.stop();
}

TEST_CASE("profiles choose the Adjust parameters and the Monitor panels, and save them") {
  const fs::path folder = temp_folder("adjust");
  Tracker t;
  t.settings().set("profiles.folder", folder.string());
  // By default: the subject parameters the stages declare.
  auto adjust = t.adjust_parameters();
  REQUIRE(std::find(adjust.begin(), adjust.end(), "pipeline.pupil.threshold") != adjust.end());
  REQUIRE(std::find(adjust.begin(), adjust.end(), "pipeline.glints.threshold") != adjust.end());
  REQUIRE(std::find(adjust.begin(), adjust.end(), "pipeline.pupil.angles") == adjust.end());
  REQUIRE(t.monitor_panels() == std::vector<std::string>{"horizontal", "vertical"});

  {
    std::ofstream out(folder / "No glints.json");
    out << R"({"openiris2_profile": 1, "name": "No glints",
      "adjust": {"add": ["pipeline.pupil.angles"], "hide": ["pipeline.glints.threshold"]},
      "monitor": {"panels": ["horizontal", "vertical", "size"]},
      "settings": {"pipeline.pupil.threshold": 50, "pipeline.pupil.softness.right": 12}})";
  }
  REQUIRE(t.load_profile("No glints").empty());
  adjust = t.adjust_parameters();
  REQUIRE(std::find(adjust.begin(), adjust.end(), "pipeline.pupil.angles") != adjust.end());
  REQUIRE(std::find(adjust.begin(), adjust.end(), "pipeline.glints.threshold") == adjust.end());
  REQUIRE(t.monitor_panels() == std::vector<std::string>{"horizontal", "vertical", "size"});
  // The profile's value for a per-eye setting, set through its base path or per eye.
  REQUIRE(t.profile_value("pipeline.pupil.threshold.left") == 50);
  REQUIRE(t.profile_value("pipeline.pupil.softness.right") == 12);
  REQUIRE(t.profile_value("pipeline.pupil.softness.left").is_null());
  REQUIRE(setting(t, "pipeline.pupil.threshold.right") == 50.0);

  // Panels changed in the session are saved with the profile.
  t.set_monitor_panels({"vertical"});
  t.save_profile("Mine", "");
  REQUIRE(t.load_profile("Mine").empty());
  REQUIRE(t.monitor_panels() == std::vector<std::string>{"vertical"});
  adjust = t.adjust_parameters();
  REQUIRE(std::find(adjust.begin(), adjust.end(), "pipeline.glints.threshold") == adjust.end());
  remove_folder(folder);
}

TEST_CASE("a profile with a malformed adjust or monitor section is refused") {
  REQUIRE_FALSE(validate_profile(nlohmann::json::parse(R"({"openiris2_profile":1,"name":"x","adjust":{"add":3}})")).empty());
  REQUIRE_FALSE(validate_profile(nlohmann::json::parse(R"({"openiris2_profile":1,"name":"x","monitor":{"panels":[1]}})")).empty());
}

TEST_CASE("user profiles can be renamed and deleted; built-in ones can't") {
  const fs::path folder = temp_folder("manage");
  Tracker t;
  t.settings().set("profiles.folder", folder.string());
  t.save_profile("First", "");
  t.rename_profile("First", "Second");
  auto has = [&](const std::string& name) {
    const auto list = t.profiles();
    return std::any_of(list.begin(), list.end(), [&](const auto& p) { return p.name == name && !p.built_in; });
  };
  REQUIRE_FALSE(has("First"));
  REQUIRE(has("Second"));
  REQUIRE(t.current_profile() == "Second");
  REQUIRE(t.load_profile("Second").empty());
  t.save_profile("Third", "");
  REQUIRE_THROWS_AS(t.rename_profile("Second", "Third"), CommandError);  // taken
  REQUIRE_THROWS_AS(t.rename_profile("Second", built_in_profiles()[0]["name"].get<std::string>()), CommandError);
  REQUIRE_THROWS_AS(t.delete_profile(built_in_profiles()[0]["name"].get<std::string>()), CommandError);
  t.commands().invoke("profile.delete", {{"name", "Second"}});
  REQUIRE_FALSE(has("Second"));
  REQUIRE(has("Third"));
  REQUIRE_THROWS_AS(t.delete_profile("Second"), CommandError);
  remove_folder(folder);
}

TEST_CASE("a profile keeps the FLIR cameras: listed, and loaded back with their serials") {
  const fs::path dir = temp_folder("flirprofiles");
  {
    Tracker t;
    t.settings().set("profiles.folder", dir.string());
    try {
      t.commands().invoke("source.spinnaker");  // chooses the source; the cameras open only at Start
    } catch (const std::exception& e) {
      remove_folder(dir);
      SKIP(std::string("no FLIR source in this build: ") + e.what());
    }
    REQUIRE(t.settings().set("source.spinnaker.frame_rate", 500.0).empty());
    REQUIRE(t.settings().set("source.spinnaker.camera0.serial", std::string("23022685")).empty());
    REQUIRE(t.settings().set("source.spinnaker.camera1.serial", std::string("23022672")).empty());
    const std::string file = t.save_profile("FLIR rig", "two cameras");
    std::ifstream in(file);
    const auto j = nlohmann::json::parse(in);
    CHECK(validate_profile(j).empty());
    CHECK(j["source"]["type"] == "spinnaker");
    const auto list = t.profiles();
    REQUIRE(std::any_of(list.begin(), list.end(), [](const auto& p) { return p.name == "FLIR rig"; }));

    t.load_profile("Synthetic eyes, 1000 Hz");
    CHECK(t.stats().source == "synthetic");
    t.load_profile("FLIR rig");
    CHECK(t.source_contract().at("id") == "spinnaker");
    const auto values = t.settings().to_json();
    CHECK(values["source.spinnaker.frame_rate"] == 500.0);
    CHECK(values["source.spinnaker.camera0.serial"] == "23022685");
    CHECK(values["source.spinnaker.camera1.serial"] == "23022672");
  }
  remove_folder(dir);
}

TEST_CASE("settings renamed after their plugin: the old names still work, in profiles and by name") {
  // A calibration's and an analysis plugin's settings are named after the plugin (PLUGINS-SPEC 17.7).
  REQUIRE(current_setting_path("calibration.eye.settle") == "calibration.gaze.eye_model.settle");
  REQUIRE(current_setting_path("calibration.gaze.settle") == "calibration.gaze.poly.settle");
  REQUIRE(current_setting_path("calibration.gaze.eye_model.settle") == "calibration.gaze.eye_model.settle");
  REQUIRE(current_setting_path("analysis.saccades.threshold") == "analysis.saccades.velocity.threshold");
  REQUIRE(current_setting_path("pipeline.pupil.threshold") == "pipeline.pupil.threshold");

  const fs::path dir = temp_folder("renamed");
  {
    Tracker t;
    t.settings().set("profiles.folder", dir.string());
    // Every calibration and analysis setting is under its plugin's ID.
    for (const auto& d : t.settings().descriptors()) {
      for (const char* kind : {"calibration.", "analysis."}) {
        if (d.path.rfind(kind, 0) != 0 || d.path.rfind("calibration.display.", 0) == 0) continue;
        INFO(d.path);
        const bool named = d.path.rfind("calibration.gaze.", 0) == 0 || d.path.rfind("calibration.head.reference.", 0) == 0 ||
                           d.path.rfind("analysis.saccades.velocity.", 0) == 0 || d.path.rfind("analysis.blinks.status.", 0) == 0;
        REQUIRE(named);
        REQUIRE(current_setting_path(d.path) == d.path);  // no current name is an old one
      }
    }
    // By name, from a script.
    REQUIRE(t.settings().set("analysis.saccades.threshold", 250.0).empty());
    REQUIRE(setting(t, "analysis.saccades.velocity.threshold") == 250.0);
    REQUIRE(t.settings().index_of("analysis.saccades.threshold") == t.settings().index_of("analysis.saccades.velocity.threshold"));

    // A profile saved before the rename loads, and isn't changed by loading.
    std::ofstream(dir / "before.json") << R"({"openiris2_profile": 1, "name": "Before",
      "settings": {"analysis.saccades.threshold": 222, "analysis.blinks.min_duration": 0.05}})";
    REQUIRE(t.load_profile("Before").empty());
    REQUIRE(setting(t, "analysis.saccades.velocity.threshold") == 222.0);
    REQUIRE(setting(t, "analysis.blinks.status.min_duration") == 0.05);
    REQUIRE(t.commands().invoke("profile.status")["unsaved"].empty());
  }
  remove_folder(dir);
}
