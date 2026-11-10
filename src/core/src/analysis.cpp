#include "openiris/analysis.hpp"

#include <array>
#include <cmath>
#include <deque>

#include "openiris/plugin_loader.hpp"

namespace oi {

AnalysisRegistry& AnalysisRegistry::instance() {
  static AnalysisRegistry r;
  return r;
}

void AnalysisRegistry::add(AnalysisInfo info) {
  registered_by_[info.name] = registering_plugin();
  for (auto& p : plugins_) {
    if (p.name == info.name) {
      p = std::move(info);
      return;
    }
  }
  plugins_.push_back(std::move(info));
}

std::string AnalysisRegistry::plugin_of(const std::string& name) const {
  const auto it = registered_by_.find(name);
  return it == registered_by_.end() ? std::string() : it->second;
}

AnalysisPluginPtr AnalysisRegistry::create(const std::string& name) const {
  for (const auto& p : plugins_) {
    if (p.name == name) return p.create();
  }
  return nullptr;
}

namespace {

/// What the core knows about an eye's view in a sample, or nullptr if the eye has no view.
const ViewInfo* view_of(const SampleBlock& s, int eye, int& view) {
  view = s.layout().view_of(static_cast<Eye>(eye));
  return view < 0 ? nullptr : &s.info.views[static_cast<std::size_t>(view)];
}

// Velocity-threshold saccade detection, per eye, causal.
//
// Speed is measured over a short window (about 3 ms) to tame noise while keeping latency low. A
// saccade starts when the speed exceeds the threshold and lasts until it falls back below it;
// shorter than the minimum duration, it's discarded (noise). The start event is sent at once (for
// saccade-contingent experiments), the end event with amplitude, duration and peak speed.
class SaccadeDetector : public AnalysisPlugin {
 public:
  [[nodiscard]] std::string name() const override { return "saccades.velocity"; }
  void declare(Declarations& d) override {
    d.describe("Saccades (velocity)",
               "Detects saccades from how fast the eye moves, live, so a stimulus program can react to them.",
               "Causal velocity threshold on the pupil center; the onset is walked back to where speed rose above the "
               "recent baseline. In pixels until calibration exists.");
    Settings& s = d.settings();
    threshold_ = Param<double>{s.declare_double("analysis.saccades.threshold", 300, 10, 100000, "px/s",
                                                "Speed above which the eye is in a saccade (pixels until calibration).")};
    min_duration_ = Param<double>{s.declare_double("analysis.saccades.min_duration", 0.006, 0, 0.1, "s",
                                                   "Shorter movements above the threshold are discarded as noise.")};
    window_ = Param<double>{s.declare_double("analysis.saccades.window", 0.003, 0.0005, 0.05, "s",
                                             "Time over which speed is measured.")};
    center_ = d.require<out::PupilCenter>("Per eye.");
    d.uses("samples", "Hardware timestamps.");
    d.emits("event/saccade_start", "Live.");
    d.emits("event/saccade_end", "With amplitude and peak speed.");
  }
  void reset() override { eyes_ = {}; }

  void process(const SampleBlock& s, const SettingsSnapshot& set, std::vector<AnalysisEvent>& out) override {
    for (int e = 0; e < kEyeCount; ++e) {
      int view = -1;
      const ViewInfo* vi = view_of(s, e, view);
      const auto c = vi ? s.get(center_, view) : Output<out::PupilCenter>{};
      EyeState& st = eyes_[static_cast<std::size_t>(e)];
      const double arrival = s.info.times.arrival;
      if (!vi || !vi->tracked || !c.good() || std::isnan(vi->hw_timestamp)) {
        // The pupil is lost: a saccade already announced ends here, saying so.
        end_early(e, st, arrival, s.info.frame_number, "lost", out);
        st.history.clear();
        st.speeds.clear();
        continue;
      }
      const double t = vi->hw_timestamp;  // camera clock: exact intervals
      if (!st.history.empty() && t < st.history.back().t) {
        // Time went back (a seek the core didn't mark): start afresh.
        end_early(e, st, arrival, s.info.frame_number, "interrupted", out);
        st.history.clear();
        st.speeds.clear();
      }
      st.last_t = t;
      const double cx = c->center.x, cy = c->center.y;
      st.history.push_back({t, cx, cy});
      const double window = set.get(window_);
      while (st.history.size() > 2 && st.history.front().t < t - window - 1e-9) st.history.pop_front();
      if (st.history.size() < 2) continue;
      const auto& a = st.history.front();
      const double dt = t - a.t;
      if (dt <= 0) continue;
      const double speed = std::hypot(cx - a.x, cy - a.y) / dt;
      st.speeds.push_back({t, speed, cx, cy});
      while (st.speeds.size() > 2 && st.speeds.front().t < t - 0.1) st.speeds.pop_front();
      const char* eye = to_string(static_cast<Eye>(e));
      if (!st.in_saccade && speed > set.get(threshold_)) {
        st.in_saccade = true;
        // The threshold is crossed partway in. The movement began where the speed last rose above
        // the baseline (the slowest speed in the last 100 ms: slow drift or pursuit) by a margin.
        // A fixed level would walk back into drifts or pursuit faster than it.
        double baseline = st.speeds.front().speed;
        for (const auto& sp : st.speeds) baseline = std::min(baseline, sp.speed);
        const double onset_level = baseline + 0.15 * set.get(threshold_);
        std::size_t k = st.speeds.size() - 1;
        while (k > 0 && st.speeds[k - 1].speed > onset_level) --k;
        const double window_back = std::max(0.0, set.get(window_) / 2.0);  // speed is centered half a window back
        st.start_t = st.speeds[k].t - window_back;
        st.start_x = st.speeds[k].x;
        st.start_y = st.speeds[k].y;
        st.peak = speed;
        st.announced = false;
        st.start_frame = s.info.frame_number;
      } else if (st.in_saccade) {
        st.peak = std::max(st.peak, speed);
        if (speed <= set.get(threshold_)) {
          st.in_saccade = false;
          const double duration = t - st.start_t;
          if (st.announced) {
            // When it ended: where the speed fell, centered half a window back like its onset.
            const double window_back = std::max(0.0, set.get(window_) / 2.0);
            out.push_back({arrival - window_back, s.info.frame_number, "saccade_end",
                           {{"eye", eye},
                            {"duration_s", duration},
                            {"amplitude_px", std::hypot(cx - st.start_x, cy - st.start_y)},
                            {"peak_speed_px_s", st.peak}}});
          }
        }
      }
      // Announce the start once it has lasted the minimum duration (still early in the saccade).
      if (st.in_saccade && !st.announced && t - st.start_t >= set.get(min_duration_)) {
        st.announced = true;
        // It happened at its onset: on the host clock, this sample's arrival less how long before
        // it the onset was on the camera's clock.
        out.push_back({arrival - (t - st.start_t), s.info.frame_number, "saccade_start",
                       {{"eye", eye}, {"onset_t", st.start_t}, {"speed_px_s", speed}}});
      }
    }
  }

  void close_spans(double time, std::uint64_t frame_number, std::vector<AnalysisEvent>& out) override {
    for (int e = 0; e < kEyeCount; ++e) end_early(e, eyes_[static_cast<std::size_t>(e)], time, frame_number, "interrupted", out);
  }

 private:
  struct Point {
    double t, x, y;
  };
  struct Speed {
    double t, speed, x, y;
  };
  struct EyeState {
    std::deque<Point> history;
    std::deque<Speed> speeds;  // the last 100 ms, to find a saccade's onset
    bool in_saccade = false;
    bool announced = false;
    double start_t = 0, start_x = 0, start_y = 0, peak = 0;
    double last_t = kNaN;  // camera clock of the last sample seen
    std::uint64_t start_frame = 0;
  };

  /// Ends a saccade cut short (the pupil lost, a jump, tracking stopped): an announced start always
  /// gets its end (PLUGINS-SPEC 3.9), with "ended" saying why and the duration seen.
  static void end_early(int e, EyeState& st, double time, std::uint64_t frame_number, const char* why,
                        std::vector<AnalysisEvent>& out) {
    if (st.in_saccade && st.announced) {
      out.push_back({time, frame_number, "saccade_end",
                     {{"eye", to_string(static_cast<Eye>(e))},
                      {"ended", why},
                      {"duration_s", st.last_t - st.start_t},
                      {"peak_speed_px_s", st.peak}}});
    }
    st.in_saccade = false;
    st.announced = false;
  }
  std::array<EyeState, kEyeCount> eyes_{};
  Param<double> threshold_;
  Param<double> min_duration_;
  Param<double> window_;
  In<out::PupilCenter> center_;
};

// Blink detection from the pupil's status, per eye, causal: the pupil lost for at least a minimum
// time is a blink (shorter losses are noise).
class BlinkDetector : public AnalysisPlugin {
 public:
  [[nodiscard]] std::string name() const override { return "blinks.status"; }
  void declare(Declarations& d) override {
    d.describe("Blinks (pupil lost)", "Detects blinks from the pupil disappearing for a short while.",
               "Causal: a blink is a run of samples whose pupil status isn't good, between a minimum and a maximum "
               "duration.");
    Settings& s = d.settings();
    min_duration_ = Param<double>{s.declare_double("analysis.blinks.min_duration", 0.02, 0, 2, "s",
                                                   "The pupil must be lost this long to count as a blink.")};
    max_duration_ = Param<double>{s.declare_double("analysis.blinks.max_duration", 1.0, 0.05, 10, "s",
                                                   "Longer losses aren't reported as blinks.")};
    center_ = d.require<out::PupilCenter>("Its status, per eye.");
    d.emits("event/blink_start");
    d.emits("event/blink_end");
  }
  void reset() override { eyes_ = {}; }

  void process(const SampleBlock& s, const SettingsSnapshot& set, std::vector<AnalysisEvent>& out) override {
    for (int e = 0; e < kEyeCount; ++e) {
      int view = -1;
      const ViewInfo* vi = view_of(s, e, view);
      if (!vi || !vi->tracked) continue;
      EyeState& st = eyes_[static_cast<std::size_t>(e)];
      const double t = vi->hw_timestamp;
      const char* eye = to_string(static_cast<Eye>(e));
      const bool lost = !s.get(center_, view).good();
      const double arrival = s.info.times.arrival;
      st.last_t = t;
      if (lost && !st.lost) {
        st.lost = true;
        st.since = t;
        st.announced = false;
        st.ended = false;
      } else if (lost && st.lost && !st.announced && t - st.since >= set.get(min_duration_)) {
        st.announced = true;
        // It began when the pupil was lost: dated back on the host clock.
        out.push_back({arrival - (t - st.since), s.info.frame_number, "blink_start", {{"eye", eye}, {"onset_t", st.since}}});
      } else if (lost && st.announced && !st.ended && t - st.since > set.get(max_duration_)) {
        // Too long for a blink (the pupil is lost for another reason): end it now, saying so.
        st.ended = true;
        out.push_back({arrival, s.info.frame_number, "blink_end", {{"eye", eye}, {"duration_s", t - st.since}, {"ended", "too_long"}}});
      } else if (!lost && st.lost) {
        st.lost = false;
        const double duration = t - st.since;
        if (st.announced && !st.ended) {
          out.push_back({arrival, s.info.frame_number, "blink_end", {{"eye", eye}, {"duration_s", duration}}});
        }
      }
    }
  }

  void close_spans(double time, std::uint64_t frame_number, std::vector<AnalysisEvent>& out) override {
    for (int e = 0; e < kEyeCount; ++e) {
      EyeState& st = eyes_[static_cast<std::size_t>(e)];
      if (st.lost && st.announced && !st.ended) {
        out.push_back({time, frame_number, "blink_end",
                       {{"eye", to_string(static_cast<Eye>(e))}, {"duration_s", st.last_t - st.since}, {"ended", "interrupted"}}});
      }
      st.ended = true;
    }
  }

 private:
  struct EyeState {
    bool lost = false;
    bool announced = false;
    bool ended = false;  // the end was sent before the pupil came back (too long, interrupted)
    double since = 0;
    double last_t = kNaN;
  };
  std::array<EyeState, kEyeCount> eyes_{};
  Param<double> min_duration_;
  Param<double> max_duration_;
  In<out::PupilCenter> center_;
};

}  // namespace

void register_builtin_analysis() {
  static bool done = false;
  if (done) return;
  done = true;
  auto& r = AnalysisRegistry::instance();
  r.add({"saccades.velocity", "Velocity-threshold saccade detection (start, end, amplitude, peak speed).",
         [] { return std::make_unique<SaccadeDetector>(); }});
  r.add({"blinks.status", "Blinks from the pupil being lost for a while.", [] { return std::make_unique<BlinkDetector>(); }});
}

std::vector<PluginDeclaration> declare_analysis(std::vector<AnalysisPluginPtr>& plugins, Settings& settings,
                                                int first_producer) {
  std::vector<PluginDeclaration> out;
  for (auto& p : plugins) {
    Declarations d(settings, "analysis." + p->name() + ".", p->name(), first_producer + static_cast<int>(out.size()), true);
    p->declare(d);
    out.push_back(d.take());
  }
  return out;
}

std::vector<AnalysisEvent> run_analysis(const std::vector<const SampleBlock*>& samples,
                                        std::vector<AnalysisPluginPtr>& plugins, Settings& settings) {
  for (auto& p : plugins) p->reset();
  const auto snap = settings.snapshot();
  std::vector<AnalysisEvent> out;
  for (const SampleBlock* s : samples) {
    for (auto& p : plugins) p->process(*s, *snap, out);
  }
  return out;
}

}  // namespace oi
