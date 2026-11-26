#include "openiris/client.hpp"

#include <algorithm>
#include <map>

namespace oi {

SettingsView::SettingsView(SettingsSnapshotPtr snapshot, Json profile, std::vector<std::string> editing,
                           std::shared_ptr<const Index> index)
    : snapshot_(std::move(snapshot)), index_(std::move(index)), profile_(std::move(profile)), editing_(std::move(editing)) {
  if (!index_) {
    auto made = std::make_shared<Index>();
    const auto& descs = snapshot_->descriptors();
    made->reserve(descs.size());
    for (std::size_t i = 0; i < descs.size(); ++i) made->emplace(descs[i].path, static_cast<int>(i));
    index_ = std::move(made);
  }
  if (!profile_.is_object()) profile_ = Json::object();
}

int SettingsView::index_of(const std::string& path) const {
  const auto it = index_->find(path);
  return it == index_->end() ? -1 : it->second;
}

const Value* SettingsView::value(const std::string& path) const {
  const int i = index_of(path);
  return i >= 0 ? &snapshot_->value(i) : nullptr;
}

Json SettingsView::profile_value(const std::string& path) const {
  if (const auto it = profile_.find(path); it != profile_.end()) return *it;
  // A per-eye setting may be set by its base path.
  for (const std::string suffix : {".left", ".right"}) {
    if (path.size() > suffix.size() && path.compare(path.size() - suffix.size(), suffix.size(), suffix) == 0) {
      if (const auto it = profile_.find(path.substr(0, path.size() - suffix.size())); it != profile_.end()) return *it;
    }
  }
  return nullptr;
}

Value SettingsView::reset_value(const std::string& path) const {
  const int i = index_of(path);
  if (i < 0) return {};
  const ParamDesc& d = snapshot_->desc(i);
  const Json p = profile_value(path);
  if (p.is_null()) return d.default_value;
  if (p.is_boolean()) return p.get<bool>();
  if (p.is_number_integer() && d.type == ParamType::Int) return p.get<std::int64_t>();
  if (p.is_number()) {
    return d.type == ParamType::Int ? Value{static_cast<std::int64_t>(p.get<double>())} : Value{p.get<double>()};
  }
  if (p.is_string()) return p.get<std::string>();
  return d.default_value;
}

const std::vector<std::string>& queries_for_topic(const std::string& topic) {
  static const std::map<std::string, std::vector<std::string>> kTopics = {
      {"settings.schema", {"settings.describe"}},
      {"profile", {"profile.status", "profile.list", "monitor.panels"}},
      {"steps",
       {"pipeline.list", "analysis.list", "calibration.list", "outputs.produced", "recording.columns", "source.describe",
        "profile.status", "monitor.panels", "samples.layout", "plugins.list"}},
      {"plugins.on",
       {"plugins.list", "components.describe", "profile.list", "engine.describe", "pipeline.list", "analysis.list",
        "calibration.list"}},
      {"source", {"source.describe", "recording.columns", "profile.status"}},
      {"recording", {"recording.outputs", "recording.columns"}},
      {"calibration", {"calibration.list", "models.list", "calibration.status"}},
      {"engine", {"engine.describe"}},
  };
  static const std::vector<std::string> kNone;
  const auto it = kTopics.find(topic);
  return it == kTopics.end() ? kNone : it->second;
}

// recording.check too: free space and the rate change while tracking (the engine answers it from a
// cache at most once a second).
bool is_volatile_query(const std::string& query) {
  return query == "status" || query == "calibration.status" || query == "recording.check";
}

bool SettingsView::editing(const std::string& path) const {
  return std::find(editing_.begin(), editing_.end(), path) != editing_.end();
}

}  // namespace oi
