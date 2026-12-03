// How long each step takes (SPEC 17.3): every thread that runs steps writes what each took, frame by frame, into a ring of its own
// that anyone may read without a lock; the mean over the last seconds is read when asked (`pipeline.timing`), and over a recording
// when it stops (the sidecar's `summary.step_timing`). Always on: two clock reads per step, measured in tests/test_step_timing.cpp.
#pragma once

#include <atomic>
#include <cstdint>
#include <deque>
#include <memory>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "openiris/measures.hpp"

namespace oi {

/// What a ring holds for a stretch of records: per column, the seconds added up over the records where the column ran (it did not
/// where it was NaN: the right eye when only the left was tracked), and how many those were.
struct TimingSums {
  std::uint64_t records = 0;
  std::vector<double> sum;
  std::vector<std::uint64_t> ran;
  double first_time = kNaN;  ///< The time of the oldest record, in a window.
};

/// A history of records, each of `width` durations (seconds, NaN where a column did not run) at a time. One thread writes, in time
/// order; any thread reads, without a lock and without stopping the writer (a record read as it is overwritten, the oldest of a
/// window, may mix two: a mean over thousands does not notice). Allocated once; nothing allocates on the writer's side.
class TimingRing {
 public:
  TimingRing(std::size_t width, std::size_t capacity);
  [[nodiscard]] std::size_t width() const { return width_; }
  [[nodiscard]] std::size_t capacity() const { return capacity_; }

  /// The writer's thread only: a record made at `time` (the engine's clock, `now()`), `width()` durations.
  void push(double time, const double* seconds);

  /// The records made at `from` or later (scanning back from the newest, within what the ring keeps).
  [[nodiscard]] TimingSums window(double from) const;
  /// Everything pushed since the ring was made (a recording's mean is the difference of two of these).
  [[nodiscard]] TimingSums totals() const;
  /// The time of the newest record; NaN with none.
  [[nodiscard]] double newest() const;

 private:
  std::size_t width_;
  std::size_t capacity_;
  std::unique_ptr<std::atomic<double>[]> times_;
  std::unique_ptr<std::atomic<double>[]> values_;
  std::unique_ptr<std::atomic<double>[]> total_sum_;
  std::unique_ptr<std::atomic<std::uint64_t>[]> total_ran_;
  std::atomic<std::uint64_t> count_{0};
};

/// What one column of a ring is.
struct TimedColumn {
  /// The live path's: "process" (the whole frame set), "source", "frame_set", "eyes" (the slower eye's steps: the eyes run at the
  /// same time), "calibration", "other" (the rest of the loop: handing the right eye to its thread and waiting for it, locks, the
  /// frame set's views), and "eye" (one eye step on one view, inside "eyes"). Off the live path: "read_ahead", "analysis",
  /// "procedure" (a calibration's run, per sample).
  std::string kind;
  std::string step;  ///< The step's ID in the profile; empty for the loop's own parts.
  int view = -1;     ///< An eye step's view.
  std::string eye;   ///< "left" or "right", for a view.
};

/// One thread's ring and what its columns are.
struct TimingLane {
  std::string thread;  ///< "live", "read_ahead", "analysis".
  std::vector<TimedColumn> columns;
  TimingRing ring;
  TimingLane(std::string thread_name, std::vector<TimedColumn> cols, std::size_t capacity)
      : thread(std::move(thread_name)), columns(std::move(cols)), ring(columns.size(), capacity) {}
};

/// The rings of one run (made when tracking starts, replaced when the steps change), the first one the live thread's, the rest the
/// threads off the live path (a ring each: they run at other times than the live path's frames).
class StepTimings {
 public:
  /// `period` is the cameras' frame period (s), what the shares are of.
  explicit StepTimings(double period) : period_(period) {}
  StepTimings(const StepTimings&) = delete;
  StepTimings& operator=(const StepTimings&) = delete;

  /// A thread's ring. The first lane added is the live path's.
  TimingLane& add(std::string thread, std::vector<TimedColumn> columns, std::size_t capacity);
  [[nodiscard]] double period() const { return period_; }

  /// The mean of each step over the last `seconds` of the live path's records, as `pipeline.timing` gives it (ENGINE-SPEC 5.4):
  /// `frames`, `span_s`, `period_ms`, `live` {process_ms, share, parts[], eye_steps[]}, `off_path`[]. Nothing yet: `frames` 0.
  [[nodiscard]] nlohmann::json window(double seconds) const;
  /// The rings' totals now: a recording takes them when it starts.
  [[nodiscard]] std::vector<TimingSums> marks() const;
  /// The same, over everything since `marks`.
  [[nodiscard]] nlohmann::json since(const std::vector<TimingSums>& start) const;

 private:
  [[nodiscard]] nlohmann::json report(const std::vector<TimingSums>& sums) const;
  double period_;
  std::deque<TimingLane> lanes_;
};

}  // namespace oi
