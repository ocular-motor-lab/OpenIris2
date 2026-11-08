#include "openiris/plugin_catalog.hpp"
#include "openiris/analysis.hpp"

#include <array>
#include <cmath>
#include <deque>

namespace oi {

AnalysisRegistry& AnalysisRegistry::instance() {
  static AnalysisRegistry r;
  return r;
}

void AnalysisRegistry::add(AnalysisInfo info) {
  for (auto& p : plugins_) {
    if (p.name == info.name) {
      p = std::move(info);
      return;
    }
  }
  plugins_.push_back(std::move(info));
}

AnalysisPluginPtr AnalysisRegistry::create(const std::string& name) const {
  for (const auto& p : plugins_) {
    if (p.name == name) return p.create();
  }
  return nullptr;
}

namespace {

// Velocity-threshold saccade detection, per eye, causal.
//
// Speed is measured over a short window (about 3 ms) to tame noise while keeping latency low. A
// saccade starts when the speed exceeds the threshold and lasts until it falls back below it;
// shorter than the minimum duration, it's discarded (noise). The start event is sent at once (for
// saccade-contingent experiments), the end event with amplitude, duration and peak speed.
class SaccadeDetector : public AnalysisPlugin {
 public:
  [[nodiscard]] std::string name() const override { return "saccades.velocity"; }
  void declare_settings(Settings& s, const std::string&) override {
    threshold_ = Param<double>{s.declare_double("analysis.saccades.threshold", 300, 10, 100000, "px/s",
                                                "Speed above which the eye is in a saccade (pixels until calibration).")};
    min_duration_ = Param<double>{s.declare_double("analysis.saccades.min_duration", 0.006, 0, 0.1, "s",
                                                   "Shorter movements above the threshold are discarded as noise.")};
    window_ = Param<double>{s.declare_double("analysis.saccades.window", 0.003, 0.0005, 0.05, "s",
                                             "Time over which speed is measured.")};
  }
  void reset() override { eyes_ = {}; }

  void process(const Sample& s, const SettingsSnapshot& set, std::vector<AnalysisEvent>& out) override {
    for (int e = 0; e < kEyeCount; ++e) {
      const EyeResult& r = s.eyes[static_cast<std::size_t>(e)];
      EyeState& st = eyes_[static_cast<std::size_t>(e)];
      if (!r.tracked || !r.pupil.good() || std::isnan(r.hw_timestamp)) {
        st.history.clear();
        st.speeds.clear();
        st.in_saccade = false;
        continue;
      }
      const double t = r.hw_timestamp;  // camera clock: exact intervals
      st.history.push_back({t, r.pupil.cx, r.pupil.cy});
      const double window = set.get(window_);
      while (st.history.size() > 2 && st.history.front().t < t - window - 1e-9) st.history.pop_front();
      if (st.history.size() < 2) continue;
      const auto& a = st.history.front();
      const double dt = t - a.t;
      if (dt <= 0) continue;
      const double speed = std::hypot(r.pupil.cx - a.x, r.pupil.cy - a.y) / dt;
      st.speeds.push_back({t, speed, r.pupil.cx, r.pupil.cy});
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
        st.start_frame = s.frame_number;
      } else if (st.in_saccade) {
        st.peak = std::max(st.peak, speed);
        if (speed <= set.get(threshold_)) {
          st.in_saccade = false;
          const double duration = t - st.start_t;
          if (st.announced) {
            out.push_back({s.times.arrival, s.frame_number, "saccade_end",
                           {{"eye", eye},
                            {"duration_s", duration},
                            {"amplitude_px", std::hypot(r.pupil.cx - st.start_x, r.pupil.cy - st.start_y)},
                            {"peak_speed_px_s", st.peak}}});
          }
        }
      }
      // Announce the start once it has lasted the minimum duration (still early in the saccade).
      if (st.in_saccade && !st.announced && t - st.start_t >= set.get(min_duration_)) {
        st.announced = true;
        out.push_back({s.times.arrival, s.frame_number, "saccade_start",
                       {{"eye", eye}, {"onset_t", st.start_t}, {"speed_px_s", speed}}});
      }
    }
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
    std::uint64_t start_frame = 0;
  };
  std::array<EyeState, kEyeCount> eyes_{};
  Param<double> threshold_;
  Param<double> min_duration_;
  Param<double> window_;
};

// Blink detection from the pupil's status, per eye, causal: the pupil lost for at least a minimum
// time is a blink (shorter losses are noise).
class BlinkDetector : public AnalysisPlugin {
 public:
  [[nodiscard]] std::string name() const override { return "blinks.status"; }
  void declare_settings(Settings& s, const std::string&) override {
    min_duration_ = Param<double>{s.declare_double("analysis.blinks.min_duration", 0.02, 0, 2, "s",
                                                   "The pupil must be lost this long to count as a blink.")};
    max_duration_ = Param<double>{s.declare_double("analysis.blinks.max_duration", 1.0, 0.05, 10, "s",
                                                   "Longer losses aren't reported as blinks.")};
  }
  void reset() override { eyes_ = {}; }

  void process(const Sample& s, const SettingsSnapshot& set, std::vector<AnalysisEvent>& out) override {
    for (int e = 0; e < kEyeCount; ++e) {
      const EyeResult& r = s.eyes[static_cast<std::size_t>(e)];
      if (!r.tracked) continue;
      EyeState& st = eyes_[static_cast<std::size_t>(e)];
      const double t = r.hw_timestamp;
      const char* eye = to_string(static_cast<Eye>(e));
      const bool lost = !r.pupil.good();
      if (lost && !st.lost) {
        st.lost = true;
        st.since = t;
        st.announced = false;
      } else if (lost && st.lost && !st.announced && t - st.since >= set.get(min_duration_)) {
        st.announced = true;
        out.push_back({s.times.arrival, s.frame_number, "blink_start", {{"eye", eye}, {"onset_t", st.since}}});
      } else if (!lost && st.lost) {
        st.lost = false;
        const double duration = t - st.since;
        if (st.announced && duration <= set.get(max_duration_)) {
          out.push_back({s.times.arrival, s.frame_number, "blink_end", {{"eye", eye}, {"duration_s", duration}}});
        }
      }
    }
  }

 private:
  struct EyeState {
    bool lost = false;
    bool announced = false;
    double since = 0;
  };
  std::array<EyeState, kEyeCount> eyes_{};
  Param<double> min_duration_;
  Param<double> max_duration_;
};

}  // namespace

void register_builtin_analysis() {
  auto& c = PluginContracts::instance();
  c.add("saccades.velocity",
        {"Saccades (velocity)",
         "Detects saccades from how fast the eye moves, live, so a stimulus program can react to them.",
         "Causal velocity threshold on the pupil center; the onset is walked back to where speed rose above the "
         "recent baseline. In pixels until calibration exists.",
         {{"oi/pupil/center", true, "Per eye."}, {"samples", true, "Hardware timestamps."}},
         {{"event/saccade_start", "Live."}, {"event/saccade_end", "With amplitude and peak speed."}}});
  c.add("blinks.status",
        {"Blinks (pupil lost)",
         "Detects blinks from the pupil disappearing for a short while.",
         "Causal: a blink is a run of samples whose pupil status isn't good, between a minimum and a maximum "
         "duration.",
         {{"oi/pupil/center", true, "Its status, per eye."}},
         {{"event/blink_start", ""}, {"event/blink_end", ""}}});
  static bool done = false;
  if (done) return;
  done = true;
  auto& r = AnalysisRegistry::instance();
  r.add({"saccades.velocity", "Velocity-threshold saccade detection (start, end, amplitude, peak speed).",
         [] { return std::make_unique<SaccadeDetector>(); }});
  r.add({"blinks.status", "Blinks from the pupil being lost for a while.", [] { return std::make_unique<BlinkDetector>(); }});
}

std::vector<AnalysisEvent> run_analysis(const std::vector<Sample>& samples, std::vector<AnalysisPluginPtr>& plugins,
                                        Settings& settings) {
  for (auto& p : plugins) {
    p->declare_settings(settings, "analysis." + p->name() + ".");
    p->reset();
  }
  const auto snap = settings.snapshot();
  std::vector<AnalysisEvent> out;
  for (const auto& s : samples) {
    for (auto& p : plugins) p->process(s, *snap, out);
  }
  return out;
}

}  // namespace oi
