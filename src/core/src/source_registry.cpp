#include <nlohmann/json.hpp>

#include "openiris/plugin_loader.hpp"
#include "openiris/source.hpp"

namespace oi {

std::vector<EyeRegion> FrameSource::views() const {
  std::vector<EyeRegion> out;
  const auto m = eye_mapping();
  for (Eye e : kEyes) {
    EyeRegion r = m[static_cast<std::size_t>(index(e))];
    if (r.camera < 0) continue;
    r.eye = e;
    out.push_back(r);
  }
  return out;
}

SourceRegistry& SourceRegistry::instance() {
  static SourceRegistry registry;
  return registry;
}

void SourceRegistry::add(SourceInfo info) {
  plugins_[info.name] = registering_plugin();
  for (auto& s : sources_) {
    if (s.name == info.name) {
      s = std::move(info);
      return;
    }
  }
  sources_.push_back(std::move(info));
}

std::string SourceRegistry::plugin_of(const std::string& name) const {
  const auto it = plugins_.find(name);
  return it == plugins_.end() ? std::string() : it->second;
}

const SourceInfo* SourceRegistry::find(const std::string& name) const {
  for (const auto& s : sources_) {
    if (s.name == name) return &s;
  }
  return nullptr;
}

}  // namespace oi
