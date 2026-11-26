#include "openiris/debug_image.hpp"

#include <limits>
#include <utility>

namespace oi {

namespace {
constexpr double kNever = -std::numeric_limits<double>::infinity();
}  // namespace

DebugImages::DebugImages(Clock clock) : clock_(clock) {}

int DebugImages::add(int view, std::string step, DebugImageDef def) {
  auto s = std::make_unique<Slot>();
  s->view = view;
  s->step = std::move(step);
  s->def = std::move(def);
  s->asked.store(kNever, std::memory_order_relaxed);
  slots_.push_back(std::move(s));
  return static_cast<int>(slots_.size()) - 1;
}

DebugImage* DebugImages::take(int slot) {
  Slot& s = *slots_[static_cast<std::size_t>(slot)];
  const double asked = s.asked.load(std::memory_order_relaxed);
  if (asked == kNever) return nullptr;  // nobody looks: no clock read
  if (clock_() - asked > kLookedWithin) {
    // Not lately: from now on one read again. A look in between is lost for one frame, no more.
    s.asked.store(kNever, std::memory_order_relaxed);
    return nullptr;
  }
  // Last frame's buffer, unless the interface still holds it (it was the newest): then another.
  if (!s.writing || s.writing.use_count() > 1) s.writing = std::make_shared<DebugImage>();
  s.writing->made = false;
  s.taken = true;
  return s.writing.get();
}

void DebugImages::publish(int slot, std::uint64_t frame_number) {
  Slot& s = *slots_[static_cast<std::size_t>(slot)];
  if (!s.taken) return;
  s.taken = false;
  if (!s.writing->made) return;
  s.writing->frame_number = frame_number;
  s.writing->serial = ++s.made;
  std::lock_guard lock(s.mutex);
  std::swap(s.newest, s.writing);  // the old newest is written next, unless it's held
}

std::shared_ptr<const DebugImage> DebugImages::look(int view, const std::string& step, const std::string& id) {
  for (const auto& p : slots_) {
    Slot& s = *p;
    if (s.view != view || s.step != step || s.def.id != id) continue;
    s.asked.store(clock_(), std::memory_order_relaxed);
    std::lock_guard lock(s.mutex);
    return s.newest;
  }
  return nullptr;
}

void DebugImages::forget() {
  for (const auto& s : slots_) s->asked.store(kNever, std::memory_order_relaxed);
}

}  // namespace oi
