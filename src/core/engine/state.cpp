#include "openiris/state.hpp"

namespace oi {

const char* to_string(State state) {
  switch (state) {
    case State::Idle: return "idle";
    case State::Starting: return "starting";
    case State::Tracking: return "tracking";
    case State::Recording: return "recording";
    case State::Calibrating: return "calibrating";
    case State::Stopping: return "stopping";
    case State::Error: return "error";
  }
  return "unknown";
}

std::string StateSet::describe() const {
  std::string out;
  for (int i = 0; i < kStateCount; ++i) {
    auto s = static_cast<State>(i);
    if (contains(s)) {
      if (!out.empty()) out += ", ";
      out += to_string(s);
    }
  }
  return out.empty() ? "none" : out;
}

bool StateMachine::allowed(State from, State to) {
  if (from == to) return false;
  if (to == State::Error) return true;
  switch (from) {
    case State::Idle: return to == State::Starting;
    case State::Starting: return to == State::Tracking || to == State::Stopping;
    case State::Tracking: return to == State::Recording || to == State::Calibrating || to == State::Stopping;
    case State::Recording: return to == State::Tracking || to == State::Stopping;
    case State::Calibrating: return to == State::Tracking || to == State::Stopping;
    case State::Stopping: return to == State::Idle;
    case State::Error: return to == State::Idle || to == State::Stopping;
  }
  return false;
}

bool StateMachine::transition(State to) {
  std::vector<Listener> listeners;
  State from;
  {
    std::lock_guard lock(mutex_);
    from = state_.load();
    if (!allowed(from, to)) return false;
    state_.store(to, std::memory_order_release);
    listeners = listeners_;
  }
  for (auto& l : listeners) l(from, to);
  return true;
}

void StateMachine::fail(const std::string& message) {
  std::vector<Listener> listeners;
  State from;
  {
    std::lock_guard lock(mutex_);
    from = state_.load();
    last_error_ = message;
    if (from == State::Error) return;
    state_.store(State::Error, std::memory_order_release);
    listeners = listeners_;
  }
  for (auto& l : listeners) l(from, State::Error);
}

std::string StateMachine::last_error() const {
  std::lock_guard lock(mutex_);
  return last_error_;
}

void StateMachine::on_change(Listener listener) {
  std::lock_guard lock(mutex_);
  listeners_.push_back(std::move(listener));
}

}  // namespace oi
