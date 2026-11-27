// The frame change's before/after table for the Varjo plugin (issue #85; tests/test_frame_dump.cpp has
// the kinds): Varjo's matrices and rays become the head's pose and directions, and the simulated
// subject's truth. Hidden: runs only by its tag, with OI_FRAME_DUMP naming the file's base (this
// writes BASE.varjo).
#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <initializer_list>
#include <sstream>
#include <string>
#include <thread>

#include "openiris/clock.hpp"
#include "openiris/eye_model.hpp"
#include "openiris/head_angles.hpp"
#include "openiris/tracker.hpp"
#include "varjo.hpp"

#ifndef OI_DUMP_NEW_FRAME
#define OI_DUMP_NEW_FRAME 0
#endif

using namespace oi;

namespace {

constexpr bool kNewFrame = OI_DUMP_NEW_FRAME != 0;
Vec3 in(const Vec3& v) { return kNewFrame ? Vec3{.x = v.x, .y = -v.y, .z = -v.z} : v; }
Quaternion in(const Quaternion& q) { return kNewFrame ? Quaternion{.w = q.w, .x = q.x, .y = -q.y, .z = -q.z} : q; }

class Table {
 public:
  void row(const std::string& name, const char* kind, std::initializer_list<double> values) {
    out_ << name << '\t' << kind;
    char buffer[40];
    for (const double v : values) {
      std::snprintf(buffer, sizeof buffer, "\t%.12g", v);
      out_ << buffer;
    }
    out_ << '\n';
  }
  void vec(const std::string& name, const Vec3& v) { row(name, "vec", {v.x, v.y, v.z}); }
  void quat(const std::string& name, const Quaternion& q) { row(name, "quat", {q.w, q.x, q.y, q.z}); }
  void euler(const std::string& name, const Euler& e) { row(name, "eul", {e.z, e.y, e.x}); }
  [[nodiscard]] std::string text() const { return out_.str(); }

 private:
  std::ostringstream out_;
};

/// A Varjo matrix (column-major) of a rotation about one of Varjo's axes (0 x right, 1 y up, 2 z back),
/// right-handed, with a translation in meters.
void varjo_rotation(int axis, double deg, const std::array<double, 3>& t, double (&m)[16]) {
  const double c = std::cos(deg * kRadPerDeg), s = std::sin(deg * kRadPerDeg);
  double r[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
  const int a = (axis + 1) % 3, b = (axis + 2) % 3;
  r[a][a] = c;
  r[a][b] = -s;
  r[b][a] = s;
  r[b][b] = c;
  for (int col = 0; col < 3; ++col) {
    for (int row = 0; row < 3; ++row) m[col * 4 + row] = r[row][col];
    m[col * 4 + 3] = 0;
  }
  m[12] = t[0];
  m[13] = t[1];
  m[14] = t[2];
  m[15] = 1;
}

}  // namespace

TEST_CASE("the frame table, varjo: the headset's pose and rays in the head's frame", "[.frame-dump]") {
  const char* base = std::getenv("OI_FRAME_DUMP");
  if (!base) SKIP("OI_FRAME_DUMP names the file to write");
  Table t;
  double m[16];
  for (int axis = 0; axis < 3; ++axis) {
    for (const double deg : {-25.0, 10.0, 40.0}) {
      varjo_rotation(axis, deg, {0.1, 1.6, -0.5}, m);
      const varjo::HeadPose p = varjo::head_pose_from_varjo(m);
      const std::string n = "varjo axis " + std::to_string(axis) + " deg " + std::to_string(static_cast<int>(deg));
      t.quat(n + " orientation", p.orientation);
      t.euler(n + " euler", p.euler);
      t.vec(n + " position", p.position);
    }
  }
  // There and back, from a pose given in the frame.
  for (int k = 0; k < 6; ++k) {
    const Quaternion q = in(quaternion_from_euler_zyx({.z = -170 + 53.0 * k, .y = -40 + 14.0 * k, .x = 25 - 9.0 * k}));
    varjo::varjo_matrix_from_head(q, in(Vec3{.x = 1.0 * k, .y = -2.0 * k, .z = 1500.0 + k}), m);
    const std::string n = "varjo_matrix_from_head " + std::to_string(k);
    for (int i = 0; i < 16; ++i) t.row(n + " m" + std::to_string(i), "ang", {m[i]});
    const varjo::HeadPose back = varjo::head_pose_from_varjo(m);
    t.quat(n + " back orientation", back.orientation);
    t.euler(n + " back euler", back.euler);
    t.vec(n + " back position", back.position);
  }
  // Gaze rays, +z forward in Varjo's.
  const double rays[][3] = {{0, 0, 1}, {0.17, 0, 0.98}, {0, 0.09, 0.99}, {-0.2, -0.15, 0.96}};
  int i = 0;
  for (const auto& r : rays) {
    const double ray[3] = {r[0], r[1], r[2]};
    const Vec3 d = varjo::head_direction_from_varjo_gaze(ray);
    t.vec("varjo gaze " + std::to_string(i) + " direction", d);
    double h = 0, v = 0;
    varjo::fick_angles(d, h, v);
    t.row("varjo gaze " + std::to_string(i) + " fick", "ang", {h, v});
    double back[3];
    varjo::varjo_gaze_from_head_direction(d, back);
    t.row("varjo gaze " + std::to_string(i) + " back", "ang", {back[0], back[1], back[2]});
    ++i;
  }
  for (const double h : {-20.0, 0.0, 15.0}) {
    for (const double v : {-8.0, 0.0, 12.0}) {
      double back[3];
      varjo::varjo_gaze_from_head_direction(fick_direction(h, v), back);
      t.row("varjo_gaze_from_head_direction fick " + std::to_string(static_cast<int>(h)) + " " + std::to_string(static_cast<int>(v)), "ang",
            {back[0], back[1], back[2]});
    }
  }
  // The simulated subject: people's yaw, pitch, roll, the position, each eye's h, v.
  varjo::SimulatedParams p;
  for (const double time : {0.0, 0.7, 1.9, 3.4}) {
    const varjo::SimulatedTruth s = varjo::simulated_truth(time, p);
    const std::string n = "simulated t " + std::to_string(time);
    t.row(n + " ypr", "ang", {s.yaw, s.pitch, s.roll});
    t.vec(n + " position", s.position);
    t.row(n + " eyes", "ang", {s.h[0], s.v[0], s.h[1], s.v[1]});
  }
  std::ofstream(std::string(base) + ".varjo", std::ios::binary) << t.text();
}

// A simulated headset session, recorded after the calibration's one target took the head's zero (the head
// at rest turned 40° right, 10° chin up, 5° right ear down in the tracker's space), the head then moving:
// reprocessed by both builds (openiris2-process FOLDER --as-recorded). OI_FRAME_DUMP_SESSIONS names the folder.
TEST_CASE("the frame table, varjo: a simulated headset session with the head's zero, recorded", "[.frame-dump-session]") {
  const char* folder = std::getenv("OI_FRAME_DUMP_SESSIONS");
  if (!folder) SKIP("OI_FRAME_DUMP_SESSIONS names the folder to record into");
  auto wait = [](const std::function<bool()>& done, double seconds) {
    const double end = now() + seconds;
    while (now() < end) {
      if (done()) return true;
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return done();
  };
  Tracker t;
  REQUIRE(t.load_profile("Varjo headset (simulated)").empty());
  REQUIRE(t.settings().set("source.varjo.simulated.rest_yaw", 40.0).empty());
  REQUIRE(t.settings().set("source.varjo.simulated.rest_pitch", 10.0).empty());
  REQUIRE(t.settings().set("source.varjo.simulated.rest_roll", 5.0).empty());
  REQUIRE(t.settings().set("source.varjo.simulated.head", 0.0).empty());
  t.commands().invoke("tracking.start");
  REQUIRE(wait([&] { return t.stats().live_processed > 50; }, 10.0));
  t.commands().invoke("calibration.start", {{"component", "gaze.eye_model"}, {"procedure", "one_point"}});
  REQUIRE(wait([&] { return t.calibration_status()["active"] == false; }, 20.0));
  REQUIRE(t.calibration_status()["result"]["ok"] == true);
  REQUIRE(t.settings().set("source.varjo.simulated.head", 25.0).empty());
  REQUIRE(t.settings().set("recording.folder", std::string(folder)).empty());
  const std::string session = t.commands().invoke("recording.start", {{"name", "varjo"}}).at("folder").get<std::string>();
  REQUIRE(wait([&] { return t.stats().recorder.framesets_written > 300; }, 20.0));
  t.commands().invoke("recording.stop");
  t.commands().invoke("tracking.stop");
  WARN("recorded " << session);
}
