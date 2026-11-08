#include "openiris/frame.hpp"

#include <cassert>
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

void Frame::resize(int width, int height) {
  if (width <= 0 || height <= 0 ||
      static_cast<std::size_t>(width) * static_cast<std::size_t>(height) > capacity_) {
    throw std::invalid_argument("Frame::resize: size exceeds the pool's frame capacity");
  }
  width_ = width;
  height_ = height;
  stride_ = width;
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

FramePool::FramePool(std::size_t count, int max_width, int max_height)
    : max_width_(max_width), max_height_(max_height) {
  if (count == 0 || max_width <= 0 || max_height <= 0) {
    throw std::invalid_argument("FramePool: count and sizes must be positive");
  }
  const std::size_t frame_bytes = static_cast<std::size_t>(max_width) * static_cast<std::size_t>(max_height);
  memory_ = std::make_unique<std::uint8_t[]>(frame_bytes * count);
  frames_.reserve(count);
  free_.reserve(count);
  for (std::size_t i = 0; i < count; ++i) {
    auto frame = std::make_unique<Frame>();
    frame->data_ = memory_.get() + i * frame_bytes;
    frame->capacity_ = frame_bytes;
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
