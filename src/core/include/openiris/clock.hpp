// The host clock: one steady time base, in seconds, for everything in a process (spec 17.1).
#pragma once

#include <algorithm>
#include <chrono>
#include <cmath>
#include <deque>
#include <limits>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace oi {

/// The engine's own clock: seconds since the program started (not since a recording began, not the time of day). Every
/// `host_time` is on it (SPEC 9.5).
double now();

/// The time of day at `host_time` seconds on now()'s clock, with its UTC offset and milliseconds, as ISO 8601: for example
/// "2026-11-27T14:32:07.250-08:00". Of 0, the wall-clock anchor of every host_time (the sidecar's `host_time_zero`).
std::string wall_clock_text(double host_time);

/// The engine's clock against the set time (SPEC 9.5): the one conversion between the data's time and another program's clock
/// (the LSL bridge, a stimulus program). A frame set of `time` reached the program at `arrival`, so `arrival - time` is the offset
/// between the clocks plus however long the set took to arrive, which is never negative and smallest when nothing held it up:
/// arrival only ever lags. The fit is a line through the smallest of those in each second of the last half minute (a lower
/// envelope: the bursts, which only add delay, leave it alone), by the median of the slopes between those points and the median of
/// the offsets about it (Theil-Sen: a few seconds that were all delayed don't move it). The cameras' clocks drift against the engine's
/// (50 ppm is 180 ms in an hour), and the slope follows that. `host = time + offset + rate * time`. One place for it; nothing else
/// reads arrival to line things up.
class ClockFit {
 public:
  struct Line {
    bool known = false;  ///< False until the first set.
    double offset = 0;   ///< The engine's clock at set time 0.
    double rate = 0;     ///< How much faster the engine's clock runs than the set time, less 1 (a camera clock 50 ppm fast: -5e-5).
  };

  /// A frame set of set time `time` arrived at `arrival` (the engine's clock). Safe from any thread.
  void add(double time, double arrival) {
    if (!std::isfinite(time) || !std::isfinite(arrival)) return;
    std::lock_guard lock(m_);
    if (!points_.empty() && time < points_.back().time - 1.0) points_.clear();  // a source that started over, or a seek
    const double d = arrival - time;
    const double second = std::floor(time);
    if (points_.empty() || second > points_.back().second) {
      points_.push_back({second, time, d});
      while (points_.size() > kSeconds) points_.pop_front();
      refit();
    } else if (d < points_.back().d) {
      points_.back().time = time;
      points_.back().d = d;
      if (points_.size() < 3) refit();  // before there is a slope to fit, the smallest so far
    }
  }

  /// Forgets what it knows: another run.
  void reset() {
    std::lock_guard lock(m_);
    points_.clear();
    line_ = {};
  }

  [[nodiscard]] Line line() const {
    std::lock_guard lock(m_);
    return line_;
  }
  /// The engine's clock at a set time; NaN until there is a fit.
  [[nodiscard]] double host_of(double time) const {
    const Line l = line();
    return l.known ? time + l.offset + l.rate * time : std::numeric_limits<double>::quiet_NaN();
  }
  /// The set time at a time on the engine's clock; NaN until there is a fit.
  [[nodiscard]] double time_of(double host) const {
    const Line l = line();
    return l.known ? (host - l.offset) / (1.0 + l.rate) : std::numeric_limits<double>::quiet_NaN();
  }

  /// How many seconds of set time the fit looks at.
  static constexpr std::size_t kSeconds = 30;

 private:
  struct Point {
    double second;  // the second of set time it is for
    double time;    // the set time of its least delayed set
    double d;       // that set's arrival less its time
  };
  static double median(std::vector<double>& v) {
    const std::size_t mid = v.size() / 2;
    std::nth_element(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(mid), v.end());
    return v[mid];
  }
  void refit() {
    line_.known = !points_.empty();
    if (points_.size() < 3) {  // no slope yet: the smallest offset
      double smallest = std::numeric_limits<double>::infinity();
      for (const auto& p : points_) smallest = std::min(smallest, p.d);
      line_.offset = smallest;
      line_.rate = 0;
      return;
    }
    // The seconds that are complete (the newest has only its first sets so far).
    const std::size_t n = points_.size() - 1;
    std::vector<double> slopes, offsets;
    for (std::size_t i = 0; i < n; ++i) {
      for (std::size_t j = i + 1; j < n; ++j) {
        if (points_[j].time - points_[i].time >= 2.0) slopes.push_back((points_[j].d - points_[i].d) / (points_[j].time - points_[i].time));
      }
    }
    line_.rate = slopes.empty() ? 0.0 : median(slopes);
    for (std::size_t i = 0; i < n; ++i) offsets.push_back(points_[i].d - line_.rate * points_[i].time);
    line_.offset = median(offsets);
  }

  mutable std::mutex m_;
  std::deque<Point> points_;
  Line line_;
};

/// Sleeps until a time on the now() clock. Sleeps most of the way, then spins briefly, because
/// operating system sleeps overshoot by up to a millisecond or more.
void sleep_until(double t);

}  // namespace oi
