#include "openiris/pipeline.hpp"

#include <stdexcept>

#include "openiris/plugin_loader.hpp"

namespace oi {

const char* to_string(Status status) {
  switch (status) {
    case Status::NotMeasured: return "not_measured";
    case Status::Good: return "good";
    case Status::NoPupil: return "no_pupil";
    case Status::Blink: return "blink";
    case Status::OutOfRoi: return "out_of_roi";
    case Status::Skipped: return "skipped";
    case Status::Failed: return "failed";
    case Status::NoFace: return "no_face";
  }
  return "failed";
}

StageRegistry& StageRegistry::instance() {
  static StageRegistry registry;
  return registry;
}

void StageRegistry::add(StageInfo info) {
  plugins_[info.name] = registering_plugin();
  for (auto& s : stages_) {
    if (s.name == info.name) {
      s = std::move(info);
      return;
    }
  }
  stages_.push_back(std::move(info));
}

std::string StageRegistry::plugin_of(const std::string& name) const {
  const auto it = plugins_.find(name);
  return it == plugins_.end() ? std::string() : it->second;
}

StagePtr StageRegistry::create(const std::string& name) const {
  for (const auto& s : stages_) {
    if (s.name == name) return s.create();
  }
  return nullptr;
}

FrameSetStageRegistry& FrameSetStageRegistry::instance() {
  static FrameSetStageRegistry registry;
  return registry;
}

void FrameSetStageRegistry::add(FrameSetStageInfo info) {
  plugins_[info.name] = registering_plugin();
  for (auto& s : stages_) {
    if (s.name == info.name) {
      s = std::move(info);
      return;
    }
  }
  stages_.push_back(std::move(info));
}

std::string FrameSetStageRegistry::plugin_of(const std::string& name) const {
  const auto it = plugins_.find(name);
  return it == plugins_.end() ? std::string() : it->second;
}

FrameSetStagePtr FrameSetStageRegistry::create(const std::string& name) const {
  for (const auto& s : stages_) {
    if (s.name == name) return s.create();
  }
  return nullptr;
}

void Pipeline::add(StagePtr stage) {
  if (stage) stages_.push_back(std::move(stage));
}

std::vector<Stage*> Pipeline::stages() const {
  std::vector<Stage*> out;
  out.reserve(stages_.size());
  for (const auto& s : stages_) out.push_back(s.get());
  return out;
}

void Pipeline::reorder(const std::vector<int>& order) {
  if (order.size() != stages_.size()) throw std::logic_error("Pipeline::reorder: not one place per stage");
  std::vector<StagePtr> next;
  next.reserve(stages_.size());
  for (int i : order) next.push_back(std::move(stages_.at(static_cast<std::size_t>(i))));
  stages_ = std::move(next);
}

void Pipeline::reset() {
  for (auto& s : stages_) s->reset();
}

void Pipeline::process(ViewContext& v) {
  for (auto& s : stages_) s->process(v);
}

}  // namespace oi
