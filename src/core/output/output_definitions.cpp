#include "openiris/output_store.hpp"

#include <set>

#include <nlohmann/json.hpp>

#include "output_definitions_data.h"  // generated: the core's definition files joined (cmake/Embed.cmake)

namespace oi {

nlohmann::json output_definitions() {
  // The core's files, every kind (measures, models, images, events), then the measures that
  // modules brought (PLUGINS-SPEC 18.10) or a remote engine described.
  static const nlohmann::json core = [] {
    nlohmann::json j = nlohmann::json::parse(
        std::string(reinterpret_cast<const char*>(output_definitions_json), output_definitions_json_size), nullptr, false);
    return j.is_array() ? j : nlohmann::json::array();
  }();
  nlohmann::json all = nlohmann::json::array();
  std::set<std::string> ids;
  for (nlohmann::json j : core) {
    ids.insert(j.value("id", std::string()));
    j["source"] = "core";
    all.push_back(std::move(j));
  }
  const OutputCatalog& catalog = OutputCatalog::instance();
  for (const OutputDef* d : catalog.all()) {
    if (ids.count(d->id) != 0) continue;
    nlohmann::json j = nlohmann::json::parse(d->json, nullptr, false);
    if (!j.is_object()) j = {{"id", d->id}, {"name", d->name}, {"kind", "measure"}};
    j["source"] = catalog.source_of(*d);
    all.push_back(std::move(j));
  }
  return all;
}

}  // namespace oi
