// The program's log (spec 19.1): one file per run, so what happened (and what went wrong) can be
// read afterwards, whether or not anything was being recorded.
//
//   <data folder>/logs/openiris2_<date>_<time>.jsonl
//
// One JSON object a line (JSON Lines), in this order:
//
//   {"time": "2026-11-23 15:43:45.123", "level": "info", "category": "model", "thread": "main",
//    "message": "model fitted: oi/eye/model (oi.gaze.eye_model)", "frame": 1006, "host_time": 4.54,
//    "data": {…}}
//
// `category` says what kind of line it is (settings, command, mark, calibration, model, state,
// frames, recording, disk, cameras, plugins, remote, core, log…): filter on it. `frame` and
// `host_time` (the engine's clock, s) are there only for a line on the data's timeline, one made while
// tracking; `data` only when the line has fields. Filtering, with jq:
//
//   jq -c 'select(.category == "mark")' openiris2_*.jsonl
//
// What the pipeline found (a saccade, a blink) isn't in the log: it is an output, in the recording's
// events file (SPEC 15.1). While a recording runs, every line goes to the session's own copy as well
// (`<name>_log.jsonl`, same form): the session keeps what happened while it was recorded, and the log
// keeps everything. A crash (a fatal signal, an uncaught exception) writes what it can, with a
// backtrace, before the program ends: its lines are not in this form (they don't start with `{`).
//
// Logging is cheap but takes a lock and writes a line: never per frame on the live thread.
#pragma once

#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <nlohmann/json.hpp>
#include <string>
#include <vector>

namespace oi {

struct Event;

enum class LogLevel { Debug, Info, Warning, Error };
const char* to_string(LogLevel level);

/// Opens a new log file in `folder` (made if missing) for `program`, keeps the newest `keep` log
/// files there, and installs the crash handlers. Until it's called, log() writes nowhere (tests,
/// libraries); calling it again starts a new file.
void start_log(const std::filesystem::path& folder, const std::string& program, int keep = 30);
/// For a program with a window: tells the user when it has to close, with one dialog: what happened,
/// where the log is, and (macOS) buttons to show the log and to copy a report for the issue tracker.
/// An exception nothing caught shows it before the program ends, which then ends without the system's
/// own crash dialog; a crash that can't (a signal) leaves a mark, which the next start shows. Call it
/// after start_log.
void tell_user_on_crash();
/// What to paste into a bug report about the last crash in a log file: the version, the system, the
/// profile, what happened, the backtrace and the log lines before it, the home folder written ~.
[[nodiscard]] std::string crash_report(const std::filesystem::path& log_file);
/// Where the log is written; empty if start_log() wasn't called.
[[nodiscard]] std::filesystem::path log_path();
/// The default log folder: <data folder>/logs.
[[nodiscard]] std::filesystem::path default_log_folder();

/// Writes one line, of the category `category`. Warnings and errors are also printed to stderr.
void log(LogLevel level, const std::string& category, const std::string& message);
inline void log_info(const std::string& category, const std::string& message) { log(LogLevel::Info, category, message); }
inline void log_warning(const std::string& category, const std::string& message) { log(LogLevel::Warning, category, message); }
inline void log_error(const std::string& category, const std::string& message) { log(LogLevel::Error, category, message); }

/// Writes a log entry (an event with no type: its `source` is the line's category), with the frame
/// and time it was on when it has them, and its data. A message that starts with "error" is at level
/// error even if `level` says info.
void log_event(const Event& event, LogLevel level = LogLevel::Info);

/// A recording's copy of the log, `<name>_log.jsonl`: from its construction to its close, every line
/// the log gets is written to it as well. Writes and flushes a line at
/// a time, so a crash loses nothing.
class SessionLog {
 public:
  explicit SessionLog(const std::filesystem::path& file);
  ~SessionLog();
  SessionLog(const SessionLog&) = delete;
  SessionLog& operator=(const SessionLog&) = delete;
  [[nodiscard]] bool ok() const { return file_ != nullptr; }
  /// Stops copying and closes the file.
  void close();
  /// Lines written so far.
  [[nodiscard]] std::uint64_t lines() const;

  /// The log's own: appends a line (with its newline), called with the log's lock held. Its `frame`, a frame set's number, is
  /// counted from the recording's first set (set_frame_origin), as the samples file's `frame_number` is.
  void append(const nlohmann::ordered_json& entry, const std::string& line);
  /// The frame set the recording's numbers count from, its first (until it is set a line's frame is 0).
  void set_frame_origin(std::uint64_t first);

 private:
  std::FILE* file_ = nullptr;
  std::uint64_t lines_ = 0;  // under the log's lock
  std::uint64_t origin_ = ~std::uint64_t{0};  // under the log's lock
};

/// The last `n` lines written this run (kept in memory as well, as text for people: time, thread,
/// level, source: message), oldest first.
[[nodiscard]] std::vector<std::string> recent_log_lines(std::size_t n = 200);

/// The name given to the current thread by configure_current_thread ("main" if none).
[[nodiscard]] const char* current_thread_name();

}  // namespace oi
