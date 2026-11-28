// The events plugin (PLUGINS-SPEC 21): saccades from how fast both eyes' gaze moves, blinks from the
// pupil being lost, as analysis on the samples (PLUGINS-SPEC 7). Shipped with OpenIris 2 and on at first: every
// infrared profile runs them, as the default analysis.
#include "events.hpp"

#include <array>
#include <cmath>
#include <deque>

#include "openiris/analysis.hpp"
#include "openiris/euler.hpp"
#include "openiris/eye_model.hpp"

namespace oi {

namespace {

/// What the core knows about an eye's view in a sample, or nullptr if the eye has no view.
const ViewInfo* view_of(const SampleBlock& s, int eye, int& view) {
  view = s.layout().view_of(static_cast<Eye>(eye));
  return view < 0 ? nullptr : &s.info.views[static_cast<std::size_t>(view)];
}

// Velocity-threshold saccade detection on the gaze of both eyes together, causal (PLUGINS-SPEC 7:
// saccades read the binocular gaze, always, in degrees).
//
// Speed is measured over a short window (about 3 ms) to tame noise while keeping latency low. A
// saccade starts when the speed exceeds the threshold and lasts until it falls back below it;
// shorter than the minimum duration, it's discarded (noise). The start event is sent at once (for
// saccade-contingent experiments), the end event with amplitude, duration and peak speed. Until a
// calibration gives gaze, there are no saccades.
class SaccadeDetector : public Analysis {
 public:
  [[nodiscard]] std::string name() const override { return "saccades.velocity"; }
  void declare(Declarations& d) override {
    d.describe("Saccades (velocity)", "Saccades from how fast the eyes move, live",
               "Detects saccades from how fast the eyes move, live, so a stimulus program can react to them. Reads "
               "the gaze of both eyes together, in degrees, so it finds saccades once a calibration gives gaze "
               "(one target is enough).",
               "Causal velocity threshold on oi/gaze/conjugate_angles (deg/s, from the Fick angles h and v); the "
               "onset is walked back to where speed rose above the recent baseline. Events are for both eyes.");
    Settings& s = d.settings();
    threshold_ = Param<double>{s.declare_double(d.prefix() + "threshold", 30, 1, 2000, "deg/s",
                                                "Speed above which the eyes are in a saccade.")};
    min_duration_ = Param<double>{s.declare_double(d.prefix() + "min_duration", 0.006, 0, 0.1, "s",
                                                   "Shorter movements above the threshold are discarded as noise.")};
    window_ = Param<double>{s.declare_double(d.prefix() + "window", 0.003, 0.0005, 0.05, "s",
                                             "Time over which speed is measured.")};
    gaze_ = d.require<out::GazeConjugateAngles>("Both eyes together, from the gaze calibration.");
    eyes_ = d.can_use<out::EyeOrientation>(
        "Each eye in the head, when the calibration gives it: their half-way rotation is what it reads (the head's turn isn't a "
        "saccade); without them, the conjugate gaze.");
    // An event's moment is on two clocks (SPEC 9.5): `host_time` and `happened_time` are the engine's own (the onset, dated back from the frame's
    // arrival), and `data.onset_t` is the same moment on the camera's (the frames' hw_timestamp).
    d.emits("event/saccade_start", "Live. host_time and happened_time: the engine's clock; data.onset_t: the same moment on the camera's clock.");
    d.emits("event/saccade_end", "With amplitude and peak speed. Its times are on the engine's clock.");
  }
  void reset() override { st_ = {}; }

  void process(const SampleBlock& s, const SettingsSnapshot& set, std::vector<AnalysisEvent>& out) override {
    const auto g = s.get(gaze_);
    const double arrival = s.info.times.arrival;
    const double t = camera_time(s);
    if (!g.good() || std::isnan(t)) {
      // No gaze (not calibrated yet, both eyes lost): a saccade already announced ends here.
      end_early(st_, arrival, s.info.frame_number, "lost", out);
      st_.history.clear();
      st_.speeds.clear();
      return;
    }
    if (!st_.history.empty() && t < st_.history.back().t) {
      // Time went back (a seek the core didn't mark): start afresh.
      end_early(st_, arrival, s.info.frame_number, "interrupted", out);
      st_.history.clear();
      st_.speeds.clear();
    }
    st_.last_t = t;
    // The eyes in the head, their half-way rotation, when the calibration gives each eye's orientation; else the
    // conjugate gaze (a network's, fitted directly).
    double h = g->h, v = g->v;
    const auto le = s.get(eyes_, 0), re = s.get(eyes_, 1);
    if (le.good() && re.good()) {
      const Quaternion& a = le->quaternion;
      Quaternion b = re->quaternion;
      if (a.w * b.w + a.x * b.x + a.y * b.y + a.z * b.z < 0) b = {.w = -b.w, .x = -b.x, .y = -b.y, .z = -b.z};
      const Quaternion sum{.w = a.w + b.w, .x = a.x + b.x, .y = a.y + b.y, .z = a.z + b.z};
      const double n = std::sqrt(sum.w * sum.w + sum.x * sum.x + sum.y * sum.y + sum.z * sum.z);
      if (n > 0) angles_of_direction(rotate({.w = sum.w / n, .x = sum.x / n, .y = sum.y / n, .z = sum.z / n}, {.x = 1.0, .y = 0.0, .z = 0.0}), h, v);
    }
    st_.history.push_back({t, h, v});
    const double window = set.get(window_);
    while (st_.history.size() > 2 && st_.history.front().t < t - window - 1e-9) st_.history.pop_front();
    if (st_.history.size() < 2) return;
    const auto& a = st_.history.front();
    const double dt = t - a.t;
    if (dt <= 0) return;
    const double speed = fick_angle_between(h, v, a.h, a.v) / dt;  // how fast the line of sight turns
    st_.speeds.push_back({t, speed, h, v});
    while (st_.speeds.size() > 2 && st_.speeds.front().t < t - 0.1) st_.speeds.pop_front();
    const double threshold = set.get(threshold_);
    if (!st_.in_saccade && speed > threshold) {
      st_.in_saccade = true;
      // The threshold is crossed partway in. The movement began where the speed last rose above
      // the baseline (the slowest speed in the last 100 ms: slow drift or pursuit) by a margin.
      // A fixed level would walk back into drifts or pursuit faster than it.
      double baseline = st_.speeds.front().speed;
      for (const auto& sp : st_.speeds) baseline = std::min(baseline, sp.speed);
      const double onset_level = baseline + 0.15 * threshold;
      std::size_t k = st_.speeds.size() - 1;
      while (k > 0 && st_.speeds[k - 1].speed > onset_level) --k;
      const double window_back = std::max(0.0, window / 2.0);  // speed is centered half a window back
      st_.start_t = st_.speeds[k].t - window_back;
      st_.start_h = st_.speeds[k].h;
      st_.start_v = st_.speeds[k].v;
      st_.peak = speed;
      st_.announced = false;
    } else if (st_.in_saccade) {
      st_.peak = std::max(st_.peak, speed);
      if (speed <= threshold) {
        st_.in_saccade = false;
        const double duration = t - st_.start_t;
        if (st_.announced) {
          // When it ended: where the speed fell, centered half a window back like its onset.
          const double window_back = std::max(0.0, window / 2.0);
          out.push_back({arrival - window_back, s.info.frame_number, "saccade_end",
                         {{"eye", "both"},
                          {"duration_s", duration},
                          {"amplitude_deg", fick_angle_between(h, v, st_.start_h, st_.start_v)},
                          {"peak_speed_deg_s", st_.peak}}});
        }
      }
    }
    // Announce the start once it has lasted the minimum duration (still early in the saccade).
    if (st_.in_saccade && !st_.announced && t - st_.start_t >= set.get(min_duration_)) {
      st_.announced = true;
      // It happened at its onset: on the host clock, this sample's arrival less how long before
      // it the onset was on the camera's clock.
      out.push_back({arrival - (t - st_.start_t), s.info.frame_number, "saccade_start",
                     {{"eye", "both"}, {"onset_t", st_.start_t}, {"speed_deg_s", speed}}});
    }
  }

  void close_spans(double time, std::uint64_t frame_number, std::vector<AnalysisEvent>& out) override {
    end_early(st_, time, frame_number, "interrupted", out);
  }

 private:
  struct Point {
    double t, h, v;
  };
  struct Speed {
    double t, speed, h, v;
  };
  struct State {
    std::deque<Point> history;
    std::deque<Speed> speeds;  // the last 100 ms, to find a saccade's onset
    bool in_saccade = false;
    bool announced = false;
    double start_t = 0, start_h = 0, start_v = 0, peak = 0;
    double last_t = kNaN;  // camera clock of the last sample seen
  };

  /// The camera clock of a sample: the frame set's, else its first view's that has one.
  static double camera_time(const SampleBlock& s) {
    if (!std::isnan(s.info.hw_timestamp)) return s.info.hw_timestamp;
    for (const auto& v : s.info.views) {
      if (v.tracked && !std::isnan(v.hw_timestamp)) return v.hw_timestamp;
    }
    return kNaN;
  }

  /// Ends a saccade cut short (gaze lost, a jump, tracking stopped): an announced start always gets
  /// its end (PLUGINS-SPEC 3.9), with "ended" saying why and the duration seen.
  static void end_early(State& st, double time, std::uint64_t frame_number, const char* why,
                        std::vector<AnalysisEvent>& out) {
    if (st.in_saccade && st.announced) {
      out.push_back({time, frame_number, "saccade_end",
                     {{"eye", "both"}, {"ended", why}, {"duration_s", st.last_t - st.start_t}, {"peak_speed_deg_s", st.peak}}});
    }
    st.in_saccade = false;
    st.announced = false;
  }
  State st_{};
  Param<double> threshold_;
  Param<double> min_duration_;
  Param<double> window_;
  In<out::GazeConjugateAngles> gaze_;
  In<out::EyeOrientation> eyes_;
};

// Blink detection from the pupil's status, per eye, causal: the pupil lost for at least a minimum
// time is a blink (shorter losses are noise).
class BlinkDetector : public Analysis {
 public:
  [[nodiscard]] std::string name() const override { return "blinks.status"; }
  void declare(Declarations& d) override {
    d.describe("Blinks (pupil lost)", "Blinks from the pupil disappearing for a moment",
               "Detects blinks from the pupil disappearing for a short while.",
               "Causal: a blink is a run of samples whose pupil status isn't good, between a minimum and a maximum "
               "duration.");
    Settings& s = d.settings();
    min_duration_ = Param<double>{s.declare_double(d.prefix() + "min_duration", 0.02, 0, 2, "s",
                                                   "The pupil must be lost this long to count as a blink.")};
    max_duration_ = Param<double>{s.declare_double(d.prefix() + "max_duration", 1.0, 0.05, 10, "s",
                                                   "Longer losses aren't reported as blinks.")};
    GroupDesc duration;  // one range (UI-SPEC 13.3)
    duration.path = d.prefix() + "duration";
    duration.kind = GroupKind::Range;
    duration.label = "Blink duration";
    duration.help = "How long the pupil must be lost to count as a blink, and the longest that still does.";
    duration.parts = {{"min", d.prefix() + "min_duration"}, {"max", d.prefix() + "max_duration"}};
    s.declare_group(std::move(duration));
    center_ = d.require<out::PupilCenter>("Its status, per eye.");
    d.emits("event/blink_start", "host_time and happened_time: the engine's clock; data.onset_t: the same moment on the camera's clock.");
    d.emits("event/blink_end", "Its times are on the engine's clock.");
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

void register_event_analysis() {
  auto& r = AnalysisRegistry::instance();
  r.add({"saccades.velocity", "Velocity-threshold saccade detection (start, end, amplitude, peak speed).",
         [] { return std::make_unique<SaccadeDetector>(); }, true});
  r.add({"blinks.status", "Blinks from the pupil being lost for a while.", [] { return std::make_unique<BlinkDetector>(); },
         true});
}

}  // namespace oi
