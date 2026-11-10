// A plugin for the loader's tests (test_plugins.cpp), built three times: as it should be
// (test_good), for another core (test_wrongcore) and for another plugin API (test_wrongapi). It
// registers a stage, a source and an analysis plugin, to check that each works from a module.
#include <nlohmann/json.hpp>

#include "openiris/analysis.hpp"
#include "openiris/pipeline.hpp"
#include "openiris/plugin.hpp"
#include "openiris/source.hpp"
#include "openiris/synthetic.hpp"

namespace {

class ExtraStage : public oi::Stage {
 public:
  [[nodiscard]] oi::Slot slot() const override { return oi::Slot::Extras; }
  [[nodiscard]] std::string name() const override { return "test.module_stage"; }
  void declare(oi::Declarations& d) override {
    d.describe("Module stage", "A stage from a module (tests).", "Writes nothing.");
    calls_ = oi::Param<int>{d.settings().declare_int(d.prefix() + "calls", 0, 0, 1000000, "", "Nothing (tests).")};
  }
  void process(oi::ViewContext&) override {}

 private:
  oi::Param<int> calls_;
};

// Says "tick" for every sample: run by the core's analysis, on code from the module.
class TickAnalysis : public oi::AnalysisPlugin {
 public:
  [[nodiscard]] std::string name() const override { return "test.module_analysis"; }
  void declare(oi::Declarations& d) override { d.emits("tick", "Every sample (tests)."); }
  void process(const oi::SampleBlock&, const oi::SettingsSnapshot&, std::vector<oi::AnalysisEvent>& out) override {
    out.push_back({0.0, ++count_, "tick", {{"from", "module"}}});
  }

 private:
  std::uint64_t count_ = 0;
};

}  // namespace

OI_PLUGIN(TEST_PLUGIN_NAME, "1.2.3", "A plugin for the loader's tests") {
  oi::StageRegistry::instance().add(
      {"test.module_stage", oi::Slot::Extras, "A stage from a module (tests).", [] { return std::make_unique<ExtraStage>(); }});
  oi::SourceRegistry::instance().add({"test_source", "Synthetic eyes, from a module (tests).",
                                      [](const nlohmann::json&) { return std::make_unique<oi::SyntheticEyeSource>(); },
                                      [] { return nlohmann::json{{"devices", {"one"}}}; },
                                      "Test source",
                                      "From a module (tests)"});
  oi::AnalysisRegistry::instance().add({"test.module_analysis", "Ticks (tests).", [] { return std::make_unique<TickAnalysis>(); }});
  if (plugin.name != "test_good" && plugin.name != "test_wrongcore" && plugin.name != "test_wrongapi") {
    plugin.error = "unexpected name " + plugin.name;
  }
}
