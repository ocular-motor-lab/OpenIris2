#include "openiris/frameset.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>

#include "openiris/clock.hpp"

namespace oi {

const char* to_string(Eye eye) { return eye_key(index(eye)); }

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

std::string wall_clock_text(double host_time) {
  // The system clock now, less how long ago `host_time` was on the steady clock: the two clocks are read together.
  const auto at = std::chrono::system_clock::now() + std::chrono::duration_cast<std::chrono::system_clock::duration>(std::chrono::duration<double>(host_time - now()));
  const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(at.time_since_epoch());
  const std::time_t seconds = std::chrono::system_clock::to_time_t(std::chrono::system_clock::time_point(std::chrono::duration_cast<std::chrono::seconds>(ms)));
  const long millis = static_cast<long>(((ms.count() % 1000) + 1000) % 1000);
  std::tm tm{};
#if defined(_WIN32)
  localtime_s(&tm, &seconds);
#else
  localtime_r(&seconds, &tm);
#endif
  char zone[8] = "+00:00";
  char buf[64];
  std::strftime(buf, sizeof buf, "%z", &tm);  // "-0800"
  if (std::strlen(buf) == 5) std::snprintf(zone, sizeof zone, "%c%c%c:%c%c", buf[0], buf[1], buf[2], buf[3], buf[4]);
  char text[64];
  std::strftime(text, sizeof text, "%Y-%m-%dT%H:%M:%S", &tm);
  char out[96];
  std::snprintf(out, sizeof out, "%s.%03ld%s", text, millis, zone);
  return out;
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
