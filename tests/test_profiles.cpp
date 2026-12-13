#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <random>

#include <nlohmann/json.hpp>

#include "openiris/monitor.hpp"
#include "openiris/playback.hpp"
#include "openiris/plugin_loader.hpp"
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
    if (p["source"].value("type", "") == "oi.cameras.samples" && (!video_files_supported() || find_sample_videos().empty())) continue;
    // A webcam may not be there (CI), and opening one can ask the user for permission.
    if (p["source"].value("type", "") == "oi.cameras.webcam") continue;
    // FLIR cameras need the spinnaker plugin, which needs the SDK (the cameras open only at Start).
    if (p["source"].value("type", "") == "spinnaker.cameras" && !SourceRegistry::instance().find("spinnaker.cameras").has_value()) continue;
    const auto problems = t.load_profile(p["name"]);
    REQUIRE(problems.empty());
    REQUIRE(t.current_profile() == p["name"].get<std::string>());
  }
}

TEST_CASE("a profile that uses a plugin comes with it; the list says which (UI-SPEC 4)") {
  Tracker t;
  for (const auto& p : built_in_profiles()) {
    const std::string name = p["name"];
    const std::string brings = ProfileRegistry::instance().plugin_of(name);
    INFO(name << " from " << (brings.empty() ? std::string("the core") : brings));
    const auto used = plugins_used(p);
    // A plugin that gives no component (other_eyes: profiles of the core's own source, with a population it names) has nothing for its profiles to use.
    // A file reader is nothing a profile can name (the file plays in place of the profile's cameras), so one that gives only readers (eyelink) is as
    // one that gives none: its profiles are on the cameras that stand in for the file.
    bool gives = false;
    for (const auto& m : plugin_modules_json()) {
      if (m.value("name", "") != brings) continue;
      for (const auto& id : m["components"]) gives = gives || !FileReaderRegistry::instance().find(id.get<std::string>()).has_value();
    }
    if (brings.empty()) {
      CHECK(used.empty());  // the core's own use none
    } else if (gives) {
      // A plugin's own use it (and maybe others: SaccadeJS's uses MediaPipe's face).
      CHECK(std::find(used.begin(), used.end(), brings) != used.end());
    }
  }
  // profile.list names the plugin, so the start screen can group by it; not for the core's.
  bool core = false, plugin = false;
  for (const auto& p : t.commands().invoke("profile.list")) {
    if (p["name"] == "Basic synthetic eyes, 1000 Hz") {
      core = true;
      CHECK_FALSE(p.contains("plugin"));
    }
    if (p["name"] == "Varjo headset (simulated)") {
      plugin = true;
      CHECK(p.value("plugin", "") == "varjo");
    }
  }
  CHECK(core);
  CHECK(plugin);
}

TEST_CASE("loading a profile applies its settings over the defaults") {
  Tracker t;
  t.settings().set("pipeline.pupil.threshold", 77.0);  // not in the profile: back to the default
  t.load_profile("Basic synthetic eyes, 250 Hz, noisy");
  REQUIRE(setting(t, "source.cameras.synthetic.frame_rate") == 250.0);
  REQUIRE(setting(t, "source.cameras.synthetic.noise") == 8.0);
  REQUIRE(setting(t, "pipeline.pupil.threshold.left") == 60.0);
}

TEST_CASE("a saved profile loads back the same setup, and machine settings stay put") {
  const fs::path dir = temp_folder("profiles");
  {
    Tracker t;
    t.settings().set("profiles.folder", dir.string());
    t.settings().set("recording.folder", (dir / "data").string());
    t.settings().set("pipeline.pupil.threshold", 52.0);
    t.settings().set("source.cameras.synthetic.noise", 5.0);
    const std::string file = t.save_profile("My rig", "test rig");
    REQUIRE(fs::exists(file));

    std::ifstream in(file);
    const auto j = nlohmann::json::parse(in);
    REQUIRE(validate_profile(j).empty());
    REQUIRE_FALSE(j["settings"].contains("recording.folder"));  // machine setting, not saved
    // Its steps, each with its connections (PLUGINS-SPEC 18.8).
    REQUIRE(j["pipeline"]["eye"][0]["step"] == "oi.pupil_approx.blob");
    bool pupil = false;
    for (const auto& s : j["pipeline"]["eye"]) pupil = pupil || s["step"] == "oi.pupil.centroid";
    REQUIRE(pupil);
    REQUIRE(j["calibration"][0]["inputs"]["oi/pupil/center"] == "oi.pupil.centroid");

    t.load_profile("Basic synthetic eyes, 1000 Hz");
    REQUIRE(setting(t, "pipeline.pupil.threshold.left") == 60.0);
    const auto list = t.profiles();
    REQUIRE(std::any_of(list.begin(), list.end(), [](const auto& p) { return p.name == "My rig" && !p.built_in; }));
    t.load_profile("My rig");
    REQUIRE(setting(t, "pipeline.pupil.threshold.left") == 52.0);
    REQUIRE(setting(t, "source.cameras.synthetic.noise") == 5.0);
    REQUIRE(t.settings().to_json()["recording.folder"] == (dir / "data").string());
  }
  remove_folder(dir);
}

TEST_CASE("bad names and bad profiles are refused, leaving the setup unchanged") {
  const fs::path dir = temp_folder("badprofiles");
  {
    Tracker t;
    t.settings().set("profiles.folder", dir.string());
    REQUIRE_THROWS_AS(t.save_profile("Basic synthetic eyes, 1000 Hz"), CommandError);  // built-in name
    REQUIRE_THROWS_AS(t.save_profile("../escape"), CommandError);
    REQUIRE_THROWS_AS(t.save_profile(""), CommandError);
    REQUIRE_THROWS_AS(t.load_profile("does not exist"), CommandError);

    // A profile with a plugin in the wrong list (a step whose plugin isn't here loads: see below).
    std::ofstream(dir / "broken.json") << R"({"openiris2_profile": 6, "name": "Broken",
      "pipeline": {"eye": ["oi.gaze.eye_model"]}, "settings": {"pipeline.pupil.threshold": 10}})";
    t.settings().set("pipeline.pupil.threshold", 61.0);
    const Json before = t.pipeline_config();
    REQUIRE_THROWS_AS(t.load_profile("Broken"), CommandError);
    REQUIRE(setting(t, "pipeline.pupil.threshold.left") == 61.0);  // untouched
    REQUIRE(t.pipeline_config() == before);
    // A pipeline with something other than its two lists: not a valid profile, saying why, and not loaded.
    const Json other = Json::parse(R"({"openiris2_profile": 6, "name": "Other", "pipeline": {"pupil": "oi.pupil.centroid"}})");
    const auto why = validate_profile(other);
    REQUIRE(why.size() == 1);
    REQUIRE(why[0].find("isn't a list of steps") != std::string::npos);
    std::ofstream(dir / "other_list.json") << other.dump();
    REQUIRE_THROWS_AS(t.load_profile("Other"), CommandError);
    REQUIRE(t.pipeline_config() == before);

    // Unknown settings in a profile are reported, not fatal.
    std::ofstream(dir / "old.json") << R"({"openiris2_profile": 6, "name": "Old",
      "settings": {"pipeline.pupil.threshold": 58, "a.removed.setting": 3}})";
    const auto problems = t.load_profile("Old");
    REQUIRE(problems.size() == 1);
    REQUIRE(setting(t, "pipeline.pupil.threshold.left") == 58.0);

    // A key of its source object that the source's type does not hold: reported too, not fatal (docs/interfaces.md, rule 1:
    // a profile with a key this build does not know loads with a warning). The command that chooses a source refuses it.
    std::ofstream(dir / "stray.json") << R"({"openiris2_profile": 6, "name": "Stray",
      "source": {"type": "oi.cameras.synthetic", "device": 1, "later": true}, "settings": {"pipeline.pupil.threshold": 57}})";
    const auto stray = t.load_profile("Stray");
    REQUIRE(stray.size() == 2);
    CHECK(stray[0].find("its source: Basic synthetic eyes (oi.cameras.synthetic) takes no \"device\"") != std::string::npos);
    CHECK(stray[0].find("holds its type alone") != std::string::npos);
    CHECK(stray[0].find("ignored") != std::string::npos);
    CHECK(stray[1].find("takes no \"later\"") != std::string::npos);
    CHECK(t.source()->id() == "oi.cameras.synthetic");
    REQUIRE(setting(t, "pipeline.pupil.threshold.left") == 57.0);  // the rest of it loaded
    // Kept as the profile gave it: saving it again loses nothing a later build wrote.
    t.save_profile("Stray copy");
    const Json saved = Json::parse(std::ifstream(dir / "Stray copy.json"));
    CHECK(saved.at("source") == Json::parse(R"({"type": "oi.cameras.synthetic", "device": 1, "later": true})"));
    CHECK_THROWS_AS(t.commands().invoke("source.set", {{"type", "oi.cameras.synthetic"}, {"device", 1}}), CommandError);
  }
  remove_folder(dir);
}

TEST_CASE("profiles can't be loaded while tracking") {
  Tracker t;
  t.start();
  REQUIRE_THROWS_AS(t.load_profile("Basic synthetic eyes, 1000 Hz"), CommandError);
  t.stop();
}

TEST_CASE("the Adjust parameters are what the steps declare; profiles choose the Monitor panels, and save them") {
  const fs::path folder = temp_folder("adjust");
  Tracker t;
  t.settings().set("profiles.folder", folder.string());
  // The subject parameters the steps declare (UI-SPEC 8.3); profiles don't choose them.
  auto adjust = t.adjust_parameters();
  REQUIRE(std::find(adjust.begin(), adjust.end(), "pipeline.pupil.threshold") != adjust.end());
  REQUIRE(std::find(adjust.begin(), adjust.end(), "pipeline.glints.threshold") != adjust.end());
  REQUIRE(std::find(adjust.begin(), adjust.end(), "pipeline.pupil.centroid.angles") == adjust.end());
  // A profile with no panel list of its own starts with the default, chosen when it is loaded from what its steps produce (D589); the
  // 1000 Hz synthetic profile lists the pupil's position of its own (the PI, 2026-12-03: nothing to calibrate on a synthetic eye).
  REQUIRE(t.load_profile("Basic synthetic eyes, 1000 Hz").empty());
  REQUIRE(t.monitor_panels() == std::vector<std::string>{"oi/pupil/center:center.x", "oi/pupil/center:center.y"});
  REQUIRE(t.load_profile("Basic synthetic eyes, 250 Hz, noisy").empty());
  REQUIRE(t.monitor_panels() == default_panels(t.produced_outputs()));
  REQUIRE_FALSE(t.monitor_panels().empty());

  {
    std::ofstream out(folder / "Bigger.json");
    out << R"({"openiris2_profile": 6, "name": "Bigger",
      "monitor": {"panels": ["oi/pupil/center:center.x", "oi/pupil/center:center.y", "oi/pupil/size:area"]},
      "settings": {"pipeline.pupil.threshold": 50, "pipeline.pupil.blur.right": 2}})";
  }
  REQUIRE(t.load_profile("Bigger").empty());
  REQUIRE(t.adjust_parameters() == adjust);
  REQUIRE(t.monitor_panels() == std::vector<std::string>{"oi/pupil/center:center.x", "oi/pupil/center:center.y", "oi/pupil/size:area"});
  // The profile's value for a per-eye setting, set through its base path or per eye.
  REQUIRE(t.profile_value("pipeline.pupil.threshold.left") == 50);
  REQUIRE(t.profile_value("pipeline.pupil.blur.right") == 2);
  REQUIRE(t.profile_value("pipeline.pupil.blur.left").is_null());
  REQUIRE(setting(t, "pipeline.pupil.threshold.right") == 50.0);

  // Panels changed in the session are saved with the profile; a saved profile has no "adjust".
  t.set_monitor_panels({"oi/pupil/center:center.y"});
  t.save_profile("Mine", "");
  {
    std::ifstream in(folder / "Mine.json");
    REQUIRE_FALSE(nlohmann::json::parse(in).contains("adjust"));
  }
  REQUIRE(t.load_profile("Mine").empty());
  REQUIRE(t.monitor_panels() == std::vector<std::string>{"oi/pupil/center:center.y"});

  // Each panel's y axis (UI-SPEC 6.1): a fixed range, a fixed middle; an unsaved change, saved
  // with the profile, and gone with its panel. A wrong one is refused.
  REQUIRE(t.monitor_axes().empty());
  t.set_monitor_panels({"oi/pupil/center:center.y", "oi/pupil/center:center.x"});
  t.set_monitor_axes(nlohmann::json::parse(R"({"oi/pupil/center:center.y": {"span": 40}, "oi/pupil/center:center.x": {"span": 60, "center": 150}})"));
  const auto unsaved = t.unsaved_changes();
  CHECK(std::find(unsaved.begin(), unsaved.end(), "monitor") != unsaved.end());
  t.save_profile("Axes", "");
  REQUIRE(t.load_profile("Axes").empty());
  CHECK(t.monitor_axes()["oi/pupil/center:center.x"]["center"] == 150);
  CHECK(t.monitor_axes()["oi/pupil/center:center.y"]["span"] == 40);
  t.set_monitor_panels({"oi/pupil/center:center.x"});
  CHECK_FALSE(t.monitor_axes().contains("oi/pupil/center:center.y"));
  REQUIRE_THROWS_AS(t.set_monitor_axes(nlohmann::json::parse(R"({"oi/pupil/center:center.x": {"span": 0}})")), CommandError);
  REQUIRE_THROWS_AS(t.set_monitor_axes(nlohmann::json::parse(R"({"oi/pupil/center:center.x": {"zoom": 2}})")), CommandError);
  CHECK(t.monitor_axes()["oi/pupil/center:center.x"]["span"] == 60);  // unchanged
  remove_folder(folder);
}

TEST_CASE("a profile of a version this build does not read is refused") {
  CHECK(validate_profile(nlohmann::json::parse(R"({"openiris2_profile":6,"name":"x"})")).empty());
  const auto newer = validate_profile(nlohmann::json::parse(R"({"openiris2_profile":7,"name":"x"})"));
  REQUIRE(newer.size() == 1);
  CHECK(newer[0].find("this build reads version 6") != std::string::npos);
  CHECK(newer[0].find("make it again") == std::string::npos);  // a later build's: nothing to say of what it names
  // Version 5 named the gaze calibrations by the role of the fit in a pair that was never built, before each said its
  // method (D553, PLUGINS-SPEC 25.5): refused with the reason, and not read or converted.
  const auto before_calibrations = validate_profile(nlohmann::json::parse(R"({"openiris2_profile":5,"name":"x"})"));
  REQUIRE(before_calibrations.size() == 1);
  CHECK(before_calibrations[0].find("this build reads version 6") != std::string::npos);
  CHECK(before_calibrations[0].find("a gaze calibration is named by its method") != std::string::npos);
  CHECK(before_calibrations[0].find("oi.gaze.eye_model") != std::string::npos);
  CHECK(before_calibrations[0].find("a source is a component") == std::string::npos);  // its source was named as now
  // Version 4 named its source by a name of its own (`webcam`) and had the source's settings at `source.<that name>.`,
  // before a source was a component (D545, PLUGINS-SPEC 25.6): refused with the reason too.
  const auto before_sources = validate_profile(nlohmann::json::parse(R"({"openiris2_profile":4,"name":"x"})"));
  REQUIRE(before_sources.size() == 1);
  CHECK(before_sources[0].find("this build reads version 6") != std::string::npos);
  CHECK(before_sources[0].find("a gaze calibration is named by its method") != std::string::npos);
  CHECK(before_sources[0].find("a source is a component") != std::string::npos);
  CHECK(before_sources[0].find("<library>/<family>/<what>") == std::string::npos);  // its outputs were named as now
  // Version 3 named outputs before every ID had its family (D545; the eye's image, the models): refused with the reason, and
  // not read or converted (its steps' inputs would be dropped and connected by the rule, saying nothing).
  const auto before_outputs = validate_profile(nlohmann::json::parse(R"({"openiris2_profile":3,"name":"x"})"));
  REQUIRE(before_outputs.size() == 1);
  CHECK(before_outputs[0].find("this build reads version 6") != std::string::npos);
  CHECK(before_outputs[0].find("<library>/<family>/<what>") != std::string::npos);
  CHECK(before_outputs[0].find("<who>.<family>.<method>") == std::string::npos);  // its components were named as now
  // Version 2 also named components and their settings before an ID had three parts.
  const auto before_ids = validate_profile(nlohmann::json::parse(R"({"openiris2_profile":2,"name":"x"})"));
  REQUIRE(before_ids.size() == 1);
  CHECK(before_ids[0].find("this build reads version 6") != std::string::npos);
  CHECK(before_ids[0].find("<who>.<family>.<method>") != std::string::npos);
  // Version 1 also had its rig in the earlier frame (y left, z up): refused with the reason too (issue #94).
  const auto earlier = validate_profile(nlohmann::json::parse(R"({"openiris2_profile":1,"name":"x"})"));
  REQUIRE(earlier.size() == 1);
  CHECK(earlier[0].find("this build reads version 6") != std::string::npos);
  CHECK(earlier[0].find("y right, z down") != std::string::npos);
  CHECK(validate_profile(nlohmann::json::parse(R"({"openiris2_profile":"one","name":"x"})")).size() == 1);
  CHECK(validate_profile(nlohmann::json::parse(R"({"name":"x"})")).size() == 1);  // missing
}

TEST_CASE("a profile with an adjust list, or a malformed monitor section, is refused") {
  const auto problems = validate_profile(nlohmann::json::parse(R"({"openiris2_profile":6,"name":"x","adjust":{"add":["a"]}})"));
  REQUIRE(problems.size() == 1);
  REQUIRE(problems[0].find("\"adjust\" is gone") != std::string::npos);
  REQUIRE_FALSE(validate_profile(nlohmann::json::parse(R"({"openiris2_profile":6,"name":"x","monitor":{"panels":[1]}})")).empty());
  REQUIRE_FALSE(validate_profile(nlohmann::json::parse(
                                     R"({"openiris2_profile":6,"name":"x","monitor":{"axes":{"oi/pupil/center:center.y":{"span":-1}}}})"))
                    .empty());
  REQUIRE(validate_profile(nlohmann::json::parse(
                               R"({"openiris2_profile":6,"name":"x","monitor":{"axes":{"oi/pupil/center:center.y":{"center":0}}}})"))
              .empty());
}

TEST_CASE("a profile's source is checked for its shape, not its name (PLUGINS-SPEC 22.12)") {
  auto check = [](const char* source) {
    return validate_profile(nlohmann::json::parse(std::string(R"({"openiris2_profile":6,"name":"x","source":)") + source + "}"));
  };
  // A type the core doesn't know: a plugin's, perhaps one built outside OpenIris 2.
  REQUIRE(check(R"({"type":"lab_camera"})").empty());
  REQUIRE(check(R"({"type":"lab_camera","anything":[1,2]})").empty());
  // Not an object with a type.
  for (const char* bad : {R"("lab_camera")", R"({})", R"({"type":""})", R"({"type":3})", R"([{"type":"oi.cameras.synthetic"}])"}) {
    INFO(bad);
    REQUIRE(check(bad) == std::vector<std::string>{"\"source\" must be an object with a \"type\""});
  }
  // The core's own sources' fields.
  REQUIRE(check(R"({"type":"oi.cameras.video"})") == std::vector<std::string>{"video source needs \"files\""});
  REQUIRE(check(R"({"type":"oi.cameras.recording"})") == std::vector<std::string>{"recording source needs \"folder\""});
  REQUIRE(check(R"({"type":"oi.cameras.video","files":["a.avi"]})").empty());
}

TEST_CASE("a profile with steps whose components aren't here loads, keeps them, and doesn't start until they're gone") {
  const fs::path dir = temp_folder("missing-steps");
  {
    Tracker t;
    t.settings().set("profiles.folder", dir.string());
    // An eye step and a calibration no plugin gives (removed since, or a plugin not built here),
    // with settings, and a step reading from one of them.
    std::ofstream(dir / "gone.json") << R"({"openiris2_profile": 6, "name": "Gone",
      "pipeline": {"eye": ["oi.pupil_approx.blob", "oi.glints.blob", "oi.pupil.centroid",
                           {"step": "no.such.stage", "inputs": {"oi/pupil/center": "oi.pupil.centroid"}}]},
      "calibration": [{"step": "oi.gaze.eye_model", "inputs": {"oi/iris/size": "no.such.stage"}}, "no.such.calibration"],
      "settings": {"pipeline.pupil.threshold": 58, "pipeline.no.such.stage.size": 3,
                   "calibration.no.such.calibration.k": 2}})";
    // It loads (the PI, 2026-11-17: open it, to change it), its other settings applied, its
    // missing steps' kept, not reported as settings that didn't apply.
    REQUIRE(t.load_profile("Gone").empty());
    REQUIRE(t.current_profile() == "Gone");
    REQUIRE(setting(t, "pipeline.pupil.threshold.left") == 58.0);
    const auto missing = t.missing_steps();
    REQUIRE(missing.size() == 2);
    CHECK(missing[0].spec.id == "no.such.stage");
    CHECK(missing[0].group == StepGroup::Eye);
    CHECK(missing[0].why.find("isn't available") != std::string::npos);
    CHECK(missing[1].spec.id == "no.such.calibration");
    CHECK(t.unsaved_changes().empty());
    // Kept in their lists, with their connections, and the connection to one of them.
    const Json lists = t.step_lists();
    REQUIRE(lists["eye"].size() == 4);
    CHECK(lists["eye"][3]["step"] == "no.such.stage");
    CHECK(lists["eye"][3]["inputs"]["oi/pupil/center"] == "oi.pupil.centroid");
    CHECK(lists["calibration"][0]["inputs"]["oi/iris/size"] == "no.such.stage");
    CHECK(lists["calibration"][1]["step"] == "no.such.calibration");
    // Listed for the interface; tracking doesn't start, and says why.
    const Json listed = t.pipeline_list();
    REQUIRE(listed["missing"].size() == 2);
    CHECK(listed["missing"][0]["list"] == "eye");
    REQUIRE_FALSE(t.plugin_problems().empty());
    CHECK(t.plugin_problems()[0].rfind("no.such.stage isn't available", 0) == 0);
    try {
      t.commands().invoke("tracking.start");
      FAIL("started with a step whose plugin isn't here");
    } catch (const CommandError& e) {
      CHECK(std::string(e.what()).find("no.such.stage isn't available") != std::string::npos);
    }
    REQUIRE(t.state() != State::Tracking);
    // A new step whose plugin isn't here is still a mistake, refused.
    Json eye = lists["eye"];
    eye.push_back("another.missing");
    REQUIRE_THROWS_AS(t.set_steps({{"eye", eye}}), CommandError);
    REQUIRE(t.missing_steps().size() == 2);
    // Saved, nothing is lost: the steps, their settings, the connections.
    {
      t.save_profile("Gone, saved", "");
      std::ifstream in(dir / "Gone, saved.json");
      const Json saved = Json::parse(in);
      CHECK(saved["pipeline"]["eye"][3]["step"] == "no.such.stage");
      CHECK(saved["calibration"][1]["step"] == "no.such.calibration");
      CHECK(saved["settings"]["pipeline.no.such.stage.size"] == 3);
      CHECK(saved["settings"]["calibration.no.such.calibration.k"] == 2);
    }
    // Removed, it's gone with its settings; replaced, the other plugin runs in its place.
    auto saved_settings = [&] {
      t.save_profile("Gone, saved", "");
      std::ifstream in(dir / "Gone, saved.json");
      return Json::parse(in)["settings"];
    };
    t.remove_step("no.such.stage");
    REQUIRE(t.missing_steps().size() == 1);
    CHECK_FALSE(saved_settings().contains("pipeline.no.such.stage.size"));
    CHECK(saved_settings().contains("calibration.no.such.calibration.k"));
    const std::string id = t.replace_step("no.such.calibration", "oi.gaze.regression");
    CHECK(id == "oi.gaze.regression");
    REQUIRE(t.missing_steps().empty());
    CHECK_FALSE(saved_settings().contains("calibration.no.such.calibration.k"));
    INFO(Json(t.plugin_problems()).dump());
    REQUIRE(t.plugin_problems().empty());
    t.commands().invoke("tracking.start");
    REQUIRE(t.state() == State::Tracking);
    t.commands().invoke("tracking.stop");
  }
  remove_folder(dir);
}

TEST_CASE("a user's profile whose source no plugin gives is listed, and loading it says what's missing") {
  const fs::path folder = temp_folder("unknown-source");
  {
    std::ofstream out(folder / "Lab camera.json");
    out << R"({"openiris2_profile":6,"name":"Lab camera","source":{"type":"lab_camera"}})";
  }
  {
    Tracker t;
    t.settings().set("profiles.folder", folder.string());
    const auto list = t.profiles();
    const auto mine = std::find_if(list.begin(), list.end(), [](const auto& p) { return p.name == "Lab camera"; });
    // Listed, not left out quietly (PLUGINS-SPEC 17.7); no plugin here is known to give it, so
    // none is named as needed.
    REQUIRE(mine != list.end());
    REQUIRE_FALSE(mine->built_in);
    REQUIRE(mine->needs.empty());
    try {
      t.load_profile("Lab camera");
      FAIL("loaded a profile whose source no plugin gives");
    } catch (const CommandError& e) {
      INFO(e.what());
      REQUIRE(std::string(e.what()).rfind("unknown source type \"lab_camera\"", 0) == 0);
    }
    // Nothing changed: the profile in use is still the one before.
    REQUIRE(t.current_profile() != "Lab camera");
  }
  remove_folder(folder);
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
      t.commands().invoke("source.set", {{"type", "spinnaker.cameras"}});  // chooses the source; the cameras open only at Start
    } catch (const std::exception& e) {
      remove_folder(dir);
      SKIP(std::string("no FLIR source in this build: ") + e.what());
    }
    REQUIRE(t.settings().set("source.spinnaker.cameras.frame_rate", 500.0).empty());
    REQUIRE(t.settings().set("source.spinnaker.cameras.camera0.serial", std::string("23022685")).empty());
    REQUIRE(t.settings().set("source.spinnaker.cameras.camera1.serial", std::string("23022672")).empty());
    const std::string file = t.save_profile("FLIR rig", "two cameras");
    std::ifstream in(file);
    const auto j = nlohmann::json::parse(in);
    CHECK(validate_profile(j).empty());
    CHECK(j["source"]["type"] == "spinnaker.cameras");
    const auto list = t.profiles();
    REQUIRE(std::any_of(list.begin(), list.end(), [](const auto& p) { return p.name == "FLIR rig"; }));

    t.load_profile("Basic synthetic eyes, 1000 Hz");
    CHECK(t.stats().source == "oi.cameras.synthetic");
    t.load_profile("FLIR rig");
    CHECK(t.source_contract().at("id") == "spinnaker.cameras");
    const auto values = t.settings().to_json();
    CHECK(values["source.spinnaker.cameras.frame_rate"] == 500.0);
    CHECK(values["source.spinnaker.cameras.camera0.serial"] == "23022685");
    CHECK(values["source.spinnaker.cameras.camera1.serial"] == "23022672");
  }
  remove_folder(dir);
}

TEST_CASE("settings are named after their component, with no old names") {
  // A calibration's and an analysis component's settings are named after the plugin (PLUGINS-SPEC 18.7).
  const fs::path dir = temp_folder("renamed");
  {
    Tracker t;
    t.settings().set("profiles.folder", dir.string());
    for (const auto& d : t.settings().descriptors()) {
      for (const char* kind : {"calibration.", "analysis."}) {
        // Not a component's: which eyes a calibration looks at, how much longer the first target settles, and the luminance behind the targets (the run's own).
        if (d.path.rfind(kind, 0) != 0 || d.path == "calibration.target_eyes" || d.path == "calibration.first_settle" ||
            d.path.rfind("calibration.background", 0) == 0) {
          continue;
        }
        INFO(d.path);
        const bool named = d.path.rfind("calibration.gaze.", 0) == 0 || d.path.rfind("calibration.head.reference_fit.", 0) == 0 ||
                           d.path.rfind("analysis.events.saccades.velocity.", 0) == 0 || d.path.rfind("analysis.events.blinks.status.", 0) == 0;
        REQUIRE(named);
      }
    }
    // A name from before isn't another name for the setting (no backward compatibility while
    // OpenIris 2 is being built).
    REQUIRE(t.settings().index_of("analysis.saccades.threshold") < 0);
    REQUIRE_FALSE(t.settings().set("analysis.saccades.threshold", 250.0).empty());
    const double before = setting(t, "analysis.events.saccades.velocity.threshold");
    std::ofstream(dir / "before.json") << R"({"openiris2_profile": 6, "name": "Before",
      "settings": {"analysis.saccades.threshold": 222}})";
    // A profile that uses one says so, and the setting keeps its value.
    const auto problems = t.load_profile("Before");
    REQUIRE(problems.size() == 1);
    CHECK(problems[0].find("analysis.saccades.threshold") != std::string::npos);
    REQUIRE(setting(t, "analysis.events.saccades.velocity.threshold") == before);
  }
  remove_folder(dir);
}

TEST_CASE("a video-only profile is refused by tracking.start with the reason, stays so in its copies, and plays files (D617)") {
  const fs::path folder = temp_folder("video_only");
  Tracker t;
  t.settings().set("profiles.folder", folder.string());
  auto status = [&] { return t.commands().invoke("profile.status", Json::object()); };
  auto listed_video_only = [&](const std::string& name) {
    for (const auto& p : t.commands().invoke("profile.list", Json::object())) {
      if (p["name"] == name) return p.value("video_only", false);
    }
    return false;
  };

  // An ordinary profile: nothing refuses Start, and nothing says video-only.
  t.load_profile("Basic synthetic eyes, 1000 Hz");
  CHECK_FALSE(status().at("video_only").get<bool>());
  CHECK(status().at("start_refused").get<std::string>().empty());

  // The same profile declared video-only (any profile can say it; it is not tied to a plugin), imported as a user's profile.
  Json declared = t.commands().invoke("profile.export", {}).at("profile");
  declared["video_only"] = true;
  REQUIRE(validate_profile(declared).empty());
  t.commands().invoke("profile.import", {{"profile", declared}, {"name", "Files only"}});
  CHECK(listed_video_only("Files only"));
  CHECK_FALSE(listed_video_only("Basic synthetic eyes, 1000 Hz"));

  REQUIRE(t.load_profile("Files only").empty());
  CHECK(status().at("video_only").get<bool>());
  CHECK(status().at("start_refused").get<std::string>() == std::string(kVideoOnlyReason));
  CHECK(t.state() == State::Idle);
  try {
    t.commands().invoke("tracking.start", {{"pacing", "real_time"}});
    FAIL("tracking.start should be refused");
  } catch (const std::exception& e) {
    CHECK(std::string(e.what()) == std::string(kVideoOnlyReason));
  }
  CHECK(t.state() == State::Idle);  // nothing was opened

  // A copy keeps it; the saved file says it.
  t.save_profile("Files only copy", "");
  CHECK(listed_video_only("Files only copy"));
  t.load_profile("Basic synthetic eyes, 1000 Hz");
  CHECK_FALSE(status().at("video_only").get<bool>());  // loading another profile leaves it
  CHECK(status().at("start_refused").get<std::string>().empty());
  t.load_profile("Files only copy");
  CHECK(status().at("video_only").get<bool>());
  CHECK(status().at("unsaved").empty());
  remove_folder(folder);
}

TEST_CASE("a profile is exported as its content and imported on another computer (D581)") {
  const fs::path from = temp_folder("export_from"), to = temp_folder("export_to");
  nlohmann::json exported;
  {
    Tracker t;
    t.settings().set("profiles.folder", from.string());
    t.settings().set("pipeline.pupil.threshold", 52.0);
    t.save_profile("Travels", "a rig to move");
    t.settings().set("pipeline.pupil.threshold", 47.0);  // an unsaved change goes with the export
    exported = t.commands().invoke("profile.export", {}).at("profile");
    REQUIRE(validate_profile(exported).empty());
    REQUIRE(exported["name"] == "Travels");
    REQUIRE(exported["description"] == "a rig to move");
    REQUIRE(exported["settings"].dump().find("47") != std::string::npos);
    REQUIRE_FALSE(exported["settings"].contains("profiles.folder"));
  }
  {
    Tracker t;
    t.settings().set("profiles.folder", to.string());
    const auto reply = t.commands().invoke("profile.import", {{"profile", exported}});
    REQUIRE(reply["name"] == "Travels");
    REQUIRE(fs::exists(reply["file"].get<std::string>()));
    REQUIRE(t.load_profile("Travels").empty());
    REQUIRE(setting(t, "pipeline.pupil.threshold.left") == 47.0);
    // Exporting what was imported gives the same profile.
    REQUIRE(t.commands().invoke("profile.export", {}).at("profile") == exported);

    // A name that exists: refused, unless it replaces, or is kept under another name.
    REQUIRE_THROWS_AS(t.commands().invoke("profile.import", {{"profile", exported}}), CommandError);
    auto changed = exported;
    changed["description"] = "newer";
    REQUIRE(t.commands().invoke("profile.import", {{"profile", changed}, {"replace", true}})["name"] == "Travels");
    REQUIRE(t.commands().invoke("profile.import", {{"profile", exported}, {"name", "Travels 2"}})["name"] == "Travels 2");
    int yours = 0;
    for (const auto& p : t.profiles()) {
      if (!p.built_in && p.name == "Travels") REQUIRE(p.description == "newer");
      yours += !p.built_in;
    }
    REQUIRE(yours == 2);

    // A built-in name, a version this build doesn't read, and a file that is no profile: refused, nothing written.
    auto builtin = exported;
    builtin["name"] = built_in_profiles()[0]["name"];
    REQUIRE_THROWS_AS(t.commands().invoke("profile.import", {{"profile", builtin}, {"replace", true}}), CommandError);
    auto old = exported;
    old["openiris2_profile"] = 5;
    REQUIRE_THROWS_AS(t.commands().invoke("profile.import", {{"profile", old}, {"name", "Old"}}), CommandError);
    REQUIRE_THROWS_AS(t.commands().invoke("profile.import", {{"profile", nlohmann::json::array()}}), CommandError);
    REQUIRE_FALSE(fs::exists(to / "Old.json"));
  }
  remove_folder(from);
  remove_folder(to);
}

TEST_CASE("a built-in profile exports as a copy that loads; one naming a missing calibration file says so (D581)") {
  const fs::path folder = temp_folder("export_builtin");
  Tracker t;
  t.settings().set("profiles.folder", folder.string());
  const std::string name = built_in_profiles()[0]["name"];
  t.load_profile(name);
  auto exported = t.commands().invoke("profile.export", {}).at("profile");
  REQUIRE(exported["name"] == name);
  // Kept under another name, as the app does when the name is the built-in one.
  t.commands().invoke("profile.import", {{"profile", exported}, {"name", name + " 2"}});
  REQUIRE(t.load_profile(name + " 2").empty());
  exported["calibration_files"] = {"gone.json"};
  t.commands().invoke("profile.import", {{"profile", exported}, {"name", "Needs a file"}});
  const auto problems = t.load_profile("Needs a file");
  REQUIRE(problems.size() == 1);
  REQUIRE(problems[0].find("gone.json") != std::string::npos);
  remove_folder(folder);
}

TEST_CASE("a profile's description is written live, unsaved until saved, kept by Save and by Rename, and a built-in one's goes to its copy (D580)") {
  const fs::path folder = temp_folder("describe");
  Tracker t;
  t.settings().set("profiles.folder", folder.string());
  auto status = [&] { return t.commands().invoke("profile.status", Json::object()); };
  auto listed = [&](const std::string& name) {
    for (const auto& p : t.profiles()) {
      if (p.name == name) return p.description;
    }
    return std::string("(not listed)");
  };

  t.load_profile("Basic synthetic eyes, 1000 Hz");
  const std::string built_in_text = status().at("description").get<std::string>();
  REQUIRE_FALSE(built_in_text.empty());  // a built-in profile's own
  REQUIRE(status().at("unsaved").empty());

  t.commands().invoke("profile.describe", {{"description", "Two eyes,\nfor the bench."}});
  CHECK(status().at("description") == "Two eyes,\nfor the bench.");
  REQUIRE(status().at("unsaved").size() == 1);
  CHECK(status().at("unsaved")[0] == "description");

  // Save as: the copy has the description written, not the built-in's.
  t.save_profile("Mine", "");
  CHECK(listed("Mine") == "Two eyes,\nfor the bench.");
  CHECK(status().at("unsaved").empty());

  // Save again with nothing said: the description stays (it was erased before).
  t.save_profile("Mine", "");
  CHECK(listed("Mine") == "Two eyes,\nfor the bench.");

  // Loaded back, and an edit to it is a change; Save writes it.
  t.load_profile("Basic synthetic eyes, 1000 Hz");
  t.load_profile("Mine");
  CHECK(status().at("description") == "Two eyes,\nfor the bench.");
  t.commands().invoke("profile.describe", {{"description", ""}});
  CHECK(status().at("unsaved").size() == 1);
  t.save_profile("Mine", "");
  CHECK(listed("Mine").empty());

  // Given with the save, it is set.
  t.save_profile("Mine", "Given with the save");
  CHECK(listed("Mine") == "Given with the save");

  // Renamed: the description goes with the file.
  t.rename_profile("Mine", "Yours");
  CHECK(listed("Yours") == "Given with the save");
  t.load_profile("Yours");
  CHECK(status().at("description") == "Given with the save");

  // Exported with the description as written now, saved or not.
  t.commands().invoke("profile.describe", {{"description", "Not saved yet"}});
  CHECK(t.commands().invoke("profile.export", Json::object()).at("profile").at("description") == "Not saved yet");
  CHECK(listed("Yours") == "Given with the save");

  // The built-in profile is as it was.
  CHECK(listed("Basic synthetic eyes, 1000 Hz") == built_in_text);
  remove_folder(folder);
}

TEST_CASE("profile.read gives another profile's content without loading it; the one in use as it is now (D587)") {
  const fs::path folder = temp_folder("read_profile");
  Tracker t;
  t.settings().set("profiles.folder", folder.string());
  const std::string first = built_in_profiles()[0]["name"], second = built_in_profiles()[1]["name"];
  t.load_profile(first);
  t.commands().invoke("profile.describe", {{"description", "Not saved yet"}});
  // The one in use: unsaved changes included.
  CHECK(t.commands().invoke("profile.read", {{"name", first}}).at("profile").at("description") == "Not saved yet");
  // Another: its own content, and nothing is loaded by reading it.
  const auto other = t.commands().invoke("profile.read", {{"name", second}}).at("profile");
  CHECK(other.at("name") == second);
  CHECK(validate_profile(other).empty());
  CHECK(t.current_profile() == first);
  // Yours: its file's.
  t.commands().invoke("profile.save", {{"name", "Mine"}});
  t.load_profile(first);
  CHECK(t.commands().invoke("profile.read", {{"name", "Mine"}}).at("profile").at("name") == "Mine");
  CHECK_THROWS_AS(t.commands().invoke("profile.read", {{"name", "No such profile"}}), CommandError);
  remove_folder(folder);
}

TEST_CASE("a saved profile holds the cameras and lights the rig has, and no others' slots") {
  Tracker t;
  REQUIRE(t.load_profile("Realistic synthetic eyes, one camera per eye").empty());  // two cameras, two lights
  const Json settings = t.export_profile()["settings"];
  CHECK(settings.contains("rig.camera0.x"));
  CHECK(settings.contains("rig.camera1.x"));
  CHECK(settings.contains("rig.light1.x"));
  CHECK(settings.contains("rig.light2.x"));
  for (const auto& [key, value] : settings.items()) {
    INFO(key);
    CHECK(key.rfind("rig.camera2.", 0) != 0);
    CHECK(key.rfind("rig.light3.", 0) != 0);
  }
  // Every other value is kept, defaults too: a default can change, and the profile keeps what it was.
  CHECK(settings.contains("analysis.events.blinks.status.max_duration"));
}
