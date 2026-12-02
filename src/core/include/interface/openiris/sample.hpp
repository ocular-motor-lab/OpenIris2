// The live path's timing, and events (spec 8). A frame's outputs are in its sample block
// (openiris/output_store.hpp, PLUGINS-SPEC 3.10).
#pragma once

#include <cstdint>
#include <string>

#include <nlohmann/json.hpp>

#include "openiris/measures.hpp"

namespace oi {

/// Host times (now() clock, seconds) at each stage of the live path (spec 17.1).
struct StageTimes {
  double arrival = kNaN;        ///< The FrameSet was complete.
  double process_start = kNaN;  ///< The live thread started on it.
  double process_end = kNaN;    ///< Both eyes processed.
  double published = kNaN;      ///< The sample was handed to consumers.

  [[nodiscard]] double latency() const { return published - arrival; }
};

/// Something that happened (PLUGINS-SPEC 3.9): a message (a command, a settings edit, a remote
/// client's mark), or an event a component detected (a saccade started), with its fields.
struct Event {
  /// When the engine logged or decided it, on its own clock (s since the program started): a debugging link to the log and to other
  /// programs' clocks. Never what data is lined up by.
  double host_time = kNaN;
  /// When it happened, in the set time (SPEC 9.5), the clock of the samples' `time`: a saccade's onset, dated back once the detector
  /// was sure. An event with no moment of its own takes the newest sample's time when it is made; NaN before there is one.
  double time = kNaN;
  std::uint64_t frame_number = 0;  ///< The frame set it was found on (a set's number; the latest for messages).
  std::string source;              ///< "ui", "remote", "settings", "core", a component name…
  std::string type;                ///< A component's event type ("saccade_start"); empty for messages.
  std::string message;             ///< Text, for people: the message, or the type.
  nlohmann::json data;             ///< A component's event fields ({"eye": "left", …}); null for messages.
};

/// An event as remote clients get it (event notifications, events.recent).
inline nlohmann::json event_json(const Event& e) {
  return {{"host_time", e.host_time},
          {"time", e.time},
          {"frame", e.frame_number},
          {"source", e.source},
          {"type", e.type},
          {"message", e.message},
          {"data", e.data}};
}

}  // namespace oi
