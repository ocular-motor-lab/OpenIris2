#include "openiris/past.hpp"

#include <algorithm>
#include <cmath>

namespace oi {

double sample_time(const SampleInfo& info) {
  return std::isfinite(info.hw_timestamp) ? info.hw_timestamp : info.times.arrival;
}

void PastSamples::reserve(std::size_t capacity) {
  clear();
  ring_ = std::vector<SampleRef>(capacity);
}

void PastSamples::push(const SampleRef& sample) {
  if (ring_.empty() || !sample) return;
  if (size_ > 0 && at(0).layout_ptr() != sample->layout_ptr()) clear();
  ring_[next_] = sample;  // lets go of the oldest when full
  next_ = (next_ + 1) % ring_.size();
  if (size_ < ring_.size()) ++size_;
  ++pushed_;
}

void PastSamples::clear() {
  for (auto& r : ring_) r.reset();
  next_ = 0;
  size_ = 0;
  pushed_ = 0;
}

const SampleBlock& PastSamples::at(std::size_t k) const {
  const std::size_t n = ring_.size();
  return *ring_[(next_ + n - 1 - k) % n];
}

const SampleRef& PastSamples::ref(std::size_t k) const {
  const std::size_t n = ring_.size();
  return ring_[(next_ + n - 1 - k) % n];
}

namespace {
// A small tolerance keeps a sample exactly one window away in, whatever the clock's rounding.
constexpr double kTolerance = 1e-6;
}  // namespace

Past::Past(const PastSamples* samples, double seconds, double now, double period, std::size_t first)
    : samples_(samples), first_(first), seconds_(seconds) {
  if (!samples || seconds <= 0) return;
  const std::size_t size = samples->size();
  const int n = size > first ? static_cast<int>(size - first) : 0;  // the samples before this one
  // Whether the samples stop before the window does: those kept are everything since the last jump
  // unless the ring is full.
  const bool all_kept = !samples->full();
  if (n == 0) {
    cut_ = all_kept;
    return;
  }
  if (!std::isfinite(now) || !std::isfinite(sample_time(samples->at(first).info))) {
    // No times: as many samples as fit in the window at the nominal period.
    const int fit = period > 0 ? static_cast<int>(std::floor(seconds / period + 1e-9)) : n;
    count_ = std::min(n, fit);
    cut_ = all_kept && count_ < fit;
    return;
  }
  // The samples are in time order (newest first): the last one within the window, by bisection.
  const double oldest = now - seconds - kTolerance;
  int lo = 0;  // samples [first, first + lo) are within
  int hi = n;
  while (lo < hi) {
    const int mid = (lo + hi) / 2;
    const double t = sample_time(samples->at(first + static_cast<std::size_t>(mid)).info);
    if (std::isfinite(t) && t >= oldest) {
      lo = mid + 1;
    } else {
      hi = mid;
    }
  }
  count_ = lo;
  if (all_kept && count_ == n) {
    const double reached = now - sample_time(samples->at(first + static_cast<std::size_t>(n - 1)).info);
    cut_ = reached < seconds - 0.5 * period;
  }
}

Ahead::Ahead(const PastSamples* samples, double seconds, double now, double period, std::size_t here, bool ended)
    : samples_(samples), here_(here), seconds_(seconds) {
  if (!samples || seconds <= 0 || here >= samples->size()) return;
  const int n = static_cast<int>(here);  // the samples after this one: places here - 1 down to 0
  if (!std::isfinite(now) || (n > 0 && !std::isfinite(sample_time(samples->at(0).info)))) {
    const int fit = period > 0 ? static_cast<int>(std::floor(seconds / period + 1e-9)) : n;
    count_ = std::min(n, fit);
    cut_ = ended && count_ < fit;
    return;
  }
  // Newer samples have smaller places: the furthest one within the window, by bisection.
  const double furthest = now + seconds + kTolerance;
  int lo = 0;  // samples here - 1 … here - lo are within
  int hi = n;
  while (lo < hi) {
    const int mid = (lo + hi) / 2;
    const double t = sample_time(samples->at(here - 1 - static_cast<std::size_t>(mid)).info);
    if (std::isfinite(t) && t <= furthest) {
      lo = mid + 1;
    } else {
      hi = mid;
    }
  }
  count_ = lo;
  if (ended && count_ == n) {
    const double reached = n > 0 ? sample_time(samples->at(0).info) - now : 0.0;
    cut_ = reached < seconds - 0.5 * period;
  }
}

}  // namespace oi
