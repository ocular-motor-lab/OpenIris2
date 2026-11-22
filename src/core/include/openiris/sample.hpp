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
  double time = kNaN;  ///< When it was logged, or decided, host clock (s).
  /// When it happened, host clock: earlier than `time` for an event found after the fact (a
  /// saccade's onset, dated back once the detector was sure). The same as `time` for messages.
  double happened = kNaN;
  std::uint64_t frame_number = 0;  ///< The sample it was found on; the latest frame for messages.
  std::string source;              ///< "ui", "remote", "settings", "core", a component name…
  std::string type;                ///< A component's event type ("saccade_start"); empty for messages.
  std::string message;             ///< Text, for people: the message, or the type.
  nlohmann::json data;             ///< A component's event fields ({"eye": "left", …}); null for messages.
};

/// An event as remote clients get it (event notifications, events.recent).
inline nlohmann::json event_json(const Event& e) {
  return {{"time", e.time},
          {"happened", e.happened != e.happened ? e.time : e.happened},  // NaN: when it was logged
          {"frame", e.frame_number},
          {"source", e.source},
          {"type", e.type},
          {"message", e.message},
          {"data", e.data}};
}

}  // namespace oi
