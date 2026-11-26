#include "openiris/simulated_subject.hpp"

#include <algorithm>
#include <cmath>

#include "openiris/measures.hpp"
#include "openiris/mix.hpp"

namespace oi {

namespace {
// The tremor on a target: its size (deg) and its frequencies (Hz).
constexpr double kTremorDeg = 0.01;
constexpr double kTremorHzH = 31.0, kTremorHzV = 27.0;
}  // namespace

double saccade_offset(double t, std::uint64_t salt) {
  constexpr double kInterval = 0.6;
  constexpr double kDuration = 0.03;
  const auto k = static_cast<std::int64_t>(std::floor(t / kInterval));
  auto target = [&](std::int64_t i) {
    return (static_cast<double>(mix(static_cast<std::uint64_t>(i) * 2654435761ULL + salt) % 1000) / 1000.0 - 0.5) * 0.8;
  };
  const double since = t - static_cast<double>(k) * kInterval;
  double s = std::clamp(since / kDuration, 0.0, 1.0);
  s = s * s * (3.0 - 2.0 * s);  // smooth step
  return target(k - 1) + (target(k) - target(k - 1)) * s;
}

double SimulatedSubject::look_at(const Target& at, double distance_mm) {
  const double since = latest_.load();
  std::lock_guard lock(mutex_);
  at_ = at;
  distance_mm_ = distance_mm;
  since_ = since;
  shown_ = true;
  return since;
}

void SimulatedSubject::look_away() {
  std::lock_guard lock(mutex_);
  shown_ = false;
}

void SimulatedSubject::frame_at(double t) {
  for (double was = latest_.load(); t > was && !latest_.compare_exchange_weak(was, t);) {
  }
}

void SimulatedSubject::restart() { latest_ = 0.0; }

std::optional<std::array<Target, kEyeCount>> SimulatedSubject::gaze(double t, const EyePlaces& places) const {
  Target at;
  double distance_mm = kFarAway;
  {
    std::lock_guard lock(mutex_);
    if (!shown_ || t - since_ < kSimulatedReactionS) return std::nullopt;
    at = at_;
    distance_mm = distance_mm_;
  }
  std::array<Target, kEyeCount> eyes;
  for (std::size_t e = 0; e < eyes.size(); ++e) {
    eyes[e] = eye_target(at, places[e], distance_mm);
    eyes[e].h += kTremorDeg * std::sin(kTwoPi * kTremorHzH * t);
    eyes[e].v += kTremorDeg * std::cos(kTwoPi * kTremorHzV * t);
  }
  return eyes;
}

}  // namespace oi
