// The window of the past (PLUGINS-SPEC 23.3): the samples before this one, kept by the core for the
// steps that declared how far back they read (Declarations::reads_past), and handed to each step
// only as far as it declared.
//
//   declare      d.reads_past(2000, "the eye's corners: the median of the last 2 s")
//   Start        the core keeps the longest window any step declared, in a ring sized here (no
//                allocation while running), and room for those samples in the sample pool
//   every frame  a step reads v.past: v.past.at(1) the previous sample, … v.past.at(v.past.count())
//                the oldest within its window; its own outputs through its Out handles, its inputs
//                through its In handles (SampleBlock::get)
//   a jump       a seek, a file looping: the window is emptied, as the steps are reset
//
// The samples are the live path's own (shared, read-only once processed): keeping them costs a
// reference each, nothing copied.
#pragma once

#include <cstddef>
#include <vector>

#include "openiris/output_store.hpp"

namespace oi {

/// When a sample was taken: the camera's clock, or when its frames arrived when the camera has none.
[[nodiscard]] double sample_time(const SampleInfo& info);

/// The last samples processed, newest first. Written by the live thread between frames, read by
/// the steps while a frame is processed: never both at once.
class PastSamples {
 public:
  /// Room for `capacity` samples, allocated here (0: none kept). Empties it.
  void reserve(std::size_t capacity);
  [[nodiscard]] std::size_t capacity() const { return ring_.size(); }
  /// A sample just processed: kept, the oldest let go when full. One of another layout than those
  /// kept (the profile changed) empties it first.
  void push(const SampleRef& sample);
  /// Lets go of every sample: a jump, or tracking stops.
  void clear();
  [[nodiscard]] std::size_t size() const { return size_; }
  /// The k-th most recent: 0 the last one pushed. k < size().
  [[nodiscard]] const SampleBlock& at(std::size_t k) const;

 private:
  std::vector<SampleRef> ring_;
  std::size_t next_ = 0;  // where the next one goes
  std::size_t size_ = 0;
};

/// What a step sees of the past while it processes a frame: the samples before this one, back as
/// far as it declared. Empty for a step that declared none.
class Past {
 public:
  Past() = default;
  /// The samples of `samples` within `seconds` before `now` (sample_time). When the samples have no
  /// times, as many as fit at `period` seconds each.
  Past(const PastSamples* samples, double seconds, double now, double period);
  /// How many earlier samples there are within the window.
  [[nodiscard]] int count() const { return count_; }
  /// The k-th earlier sample: 1 the previous one, count() the oldest within the window; nullptr
  /// outside 1 to count().
  [[nodiscard]] const SampleBlock* at(int k) const {
    return k >= 1 && k <= count_ ? &samples_->at(static_cast<std::size_t>(k - 1)) : nullptr;
  }
  /// The window the step declared (s).
  [[nodiscard]] double seconds() const { return seconds_; }

 private:
  const PastSamples* samples_ = nullptr;
  double seconds_ = 0.0;
  int count_ = 0;
};

}  // namespace oi
