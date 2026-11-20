#include "openiris/step_image.hpp"

namespace oi {

StepImagePool::StepImagePool() : free_(std::make_shared<Free>()) {}

std::shared_ptr<StepImage> StepImagePool::take() {
  std::unique_ptr<StepImage> image;
  {
    std::lock_guard lock(free_->mutex);
    if (!free_->images.empty()) {
      image = std::move(free_->images.back());
      free_->images.pop_back();
    }
  }
  if (!image) image = std::make_unique<StepImage>();
  // Back to this pool when the last holder lets go, wherever that is (the pool's list outlives it).
  std::weak_ptr<Free> home = free_;
  return {image.release(), [home](StepImage* p) {
            std::unique_ptr<StepImage> back(p);
            if (const auto free = home.lock()) {
              std::lock_guard lock(free->mutex);
              free->images.push_back(std::move(back));
            }
          }};
}

void StepImages::begin_frame() {
  for (auto& s : slots_) s.written = false;
}

StepImage& StepImages::write(const OutputDef* def) {
  Slot* slot = nullptr;
  for (auto& s : slots_) {
    if (s.def == def) slot = &s;
  }
  if (!slot) slot = &slots_.emplace_back(Slot{def, nullptr, false});
  if (!slot->image || slot->image.use_count() > 1) {
    // Held by what wanted last frame's (a procedure collecting it): a buffer of the same size, if
    // the pool has one, so writing it allocates nothing.
    auto fresh = pool_.take();
    if (slot->image) fresh->resize(slot->image->width, slot->image->height);
    slot->image = std::move(fresh);
  }
  slot->written = true;
  slot->image->status = Status::NotMeasured;
  return *slot->image;
}

std::shared_ptr<const StepImage> StepImages::get(const OutputDef* def) const {
  for (const auto& s : slots_) {
    if (s.def == def && s.written) return s.image;
  }
  return nullptr;
}

}  // namespace oi
