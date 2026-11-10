// Frames and the frame pool (spec 7.2, 8).
//
// All frame memory is allocated once, when the pool is created. A frame is filled by its source,
// then becomes read-only and is shared by reference: FrameRef counts its users and returns the
// frame to the pool when the last one lets go. Passing frames around never allocates.
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <span>
#include <vector>

namespace oi {

/// What a frame shows (spec 8). Frames of any role can be recorded; they're processed only if the
/// profile assigns them a pipeline.
enum class FrameRole : std::uint8_t { Eye, Scene, Retina, Other, Face };

const char* to_string(FrameRole role);

/// A rectangle in full-sensor pixel coordinates (spec 9.1).
struct Rect {
  int x = 0;
  int y = 0;
  int width = 0;
  int height = 0;

  [[nodiscard]] bool empty() const { return width <= 0 || height <= 0; }
  [[nodiscard]] bool contains(int px, int py) const {
    return px >= x && py >= y && px < x + width && py < y + height;
  }
  bool operator==(const Rect&) const = default;
};

/// Everything known about a frame besides its pixels.
struct FrameInfo {
  int camera = 0;                ///< Index of the camera in its source.
  FrameRole role = FrameRole::Eye;
  std::uint64_t frame_number = 0;  ///< From the camera; gaps mean dropped frames.
  double hw_timestamp = 0.0;     ///< Camera clock, seconds.
  double host_timestamp = 0.0;   ///< Host steady clock when the frame arrived, seconds.
  Rect roi;                      ///< Where this image sits on the sensor.
  std::int64_t source_position = -1;  ///< Position in a file (videos, recordings); -1 if live.
  /// The camera's digital input lines at the end of exposure, bit i = line i (Spinnaker cameras:
  /// line 0 is free for a sync signal); -1 if the camera doesn't report them.
  std::int32_t lines = -1;
};

class FramePool;

/// An 8-bit grayscale image with its info. Owned by a FramePool.
class Frame {
 public:
  [[nodiscard]] const FrameInfo& info() const { return info_; }
  [[nodiscard]] int width() const { return width_; }
  [[nodiscard]] int height() const { return height_; }
  [[nodiscard]] int stride() const { return stride_; }  ///< Bytes between rows.
  [[nodiscard]] const std::uint8_t* data() const { return data_; }
  [[nodiscard]] const std::uint8_t* row(int y) const { return data_ + static_cast<std::ptrdiff_t>(y) * stride_; }
  [[nodiscard]] std::uint8_t at(int x, int y) const { return row(y)[x]; }

  // Only the source filling a frame (holding the only reference) may use these.
  FrameInfo& mutable_info() { return info_; }
  std::uint8_t* mutable_data() { return data_; }
  std::uint8_t* mutable_row(int y) { return data_ + static_cast<std::ptrdiff_t>(y) * stride_; }
  /// Sets the image size, up to the pool's capacity. Rows stay tightly packed (stride = width).
  void resize(int width, int height);

 private:
  friend class FramePool;
  friend class FrameRef;

  FrameInfo info_;
  int width_ = 0;
  int height_ = 0;
  int stride_ = 0;
  std::uint8_t* data_ = nullptr;
  std::size_t capacity_ = 0;
  std::atomic<int> refs_{0};
  FramePool* pool_ = nullptr;
};

/// A counted reference to a frame. Copying adds a user; destroying the last one returns the
/// frame to its pool.
class FrameRef {
 public:
  FrameRef() = default;
  FrameRef(const FrameRef& other) : frame_(other.frame_) { retain(); }
  FrameRef(FrameRef&& other) noexcept : frame_(other.frame_) { other.frame_ = nullptr; }
  FrameRef& operator=(const FrameRef& other);
  FrameRef& operator=(FrameRef&& other) noexcept;
  ~FrameRef() { release(); }

  [[nodiscard]] const Frame* get() const { return frame_; }
  const Frame* operator->() const { return frame_; }
  const Frame& operator*() const { return *frame_; }
  explicit operator bool() const { return frame_ != nullptr; }

  /// Writable access, for the source filling a frame it just acquired.
  [[nodiscard]] Frame* writable() const { return frame_; }
  [[nodiscard]] int use_count() const { return frame_ ? frame_->refs_.load() : 0; }
  void reset() {
    release();
    frame_ = nullptr;
  }

 private:
  friend class FramePool;
  explicit FrameRef(Frame* frame) : frame_(frame) { retain(); }
  void retain() const {
    if (frame_) frame_->refs_.fetch_add(1, std::memory_order_relaxed);
  }
  void release();

  Frame* frame_ = nullptr;
};

/// Preallocated frames of up to a maximum size.
class FramePool {
 public:
  FramePool(std::size_t count, int max_width, int max_height);
  ~FramePool();
  FramePool(const FramePool&) = delete;
  FramePool& operator=(const FramePool&) = delete;

  /// A free frame, or an empty reference if all are in use (the caller counts that as a drop).
  [[nodiscard]] FrameRef acquire();

  [[nodiscard]] std::size_t capacity() const { return frames_.size(); }
  [[nodiscard]] std::size_t available() const;
  [[nodiscard]] std::size_t in_use() const { return capacity() - available(); }
  [[nodiscard]] int max_width() const { return max_width_; }
  [[nodiscard]] int max_height() const { return max_height_; }

 private:
  friend class FrameRef;
  void give_back(Frame* frame);

  int max_width_;
  int max_height_;
  std::unique_ptr<std::uint8_t[]> memory_;
  std::vector<std::unique_ptr<Frame>> frames_;
  mutable std::mutex mutex_;
  std::vector<Frame*> free_;
};

}  // namespace oi
