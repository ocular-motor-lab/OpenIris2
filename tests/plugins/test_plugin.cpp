// A plugin for the loader's tests (test_plugins.cpp, test_names.cpp), built several times: as it
// should be (test_good), for another core (test_wrongcore), for another plugin API (test_wrongapi),
// with an output whose ID test_good defines differently (test_clash), declaring the core's family
// `pupil` as another record (test_family), named like a family (`gaze`) or like the core (`oi`),
// registering a component of a family nobody declared after its others (test_partial), and with
// an output of its own in a family nobody declared (test_nofamily). It registers a stage, a source and an analysis component,
// to check that each works from a module; test_good's stage writes its own output, test/test/score.
// Its components are in the family `test`, which it declares (the same record as the tests' own,
// tests/test_family.hpp): test_good.test.module_stage, test_good.test.module_analysis.
#include <nlohmann/json.hpp>

#include "openiris/analysis.hpp"
#include "openiris/pipeline.hpp"
#include "openiris/plugin.hpp"
#include "openiris/source.hpp"
#include "openiris/synthetic.hpp"
#if defined(TEST_PLUGIN_OUTPUTS)
#include TEST_PLUGIN_OUTPUTS  // its own outputs (PLUGINS-SPEC 18.10): test/test/score
#endif

namespace {

class ExtraStage : public oi::Stage {
 public:
  void declare(oi::Declarations& d) override {
    d.describe("Module stage", "For tests", "A stage from a module (tests).", "Writes nothing.");
    calls_ = oi::Param<int>{d.settings().declare_int(d.prefix() + "calls", 0, 0, 1000000, "", "Nothing (tests).")};
#if defined(TEST_PLUGIN_OUTPUTS)
    score_ = d.provide<oi::out::test::TestScore>("A number (tests).");
#endif
  }
  void process([[maybe_unused]] oi::ViewContext& v) override {
#if defined(TEST_PLUGIN_OUTPUTS)
    v.write(score_, oi::Status::Good).value = 42;
#endif
  }

 private:
  oi::Param<int> calls_;
#if defined(TEST_PLUGIN_OUTPUTS)
  oi::Out<oi::out::test::TestScore> score_;
#endif
};

// Says "tick" for every sample: run by the core's analysis, on code from the module.
class TickAnalysis : public oi::Analysis {
 public:
  void declare(oi::Declarations& d) override { d.emits("tick", "Every sample (tests)."); }
  void process(const oi::SampleBlock&, const oi::SettingsSnapshot&, std::vector<oi::AnalysisEvent>& out) override {
    out.push_back({0.0, ++count_, "tick", {{"from", "module"}}});
  }

 private:
  std::uint64_t count_ = 0;
};

}  // namespace

OI_PLUGIN(TEST_PLUGIN_NAME, "1.2.3", "A plugin for the loader's tests") {
#if defined(TEST_PLUGIN_FAMILY_CLASH)
  // The core's family, as another record: the module is refused, the reason naming both (PLUGINS-SPEC 25.7).
  oi::declare_family({"pupil", "something else (tests)", {}}, plugin);
#endif
  oi::declare_family({"test", "what the tests register", {}}, plugin);
  oi::StageRegistry::instance().add(
      {"test", "module_stage", "A stage from a module (tests).", [] { return std::make_unique<ExtraStage>(); }});
  // The module's only source: two parts, "<module>.cameras" (PLUGINS-SPEC 25.2).
  oi::SourceRegistry::instance().add({"cameras", "", "Synthetic eyes, from a module (tests).",
                                      [](const nlohmann::json&, int cameras) { return std::make_unique<oi::SyntheticEyeSource>(oi::SyntheticParams{}, cameras > 0 ? cameras : 2); },
                                      [] { return nlohmann::json{{"devices", {"one"}}}; },
                                      "Test source",
                                      "From a module (tests)"});
  oi::AnalysisRegistry::instance().add({"test", "module_analysis", "Ticks (tests).", [] { return std::make_unique<TickAnalysis>(); }});
#if defined(TEST_PLUGIN_PARTIAL)
  // After the others, one whose family nobody declared: the module is refused here, in the middle (PLUGINS-SPEC 25.7).
  oi::StageRegistry::instance().add(
      {"no_such_family", "stage", "A stage of no family (tests).", [] { return std::make_unique<ExtraStage>(); }});
#endif
  if (plugin.name != "test_good" && plugin.name != "test_wrongcore" && plugin.name != "test_wrongapi" &&
      plugin.name != "test_clash" && plugin.name != "test_family" && plugin.name != "test_partial" &&
      plugin.name != "test_nofamily") {
    plugin.error = "unexpected name " + plugin.name;
  }
}
