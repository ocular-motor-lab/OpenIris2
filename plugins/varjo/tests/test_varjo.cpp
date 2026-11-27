// The varjo plugin (VARJO-SPEC), on the simulated headset: Varjo's axes become OpenIris's, each
// frame's head pose is that frame's own, gaze stays relative to the head while it moves, the head
// reference gives the known relative pose, Varjo's gaze comes through, and a recording gives the
// head and Varjo's gaze back (VARJO-SPEC 10). The plugin's code is linked into the tests (the
// conversions, the record, the simulated subject's truth); the source the tracker runs comes from
// the loaded module, as in the programs, so the truth here is computed from each sample's own frame
// time.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <mutex>
#include <random>
#include <sstream>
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
  const double c = std::cos(deg * kRadPerDeg), s = std::sin(deg * kRadPerDeg);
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
  bool relative = false;  // the head in the world (head.sensor)
  Euler rel;
  std::array<bool, 2> varjo{}, gaze{}, world{};
  std::array<double, 2> varjo_h{}, varjo_v{}, pupil{}, h{}, v{}, world_h{}, world_v{};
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
      const auto head = s->read<out::HeadTrackerPose>();  // the headset's, in its tracking space
      r.head = head.good();
      if (r.head) {
        r.euler = head->euler;
        r.q = head->quaternion;
        r.position = head->position;
      }
      const auto rel = s->read<out::HeadOrientation>();  // the head in the world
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
        const auto w = s->read<out::GazeWorld>(eye);
        r.world[i] = w.good();
        if (r.world[i]) {
          r.world_h[i] = w->h;
          r.world_v[i] = w->v;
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

/// A tracker on the simulated headset, which gives the head and Varjo's gaze itself (no
/// calibration, no whole-frame steps).
void simulated_headset(Tracker& t) {
  t.commands().invoke("source.varjo");
  REQUIRE(t.settings().set("source.varjo.input", std::string("simulated")).empty());
  t.commands().invoke("pipeline.set", {{"frameset", Json::array()}, {"eye", {"pupil.centroid.approx", "pupil.centroid"}}});
}

/// A samples file's rows, keyed by its header.
struct Table {
  std::vector<std::string> header;
  std::vector<std::vector<std::string>> rows;
  [[nodiscard]] int column(const std::string& name) const {
    for (std::size_t i = 0; i < header.size(); ++i) {
      if (header[i] == name) return static_cast<int>(i);
    }
    return -1;
  }
};
Table read_tsv(const std::filesystem::path& file) {
  auto split = [](const std::string& line) {
    std::vector<std::string> out;
    std::stringstream ss(line);
    std::string cell;
    while (std::getline(ss, cell, '\t')) out.push_back(cell);
    return out;
  };
  Table t;
  std::ifstream in(file);
  std::string line;
  if (std::getline(in, line)) t.header = split(line);
  while (std::getline(in, line)) t.rows.push_back(split(line));
  return t;
}
Json read_json(const std::filesystem::path& file) {
  std::ifstream in(file);
  return Json::parse(in);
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
  const double right[3] = {std::sin(10 * kRadPerDeg), 0, std::cos(10 * kRadPerDeg)};
  varjo::fick_angles(varjo::head_direction_from_varjo_gaze(right), h, v);
  CHECK_THAT(h, WithinAbs(10, 1e-9));
  const double up[3] = {0, 2 * std::sin(5 * kRadPerDeg), 2 * std::cos(5 * kRadPerDeg)};  // not normalized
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
  const auto record = std::make_unique<varjo::FrameRecord>();  // each source has its own
  varjo::FrameRecord& r = *record;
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

TEST_CASE("varjo: the plugin gives the source, which gives the head and Varjo's gaze; without the SDK, Start says so") {
  Tracker t;
  REQUIRE(SourceRegistry::instance().plugin_of("varjo") == "varjo");
  // No steps of its own (VARJO-SPEC 10): the source gives what came with each frame.
  for (const auto& s : FrameSetStageRegistry::instance().all()) CHECK(s.name.find("varjo") == std::string::npos);
  t.commands().invoke("source.varjo");
  REQUIRE(t.source()->cameras().size() == 2);
  REQUIRE(t.source()->cameras()[0].width == 640);
  auto gives = [&] {
    std::vector<std::string> ids;
    const Json described = t.commands().invoke("source.describe");
    for (const auto& o : described["outputs"]) ids.push_back(o["id"].get<std::string>());
    return ids;
  };
  auto has = [](const std::vector<std::string>& ids, const char* id) { return std::find(ids.begin(), ids.end(), id) != ids.end(); };
  {
    const auto ids = gives();
    CHECK(has(ids, "oi/head/tracker_pose"));  // the headset's own, in its tracking space
    CHECK(has(ids, "varjo/gaze"));
    CHECK(has(ids, "varjo/pupil"));
    const Json listing = t.commands().invoke("pipeline.list");
    REQUIRE(listing["order"][0] == "source");  // the first producer (PLUGINS-SPEC 9.1)
    CHECK(listing["steps"]["source"]["list"] == "source");
    CHECK(listing["steps"]["source"]["component"] == "varjo");
  }
  // Varjo's gaze off: the source doesn't give it (at the next build of the pipeline: Start).
  REQUIRE(t.settings().set("source.varjo.gaze", false).empty());
  t.commands().invoke("pipeline.set", {{"frameset", Json::array()}});
  {
    const auto ids = gives();
    CHECK(has(ids, "oi/head/tracker_pose"));
    CHECK_FALSE(has(ids, "varjo/gaze"));
    CHECK_FALSE(has(ids, "varjo/pupil"));
  }
  REQUIRE(t.settings().set("source.varjo.gaze", true).empty());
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

TEST_CASE("varjo: a headset has two cameras, its templates give them, and a rig of another count is refused (PLUGINS-SPEC 8.15)") {
  Tracker t;
  t.commands().invoke("source.varjo");
  const Json listed = t.commands().invoke("rig.templates");
  CHECK(listed["title"] == "Varjo headset");
  CHECK(listed["min_cameras"] == 2);
  CHECK(listed["max_cameras"] == 2);
  REQUIRE(listed["templates"].size() == 2);
  CHECK(listed["templates"][0]["name"] == "Varjo headset");
  CHECK(listed["templates"][1]["name"] == "Simulated Varjo headset");
  // The simulated headset's cameras are exact: the rig the source gave when it was the simulated one.
  t.commands().invoke("rig.template", {{"name", "Simulated Varjo headset"}});
  CHECK(t.settings().snapshot()->rig().camera(0).calibration == CameraKnown::Typed);
  CHECK(t.settings().snapshot()->rig().camera(1) == varjo::simulated_camera_rig(1));
  CHECK(t.settings().to_json().at("rig.camera1.sees") == "right eye");
  CHECK_THROWS_WITH(t.commands().invoke("settings.set", {{"path", "rig.cameras"}, {"value", 3}}), Catch::Matchers::ContainsSubstring("exactly 2 cameras"));
  CHECK_THROWS_WITH(t.commands().invoke("settings.set", {{"path", "rig.cameras"}, {"value", 1}}), Catch::Matchers::ContainsSubstring("exactly 2 cameras"));
  CHECK(t.settings().to_json().at("rig.cameras") == 2);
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

TEST_CASE("varjo: the head step reads the head from the source; with synthetic eyes it gives none") {
  Tracker t;
  REQUIRE(t.load_profile("Varjo headset (simulated)").empty());
  REQUIRE(t.plugin_problems().empty());
  const Json listing = t.commands().invoke("pipeline.list");
  CHECK(listing["steps"]["head.sensor"]["inputs"]["oi/head/tracker_pose"]["from"] == "source");
  // Synthetic eyes give no head: the head step still runs (everything it reads is optional), and
  // with no tracker, it gives no head.
  t.commands().invoke("source.synthetic");
  INFO(Json(t.plugin_problems()).dump());
  CHECK(t.plugin_problems().empty());
}

TEST_CASE("varjo: the profiles load, the headset's and the simulated one", "[realtime]") {
  for (const char* name : {"Varjo headset", "Varjo headset (simulated)"}) {
    INFO(name);
    Tracker t;
    REQUIRE(t.load_profile(name).empty());
    const Json lists = t.step_lists();
    CHECK(lists["calibration"].dump().find("head.reference") != std::string::npos);  // the head at rest
    CHECK(lists["frameset"].dump().find("head.sensor") != std::string::npos);  // the head, from the source's pose
  }
  Tracker t;
  REQUIRE(t.load_profile("Varjo headset (simulated)").empty());
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 100; }, 10.0));
  const auto s = t.latest_sample();
  REQUIRE(s);
  CHECK(s->read<out::HeadTrackerPose>().good());
  CHECK(s->read<out::HeadOrientation>().good());  // the head in the world: the tracker's space until zeroed
  CHECK(s->read<out::PupilCenter>(Eye::Left).good());
  CHECK(s->read<out::PupilCenter>(Eye::Right).good());
  CHECK(s->read<out::varjo::Gaze>(Eye::Left).good());
  t.commands().invoke("tracking.stop");
}

TEST_CASE("varjo: the calibration's one target takes the head's zero; the head in the world from there", "[realtime]") {
  // The PI's head calibration (VARJO-SPEC 5, PLUGINS-SPEC 8.11 decision 4): looking at the center
  // target with the head at rest, the gaze calibration's one target also takes the head's heading
  // at rest; then the head in the world is its turn from there, its pitch and roll still from
  // gravity. The simulated head rests turned 40° to the right, 10° chin up and 5° right ear down in
  // Varjo's tracking space, held still while the zero is taken, then moves.
  Tracker t;
  REQUIRE(t.load_profile("Varjo headset (simulated)").empty());
  REQUIRE(t.settings().set("source.varjo.simulated.rest_yaw", 40.0).empty());
  REQUIRE(t.settings().set("source.varjo.simulated.rest_pitch", 10.0).empty());
  REQUIRE(t.settings().set("source.varjo.simulated.rest_roll", 5.0).empty());
  REQUIRE(t.settings().set("source.varjo.simulated.head", 0.0).empty());
  Collector c(t);
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 50; }, 10.0));
  t.commands().invoke("calibration.start", {{"component", "gaze.eye_model"}, {"procedure", "one_point"}});
  REQUIRE(wait_for([&] { return t.calibration_status()["active"] == false; }, 20.0));
  INFO(t.calibration_status().dump());
  REQUIRE(t.calibration_status()["result"]["ok"] == true);
  CHECK(t.calibration_status()["result"]["message"].get<std::string>().find("head at rest") != std::string::npos);
  const auto model = t.models().get("oi/model/head_reference");
  REQUIRE(model);
  CHECK_THAT(model->values.value("yaw_deg", 0.0), WithinAbs(-40, 1e-9));  // right-hand: + to the left
  REQUIRE(t.models().get("oi/model/eye"));  // the eyes placed by the same run

  // Now the head moves around its rest posture: in the world, its turn from the heading at rest.
  REQUIRE(t.settings().set("source.varjo.simulated.head", 25.0).empty());
  (void)c.take();
  REQUIRE(wait_for([&] { return c.size() >= 300; }, 10.0));
  t.commands().invoke("tracking.stop");
  varjo::SimulatedParams p;
  p.head = 25.0;
  p.rest_yaw = 40.0;
  p.rest_pitch = 10.0;
  p.rest_roll = 5.0;
  int compared = 0;
  double turned = 0;
  for (const Row& r : c.take()) {
    double yaw = 0, pitch = 0, roll = 0;
    ypr(r.euler, yaw, pitch, roll);
    if (std::abs(yaw - 40.0) < 1e-12 && std::abs(pitch - 10.0) < 1e-12) continue;  // still the old setting
    REQUIRE(r.relative);
    const varjo::SimulatedTruth truth = varjo::simulated_truth(r.t, p);
    double wy = 0, wp = 0, wr = 0;
    ypr(r.rel, wy, wp, wr);
    INFO("frame at " << r.t << " s");
    // Exact: only the heading is zeroed (PLUGINS-SPEC 8.11, decision 2).
    REQUIRE_THAT(wy, WithinAbs(truth.yaw - 40.0, 1e-6));
    REQUIRE_THAT(wp, WithinAbs(truth.pitch, 1e-6));
    REQUIRE_THAT(wr, WithinAbs(truth.roll, 1e-6));
    turned = std::max(turned, std::abs(wy));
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
  t.commands().invoke("calibration.start", {{"component", "gaze.eye_model"}, {"procedure", "grid"}});
  REQUIRE(wait_for([&] { return t.calibration_status()["active"] == false; }, 30.0));
  INFO(t.calibration_status().dump());
  REQUIRE(t.calibration_status()["result"]["ok"] == true);

  (void)c.take();
  REQUIRE(wait_for([&] { return c.size() >= 600; }, 15.0));  // 3 s at 200 Hz
  t.commands().invoke("tracking.stop");
  const varjo::SimulatedParams p;  // the profile's: the head turns ±30°, the eyes ±12° in it
  double worst = 0, worst_world = 0, head_min = 1e9, head_max = -1e9;
  int compared = 0;
  for (const Row& r : c.take()) {
    const varjo::SimulatedTruth truth = varjo::simulated_truth(r.t, p);
    head_min = std::min(head_min, truth.yaw);
    head_max = std::max(head_max, truth.yaw);
    // Gaze in the world (PLUGINS-SPEC 8.11, decision 3): the head's orientation times the eye's. No
    // zero taken (a grid only): the world is the tracker's space.
    const Quaternion head = quaternion_from_euler_zyx(head_euler_from_ypr(truth.yaw, truth.pitch, truth.roll));
    for (std::size_t e = 0; e < 2; ++e) {
      if (!r.gaze[e]) continue;
      worst = std::max({worst, std::abs(r.h[e] - truth.h[e]), std::abs(r.v[e] - truth.v[e])});
      ++compared;
      REQUIRE(r.world[e]);
      const Vec3 d = rotate(head, fick_direction(truth.h[e], truth.v[e]));
      const double wh = std::atan2(-d.y, d.x) * 180 / kPi, wv = std::asin(d.z) * 180 / kPi;
      worst_world = std::max({worst_world, std::abs(r.world_h[e] - wh), std::abs(r.world_v[e] - wv)});
    }
  }
  INFO("gaze within " << worst << "° of the eyes in the head, while the head turned from " << head_min << "° to "
                      << head_max << "°; in the world within " << worst_world << "°");
  CHECK(compared >= 1000);
  CHECK(head_max - head_min > 10.0);
  CHECK(worst < 1.0);
  CHECK(worst_world < 1.5);
  WARN("gaze from the simulated headset's eye images within " << worst << "° of the truth, the head turning "
                                                              << head_max - head_min << "°; in the world within "
                                                              << worst_world << "°");
}

TEST_CASE("varjo: a recording gives the head and Varjo's gaze back, frame by frame", "[realtime]") {
  // Recorded on the simulated headset, then reprocessed: the source is then the recording, which
  // gives back what the headset gave, from its samples file (VARJO-SPEC 10.8, decision 2), under the
  // same step "source"; the head pose reads it as it did live.
  namespace fs = std::filesystem;
  static std::mt19937_64 rng(std::random_device{}());
  const fs::path data = fs::temp_directory_path() / ("openiris2-test-varjo-" + std::to_string(rng()));
  fs::create_directories(data);
  std::string folder;
  {
    Tracker t;
    REQUIRE(t.load_profile("Varjo headset (simulated)").empty());
    REQUIRE(t.settings().set("recording.folder", data.string()).empty());
    t.commands().invoke("tracking.start");
    folder = t.commands().invoke("recording.start", {{"name", "varjo"}}).at("folder").get<std::string>();
    REQUIRE(wait_for([&] { return t.stats().recorder.framesets_written > 200; }, 10.0));
    t.commands().invoke("tracking.stop");
  }
  const Json side = read_json(fs::path(folder) / "varjo_samples.json");
  std::vector<std::string> given;  // the columns the source gave
  for (const auto& c : side["columns"]) {
    if (c.value("step", "") == "source") given.push_back(c["name"].get<std::string>());
  }
  INFO(side["columns"].dump());
  REQUIRE(given.size() >= 10);  // the head (status, quaternion, angles, position), Varjo's gaze and pupil per eye

  Tracker t;
  REQUIRE(t.load_profile("Varjo headset (simulated)").empty());
  REQUIRE(t.settings().set("recording.folder", data.string()).empty());
  t.commands().invoke("playback.open", {{"path", folder}});
  {
    INFO(Json(t.plugin_problems()).dump());
    REQUIRE(t.plugin_problems().empty());
    const Json listing = t.commands().invoke("pipeline.list");
    REQUIRE(listing["order"][0] == "source");
    CHECK(listing["steps"]["source"]["component"] == "recording");
    CHECK(listing["steps"]["head.sensor"]["inputs"]["oi/head/tracker_pose"]["from"] == "source");
  }
  const std::string out = t.commands().invoke("processing.run", Json::object()).at("folder").get<std::string>();
  REQUIRE(t.wait_until_finished(60.0 * time_scale()));
  t.commands().invoke("tracking.stop");

  const Table orig = read_tsv(fs::path(folder) / "varjo_samples.tsv");
  const Table again = read_tsv(fs::path(out) / "reprocessed_samples.tsv");
  REQUIRE(again.rows.size() >= orig.rows.size());
  const int fn = orig.column("frame_number");
  const int fn2 = again.column("frame_number");
  REQUIRE(fn >= 0);
  REQUIRE(fn2 >= 0);
  std::map<std::string, std::size_t> by_frame;
  for (std::size_t i = 0; i < again.rows.size(); ++i) by_frame[again.rows[i][static_cast<std::size_t>(fn2)]] = i;
  int compared = 0, good = 0;
  for (const auto& row : orig.rows) {
    const auto it = by_frame.find(row[static_cast<std::size_t>(fn)]);
    REQUIRE(it != by_frame.end());
    const auto& row2 = again.rows[it->second];
    for (const auto& name : given) {
      const int a = orig.column(name), b = again.column(name);
      INFO(name << " at frame " << row[static_cast<std::size_t>(fn)]);
      REQUIRE(b >= 0);
      REQUIRE(row2[static_cast<std::size_t>(b)] == row[static_cast<std::size_t>(a)]);
      good += row[static_cast<std::size_t>(a)] == "good" ? 1 : 0;
    }
    ++compared;
  }
  // Every row the recording has (the live path may have skipped a few frames, which then have
  // none), each with the head measured.
  CHECK(compared == static_cast<int>(orig.rows.size()));
  CHECK(compared > 100);
  CHECK(good >= compared);
  // And the reprocessed session says they came from the source.
  const Json side2 = read_json(fs::path(out) / "reprocessed_samples.json");
  int from_source = 0;
  for (const auto& c : side2["columns"]) from_source += c.value("step", "") == "source" ? 1 : 0;
  CHECK(from_source == static_cast<int>(given.size()));
  std::error_code ec;
  fs::remove_all(data, ec);
}
