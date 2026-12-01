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
    if (fixed_) return;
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
    fixed_ = false;
  }

  /// The set time is on the engine's clock already, from `offset` (D560: the cameras' clocks mapped onto it): the line is that
  /// offset at the engine's own rate, exactly, and arrivals no longer move it. Until reset().
  void fix(double offset) {
    std::lock_guard lock(m_);
    points_.clear();
    line_ = {true, offset, 0.0};
    fixed_ = true;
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
  bool fixed_ = false;
};

/// One camera's clock mapped onto the engine's (D560, SPEC 9.5): a frame's time on the engine's clock from its own `hw_timestamp`,
/// so it has the camera clock's precision (microseconds) at the engine's pace (the camera's crystal runs some parts per million
/// off it). The line is fitted on clock latches when the camera gives them (its clock read at a known moment of the engine's: no
/// transfer delay), else on the frames' earliest arrivals (ClockFit's lower envelope, which stays late by the shortest transfer).
/// The mapping is a line made of pieces that meet: once a second it turns toward the newest fit, closing the gap over about
/// kSlewSeconds and never faster than kMaxSlew, so a frame's time never jumps and never goes back. The engine's sync thread feeds
/// and asks it; line() is safe from any thread.
class CameraClockMap {
 public:
  /// The piece in use: the line through (`hw`, `host`) at `rate` (engine seconds per camera second), and what it was fitted on.
  struct Line {
    std::string method;  ///< "latch", "arrivals", or empty before the first frame
    double hw = std::numeric_limits<double>::quiet_NaN();
    double host = std::numeric_limits<double>::quiet_NaN();
    double rate = std::numeric_limits<double>::quiet_NaN();
  };

  static constexpr double kUpdateSeconds = 1.0;  // how often the mapping turns toward the fit (camera seconds)
  static constexpr double kSlewSeconds = 10.0;   // over how long it closes the gap to the fit
  static constexpr double kMaxSlew = 1e-3;       // the most it turns to close it (1000 ppm: 1 ms a second)
  static constexpr double kMaxGap = 0.25;        // a gap this large is not drift (a clock reset): start over from the fit
  static constexpr double kLatchRoundTrip = 2e-3;  // a latch that took longer to ask is too uncertain to use

  /// Forgets everything: another run.
  void reset() {
    arrivals_.reset();
    latches_.reset();
    have_ref_ = false;
    have_piece_ = false;
    std::lock_guard lock(m_);
    line_ = {};
  }
  /// A frame the camera timed `hw` (its clock, s) reached the engine at `host` (now()'s clock).
  void add_arrival(double hw, double host) {
    if (!std::isfinite(hw) || !std::isfinite(host) || host <= 0) return;
    if (!have_ref_) set_ref(hw);
    arrivals_.add(hw - hw0_, host);
  }
  /// The camera's clock read `hw` between `host_before` and `host_after` (ClockLatch).
  void add_latch(double hw, double host_before, double host_after) {
    if (!std::isfinite(hw) || !(host_after >= host_before) || host_after - host_before > kLatchRoundTrip) return;
    if (!have_ref_) set_ref(hw);
    latches_.add(hw - hw0_, 0.5 * (host_before + host_after));
  }
  /// `hw` on the engine's clock (NaN before anything was added). Call with the frames' times in order.
  double map(double hw) {
    if (!have_ref_ || !std::isfinite(hw)) return std::numeric_limits<double>::quiet_NaN();
    const double x = hw - hw0_;
    const bool by_latch = latches_.line().known;
    const ClockFit::Line l = (by_latch ? latches_ : arrivals_).line();
    if (!l.known) return std::numeric_limits<double>::quiet_NaN();
    const double target = x + l.offset + l.rate * x;
    const double fit_rate = 1.0 + l.rate;
    if (!have_piece_ || x < piece_x_ - kMaxGap) {
      start_piece(x, target, fit_rate);
    } else if (x >= next_update_) {
      const double here = value(x);
      const double gap = target - here;
      if (std::abs(gap) > kMaxGap) {
        start_piece(x, target, fit_rate);
      } else {
        start_piece(x, here, fit_rate + std::clamp(gap / kSlewSeconds, -kMaxSlew, kMaxSlew));
      }
    }
    {
      std::lock_guard lock(m_);
      line_ = {by_latch ? "latch" : "arrivals", piece_x_ + hw0_, piece_host_, piece_rate_};
    }
    return value(x);
  }
  [[nodiscard]] Line line() const {
    std::lock_guard lock(m_);
    return line_;
  }

 private:
  void set_ref(double hw) {
    hw0_ = hw;
    have_ref_ = true;
  }
  void start_piece(double x, double host, double rate) {
    piece_x_ = x;
    piece_host_ = host;
    piece_rate_ = rate;
    have_piece_ = true;
    next_update_ = x + kUpdateSeconds;
  }
  [[nodiscard]] double value(double x) const { return piece_host_ + piece_rate_ * (x - piece_x_); }

  ClockFit arrivals_;  // camera time from hw0_ against arrival
  ClockFit latches_;   // camera time from hw0_ against the latch's moment
  bool have_ref_ = false;
  double hw0_ = 0;  // the first camera time seen: what x counts from, so the fits work on small numbers
  bool have_piece_ = false;
  double piece_x_ = 0, piece_host_ = 0, piece_rate_ = 1, next_update_ = 0;
  mutable std::mutex m_;
  Line line_;
};

/// Sleeps until a time on the now() clock. Sleeps most of the way, then spins briefly, because
/// operating system sleeps overshoot by up to a millisecond or more.
void sleep_until(double t);

}  // namespace oi
