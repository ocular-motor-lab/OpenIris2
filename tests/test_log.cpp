// The program's log: lines in a file per run, recent lines in memory, and crash reports.
#include <catch2/catch_test_macros.hpp>

#include <cstdlib>

#include <chrono>
#include <csignal>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>

#include "openiris/app_folders.hpp"
#include "openiris/log.hpp"
#include "openiris/queue.hpp"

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

TEST_CASE("the log writes each line with time, thread, level and source, and keeps recent lines") {
  const auto dir = temp_folder("lines");
  start_log(dir, "test");
  const auto path = log_path();
  REQUIRE(path.parent_path() == dir);
  log_error("calibration", "fit failed: too few samples");
  std::thread([] {
    configure_current_thread("oi-worker", ThreadPriority::Normal);
    log_info("worker", "hello");
  }).join();
  const std::string text = read_file(path);
  CHECK(text.find("ERROR  calibration: fit failed: too few samples") != std::string::npos);
  CHECK(text.find("[oi-worker]  info  worker: hello") != std::string::npos);
  CHECK(text.find("[main]") != std::string::npos);
  const auto recent = recent_log_lines(2);
  REQUIRE(recent.size() == 2);
  CHECK(recent[1].find("worker: hello") != std::string::npos);
}

TEST_CASE("only the newest log files are kept") {
  const auto dir = temp_folder("prune");
  fs::create_directories(dir);
  for (int i = 0; i < 5; ++i) std::ofstream(dir / ("test_2020-01-0" + std::to_string(i + 1) + "_00-00-00.log")) << "old";
  std::ofstream(dir / "other_2020-01-01_00-00-00.log") << "another program's";
  start_log(dir, "test", 3);
  int ours = 0;
  for (const auto& e : fs::directory_iterator(dir)) ours += e.path().filename().string().rfind("test_", 0) == 0;
  CHECK(ours == 3);
  CHECK(fs::exists(dir / "other_2020-01-01_00-00-00.log"));
  CHECK_FALSE(fs::exists(dir / "test_2020-01-01_00-00-00.log"));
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
