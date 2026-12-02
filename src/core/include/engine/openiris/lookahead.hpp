// Steps that read ahead (PLUGINS-SPEC 23.3, 23.4): a lookahead is a delay.
//
//   declare      d.reads_ahead(20, "zero phase: as far ahead as back"), or reads_ahead_setting(path)
//   load         such a step runs after the live path (after the calibrations, so it may read gaze);
//                a step of the live path can't read its outputs (the load check refuses it)
//   Start        each one's delay: its own lookahead, plus the delay of any step that reads ahead
//                whose outputs it reads (a delay goes along connections)
//   every frame  the live path publishes the sample as now; on a thread of their own, the steps
//                that read ahead each process the sample that far behind the newest, with the
//                samples before and after it (ViewContext::past, ahead), and add their outputs to
//                the same sample, each marking it (SampleBlock::mark_ahead_done)
//   consumers    each gets the sample once the outputs it chose are there: published (the live
//                path's), then as each step that reads ahead adds its own; the others don't wait
//   the end      a recording's end, or a jump (a seek): the samples still waiting are processed
//                with what there is (the window cut short, Ahead::cut), and after a jump the
//                windows fill again
//
// Live and reprocessed, the same samples give the same windows, so the same numbers: a lookahead
// is a delay, not a mode (23.3). A step may declare a longer lookahead used only when
// reprocessing (23.7, decision 3); the recording's sidecar says which each output was made with.
#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

#include "openiris/past.hpp"
#include "openiris/pipeline.hpp"
#include "openiris/step_timing.hpp"

namespace oi {

class ModelStore;

/// One step that reads ahead, as tracking runs it.
struct AheadStep {
  std::string step;   ///< Its ID in the profile.
  int ahead = 0;      ///< Its place among the steps that read ahead: its bit in each sample.
  /// Its instance in each view's pipeline (nullptr where a view has none).
  std::vector<Stage*> views;
  double past = 0.0;   ///< How far back it reads (s).
  double lookahead = 0.0;  ///< How far ahead it reads (s): its own.
  /// How far behind the newest sample it runs (s): its lookahead plus the delay of the steps that
  /// read ahead whose outputs it reads.
  double delay = 0.0;
  /// Where it records how long it takes, a column per view (step_timing.hpp): the thread that runs it writes it. Null: not timed.
  TimingRing* timing = nullptr;
};

/// Runs the steps that read ahead over the samples the live path published, each at its delay, and
/// hands each sample on to the consumers waiting for those steps' outputs. One thread calls push(),
/// flush() and finish(); consumers may be added and removed from any thread.
class Lookaheads {
 public:
  /// A consumer: gets each sample, in order, once every step of `mask` (bit k: the k-th step that
  /// reads ahead) has added its outputs.
  using Deliver = std::function<void(const SampleRef&)>;

  /// For a run: the steps in the order they run, room for `capacity` samples (the longest past
  /// and delay any of them has, at the cameras' rate), and the nominal frame period (s), for
  /// samples without times. Empties it.
  void configure(std::vector<AheadStep> steps, std::size_t capacity, double period);
  [[nodiscard]] const std::vector<AheadStep>& steps() const { return steps_; }
  [[nodiscard]] bool empty() const { return steps_.empty(); }
  /// Every step's bit.
  [[nodiscard]] std::uint64_t all() const;

  /// Adds a consumer; it gets the samples pushed from now on. Returns its ID.
  int add(std::uint64_t mask, Deliver deliver);
  void remove(int id);

  /// A sample the live path published. A jump before it (SampleInfo::discontinuity) first ends the
  /// windows (flush) and resets the steps. Then each step processes what its delay allows.
  void push(const SampleRef& sample, const SettingsSnapshot& settings, ModelStore* models);
  /// Processes every sample still waiting, the windows cut short where the samples stop (the end of
  /// a recording, a jump), and hands them on.
  void flush(const SettingsSnapshot& settings, ModelStore* models);
  /// Lets go of every sample (tracking stops).
  void clear();
  /// The number of the newest sample every consumer has had (pushed counts from 1), or 0.
  [[nodiscard]] std::uint64_t delivered() const;
  /// The number of samples pushed in this run.
  [[nodiscard]] std::uint64_t pushed() const { return seq_.load(std::memory_order_relaxed); }

 private:
  struct Consumer {
    int id = 0;
    std::uint64_t mask = 0;
    Deliver deliver;
    std::uint64_t next = 0;  // the sample it gets next
  };
  /// The sample numbered `seq` (0 the first of this run): where it is in the ring, or false when
  /// it's no longer there.
  [[nodiscard]] bool place_of(std::uint64_t seq, std::size_t& place) const;
  void advance(bool ended, const SettingsSnapshot& settings, ModelStore* models);
  void run(AheadStep& step, std::size_t place, bool ended, const SettingsSnapshot& settings, ModelStore* models);
  void deliver();

  std::vector<AheadStep> steps_;
  std::vector<std::uint64_t> next_;  // per step: the sample it processes next
  std::vector<double> timing_;       // a step's record: its time on each view
  PastSamples ring_;
  double period_ = 0.0;
  std::atomic<std::uint64_t> seq_{0};  // samples pushed: the next one's number
  mutable std::mutex consumers_mutex_;
  std::vector<Consumer> consumers_;
  int next_id_ = 1;
  std::atomic<std::uint64_t> delivered_{0};
};

}  // namespace oi
