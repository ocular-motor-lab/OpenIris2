#include "openiris/synthetic.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <numbers>
#include <random>

#include "openiris/clock.hpp"
#include "openiris/settings.hpp"

namespace oi {

namespace {

constexpr double kTwoPi = 2.0 * std::numbers::pi;

// A table of standard normal noise, shared by all synthetic cameras.
constexpr std::size_t kNoiseSize = 1u << 20;
const std::vector<float>& noise_table() {
  static const std::vector<float> table = [] {
    std::vector<float> t(kNoiseSize);
    std::mt19937 rng(12345);
    std::normal_distribution<float> normal(0.0f, 1.0f);
    for (auto& x : t) x = normal(rng);
    return t;
  }();
  return table;
}

std::uint64_t mix(std::uint64_t x) {
  x ^= x >> 33;
  x *= 0xff51afd7ed558ccdULL;
  x ^= x >> 33;
  x *= 0xc4ceb9fe1a85ec53ULL;
  x ^= x >> 33;
  return x;
}

// Saccade-like steps: a new target every 0.6 s, reached within about 30 ms.
double saccade_offset(double t, std::uint64_t salt) {
  constexpr double kInterval = 0.6;
  constexpr double kDuration = 0.03;
  auto k = static_cast<std::int64_t>(std::floor(t / kInterval));
  auto target = [&](std::int64_t i) {
    return (static_cast<double>(mix(static_cast<std::uint64_t>(i) * 2654435761ULL + salt) % 1000) / 1000.0 - 0.5) * 0.8;
  };
  double since = t - static_cast<double>(k) * kInterval;
  double from = target(k - 1);
  double to = target(k);
  double s = std::clamp(since / kDuration, 0.0, 1.0);
  s = s * s * (3.0 - 2.0 * s);  // smooth step
  return from + (to - from) * s;
}

}  // namespace

double SyntheticTruth::radius_at(double theta) const {
  return radius * (1.0 + a2 * std::cos(2.0 * (theta - phi2)) + a3 * std::cos(3.0 * theta));
}

double SyntheticTruth::area() const {
  return std::numbers::pi * radius * radius * (1.0 + (a2 * a2 + a3 * a3) / 2.0);
}

SyntheticTruth synthetic_truth(Eye eye, double t, const SyntheticParams& p) {
  SyntheticTruth s;
  const double amp = 0.18 * std::min(p.width, p.height) * p.motion;
  const double vergence = eye == Eye::Left ? 2.0 : -2.0;
  const double phase = eye == Eye::Left ? 0.0 : 0.4;
  s.cx = p.width / 2.0 + vergence * p.motion +
         amp * (0.5 * std::sin(kTwoPi * 0.7 * t) + saccade_offset(t, 17));
  s.cy = p.height / 2.0 + amp * (0.4 * std::sin(kTwoPi * 0.45 * t + phase) + 0.5 * saccade_offset(t, 91));
  s.radius = p.pupil_radius * (1.0 + 0.12 * std::sin(kTwoPi * 0.15 * t));
  s.iris_radius = 2.3 * p.pupil_radius;
  s.a2 = 0.08 * p.irregularity;
  s.phi2 = 0.3 + 0.2 * std::sin(kTwoPi * 0.1 * t);
  s.a3 = 0.04 * p.irregularity;
  {
    // Area centroid of the polar shape: (1/3 ∮ r³ (cos θ, sin θ) dθ) / (1/2 ∮ r² dθ).
    constexpr int kSteps = 720;
    double a = 0, mx = 0, my = 0;
    for (int i = 0; i < kSteps; ++i) {
      const double th = kTwoPi * (i + 0.5) / kSteps;
      const double r = s.radius_at(th);
      a += 0.5 * r * r;
      mx += r * r * r * std::cos(th) / 3.0;
      my += r * r * r * std::sin(th) / 3.0;
    }
    s.centroid_x = s.cx + mx / a;
    s.centroid_y = s.cy + my / a;
  }
  s.glint = p.glint;
  // The glint moves about half as much as the pupil, and sits near the lower right of it.
  s.glint_x = p.width / 2.0 + 0.5 * (s.cx - p.width / 2.0) + 0.55 * p.pupil_radius;
  s.glint_y = p.height / 2.0 + 0.5 * (s.cy - p.height / 2.0) + 0.65 * p.pupil_radius;
  return s;
}

void render_synthetic_eye(Frame& frame, const SyntheticTruth& s, double noise, std::uint64_t noise_seed) {
  const int w = frame.width();
  const int h = frame.height();
  for (int y = 0; y < h; ++y) std::memset(frame.mutable_row(y), SyntheticLevels::sclera, static_cast<std::size_t>(w));

  auto blend = [](double a, double b, double coverage) { return a + (b - a) * coverage; };

  // Iris: a disc of fixed size around the pupil (the iris doesn't dilate).
  const double iris_r = s.iris_radius;
  {
    const int x0 = std::max(0, static_cast<int>(s.cx - iris_r - 2));
    const int x1 = std::min(w - 1, static_cast<int>(s.cx + iris_r + 2));
    const int y0 = std::max(0, static_cast<int>(s.cy - iris_r - 2));
    const int y1 = std::min(h - 1, static_cast<int>(s.cy + iris_r + 2));
    for (int y = y0; y <= y1; ++y) {
      std::uint8_t* row = frame.mutable_row(y);
      const double dy = y - s.cy;
      for (int x = x0; x <= x1; ++x) {
        const double dx = x - s.cx;
        const double cov = std::clamp(iris_r - std::sqrt(dx * dx + dy * dy) + 0.5, 0.0, 1.0);
        if (cov > 0.0) row[x] = static_cast<std::uint8_t>(blend(row[x], SyntheticLevels::iris, cov));
      }
    }
  }

  // Pupil: the irregular shape, with an anti-aliased edge.
  {
    const double rmax = s.radius * (1.0 + std::abs(s.a2) + std::abs(s.a3)) + 2.0;
    const int x0 = std::max(0, static_cast<int>(s.cx - rmax));
    const int x1 = std::min(w - 1, static_cast<int>(s.cx + rmax));
    const int y0 = std::max(0, static_cast<int>(s.cy - rmax));
    const int y1 = std::min(h - 1, static_cast<int>(s.cy + rmax));
    for (int y = y0; y <= y1; ++y) {
      std::uint8_t* row = frame.mutable_row(y);
      const double dy = y - s.cy;
      for (int x = x0; x <= x1; ++x) {
        const double dx = x - s.cx;
        const double rho = std::sqrt(dx * dx + dy * dy);
        if (rho > rmax) continue;
        const double cov = std::clamp(s.radius_at(std::atan2(dy, dx)) - rho + 0.5, 0.0, 1.0);
        if (cov > 0.0) row[x] = static_cast<std::uint8_t>(blend(row[x], SyntheticLevels::pupil, cov));
      }
    }
  }

  // Glint: a small bright Gaussian spot.
  if (s.glint) {
    constexpr double sigma = 1.6;
    const int x0 = std::max(0, static_cast<int>(s.glint_x - 6));
    const int x1 = std::min(w - 1, static_cast<int>(s.glint_x + 6));
    const int y0 = std::max(0, static_cast<int>(s.glint_y - 6));
    const int y1 = std::min(h - 1, static_cast<int>(s.glint_y + 6));
    for (int y = y0; y <= y1; ++y) {
      std::uint8_t* row = frame.mutable_row(y);
      for (int x = x0; x <= x1; ++x) {
        const double d2 = (x - s.glint_x) * (x - s.glint_x) + (y - s.glint_y) * (y - s.glint_y);
        const double g = std::exp(-d2 / (2 * sigma * sigma));
        row[x] = static_cast<std::uint8_t>(blend(row[x], SyntheticLevels::glint, std::min(1.0, 1.4 * g)));
      }
    }
  }

  // Sensor noise.
  if (noise > 0.0) {
    const auto& table = noise_table();
    std::size_t offset = static_cast<std::size_t>(mix(noise_seed)) & (kNoiseSize - 1);
    const float sigma = static_cast<float>(noise);
    for (int y = 0; y < h; ++y) {
      std::uint8_t* row = frame.mutable_row(y);
      for (int x = 0; x < w; ++x) {
        const float v = static_cast<float>(row[x]) + sigma * table[offset];
        offset = (offset + 1) & (kNoiseSize - 1);
        row[x] = static_cast<std::uint8_t>(std::clamp(v + 0.5f, 0.0f, 255.0f));
      }
    }
  }
}

SyntheticEyeSource::SyntheticEyeSource(SyntheticParams params) : params_(params) {}

std::vector<CameraInfo> SyntheticEyeSource::cameras() const {
  std::lock_guard lock(params_mutex_);
  return {
      {"synthetic left", FrameRole::Eye, params_.width, params_.height, params_.frame_rate},
      {"synthetic right", FrameRole::Eye, params_.width, params_.height, params_.frame_rate},
  };
}

Capabilities SyntheticEyeSource::capabilities() const {
  Capabilities c;
  c.hardware_timestamps = true;  // the synthetic camera clock is exact
  return c;
}

std::array<EyeRegion, kEyeCount> SyntheticEyeSource::eye_mapping() const {
  return {EyeRegion{0, {}}, EyeRegion{1, {}}};
}

void SyntheticEyeSource::declare_settings(Settings& settings) {
  settings_ = &settings;
  settings.declare_double("source.synthetic.frame_rate", params_.frame_rate, 1, 5000, "Hz",
                          "Frame rate of the synthetic cameras.", false);
  settings.declare_double("source.synthetic.noise", params_.noise, 0, 30, "gray levels",
                          "Standard deviation of the simulated sensor noise.");
  settings.declare_double("source.synthetic.pupil_radius", params_.pupil_radius, 5, 80, "px",
                          "Mean pupil radius.");
  settings.declare_double("source.synthetic.irregularity", params_.irregularity, 0, 3, "",
                          "How far the pupil is from a circle (0 = circle).");
  settings.declare_double("source.synthetic.motion", params_.motion, 0, 3, "",
                          "Scale of the simulated eye movements (0 = still).");
  settings.declare_bool("source.synthetic.glint", params_.glint, "Draw a glint next to the pupil.");
}

void SyntheticEyeSource::refresh_params() {
  if (!settings_) return;
  auto snap = settings_->snapshot();
  auto get = [&](const char* path, double& out) {
    int i = settings_->index_of(path);
    if (i >= 0) out = std::get<double>(snap->value(i));
  };
  get("source.synthetic.frame_rate", params_.frame_rate);
  get("source.synthetic.noise", params_.noise);
  get("source.synthetic.pupil_radius", params_.pupil_radius);
  get("source.synthetic.irregularity", params_.irregularity);
  get("source.synthetic.motion", params_.motion);
  if (int i = settings_->index_of("source.synthetic.glint"); i >= 0) params_.glint = std::get<bool>(snap->value(i));
}

void SyntheticEyeSource::start(Pacing pacing) {
  FrameSource::start(pacing);
  {
    std::lock_guard lock(params_mutex_);
    refresh_params();
  }
  stopping_ = false;
  next_ = {0, 0};
  t0_ = now() + 0.01;
}

bool SyntheticEyeSource::grab(int camera, Frame& frame) {
  if (stopping_) return false;
  if (camera < 0 || camera > 1) return false;
  // Settings may change while running (noise, motion...). Reading them is cheap.
  SyntheticParams p;
  {
    std::lock_guard lock(params_mutex_);
    if (settings_) {
      const std::uint64_t v = settings_->snapshot()->version();
      if (v != seen_version_[static_cast<std::size_t>(camera)]) {
        seen_version_[static_cast<std::size_t>(camera)] = v;
        refresh_params();
      }
    }
    p = params_;
  }
  const double period = 1.0 / p.frame_rate;
  auto& k = next_[static_cast<std::size_t>(camera)];
  if (pacing_ == Pacing::RealTime) {
    // Like a real camera with an SDK buffer: frames are produced on time; a late grab gets the
    // buffered frame. Only when the buffer (50 ms) overflows are frames lost, and the number jumps.
    constexpr double kBuffer = 0.05;
    const double late = now() - (t0_ + static_cast<double>(k) * period);
    if (late > kBuffer) k += static_cast<std::uint64_t>((late - kBuffer) / period) + 1;
    sleep_until(t0_ + static_cast<double>(k) * period);
    if (stopping_) return false;
  }
  const std::uint64_t n = k++;
  const double t = static_cast<double>(n) * period;
  frame.resize(p.width, p.height);
  const Eye eye = camera == 0 ? Eye::Left : Eye::Right;
  render_synthetic_eye(frame, synthetic_truth(eye, t, p), p.noise, n * 2 + static_cast<std::uint64_t>(camera));
  auto& info = frame.mutable_info();
  info.camera = camera;
  info.role = FrameRole::Eye;
  info.frame_number = n;
  info.hw_timestamp = t;
  info.host_timestamp = now();
  info.roi = Rect{0, 0, p.width, p.height};
  info.source_position = -1;
  return true;
}

}  // namespace oi
