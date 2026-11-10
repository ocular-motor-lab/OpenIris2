// Playback and reprocessing (SPEC 16): what the engine reads from a recorded session to replay it.
//
// A recording describes the source; a profile describes the processing (SPEC 16.2). From the
// recording come its frames (the recording source, recording.hpp), what each camera saw, the eye
// regions, the events and the calibration models in effect at each moment: read here, placed by
// position in the file (camera 0's frames), so the engine can replay them at their frames whether
// the file plays, pauses, jumps or is reprocessed from start to end.
#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "openiris/calibration.hpp"
#include "openiris/sample.hpp"

namespace oi {

/// The profile offered while a recording is open: its own stages, plugins and settings (SPEC 16.2).
inline constexpr const char* kAsRecordedProfile = "As recorded";

/// Settings that describe the source rather than the processing: what each camera sees and the eye
/// regions (`cameras.*`, `eyes.*`). A recording supplies its own; a profile's are set aside while a
/// file plays (SPEC 16.1, 16.2).
[[nodiscard]] bool describes_source(const std::string& path);

/// A model fitted or reset during a recording, as its event says (type "model", SPEC 16.2).
struct ModelChange {
  std::int64_t position = 0;  ///< In the file: it applies to the frames after this one.
  std::string id;             ///< Empty with no model: every model was reset.
  std::optional<Model> model;  ///< None: reset.
  Event event;                 ///< As recorded.
};

/// An event to replay at its frame.
struct ReplayedEvent {
  std::int64_t position = 0;
  Event event;
};

struct RecordedSession {
  std::filesystem::path folder;
  std::string name;               ///< The files' prefix.
  nlohmann::json sidecar;         ///< <name>_samples.json
  std::int64_t frame_count = 0;   ///< Camera 0's frames.
  std::vector<Model> initial_models;     ///< In effect when recording started.
  std::vector<ModelChange> model_changes;  ///< In the order they happened.
  std::vector<ReplayedEvent> events;      ///< Messages, in order; not plugin events, not models.

  /// The plugins whose models the recording has (from each model's `by`).
  [[nodiscard]] std::vector<std::string> model_fitters() const;
  /// The ids of the calibration models the recording has, initial or fitted during the session.
  [[nodiscard]] std::vector<std::string> model_ids() const;
};

/// Reads a session folder for replay. Throws std::runtime_error with a message for people.
RecordedSession read_recorded_session(const std::filesystem::path& folder);

/// The profile "As recorded": the session's stages, analysis and calibration plugins, record list
/// and settings, without the settings that describe the source or belong to the machine, the
/// interface or the session (`cameras.`, `eyes.`, `source.`, `recording.`, `remote.`, `ui.`,
/// `engine.`, `profiles.`, `log.`). `source` is the source spec to keep (the profile's cameras).
nlohmann::json as_recorded_profile(const RecordedSession& session, const nlohmann::json& source);

/// Parses one line of an events file (host_time, happened_time, frame_number, source, type,
/// message, data). False if it isn't one.
bool parse_event_line(const std::string& line, Event& e);

}  // namespace oi
