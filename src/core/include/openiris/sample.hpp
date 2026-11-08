// Samples and events (spec 8).
#pragma once

#include <array>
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

struct Sample {
  std::uint64_t sequence = 0;
  std::uint64_t frame_number = 0;
  std::int64_t source_position = -1;
  double hw_timestamp = kNaN;
  std::array<EyeResult, kEyeCount> eyes{};
  HeadMeasure head;  ///< From a camera that sees the face; NotMeasured otherwise.
  FaceMeasure face;
  StageTimes times;
  std::uint64_t settings_version = 0;

  [[nodiscard]] const EyeResult& eye(Eye e) const { return eyes[static_cast<std::size_t>(index(e))]; }
};

struct Event {
  double time = kNaN;              ///< Host time.
  std::uint64_t frame_number = 0;  ///< Latest frame number when the event happened.
  std::string source;              ///< "ui", "remote", "settings", "core", a plugin name…
  std::string message;
};

}  // namespace oi
