#include "openiris/frameset.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>

#include "openiris/clock.hpp"

namespace oi {

const char* to_string(Eye eye) { return eye == Eye::Left ? "left" : "right"; }

Rect Corners::bounding_box() const {
  double x0 = xy[0], x1 = xy[0], y0 = xy[1], y1 = xy[1];
  for (int i = 1; i < 4; ++i) {
    x0 = std::min(x0, x(i));
    x1 = std::max(x1, x(i));
    y0 = std::min(y0, y(i));
    y1 = std::max(y1, y(i));
  }
  const int left = static_cast<int>(std::floor(x0)), top = static_cast<int>(std::floor(y0));
  return {left, top, static_cast<int>(std::ceil(x1)) - left, static_cast<int>(std::ceil(y1)) - top};
}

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
