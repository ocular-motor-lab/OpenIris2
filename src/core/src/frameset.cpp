#include "openiris/frameset.hpp"

#include <algorithm>
#include <chrono>

#include "openiris/clock.hpp"

namespace oi {

const char* to_string(Eye eye) { return eye == Eye::Left ? "left" : "right"; }

double FrameSet::arrival_time() const {
  double t = 0.0;
  for (int i = 0; i < camera_count; ++i) {
    if (frames[static_cast<std::size_t>(i)]) t = std::max(t, frames[static_cast<std::size_t>(i)]->info().host_timestamp);
  }
  return t;
}

namespace {
const auto kStart = std::chrono::steady_clock::now();
}

double now() {
  return std::chrono::duration<double>(std::chrono::steady_clock::now() - kStart).count();
}

void sleep_until(double t) {
  constexpr double kSpin = 0.0002;  // last 0.2 ms: spin, yielding
  double remaining = t - now();
  if (remaining > kSpin) {
    std::this_thread::sleep_for(std::chrono::duration<double>(remaining - kSpin));
  }
  while (now() < t) std::this_thread::yield();
}

}  // namespace oi
