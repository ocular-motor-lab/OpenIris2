#include "openiris/frame.hpp"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <stdexcept>

namespace oi {

const char* to_string(FrameRole role) {
  switch (role) {
    case FrameRole::Eye: return "eye";
    case FrameRole::Scene: return "scene";
    case FrameRole::Retina: return "retina";
    case FrameRole::Other: return "other";
    case FrameRole::Face: return "face";
  }
  return "other";
}

const char* to_string(CameraClock clock) {
  switch (clock) {
    case CameraClock::Hardware: return "hardware";
    case CameraClock::Simulated: return "simulated";
    case CameraClock::File: return "file";
    case CameraClock::Arrival: return "arrival";
    case CameraClock::ARKit: return "arkit";
    case CameraClock::Varjo: return "varjo";
    case CameraClock::Capture: return "capture";
  }
  return "hardware";
}

double camera_time_zero(CameraClock clock, double given, double first_raw) {
  if (std::isfinite(given)) return given;
  switch (clock) {
    case CameraClock::Simulated:
    case CameraClock::File:
    case CameraClock::Arrival: return 0.0;
    case CameraClock::Hardware:
    case CameraClock::ARKit:
    case CameraClock::Varjo:
    case CameraClock::Capture: return first_raw;
  }
  return first_raw;
}

CameraClock camera_clock_named(const std::string& name) {
  for (CameraClock c : {CameraClock::Hardware, CameraClock::Simulated, CameraClock::File, CameraClock::Arrival, CameraClock::ARKit, CameraClock::Varjo, CameraClock::Capture}) {
    if (name == to_string(c)) return c;
  }
  throw std::invalid_argument("\"" + name + "\" isn't a camera clock (hardware, simulated, file, arrival, arkit, varjo, capture)");
}

const char* to_string(PixelFormat format) {
  switch (format) {
    case PixelFormat::Gray8: return "gray8";
    case PixelFormat::Yuv420: return "yuv420";
  }
  return "gray8";
}

std::size_t frame_bytes(int width, int height, PixelFormat format) {
  const auto w = static_cast<std::size_t>(std::max(width, 0));
  const auto h = static_cast<std::size_t>(std::max(height, 0));
  if (format == PixelFormat::Gray8) return w * h;
  return w * h + 2 * ((w + 1) / 2) * ((h + 1) / 2);
}

void Frame::resize(int width, int height, PixelFormat format) {
  if (width <= 0 || height <= 0 || frame_bytes(width, height, format) > capacity_) {
    throw std::invalid_argument("Frame::resize: size exceeds the pool's frame capacity");
  }
  format_ = format;
  width_ = width;
  height_ = height;
  stride_ = width;
}

namespace {
/// `r` of a `width` × `height` image once turned clockwise by `degrees`.
Rect turned_rect(Rect r, int width, int height, int degrees) {
  switch (degrees) {
    case 90: return {height - (r.y + r.height), r.x, r.height, r.width};
    case 180: return {width - (r.x + r.width), height - (r.y + r.height), r.width, r.height};
    case 270: return {r.y, width - (r.x + r.width), r.height, r.width};
    default: return r;
  }
}
}  // namespace

Rect corrected_rect(Rect r, int width, int height, int degrees, bool mirror) {
  r = turned_rect(r, width, height, degrees);
  if (mirror) r.x = (degrees == 90 || degrees == 270 ? height : width) - (r.x + r.width);
  return r;
}

Rect uncorrected_rect(Rect r, int width, int height, int degrees, bool mirror) {
  if (mirror) r.x = (degrees == 90 || degrees == 270 ? height : width) - (r.x + r.width);
  int turned_width = width, turned_height = height;
  rotated_size(turned_width, turned_height, degrees);
  return turned_rect(r, turned_width, turned_height, (360 - degrees) % 360);
}

namespace {
/// One plane of `w` × `h` bytes (rows `stride` apart) turned clockwise into `out` (packed), then flipped left to right if `flip`.
void turn_plane(const std::uint8_t* in, int w, int h, int stride, int degrees, bool flip, std::uint8_t* out) {
  const int nw = degrees == 90 || degrees == 270 ? h : w;
  for (int y = 0; y < h; ++y) {
    const std::uint8_t* row = in + static_cast<std::ptrdiff_t>(y) * stride;
    for (int x = 0; x < w; ++x) {
      int dx = x, dy = y;
      switch (degrees) {
        case 90: dx = h - 1 - y; dy = x; break;
        case 180: dx = w - 1 - x; dy = h - 1 - y; break;
        case 270: dx = y; dy = w - 1 - x; break;
        default: break;
      }
      if (flip) dx = nw - 1 - dx;
      out[static_cast<std::size_t>(dy) * nw + dx] = row[x];
    }
  }
}
}  // namespace

void Frame::correct(int degrees, bool mirror, int sensor_width, int sensor_height) {
  info_.rotation = degrees;
  info_.mirrored = mirror;
  if (degrees == 0 && !mirror) return;
  const int w = width_, h = height_;
  thread_local std::vector<std::uint8_t> out;  // one per camera thread: no allocation once it has grown
  out.resize(frame_bytes(w, h, format_));
  turn_plane(data_, w, h, stride_, degrees, mirror, out.data());
  const bool swap = degrees == 90 || degrees == 270;
  const int nw = swap ? h : w, nh = swap ? w : h;
  if (color()) {
    const int cw = chroma_width(), ch = chroma_height();
    std::size_t at = static_cast<std::size_t>(nw) * nh;
    for (const std::uint8_t* plane : {u_plane(), v_plane()}) {
      turn_plane(plane, cw, ch, cw, degrees, mirror, out.data() + at);
      at += static_cast<std::size_t>(cw) * ch;
    }
  }
  const Rect roi = corrected_rect(info_.roi, sensor_width, sensor_height, degrees, mirror);
  resize(nw, nh, format_);
  std::copy(out.begin(), out.end(), data_);
  info_.roi = roi;
}

void Frame::rgb(Rect region, std::uint8_t* out, std::size_t out_stride) const {
  if (region.empty() || region.x < 0 || region.y < 0 || region.x + region.width > width_ ||
      region.y + region.height > height_) {
    throw std::invalid_argument("Frame::rgb: the region isn't within the frame");
  }
  for (int y = region.y; y < region.y + region.height; ++y) {
    const std::uint8_t* lum = row(y);
    std::uint8_t* q = out + static_cast<std::size_t>(y - region.y) * out_stride;
    if (!color()) {
      for (int x = region.x; x < region.x + region.width; ++x, q += 3) q[0] = q[1] = q[2] = lum[x];
      continue;
    }
    const std::uint8_t* u = u_row(y / 2);
    const std::uint8_t* v = v_row(y / 2);
    // Full-range BT.601 in 16-bit fixed point: R = Y + 1.402 V', G = Y - 0.344136 U' - 0.714136 V',
    // B = Y + 1.772 U' (U' = U - 128, V' = V - 128), rounded.
    auto clamp = [](int c) { return static_cast<std::uint8_t>(c < 0 ? 0 : c > 255 ? 255 : c); };
    for (int x = region.x; x < region.x + region.width; ++x, q += 3) {
      const int du = u[x / 2] - 128;
      const int dv = v[x / 2] - 128;
      const int l = lum[x];
      q[0] = clamp(l + ((91881 * dv + 32768) >> 16));
      q[1] = clamp(l - ((22554 * du + 46802 * dv + 32768) >> 16));
      q[2] = clamp(l + ((116130 * du + 32768) >> 16));
    }
  }
}

FrameRef& FrameRef::operator=(const FrameRef& other) {
  if (this != &other) {
    other.retain();
    release();
    frame_ = other.frame_;
  }
  return *this;
}

FrameRef& FrameRef::operator=(FrameRef&& other) noexcept {
  if (this != &other) {
    release();
    frame_ = other.frame_;
    other.frame_ = nullptr;
  }
  return *this;
}

void FrameRef::release() {
  if (frame_ && frame_->refs_.fetch_sub(1, std::memory_order_acq_rel) == 1) {
    frame_->pool_->give_back(frame_);
  }
}

FramePool::FramePool(std::size_t count, int max_width, int max_height, PixelFormat format)
    : max_width_(max_width), max_height_(max_height), format_(format) {
  if (count == 0 || max_width <= 0 || max_height <= 0) {
    throw std::invalid_argument("FramePool: count and sizes must be positive");
  }
  const std::size_t bytes = frame_bytes(max_width, max_height, format);
  memory_ = std::make_unique<std::uint8_t[]>(bytes * count);
  frames_.reserve(count);
  free_.reserve(count);
  for (std::size_t i = 0; i < count; ++i) {
    auto frame = std::make_unique<Frame>();
    frame->data_ = memory_.get() + i * bytes;
    frame->capacity_ = bytes;
    frame->width_ = max_width;
    frame->height_ = max_height;
    frame->stride_ = max_width;
    frame->pool_ = this;
    free_.push_back(frame.get());
    frames_.push_back(std::move(frame));
  }
}

FramePool::~FramePool() {
  // Every frame must be back: a FrameRef outliving its pool would point to freed memory.
  assert(available() == capacity() && "FramePool destroyed while frames are still in use");
}

FrameRef FramePool::acquire() {
  Frame* frame = nullptr;
  {
    std::lock_guard lock(mutex_);
    if (free_.empty()) return {};
    frame = free_.back();
    free_.pop_back();
  }
  frame->info_ = {};
  frame->format_ = PixelFormat::Gray8;
  return FrameRef(frame);
}

std::size_t FramePool::available() const {
  std::lock_guard lock(mutex_);
  return free_.size();
}

void FramePool::give_back(Frame* frame) {
  std::lock_guard lock(mutex_);
  free_.push_back(frame);
}

}  // namespace oi
