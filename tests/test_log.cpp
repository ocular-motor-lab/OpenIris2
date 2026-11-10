// The program's log: lines in a file per run, recent lines in memory, and crash reports.
#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <csignal>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>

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
