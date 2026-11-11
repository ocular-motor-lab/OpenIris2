// The varjo plugin (VARJO-SPEC), on the simulated headset: Varjo's axes become OpenIris's, each
// frame's head pose is that frame's own, gaze stays relative to the head while it moves, the head
// reference gives the known relative pose, and Varjo's gaze comes through. The plugin's code is
// linked into the tests (the conversions, the record, the simulated subject's truth); the source and
// steps the tracker runs come from the loaded module, as in the programs, so the truth here is
// computed from each sample's own frame time.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <mutex>
#include <numbers>
#include <thread>
#include <vector>

#include "openiris/clock.hpp"
#include "openiris/eye_model.hpp"
#include "openiris/head_angles.hpp"
#include "openiris/outputs.hpp"
#include "openiris/profiles.hpp"
#include "openiris/tracker.hpp"
#include "varjo.hpp"
#include "varjo/outputs.hpp"

using namespace oi;
using Catch::Matchers::WithinAbs;

namespace {

constexpr double kRad = std::numbers::pi / 180.0;

double time_scale() {
  const char* s = std::getenv("OI_TEST_TIME_SCALE");
  return s ? std::max(1.0, std::atof(s)) : 1.0;
}

bool wait_for(const std::function<bool()>& done, double seconds) {
  const double end = now() + seconds * time_scale();
  while (now() < end) {
    if (done()) return true;
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  return done();
}

/// A Varjo matrix (column-major) of a rotation about one of Varjo's axes (0 x right, 1 y up, 2 z
/// back), right-handed, with a translation in meters.
void varjo_rotation(int axis, double deg, const std::array<double, 3>& t, double (&m)[16]) {
  const double c = std::cos(deg * kRad), s = std::sin(deg * kRad);
  double r[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
  const int a = (axis + 1) % 3, b = (axis + 2) % 3;
  r[a][a] = c;
  r[a][b] = -s;
  r[b][a] = s;
  r[b][b] = c;
  for (int row = 0; row < 4; ++row) {
    for (int col = 0; col < 4; ++col) m[col * 4 + row] = (row < 3 && col < 3) ? r[row][col] : (row == col ? 1.0 : 0.0);
  }
  m[12] = t[0];
  m[13] = t[1];
  m[14] = t[2];
}

void ypr(const Euler& e, double& yaw, double& pitch, double& roll) { ypr_from_head_euler(e, yaw, pitch, roll); }

/// What a test keeps of each sample: copied in the listener, so no sample is held.
struct Row {
  double t = kNaN;
  bool head = false;
  Euler euler;
  Quaternion q;
  Vec3 position;
  bool relative = false;
  Euler rel;
  std::array<bool, 2> varjo{}, gaze{};
  std::array<double, 2> varjo_h{}, varjo_v{}, pupil{}, h{}, v{};
};

/// Collects rows from every sample, under a lock (the listener runs on the live thread).
struct Collector {
  std::mutex mutex;
  std::vector<Row> rows;
  bool on = true;

  explicit Collector(Tracker& t) {
    rows.reserve(20000);
    t.on_sample([this](const SampleRef& s) {
      Row r;
      r.t = s->info.hw_timestamp;
      const auto head = s->read<out::HeadOrientation>();
      r.head = head.good();
      if (r.head) {
        r.euler = head->euler;
        r.q = head->quaternion;
        r.position = s->read<out::HeadPosition>()->position;
      }
      const auto rel = s->read<out::HeadRelative>();
      r.relative = rel.good();
      if (r.relative) r.rel = rel->euler;
      for (const Eye eye : kEyes) {
        const auto i = static_cast<std::size_t>(index(eye));
        const auto vg = s->read<out::varjo::Gaze>(eye);
        r.varjo[i] = vg.good();
        if (r.varjo[i]) {
          r.varjo_h[i] = vg->h;
          r.varjo_v[i] = vg->v;
        }
        const auto vp = s->read<out::varjo::Pupil>(eye);
        r.pupil[i] = vp.good() ? vp->diameter : kNaN;
        const auto g = s->read<out::GazeAngles>(eye);
        r.gaze[i] = g.good();
        if (r.gaze[i]) {
          r.h[i] = g->h;
          r.v[i] = g->v;
        }
      }
      std::lock_guard lock(mutex);
      if (on && rows.size() < rows.capacity()) rows.push_back(r);
    });
  }
  std::vector<Row> take() {
    std::lock_guard lock(mutex);
    std::vector<Row> out;
    out.swap(rows);
    rows.reserve(20000);
    return out;
  }
  std::size_t size() {
    std::lock_guard lock(mutex);
    return rows.size();
  }
};

/// A tracker on the simulated headset, with the headset's steps (no calibration).
void simulated_headset(Tracker& t) {
  t.commands().invoke("source.varjo");
  REQUIRE(t.settings().set("source.varjo.input", std::string("simulated")).empty());
  t.commands().invoke("pipeline.set", {{"frameset", {"head.varjo", "eyes.varjo"}},
                                       {"eye", {"pupil.centroid.approx", "pupil.centroid"}}});
}

}  // namespace

TEST_CASE("varjo: Varjo's axes become OpenIris's") {
  double yaw = 0, pitch = 0, roll = 0;
  double m[16];

  // Still, standing 1.6 m up, 0.5 m in front of Varjo's origin (-z) and 0.1 m to its right (+x).
  varjo_rotation(1, 0, {0.1, 1.6, -0.5}, m);
  varjo::HeadPose p = varjo::head_pose_from_varjo(m);
  CHECK_THAT(p.orientation.w, WithinAbs(1, 1e-12));
  CHECK_THAT(p.position.x, WithinAbs(500, 1e-9));    // forward
  CHECK_THAT(p.position.y, WithinAbs(-100, 1e-9));   // left: the head is to the right
  CHECK_THAT(p.position.z, WithinAbs(1600, 1e-9));   // up

  // Turned about Varjo's y (up), right-handed: to the subject's left, yaw -30.
  varjo_rotation(1, 30, {0, 0, 0}, m);
  ypr(varjo::head_pose_from_varjo(m).euler, yaw, pitch, roll);
  CHECK_THAT(yaw, WithinAbs(-30, 1e-9));
  CHECK_THAT(pitch, WithinAbs(0, 1e-9));
  CHECK_THAT(roll, WithinAbs(0, 1e-9));

  // About Varjo's x (right), right-handed: -z (forward) turns toward +y (up): chin up.
  varjo_rotation(0, 10, {0, 0, 0}, m);
  ypr(varjo::head_pose_from_varjo(m).euler, yaw, pitch, roll);
  CHECK_THAT(pitch, WithinAbs(10, 1e-9));
  CHECK_THAT(yaw, WithinAbs(0, 1e-9));

  // About Varjo's z (back), right-handed: x (right) turns toward y (up): the right ear goes up,
  // so roll (+ right ear down) is -8.
  varjo_rotation(2, 8, {0, 0, 0}, m);
  ypr(varjo::head_pose_from_varjo(m).euler, yaw, pitch, roll);
  CHECK_THAT(roll, WithinAbs(-8, 1e-9));

  // There and back for any pose, and the quaternion agrees with the angles.
  for (int k = 0; k < 20; ++k) {
    const double y0 = -170 + 17.3 * k, p0 = -40 + 4.1 * k, r0 = 25 - 2.6 * k;
    const Quaternion q = quaternion_from_euler_zyx(head_euler_from_ypr(y0, p0, r0));
    varjo::varjo_matrix_from_head(q, {.x = 1.0 * k, .y = -2.0 * k, .z = 1500.0 + k}, m);
    const varjo::HeadPose back = varjo::head_pose_from_varjo(m);
    ypr(back.euler, yaw, pitch, roll);
    INFO("pose " << k);
    CHECK_THAT(yaw, WithinAbs(y0, 1e-9));
    CHECK_THAT(pitch, WithinAbs(p0, 1e-9));
    CHECK_THAT(roll, WithinAbs(r0, 1e-9));
    const Quaternion q2 = quaternion_from_euler_zyx(back.euler);
    CHECK_THAT(std::abs(q2.w * back.orientation.w + q2.x * back.orientation.x + q2.y * back.orientation.y +
                        q2.z * back.orientation.z),
               WithinAbs(1, 1e-9));
    CHECK_THAT(back.position.y, WithinAbs(-2.0 * k, 1e-9));
  }

  // Gaze: Varjo's rays are +z forward (VARJO-SPEC 9, question 5). Straight ahead, then 10° right,
  // then 5° up.
  double h = 0, v = 0;
  const double ahead[3] = {0, 0, 1};
  varjo::fick_angles(varjo::head_direction_from_varjo_gaze(ahead), h, v);
  CHECK_THAT(h, WithinAbs(0, 1e-12));
  CHECK_THAT(v, WithinAbs(0, 1e-12));
  const double right[3] = {std::sin(10 * kRad), 0, std::cos(10 * kRad)};
  varjo::fick_angles(varjo::head_direction_from_varjo_gaze(right), h, v);
  CHECK_THAT(h, WithinAbs(10, 1e-9));
  const double up[3] = {0, 2 * std::sin(5 * kRad), 2 * std::cos(5 * kRad)};  // not normalized
  varjo::fick_angles(varjo::head_direction_from_varjo_gaze(up), h, v);
  CHECK_THAT(v, WithinAbs(5, 1e-9));
  // The same Fick angles as the core's.
  double back[3];
  varjo::varjo_gaze_from_head_direction(fick_direction(7, -3), back);
  varjo::fick_angles(varjo::head_direction_from_varjo_gaze(back), h, v);
  CHECK_THAT(h, WithinAbs(7, 1e-9));
  CHECK_THAT(v, WithinAbs(-3, 1e-9));
}

TEST_CASE("varjo: the frame record keeps each frame's pose, and forgets a run once it's over") {
  varjo::FrameRecord& r = varjo::frame_record();
  r.reset();
  varjo::HeadPose p;
  p.euler = {.z = 1, .y = 2, .x = 3};
  r.put_pose(5, 0.025, p);
  varjo::HeadPose out;
  REQUIRE(r.pose(5, 0.025, out));
  CHECK(out.euler.y == 2);
  CHECK_FALSE(r.pose(5, 0.030, out));  // another frame's time: another source's frame 5
  CHECK_FALSE(r.pose(6, 0.025, out));
  r.put_pose(5 + varjo::FrameRecord::kPoses, 9.0, p);  // the same slot, much later
  CHECK_FALSE(r.pose(5, 0.025, out));
  r.reset();
  CHECK_FALSE(r.pose(5 + varjo::FrameRecord::kPoses, 9.0, out));

  // Gaze by time: the nearest within the tolerance.
  for (int i = 0; i < 400; ++i) {
    varjo::GazeSample g;
    g.time = 10.0 + 0.005 * i;
    g.eyes[0].pupil_mm = i;
    r.put_gaze(g);
  }
  varjo::GazeSample g;
  REQUIRE(r.gaze_near(10.0 + 0.005 * 390 + 0.001, 0.0025, g));
  CHECK(g.eyes[0].pupil_mm == 390);
  CHECK_FALSE(r.gaze_near(20.0, 0.0025, g));
  CHECK_FALSE(r.gaze_near(10.0 + 0.005 * 10, 0.0025, g));  // long gone from the record
  r.reset();
  CHECK_FALSE(r.gaze_near(10.0 + 0.005 * 390, 0.0025, g));
}

TEST_CASE("varjo: the plugin gives the source and both steps, and without the SDK says so on Start") {
  Tracker t;
  REQUIRE(SourceRegistry::instance().plugin_of("varjo") == "varjo");
  REQUIRE(FrameSetStageRegistry::instance().plugin_of("head.varjo") == "varjo");
  REQUIRE(FrameSetStageRegistry::instance().plugin_of("eyes.varjo") == "varjo");
  t.commands().invoke("source.varjo");
  REQUIRE(t.source()->cameras().size() == 2);
  REQUIRE(t.source()->cameras()[0].width == 640);
  if (!varjo::headset_supported()) {
    // The headset (the default): choosing it opens nothing; starting says what's missing.
    try {
      t.commands().invoke("tracking.start");
      FAIL("tracking started without Varjo's SDK");
    } catch (const std::exception& e) {
      INFO(e.what());
      CHECK(std::string(e.what()).find("Varjo's SDK") != std::string::npos);
      CHECK(std::string(e.what()).find("simulated") != std::string::npos);
    }
    CHECK(t.state() == State::Idle);
  }
}

TEST_CASE("varjo: each frame's head pose is that frame's own, and Varjo's gaze is the eyes'") {
  Tracker t;
  simulated_headset(t);
  // A head turning fast (yaw up to 40 x 2π x 0.23 = 58°/s): a frame early or late would be off by
  // up to 0.3°, far more than the 1e-9° allowed below.
  REQUIRE(t.settings().set("source.varjo.simulated.head", 40.0).empty());
  Collector c(t);
  t.start(Pacing::AsFastAsPossible);
  REQUIRE(wait_for([&] { return c.size() >= 600; }, 60.0));
  t.stop();
  const auto rows = c.take();

  varjo::SimulatedParams p;
  p.head = 40.0;
  int compared = 0;
  double worst_frame_step = 0;
  for (const Row& r : rows) {
    REQUIRE(r.head);
    const varjo::SimulatedTruth truth = varjo::simulated_truth(r.t, p);
    double yaw = 0, pitch = 0, roll = 0;
    ypr(r.euler, yaw, pitch, roll);
    INFO("frame at " << r.t << " s");
    REQUIRE_THAT(yaw, WithinAbs(truth.yaw, 1e-9));
    REQUIRE_THAT(pitch, WithinAbs(truth.pitch, 1e-9));
    REQUIRE_THAT(roll, WithinAbs(truth.roll, 1e-9));
    REQUIRE_THAT(r.position.x, WithinAbs(truth.position.x, 1e-9));
    REQUIRE_THAT(r.position.y, WithinAbs(truth.position.y, 1e-9));
    REQUIRE_THAT(r.position.z, WithinAbs(truth.position.z, 1e-9));
    // Varjo's own gaze, matched to the frame by time.
    for (std::size_t e = 0; e < 2; ++e) {
      REQUIRE(r.varjo[e]);
      REQUIRE_THAT(r.varjo_h[e], WithinAbs(truth.h[e], 1e-9));
      REQUIRE_THAT(r.varjo_v[e], WithinAbs(truth.v[e], 1e-9));
      REQUIRE_THAT(r.pupil[e], WithinAbs(truth.pupil_mm[e], 1e-9));
    }
    const varjo::SimulatedTruth previous = varjo::simulated_truth(r.t - 1.0 / p.frame_rate, p);
    worst_frame_step = std::max(worst_frame_step, std::abs(previous.yaw - truth.yaw));
    ++compared;
  }
  REQUIRE(compared >= 600);
  CHECK(worst_frame_step > 0.2);  // so a pose one frame off would have failed above
}

TEST_CASE("varjo: without the Varjo source running, its steps give nothing") {
  Tracker t;  // synthetic eyes
  t.commands().invoke("pipeline.set", {{"frameset", {"head.varjo", "eyes.varjo"}}});
  Collector c(t);
  t.start(Pacing::AsFastAsPossible);
  REQUIRE(wait_for([&] { return c.size() >= 50; }, 30.0));
  t.stop();
  for (const Row& r : c.take()) {
    REQUIRE_FALSE(r.head);
    REQUIRE_FALSE(r.varjo[0]);
    REQUIRE_FALSE(r.varjo[1]);
  }
}

TEST_CASE("varjo: the profiles load, the headset's and the simulated one", "[realtime]") {
  for (const char* name : {"Varjo headset", "Varjo headset (simulated)"}) {
    INFO(name);
    Tracker t;
    REQUIRE(t.load_profile(name).empty());
    const Json lists = t.step_lists();
    CHECK(lists["calibration"].dump().find("head.reference") != std::string::npos);
    CHECK(lists["frameset"].dump().find("head.varjo") != std::string::npos);
  }
  Tracker t;
  REQUIRE(t.load_profile("Varjo headset (simulated)").empty());
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 100; }, 10.0));
  const auto s = t.latest_sample();
  REQUIRE(s);
  CHECK(s->read<out::HeadOrientation>().good());
  CHECK(s->read<out::PupilCenter>(Eye::Left).good());
  CHECK(s->read<out::PupilCenter>(Eye::Right).good());
  CHECK(s->read<out::varjo::Gaze>(Eye::Left).good());
  t.commands().invoke("tracking.stop");
}

TEST_CASE("varjo: the head reference gives the head's pose relative to its rest posture", "[realtime]") {
  // The PI's head calibration (VARJO-SPEC 5): look straight ahead, head at rest; then the head's
  // angles relative to that posture. The simulated head rests turned 40° to the right in Varjo's
  // tracking space, held still while the reference is set, then moves.
  Tracker t;
  REQUIRE(t.load_profile("Varjo headset (simulated)").empty());
  REQUIRE(t.settings().set("source.varjo.simulated.rest_yaw", 40.0).empty());
  REQUIRE(t.settings().set("source.varjo.simulated.head", 0.0).empty());
  Collector c(t);
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 50; }, 10.0));
  t.commands().invoke("calibration.start", {{"plugin", "head.reference"}});
  REQUIRE(wait_for([&] { return t.calibration_status()["active"] == false; }, 10.0));
  INFO(t.calibration_status().dump());
  REQUIRE(t.calibration_status()["result"]["ok"] == true);
  const auto model = t.models().get("oi/model/head_reference");
  REQUIRE(model);
  CHECK_THAT(model->values.value("yaw", 0.0), WithinAbs(40, 1e-9));
  CHECK_THAT(model->values.value("pitch", 1.0), WithinAbs(0, 1e-9));
  CHECK_THAT(model->values.value("roll", 1.0), WithinAbs(0, 1e-9));

  // Now the head moves around its rest posture: the relative pose is the movement.
  REQUIRE(t.settings().set("source.varjo.simulated.head", 25.0).empty());
  (void)c.take();
  REQUIRE(wait_for([&] { return c.size() >= 300; }, 10.0));
  t.commands().invoke("tracking.stop");
  varjo::SimulatedParams p;
  p.head = 25.0;
  p.rest_yaw = 40.0;
  int compared = 0;
  double turned = 0;
  for (const Row& r : c.take()) {
    double yaw = 0, pitch = 0, roll = 0;
    ypr(r.euler, yaw, pitch, roll);
    if (std::abs(yaw - 40.0) < 1e-12 && std::abs(pitch) < 1e-12) continue;  // still the old setting
    REQUIRE(r.relative);
    const varjo::SimulatedTruth truth = varjo::simulated_truth(r.t, p);
    double ry = 0, rp = 0, rr = 0;
    ypr(r.rel, ry, rp, rr);
    INFO("frame at " << r.t << " s");
    // Exact: the rest posture is only turned (VARJO-SPEC 5).
    REQUIRE_THAT(ry, WithinAbs(truth.yaw - 40.0, 1e-6));
    REQUIRE_THAT(rp, WithinAbs(truth.pitch, 1e-6));
    REQUIRE_THAT(rr, WithinAbs(truth.roll, 1e-6));
    turned = std::max(turned, std::abs(ry));
    ++compared;
  }
  CHECK(compared >= 200);
  CHECK(turned > 1.0);
}

TEST_CASE("varjo: gaze stays relative to the head while the head moves", "[realtime]") {
  // Calibrate the simulated headset's eyes on a grid of targets (head-fixed, as in VR) while the
  // head turns; then the eyes move on their own and the head keeps turning: OpenIris's gaze from the
  // eye images follows the eyes in the head, not the head.
  Tracker t;
  REQUIRE(t.load_profile("Varjo headset (simulated)").empty());
  t.commands().invoke("settings.set", {{"path", "calibration.gaze.eye_model.settle"}, {"value", 0.3}});
  t.commands().invoke("settings.set", {{"path", "calibration.gaze.eye_model.collect"}, {"value", 0.25}});
  Collector c(t);
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 100; }, 10.0));
  t.commands().invoke("calibration.start", {{"plugin", "gaze.eye_model"}, {"procedure", "grid"}});
  REQUIRE(wait_for([&] { return t.calibration_status()["active"] == false; }, 30.0));
  INFO(t.calibration_status().dump());
  REQUIRE(t.calibration_status()["result"]["ok"] == true);

  (void)c.take();
  REQUIRE(wait_for([&] { return c.size() >= 600; }, 15.0));  // 3 s at 200 Hz
  t.commands().invoke("tracking.stop");
  const varjo::SimulatedParams p;  // the profile's: the head turns ±30°, the eyes ±12° in it
  double worst = 0, head_min = 1e9, head_max = -1e9;
  int compared = 0;
  for (const Row& r : c.take()) {
    const varjo::SimulatedTruth truth = varjo::simulated_truth(r.t, p);
    head_min = std::min(head_min, truth.yaw);
    head_max = std::max(head_max, truth.yaw);
    for (std::size_t e = 0; e < 2; ++e) {
      if (!r.gaze[e]) continue;
      worst = std::max({worst, std::abs(r.h[e] - truth.h[e]), std::abs(r.v[e] - truth.v[e])});
      ++compared;
    }
  }
  INFO("gaze within " << worst << "° of the eyes in the head, while the head turned from " << head_min << "° to "
                      << head_max << "°");
  CHECK(compared >= 1000);
  CHECK(head_max - head_min > 10.0);
  CHECK(worst < 1.0);
  WARN("gaze from the simulated headset's eye images within " << worst << "° of the truth, the head turning "
                                                              << head_max - head_min << "°");
}
