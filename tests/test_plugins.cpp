// Plugins as modules (PLUGINS-SPEC 17): the loader loads a module built for this core, refuses one
// built for another core or plugin API with a clear reason, skips a second copy, and what a
// module registers works like the core's own: a stage in a pipeline, a source with its commands.
#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>

#include "openiris/analysis.hpp"
#include "openiris/app_folders.hpp"
#include "openiris/pipeline.hpp"
#include "openiris/plugin_loader.hpp"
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
  for (const auto& s : StageRegistry::instance().stages()) REQUIRE_FALSE(StageRegistry::instance().plugin_of(s.name).empty());
  for (const auto& s : SourceRegistry::instance().sources()) REQUIRE_FALSE(SourceRegistry::instance().plugin_of(s.name).empty());
  REQUIRE(StageRegistry::instance().create("pupil.centroid") != nullptr);
  REQUIRE(StageRegistry::instance().plugin_of("pupil.centroid") == "core");
#if defined(OPENIRIS_TEST_HAVE_SPINNAKER)
  const PluginModule* spinnaker = find_module(modules, "spinnaker");
  REQUIRE(spinnaker != nullptr);
  REQUIRE(SourceRegistry::instance().find("spinnaker") != nullptr);
  REQUIRE(SourceRegistry::instance().plugin_of("spinnaker") == "spinnaker");
#endif
}

TEST_CASE("plugins: plugins are looked for next to the program, then in the user's folder") {
  const auto folders = plugin_folders();
  REQUIRE_FALSE(folders.empty());
  const fs::path here = program_folder() / "plugins";
  REQUIRE(std::find(folders.begin(), folders.end(), here.lexically_normal()) != folders.end());
  REQUIRE(folders.back() == user_plugin_folder().lexically_normal());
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
  REQUIRE(StageRegistry::instance().create("test.module_stage") != nullptr);
  const SourceInfo* source = SourceRegistry::instance().find("test_source");
  REQUIRE(source != nullptr);
  REQUIRE(SourceRegistry::instance().plugin_of("test_source") == "test_good");

  // Its own output loaded with it (PLUGINS-SPEC 18.10), and its stage provides it.
  const OutputDef* score = OutputCatalog::instance().find("test/score");
  REQUIRE(score != nullptr);
  REQUIRE(OutputCatalog::instance().source_of(*score) == "test_good");
  {
    auto stage = StageRegistry::instance().create("test.module_stage");
    REQUIRE(stage);
    Settings s;
    Declarations d(s, "pipeline.test.module_stage.", "test.module_stage", 0);
    stage->declare(d);
    const PluginDeclaration decl = d.take();
    REQUIRE(decl.provides.size() == 1);
    REQUIRE(decl.provides[0].def == score);
    const auto layout = SampleLayout::build({decl}, {Eye::Left, Eye::Right});
    REQUIRE(layout->entry(score->index) != nullptr);
  }

  // The same ID defined differently by another module: refused, naming both.
  const PluginModule clash = load_plugin_module(dir / ("openiris-test_clash" + ext));
  REQUIRE(clash.status == "refused");
  INFO(clash.reason);
  REQUIRE(clash.reason.find("test/score is defined differently by test_good") != std::string::npos);
  REQUIRE(OutputCatalog::instance().find("test/score") == score);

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
  const Json described = t.commands().invoke("plugins.describe");
  bool listed = false;
  for (const auto& m : described.at("modules")) {
    if (m.at("name") == "test_good" && m.at("status") == "loaded") {
      listed = true;
      REQUIRE(m.at("provides").size() == 3);
    }
  }
  REQUIRE(listed);
  bool stage_listed = false;
  for (const auto& p : described.at("plugins")) {
    if (p.at("id") == "test.module_stage") stage_listed = p.at("plugin") == "test_good";
  }
  REQUIRE(stage_listed);
  REQUIRE(t.commands().invoke("test_source.list").at("devices").size() == 1);
  REQUIRE(t.commands().invoke("source.test_source").at("source") == "test_source");
  REQUIRE(t.source() != nullptr);

  // An analysis plugin from a module, run by the core.
  std::vector<AnalysisPluginPtr> analysis;
  analysis.push_back(AnalysisRegistry::instance().create("test.module_analysis"));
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
    t.commands().invoke("pipeline.set", {{"slot", "iris"}, {"stage", "iris.nowhere"}});
    FAIL("an unknown stage was accepted");
  } catch (const std::exception& e) {
    const std::string what = e.what();
    REQUIRE(what.find("iris.nowhere") != std::string::npos);
    REQUIRE(what.find("didn't load") != std::string::npos);
  }
}
#endif
