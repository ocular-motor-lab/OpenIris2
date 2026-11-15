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
}

void PastSamples::clear() {
  for (auto& r : ring_) r.reset();
  next_ = 0;
  size_ = 0;
}

const SampleBlock& PastSamples::at(std::size_t k) const {
  const std::size_t n = ring_.size();
  return *ring_[(next_ + n - 1 - k) % n];
}

Past::Past(const PastSamples* samples, double seconds, double now, double period) : samples_(samples), seconds_(seconds) {
  if (!samples || seconds <= 0 || samples->size() == 0) return;
  const int n = static_cast<int>(samples->size());
  if (!std::isfinite(now) || !std::isfinite(sample_time(samples->at(0).info))) {
    // No times: as many samples as fit in the window at the nominal period.
    const int fit = period > 0 ? static_cast<int>(std::floor(seconds / period + 1e-9)) : n;
    count_ = std::min(n, fit);
    return;
  }
  // The samples are in time order (newest first): the last one within the window, by bisection.
  // A small tolerance keeps a sample exactly one window old in, whatever the clock's rounding.
  const double oldest = now - seconds - 1e-6;
  int lo = 0;  // samples [0, lo) are within
  int hi = n;
  while (lo < hi) {
    const int mid = (lo + hi) / 2;
    const double t = sample_time(samples->at(static_cast<std::size_t>(mid)).info);
    if (std::isfinite(t) && t >= oldest) {
      lo = mid + 1;
    } else {
      hi = mid;
    }
  }
  count_ = lo;
}

}  // namespace oi
