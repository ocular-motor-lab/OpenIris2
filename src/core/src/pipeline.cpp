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
    case Status::CutShort: return "cut_short";
  }
  return "failed";
}

StageRegistry& StageRegistry::instance() {
  static StageRegistry registry;
  return registry;
}

StagePtr StageRegistry::create(const std::string& name) const {
  const auto s = find(name);
  return s ? s->create() : nullptr;
}

FrameSetStageRegistry& FrameSetStageRegistry::instance() {
  static FrameSetStageRegistry registry;
  return registry;
}

FrameSetStagePtr FrameSetStageRegistry::create(const std::string& name) const {
  const auto s = find(name);
  return s ? s->create() : nullptr;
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
  const std::size_t live = ahead_from();
  for (std::size_t i = 0; i < live; ++i) stages_[i]->reset();
}

void Pipeline::reset_all() {
  for (auto& s : stages_) s->reset();
}

StepImage& ViewContext::write(const ImageOut& out) const {
  // A step run alone (tests): room of its own on this thread.
  thread_local StepImages alone;
  return (images ? *images : alone).write(out.def());
}

const StepImage* ViewContext::get(const ImageIn& in) const {
  return images ? images->get(in.def()).get() : nullptr;
}

void Pipeline::process(ViewContext& v) {
  v.images = &images_;
  images_.begin_frame();
  const std::size_t live = ahead_from();  // those that read ahead run later, off the live path
  for (std::size_t i = 0; i < live; ++i) {
    // Each step sees the past only as far back as it declared.
    const double window = i < windows_.size() ? windows_[i] : 0.0;
    v.past = window > 0 && v.past_samples ? Past(v.past_samples, window, v.now, v.period) : Past{};
    stages_[i]->process(v);
  }
}

}  // namespace oi
