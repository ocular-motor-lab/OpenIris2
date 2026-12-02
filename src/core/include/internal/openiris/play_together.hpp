// Playing a file source's cameras together (SPEC 16.4). Each camera's file is read on its own
// thread, and the frame sets pair the cameras' frames by number: the n-th of each. So what a frame
// shows is decided by its number, the same for every camera: a seek, a pause or a resume applies
// from the next frame none has given, whichever camera reads first; every camera starts from the
// same place; and the n-th frame is due at the same time for all.
//
// Decided by each camera at its next read, they came between two cameras' reads of the same frame
// and split the pair, and the frame sets paired frames a step apart in the file until the next
// seek: a seek (fixed 2026-11-17: the PI, "when scrolling the images of the two eyes are out of
// sync"), then a pause (2026-11-21: one camera read on, the other held). So did a stop with one
// camera a frame ahead (2026-11-21). Each camera paced on its own, one held up for more than half a
// second (a slow read) started its clock afresh and stayed behind: past 64 frames, the most a frame
// waits for its partner, no frame set was made again (2026-11-21).
#pragma once

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <deque>
#include <mutex>
#include <optional>
#include <vector>

#include "openiris/clock.hpp"

namespace oi {

class PlayTogether {
 public:
  /// `rate`: the file's frames per second.
  PlayTogether(int cameras, double rate) : cams_(static_cast<std::size_t>(std::max(cameras, 1))), rate_(rate) {}

  /// How a camera gives its next frame.
  struct Next {
    std::uint64_t number = 0;          ///< its frames counted from 0 at the start, as every camera counts
    std::optional<std::int64_t> seek;  ///< go here first: a seek applies from this frame on
    bool hold = false;                 ///< paused: the camera doesn't move on in the file
  };

  /// When a camera's next frame is due on the host clock (now()), asked before next(): the same for
  /// every camera, set by the first to ask. The gap after a frame follows whether it held: the
  /// file's rate playing in real time, about 30 a second paused (the frame processed again), none
  /// playing as fast as possible. A camera that fell behind gets times already past and catches up.
  /// When the first to ask is more than half a second late, every camera starts afresh from now.
  [[nodiscard]] double due(int camera) {
    std::lock_guard lock(m_);
    const Camera& c = cams_.at(static_cast<std::size_t>(camera));
    const std::uint64_t n = c.given;
    if (n >= due_first_ && n < due_first_ + due_.size()) return due_[n - due_first_];
    const double t_now = now();
    double t = t_now;
    if (!due_.empty() && n == due_first_ + due_.size()) {
      t = due_.back() + (c.paused ? 1.0 / 30.0 : real_time_ ? 1.0 / rate_ : 0.0);
      if (t < t_now - 0.5) t = t_now;
    } else {
      due_.clear();  // the first frame (or a camera that gave one without asking)
      due_first_ = n;
    }
    due_.push_back(t);
    // Kept from the slowest camera's next frame on, and the newest.
    std::uint64_t slowest = n;
    for (const auto& other : cams_) slowest = std::min(slowest, other.given);
    while (due_.size() > 1 && due_first_ < slowest) {
      due_.pop_front();
      ++due_first_;
    }
    return t;
  }

  /// For a camera about to give a frame: its number, and how to give it. The number and the
  /// changes it takes are decided together, so a change asked for at any time reaches every camera
  /// at the same frame.
  [[nodiscard]] Next next(int camera) {
    std::lock_guard lock(m_);
    Camera& c = cams_.at(static_cast<std::size_t>(camera));
    Next out;
    out.number = c.given++;
    for (const auto& change : changes_) {
      if (change.id <= c.applied) continue;
      if (change.at > out.number) break;  // they're in order of `at`
      if (change.seek) out.seek = change.seek;
      if (change.paused) c.paused = *change.paused;
      c.applied = change.id;
    }
    out.hold = c.paused;
    // Forget those every camera has taken.
    std::uint64_t all = c.applied;
    for (const auto& other : cams_) all = std::min(all, other.applied);
    while (!changes_.empty() && changes_.front().id <= all) changes_.pop_front();
    return out;
  }

  /// A seek to `target`, from the next frame no camera has given.
  void seek(std::int64_t target) {
    std::lock_guard lock(m_);
    add({.seek = target});
  }

  /// Paused or playing, from the next frame no camera has given.
  void set_paused(bool paused) {
    std::lock_guard lock(m_);
    paused_.store(paused);
    add({.paused = paused});
  }
  /// The newest asked for (the frames take it when they reach it).
  [[nodiscard]] bool paused() const { return paused_.load(); }

  /// The cameras count from 0 again (the source starting), all from the same place in the file: a
  /// seek not every camera has taken (one asked for while stopped: a file that ended goes back to
  /// its start), or else `resume`, the frame the source would give next. A camera stopped a frame
  /// ahead of the others would otherwise start, and stay, a frame apart. `real_time`: paced at the
  /// file's rate, or as fast as possible.
  void restart(std::int64_t resume, bool real_time) {
    std::lock_guard lock(m_);
    real_time_ = real_time;
    due_.clear();
    due_first_ = 0;
    std::int64_t from = resume;
    for (const auto& change : changes_) {
      if (change.seek) from = *change.seek;
    }
    changes_.clear();
    for (auto& c : cams_) {
      c.given = 0;
      c.applied = next_id_ - 1;
      c.paused = paused_.load();
    }
    add({.seek = from});
  }

 private:
  struct Change {
    std::uint64_t id = 0;
    std::uint64_t at = 0;  // the frame number it applies from
    std::optional<std::int64_t> seek;
    std::optional<bool> paused;
  };
  struct Camera {
    std::uint64_t given = 0;    // frames given since the start
    std::uint64_t applied = 0;  // the last change taken
    bool paused = false;        // as its frames have it
  };

  // With the lock held: from the next frame none has given (the most any has given).
  void add(Change change) {
    change.id = next_id_++;
    for (const auto& c : cams_) change.at = std::max(change.at, c.given);
    changes_.push_back(change);
  }

  std::mutex m_;
  std::deque<Change> changes_;
  std::vector<Camera> cams_;
  std::uint64_t next_id_ = 1;
  std::atomic<bool> paused_{false};
  double rate_ = 30.0;
  bool real_time_ = true;
  std::deque<double> due_;       // when frames due_first_, due_first_ + 1… are due
  std::uint64_t due_first_ = 0;
};

}  // namespace oi
