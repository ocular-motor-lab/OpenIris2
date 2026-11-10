#include "openiris/output_store.hpp"

#include <nlohmann/json.hpp>

#include "output_definitions_data.h"  // generated: the definition files joined (cmake/Embed.cmake)

namespace oi {

const nlohmann::json& output_definitions() {
  static const nlohmann::json definitions = [] {
    nlohmann::json j = nlohmann::json::parse(
        std::string(reinterpret_cast<const char*>(output_definitions_json), output_definitions_json_size), nullptr, false);
    return j.is_array() ? j : nlohmann::json::array();
  }();
  return definitions;
}

}  // namespace oi
