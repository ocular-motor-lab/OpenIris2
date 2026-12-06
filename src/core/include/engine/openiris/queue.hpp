// Threading building blocks for the engine (spec 7.3).
#pragma once

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#if defined(_MSC_VER)
#include <intrin.h>
#endif

namespace oi {

/// A hint to the CPU that this is a spin-wait loop.
inline void cpu_relax() {
#if defined(_MSC_VER) && defined(_M_ARM64)
  __yield();
#elif defined(_MSC_VER)
  _mm_pause();
#elif defined(__aarch64__)
  __asm__ __volatile__("yield");
#elif defined(__x86_64__) || defined(__i386__)
  __builtin_ia32_pause();
#endif
}

/// Spins while `still_waiting()` and less than `seconds` have passed. Waking a sleeping thread
/// costs tens of microseconds to milliseconds (an idle core must wake up), so the live path spins
/// briefly before it sleeps (spec 7.3).
template <class F>
void spin_while(F still_waiting, double seconds) {
  if (seconds <= 0) return;
  const auto start = std::chrono::steady_clock::now();
  const auto end = start + std::chrono::duration<double>(seconds);
  auto next_yield = start + std::chrono::microseconds(100);
  int n = 0;
  while (still_waiting()) {
    cpu_relax();
    if ((++n & 63) == 0) {
      const auto t = std::chrono::steady_clock::now();
      if (t > end) return;
#if defined(_WIN32)
      // Windows runs higher priorities strictly first: every 100 µs, let another ready thread on
      // this core run, or spinning threads could starve normal ones (seen on Windows CI). Not on
      // macOS, where yielding raised the 99.9th-percentile latency several-fold and
      // quality-of-service classes don't starve threads anyway.
      if (t > next_yield) {
        std::this_thread::yield();
        next_yield = t + std::chrono::microseconds(100);
      }
#else
      (void)next_yield;
#endif
    }
  }
}

/// A counter that only increases, with waiting. Plain mutex and condition variable underneath:
/// std::atomic::wait lost wakeups in libc++ (two threads deadlocked).
class Signal {
 public:
  std::uint64_t increment() {
    std::uint64_t v;
    {
      std::lock_guard lock(mutex_);
      v = value_.load(std::memory_order_relaxed) + 1;
      value_.store(v, std::memory_order_release);
    }
    cv_.notify_all();
    return v;
  }
  void set(std::uint64_t v) {
    {
      std::lock_guard lock(mutex_);
      value_.store(v, std::memory_order_release);
    }
    cv_.notify_all();
  }
  [[nodiscard]] std::uint64_t value() const { return value_.load(std::memory_order_acquire); }
  /// Waits until value() >= target, spinning up to `spin_seconds` first.
  void wait_at_least(std::uint64_t target, double spin_seconds) {
    spin_while([&] { return value() < target; }, spin_seconds);
    if (value() >= target) return;
    std::unique_lock lock(mutex_);
    cv_.wait(lock, [&] { return value_.load(std::memory_order_acquire) >= target; });
  }

 private:
  std::atomic<std::uint64_t> value_{0};
  std::mutex mutex_;
  std::condition_variable cv_;
};

/// A bounded first-in first-out queue. Used where nothing may be lost (the recording path):
/// producers can block, or try and count a failure. All slots are allocated when the queue is
/// made, so pushing and popping never allocate (spec 7.3): T must be default-constructible, and
/// moving from a T must release what it holds (a moved-from FrameRef holds no frame).
template <class T>
class BoundedQueue {
 public:
  explicit BoundedQueue(std::size_t capacity) : slots_(std::max<std::size_t>(1, capacity)) {}

  /// Waits for room. Returns false if the queue was closed.
  bool push(T item) {
    std::unique_lock lock(mutex_);
    not_full_.wait(lock, [&] { return closed_ || count_ < slots_.size(); });
    if (closed_) return false;
    put(std::move(item));
    not_empty_.notify_one();
    return true;
  }

  /// Adds without waiting. Returns false if full or closed.
  bool try_push(T item) {
    std::lock_guard lock(mutex_);
    if (closed_ || count_ >= slots_.size()) return false;
    put(std::move(item));
    not_empty_.notify_one();
    return true;
  }

  /// Waits for an item. Returns nothing once the queue is closed and empty.
  std::optional<T> pop() {
    std::unique_lock lock(mutex_);
    not_empty_.wait(lock, [&] { return closed_ || count_ > 0; });
    if (count_ == 0) return std::nullopt;
    std::optional<T> item = take();
    not_full_.notify_one();
    return item;
  }

  /// Waits up to `timeout` for an item.
  std::optional<T> pop_for(std::chrono::milliseconds timeout) {
    std::unique_lock lock(mutex_);
    not_empty_.wait_for(lock, timeout, [&] { return closed_ || count_ > 0; });
    if (count_ == 0) return std::nullopt;
    std::optional<T> item = take();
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
    while (count_ > 0) (void)take();
    not_full_.notify_all();
  }

  [[nodiscard]] std::size_t size() const {
    std::lock_guard lock(mutex_);
    return count_;
  }
  [[nodiscard]] std::size_t peak() const {
    std::lock_guard lock(mutex_);
    return peak_;
  }
  [[nodiscard]] std::size_t capacity() const { return slots_.size(); }

 private:
  void put(T&& item) {
    slots_[(head_ + count_) % slots_.size()] = std::move(item);
    ++count_;
    peak_ = std::max(peak_, count_);
  }
  std::optional<T> take() {
    std::optional<T> item(std::move(slots_[head_]));
    head_ = (head_ + 1) % slots_.size();
    --count_;
    return item;
  }

  mutable std::mutex mutex_;
  std::condition_variable not_empty_;
  std::condition_variable not_full_;
  std::vector<T> slots_;
  std::size_t head_ = 0;
  std::size_t count_ = 0;
  std::size_t peak_ = 0;
  bool closed_ = false;
};

/// A fixed-size history that keeps the newest `capacity` items, overwriting the oldest: allocated
/// once, never while running. Not thread-safe (callers lock). Index 0 is the oldest item.
template <class T>
class Ring {
 public:
  explicit Ring(std::size_t capacity) : slots_(std::max<std::size_t>(1, capacity)) {}

  void push_back(T item) {
    if (count_ == slots_.size()) pop_front();
    slots_[(head_ + count_) % slots_.size()] = std::move(item);
    ++count_;
  }
  /// Drops the oldest item, releasing what it holds (a FrameRef goes back to its pool).
  void pop_front() {
    if (count_ == 0) return;
    slots_[head_] = T{};
    head_ = (head_ + 1) % slots_.size();
    --count_;
  }
  void clear() {
    while (count_ > 0) pop_front();
    head_ = 0;
  }

  [[nodiscard]] std::size_t size() const { return count_; }
  [[nodiscard]] bool empty() const { return count_ == 0; }
  [[nodiscard]] std::size_t capacity() const { return slots_.size(); }
  [[nodiscard]] const T& operator[](std::size_t i) const { return slots_[(head_ + i) % slots_.size()]; }
  [[nodiscard]] T& operator[](std::size_t i) { return slots_[(head_ + i) % slots_.size()]; }
  [[nodiscard]] const T& front() const { return (*this)[0]; }
  [[nodiscard]] T& front() { return (*this)[0]; }
  [[nodiscard]] const T& back() const { return (*this)[count_ - 1]; }

 private:
  std::vector<T> slots_;
  std::size_t head_ = 0;
  std::size_t count_ = 0;
};

/// The newest values, oldest first, in a line of `capacity` that never makes the putting thread
/// wait. Used by the live path (spec 7.1): a late reader finds the sets it missed, and when the
/// line is full the oldest goes, because processing a set that old only adds latency. A capacity
/// of 1 is one slot holding the newest value only.
template <class T>
class Mailbox {
 public:
  explicit Mailbox(std::size_t capacity = 1) : items_(capacity) {}

  /// Stores a value behind those waiting. Returns true if the oldest had to go to make room (a live skip).
  bool put(T value) {
    bool dropped;
    {
      std::lock_guard lock(mutex_);
      dropped = items_.size() == items_.capacity();
      items_.push_back(std::move(value));
      ready_.store(true, std::memory_order_release);
    }
    cv_.notify_one();
    return dropped;
  }

  /// Waits for a value, spinning up to `spin_seconds` before sleeping. Returns nothing once closed.
  std::optional<T> take(double spin_seconds = 0) {
    spin_while([&] { return !ready_.load(std::memory_order_acquire); }, spin_seconds);
    std::unique_lock lock(mutex_);
    cv_.wait(lock, [&] { return closed_ || !items_.empty(); });
    if (items_.empty()) return std::nullopt;
    return pop();
  }

  /// The oldest value waiting, if there is one; never waits.
  std::optional<T> try_take() {
    std::lock_guard lock(mutex_);
    if (items_.empty()) return std::nullopt;
    return pop();
  }

  void close() {
    {
      std::lock_guard lock(mutex_);
      closed_ = true;
      items_.clear();
      ready_.store(true, std::memory_order_release);  // releases spinners
    }
    cv_.notify_all();
  }

 private:
  /// The oldest value, taken out (the lock is held, the line is not empty).
  std::optional<T> pop() {
    std::optional<T> out = std::move(items_.front());
    items_.pop_front();
    ready_.store(!items_.empty(), std::memory_order_release);
    return out;
  }

  std::mutex mutex_;
  std::condition_variable cv_;
  std::atomic<bool> ready_{false};
  Ring<T> items_;
  bool closed_ = false;
};

enum class ThreadPriority { Normal, High, Highest };

/// Names the current thread and raises its priority where the operating system allows it
/// (spec 7.3: Windows thread priority, Linux names, macOS quality-of-service classes).
void configure_current_thread(const std::string& name, ThreadPriority priority);

/// Asks the operating system for 1 ms timer resolution while tracking (Windows defaults to
/// 15.6 ms). Calls must be balanced with release_fine_timer().
void request_fine_timer();
void release_fine_timer();

}  // namespace oi
