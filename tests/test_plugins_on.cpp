// Turning plugins on and off (PLUGINS-SPEC 21): an off plugin isn't loaded when the program starts,
// and none of its pieces is in any list; turning one off while running takes them out at once,
// turning it on puts them back or loads it; the profile's plugins can't be turned off; a profile
// that uses an off plugin is listed and marked, built-in or the user's (D584), and the profiles an
// off plugin brings aren't listed.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <functional>
#include <thread>
#include <filesystem>
#include <fstream>
#include <random>
#include <sstream>

#include <nlohmann/json.hpp>

#include "openiris/analysis.hpp"
#include "openiris/app_folders.hpp"
#include "openiris/calibration.hpp"
#include "openiris/commands.hpp"
#include "openiris/outputs.hpp"
#include "openiris/pipeline.hpp"
#include "openiris/playback.hpp"
#include "openiris/plugin.hpp"
#include "openiris/component_catalog.hpp"
#include "openiris/plugin_loader.hpp"
#include "openiris/profiles.hpp"
#include "openiris/simulated_subject.hpp"
#include "openiris/source.hpp"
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

const PluginModule* module_named(const std::vector<PluginModule>& list, const std::string& name) {
  for (const auto& m : list) {
    if (m.name == name) return &m;
  }
  return nullptr;
}

bool described(const std::string& id) {
  const Json all = describe_components();
  return std::any_of(all.begin(), all.end(), [&](const Json& p) { return p.value("id", "") == id; });
}

bool listed(const std::vector<ProfileInfo>& list, const std::string& name) {
  return std::any_of(list.begin(), list.end(), [&](const ProfileInfo& p) { return p.name == name; });
}

void set_env(const char* name, const std::string& value) {
#if defined(_WIN32)
  _putenv_s(name, value.c_str());
#else
  if (value.empty()) {
    unsetenv(name);
  } else {
    setenv(name, value.c_str(), 1);
  }
#endif
}

std::string env(const char* name) {
  const char* v = std::getenv(name);
  return v != nullptr ? v : "";
}

bool wait_for(const std::function<bool()>& done, double seconds) {
  const char* scale = std::getenv("OI_TEST_TIME_SCALE");
  const auto end = std::chrono::steady_clock::now() +
                   std::chrono::duration<double>(seconds * (scale ? std::max(1.0, std::atof(scale)) : 1.0));
  while (std::chrono::steady_clock::now() < end) {
    if (done()) return true;
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  return done();
}

/// Every shipped plugin off for the scope, then on again (the next test in this program needs them).
struct AllShippedOff {
  std::vector<std::string> names;
  AllShippedOff() {
    load_plugins();
    int count = 0;
    const ShippedPlugin* shipped = shipped_plugins(count);
    for (int i = 0; i < count; ++i) {
      names.emplace_back(shipped[i].name);
      set_plugin_on(shipped[i].name, false);
    }
  }
  ~AllShippedOff() {
    for (const auto& n : names) set_plugin_on(n, true);
  }
};

}  // namespace

TEST_CASE("plugins: every shipped plugin gives what it says it gives") {
  // What the core knows of a plugin without opening it (oi_add_plugin's GIVES) is what it registers.
  load_plugins();
  int count = 0;
  const ShippedPlugin* shipped = shipped_plugins(count);
  for (int i = 0; i < count; ++i) {
    const std::string name = shipped[i].name;
    INFO(name);
    const Json modules = plugin_modules_json();
    const auto m = std::find_if(modules.begin(), modules.end(), [&](const Json& j) { return j.value("name", "") == name; });
    if (m == modules.end() || (m->value("status", "") != "loaded" && m->value("status", "") != "built in")) continue;
    std::vector<std::string> gives = m->at("components").get<std::vector<std::string>>();
    std::vector<std::string> said;
    std::istringstream in(shipped[i].gives);
    for (std::string id; in >> id;) said.push_back(id);
    std::sort(gives.begin(), gives.end());
    std::sort(said.begin(), said.end());
    REQUIRE(gives == said);
    REQUIRE(m->value("shipped", false));
    REQUIRE(m->value("title", "") == shipped[i].title);
  }
}

TEST_CASE("plugins: turned off, a plugin's components leave every list at once; turned on, they're back") {
  load_plugins();
  REQUIRE(plugins_all_on());  // the tests never read this computer's choices
  // Saccades and blinks (events): two analysis components, which no profile names (they're the
  // default analysis), and Varjo headsets: a source. Nothing else needs either here.
  REQUIRE(AnalysisRegistry::instance().find("events.saccades.velocity").has_value());
  REQUIRE(described("events.saccades.velocity"));
  REQUIRE(SourceRegistry::instance().find("varjo.cameras").has_value());

  const PluginModule off = set_plugin_on("events", false);
  set_plugin_on("varjo", false);
  REQUIRE_FALSE(off.on);
  REQUIRE_FALSE(AnalysisRegistry::instance().find("events.saccades.velocity").has_value());
  REQUIRE_FALSE(AnalysisRegistry::instance().find("events.blinks.status").has_value());
  REQUIRE_FALSE(SourceRegistry::instance().find("varjo.cameras").has_value());
  REQUIRE_FALSE(described("events.saccades.velocity"));
  REQUIRE(default_analysis().empty());
  REQUIRE_FALSE(plugin_on("events"));
  REQUIRE_FALSE(plugin_on("varjo"));
  // Still known: which plugin gives them, and what it gives, for the Plugins tab and messages.
  REQUIRE(plugin_giving("events.saccades.velocity") == "events");
  REQUIRE(plugin_giving("varjo.cameras") == "varjo");
  REQUIRE(plugins_not_loaded_note("varjo.cameras").find("Varjo headsets, which is off") != std::string::npos);
  const Json modules = plugin_modules_json();
  const auto m = std::find_if(modules.begin(), modules.end(), [](const Json& j) { return j["name"] == "events"; });
  REQUIRE(m != modules.end());
  REQUIRE_FALSE((*m)["on"].get<bool>());
  REQUIRE((*m)["components"].size() == 2);

  set_plugin_on("events", true);
  set_plugin_on("varjo", true);
  REQUIRE(AnalysisRegistry::instance().find("events.saccades.velocity").has_value());
  REQUIRE(SourceRegistry::instance().find("varjo.cameras").has_value());
  REQUIRE(described("events.saccades.velocity"));
  REQUIRE(plugin_on("events"));

  REQUIRE_THROWS_AS(set_plugin_on("core", false), std::invalid_argument);
  REQUIRE_THROWS_AS(set_plugin_on("no_such_plugin", true), std::invalid_argument);
}

TEST_CASE("plugins: the profile's plugins can't be turned off; an off plugin's source can't be chosen") {
  Tracker t;
  REQUIRE(t.load_profile("Varjo headset (simulated)").empty());
  try {
    t.commands().invoke("plugins.set", {{"name", "varjo"}, {"on", false}});
    FAIL("turned off a plugin the profile uses");
  } catch (const CommandError& e) {
    REQUIRE(std::string(e.what()).find("the profile uses it (the source (varjo.cameras))") != std::string::npos);
  }
  REQUIRE(plugin_on("varjo"));
  const Json modules = t.commands().invoke("plugins.list");
  for (const auto& m : modules) {
    if (m["name"] == "varjo") REQUIRE(m["in_use"] == Json::array({"the source (varjo.cameras)"}));
  }

  REQUIRE(t.load_profile("Basic synthetic eyes, 1000 Hz").empty());
  const Json off = t.commands().invoke("plugins.set", {{"name", "varjo"}, {"on", false}});
  REQUIRE_FALSE(off["on"].get<bool>());
  try {
    t.commands().invoke("source.set", {{"type", "varjo.cameras"}});
    FAIL("chose the source of a plugin that's off");
  } catch (const CommandError& e) {
    INFO(e.what());
    REQUIRE(std::string(e.what()).find("Varjo headsets") != std::string::npos);
  }
  // Not while tracking.
  t.start();
  REQUIRE_THROWS_AS(t.commands().invoke("plugins.set", {{"name", "varjo"}, {"on", true}}), CommandError);
  t.stop();
  t.commands().invoke("plugins.set", {{"name", "varjo"}, {"on", true}});
  REQUIRE(t.load_profile("Varjo headset (simulated)").empty());
}

TEST_CASE("plugins: a profile that uses an off plugin is listed and marked, built-in or the user's; an off plugin's own aren't listed") {
  const fs::path dir = temp_folder("plugins-profiles");
  {
    Tracker t;
    t.settings().set("profiles.folder", dir.string());
    REQUIRE(listed(t.profiles(), "Varjo headset (simulated)"));
    // A user's profile that uses a Varjo headset.
    REQUIRE(t.load_profile("Varjo headset (simulated)").empty());
    t.save_profile("My Varjo rig", "");
    t.load_profile("Basic synthetic eyes, 1000 Hz");

    set_plugin_on("varjo", false);
    const auto list = t.profiles();
    for (const auto& p : list) {
      INFO(p.name);
      if (p.built_in) REQUIRE(p.needs.empty());  // no shipped profile of another plugin uses Varjo's pieces
      REQUIRE(p.name.rfind("Varjo headset", 0) != 0);
    }
    const auto mine = std::find_if(list.begin(), list.end(), [](const auto& p) { return p.name == "My Varjo rig"; });
    REQUIRE(mine != list.end());
    REQUIRE(mine->needs == std::vector<std::string>{"varjo"});
    const Json listed_json = t.commands().invoke("profile.list");
    for (const auto& p : listed_json) {
      if (p["name"] == "My Varjo rig") REQUIRE(p["needs"] == Json::array({{{"name", "varjo"}, {"title", "Varjo headsets"}}}));
    }
    // Loading it says what to turn on.
    try {
      t.load_profile("My Varjo rig");
      FAIL("loaded a profile whose plugin is off");
    } catch (const CommandError& e) {
      REQUIRE(std::string(e.what()).find("Varjo headsets, which is off") != std::string::npos);
    }
    set_plugin_on("varjo", true);
    t.load_profile("My Varjo rig");
    REQUIRE(listed(t.profiles(), "Varjo headset (simulated)"));

    // A built-in profile of a plugin that's on, with a step of one that's off, is listed and says what it needs (D584): a
    // core profile with a saccades step added, stamped "core" until the end of the test.
    const std::string mine_built_in = "Test: a built-in profile with a saccades step";
    Json base;
    for (const auto& b : built_in_profiles()) {
      if (b["name"] == "Basic synthetic eyes, 1000 Hz") base = b;
    }
    REQUIRE(base.is_object());
    base["name"] = mine_built_in;
    base["analysis"] = Json::array({"events.saccades.velocity"});
    ProfileRegistry::instance().add({mine_built_in, base});
    struct Cleanup {
      ~Cleanup() {
        ProfileRegistry::instance().take_out("core");
        set_plugin_on("events", true);
      }
    } cleanup;
    REQUIRE(plugins_used(base) == std::vector<std::string>{"events"});
    set_plugin_on("events", false);
    const auto off = t.profiles();
    const auto built_in = std::find_if(off.begin(), off.end(), [&](const auto& p) { return p.name == mine_built_in; });
    REQUIRE(built_in != off.end());
    REQUIRE(built_in->built_in);
    REQUIRE(built_in->needs == std::vector<std::string>{"events"});
    for (const auto& p : t.commands().invoke("profile.list")) {
      if (p["name"] == mine_built_in) {
        REQUIRE(p["built_in"] == true);
        REQUIRE(p["needs"].size() == 1);
        REQUIRE(p["needs"][0]["name"] == "events");
      }
    }
    // The webcam's SaccadeJS profile has no saccades step: listed with nothing needed, whether events is on or not.
    for (const auto& p : off) {
      if (p.name == "Webcam (SaccadeJS)") REQUIRE(p.needs.empty());
    }
    // Its analysis list is empty, not missing: a profile with no list gets the default analyses, and blinks need a pupil.
    for (const auto& b : built_in_profiles()) {
      if (b["name"] == "Webcam (SaccadeJS)") REQUIRE((b.contains("analysis") && b["analysis"].empty()));
    }
    // A step of an off plugin doesn't stop the load: the step stays in its place, not run (21.4); the app asks first.
    t.load_profile(mine_built_in);
    REQUIRE(t.missing_steps().size() == 1);
    set_plugin_on("events", true);
    const auto on = t.profiles();
    const auto back = std::find_if(on.begin(), on.end(), [&](const auto& p) { return p.name == mine_built_in; });
    REQUIRE(back != on.end());
    REQUIRE(back->needs.empty());
  }
  std::error_code ec;
  fs::remove_all(dir, ec);
}

TEST_CASE("plugins: with every shipped plugin off, the core alone tracks and calibrates synthetic eyes") {
  const AllShippedOff off;
  // Nothing of a shipped plugin is left (a test's own module, added, may be), and no analysis of
  // theirs runs by default.
  auto none_shipped = [&](const auto& registry) {
    for (const auto& x : registry.all()) {
      INFO(key_of(x));
      const std::string from = registry.plugin_of(key_of(x));
      REQUIRE(std::find(off.names.begin(), off.names.end(), from) == off.names.end());
    }
  };
  none_shipped(StageRegistry::instance());
  none_shipped(FrameSetStageRegistry::instance());
  none_shipped(CalibrationRegistry::instance());
  none_shipped(AnalysisRegistry::instance());
  none_shipped(SourceRegistry::instance());
  REQUIRE(StageRegistry::instance().find("oi.pupil.centroid").has_value());
  for (const auto& a : default_analysis()) REQUIRE(AnalysisRegistry::instance().plugin_of(a) != "events");

  Tracker t;
  REQUIRE(t.analysis_config() == default_analysis());
  // The profiles listed are the core's own, the rendered eyes among them: no webcams, no DPI rigs (the dpi plugin's), and none of the experimental plugin's.
  std::vector<std::string> names;
  for (const auto& p : t.profiles()) names.push_back(p.name);
  INFO(Json(names).dump());
  REQUIRE(std::find(names.begin(), names.end(), "Basic synthetic eyes, 1000 Hz") != names.end());
  REQUIRE(std::find(names.begin(), names.end(), "Webcam (MediaPipe)") == names.end());
  REQUIRE(std::find(names.begin(), names.end(), "Realistic synthetic eyes, one camera per eye") != names.end());
  REQUIRE(std::find(names.begin(), names.end(), "Realistic synthetic eyes, five cameras") == names.end());
  REQUIRE(std::find(names.begin(), names.end(), "Synthetic DPI rig (basic)") == names.end());

  t.load_profile("Basic synthetic eyes, 1000 Hz");
  REQUIRE(t.plugin_problems().empty());
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 100; }, 5.0));
  t.commands().invoke("calibration.start", {{"component", "oi.gaze.eye_model"}, {"procedure", "one_point"}});
  REQUIRE(wait_for([&] { return t.calibration_status()["active"] == false; }, 10.0));
  INFO(t.calibration_status().dump());
  REQUIRE(t.calibration_status()["result"]["ok"] == true);
  t.source()->subject()->look_at({5.0, -3.0}, kFarAway);
  std::this_thread::sleep_for(std::chrono::milliseconds(300));
  const auto sample = t.latest_sample();
  REQUIRE(sample);
  const auto gaze = sample->read<out::EyeAngles>(Eye::Left);
  REQUIRE(gaze.good());
  CHECK(std::abs(gaze->h - 5.0) < 1.5);
  CHECK(std::abs(gaze->v + 3.0) < 1.5);
  t.commands().invoke("tracking.stop");
}

TEST_CASE("plugins: a recording made with a plugin that's now off still plays back") {
  const fs::path data = temp_folder("plugins-recording");
  std::string folder;
  {
    Tracker t;
    t.settings().set("source.cameras.synthetic.frame_rate", 250.0);
    t.settings().set("recording.folder", data.string());
    // Saccades and blinks, the default analysis: the events plugin's.
    REQUIRE(t.analysis_config().dump().find("events.saccades.velocity") != std::string::npos);
    t.commands().invoke("tracking.start");
    folder = t.commands().invoke("recording.start", {{"name", "events"}}).at("folder").get<std::string>();
    REQUIRE(wait_for([&] { return t.stats().recorder.framesets_written > 60; }, 5.0));
    t.commands().invoke("tracking.stop");
  }
  set_plugin_on("events", false);
  {
    Tracker t;
    t.commands().invoke("playback.open", {{"path", folder}});
    REQUIRE(t.playback()["kind"] == "oi.cameras.recording");
    // Its own analysis needs the events plugin: listed, marked as needing it. Loaded, its steps are
    // kept but not run, and it doesn't start until they're removed or replaced (PLUGINS-SPEC 21.4).
    const auto list = t.profiles();
    const auto as_recorded =
        std::find_if(list.begin(), list.end(), [](const auto& p) { return p.name == kAsRecordedProfile; });
    REQUIRE(as_recorded != list.end());
    REQUIRE(as_recorded->needs == std::vector<std::string>{"events"});
    t.load_profile(kAsRecordedProfile);
    const auto missing = t.missing_steps();
    REQUIRE_FALSE(missing.empty());
    for (const auto& m : missing) {
      CHECK(m.group == StepGroup::Analysis);
      CHECK(m.why.find("which is off") != std::string::npos);
    }
    REQUIRE_THROWS_AS(t.commands().invoke("tracking.start"), CommandError);
    // Without them, it plays.
    for (const auto& m : missing) t.remove_step(m.spec.id);
    REQUIRE(t.missing_steps().empty());
    t.commands().invoke("tracking.start");
    REQUIRE(wait_for([&] { return t.stats().live_processed > 20; }, 5.0));
    t.commands().invoke("tracking.stop");
    t.close_playback();
  }
  set_plugin_on("events", true);
  std::error_code ec;
  fs::remove_all(data, ec);
}

// Run by the next test in a program of its own, started with a plugins.json: smoothing on (it's off at
// first), and nothing said of Varjo headsets (off at first).
TEST_CASE("plugins: started with a plugins file", "[.started_with_plugins_file]") {
  if (plugins_all_on()) SKIP("run by the next test, in a program of its own");
  load_plugins();
  const auto modules = plugin_modules();
  const PluginModule* varjo = module_named(modules, "varjo");
  REQUIRE(varjo != nullptr);
  REQUIRE_FALSE(varjo->on);
  // Off: its module wasn't opened, so it registered nothing (built in, it's registered but taken out).
  REQUIRE(varjo->status == (plugins_built_in() ? "built in" : "not loaded"));
  REQUIRE_FALSE(SourceRegistry::instance().find("varjo.cameras").has_value());
  REQUIRE(plugin_giving("varjo.cameras") == "varjo");  // what it says it gives
  const PluginModule* smoothing = module_named(modules, "smoothing");
  REQUIRE(smoothing != nullptr);
  REQUIRE(smoothing->on);
  REQUIRE(StageRegistry::instance().find("smoothing.gaze.smooth").has_value());
  // The core alone still tracks synthetic eyes.
  REQUIRE(StageRegistry::instance().find("oi.pupil.centroid").has_value());

  // Turned on now: loaded at once, and the choice saved.
  const PluginModule on = set_plugin_on("varjo", true);
  REQUIRE(on.on);
  REQUIRE((on.status == "loaded" || on.status == "built in"));
  REQUIRE(SourceRegistry::instance().find("varjo.cameras").has_value());
  // Smoothing back to as it is at first (off): its choice leaves the file.
  set_plugin_on("smoothing", false);
  REQUIRE_FALSE(StageRegistry::instance().find("smoothing.gaze.smooth").has_value());
}

#if defined(OPENIRIS_TESTS_EXE)
TEST_CASE("plugins: an off plugin isn't loaded when the program starts, and choices are saved") {
  // A program of its own, whose preferences folder is a temporary one holding plugins.json.
  const fs::path prefs = temp_folder("plugins-preferences");
  const std::string old_prefs = env("OPENIRIS_PREFERENCES");
  const std::string old_all_on = env("OPENIRIS_PLUGINS_ALL_ON");
  set_env("OPENIRIS_PREFERENCES", prefs.string());
  const fs::path file = plugins_file();
  REQUIRE(file == prefs / "plugins.json");
  std::ofstream(file) << R"({"smoothing": true})";

  set_env("OPENIRIS_PLUGINS_ALL_ON", "");
  set_env("OPENIRIS_TEST_PLUGINS_FROM_FILE", "1");
  std::string cmd = std::string("\"") + OPENIRIS_TESTS_EXE + "\" \"[started_with_plugins_file]\"";
#if defined(_WIN32)
  cmd = "\"" + cmd + "\"";  // cmd.exe strips the outer quotes of a line that starts with one
#endif
  const int rc = std::system(cmd.c_str());
  set_env("OPENIRIS_TEST_PLUGINS_FROM_FILE", "");
  set_env("OPENIRIS_PLUGINS_ALL_ON", old_all_on);
  set_env("OPENIRIS_PREFERENCES", old_prefs);
  REQUIRE(rc == 0);

  // What it chose: Varjo headsets on (off at first); smoothing back to off, as at first, so not in the
  // file.
  std::ifstream in(file);
  REQUIRE(Json::parse(in) == Json{{"varjo", true}});
  std::error_code ec;
  fs::remove_all(prefs, ec);
}
#endif
