// The omlab plugin (docs/spec/OMLAB-SPEC.md): OMLab Mobile's recordings played in place of the
// cameras (SPEC 16.8). An OMLab Mobile folder holds ARKit's data, one row per frame, its messages,
// its metadata and the front camera's video; this reads them (omlab_files.cpp), and plays the video
// as a seekable source that gives the app's data with each frame (omlab_source.cpp). Exposed here
// for the tests.
#pragma once

#include <cstddef>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "openiris/playback.hpp"
#include "openiris/source.hpp"

namespace oi::omlab {

/// A demo's trial with a target (OMLAB-SPEC 4): Saccades (a still target) or Pursuit (a moving one),
/// from its `trial` message to its `trial end` (or the experiment's end).
struct Trial {
  int number = 0;
  double start = 0;  ///< ARKit time (s)
  double end = 0;
  /// Degrees from the screen's center, x right and y down, as the app places them.
  double x_deg = 0, y_deg = 0;
  bool pursuit = false;  ///< (x, y) + (cos dir, sin dir) * A sin(2 pi f t1 + phase), t1 after init
  double direction_deg = 0, amplitude_deg = 0, peak_velocity = 0, phase_deg = 0, init_duration = 0;
};

/// One OMLab Mobile recording's folder, read (OMLAB-SPEC 1).
struct Recording {
  std::filesystem::path folder;
  std::string name;  ///< The folder's name.
  std::filesystem::path data_file, events_file, info_file, video_file;
  nlohmann::json info;               ///< `_info.json`, or empty (before version 1.1)
  std::vector<std::string> columns;  ///< The data file's header
  std::vector<double> times;         ///< Each row's `Time` (ARKit's clock, s)
  std::vector<double> values;        ///< Rows × columns, row by row; NaN where empty
  std::vector<std::pair<double, std::string>> messages;  ///< The events file: (time, message)
  std::vector<Trial> trials;         ///< The demos' targets, in order
  double distance_cm = 0;            ///< From the demos' `screen` message; 0 without one

  [[nodiscard]] int column(const std::string& name) const;
  [[nodiscard]] double value(std::size_t row, int column) const;
};

/// True if the folder looks like an OMLab Mobile recording: a data file whose header starts with
/// "Time, RightEyeX". Reads one line.
[[nodiscard]] bool is_recording(const std::filesystem::path& folder);
/// Reads the folder (not the video's frames). Throws std::runtime_error with a message for people:
/// not a recording, or no camera video.
Recording read_recording(const std::filesystem::path& folder);
/// The trials with a target, from the messages (OMLAB-SPEC 4).
std::vector<Trial> read_trials(const std::vector<std::pair<double, std::string>>& messages, double& distance_cm);
/// The target at ARKit time t: h right and v up (degrees). False when none is shown.
bool target_at(const std::vector<Trial>& trials, double t, double& h, double& v);

/// The video track, from the file's own tables (OMLAB-SPEC 3): its stored size, the rotation its
/// track asks for (clockwise, 0, 90, 180 or 270), and each frame's presentation time in seconds
/// from the first, in display order.
struct VideoTrack {
  int width = 0, height = 0;
  int rotation = 0;
  std::vector<double> times;
};
/// Reads an MP4 or QuickTime file's video track. Throws std::runtime_error if it has none.
VideoTrack read_video_track(const std::filesystem::path& file);

/// Each frame's data row (OMLAB-SPEC 3): frame i at ARKit time `frame_times[i] + offset` takes the
/// row with that time, within `tolerance`, or -1. The offset is the first frame's ARKit time:
/// `first` (the metadata's firstFrameTimestamp) unless another row fits the frames' times better
/// (the phone dropped the first picture). Returns the rows; `offset` says which was used.
std::vector<int> match_rows(const std::vector<double>& frame_times, const std::vector<double>& row_times, double first,
                            double tolerance, double& offset);

/// ARKit's eye angles in the head, as OMLab Mobile writes them (LeftEyeX, LeftEyeY: degrees, the
/// face's x to the subject's left), as OpenIris's: h right, v up.
inline void arkit_eye_angles(double x_deg, double y_deg, double& h, double& v) {
  h = -x_deg;
  v = y_deg;
}

/// What the engine replays: the folder's name, frame count and messages at their frames.
RecordedSession read_session(const std::filesystem::path& folder);
/// The recording as a seekable source (SPEC 16.8): the video's frames upright, in gray, on ARKit's
/// clock, with the app's data with each frame (OMLAB-SPEC 4).
FrameSourcePtr make_source(const std::filesystem::path& folder, bool loop, bool recorded_timing);

}  // namespace oi::omlab
