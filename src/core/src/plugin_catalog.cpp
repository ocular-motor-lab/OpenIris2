#include "openiris/plugin_catalog.hpp"

#include <set>

#include "openiris/analysis.hpp"
#include "openiris/calibration.hpp"
#include "openiris/pipeline.hpp"
#include "openiris/settings.hpp"

namespace oi {

PluginContracts& PluginContracts::instance() {
  static PluginContracts contracts;
  return contracts;
}

void PluginContracts::add(const std::string& id, PluginContract contract) {
  for (auto& [existing, c] : contracts_) {
    if (existing == id) {
      c = std::move(contract);
      return;
    }
  }
  contracts_.emplace_back(id, std::move(contract));
}

const PluginContract* PluginContracts::find(const std::string& id) const {
  for (const auto& [existing, c] : contracts_) {
    if (existing == id) return &c;
  }
  return nullptr;
}

void PluginContracts::add_procedures(const std::string& id, std::vector<ProcedureContract> procedures) {
  for (auto& [existing, p] : procedures_) {
    if (existing == id) {
      p = std::move(procedures);
      return;
    }
  }
  procedures_.emplace_back(id, std::move(procedures));
}

const std::vector<ProcedureContract>* PluginContracts::procedures(const std::string& id) const {
  for (const auto& [existing, p] : procedures_) {
    if (existing == id) return &p;
  }
  return nullptr;
}

namespace {

using Json = nlohmann::json;

Json value_json(const Value& v) {
  return std::visit([](const auto& x) { return Json(x); }, v);
}

/// The settings a plugin declares, read from a scratch Settings object. Per-eye settings appear
/// once, under their base path.
Json settings_json(const Settings& s) {
  Json out = Json::array();
  std::set<std::string> seen;
  for (const auto& d : s.descriptors()) {
    const std::string path = d.base.empty() ? d.path : d.base;
    if (!seen.insert(path).second) continue;
    Json j = {{"path", path},
              {"default", value_json(d.default_value)},
              {"units", d.units},
              {"help", d.help},
              {"per_eye", !d.base.empty()},
              {"role", d.role == ParamRole::Subject ? "subject" : "advanced"},
              {"live", d.dynamic}};
    if (d.min < d.max) j["range"] = {d.min, d.max};
    if (!d.choices.empty()) j["choices"] = d.choices;
    out.push_back(std::move(j));
  }
  return out;
}

Json contract_json(const std::string& id, const std::string& kind, const std::string& description) {
  Json j = {{"id", id}, {"kind", kind}, {"description", description}};
  const PluginContract* c = PluginContracts::instance().find(id);
  if (!c) {
    j["name"] = id;
    j["user"] = description;
    j["developer"] = "";
    j["inputs"] = Json::array();
    j["outputs"] = Json::array();
    return j;
  }
  j["name"] = c->name.empty() ? id : c->name;
  j["user"] = c->user.empty() ? description : c->user;
  j["developer"] = c->developer;
  Json in = Json::array();
  for (const auto& i : c->inputs) in.push_back({{"id", i.id}, {"required", i.required}, {"note", i.note}});
  Json out = Json::array();
  for (const auto& o : c->outputs) out.push_back({{"id", o.id}, {"note", o.note}});
  j["inputs"] = in;
  j["outputs"] = out;
  if (const auto* procedures = PluginContracts::instance().procedures(id)) {
    Json procs = Json::array();
    for (const auto& p : *procedures) {
      Json pin = Json::array();
      for (const auto& i : p.inputs) pin.push_back({{"id", i.id}, {"required", i.required}, {"note", i.note}});
      Json pout = Json::array();
      for (const auto& o : p.outputs) pout.push_back({{"id", o.id}, {"note", o.note}});
      procs.push_back({{"id", p.id}, {"name", p.name}, {"user", p.user}, {"inputs", pin}, {"outputs", pout}});
    }
    j["procedures"] = procs;
  }
  return j;
}

}  // namespace

Json describe_plugins(const std::string& id) {
  Json all = Json::array();

  for (const auto& info : FrameSetStageRegistry::instance().stages()) {
    if (!id.empty() && info.name != id) continue;
    Json j = contract_json(info.name, "frame_set_stage", info.description);
    Settings scratch;
    if (auto stage = info.create()) stage->declare_settings(scratch, "pipeline." + info.name + ".");
    j["settings"] = settings_json(scratch);
    all.push_back(std::move(j));
  }

  // Eye stages in slot order, so the help reads in the order frames go through them.
  for (int slot = 0; slot < kSlotCount; ++slot) {
    for (const auto& info : StageRegistry::instance().stages()) {
      if (static_cast<int>(info.slot) != slot) continue;
      if (!id.empty() && info.name != id) continue;
      Json j = contract_json(info.name, "eye_stage", info.description);
      j["slot"] = to_string(info.slot);
      Settings scratch;
      if (auto stage = info.create()) stage->declare_settings(scratch, slot_prefix(info.slot));
      j["settings"] = settings_json(scratch);
      all.push_back(std::move(j));
    }
  }

  for (const auto& info : CalibrationRegistry::instance().plugins()) {
    if (!id.empty() && info.name != id) continue;
    Json j = contract_json(info.name, "calibration", info.description);
    Settings scratch;
    if (auto plugin = info.create()) plugin->declare_settings(scratch, "calibration." + info.name + ".");
    j["settings"] = settings_json(scratch);
    all.push_back(std::move(j));
  }

  for (const auto& info : AnalysisRegistry::instance().plugins()) {
    if (!id.empty() && info.name != id) continue;
    Json j = contract_json(info.name, "analysis", info.description);
    Settings scratch;
    if (auto plugin = info.create()) {
      j["causal"] = plugin->causal();
      plugin->declare_settings(scratch, "analysis." + info.name + ".");
    }
    j["settings"] = settings_json(scratch);
    all.push_back(std::move(j));
  }
  return all;
}

}  // namespace oi
