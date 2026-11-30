// Plugins as modules (PLUGINS-SPEC 17): the loader loads a module built for this core, refuses one
// built for another core or plugin API with a clear reason, skips a second copy, and what a
// module registers works like the core's own: a stage in a pipeline, a source with its commands.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>

#include "openiris/analysis.hpp"
#include "openiris/app_folders.hpp"
#include "openiris/pipeline.hpp"
#include "openiris/plugin_loader.hpp"
#include "openiris/profiles.hpp"
#include "openiris/source.hpp"
#include "openiris/tracker.hpp"

using namespace oi;
namespace fs = std::filesystem;

namespace {
const PluginModule* find_module(const std::vector<PluginModule>& list, const std::string& name) {
  for (const auto& m : list) {
    if (m.name == name) return &m;
  }
  return nullptr;
}
}  // namespace

TEST_CASE("plugins: the plugins of this build are loaded, and say what they registered") {
  load_plugins();
  const auto modules = plugin_modules();
  for (const auto& m : modules) {
    INFO(m.name << ": " << m.status << " " << m.reason);
    if (m.name.rfind("test_", 0) == 0) continue;  // the loader's own tests, below
    REQUIRE((m.status == "loaded" || m.status == "built in"));
  }
  // Every stage, source and calibration is stamped with who registered it.
  for (const auto& s : StageRegistry::instance().all()) REQUIRE_FALSE(StageRegistry::instance().plugin_of(s.id).empty());
  for (const auto& s : SourceRegistry::instance().all()) REQUIRE_FALSE(SourceRegistry::instance().plugin_of(s.id).empty());
  REQUIRE(StageRegistry::instance().create("oi.pupil.centroid") != nullptr);
  REQUIRE(StageRegistry::instance().plugin_of("oi.pupil.centroid") == "core");
#if defined(OPENIRIS_TEST_HAVE_SPINNAKER)
  const PluginModule* spinnaker = find_module(modules, "spinnaker");
  REQUIRE(spinnaker != nullptr);
  REQUIRE(SourceRegistry::instance().find("spinnaker.cameras").has_value());
  REQUIRE(SourceRegistry::instance().plugin_of("spinnaker.cameras") == "spinnaker");
#endif
}

TEST_CASE("plugins: plugins are looked for next to the program, then in the user's folder") {
  const auto folders = plugin_folders();
  REQUIRE_FALSE(folders.empty());
  const fs::path here = program_folder() / "plugins";
  REQUIRE(std::find(folders.begin(), folders.end(), here.lexically_normal()) != folders.end());
  // The tests leave out the user's folder (PLUGINS-SPEC 22.3); the programs look there last.
  REQUIRE(std::find(folders.begin(), folders.end(), user_plugin_folder().lexically_normal()) == folders.end());
#if defined(_WIN32)
  _putenv_s("OPENIRIS_NO_USER_PLUGINS", "");
#else
  unsetenv("OPENIRIS_NO_USER_PLUGINS");
#endif
  const auto programs = plugin_folders();
#if defined(_WIN32)
  _putenv_s("OPENIRIS_NO_USER_PLUGINS", "1");
#else
  setenv("OPENIRIS_NO_USER_PLUGINS", "1", 1);
#endif
  REQUIRE(programs.back() == user_plugin_folder().lexically_normal());
  // Models next to each plugins folder are found too (PLUGINS-SPEC 17.6).
  const auto models = model_folders();
  REQUIRE(std::find(models.begin(), models.end(), here.lexically_normal() / "models") != models.end());
}

#if defined(OPENIRIS_TEST_PLUGINS_DIR)
TEST_CASE("plugins: a module built for this core loads; one built for another core or API is refused") {
  const fs::path dir = OPENIRIS_TEST_PLUGINS_DIR;
  const std::string ext = OPENIRIS_MODULE_SUFFIX;

  const PluginModule good = load_plugin_module(dir / ("openiris-test_good" + ext));
  INFO(good.reason);
  REQUIRE(good.status == "loaded");
  REQUIRE(good.name == "test_good");
  REQUIRE(good.version == "1.2.3");
  REQUIRE(StageRegistry::instance().create("test_good.test.module_stage") != nullptr);
  // Its only source has two parts: the module's name and the family (PLUGINS-SPEC 25.2).
  const auto source = SourceRegistry::instance().find("test_good.cameras");
  REQUIRE(source.has_value());
  REQUIRE(source->method.empty());
  REQUIRE(SourceRegistry::instance().plugin_of("test_good.cameras") == "test_good");
  REQUIRE(component_kind_of("test_good.cameras") == "source");

  // Its own output loaded with it (PLUGINS-SPEC 18.10), and its stage provides it.
  const OutputDef* score = OutputCatalog::instance().find("test/test/score");
  REQUIRE(score != nullptr);
  REQUIRE(OutputCatalog::instance().source_of(*score) == "test_good");
  {
    auto stage = StageRegistry::instance().create("test_good.test.module_stage");
    REQUIRE(stage);
    Settings s;
    Declarations d(s, "pipeline.test_good.test.module_stage.", "test_good.test.module_stage", 0);
    stage->declare(d);
    const ComponentDeclaration decl = d.take();
    REQUIRE(decl.provides.size() == 1);
    REQUIRE(decl.provides[0].def == score);
    const auto layout = SampleLayout::build({decl}, {Eye::Left, Eye::Right});
    REQUIRE(layout->entry(score->index) != nullptr);
  }

  // The same ID defined differently by another module: refused, naming both.
  const PluginModule clash = load_plugin_module(dir / ("openiris-test_clash" + ext));
  REQUIRE(clash.status == "refused");
  INFO(clash.reason);
  REQUIRE(clash.reason.find("test/test/score is defined differently by test_good") != std::string::npos);
  REQUIRE(OutputCatalog::instance().find("test/test/score") == score);
  // Refused before its body ran: it registered nothing, and the first module's source is still there.
  CHECK(StageRegistry::instance().create("test_clash.test.module_stage") == nullptr);
  CHECK(StageRegistry::instance().plugin_of("test_clash.test.module_stage").empty());
  CHECK(AnalysisRegistry::instance().plugin_of("test_clash.test.module_analysis").empty());
  CHECK(SourceRegistry::instance().plugin_of("test_clash.cameras").empty());
  CHECK(SourceRegistry::instance().plugin_of("test_good.cameras") == "test_good");

  // A second copy of the same plugin is skipped, saying where the first came from.
  const PluginModule again = load_plugin_module(dir / ("openiris-test_good" + ext));
  REQUIRE(again.status == "skipped");
  REQUIRE(again.reason.find("already loaded") != std::string::npos);

  const PluginModule core = load_plugin_module(dir / ("openiris-test_wrongcore" + ext));
  REQUIRE(core.status == "refused");
  REQUIRE(core.name == "test_wrongcore");
  REQUIRE(core.reason.find("another version of the core") != std::string::npos);
  REQUIRE(core.reason.find("0000000000000000") != std::string::npos);

  const PluginModule api = load_plugin_module(dir / ("openiris-test_wrongapi" + ext));
  REQUIRE(api.status == "refused");
  REQUIRE(api.reason.find("plugin API 999") != std::string::npos);

  // A file that isn't a library at all.
  const fs::path broken = fs::temp_directory_path() / ("openiris-test_broken" + ext);
  std::ofstream(broken) << "not a library";
  const PluginModule bad = load_plugin_module(broken);
  REQUIRE(bad.status == "failed");
  REQUIRE_FALSE(bad.reason.empty());
  fs::remove(broken);

  // The refused ones are named when something they'd provide is missing.
  REQUIRE(plugins_not_loaded_note().find("test_wrongcore") != std::string::npos);

  // What the module registered works like the core's own.
  Tracker t;
  const Json described = t.commands().invoke("components.describe");
  bool listed = false;
  for (const auto& m : t.commands().invoke("plugins.list")) {
    if (m.at("name") == "test_good" && m.at("status") == "loaded") {
      listed = true;
      REQUIRE(m.at("components").size() == 3);
    }
  }
  REQUIRE(listed);
  bool stage_listed = false;
  for (const auto& p : described.at("components")) {
    if (p.at("id") == "test_good.test.module_stage") stage_listed = p.at("plugin") == "test_good";
  }
  REQUIRE(stage_listed);
  // One command lists a source's devices and one chooses a source, a module's as the core's (PLUGINS-SPEC 25.6).
  REQUIRE(t.commands().invoke("source.devices", {{"type", "test_good.cameras"}}).at("devices").size() == 1);
  REQUIRE(t.commands().invoke("source.set", {{"type", "test_good.cameras"}}).at("source") == "test_good.cameras");
  REQUIRE(t.source() != nullptr);
  CHECK(t.source()->id() == "test_good.cameras");
  // Its settings are under its ID's address: the plugin's name, then the family.
  CHECK(t.settings().index_of("source.test_good.cameras.frame_rate") >= 0);
  CHECK(t.settings().index_of("source.test_good.cameras.camera0.exposure") >= 0);

  // An analysis from a module, run by the core.
  std::vector<AnalysisPtr> analysis;
  analysis.push_back(AnalysisRegistry::instance().create("test_good.test.module_analysis"));
  REQUIRE(analysis.back());
  Settings settings;
  const auto layout = SampleLayout::build(declare_analysis(analysis, settings, 0), {Eye::Left, Eye::Right});
  std::vector<std::unique_ptr<SampleBlock>> blocks;
  std::vector<const SampleBlock*> samples;
  for (int i = 0; i < 3; ++i) {
    blocks.push_back(SampleBlock::make(layout));
    samples.push_back(blocks.back().get());
  }
  const auto events = run_analysis(samples, analysis, settings);
  REQUIRE(events.size() == 3);
  REQUIRE(events.back().type == "tick");
  REQUIRE(events.back().frame_number == 3);
  REQUIRE(events.back().data.at("from") == "module");

  // A profile naming a stage no plugin provides fails, naming the plugins that didn't load.
  try {
    t.commands().invoke("pipeline.add", {{"component", "iris.nowhere"}});
    FAIL("an unknown stage was accepted");
  } catch (const std::exception& e) {
    const std::string what = e.what();
    REQUIRE(what.find("iris.nowhere") != std::string::npos);
    REQUIRE(what.find("didn't load") != std::string::npos);
  }
}
TEST_CASE("plugins: a module's profiles are listed with the built-in ones, and leave with its steps while it's off") {
  const fs::path dir = OPENIRIS_TEST_PLUGINS_DIR;
  const PluginModule good = load_plugin_module(dir / (std::string("openiris-test_good") + OPENIRIS_MODULE_SUFFIX));
  INFO(good.reason);
  // Loaded now, or by another test in this program.
  REQUIRE((good.status == "loaded" || good.reason.find("already loaded") != std::string::npos));
  const std::string mine = "Test module's profile";
  REQUIRE(ProfileRegistry::instance().plugin_of(mine) == "test_good");
  // Its source is the module's own, a type the core doesn't name (PLUGINS-SPEC 22.12): the profile
  // is valid, and the plugin it uses is the module.
  const auto all = ProfileRegistry::instance().all();
  const auto it_mine = std::find_if(all.begin(), all.end(), [&](const PluginProfile& p) { return p.name == mine; });
  REQUIRE(it_mine != all.end());
  REQUIRE(it_mine->profile["source"]["type"] == "test_good.cameras");
  REQUIRE(plugins_used(it_mine->profile) == std::vector<std::string>{"test_good"});
  // Its profile named like one of the core's is left out: the core's stays.
  REQUIRE(ProfileRegistry::instance().plugin_of("Basic synthetic eyes, 1000 Hz").empty());
  auto count = [](const std::vector<ProfileInfo>& list, const std::string& name) {
    return std::count_if(list.begin(), list.end(), [&](const ProfileInfo& p) { return p.name == name; });
  };
  const fs::path folder = fs::temp_directory_path() / ("openiris2-test-module-profiles-" + std::to_string(std::rand()));
  {
    Tracker t;
    t.settings().set("profiles.folder", folder.string());
    auto list = t.profiles();
    REQUIRE(count(list, mine) == 1);
    REQUIRE(count(list, "Basic synthetic eyes, 1000 Hz") == 1);
    const auto it = std::find_if(list.begin(), list.end(), [&](const ProfileInfo& p) { return p.name == mine; });
    REQUIRE(it->built_in);  // read-only, as the core's
    REQUIRE_THROWS_AS(t.save_profile(mine, ""), CommandError);
    REQUIRE(t.load_profile(mine).empty());
    REQUIRE(t.pipeline_config().dump().find("test_good.test.module_stage") != std::string::npos);
    t.commands().invoke("tracking.start");
    t.commands().invoke("tracking.stop");

    // Off: its profile leaves with its stage, at once; on: back.
    t.load_profile("Basic synthetic eyes, 1000 Hz");
    set_plugin_on("test_good", false);
    REQUIRE(count(t.profiles(), mine) == 0);
    REQUIRE_THROWS_AS(t.load_profile(mine), CommandError);
    // Nor can its step be added (PLUGINS-SPEC 21.4).
    try {
      (void)t.add_step("test_good.test.module_stage");
      FAIL("added a step of a plugin that's off");
    } catch (const CommandError& e) {
      REQUIRE(std::string(e.what()).find("test_good, which is off") != std::string::npos);
    }
    set_plugin_on("test_good", true);
    REQUIRE(count(t.profiles(), mine) == 1);
  }
  std::error_code ec;
  fs::remove_all(folder, ec);
}
#endif
