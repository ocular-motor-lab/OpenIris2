// The program's log: lines in a file per run, recent lines in memory, and crash reports.
#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>

#include <cctype>
#include <cstdlib>

#include <chrono>
#include <csignal>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "openiris/app_folders.hpp"
#include "openiris/log.hpp"
#include "openiris/queue.hpp"
#include "openiris/sample.hpp"

#if !defined(_WIN32)
#include <sys/wait.h>
#include <unistd.h>
#endif

using namespace oi;
namespace fs = std::filesystem;

namespace {
std::string read_file(const fs::path& p) {
  std::ifstream f(p);
  std::stringstream s;
  s << f.rdbuf();
  return s.str();
}
fs::path temp_folder(const std::string& name) {
  const auto dir = fs::temp_directory_path() / ("openiris_log_test_" + name + "_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
  fs::remove_all(dir);
  return dir;
}
}  // namespace

namespace {
// A log file's lines, each a JSON object.
std::vector<nlohmann::json> lines_of(const fs::path& file) {
  std::vector<nlohmann::json> rows;
  std::ifstream in(file);
  for (std::string line; std::getline(in, line);) rows.push_back(nlohmann::json::parse(line));
  return rows;
}
}  // namespace

TEST_CASE("the log writes each line as JSON with time, level, category and thread, and keeps recent lines") {
  const auto dir = temp_folder("lines");
  start_log(dir, "test");
  const auto path = log_path();
  REQUIRE(path.parent_path() == dir);
  CHECK(path.extension() == ".jsonl");
  log_error("calibration", "fit failed: too few samples");
  std::thread([] {
    configure_current_thread("oi-worker", ThreadPriority::Normal);
    log_info("worker", "hello \"quoted\"\nover two lines");
  }).join();
  const auto lines = lines_of(path);  // every line parses: no header, no raw line break inside one
  nlohmann::json fit, hello;
  for (const auto& l : lines) {
    if (l["message"] == "fit failed: too few samples") fit = l;
    if (l["category"] == "worker") hello = l;
  }
  REQUIRE_FALSE(fit.is_null());
  CHECK(fit["level"] == "error");
  CHECK(fit["category"] == "calibration");
  CHECK(fit["thread"] == "main");
  CHECK(fit["time"].is_string());
  CHECK_FALSE(fit.contains("frame"));  // a plain line isn't on the data's timeline
  CHECK_FALSE(fit.contains("data"));
  REQUIRE_FALSE(hello.is_null());
  CHECK(hello["level"] == "info");
  CHECK(hello["thread"] == "oi-worker");
  CHECK(hello["message"] == "hello \"quoted\"\nover two lines");
  const auto recent = recent_log_lines(2);
  REQUIRE(recent.size() == 2);
  CHECK(recent[1].find("worker: hello") != std::string::npos);
}

TEST_CASE("an entry on the data's timeline has its frame and time, and its data; a recording's copy has what came while it ran") {
  const auto dir = temp_folder("events");
  start_log(dir, "test");
  log_info("before", "not in the session");
  Event e;
  e.host_time = 4.5;
  e.frame_number = 17;
  e.source = "model";
  e.message = "model fitted: oi/eye/model";
  e.data = {{"id", "oi/eye/model"}};
  const fs::path session = dir / "session_log.jsonl";
  std::uint64_t counted = 0;
  {
    SessionLog copy(session);
    REQUIRE(copy.ok());
    copy.set_frame_origin(10);  // the recording's first frame set: its numbers count from there
    log_info("during", "in both");
    log_event(e, LogLevel::Warning);
    counted = copy.lines();
    copy.close();
    log_info("after", "not in the session");
  }
  CHECK(counted == 2);

  // The session has the two lines made while it ran; nothing before or after.
  const auto s = lines_of(session);
  REQUIRE(s.size() == 2);
  CHECK(s[0]["category"] == "during");
  CHECK_FALSE(s[0].contains("frame"));
  CHECK(s[1]["category"] == "model");
  CHECK(s[1]["level"] == "warning");
  CHECK(s[1]["frame"] == 7);  // 17, counted from the recording's first set (10), as the samples file's frame_number is
  CHECK(s[1]["host_time"] == 4.5);
  CHECK(s[1]["data"] == nlohmann::json{{"id", "oi/eye/model"}});

  // The log has all of it, the entry as the same line.
  const auto all = lines_of(log_path());
  int in_session = 0;
  bool same = false;
  for (const auto& l : all) {
    in_session += l["category"] == "before" || l["category"] == "during" || l["category"] == "after";
    auto mine = s[1];
    mine["frame"] = 17;  // the log's own line has the run's number
    same = same || l == mine;
  }
  CHECK(in_session == 3);
  CHECK(same);
  // An entry whose message starts with "error" is an error.
  Event failed;
  failed.source = "core";
  failed.message = "error: the cameras stopped";
  log_event(failed);
  CHECK(lines_of(log_path()).back()["level"] == "error");
}

TEST_CASE("only the newest log files are kept") {
  const auto dir = temp_folder("prune");
  fs::create_directories(dir);
  for (int i = 0; i < 5; ++i) std::ofstream(dir / ("test_2020-01-0" + std::to_string(i + 1) + "_00-00-00.jsonl")) << "old";
  std::ofstream(dir / "other_2020-01-01_00-00-00.jsonl") << "another program's";
  start_log(dir, "test", 3);
  int ours = 0;
  for (const auto& e : fs::directory_iterator(dir)) ours += e.path().filename().string().rfind("test_", 0) == 0;
  CHECK(ours == 3);
  CHECK(fs::exists(dir / "other_2020-01-01_00-00-00.jsonl"));
  CHECK_FALSE(fs::exists(dir / "test_2020-01-01_00-00-00.jsonl"));
}

#if !defined(_WIN32)
TEST_CASE("a crash is written to the log, with the thread and a backtrace") {
  const auto dir = temp_folder("crash");
  const pid_t pid = ::fork();
  if (pid == 0) {
    start_log(dir, "crash");
    std::thread([] {
      configure_current_thread("oi-doomed", ThreadPriority::Normal);
      log_info("test", "about to crash");
      std::raise(SIGSEGV);
    }).join();
    ::_exit(0);  // not reached
  }
  int status = 0;
  ::waitpid(pid, &status, 0);
  REQUIRE(WIFSIGNALED(status));
  REQUIRE(WTERMSIG(status) == SIGSEGV);  // the handler hands the crash back to the system
  fs::path file;
  for (const auto& e : fs::directory_iterator(dir)) file = e.path();
  REQUIRE(!file.empty());
  const std::string text = read_file(file);
  CHECK(text.find("about to crash") != std::string::npos);
  CHECK(text.find("*** CRASH: segmentation fault (SIGSEGV) in thread oi-doomed") != std::string::npos);
  CHECK(text.find("Backtrace:") != std::string::npos);
  CHECK(text.find("*** end of crash report") != std::string::npos);
}

TEST_CASE("an uncaught exception is written to the log with its message") {
  const auto dir = temp_folder("terminate");
  const pid_t pid = ::fork();
  if (pid == 0) {
    start_log(dir, "terminate");
    std::thread([] {
      configure_current_thread("oi-thrower", ThreadPriority::Normal);
      throw std::runtime_error("the calibration fit exploded");
    }).join();
    ::_exit(0);
  }
  int status = 0;
  ::waitpid(pid, &status, 0);
  REQUIRE(WIFSIGNALED(status));
  fs::path file;
  for (const auto& e : fs::directory_iterator(dir)) file = e.path();
  const std::string text = read_file(file);
  CHECK(text.find("terminate (exception: the calibration fit exploded) in thread oi-thrower") != std::string::npos);
  CHECK(text.find("Backtrace:") != std::string::npos);
}
#endif

TEST_CASE("a crash report has the version, the profile, the crash with its backtrace and the lines before it, the home folder as ~") {
  const auto dir = temp_folder("report");
  fs::create_directories(dir);
  // The home folder as the app takes it: on Windows %USERPROFILE% (HOME is seldom set there), its paths
  // written with backslashes.
#if defined(_WIN32)
  const std::string home = std::getenv("USERPROFILE") ? std::getenv("USERPROFILE") : "C:\\Users\\nobody";
  const std::string sep = "\\";
#else
  const std::string home = std::getenv("HOME") ? std::getenv("HOME") : "/Users/nobody";
  const std::string sep = "/";
#endif
  auto line = [](const std::string& time, const std::string& category, const std::string& message) {
    return nlohmann::json{{"time", time}, {"level", "info"}, {"category", category}, {"thread", "main"}, {"message", message}}.dump();
  };
  std::ofstream(dir / "x.jsonl") << line("t1", "core", "profile loaded: Torsion video") << "\n"
                                 << line("t2", "model", "model loaded: " + home + sep + "m.json") << "\n"
                                 << "\n*** CRASH: segmentation fault (SIGSEGV) in thread main\nBacktrace:\n0   OpenIris2   0x1 f + 4\n"
                                 << "1   " << home << sep << "lib.dll   0x2 g + 8\n"
                                 << line("t3", "core", "between") << "\n"
                                 << "*** end of crash report\n";
  const std::string r = crash_report(dir / "x.jsonl");
  CHECK(r.find("version: ") != std::string::npos);
  CHECK(r.find("profile: Torsion video") != std::string::npos);
  CHECK(r.find("*** CRASH: segmentation fault (SIGSEGV) in thread main") != std::string::npos);
  CHECK(r.find("0   OpenIris2   0x1 f + 4") != std::string::npos);
  CHECK(r.find("*** end of crash report") != std::string::npos);
  CHECK(r.find("t2 info model: model loaded: ~" + sep + "m.json") != std::string::npos);
  CHECK(r.find("1   ~" + sep + "lib.dll   0x2 g + 8") != std::string::npos);  // the crash's own lines too
  CHECK(r.find(home) == std::string::npos);
  CHECK(r.find("between") == std::string::npos);  // a line that came in between is not in the backtrace
}

#if defined(_WIN32)
TEST_CASE("a crash report on Windows writes the home folder ~ whatever its slashes and case") {
  const auto dir = temp_folder("report-windows");
  fs::create_directories(dir);
  const char* profile = std::getenv("USERPROFILE");
  REQUIRE(profile != nullptr);
  std::string forward = profile;  // C:/Users/name, as a path's generic form writes it
  for (char& c : forward) c = c == '\\' ? '/' : c;
  std::string upper = profile;  // C:\USERS\NAME
  for (char& c : upper) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  std::ofstream(dir / "x.jsonl")
      << nlohmann::json{{"time", "t1"}, {"level", "info"}, {"category", "core"}, {"message", "data folder " + forward + "/OpenIris2"}}.dump()
      << "\n"
      << nlohmann::json{{"time", "t2"}, {"level", "info"}, {"category", "core"}, {"message", "log " + upper + "\\x.jsonl"}}.dump() << "\n"
      << "\n*** CRASH: access violation in thread main\n*** end of crash report\n";
  const std::string r = crash_report(dir / "x.jsonl");
  CHECK(r.find("t1 info core: data folder ~/OpenIris2") != std::string::npos);
  CHECK(r.find("t2 info core: log ~\\x.jsonl") != std::string::npos);
}
#endif

TEST_CASE("the data folder is ~/OpenIris2, unless ~/Documents/OpenIris2 already holds sessions or profiles") {
  namespace fs = std::filesystem;
  const fs::path home = fs::temp_directory_path() / ("openiris2-home-" + std::to_string(std::rand()));
  fs::create_directories(home);
  const char* old_home = std::getenv("HOME");
  const std::string saved = old_home ? old_home : "";
  // The tests' own data folder ($OPENIRIS_DATA) set aside: the defaults are what's checked.
  const char* old_data = std::getenv("OPENIRIS_DATA");
  const std::string saved_data = old_data ? old_data : "";
#if defined(_WIN32)
  _putenv_s("HOME", home.string().c_str());
  _putenv_s("OPENIRIS_DATA", "");
#else
  setenv("HOME", home.c_str(), 1);
  unsetenv("OPENIRIS_DATA");
#endif
  const fs::path current = home / "OpenIris2";
  const fs::path before = home / "Documents" / "OpenIris2";
  CHECK(oi::default_data_folder() == current);  // nothing there yet
  CHECK(oi::recommended_data_folder() == current);
  fs::create_directories(before / "logs");
  CHECK(oi::default_data_folder() == current);  // only logs: start afresh
  fs::create_directories(before / "session_20261108-200935");
  CHECK(oi::default_data_folder() == before);   // sessions there: keep it, nothing moves
  CHECK(oi::default_log_folder() == before / "logs");
  fs::create_directories(current);
  CHECK(oi::default_data_folder() == current);  // the new one exists: it wins
  CHECK(oi::recommended_data_folder() == current);
  // A temporary folder isn't synced by a cloud service.
  CHECK(oi::cloud_sync_of(home).empty());
  // Nor on a USB drive (the system's temporary folder is on the internal one), even one that
  // doesn't exist yet; and a folder on a USB drive, if the test is given one, is named as such.
  CHECK(oi::usb_drive_of(home).empty());
  CHECK(oi::usb_drive_of(home / "not" / "yet").empty());
  if (const char* usb = std::getenv("OPENIRIS_TEST_USB_FOLDER"); usb && *usb) CHECK_FALSE(oi::usb_drive_of(usb).empty());
  // $OPENIRIS_DATA comes first.
#if defined(_WIN32)
  _putenv_s("OPENIRIS_DATA", (home / "elsewhere").string().c_str());
#else
  setenv("OPENIRIS_DATA", (home / "elsewhere").c_str(), 1);
#endif
  CHECK(oi::default_data_folder() == home / "elsewhere");
#if defined(_WIN32)
  _putenv_s("HOME", saved.c_str());
  _putenv_s("OPENIRIS_DATA", saved_data.c_str());
#else
  if (old_home) setenv("HOME", saved.c_str(), 1);
  if (old_data) setenv("OPENIRIS_DATA", saved_data.c_str(), 1);
  else unsetenv("OPENIRIS_DATA");
#endif
  std::error_code ec;
  fs::remove_all(home, ec);
}
