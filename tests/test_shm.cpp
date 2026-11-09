// The shared-memory sample channel.
#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <chrono>
#include <cmath>
#include <algorithm>
#include <cstdlib>
#include <thread>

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
}  // namespace

TEST_CASE("shm: readers see the newest sample and sequential records") {
  Tracker t;
  t.settings().set("source.synthetic.frame_rate", 1000.0);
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
  REQUIRE(reader.field("left_gaze_angles_h") >= 0);  // the eye model is in use (no model yet: NaN)
  REQUIRE(reader.field("left_glints_points_count") == -1);  // not a default stream output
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
  t.settings().set("source.synthetic.frame_rate", rate);
  const std::string name = unique_name("oi2race");
  ShmWriter writer(t, name, 8);  // tiny ring: the writer laps readers often
  ShmReader reader(name);
  t.start();
  while (reader.count() == 0) std::this_thread::sleep_for(std::chrono::milliseconds(1));
  const auto frame = static_cast<std::size_t>(reader.field("frame_number"));
  const auto time = static_cast<std::size_t>(reader.field("hw_timestamp"));
  std::atomic<bool> stop{false};
  std::uint64_t copies = 0;
  std::uint64_t torn = 0;
  std::thread th([&] {
    std::vector<double> r;
    while (!stop) {
      if (!reader.latest(r)) continue;
      ++copies;
      // For synthetic eyes the camera clock is exactly frame_number / rate: a record mixing two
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
  t.settings().set("source.synthetic.frame_rate", 500.0);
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

TEST_CASE("shm: when tracking starts with other plugins, the fields change and readers see it") {
  Tracker t;
  const std::string name = unique_name("oi2gen");
  ShmWriter writer(t, name, 64, {"*"});
  ShmReader reader(name);
  t.start();
  const double end = now() + 5.0 * time_scale();
  while (reader.count() < 10 && now() < end) std::this_thread::sleep_for(std::chrono::milliseconds(1));
  t.stop();
  REQUIRE(reader.field("left_glints_points_count") >= 0);  // everything: the glints too
  const std::uint64_t before = reader.count();
  std::vector<double> r;
  REQUIRE(reader.get(before - 1, r));

  t.set_pipeline_stage("glints", "");  // no glints now
  t.start();
  while (reader.count() < before + 10 && now() < end + 5.0 * time_scale()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
  t.stop();
  REQUIRE(reader.field("left_glints_points_count") == -1);
  REQUIRE(reader.field("left_pupil_center_x") >= 0);
  REQUIRE_FALSE(reader.get(before - 1, r));  // written with the old fields
  REQUIRE(reader.latest(r));
  REQUIRE(r.size() == reader.fields().size());
}
