// The shared-memory sample channel.
#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <chrono>
#include <cmath>
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <thread>

#if !defined(_WIN32)
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

#include "openiris/clock.hpp"
#include "openiris/shm.hpp"
#include "openiris/tracker.hpp"

#include <vector>

using namespace oi;

namespace {
double time_scale() {
  const char* s = std::getenv("OI_TEST_TIME_SCALE");
  return s ? std::max(1.0, std::atof(s)) : 1.0;
}

std::string unique_name(const char* base) {
  return std::string(base) + "_" + std::to_string(static_cast<long long>(now() * 1e6) % 100000000);
}

#if !defined(_WIN32)
/// What a tracker that crashed leaves behind: the object, never unlinked, with `size` bytes and,
/// when `writer_pid` isn't 0, a version-2 header naming that writer and `count` records written.
void leave_segment(const std::string& name, std::size_t size, std::uint64_t writer_pid, std::uint64_t count) {
  const std::string path = "/" + name;
  const int fd = shm_open(path.c_str(), O_CREAT | O_EXCL | O_RDWR, 0644);
  REQUIRE(fd >= 0);
  if (size > 0) REQUIRE(ftruncate(fd, static_cast<off_t>(size)) == 0);
  if (writer_pid != 0) {
    void* p = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    REQUIRE(p != MAP_FAILED);
    ShmHeader h{};
    std::memcpy(h.magic, "OISHM002", 8);
    h.version = 2;
    h.capacity = 8;
    h.max_fields = kShmMaxFields;
    h.write_count = count;
    h.writer_pid = writer_pid;
    std::memcpy(p, &h, sizeof h);
    munmap(p, size);
  }
  close(fd);
}

/// A process that has ended: what a crashed writer's pid is.
std::uint64_t dead_pid() {
  const pid_t child = fork();
  if (child == 0) _exit(0);
  REQUIRE(child > 0);
  int status = 0;
  waitpid(child, &status, 0);
  return static_cast<std::uint64_t>(child);
}

/// Waits for the tracker's samples to reach a reader of `name`.
std::uint64_t samples_read(const std::string& name, std::uint64_t at_least) {
  ShmReader reader(name);
  const double end = now() + 5.0 * time_scale();
  while (reader.count() < at_least && now() < end) std::this_thread::sleep_for(std::chrono::milliseconds(1));
  return reader.count();
}
#endif
}  // namespace

TEST_CASE("shm: readers see the newest sample and sequential records") {
  Tracker t;
  t.settings().set("source.cameras.synthetic.frame_rate", 1000.0);
  const std::string name = unique_name("oi2test");
  ShmWriter writer(t, name, 64);
  ShmReader reader(name);
  std::vector<double> r;
  REQUIRE_FALSE(reader.latest(r));  // nothing yet
  t.start();
  const double end = now() + 5.0 * time_scale();
  while (reader.count() < 500 && now() < end) std::this_thread::sleep_for(std::chrono::milliseconds(1));
  REQUIRE(reader.count() >= 500);
  // The fields are named like the samples file's columns: the default stream outputs.
  const int frame = reader.field("frame_number");
  const int status = reader.field("left_pupil_center_status");
  const int x = reader.field("right_pupil_center_x");
  REQUIRE(frame >= 0);
  REQUIRE(status >= 0);
  REQUIRE(x >= 0);
  REQUIRE(reader.field("left_eye_angles_h") >= 0);  // the eye model is in use (no model yet: NaN)
  REQUIRE(reader.field("left_glints_1_position_x") == -1);  // not a default stream output
  REQUIRE(reader.latest(r));
  REQUIRE(r[static_cast<std::size_t>(status)] == static_cast<double>(Status::Good));
  REQUIRE(std::isfinite(r[static_cast<std::size_t>(x)]));
  // Old records are reported as overwritten, not returned stale.
  std::vector<double> old;
  REQUIRE_FALSE(reader.get(0, old));
  t.stop();
  // After stopping, the last records stay readable and in order.
  const std::uint64_t n = reader.count();
  std::vector<double> a, b;
  REQUIRE(reader.get(n - 2, a));
  REQUIRE(reader.get(n - 1, b));
  REQUIRE(b[static_cast<std::size_t>(frame)] > a[static_cast<std::size_t>(frame)]);
}

TEST_CASE("shm: a reader racing the writer never gets a torn record") {
  Tracker t;
  const double rate = 1000.0;
  t.settings().set("source.cameras.synthetic.frame_rate", rate);
  const std::string name = unique_name("oi2race");
  ShmWriter writer(t, name, 8);  // tiny ring: the writer laps readers often
  ShmReader reader(name);
  t.start(Pacing::AsFastAsPossible);  // no frame lost: the set number is the frame's number
  while (reader.count() == 0) std::this_thread::sleep_for(std::chrono::milliseconds(1));
  const auto frame = static_cast<std::size_t>(reader.field("frame_number"));
  const auto time = static_cast<std::size_t>(reader.field("time"));
  std::atomic<bool> stop{false};
  std::uint64_t copies = 0;
  std::uint64_t torn = 0;
  std::thread th([&] {
    std::vector<double> r;
    while (!stop) {
      if (!reader.latest(r)) continue;
      ++copies;
      // For synthetic eyes the set's time is exactly frame_number / rate (nothing lost): a record mixing two
      // samples would break it.
      if (std::abs(r[time] - r[frame] / rate) > 1e-9) ++torn;
    }
  });
  std::this_thread::sleep_for(std::chrono::duration<double>(2.0 * time_scale()));
  stop = true;
  th.join();
  t.stop();
  INFO("copies " << copies << ", torn " << torn);
  REQUIRE(copies > 100);
  REQUIRE(torn == 0);
}

#ifdef OPENIRIS_TEST_PYTHON
TEST_CASE("shm: the Python client reads samples from shared memory") {
  Tracker t;
  t.settings().set("source.cameras.synthetic.frame_rate", 500.0);
  const std::string name = unique_name("oi2py");
  ShmWriter writer(t, name);
  t.start();
  const std::string cmd = std::string("\"") + OPENIRIS_TEST_PYTHON + "\" \"" + OPENIRIS_PYTHON_CLIENT_DIR +
                          "/test_shm.py\" " + name;
#if defined(_WIN32)
  // cmd.exe strips the outer quotes of a command line that starts with one: add another pair.
  const int rc = std::system(("\"" + cmd + "\"").c_str());
#else
  const int rc = std::system(cmd.c_str());
#endif
  t.stop();
  REQUIRE(rc == 0);
}
#endif

#if !defined(_WIN32)
TEST_CASE("shm: a channel left over by a tracker that crashed is replaced") {
  // On macOS an existing object can't be resized: the writer used to fail ("can't size"), and
  // openiris2-serve with it.
  Tracker t;
  t.settings().set("source.cameras.synthetic.frame_rate", 1000.0);
  const std::size_t old_size = sizeof(ShmHeader) + std::size_t{kShmMaxFields} * kShmNameSize +
                               std::size_t{8} * kShmMaxFields * sizeof(double);

  SECTION("an OpenIris 2 channel whose writer died") {
    const std::string name = unique_name("oi2stale");
    leave_segment(name, old_size, dead_pid(), 5);
    ShmReader old_reader(name);  // attached before the tracker starts again
    REQUIRE(old_reader.count() == 5);
    ShmWriter writer(t, name, 64);
    t.start();
    REQUIRE(samples_read(name, 50) >= 50);
    t.stop();
    // The reader of the old one keeps a valid mapping, frozen; it attaches again to follow.
    REQUIRE(old_reader.count() == 5);
  }
  SECTION("an object never sized (a crash right after creating it)") {
    const std::string name = unique_name("oi2empty");
    leave_segment(name, 0, 0, 0);
    ShmWriter writer(t, name, 64);
    t.start();
    REQUIRE(samples_read(name, 50) >= 50);
    t.stop();
  }
  SECTION("something else under that name") {
    const std::string name = unique_name("oi2other");
    leave_segment(name, 100, 0, 0);
    ShmWriter writer(t, name, 64);
    t.start();
    REQUIRE(samples_read(name, 50) >= 50);
    t.stop();
  }
}

TEST_CASE("shm: a second writer leaves a running tracker's channel alone") {
  Tracker t;
  t.settings().set("source.cameras.synthetic.frame_rate", 1000.0);
  const std::string name = unique_name("oi2twice");
  ShmWriter first(t, name, 64);
  Tracker other;
  try {
    ShmWriter second(other, name, 64);
    FAIL("a second writer took a channel in use");
  } catch (const std::runtime_error& e) {
    REQUIRE(std::string(e.what()).find("in use by process " + std::to_string(getpid())) != std::string::npos);
  }
  // The first writer's channel is still there, and still its own.
  t.start();
  REQUIRE(samples_read(name, 50) >= 50);
  t.stop();
}
#endif

extern "C" int oi2_c_reader_latest(const char* name, std::uint64_t* frame, double* left_x);

TEST_CASE("shm: the C header reads the same samples") {
  Tracker t;
  const std::string name = unique_name("oi2c");
  ShmWriter writer(t, name);
  t.start();
  std::this_thread::sleep_for(std::chrono::milliseconds(300));
  std::uint64_t frame = 0;
  double x = 0;
  REQUIRE(oi2_c_reader_latest(name.c_str(), &frame, &x) == 0);
  REQUIRE(frame > 0);
  REQUIRE(std::isfinite(x));
  t.stop();
}

TEST_CASE("shm: when tracking starts with other steps, the fields change and readers see it") {
  Tracker t;
  const std::string name = unique_name("oi2gen");
  ShmWriter writer(t, name, 64, {"*"});
  ShmReader reader(name);
  t.start();
  const double end = now() + 5.0 * time_scale();
  while (reader.count() < 10 && now() < end) std::this_thread::sleep_for(std::chrono::milliseconds(1));
  t.stop();
  REQUIRE(reader.field("left_glints_1_position_x") >= 0);  // everything: the glints too
  const std::uint64_t before = reader.count();
  std::vector<double> r;
  REQUIRE(reader.get(before - 1, r));

  t.remove_step("oi.glints.blob");  // no glints now
  t.start();
  while (reader.count() < before + 10 && now() < end + 5.0 * time_scale()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
  t.stop();
  REQUIRE(reader.field("left_glints_1_position_x") == -1);
  REQUIRE(reader.field("left_pupil_center_x") >= 0);
  REQUIRE_FALSE(reader.get(before - 1, r));  // written with the old fields
  REQUIRE(reader.latest(r));
  REQUIRE(r.size() == reader.fields().size());
}
