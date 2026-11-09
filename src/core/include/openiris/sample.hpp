// The live path's timing, and events (spec 8). A frame's outputs are in its sample block
// (openiris/output_store.hpp, PLUGINS-SPEC 3.10).
#pragma once

#include <cstdint>
#include <string>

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

struct Event {
  double time = kNaN;              ///< Host time.
  std::uint64_t frame_number = 0;  ///< Latest frame number when the event happened.
  std::string source;              ///< "ui", "remote", "settings", "core", a plugin name…
  std::string message;
};

}  // namespace oi
