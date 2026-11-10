// The program's log (spec 19.1): one text file per run, so what happened (and what went wrong) can
// be read afterwards, whether or not anything was being recorded.
//
//   <data folder>/logs/openiris2_<date>_<time>.log
//
// Each line: local time, thread, level, source, message. Errors, warnings, state changes,
// commands, settings edits and remote connections go here; samples and analysis events (saccades,
// blinks) don't: they belong to recordings. A crash (a fatal signal, an uncaught exception) writes
// what it can, with a backtrace, before the program ends.
//
// Logging is cheap but takes a lock and writes a line: never per frame on the live thread.
#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace oi {

enum class LogLevel { Debug, Info, Warning, Error };
const char* to_string(LogLevel level);

/// Opens a new log file in `folder` (made if missing) for `program`, keeps the newest `keep` log
/// files there, and installs the crash handlers. Until it's called, log() writes nowhere (tests,
/// libraries); calling it again starts a new file.
void start_log(const std::filesystem::path& folder, const std::string& program, int keep = 30);
/// Where the log is written; empty if start_log() wasn't called.
[[nodiscard]] std::filesystem::path log_path();
/// The default log folder: <data folder>/logs.
[[nodiscard]] std::filesystem::path default_log_folder();

/// Writes one line. Warnings and errors are also printed to stderr.
void log(LogLevel level, const std::string& source, const std::string& message);
inline void log_info(const std::string& source, const std::string& message) { log(LogLevel::Info, source, message); }
inline void log_warning(const std::string& source, const std::string& message) { log(LogLevel::Warning, source, message); }
inline void log_error(const std::string& source, const std::string& message) { log(LogLevel::Error, source, message); }

/// The last `n` lines written this run (kept in memory as well), oldest first.
[[nodiscard]] std::vector<std::string> recent_log_lines(std::size_t n = 200);

/// The name given to the current thread by configure_current_thread ("main" if none).
[[nodiscard]] const char* current_thread_name();

}  // namespace oi
