// Seeking a file source with several cameras together (SPEC 16). Each camera is grabbed on its own
// thread, and the frame sets pair the cameras' frames by number: the n-th of each. A seek applied
// by each camera at its next grab landed, when it came between two cameras' grabs, at the n-th
// frame of one and the (n+1)-th of the other, and every set after it paired frames a step apart in
// the file (the PI, 2026-11-17: "when scrolling the images of the two eyes are out of sync"). Here a
// seek is applied by every camera at the same frame: the next one no camera has given yet.
#pragma once

#include <algorithm>
#include <cstdint>
#include <deque>
#include <mutex>
#include <optional>
#include <vector>

namespace oi {

class SeekTogether {
 public:
  explicit SeekTogether(int cameras = 1) : applied_(static_cast<std::size_t>(std::max(cameras, 1)), 0) {}

  /// A seek to `target`, applied by every camera at the frame numbered `at` (the next frame no
  /// camera has given: the most any camera has given so far). The source calls it with its
  /// cameras' grabs held, so `at` is the same for all.
  void request(std::int64_t target, std::uint64_t at) {
    std::lock_guard lock(m_);
    seeks_.push_back({next_id_++, at, target});
  }

  /// For a camera about to give its frame numbered `index`: where to go first, when a seek
  /// applies from this frame on (the newest one that does, of those it hasn't applied).
  [[nodiscard]] std::optional<std::int64_t> due(int camera, std::uint64_t index) {
    std::lock_guard lock(m_);
    auto& applied = applied_.at(static_cast<std::size_t>(camera));
    std::optional<std::int64_t> to;
    for (const auto& s : seeks_) {
      if (s.id <= applied || s.at > index) continue;
      to = s.target;
      applied = s.id;
    }
    // Forget those every camera has applied.
    std::uint64_t all = applied;
    for (auto a : applied_) all = std::min(all, a);
    while (!seeks_.empty() && seeks_.front().id <= all) seeks_.pop_front();
    return to;
  }

  /// The cameras count their frames from 0 again (the source starting): a seek not applied yet
  /// (one before starting: a file that ended goes back to its start) applies at the first frame.
  void restart() {
    std::lock_guard lock(m_);
    for (auto& s : seeks_) s.at = 0;
  }

 private:
  struct Seek {
    std::uint64_t id = 0;
    std::uint64_t at = 0;
    std::int64_t target = 0;
  };
  std::mutex m_;
  std::deque<Seek> seeks_;
  std::vector<std::uint64_t> applied_;  // per camera: the last seek applied
  std::uint64_t next_id_ = 1;
};

}  // namespace oi
