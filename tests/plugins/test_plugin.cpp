// A plugin for the loader's tests (test_plugins.cpp), built three times: as it should be
// (test_good), for another core (test_wrongcore) and for another plugin API (test_wrongapi). It
// registers a stage and a source, to check that both work from a module.
#include <nlohmann/json.hpp>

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

}  // namespace

OI_PLUGIN(TEST_PLUGIN_NAME, "1.2.3", "A plugin for the loader's tests") {
  oi::StageRegistry::instance().add(
      {"test.module_stage", oi::Slot::Extras, "A stage from a module (tests).", [] { return std::make_unique<ExtraStage>(); }});
  oi::SourceRegistry::instance().add({"test_source", "Synthetic eyes, from a module (tests).",
                                      [](const nlohmann::json&) { return std::make_unique<oi::SyntheticEyeSource>(); },
                                      [] { return nlohmann::json{{"devices", {"one"}}}; }});
  if (plugin.name != "test_good" && plugin.name != "test_wrongcore" && plugin.name != "test_wrongapi") {
    plugin.error = "unexpected name " + plugin.name;
  }
}
