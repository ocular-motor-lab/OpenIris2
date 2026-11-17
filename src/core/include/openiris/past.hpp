// The windows of time a step reads (PLUGINS-SPEC 23.3): the samples before this one (the past) and
// after it (a lookahead), kept by the core for the steps that declared how far they read
// (Declarations::reads_past, reads_ahead), and handed to each step only as far as it declared.
//
//   declare      d.reads_past(2000, "the eye's corners: the median of the last 2 s")
//                d.reads_ahead(20, "zero phase: as far ahead as back")
//   Start        the core keeps the longest window any step declared, in a ring sized here (no
//                allocation while running), and room for those samples in the sample pool
//   every frame  a step reads v.past: v.past.at(1) the previous sample, … v.past.at(v.past.count())
//                the oldest within its window; and v.ahead: v.ahead.at(1) the next sample, …; its
//                own outputs through its Out handles, its inputs through its In handles
//                (SampleBlock::get)
//   a jump       a seek, a file looping: the window is emptied, as the steps are reset
//
// A step of one frame reads no window. One that reads only the past runs on the live path, as
// before; one that reads ahead runs beside it, that far behind the newest frame set (lookahead.hpp).
//
// The samples are the live path's own (shared, read-only once processed): keeping them costs a
// reference each, nothing copied.
#pragma once

#include <cstddef>
#include <cstdint>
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
  /// Every place taken: the oldest goes with the next push.
  [[nodiscard]] bool full() const { return !ring_.empty() && size_ == ring_.size(); }
  /// How many were pushed since it was last emptied: the next push is number pushed().
  [[nodiscard]] std::uint64_t pushed() const { return pushed_; }
  /// The k-th most recent: 0 the last one pushed. k < size().
  [[nodiscard]] const SampleBlock& at(std::size_t k) const;
  /// The same, as the shared reference kept.
  [[nodiscard]] const SampleRef& ref(std::size_t k) const;

 private:
  std::vector<SampleRef> ring_;
  std::size_t next_ = 0;  // where the next one goes
  std::size_t size_ = 0;
  std::uint64_t pushed_ = 0;
};

/// What a step sees of the past while it processes a frame: the samples before this one, back as
/// far as it declared. Empty for a step that declared none.
class Past {
 public:
  Past() = default;
  /// The samples of `samples` within `seconds` before `now` (sample_time), from samples.at(first) on
  /// (0: the newest, the live path's previous sample; a step that reads ahead is further back).
  /// When the samples have no times, as many as fit at `period` seconds each.
  Past(const PastSamples* samples, double seconds, double now, double period, std::size_t first = 0);
  /// How many earlier samples there are within the window.
  [[nodiscard]] int count() const { return count_; }
  /// The k-th earlier sample: 1 the previous one, count() the oldest within the window; nullptr
  /// outside 1 to count().
  [[nodiscard]] const SampleBlock* at(int k) const {
    return k >= 1 && k <= count_ ? &samples_->at(first_ + static_cast<std::size_t>(k - 1)) : nullptr;
  }
  /// The window the step declared (s).
  [[nodiscard]] double seconds() const { return seconds_; }
  /// The samples stop before the window does: tracking started, or the samples jumped (a seek), less
  /// than a window ago (by more than half a frame period).
  [[nodiscard]] bool cut() const { return cut_; }

 private:
  const PastSamples* samples_ = nullptr;
  std::size_t first_ = 0;
  double seconds_ = 0.0;
  int count_ = 0;
  bool cut_ = false;
};

/// What a step that reads ahead (Declarations::reads_ahead) sees after the sample it processes: the
/// samples after this one, as far ahead as it declared. The core runs it only once they're there,
/// or once no more will come (the end of a recording, a seek): then the window is cut short.
class Ahead {
 public:
  Ahead() = default;
  /// The samples of `samples` within `seconds` after `now`, the sample at samples.at(here) (newer
  /// ones have smaller places). `ended`: no samples will come after the newest (the end, or a jump
  /// next). Without times, as many as fit at `period` seconds each.
  Ahead(const PastSamples* samples, double seconds, double now, double period, std::size_t here, bool ended);
  /// How many later samples there are within the window.
  [[nodiscard]] int count() const { return count_; }
  /// The k-th later sample: 1 the next one, count() the furthest within the window; nullptr outside
  /// 1 to count().
  [[nodiscard]] const SampleBlock* at(int k) const {
    return k >= 1 && k <= count_ ? &samples_->at(here_ - static_cast<std::size_t>(k)) : nullptr;
  }
  /// The lookahead the step declared, or the longer one used when reprocessing (s).
  [[nodiscard]] double seconds() const { return seconds_; }
  /// The samples stop before the window does (by more than half a frame period): a recording's end,
  /// or a seek. The step says so in its outputs' status (Status::CutShort).
  [[nodiscard]] bool cut() const { return cut_; }

 private:
  const PastSamples* samples_ = nullptr;
  std::size_t here_ = 0;
  double seconds_ = 0.0;
  int count_ = 0;
  bool cut_ = false;
};

}  // namespace oi
