#include "openiris/lookahead.hpp"

#include <algorithm>
#include <cmath>

#include "openiris/clock.hpp"

namespace oi {

void Lookaheads::configure(std::vector<AheadStep> steps, std::size_t capacity, double period) {
  steps_ = std::move(steps);
  next_.assign(steps_.size(), 0);
  std::size_t views = 1;
  for (const auto& s : steps_) views = std::max(views, s.views.size());
  timing_.assign(views, kNaN);
  ring_.reserve(steps_.empty() ? 0 : std::max<std::size_t>(capacity, 2));
  period_ = period;
  seq_.store(0, std::memory_order_relaxed);
  delivered_.store(0, std::memory_order_relaxed);
  std::lock_guard lock(consumers_mutex_);
  for (auto& c : consumers_) c.next = 0;
}

std::uint64_t Lookaheads::all() const {
  std::uint64_t mask = 0;
  for (const auto& s : steps_) mask |= std::uint64_t{1} << static_cast<unsigned>(s.ahead);
  return mask;
}

int Lookaheads::add(std::uint64_t mask, Deliver deliver) {
  std::lock_guard lock(consumers_mutex_);
  Consumer c;
  c.id = next_id_++;
  c.mask = mask;
  c.deliver = std::move(deliver);
  c.next = seq_.load(std::memory_order_relaxed);
  consumers_.push_back(std::move(c));
  return consumers_.back().id;
}

void Lookaheads::remove(int id) {
  std::lock_guard lock(consumers_mutex_);  // not while a sample is being handed on
  std::erase_if(consumers_, [id](const Consumer& c) { return c.id == id; });
}

bool Lookaheads::place_of(std::uint64_t seq, std::size_t& place) const {
  const std::uint64_t n = seq_.load(std::memory_order_relaxed);
  if (seq >= n) return false;
  const std::uint64_t back = n - 1 - seq;
  if (back >= ring_.size()) return false;
  place = static_cast<std::size_t>(back);
  return true;
}

void Lookaheads::push(const SampleRef& sample, const SettingsSnapshot& settings, ModelStore* models) {
  if (steps_.empty() || !sample) return;
  if (sample->info.discontinuity && ring_.size() > 0) {
    // A jump (a seek, a file starting again): the samples before it have no more future, and the
    // windows fill again from here (PLUGINS-SPEC 23.4).
    advance(true, settings, models);
    ring_.clear();
    for (auto& s : steps_) {
      for (Stage* st : s.views) {
        if (st) st->reset();
      }
    }
  }
  if (ring_.full()) {
    // The oldest leaves with this push: whatever still waits on it is done with what there is. The
    // ring is sized for every step's past and delay, so this happens only with a camera much faster
    // than it said.
    const std::uint64_t oldest = seq_.load(std::memory_order_relaxed) - ring_.size();
    for (std::size_t j = 0; j < steps_.size(); ++j) {
      while (next_[j] <= oldest) {
        std::size_t place = 0;
        if (place_of(next_[j], place)) run(steps_[j], place, true, settings, models);
        ++next_[j];
      }
    }
    deliver();
  }
  ring_.push(sample);
  seq_.fetch_add(1, std::memory_order_relaxed);
  advance(false, settings, models);
}

void Lookaheads::flush(const SettingsSnapshot& settings, ModelStore* models) {
  if (steps_.empty()) return;
  advance(true, settings, models);
}

void Lookaheads::clear() {
  ring_.clear();
  const std::uint64_t n = seq_.load(std::memory_order_relaxed);
  for (auto& next : next_) next = n;
  std::lock_guard lock(consumers_mutex_);
  for (auto& c : consumers_) c.next = n;
}

std::uint64_t Lookaheads::delivered() const { return delivered_.load(std::memory_order_acquire); }

void Lookaheads::advance(bool ended, const SettingsSnapshot& settings, ModelStore* models) {
  const std::uint64_t n = seq_.load(std::memory_order_relaxed);
  if (n == 0 || ring_.size() == 0) {
    deliver();
    return;
  }
  const double newest = ring_.at(0).info.time;
  for (std::size_t j = 0; j < steps_.size(); ++j) {
    AheadStep& step = steps_[j];
    while (next_[j] < n) {
      std::size_t place = 0;
      if (!place_of(next_[j], place)) {  // gone already (it can't be, but never wait on it)
        ++next_[j];
        continue;
      }
      if (!ended) {
        // Its turn once the newest sample is a delay after it: then its lookahead is there, and so
        // are the outputs it reads of the steps that read ahead before it.
        const double t = ring_.at(place).info.time;
        const bool ready = std::isfinite(t) && std::isfinite(newest)
                               ? newest >= t + step.delay - 1e-6
                               : static_cast<double>(place) * period_ >= step.delay - 1e-9;
        if (!ready) break;
      }
      run(step, place, ended, settings, models);
      ++next_[j];
    }
  }
  deliver();
}

void Lookaheads::run(AheadStep& step, std::size_t place, bool ended, const SettingsSnapshot& settings, ModelStore* models) {
  const SampleRef& ref = ring_.ref(place);
  SampleBlock& b = *ref.writable();
  const SampleLayout& layout = b.layout();
  const double now = b.info.time;
  const int views = std::min(layout.view_count(), static_cast<int>(step.views.size()));
  if (step.timing) std::fill(timing_.begin(), timing_.end(), kNaN);
  for (int v = 0; v < views; ++v) {
    Stage* stage = step.views[static_cast<std::size_t>(v)];
    if (!stage) continue;
    // A copy: the sample's own record of the view is the live path's, read by its consumers.
    ViewInfo info = b.info.views[static_cast<std::size_t>(v)];
    if (!info.tracked) continue;
    // No image: the frames are gone (a step that reads ahead works on the samples).
    const EyeImage image{nullptr, layout.view_eye(v), info.region, info.corners};
    ViewContext context{image, v, settings, b, info, Models(models)};
    context.past_samples = &ring_;
    context.now = now;
    context.period = period_;
    context.past = step.past > 0 ? Past(&ring_, step.past, now, period_, place + 1) : Past{};
    context.ahead = Ahead(&ring_, step.lookahead, now, period_, place, ended);
    const double began = step.timing ? oi::now() : 0.0;
    stage->process(context);
    if (step.timing) timing_[static_cast<std::size_t>(v)] = oi::now() - began;
  }
  if (step.timing) step.timing->push(oi::now(), timing_.data());
  b.mark_ahead_done(step.ahead);
}

void Lookaheads::deliver() {
  std::lock_guard lock(consumers_mutex_);
  const std::uint64_t n = seq_.load(std::memory_order_relaxed);
  std::uint64_t least = n;
  for (auto& c : consumers_) {
    while (c.next < n) {
      std::size_t place = 0;
      if (!place_of(c.next, place)) {  // gone (it can't be: everything is handed on before it goes)
        ++c.next;
        continue;
      }
      const SampleRef& r = ring_.ref(place);
      if ((r->ahead_done() & c.mask) != c.mask) break;
      c.deliver(r);
      ++c.next;
    }
    least = std::min(least, c.next);
  }
  delivered_.store(least, std::memory_order_release);
}

}  // namespace oi
