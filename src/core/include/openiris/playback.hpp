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
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "openiris/calibration.hpp"
#include "openiris/registry.hpp"
#include "openiris/sample.hpp"
#include "openiris/source.hpp"

namespace oi {

/// The profile offered while a recording is open: its own stages, components and settings (SPEC 16.2).
inline constexpr const char* kAsRecordedProfile = "As recorded";

/// Settings that describe the source rather than the processing: what each camera sees and the eye
/// regions, and the rig (`rig.camera<N>.sees`, `eyes.*`, `rig.*`). A recording supplies its own; a profile's
/// are set aside while a file plays (SPEC 16.1, 16.2).
[[nodiscard]] bool describes_source(const std::string& path);

/// An event to replay at its frame.
struct ReplayedEvent {
  std::int64_t position = 0;
  Event event;
};

struct RecordedSession {
  std::filesystem::path folder;
  std::string name;               ///< The files' prefix.
  /// Its calibration models are replayed (an OpenIris recording). A file a component reads has none:
  /// the profile's models stay in effect, as with videos (SPEC 16.8).
  bool replays_models = true;
  nlohmann::json sidecar;         ///< <name>_samples.json
  std::int64_t frame_count = 0;   ///< Camera 0's frames.
  /// Its calibration record (`<name>_calibration.json`, PLUGINS-SPEC 8.7), read: the models and the runs
  /// in effect when recording started, for every frame (none changes while recording), and the steps
  /// (the pipeline, the calibration) they were made with.
  StoreContents initial;
  nlohmann::json pipeline = nlohmann::json::object();
  nlohmann::json calibration = nlohmann::json::array();
  std::vector<ReplayedEvent> events;      ///< The marks, in order.

  /// The components whose models the recording has (from each model's `by`).
  [[nodiscard]] std::vector<std::string> model_fitters() const;
  /// The ids of the calibration models the recording has.
  [[nodiscard]] std::vector<std::string> model_ids() const;
};

/// Reads a session folder for replay. Throws std::runtime_error with a message for people.
RecordedSession read_recorded_session(const std::filesystem::path& folder);

/// The profile "As recorded": the session's stages, analysis and calibrations, record list
/// and settings, without the settings that describe the source or belong to the machine, the
/// interface or the session (what each camera sees, `eyes.`, `source.`, `recording.`, `remote.`, `ui.`,
/// `engine.`, `profiles.`, `log.`). `source` is the source spec to keep (the profile's cameras).
nlohmann::json as_recorded_profile(const RecordedSession& session, const nlohmann::json& source);

/// Parses one line of a session's log (log.hpp) as a log entry. False if it isn't one.
bool parse_event_line(const std::string& line, Event& e);

/// True for a folder holding an OpenIris 2 session (its `<name>_samples.json`).
[[nodiscard]] bool is_recorded_session(const std::filesystem::path& folder);

/// A kind of file a component reads in place of the cameras (SPEC 16.8): another program's recording,
/// played, scrolled and reprocessed as an OpenIris recording is. It describes the source (its
/// cameras, what each saw, its own outputs and messages); the profile in use processes it, with
/// the profile's calibration models. A file reader is a component of the kind `source` (PLUGINS-SPEC 25.6): it registers
/// with its family and its method, and the source it opens is told the reader's ID ("omlab.cameras"), under which its
/// settings are.
struct FileReaderInfo {
  static constexpr const char* kKind = "source";
  static constexpr const char* kArea = "source";
  std::string family;  ///< "cameras": what the source it opens measures.
  std::string method;  ///< A plugin's only source of a family may have none ("omlab.cameras").
  std::string title;   ///< "OMLab Mobile recording", for people.
  /// True if the folder or file is one of its own. Cheap: looks at names and at most a header.
  std::function<bool(const std::filesystem::path&)> recognizes;
  /// What to replay: its name (`name`), frame count and messages (`events`, at their positions in
  /// the file), with `replays_models` false, and its rig: the values of `rig.cameras` and each
  /// `rig.camera<N>.*` in the session's `sidecar["settings"]`, as a recording's sidecar has them
  /// (PLUGINS-SPEC 8.15). Throws std::runtime_error with a message for people.
  std::function<RecordedSession(const std::filesystem::path&)> read;
  /// The seekable source. With `recorded_timing` (reprocessing, SPEC 16.5): from start to end once,
  /// each frame with the file's own frame number and times; otherwise numbered as delivered.
  std::function<FrameSourcePtr(const std::filesystem::path&, bool loop, bool recorded_timing)> open;
  std::string id;  ///< Composed by the registry (PLUGINS-SPEC 25.2): "omlab.cameras"; the playback's kind, in the status.
};

/// The file readers of the plugins that are on (registry.hpp).
class FileReaderRegistry : public ComponentRegistry<FileReaderInfo> {
 public:
  static FileReaderRegistry& instance();
  /// The first reader that recognizes the path, if any.
  [[nodiscard]] std::optional<FileReaderInfo> reader_for(const std::filesystem::path& path) const;
};

}  // namespace oi
