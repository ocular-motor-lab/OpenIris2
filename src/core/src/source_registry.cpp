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


}  // namespace oi
