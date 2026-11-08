// Threading building blocks for the engine (spec 7.3).
#pragma once

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <deque>
#include <mutex>
#include <optional>
#include <string>

namespace oi {

/// A bounded first-in first-out queue. Used where nothing may be lost (the recording path):
/// producers can block, or try and count a failure.
template <class T>
class BoundedQueue {
 public:
  explicit BoundedQueue(std::size_t capacity) : capacity_(capacity) {}

  /// Waits for room. Returns false if the queue was closed.
  bool push(T item) {
    std::unique_lock lock(mutex_);
    not_full_.wait(lock, [&] { return closed_ || items_.size() < capacity_; });
    if (closed_) return false;
    items_.push_back(std::move(item));
    peak_ = std::max(peak_, items_.size());
    not_empty_.notify_one();
    return true;
  }

  /// Adds without waiting. Returns false if full or closed.
  bool try_push(T item) {
    std::lock_guard lock(mutex_);
    if (closed_ || items_.size() >= capacity_) return false;
    items_.push_back(std::move(item));
    peak_ = std::max(peak_, items_.size());
    not_empty_.notify_one();
    return true;
  }

  /// Waits for an item. Returns nothing once the queue is closed and empty.
  std::optional<T> pop() {
    std::unique_lock lock(mutex_);
    not_empty_.wait(lock, [&] { return closed_ || !items_.empty(); });
    if (items_.empty()) return std::nullopt;
    T item = std::move(items_.front());
    items_.pop_front();
    not_full_.notify_one();
    return item;
  }

  /// Waits up to `timeout` for an item.
  std::optional<T> pop_for(std::chrono::milliseconds timeout) {
    std::unique_lock lock(mutex_);
    not_empty_.wait_for(lock, timeout, [&] { return closed_ || !items_.empty(); });
    if (items_.empty()) return std::nullopt;
    T item = std::move(items_.front());
    items_.pop_front();
    not_full_.notify_one();
    return item;
  }

  void close() {
    std::lock_guard lock(mutex_);
    closed_ = true;
    not_empty_.notify_all();
    not_full_.notify_all();
  }

  /// Drops everything left (releases held frames).
  void clear() {
    std::lock_guard lock(mutex_);
    items_.clear();
    not_full_.notify_all();
  }

  [[nodiscard]] std::size_t size() const {
    std::lock_guard lock(mutex_);
    return items_.size();
  }
  [[nodiscard]] std::size_t peak() const {
    std::lock_guard lock(mutex_);
    return peak_;
  }
  [[nodiscard]] std::size_t capacity() const { return capacity_; }

 private:
  const std::size_t capacity_;
  mutable std::mutex mutex_;
  std::condition_variable not_empty_;
  std::condition_variable not_full_;
  std::deque<T> items_;
  std::size_t peak_ = 0;
  bool closed_ = false;
};

/// A single slot holding the newest value. Used by the live path (spec 7.1): a newer FrameSet
/// replaces one not yet taken, because processing a stale frame only adds latency.
template <class T>
class Mailbox {
 public:
  /// Stores a value. Returns true if it replaced one that was never taken (a live skip).
  bool put(T value) {
    std::lock_guard lock(mutex_);
    const bool replaced = item_.has_value();
    item_ = std::move(value);
    cv_.notify_one();
    return replaced;
  }

  /// Waits for a value. Returns nothing once closed.
  std::optional<T> take() {
    std::unique_lock lock(mutex_);
    cv_.wait(lock, [&] { return closed_ || item_.has_value(); });
    if (!item_) return std::nullopt;
    std::optional<T> out = std::move(item_);
    item_.reset();
    return out;
  }

  void close() {
    std::lock_guard lock(mutex_);
    closed_ = true;
    item_.reset();
    cv_.notify_all();
  }

 private:
  std::mutex mutex_;
  std::condition_variable cv_;
  std::optional<T> item_;
  bool closed_ = false;
};

enum class ThreadPriority { Normal, High, Highest };

/// Names the current thread and raises its priority where the operating system allows it
/// (spec 7.3: Windows thread priority, Linux names, macOS quality-of-service classes).
void configure_current_thread(const std::string& name, ThreadPriority priority);

}  // namespace oi
