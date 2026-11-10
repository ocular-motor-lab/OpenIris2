#include "openiris/latency.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <deque>
#include <map>
#include <mutex>
#include <numeric>
#include <random>

#include "openiris/clock.hpp"
#include "openiris/tracker.hpp"

namespace oi {

// ---------------------------------------------------------------------------------------------
// Analyses
// ---------------------------------------------------------------------------------------------

namespace {

double median_of(std::vector<double> v) {
  if (v.empty()) return 0;
  std::nth_element(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(v.size() / 2), v.end());
  return v[v.size() / 2];
}

double percentile_of(std::vector<double> v, double p) {
  if (v.empty()) return 0;
  std::sort(v.begin(), v.end());
  const auto k = static_cast<std::size_t>(std::min<double>(static_cast<double>(v.size() - 1), p * static_cast<double>(v.size() - 1)));
  return v[k];
}

// Linear interpolation of y(t) at time x (t increasing).
double interp(const std::vector<double>& t, const std::vector<double>& y, double x) {
  auto it = std::lower_bound(t.begin(), t.end(), x);
  if (it == t.begin()) return y.front();
  if (it == t.end()) return y.back();
  const auto i = static_cast<std::size_t>(it - t.begin());
  const double f = (x - t[i - 1]) / (t[i] - t[i - 1]);
  return y[i - 1] + f * (y[i] - y[i - 1]);
}

}  // namespace

LatencyResult analyze_latency(const LatencyTrace& tr, double max_lag) {
  LatencyResult r;
  const std::size_t n = tr.t.size();
  if (n < 50 || tr.y1.size() != n || tr.y2.size() != n) return r;

  // Keep away from the turnarounds of the triangle wave: only positions between the 10th and 90th
  // percentiles of the first pupil (the paper uses 5th–95th on smoothed data).
  const double lo = percentile_of(tr.y1, 0.10);
  const double hi = percentile_of(tr.y1, 0.90);

  // 1. Matching each display update. A step of the first pupil is a change bigger than the noise;
  //    the delay is the time until the second pupil reaches the same position.
  std::vector<double> diffs;
  for (std::size_t i = 1; i < n; ++i) diffs.push_back(std::abs(tr.y1[i] - tr.y1[i - 1]));
  const double step = percentile_of(diffs, 0.98);  // a typical display step
  const double threshold = step * 0.5;
  std::vector<double> delays;
  for (std::size_t i = 1; i < n; ++i) {
    if (std::abs(tr.y1[i] - tr.y1[i - 1]) < threshold) continue;
    const double v = tr.y1[i];
    if (v < lo || v > hi) continue;
    const double dir = tr.y1[i] > tr.y1[i - 1] ? 1.0 : -1.0;
    // First sample after i where the second pupil reaches v (within half a step).
    for (std::size_t j = i; j < n && tr.t[j] - tr.t[i] <= max_lag; ++j) {
      if (dir * (tr.y2[j] - v) >= -threshold * 0.5) {
        delays.push_back(tr.t[j] - tr.t[i]);
        break;
      }
    }
  }
  r.updates = delays.size();
  if (!delays.empty()) {
    r.median = median_of(delays);
    r.mean = std::accumulate(delays.begin(), delays.end(), 0.0) / static_cast<double>(delays.size());
    double ss = 0;
    for (double d : delays) ss += (d - r.mean) * (d - r.mean);
    r.sd = std::sqrt(ss / static_cast<double>(delays.size()));
    r.p95 = percentile_of(delays, 0.95);
  }

  // Resample both traces on a uniform grid for the other two analyses.
  std::vector<double> dts;
  for (std::size_t i = 1; i < n; ++i) dts.push_back(tr.t[i] - tr.t[i - 1]);
  const double dt = std::max(1e-4, median_of(dts));
  std::vector<double> g1, g2;
  for (double x = tr.t.front(); x <= tr.t.back(); x += dt) {
    g1.push_back(interp(tr.t, tr.y1, x));
    g2.push_back(interp(tr.t, tr.y2, x));
  }

  // 2. Alignment: the lag that best aligns the second trace with the first, by least squares. For a
  //    constant-speed path the mean squared difference is a sharp parabola with its minimum at the
  //    latency, which makes this the robust form of the paper's cross-correlation (whose peak is
  //    nearly flat for a slow triangle wave and sensitive to the ends of the recording).
  {
    const int max_k = std::min(static_cast<int>(max_lag / dt), static_cast<int>(g1.size()) / 2);
    std::vector<double> mse(static_cast<std::size_t>(max_k + 1), 0.0);
    for (int k = 0; k <= max_k; ++k) {
      double sum = 0;
      std::size_t count = 0;
      for (std::size_t i = 0; i + static_cast<std::size_t>(k) < g1.size(); ++i) {
        if (g1[i] < lo || g1[i] > hi) continue;  // away from the turnarounds
        const double d = g2[i + static_cast<std::size_t>(k)] - g1[i];
        sum += d * d;
        ++count;
      }
      mse[static_cast<std::size_t>(k)] = count ? sum / static_cast<double>(count) : 1e300;
    }
    const auto best = static_cast<int>(std::min_element(mse.begin(), mse.end()) - mse.begin());
    double frac = 0;
    if (best > 0 && best < max_k) {  // parabolic refinement of the minimum
      const double a = mse[static_cast<std::size_t>(best - 1)];
      const double b = mse[static_cast<std::size_t>(best)];
      const double c = mse[static_cast<std::size_t>(best + 1)];
      const double den = a - 2 * b + c;
      if (den != 0) frac = 0.5 * (a - c) / den;
    }
    r.alignment = (best + frac) * dt;
  }

  // 3. Velocity-based: L = |y2 − y1| / |v1| on smoothed traces, away from turnarounds.
  {
    const int w = std::max(1, static_cast<int>(0.04 / dt / 2));  // 40 ms mean filter
    auto smooth = [&](const std::vector<double>& g) {
      std::vector<double> out(g.size());
      for (std::size_t i = 0; i < g.size(); ++i) {
        const std::size_t a = i >= static_cast<std::size_t>(w) ? i - static_cast<std::size_t>(w) : 0;
        const std::size_t b = std::min(g.size() - 1, i + static_cast<std::size_t>(w));
        out[i] = std::accumulate(g.begin() + static_cast<std::ptrdiff_t>(a), g.begin() + static_cast<std::ptrdiff_t>(b) + 1, 0.0) /
                 static_cast<double>(b - a + 1);
      }
      return out;
    };
    const auto s1 = smooth(g1);
    const auto s2 = smooth(g2);
    std::vector<double> lat;
    for (std::size_t i = 1; i + 1 < s1.size(); ++i) {
      if (s1[i] < lo || s1[i] > hi) continue;
      const double v = (s1[i + 1] - s1[i - 1]) / (2 * dt);
      if (std::abs(v) < 1e-6) continue;
      lat.push_back(std::abs((s2[i] - s1[i]) / v));
    }
    r.velocity_median = median_of(lat);
  }
  return r;
}

// ---------------------------------------------------------------------------------------------
// The simulated loop
// ---------------------------------------------------------------------------------------------

struct LatencySimulationSource::State {
  LatencySimulation sim;
  double t0 = 0;
  std::uint64_t next = 0;
  std::atomic<bool> stopping{false};

  // What the stimulus program learned from the tracker: (published host time, camera time, y).
  struct Measured {
    double published;
    double camera_time;
    double y;
  };
  std::mutex mutex;
  std::deque<Measured> measured;
  // What the display showed: frame k → contents, decided when the frame was rendered.
  struct Shown {
    double show_time;
    double y1;
    double y2;
    double truth = -1;  // show time of this frame minus that of the frame whose y1 it copied
  };
  std::map<std::int64_t, Shown> shown;
  std::vector<Shown> history;
  Tracker* tracker = nullptr;
  int listener = 0;

  [[nodiscard]] double center() const { return sim.height / 2.0; }
  // The first pupil's path: a triangle wave.
  [[nodiscard]] double path(double t) const {
    const double period = 4.0 * sim.amplitude / sim.speed;
    double ph = std::fmod(t, period) / period;  // 0..1
    if (ph < 0) ph += 1;
    const double tri = ph < 0.5 ? (4 * ph - 1) : (3 - 4 * ph);  // −1..1
    return center() + sim.amplitude * tri;
  }
  [[nodiscard]] double frame_period() const { return 1.0 / sim.display_rate; }
  [[nodiscard]] double show_time(std::int64_t k) const { return t0 + static_cast<double>(k) * frame_period() + sim.display_delay; }
  [[nodiscard]] std::int64_t frame_at(double t) const {
    return static_cast<std::int64_t>(std::floor((t - t0 - sim.display_delay) / frame_period()));
  }

  // The display's frame k, rendered 2 ms before its vsync like a real stimulus program would.
  Shown& frame(std::int64_t k) {
    auto it = shown.find(k);
    if (it != shown.end()) return it->second;
    constexpr double kRenderLead = 0.002;
    const double vsync = t0 + static_cast<double>(k) * frame_period();
    const double render = vsync - kRenderLead;
    Shown s;
    s.show_time = show_time(k);
    s.y1 = path(vsync - t0);
    s.y2 = center();
    // The latest sample available when rendering, delayed by the program's added delay.
    for (auto m = measured.rbegin(); m != measured.rend(); ++m) {
      if (m->published <= render - sim.added_delay) {
        s.y2 = m->y;
        const std::int64_t j = frame_at(m->camera_time);
        s.truth = s.show_time - show_time(j);
        break;
      }
    }
    history.push_back(s);
    while (shown.size() > 4096) shown.erase(shown.begin());
    return shown.emplace(k, s).first->second;
  }
};

LatencySimulationSource::LatencySimulationSource(LatencySimulation sim) : state_(std::make_unique<State>()) {
  state_->sim = sim;
}

LatencySimulationSource::~LatencySimulationSource() { detach(); }

std::vector<CameraInfo> LatencySimulationSource::cameras() const {
  return {{"latency test camera", FrameRole::Eye, state_->sim.width, state_->sim.height, state_->sim.camera_rate}};
}

Capabilities LatencySimulationSource::capabilities() const {
  Capabilities c;
  c.hardware_timestamps = true;
  return c;
}

std::array<EyeRegion, kEyeCount> LatencySimulationSource::eye_mapping() const {
  // One camera sees both "pupils" on the screen: left half and right half (spec 8).
  const int w = state_->sim.width;
  const int h = state_->sim.height;
  return {EyeRegion{0, Rect{0, 0, w / 2, h}, {}}, EyeRegion{0, Rect{w / 2, 0, w - w / 2, h}, {}}};
}

void LatencySimulationSource::start(Pacing pacing) {
  FrameSource::start(pacing);
  std::lock_guard lock(state_->mutex);
  state_->stopping = false;
  state_->next = 0;
  state_->t0 = now() + 0.01;
  state_->measured.clear();
  state_->shown.clear();
  state_->history.clear();
}

void LatencySimulationSource::stop() { state_->stopping = true; }

bool LatencySimulationSource::grab(int camera, Frame& frame) {
  State& s = *state_;
  if (s.stopping || camera != 0) return false;
  const double period = 1.0 / s.sim.camera_rate;
  // Like a real camera: if we fell more than 50 ms behind, frames were lost; don't build a backlog.
  const double late = now() - (s.t0 + static_cast<double>(s.next) * period);
  if (late > 0.05) s.next += static_cast<std::uint64_t>(late / period);
  const std::uint64_t n = s.next++;
  const double t_cam = s.t0 + static_cast<double>(n) * period;
  sleep_until(t_cam + 0.0001);  // the exposure ends just after this instant
  if (s.stopping) return false;

  double y1;
  double y2;
  {
    std::lock_guard lock(s.mutex);
    const auto& f = s.frame(s.frame_at(t_cam));
    y1 = f.y1;
    y2 = f.y2;
  }

  // Draw the screen: bright background, two dark discs.
  const int w = s.sim.width;
  const int h = s.sim.height;
  frame.resize(w, h);
  for (int y = 0; y < h; ++y) std::memset(frame.mutable_row(y), 200, static_cast<std::size_t>(w));
  auto disc = [&](double cx, double cy) {
    constexpr double r = 12.0;
    for (int y = std::max(0, static_cast<int>(cy - r - 2)); y <= std::min(h - 1, static_cast<int>(cy + r + 2)); ++y) {
      for (int x = std::max(0, static_cast<int>(cx - r - 2)); x <= std::min(w - 1, static_cast<int>(cx + r + 2)); ++x) {
        const double d = std::hypot(x - cx, y - cy);
        const double cov = std::clamp(r - d + 0.5, 0.0, 1.0);
        frame.mutable_row(y)[x] = static_cast<std::uint8_t>(200 - cov * (200 - 20));
      }
    }
  };
  disc(w / 4.0, y1);
  disc(3 * w / 4.0, y2);
  if (s.sim.noise > 0) {
    // Noise from a precomputed table at a varying offset: one random draw per pixel was too slow
    // for 1000 Hz on small machines.
    static const std::vector<float> table = [] {
      std::vector<float> t(1u << 18);
      std::mt19937 rng(7);
      std::normal_distribution<float> normal(0.0f, 1.0f);
      for (auto& x : t) x = normal(rng);
      return t;
    }();
    const std::size_t mask = table.size() - 1;
    std::size_t off = static_cast<std::size_t>(n * 2654435761ULL) & mask;
    const float sigma = static_cast<float>(s.sim.noise);
    for (int y = 0; y < h; ++y) {
      std::uint8_t* row = frame.mutable_row(y);
      for (int x = 0; x < w; ++x) {
        const float v = row[x] + sigma * table[off];
        off = (off + 1) & mask;
        row[x] = static_cast<std::uint8_t>(std::clamp(v, 0.0f, 255.0f));
      }
    }
  }
  auto& info = frame.mutable_info();
  info.camera = 0;
  info.role = FrameRole::Eye;
  info.frame_number = n;
  info.hw_timestamp = t_cam - s.t0;
  info.host_timestamp = now();
  info.roi = Rect{0, 0, w, h};
  return true;
}

void LatencySimulationSource::attach(Tracker& tracker) {
  detach();
  state_->tracker = &tracker;
  State* s = state_.get();
  state_->listener = tracker.on_sample([s](const SampleRef& sample) {
    const auto left = sample->read<out::PupilCenter>(Eye::Left);
    if (!left.good()) return;
    std::lock_guard lock(s->mutex);
    s->measured.push_back({sample->info.times.published, s->t0 + sample->info.hw_timestamp, left->center.y});
    while (s->measured.size() > 5000) s->measured.pop_front();
  });
}

void LatencySimulationSource::detach() {
  if (state_->tracker) {
    state_->tracker->remove_sample_listener(state_->listener);
    state_->tracker = nullptr;
  }
}

double LatencySimulationSource::true_latency(double skip, double* mean) const {
  std::lock_guard lock(state_->mutex);
  std::vector<double> t;
  for (const auto& s : state_->history) {
    if (s.truth > 0 && s.show_time > state_->t0 + skip) t.push_back(s.truth);
  }
  if (mean) *mean = t.empty() ? 0.0 : std::accumulate(t.begin(), t.end(), 0.0) / static_cast<double>(t.size());
  return median_of(t);
}

std::vector<double> LatencySimulationSource::true_latencies(double skip) const {
  std::lock_guard lock(state_->mutex);
  std::vector<double> t;
  for (const auto& s : state_->history) {
    if (s.truth > 0 && s.show_time > state_->t0 + skip) t.push_back(s.truth);
  }
  std::sort(t.begin(), t.end());
  return t;
}

LatencyTrace LatencySimulationSource::display_trace() const {
  std::lock_guard lock(state_->mutex);
  LatencyTrace tr;
  for (const auto& s : state_->history) {
    tr.t.push_back(s.show_time);
    tr.y1.push_back(s.y1);
    tr.y2.push_back(s.y2);
  }
  return tr;
}

LatencyResult run_latency_simulation(Tracker& tracker, const LatencySimulation& sim, double seconds, double* truth,
                                     double* truth_mean, std::vector<double>* truths) {
  auto source = std::make_unique<LatencySimulationSource>(sim);
  LatencySimulationSource* src = source.get();
  tracker.use_source(std::move(source));
  src->attach(tracker);

  std::mutex m;
  LatencyTrace trace;
  const int id = tracker.on_sample([&](const SampleRef& s) {
    const auto left = s->read<out::PupilCenter>(Eye::Left);
    const auto right = s->read<out::PupilCenter>(Eye::Right);
    if (!left.good() || !right.good()) return;
    if (s->info.hw_timestamp < 0.5) return;  // the start isn't steady: the second pupil hasn't moved yet
    std::lock_guard lock(m);
    trace.t.push_back(s->info.hw_timestamp);
    trace.y1.push_back(left->center.y);
    trace.y2.push_back(right->center.y);
  });
  tracker.start(Pacing::RealTime);
  std::this_thread::sleep_for(std::chrono::duration<double>(seconds));
  tracker.stop();
  tracker.remove_sample_listener(id);
  src->detach();
  if (truth) *truth = src->true_latency(0.5, truth_mean);
  if (truths) *truths = src->true_latencies(0.5);
  std::lock_guard lock(m);
  return analyze_latency(trace);
}

}  // namespace oi
