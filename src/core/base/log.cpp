#include "openiris/log.hpp"
#include "openiris/app_folders.hpp"
#include "openiris/sample.hpp"
#include "openiris/version.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <deque>
#include <exception>
#include <mutex>
#include <vector>

#if defined(_WIN32)
#include <io.h>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
// After windows.h. The crash report's backtrace.
#include <dbghelp.h>
#pragma comment(lib, "dbghelp.lib")
#else
#include <execinfo.h>
#include <fcntl.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace oi {

namespace {

std::mutex g_mutex;
std::FILE* g_file = nullptr;
fs::path g_path;
std::vector<SessionLog*> g_sessions;  // recordings running: their copies of the log
std::deque<std::string> g_recent;  // the last lines, for the UI and remote clients
constexpr std::size_t kRecent = 1000;
#if !defined(_WIN32)
volatile int g_fd = -1;  // for the crash handler, which may only call async-signal-safe functions
#endif

std::string local_time(bool for_file) {
  const auto now = std::chrono::system_clock::now();
  const auto t = std::chrono::system_clock::to_time_t(now);
  const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count() % 1000;
  std::tm tm{};
#if defined(_WIN32)
  localtime_s(&tm, &t);
#else
  localtime_r(&t, &tm);
#endif
  char buf[64];
  if (for_file) {
    std::strftime(buf, sizeof buf, "%Y-%m-%d_%H-%M-%S", &tm);
  } else {
    char base[32];
    std::strftime(base, sizeof base, "%Y-%m-%d %H:%M:%S", &tm);
    std::snprintf(buf, sizeof buf, "%s.%03d", base, static_cast<int>(ms));
  }
  return buf;
}

// Writes raw text to the log from a crash handler: no locks, no allocation.
void crash_write(const char* text) {
#if defined(_WIN32)
  if (g_file) {
    std::fputs(text, g_file);
    std::fflush(g_file);
  }
  std::fputs(text, stderr);
#else
  const int fd = g_fd;
  if (fd >= 0) (void)!::write(fd, text, std::strlen(text));
  (void)!::write(2, text, std::strlen(text));
#endif
}

// An app (not a server) tells the user when it has to close: a dialog at once for an exception, and
// at the next start for a crash that can't show one (a signal: only async-signal-safe calls).
bool g_tell_user = false;
volatile bool g_told = false;  // the dialog was shown: the marker isn't needed
char g_marker[1024] = "";      // <log folder>/crashed: written by a crash, holds the log's path
char g_log_text[1024] = "";    // the log's path, for the marker

/// A text for a command line or a dialog: no quotes, backslashes or newlines.
std::string plain(std::string text) {
  for (char& c : text)
    if (c == '"' || c == '\'' || c == '\\' || c == '$' || c == '`' || c == '\n') c = ' ';
  return text;
}

/// A dialog that tells the user why the program has to close, and waits for OK.
void show_dialog(const std::string& title, const std::string& message) {
  const std::string t = plain(title), m = plain(message);
#if defined(_WIN32)
  MessageBoxA(nullptr, m.c_str(), t.c_str(), MB_OK | MB_ICONERROR | MB_TOPMOST);
#elif defined(__APPLE__)
  const std::string cmd = "osascript -e 'display alert \"" + t + "\" message \"" + m + "\" as critical' >/dev/null 2>&1";
  (void)!std::system(cmd.c_str());
#else
  const std::string cmd = "zenity --error --title=\"" + t + "\" --text=\"" + m + "\" >/dev/null 2>&1";
  (void)!std::system(cmd.c_str());
#endif
}

/// Leaves the log's path for the next start (async-signal-safe).
void write_marker() {
#if !defined(_WIN32)
  if (!g_marker[0] || g_told) return;
  const int fd = ::open(g_marker, O_WRONLY | O_CREAT | O_TRUNC, 0644);
  if (fd < 0) return;
  (void)!::write(fd, g_log_text, std::strlen(g_log_text));
  ::close(fd);
#endif
}

void write_backtrace() {
#if !defined(_WIN32)
  void* frames[64];
  const int n = ::backtrace(frames, 64);
  const int fd = g_fd;
  if (fd >= 0) ::backtrace_symbols_fd(frames, n, fd);
  ::backtrace_symbols_fd(frames, n, 2);
#endif
}

#if !defined(_WIN32)
void on_fatal_signal(int sig) {
  crash_write("\n*** CRASH: ");
  crash_write(sig == SIGSEGV   ? "segmentation fault (SIGSEGV)"
              : sig == SIGBUS  ? "bus error (SIGBUS)"
              : sig == SIGABRT ? "abort (SIGABRT)"
              : sig == SIGILL  ? "illegal instruction (SIGILL)"
              : sig == SIGFPE  ? "arithmetic error (SIGFPE)"
                               : "fatal signal");
  crash_write(" in thread ");
  crash_write(current_thread_name());
  crash_write("\nBacktrace:\n");
  write_backtrace();
  crash_write("*** end of crash report\n");
  write_marker();
  // Let the system finish the job (and write its own crash report).
  std::signal(sig, SIG_DFL);
  std::raise(sig);
}
#else
// The crashed thread's stack, from the exception's context: module + offset for every frame, and
// the function and line where symbols (.pdb) are next to the program. Allocates and takes
// DbgHelp's lock: acceptable here, the process is going down anyway.
void write_windows_backtrace(EXCEPTION_POINTERS* info) {
  if (info == nullptr || info->ContextRecord == nullptr) return;
  HANDLE process = GetCurrentProcess();
  HANDLE thread = GetCurrentThread();
  SymSetOptions(SYMOPT_LOAD_LINES | SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS);
  const bool symbols = SymInitialize(process, nullptr, TRUE) != FALSE;
  CONTEXT context = *info->ContextRecord;
  STACKFRAME64 frame{};
  frame.AddrPC.Offset = context.Rip;
  frame.AddrPC.Mode = AddrModeFlat;
  frame.AddrFrame.Offset = context.Rbp;
  frame.AddrFrame.Mode = AddrModeFlat;
  frame.AddrStack.Offset = context.Rsp;
  frame.AddrStack.Mode = AddrModeFlat;
  char buf[1024];
  for (int i = 0; i < 48; ++i) {
    if (!StackWalk64(IMAGE_FILE_MACHINE_AMD64, process, thread, &frame, &context, nullptr, SymFunctionTableAccess64,
                     SymGetModuleBase64, nullptr) ||
        frame.AddrPC.Offset == 0) {
      break;
    }
    const DWORD64 pc = frame.AddrPC.Offset;
    char module[MAX_PATH] = "?";
    DWORD64 base = 0;
    HMODULE m = nullptr;
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCSTR>(pc), &m)) {
      base = reinterpret_cast<DWORD64>(m);
      char path[MAX_PATH];
      if (GetModuleFileNameA(m, path, MAX_PATH) > 0) {
        const char* slash = std::strrchr(path, '\\');
        std::snprintf(module, sizeof module, "%s", slash ? slash + 1 : path);
      }
    }
    int len = std::snprintf(buf, sizeof buf, "  %2d  %s+0x%llx", i, module, static_cast<unsigned long long>(pc - base));
    if (symbols) {
      alignas(SYMBOL_INFO) char storage[sizeof(SYMBOL_INFO) + 256];
      auto* sym = reinterpret_cast<SYMBOL_INFO*>(storage);
      sym->SizeOfStruct = sizeof(SYMBOL_INFO);
      sym->MaxNameLen = 255;
      DWORD64 displacement = 0;
      if (SymFromAddr(process, pc, &displacement, sym)) {
        len += std::snprintf(buf + len, sizeof buf - static_cast<std::size_t>(len), "  %s", sym->Name);
        IMAGEHLP_LINE64 line{};
        line.SizeOfStruct = sizeof(line);
        DWORD column = 0;
        if (SymGetLineFromAddr64(process, pc, &column, &line) && len < static_cast<int>(sizeof buf)) {
          const char* file = std::strrchr(line.FileName, '\\');
          std::snprintf(buf + len, sizeof buf - static_cast<std::size_t>(len), "  (%s:%lu)", file ? file + 1 : line.FileName,
                        line.LineNumber);
        }
      }
    }
    crash_write(buf);
    crash_write("\n");
  }
  if (symbols) SymCleanup(process);
}

LONG WINAPI on_unhandled_exception(EXCEPTION_POINTERS* info) {
  char buf[160];
  std::snprintf(buf, sizeof buf, "\n*** CRASH: exception 0x%08lX in thread %s\n",
                info && info->ExceptionRecord ? info->ExceptionRecord->ExceptionCode : 0UL, current_thread_name());
  crash_write(buf);
  crash_write("Backtrace:\n");
  write_windows_backtrace(info);
  crash_write("*** end of crash report\n");
  if (g_tell_user)
    show_dialog("OpenIris 2 has to close", "OpenIris 2 hit an error it can't recover from and has to close.\n\nThe log has the details: " +
                                               std::string(g_log_text));
  return EXCEPTION_CONTINUE_SEARCH;
}
#endif

void on_terminate() {
  // An exception nobody caught (or std::terminate called directly): say what it was.
  std::string what = "no exception";
  if (const auto e = std::current_exception()) {
    try {
      std::rethrow_exception(e);
    } catch (const std::exception& ex) {
      what = std::string("exception: ") + ex.what();
    } catch (...) {
      what = "unknown exception";
    }
  }
  const std::string text = "\n*** CRASH: terminate (" + what + ") in thread " + current_thread_name() + "\n";
  crash_write(text.c_str());
  if (g_tell_user) {
    show_dialog("OpenIris 2 has to close",
                "OpenIris 2 hit an error it can't recover from and has to close.\n\n" + what + "\n\nThe log has the details: " +
                    std::string(g_log_text));
    g_told = true;
  }
  std::abort();  // the SIGABRT handler adds the backtrace
}

void install_crash_handlers() {
  static bool installed = false;
  if (installed) return;
  installed = true;
#if !defined(_WIN32)
  for (int sig : {SIGSEGV, SIGBUS, SIGABRT, SIGILL, SIGFPE}) std::signal(sig, on_fatal_signal);
#else
  SetUnhandledExceptionFilter(on_unhandled_exception);
#endif
  std::set_terminate(on_terminate);
}

void prune(const fs::path& folder, const std::string& program, int keep) {
  std::error_code ec;
  std::vector<fs::path> logs;
  for (const auto& e : fs::directory_iterator(folder, ec)) {
    const auto name = e.path().filename().string();
    if (e.path().extension() == ".jsonl" && name.rfind(program + "_", 0) == 0) logs.push_back(e.path());
  }
  std::sort(logs.begin(), logs.end());  // names start with the date and time
  for (std::size_t i = 0; i + static_cast<std::size_t>(std::max(1, keep)) < logs.size(); ++i) fs::remove(logs[i], ec);
}

}  // namespace

const char* to_string(LogLevel level) {
  switch (level) {
    case LogLevel::Debug: return "debug";
    case LogLevel::Info: return "info";
    case LogLevel::Warning: return "WARNING";
    case LogLevel::Error: return "ERROR";
  }
  return "?";
}

fs::path default_log_folder() { return default_data_folder() / "logs"; }

void start_log(const fs::path& folder, const std::string& program, int keep) {
  std::error_code ec;
  fs::create_directories(folder, ec);
  const fs::path path = folder / (program + "_" + local_time(true) + ".jsonl");
  std::FILE* f = std::fopen(path.string().c_str(), "a");
  {
    std::lock_guard lock(g_mutex);
    if (g_file) std::fclose(g_file);
    g_file = f;
    g_path = f ? path : fs::path();
#if !defined(_WIN32)
    g_fd = f ? ::fileno(f) : -1;
#endif
  }
  if (!f) {
    std::fprintf(stderr, "openiris: can't write the log in %s\n", folder.string().c_str());
    return;
  }
  prune(folder, program, keep);
  std::snprintf(g_log_text, sizeof g_log_text, "%s", path.string().c_str());
  std::snprintf(g_marker, sizeof g_marker, "%s", (folder / "crashed").string().c_str());
  install_crash_handlers();
  log_info("log", program + " " + build_id() + " started; log " + path.string());
}

void tell_user_on_crash() {
  g_tell_user = true;
  if (!g_marker[0]) return;
  std::error_code ec;
  const fs::path marker = g_marker;
  if (!fs::exists(marker, ec)) return;
  std::string previous;
  if (std::FILE* f = std::fopen(marker.string().c_str(), "r")) {
    char buf[1024] = "";
    if (std::fgets(buf, sizeof buf, f)) previous = buf;
    std::fclose(f);
  }
  fs::remove(marker, ec);
  log_warning("log", "the last run ended in a crash; its log: " + previous);
  show_dialog("OpenIris 2 closed unexpectedly",
              "OpenIris 2 crashed the last time it ran.\n\nThe log has the details: " + previous);
}

fs::path log_path() {
  std::lock_guard lock(g_mutex);
  return g_path;
}

namespace {

/// "debug", "info", "warning", "error": the word in a line of the log.
const char* level_word(LogLevel level) {
  switch (level) {
    case LogLevel::Debug: return "debug";
    case LogLevel::Info: return "info";
    case LogLevel::Warning: return "warning";
    case LogLevel::Error: return "error";
  }
  return "info";
}

// Writes a line (JSON, with its newline) to the log and the sessions' copies, and keeps its text for
// people.
void emit(const nlohmann::ordered_json& j, const std::string& display, LogLevel level) {
  // Never throws: a message with bytes that aren't text is written with them replaced.
  const std::string line = j.dump(-1, ' ', false, nlohmann::ordered_json::error_handler_t::replace) + '\n';
  if (level >= LogLevel::Warning) std::fprintf(stderr, "%s\n", display.c_str());
  std::lock_guard lock(g_mutex);
  g_recent.push_back(display);
  while (g_recent.size() > kRecent) g_recent.pop_front();
  if (g_file) {
    std::fputs(line.c_str(), g_file);
    std::fflush(g_file);  // a crash right after loses nothing
  }
  for (SessionLog* s : g_sessions) s->append(j, line);
}

std::string display_line(LogLevel level, const std::string& category, const std::string& message) {
  return local_time(false) + "  [" + current_thread_name() + "]  " + to_string(level) + "  " + category + ": " + message;
}

nlohmann::ordered_json line_of(LogLevel level, const std::string& category, const std::string& message) {
  return {{"time", local_time(false)},
          {"level", level_word(level)},
          {"category", category},
          {"thread", current_thread_name()},
          {"message", message}};
}

}  // namespace

void log(LogLevel level, const std::string& category, const std::string& message) {
  emit(line_of(level, category, message), display_line(level, category, message), level);
}

void log_event(const Event& e, LogLevel level) {
  if (level == LogLevel::Info && e.message.rfind("error", 0) == 0) level = LogLevel::Error;
  nlohmann::ordered_json j = line_of(level, e.source, e.message);
  // On the data's timeline: the frame set it was at (its number), and when the engine logged it (its own clock, s: for debugging).
  if (e.frame_number != 0) {
    j["frame"] = e.frame_number;
    if (!std::isnan(e.host_time)) j["host_time"] = e.host_time;
  }
  if (!e.data.is_null()) j["data"] = e.data;
  emit(j, display_line(level, e.source, e.message), level);
}

SessionLog::SessionLog(const fs::path& file) {
  file_ = std::fopen(file.string().c_str(), "w");
  if (!file_) return;
  std::lock_guard lock(g_mutex);
  g_sessions.push_back(this);
}

SessionLog::~SessionLog() { close(); }

void SessionLog::set_frame_origin(std::uint64_t first) {
  std::lock_guard lock(g_mutex);
  origin_ = first;
}

void SessionLog::append(const nlohmann::ordered_json& entry, const std::string& line) {
  if (!file_) return;
  if (entry.contains("frame")) {  // a frame set's number, counted from the recording's first (0 before it)
    nlohmann::ordered_json mine = entry;
    const auto frame = entry["frame"].get<std::uint64_t>();
    mine["frame"] = frame >= origin_ ? frame - origin_ : 0;
    const std::string text = mine.dump(-1, ' ', false, nlohmann::ordered_json::error_handler_t::replace) + '\n';
    std::fputs(text.c_str(), file_);
    std::fflush(file_);
    ++lines_;
    return;
  }
  std::fputs(line.c_str(), file_);
  std::fflush(file_);
  ++lines_;
}

void SessionLog::close() {
  std::lock_guard lock(g_mutex);
  g_sessions.erase(std::remove(g_sessions.begin(), g_sessions.end(), this), g_sessions.end());
  if (file_) std::fclose(file_);
  file_ = nullptr;
}

std::uint64_t SessionLog::lines() const {
  std::lock_guard lock(g_mutex);
  return lines_;
}

std::vector<std::string> recent_log_lines(std::size_t n) {
  std::lock_guard lock(g_mutex);
  const std::size_t k = std::min(n, g_recent.size());
  return {g_recent.end() - static_cast<std::ptrdiff_t>(k), g_recent.end()};
}

}  // namespace oi
