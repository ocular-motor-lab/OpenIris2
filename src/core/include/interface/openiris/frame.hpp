// Frames and the frame pool (spec 7.2, 8).
//
// All frame memory is allocated once, when the pool is created. A frame is filled by its source,
// then becomes read-only and is shared by reference: FrameRef counts its users and returns the
// frame to the pool when the last one lets go. Passing frames around never allocates.
//
// Every frame has a full-resolution 8-bit luminance plane: what data(), row() and at() give, in
// any pixel format (SPEC 8.1). A color frame (yuv420) also has two color planes, which a step that
// uses color reads, converting only the region it needs (rgb()).
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace oi {

/// What a frame shows (spec 8). Frames of any role can be recorded; they're processed only if the
/// profile assigns them a pipeline.
enum class FrameRole : std::uint8_t { Eye, Scene, Retina, Other, Face };

const char* to_string(FrameRole role);

/// What a camera's `hw_timestamp` measures (SPEC 9.5): a frame's own time differs by source, so each camera says which one it
/// has, in the sidecar's `source.cameras[].clock`. A played recording has the clock of the camera that was recorded.
enum class CameraClock : std::uint8_t {
  Hardware,   ///< The camera's own counter, free-running on its own epoch (a Teledyne camera's, in ns).
  Simulated,  ///< A simulation's time, from 0 (the rendered and the synthetic eyes).
  File,       ///< The frame's place in a video file over the file's frame rate, from 0.
  Arrival,    ///< When the frame reached the program: a camera with no clock of its own (a webcam).
  ARKit,      ///< ARKit's (an OMLab Mobile recording's).
  Varjo,      ///< Varjo's (a headset's).
  Capture,    ///< The operating system's capture clock: when a standard camera took the frame, on an epoch of its own, free of the transfer's delay (macOS's: host time).
};

const char* to_string(CameraClock clock);  ///< "hardware", "simulated", "file", "arrival", "arkit", "varjo", "capture"
/// The raw camera time that is time 0 for a camera (SPEC 9.5): `given` where its source knows it (a recording gives the recorded
/// session's, so a replay has the same times), else 0 for the clocks that start at 0 or have no physical time (`simulated`, `file`:
/// used as given; `arrival`: the engine's clock, not zeroed), else `first_raw`, the camera's time at the source's first set
/// (`hardware`, `varjo`, `arkit`: epochs of their own).
[[nodiscard]] double camera_time_zero(CameraClock clock, double given, double first_raw);
/// The clock `to_string` names; throws std::invalid_argument for any other word.
CameraClock camera_clock_named(const std::string& name);

/// How a frame's pixels are stored (SPEC 8.1).
enum class PixelFormat : std::uint8_t {
  Gray8,   ///< 8-bit luminance only.
  Yuv420,  ///< The luminance, then a U and a V plane at half the width and height (rounded up),
           ///< one value per 2 x 2 block of pixels: I420, full-range BT.601, the luminance
           ///< exactly as bgr_to_gray() gives it (video_source.hpp).
};

const char* to_string(PixelFormat format);  ///< "gray8", "yuv420"
/// Bytes a frame of that size and format takes.
std::size_t frame_bytes(int width, int height, PixelFormat format);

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
  std::uint64_t frame_number = 0;  ///< The camera's own count of its frames (a hardware counter where it has one): a gap is frames lost.
  double hw_timestamp = 0.0;     ///< The camera's own clock, in seconds; what it measures differs by source (CameraClock).
  double host_timestamp = 0.0;   ///< The engine's own clock when the frame arrived, in seconds since the program started (now()).
  /// The frame's time on the data's timeline (SPEC 9.5), in seconds from set time 0: its camera's clock mapped onto the engine's
  /// (D560), or the camera's own time less its zero; a frame set's time is the mean of its frames'. The engine gives it where it
  /// makes the frame sets; a source that knows it already gives it (a recording played again: `_frames.tsv`'s `time`). NaN until then.
  double time = std::numeric_limits<double>::quiet_NaN();
  Rect roi;                      ///< Where this image sits on the sensor.
  int rotation = 0;              ///< Degrees it was turned clockwise at the grab (CameraRig::rotation): 0, 90, 180 or 270.
  bool mirrored = false;         ///< It was then flipped left to right at the grab (CameraRig::mirror): a camera behind a hot mirror.
  std::int64_t source_position = -1;  ///< Position in a file (videos, recordings); -1 if live.
  /// The camera's digital input lines at the end of exposure, bit i = line i (Spinnaker cameras:
  /// line 0 is free for a sync signal); -1 if the camera doesn't report them.
  std::int32_t lines = -1;
  /// What the camera actually used for this frame, not what was asked for (PLUGINS-SPEC 8.15):
  /// the exposure time in ms and the gain in dB. NaN: the camera can't say (never the setting in its
  /// place, so a camera that limits a request is seen doing it). A source that simulates a camera
  /// gives what it simulates.
  double exposure_ms = std::numeric_limits<double>::quiet_NaN();
  double gain_db = std::numeric_limits<double>::quiet_NaN();
};

/// A camera's mounting (CameraRig::rotation, then CameraRig::mirror's flip left to right): where a rectangle of a
/// `width` × `height` sensor image goes once the frame is turned clockwise by `degrees` (0, 90, 180 or 270) and flipped
/// when `mirror`, and where a rectangle of the corrected image was on the sensor.
[[nodiscard]] Rect corrected_rect(Rect r, int width, int height, int degrees, bool mirror);
[[nodiscard]] Rect uncorrected_rect(Rect r, int width, int height, int degrees, bool mirror);
/// The size of a `width` × `height` image once turned by `degrees` (the flip leaves it).
inline void rotated_size(int& width, int& height, int degrees) {
  if (degrees == 90 || degrees == 270) std::swap(width, height);
}

class FramePool;

/// An image with its info: 8-bit luminance, and color planes in a color format. Owned by a
/// FramePool.
class Frame {
 public:
  [[nodiscard]] const FrameInfo& info() const { return info_; }
  [[nodiscard]] PixelFormat format() const { return format_; }
  [[nodiscard]] bool color() const { return format_ == PixelFormat::Yuv420; }
  [[nodiscard]] int width() const { return width_; }
  [[nodiscard]] int height() const { return height_; }
  // The luminance, in every format.
  [[nodiscard]] int stride() const { return stride_; }  ///< Bytes between rows.
  [[nodiscard]] const std::uint8_t* data() const { return data_; }
  [[nodiscard]] const std::uint8_t* row(int y) const { return data_ + static_cast<std::ptrdiff_t>(y) * stride_; }
  [[nodiscard]] std::uint8_t at(int x, int y) const { return row(y)[x]; }

  // The color planes (yuv420 only): (width + 1) / 2 x (height + 1) / 2, the value of pixels
  // (2 cx, 2 cy) to (2 cx + 1, 2 cy + 1).
  [[nodiscard]] int chroma_width() const { return (width_ + 1) / 2; }
  [[nodiscard]] int chroma_height() const { return (height_ + 1) / 2; }
  [[nodiscard]] int chroma_stride() const { return chroma_width(); }
  [[nodiscard]] const std::uint8_t* u_row(int cy) const { return u_plane() + static_cast<std::ptrdiff_t>(cy) * chroma_stride(); }
  [[nodiscard]] const std::uint8_t* v_row(int cy) const { return v_plane() + static_cast<std::ptrdiff_t>(cy) * chroma_stride(); }

  /// A region (frame pixels, within the frame) as packed RGB, 3 bytes a pixel, rows `out_stride`
  /// bytes apart: full-range BT.601, each pixel's luminance with its 2 x 2 block's color. A gray
  /// frame gives R = G = B = luminance, so a step that can use color reads any frame the same way.
  /// Throws std::invalid_argument if the region isn't within the frame.
  void rgb(Rect region, std::uint8_t* out, std::size_t out_stride) const;

  // Only the source filling a frame (holding the only reference) may use these.
  FrameInfo& mutable_info() { return info_; }
  std::uint8_t* mutable_data() { return data_; }
  std::uint8_t* mutable_row(int y) { return data_ + static_cast<std::ptrdiff_t>(y) * stride_; }
  std::uint8_t* mutable_u_row(int cy) { return const_cast<std::uint8_t*>(u_row(cy)); }
  std::uint8_t* mutable_v_row(int cy) { return const_cast<std::uint8_t*>(v_row(cy)); }
  /// Sets the image size and format, up to the pool's capacity (frame_bytes()). Rows stay tightly
  /// packed (stride = width), the color planes after the luminance.
  void resize(int width, int height, PixelFormat format = PixelFormat::Gray8);
  /// Corrects the image for how its camera is mounted, in one pass: turns it clockwise by `degrees` (0, 90, 180, 270), then flips
  /// it left to right when `mirror`, its colors too, and `info().roi` with it (on a sensor of `sensor_width` × `sensor_height`
  /// as it was). Only the source filling a frame may.
  void correct(int degrees, bool mirror, int sensor_width, int sensor_height);

 private:
  friend class FramePool;
  friend class FrameRef;

  [[nodiscard]] const std::uint8_t* u_plane() const { return data_ + static_cast<std::ptrdiff_t>(stride_) * height_; }
  [[nodiscard]] const std::uint8_t* v_plane() const {
    return u_plane() + static_cast<std::ptrdiff_t>(chroma_stride()) * chroma_height();
  }

  FrameInfo info_;
  PixelFormat format_ = PixelFormat::Gray8;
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

/// Preallocated frames of up to a maximum size, in a format: a yuv420 pool's frames can hold
/// color (1.5 bytes a pixel), a gray8 pool's only luminance.
class FramePool {
 public:
  FramePool(std::size_t count, int max_width, int max_height, PixelFormat format = PixelFormat::Gray8);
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
  [[nodiscard]] PixelFormat format() const { return format_; }

 private:
  friend class FrameRef;
  void give_back(Frame* frame);

  int max_width_;
  int max_height_;
  PixelFormat format_;
  std::unique_ptr<std::uint8_t[]> memory_;
  std::vector<std::unique_ptr<Frame>> frames_;
  mutable std::mutex mutex_;
  std::vector<Frame*> free_;
};

}  // namespace oi
