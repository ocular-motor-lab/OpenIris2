#include "openiris/pipeline.hpp"

#include <stdexcept>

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

const char* to_string(Slot slot) {
  switch (slot) {
    case Slot::PupilApprox: return "pupil_approx";
    case Slot::EyelidsMask: return "eyelids";
    case Slot::Glints: return "glints";
    case Slot::Pupil: return "pupil";
    case Slot::Iris: return "iris";
    case Slot::Torsion: return "torsion";
    case Slot::Extras: return "extras";
  }
  return "extras";
}

std::string slot_prefix(Slot slot) { return std::string("pipeline.") + to_string(slot) + "."; }

StageRegistry& StageRegistry::instance() {
  static StageRegistry registry;
  return registry;
}

void StageRegistry::add(StageInfo info) {
  for (auto& s : stages_) {
    if (s.name == info.name) {
      s = std::move(info);
      return;
    }
  }
  stages_.push_back(std::move(info));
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
  for (auto& s : stages_) {
    if (s.name == info.name) {
      s = std::move(info);
      return;
    }
  }
  stages_.push_back(std::move(info));
}

FrameSetStagePtr FrameSetStageRegistry::create(const std::string& name) const {
  for (const auto& s : stages_) {
    if (s.name == name) return s.create();
  }
  return nullptr;
}

void Pipeline::set(StagePtr stage) {
  if (!stage) return;
  if (stage->slot() == Slot::Extras) {
    extras_.push_back(std::move(stage));
  } else {
    slots_[static_cast<std::size_t>(stage->slot())] = std::move(stage);
  }
}

void Pipeline::clear(Slot slot) {
  if (slot == Slot::Extras) {
    extras_.clear();
  } else {
    slots_[static_cast<std::size_t>(slot)].reset();
  }
}

void Pipeline::declare_settings(Settings& settings) {
  for (auto& s : slots_) {
    if (s) s->declare_settings(settings, slot_prefix(s->slot()));
  }
  for (auto& s : extras_) s->declare_settings(settings, "pipeline.extras." + s->name() + ".");
}

void Pipeline::process(const EyeImage& image, const SettingsSnapshot& settings, EyeResult& result) {
  for (auto& s : slots_) {
    if (s) s->process(image, settings, result);
  }
  for (auto& s : extras_) s->process(image, settings, result);
}

}  // namespace oi
