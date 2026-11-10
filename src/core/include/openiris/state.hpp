// The state machine (spec 7.4). OpenIris is always in one explicit state; all transitions go
// through here, and commands declare in which states they're allowed.
#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <mutex>
#include <string>
#include <vector>

namespace oi {

enum class State : std::uint8_t { Idle, Starting, Tracking, Recording, Calibrating, Stopping, Error };
inline constexpr int kStateCount = 7;

const char* to_string(State state);

/// A set of states, for commands' "allowed in" lists.
class StateSet {
 public:
  constexpr StateSet() = default;
  StateSet(std::initializer_list<State> states) {
    for (State s : states) bits_ |= bit(s);
  }
  static StateSet all() {
    StateSet set;
    set.bits_ = (1u << kStateCount) - 1u;
    return set;
  }
  [[nodiscard]] bool contains(State s) const { return (bits_ & bit(s)) != 0; }
  [[nodiscard]] std::string describe() const;

 private:
  static constexpr std::uint32_t bit(State s) { return 1u << static_cast<unsigned>(s); }
  std::uint32_t bits_ = 0;
};

class StateMachine {
 public:
  using Listener = std::function<void(State from, State to)>;

  [[nodiscard]] State state() const { return state_.load(std::memory_order_acquire); }
  [[nodiscard]] static bool allowed(State from, State to);

  /// Moves to a new state if the transition is allowed. Returns false (and changes nothing)
  /// otherwise.
  bool transition(State to);
  /// Moves to Error from any state, with a message kept for the UI and the log.
  void fail(const std::string& message);
  [[nodiscard]] std::string last_error() const;

  void on_change(Listener listener);

 private:
  std::atomic<State> state_{State::Idle};
  mutable std::mutex mutex_;
  std::string last_error_;
  std::vector<Listener> listeners_;
};

}  // namespace oi
