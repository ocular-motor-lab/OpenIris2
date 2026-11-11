#include "openiris/analysis.hpp"

#include "openiris/plugin_loader.hpp"

namespace oi {

AnalysisRegistry& AnalysisRegistry::instance() {
  static AnalysisRegistry r;
  return r;
}

AnalysisPluginPtr AnalysisRegistry::create(const std::string& name) const {
  const auto p = find(name);
  return p ? p->create() : nullptr;
}

nlohmann::json default_analysis() {
  nlohmann::json out = nlohmann::json::array();
  for (const auto& a : AnalysisRegistry::instance().all()) {
    if (a.by_default) out.push_back(a.name);
  }
  return out;
}

std::vector<PluginDeclaration> declare_analysis(std::vector<AnalysisPluginPtr>& plugins, Settings& settings,
                                                int first_producer) {
  std::vector<PluginDeclaration> out;
  for (auto& p : plugins) {
    Declarations d(settings, "analysis." + p->name() + ".", p->name(), first_producer + static_cast<int>(out.size()), true);
    p->declare(d);
    out.push_back(d.take());
  }
  return out;
}

std::vector<AnalysisEvent> run_analysis(const std::vector<const SampleBlock*>& samples,
                                        std::vector<AnalysisPluginPtr>& plugins, Settings& settings) {
  for (auto& p : plugins) p->reset();
  const auto snap = settings.snapshot();
  std::vector<AnalysisEvent> out;
  for (const SampleBlock* s : samples) {
    for (auto& p : plugins) p->process(*s, *snap, out);
  }
  return out;
}

}  // namespace oi
