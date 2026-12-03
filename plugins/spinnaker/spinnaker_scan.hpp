// The whole sensor of a camera that streams a window of it, apart from the SDK so it is tested on any computer. A Teledyne camera can't
// change the size of its window while it streams, and stopping the stream to do so breaks what the cameras triggered together share (their
// frame numbers start again, so their frames no longer pair): what it can do while it streams is move the window. So the sensor is taken in
// tiles the size of the window: the window moves to each place, a frame that came from there is copied into the picture, and the window
// goes back. The frames go on to the pipeline all the while, as they do when someone moves the ROI by hand. spinnaker_source.cpp does the
// moving, on the camera's own thread, as everything done to a camera is.
#pragma once

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace oi::spinnaker {

/// What a camera lets a scan know: the sensor, its window, and where the window can sit.
struct ScanLimits {
  int sensor_w = 0, sensor_h = 0;
  int tile_w = 0, tile_h = 0;  ///< The window.
  int x_inc = 1, y_inc = 1;    ///< The steps its place goes in.
  int x_max = 0, y_max = 0;    ///< The farthest it can sit.
};

/// The places of the window along one axis that cover the sensor: from 0 in steps of the window's own size (down to the camera's step),
/// the last at the farthest the window can sit (a place the camera has: a multiple of its step), which is where it ends at the sensor's
/// edge, or short of it by less than a step. The windows overlap there.
inline std::vector<int> scan_places(int sensor, int tile, int inc, int max) {
  inc = std::max(1, inc);
  max = max / inc * inc;
  const int step = std::max(inc, tile / inc * inc);
  std::vector<int> places{0};
  while (places.back() + tile < sensor && places.back() < max) places.push_back(std::min(places.back() + step, max));
  return places;
}

/// What the scan asks of the camera after a frame.
struct ScanStep {
  enum class Do : std::uint8_t {
    Wait,  ///< Nothing: the frame was not the one wanted (it was on its way from before the window moved).
    Move,  ///< Move the window to (x, y).
    Done   ///< The sensor is taken: put the window back at (x, y), where it was.
  };
  Do what = Do::Wait;
  int x = 0, y = 0;
};

/// The tiles of the sensor, one after another. The frames give the picture: a tile is taken from a frame that says it came from the place
/// the window was moved to (the frames that were on their way keep the old place), so every pixel is of the sensor's own place, whatever
/// the delay.
class SensorScan {
 public:
  SensorScan(const ScanLimits& limits, int start_x, int start_y)
      : limits_(limits),
        xs_(scan_places(limits.sensor_w, limits.tile_w, limits.x_inc, limits.x_max)),
        ys_(scan_places(limits.sensor_h, limits.tile_h, limits.y_inc, limits.y_max)),
        start_x_(start_x),
        start_y_(start_y),
        image_(static_cast<std::size_t>(std::max(0, limits.sensor_w)) * static_cast<std::size_t>(std::max(0, limits.sensor_h)), 255) {
    // The window may be where the first tile is: no move.
    if (start_x == xs_.front() && start_y == ys_.front()) moved(start_x, start_y);
  }

  [[nodiscard]] int tiles() const { return static_cast<int>(xs_.size() * ys_.size()); }
  [[nodiscard]] int taken() const { return taken_; }
  /// The sensor, row after row, `sensor_w` × `sensor_h`. What no tile covered is white (255: not a dark pupil).
  [[nodiscard]] const std::vector<std::uint8_t>& image() const { return image_; }
  /// Not empty: the scan can't go on, and why.
  [[nodiscard]] const std::string& problem() const { return problem_; }

  /// A frame came, `width` × `height` from a window at (x, y): what to do now.
  ScanStep on_frame(int x, int y, int width, int height, const std::uint8_t* pixels, std::size_t stride) {
    if (width != limits_.tile_w || height != limits_.tile_h) {
      problem_ = "a frame of " + std::to_string(width) + " x " + std::to_string(height) + " came, not the window's " +
                 std::to_string(limits_.tile_w) + " x " + std::to_string(limits_.tile_h);
      return {ScanStep::Do::Done, start_x_, start_y_};
    }
    if (!asked_) return move();
    if (x != at_x_ || y != at_y_) return {};
    for (int row = 0; row < height; ++row) {
      const int dy = y + row;
      if (dy < 0 || dy >= limits_.sensor_h) continue;
      const int from = std::max(0, -x);
      const int count = std::min(width, limits_.sensor_w - x) - from;
      if (count <= 0) continue;
      std::memcpy(image_.data() + static_cast<std::size_t>(dy) * static_cast<std::size_t>(limits_.sensor_w) + static_cast<std::size_t>(x + from),
                  pixels + static_cast<std::size_t>(row) * stride + static_cast<std::size_t>(from), static_cast<std::size_t>(count));
    }
    ++taken_;
    asked_ = false;
    if (taken_ >= tiles()) return {ScanStep::Do::Done, start_x_, start_y_};
    return move();
  }

  /// The window was moved as asked: where it really sits (a camera's steps may have changed the place).
  void moved(int x, int y) {
    asked_ = true;
    at_x_ = x;
    at_y_ = y;
  }

 private:
  ScanStep move() const {
    const auto i = static_cast<std::size_t>(taken_);
    return {ScanStep::Do::Move, xs_[i % xs_.size()], ys_[i / xs_.size()]};
  }

  ScanLimits limits_;
  std::vector<int> xs_, ys_;
  int start_x_ = 0, start_y_ = 0;
  std::vector<std::uint8_t> image_;
  int taken_ = 0;
  bool asked_ = false;  // the window has been moved to the place of the tile to take next
  int at_x_ = 0, at_y_ = 0;
  std::string problem_;
};

/// One request for the sensor's picture, from the thread that wants it to the camera's own thread that takes it. The first thread `wait()`s; the
/// camera's thread offers `on_frame` each frame, and moves the window when it is asked to (the camera is read and set on its own thread only).
class SensorGrab {
 public:
  /// The camera, as the camera's thread sees it. Each may throw std::exception: the scan then stops, with that as the reason.
  class Camera {
   public:
    virtual ~Camera() = default;
    virtual ScanLimits limits() = 0;
    virtual std::pair<int, int> place() = 0;                  ///< Where the window sits now.
    virtual std::pair<int, int> move(int x, int y) = 0;       ///< Moves it; where it sits then (the camera's steps).
  };

  /// The sensor, row after row.
  struct Picture {
    int width = 0, height = 0;
    std::vector<std::uint8_t> pixels;
  };

  /// The camera's thread, with a frame (`width` × `height` pixels, `stride` bytes a row, from a window at (x, y)). True when there is
  /// nothing more to do for this request (taken, failed or given up): it can be dropped.
  bool on_frame(Camera& camera, int x, int y, int width, int height, const std::uint8_t* pixels, std::size_t stride) {
    std::lock_guard lock(m_);
    if (state_ != State::Taking && state_ != State::GivenUp) return true;
    try {
      if (!scan_) {
        limits_ = camera.limits();
        std::tie(start_x_, start_y_) = camera.place();
        scan_.emplace(limits_, start_x_, start_y_);
      }
      if (state_ == State::GivenUp) {  // the waiting thread went away: the window back, and that is all
        (void)camera.move(start_x_, start_y_);
        return true;
      }
      const ScanStep step = scan_->on_frame(x, y, width, height, pixels, stride);
      switch (step.what) {
        case ScanStep::Do::Wait:
          return false;
        case ScanStep::Do::Move: {
          const auto [ax, ay] = camera.move(step.x, step.y);
          scan_->moved(ax, ay);
          return false;
        }
        case ScanStep::Do::Done:
          (void)camera.move(step.x, step.y);
          if (scan_->problem().empty()) {
            state_ = State::Taken;
          } else {
            state_ = State::Failed;
            why_ = scan_->problem();
          }
          cv_.notify_all();
          return true;
      }
    } catch (const std::exception& e) {
      state_ = State::Failed;
      why_ = e.what();
      try {
        if (scan_) (void)camera.move(start_x_, start_y_);
      } catch (const std::exception&) {
      }
      cv_.notify_all();
      return true;
    }
    return false;
  }

  /// The thread that asked: waits up to `seconds` for the picture. Throws std::runtime_error with why when the scan failed or took longer (the
  /// camera's thread then puts the window back at its next frame).
  Picture wait(double seconds) {
    std::unique_lock lock(m_);
    if (!cv_.wait_for(lock, std::chrono::duration<double>(seconds), [&] { return state_ != State::Taking; })) {
      state_ = State::GivenUp;
      throw std::runtime_error("the camera did not give the tiles of its sensor in " + std::to_string(seconds) + " s (it moves its window, and a frame from each place must come)");
    }
    if (state_ == State::Failed) throw std::runtime_error(why_);
    return {limits_.sensor_w, limits_.sensor_h, scan_->image()};
  }

 private:
  enum class State : std::uint8_t { Taking, Taken, Failed, GivenUp };

  std::mutex m_;
  std::condition_variable cv_;
  State state_ = State::Taking;
  std::optional<SensorScan> scan_;
  ScanLimits limits_;
  std::string why_;
  int start_x_ = 0, start_y_ = 0;  // where the window was when the scan began
};

}  // namespace oi::spinnaker
