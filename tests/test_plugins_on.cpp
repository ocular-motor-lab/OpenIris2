// Turning plugins on and off (PLUGINS-SPEC 21): an off plugin isn't loaded when the program starts,
// and none of its pieces is in any list; turning one off while running takes them out at once,
// turning it on puts them back or loads it; the profile's plugins can't be turned off; built-in
// profiles that need an off plugin aren't listed, the user's are marked.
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
#include "openiris/plugin_catalog.hpp"
#include "openiris/plugin_loader.hpp"
#include "openiris/profiles.hpp"
#include "openiris/source.hpp"
#include "openiris/tracker.hpp"

using namespace oi;
namespace fs = std::filesystem;
using Json = nlohmann::json;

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
  const Json all = describe_plugins();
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
    std::vector<std::string> gives = m->at("provides").get<std::vector<std::string>>();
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

TEST_CASE("plugins: turned off, a plugin's pieces leave every list at once; turned on, they're back") {
  load_plugins();
  REQUIRE(plugins_all_on());  // the tests never read this computer's choices
  // DPI: eye stages and a calibration, nothing else needs it here.
  REQUIRE(StageRegistry::instance().find("glints.p1").has_value());
  REQUIRE(described("glints.p1"));

  const PluginModule off = set_plugin_on("dpi", false);
  REQUIRE_FALSE(off.on);
  REQUIRE_FALSE(StageRegistry::instance().find("glints.p1").has_value());
  REQUIRE_FALSE(StageRegistry::instance().find("dpi.p4").has_value());
  REQUIRE_FALSE(CalibrationRegistry::instance().find("gaze.dpi").has_value());
  REQUIRE_FALSE(described("glints.p1"));
  REQUIRE_FALSE(described("gaze.dpi"));
  REQUIRE_FALSE(plugin_on("dpi"));
  // Still known: which plugin gives them, and what it gives, for the Plugins tab and messages.
  REQUIRE(plugin_giving("glints.p1") == "dpi");
  REQUIRE(plugins_not_loaded_note("glints.p1").find("DPI, which is off") != std::string::npos);
  const Json modules = plugin_modules_json();
  const auto m = std::find_if(modules.begin(), modules.end(), [](const Json& j) { return j["name"] == "dpi"; });
  REQUIRE(m != modules.end());
  REQUIRE_FALSE((*m)["on"].get<bool>());
  REQUIRE((*m)["provides"].size() == 4);

  set_plugin_on("dpi", true);
  REQUIRE(StageRegistry::instance().find("glints.p1").has_value());
  REQUIRE(CalibrationRegistry::instance().find("gaze.dpi").has_value());
  REQUIRE(described("gaze.dpi"));
  REQUIRE(plugin_on("dpi"));

  REQUIRE_THROWS_AS(set_plugin_on("core", false), std::invalid_argument);
  REQUIRE_THROWS_AS(set_plugin_on("no_such_plugin", true), std::invalid_argument);
}

TEST_CASE("plugins: the profile's plugins can't be turned off; an off plugin's step can't be added") {
  Tracker t;
  const std::string step = t.add_step("glints.p1");
  try {
    t.commands().invoke("plugins.set", {{"name", "dpi"}, {"on", false}});
    FAIL("turned off a plugin the profile uses");
  } catch (const CommandError& e) {
    REQUIRE(std::string(e.what()).find("the profile uses it (" + step + ")") != std::string::npos);
  }
  REQUIRE(plugin_on("dpi"));
  const Json modules = t.commands().invoke("plugins.describe")["modules"];
  for (const auto& m : modules) {
    if (m["name"] == "dpi") REQUIRE(m["in_use"] == Json::array({step}));
  }

  t.remove_step(step);
  const Json off = t.commands().invoke("plugins.set", {{"name", "dpi"}, {"on", false}});
  REQUIRE_FALSE(off["on"].get<bool>());
  try {
    t.add_step("glints.p1");
    FAIL("added a step of a plugin that's off");
  } catch (const CommandError& e) {
    REQUIRE(std::string(e.what()).find("DPI, which is off") != std::string::npos);
  }
  // Not while tracking.
  t.start();
  REQUIRE_THROWS_AS(t.commands().invoke("plugins.set", {{"name", "dpi"}, {"on", true}}), CommandError);
  t.stop();
  t.commands().invoke("plugins.set", {{"name", "dpi"}, {"on", true}});
  REQUIRE_FALSE(t.add_step("glints.p1").empty());
}

TEST_CASE("plugins: built-in profiles that need an off plugin aren't listed; the user's are marked") {
  const fs::path dir = temp_folder("plugins-profiles");
  {
    Tracker t;
    t.settings().set("profiles.folder", dir.string());
    REQUIRE(listed(t.profiles(), "Rendered eyes, DPI"));
    // A user's profile that uses DPI.
    t.add_step("glints.p1");
    t.save_profile("My DPI rig", "");
    t.load_profile("Synthetic eyes, 1000 Hz");

    set_plugin_on("rendered", false);
    set_plugin_on("dpi", false);
    const auto list = t.profiles();
    for (const auto& p : list) {
      INFO(p.name);
      if (p.built_in) REQUIRE(p.needs.empty());
      REQUIRE(p.name.rfind("Rendered eyes", 0) != 0);
    }
    const auto mine = std::find_if(list.begin(), list.end(), [](const auto& p) { return p.name == "My DPI rig"; });
    REQUIRE(mine != list.end());
    REQUIRE(mine->needs == std::vector<std::string>{"dpi"});
    const Json listed_json = t.commands().invoke("profile.list");
    for (const auto& p : listed_json) {
      if (p["name"] == "My DPI rig") REQUIRE(p["needs"] == Json::array({{{"name", "dpi"}, {"title", "DPI"}}}));
    }
    // Loading it says what to turn on.
    try {
      t.load_profile("My DPI rig");
      FAIL("loaded a profile whose plugin is off");
    } catch (const CommandError& e) {
      REQUIRE(std::string(e.what()).find("DPI, which is off") != std::string::npos);
    }
    set_plugin_on("dpi", true);
    t.load_profile("My DPI rig");
    set_plugin_on("rendered", true);
    REQUIRE(listed(t.profiles(), "Rendered eyes, DPI"));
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
      INFO(x.name);
      const std::string from = registry.plugin_of(x.name);
      REQUIRE(std::find(off.names.begin(), off.names.end(), from) == off.names.end());
    }
  };
  none_shipped(StageRegistry::instance());
  none_shipped(FrameSetStageRegistry::instance());
  none_shipped(CalibrationRegistry::instance());
  none_shipped(AnalysisRegistry::instance());
  none_shipped(SourceRegistry::instance());
  REQUIRE(StageRegistry::instance().find("pupil.centroid").has_value());
  for (const auto& a : default_analysis()) REQUIRE(AnalysisRegistry::instance().plugin_of(a) != "events");

  Tracker t;
  REQUIRE(t.analysis_config() == default_analysis());
  // The profiles listed are the core's own: no webcams, no rendered eyes.
  std::vector<std::string> names;
  for (const auto& p : t.profiles()) names.push_back(p.name);
  INFO(Json(names).dump());
  REQUIRE(std::find(names.begin(), names.end(), "Synthetic eyes, 1000 Hz") != names.end());
  REQUIRE(std::find(names.begin(), names.end(), "Webcam (MediaPipe)") == names.end());
  for (const auto& n : names) REQUIRE(n.rfind("Rendered eyes", 0) != 0);

  t.load_profile("Synthetic eyes, 1000 Hz");
  REQUIRE(t.plugin_problems().empty());
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 100; }, 5.0));
  t.commands().invoke("calibration.start", {{"plugin", "gaze.eye_model"}, {"procedure", "one_point"}});
  REQUIRE(wait_for([&] { return t.calibration_status()["active"] == false; }, 10.0));
  INFO(t.calibration_status().dump());
  REQUIRE(t.calibration_status()["result"]["ok"] == true);
  t.source()->show_target(true, 5.0, -3.0);
  std::this_thread::sleep_for(std::chrono::milliseconds(300));
  const auto sample = t.latest_sample();
  REQUIRE(sample);
  const auto gaze = sample->read<out::GazeAngles>(Eye::Left);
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
    t.settings().set("source.synthetic.frame_rate", 250.0);
    t.settings().set("recording.folder", data.string());
    t.add_step("glints.p1");  // DPI's
    t.commands().invoke("tracking.start");
    folder = t.commands().invoke("recording.start", {{"name", "dpi"}}).at("folder").get<std::string>();
    REQUIRE(wait_for([&] { return t.stats().recorder.framesets_written > 60; }, 5.0));
    t.commands().invoke("tracking.stop");
  }
  set_plugin_on("dpi", false);
  {
    Tracker t;
    t.commands().invoke("playback.recording", {{"folder", folder}});
    REQUIRE(t.playback()["kind"] == "recording");
    // Its own steps need DPI: listed, marked, and loading them says what to turn on.
    const auto list = t.profiles();
    const auto as_recorded =
        std::find_if(list.begin(), list.end(), [](const auto& p) { return p.name == kAsRecordedProfile; });
    REQUIRE(as_recorded != list.end());
    REQUIRE(as_recorded->needs == std::vector<std::string>{"dpi"});
    REQUIRE_THROWS_AS(t.load_profile(kAsRecordedProfile), CommandError);
    // Played with the profile's steps, it plays.
    t.commands().invoke("tracking.start");
    REQUIRE(wait_for([&] { return t.stats().live_processed > 20; }, 5.0));
    t.commands().invoke("tracking.stop");
    t.close_playback();
  }
  set_plugin_on("dpi", true);
  std::error_code ec;
  fs::remove_all(data, ec);
}

// Run by the next test in a program of its own, started with a plugins.json: rendered on (it's off
// at first), and nothing said of DPI (off at first).
TEST_CASE("plugins: started with a plugins file", "[.started_with_plugins_file]") {
  if (plugins_all_on()) SKIP("run by the next test, in a program of its own");
  load_plugins();
  const auto modules = plugin_modules();
  const PluginModule* dpi = module_named(modules, "dpi");
  REQUIRE(dpi != nullptr);
  REQUIRE_FALSE(dpi->on);
  // Off: its module wasn't opened, so it registered nothing (built in, it's registered but taken out).
  REQUIRE(dpi->status == (plugins_built_in() ? "built in" : "not loaded"));
  REQUIRE_FALSE(StageRegistry::instance().find("glints.p1").has_value());
  REQUIRE_FALSE(described("gaze.dpi"));
  REQUIRE(plugin_giving("glints.p1") == "dpi");  // what it says it gives
  const PluginModule* rendered = module_named(modules, "rendered");
  REQUIRE(rendered != nullptr);
  REQUIRE(rendered->on);
  REQUIRE(SourceRegistry::instance().find("rendered").has_value());
  // The core alone still tracks synthetic eyes.
  REQUIRE(StageRegistry::instance().find("pupil.centroid").has_value());

  // Turned on now: loaded at once, and the choice saved.
  const PluginModule on = set_plugin_on("dpi", true);
  REQUIRE(on.on);
  REQUIRE((on.status == "loaded" || on.status == "built in"));
  REQUIRE(StageRegistry::instance().find("glints.p1").has_value());
  REQUIRE(described("gaze.dpi"));
  // Rendered back to as it is at first (off): its choice leaves the file.
  set_plugin_on("rendered", false);
  REQUIRE_FALSE(SourceRegistry::instance().find("rendered").has_value());
}

#if defined(OPENIRIS_TESTS_EXE)
TEST_CASE("plugins: an off plugin isn't loaded when the program starts, and choices are saved") {
  // A program of its own, whose per-user folder is a temporary one holding plugins.json.
  const fs::path home = temp_folder("plugins-home");
#if defined(_WIN32)
  const char* home_var = "APPDATA";
#elif defined(__APPLE__)
  const char* home_var = "HOME";
#else
  const char* home_var = "XDG_CONFIG_HOME";
#endif
  const std::string old_home = env(home_var);
  const std::string old_all_on = env("OPENIRIS_PLUGINS_ALL_ON");
  set_env(home_var, home.string());
  const fs::path file = plugins_file();
  REQUIRE(file.string().rfind(home.string(), 0) == 0);
  fs::create_directories(file.parent_path());
  std::ofstream(file) << R"({"rendered": true})";

  set_env("OPENIRIS_PLUGINS_ALL_ON", "");
  set_env("OPENIRIS_TEST_PLUGINS_FROM_FILE", "1");
  std::string cmd = std::string("\"") + OPENIRIS_TESTS_EXE + "\" \"[started_with_plugins_file]\"";
#if defined(_WIN32)
  cmd = "\"" + cmd + "\"";  // cmd.exe strips the outer quotes of a line that starts with one
#endif
  const int rc = std::system(cmd.c_str());
  set_env("OPENIRIS_TEST_PLUGINS_FROM_FILE", "");
  set_env("OPENIRIS_PLUGINS_ALL_ON", old_all_on);
  set_env(home_var, old_home);
  REQUIRE(rc == 0);

  // What it chose: DPI on (off at first); rendered back to off, as at first, so not in the file.
  std::ifstream in(home / fs::relative(file, home));
  REQUIRE(Json::parse(in) == Json{{"dpi", true}});
  std::error_code ec;
  fs::remove_all(home, ec);
}
#endif
