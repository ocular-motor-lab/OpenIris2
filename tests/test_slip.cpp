// Tracking the slip (PLUGINS-SPEC 8.12, UI-SPEC 5.6): the eye's center on the sensor (eye.center)
// moves with the eye against the camera (a head drifting in front of a desk's cameras, goggles
// slipping on the head) and not when the eye turns; against the rendered eyes' truth.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <functional>
#include <string>
#include <thread>
#include <vector>

#include "openiris/calibration.hpp"
#include "openiris/clock.hpp"
#include "openiris/eye_model.hpp"
#include "openiris/outputs.hpp"
#include "openiris/rendered_eye.hpp"
#include "openiris/rig.hpp"
#include "openiris/tracker.hpp"
#include "rendered_support.hpp"

using namespace oi;

namespace {

bool wait_for(const std::function<bool()>& done, double seconds) {
  const double end = now() + seconds;
  while (now() < end) {
    if (done()) return true;
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  return done();
}

void set(Tracker& t, const std::string& path, const Json& value) {
  t.commands().invoke("settings.set", {{"path", path}, {"value", value}});
}

double median(std::vector<double> v) {
  std::nth_element(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(v.size() / 2), v.end());
  return v[v.size() / 2];
}

/// Each eye's measured center less the true one (px), over `frames` frame sets taken after the
/// latest one now (frames already rendered or on their way have the old head).
struct Offsets {
  std::array<std::vector<double>, kEyeCount> x, y;
  std::array<double, kEyeCount> truth_x{}, truth_y{};  // the true center, the last frame's
};
Offsets offsets(Tracker& t, RenderedEyeSource& source, int frames) {
  Offsets out;
  std::array<std::uint64_t, kEyeCount> after{};
  if (const auto s0 = t.latest_sample()) {
    for (const Eye eye : kEyes) {
      const int view = s0->layout().view_of(eye);
      if (view >= 0) after[static_cast<std::size_t>(index(eye))] = s0->info.views[static_cast<std::size_t>(view)].frame_number + 8;
    }
  }
  const RenderedEyeParams p = source.params();
  const auto snap = t.settings().snapshot();
  std::uint64_t last = 0;
  const double end = now() + 60;
  while (now() < end && static_cast<int>(out.x[0].size()) < frames) {
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    const auto s = t.latest_sample();
    if (!s || s->info.frame_number == last) continue;
    last = s->info.frame_number;
    std::array<double, kEyeCount> mx{}, my{}, tx{}, ty{};
    bool both = true;
    for (const Eye eye : kEyes) {
      const auto e = static_cast<std::size_t>(index(eye));
      const int view = s->layout().view_of(eye);
      const ViewInfo& vi = s->info.views[static_cast<std::size_t>(view)];
      const auto c = s->read<out::EyeCenter>(eye);
      if (vi.frame_number <= after[e] || !c.good()) {
        both = false;
        break;
      }
      // The true center: where the rig's camera shows the subject's eye's center of rotation.
      const EyeView ev = eye_view(camera_rig(*snap, vi.camera), index(eye));
      REQUIRE(ev.rig_camera.project(rendered_subject_eye(p, eye), tx[e], ty[e]));
      mx[e] = c->center.x;
      my[e] = c->center.y;
    }
    if (!both) continue;
    for (std::size_t e = 0; e < kEyeCount; ++e) {
      out.x[e].push_back(mx[e] - tx[e]);
      out.y[e].push_back(my[e] - ty[e]);
      out.truth_x[e] = tx[e];
      out.truth_y[e] = ty[e];
    }
  }
  return out;
}

}  // namespace

TEST_CASE("tracking the slip: the eye's center holds while the eye turns and follows the head, on rendered eyes",
          "[rendered]") {
  for (const char* setup : {"goggles", "desk"}) {
    INFO(setup);
    Tracker t;
    REQUIRE(t.load_profile("Realistic synthetic eyes, one camera per eye").empty());
    set(t, "source.rendered.setup", setup);
    for (const int c : {0, 1}) t.commands().invoke("rig.reset", {{"camera", c}});  // the new setup's cameras
    RenderedEyeParams where;  // the setup's: where its cameras show the eyes, which move with the head
    where.setup = std::string(setup) == "desk" ? RenderedSetup::Desk : RenderedSetup::Goggles;
    for (const int c : {0, 1}) REQUIRE(oi::test::window_about_eye(t, where, c));
    (void)t.add_step("eye.center");
    REQUIRE(t.plugin_problems().empty());
    t.commands().invoke("tracking.start");
    REQUIRE(wait_for([&] { return t.stats().live_processed > 30; }, 60.0));
    auto* source = dynamic_cast<RenderedEyeSource*>(t.source());
    REQUIRE(source);

    // The eyes turning (±12°, the rendered eyes' own movements), the head where the rig expects it.
    const Offsets still = offsets(t, *source, 25);
    // Then the head 2 mm to the left and 1.5 mm down: a head in a chin rest drifting, goggles slipping.
    set(t, "source.rendered.head_y", 2.0);
    set(t, "source.rendered.head_z", -1.5);
    const Offsets moved = offsets(t, *source, 25);
    t.commands().invoke("tracking.stop");

    for (int e = 0; e < kEyeCount; ++e) {
      const auto i = static_cast<std::size_t>(e);
      INFO((e == 0 ? "left" : "right") << " eye");
      REQUIRE(still.x[i].size() >= 20);
      REQUIRE(moved.x[i].size() >= 20);
      // The eye turning: the center, less the true one, barely moves.
      double spread = 0;
      const double sx = median(still.x[i]), sy = median(still.y[i]);
      for (std::size_t k = 0; k < still.x[i].size(); ++k) {
        spread = std::max(spread, std::hypot(still.x[i][k] - sx, still.y[i][k] - sy));
      }
      // The head moving: it moves as the true center does.
      const double mx = median(moved.x[i]), my = median(moved.y[i]);
      const double true_move = std::hypot(moved.truth_x[i] - still.truth_x[i], moved.truth_y[i] - still.truth_y[i]);
      const double error = std::hypot(mx - sx, my - sy);
      WARN(setup << ", " << (e == 0 ? "left" : "right") << " eye: while the eye turned, within " << spread
                 << " px; the head moved it " << true_move << " px, followed within " << error << " px");
      CHECK(true_move > 20);
      // Measured 2026-11-17: within 0.6 to 0.97 px while the eyes turned; the head's 47.6 px
      // followed within 0.8 to 1.6 px on the goggles, 0.4 to 0.5 px on the desk (1.4 to 1.7 and 0.2
      // to 0.4 px with the scalar geometry before the rig's pinhole gave the moves). On the desk the rendered
      // P4 (the lens's back, inside the pupil) showed when the eye turned and, nearest the pupil, was
      // taken for the glint until the first glint had to have a quarter of the brightest's light: the
      // center jumped 120 px.
      CHECK(spread < 2.0);
      CHECK(error < 2.5);
    }
  }
}

namespace {

/// Gaze against the rendered eyes' truth over `frames` frame sets after the latest one now: each
/// frame's worst eye's error (deg, h or v), and the slip as head.slip gave it (oi/head/slip).
struct GazeAfter {
  std::vector<double> error;
  std::vector<double> left, up, roll, moved;
  int beyond = 0;   // frames flagged beyond the range
  int slipped = 0;  // frames that say the cameras slipped on the head (not the head moving)
};
GazeAfter gaze_after(Tracker& t, RenderedEyeSource& source, int frames) {
  GazeAfter out;
  std::uint64_t after = 0;
  if (const auto s0 = t.latest_sample()) after = s0->info.frame_number + 8;  // frames on their way have the old head
  std::uint64_t last = 0;
  const double end = now() + 60;
  while (now() < end && static_cast<int>(out.error.size()) < frames) {
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    const auto s = t.latest_sample();
    if (!s || s->info.frame_number == last || s->info.frame_number <= after) continue;
    last = s->info.frame_number;
    double worst = 0;
    bool both = true;
    for (const Eye eye : kEyes) {
      const ViewInfo& vi = s->info.views[static_cast<std::size_t>(s->layout().view_of(eye))];
      const auto truth = source.state(vi.camera, eye, vi.frame_number);
      const auto gaze = s->read<out::GazeAngles>(eye);
      if (!truth || !gaze.good()) {
        both = false;
        break;
      }
      worst = std::max({worst, std::abs(gaze->h - truth->h), std::abs(gaze->v - truth->v)});
    }
    const auto m = s->read<out::HeadSlip>();
    if (!both || !m.good()) continue;
    out.error.push_back(worst);
    out.left.push_back(m->left);
    out.up.push_back(m->up);
    out.roll.push_back(m->roll);
    out.moved.push_back(m->moved);
    if (m->range == 1) ++out.beyond;
    if (m->what == 1) ++out.slipped;
  }
  return out;
}

double percentile(std::vector<double> v, double p) {
  std::sort(v.begin(), v.end());
  return v[std::min(v.size() - 1, static_cast<std::size_t>(p * static_cast<double>(v.size())))];
}

}  // namespace

TEST_CASE("following the head: the head's move from each eye's, and back") {
  const EyePlaces at = {Vec3{.x = 1, .y = 31, .z = 0.5}, Vec3{.x = 0, .y = -32, .z = -0.5}};
  const HeadMove want{.left_mm = 2.0, .up_mm = -1.5, .roll_deg = 3.0};
  const EyePlaces now = moved_places(at, want);
  // Rolled 3° (right ear down): the left eye up, the right one down, about the point midway.
  CHECK(now[0].z - at[0].z > want.up_mm + 1.5);
  CHECK(now[1].z - at[1].z < want.up_mm - 1.5);
  CHECK_THAT(now[0].x, Catch::Matchers::WithinAbs(at[0].x, 1e-12));  // forward and back: not moved
  std::array<std::optional<Vec3>, kEyeCount> moved;
  for (std::size_t i = 0; i < kEyeCount; ++i) moved[i] = Vec3{.x = 0, .y = now[i].y - at[i].y, .z = now[i].z - at[i].z};
  HeadMove got;
  REQUIRE(head_move_from_eyes(at, moved, 0.0, got));
  CHECK_THAT(got.left_mm, Catch::Matchers::WithinAbs(want.left_mm, 1e-9));
  CHECK_THAT(got.up_mm, Catch::Matchers::WithinAbs(want.up_mm, 1e-9));
  CHECK_THAT(got.roll_deg, Catch::Matchers::WithinAbs(want.roll_deg, 1e-9));
  // One eye seen, the roll held: the same move.
  for (const int seen : {0, 1}) {
    std::array<std::optional<Vec3>, kEyeCount> one;
    one[static_cast<std::size_t>(seen)] = moved[static_cast<std::size_t>(seen)];
    REQUIRE(head_move_from_eyes(at, one, want.roll_deg, got));
    CHECK_THAT(got.left_mm, Catch::Matchers::WithinAbs(want.left_mm, 1e-9));
    CHECK_THAT(got.up_mm, Catch::Matchers::WithinAbs(want.up_mm, 1e-9));
  }
  CHECK_FALSE(head_move_from_eyes(at, {}, 0.0, got));
  // Against a screen in the world: the eyes moved with the head; cameras on the head slipped instead.
  const EyePlaces world = eyes_in_world(at, want);
  CHECK_THAT(world[0].y, Catch::Matchers::WithinAbs(now[0].y, 1e-12));
  HeadMove slip = want;
  slip.cameras_on_head = true;
  const EyePlaces stayed = eyes_in_world(at, slip);
  CHECK_THAT(stayed[0].y, Catch::Matchers::WithinAbs(at[0].y, 1e-12));
  CHECK_THAT(stayed[1].z, Catch::Matchers::WithinAbs(at[1].z, 1e-12));
}

TEST_CASE("following the head: gaze stays right when the head moves after calibration, on rendered eyes", "[rendered]") {
  struct Case {
    const char* setup;
    bool glints;
  };
  for (const Case c : {Case{"goggles", false}, Case{"goggles", true}, Case{"desk", false}}) {
    INFO(c.setup << (c.glints ? ", pupil-to-glint vector" : ", pupil"));
    Tracker t;
    REQUIRE(t.load_profile("Realistic synthetic eyes, one camera per eye").empty());
    set(t, "source.rendered.setup", c.setup);
    for (const int cam : {0, 1}) t.commands().invoke("rig.reset", {{"camera", cam}});
    RenderedEyeParams where;  // the setup's: where its cameras show the eyes
    where.setup = std::string(c.setup) == "desk" ? RenderedSetup::Desk : RenderedSetup::Goggles;
    for (const int cam : {0, 1}) REQUIRE(oi::test::window_about_eye(t, where, cam));
    set(t, "source.rendered.frame_rate", 30.0);  // half the profile's: half the rendering, the same checks
    (void)t.add_step("eye.center");
    (void)t.add_step("head.slip");  // the slip, before the eyes, from the frames before (PLUGINS-SPEC 8.12 part 4)
    // The desk is a head-fixed setup: its head step (PLUGINS-SPEC 8.12 part 4, decision 17). The
    // goggles, with no sensor, have none.
    if (std::string(c.setup) == "desk") (void)t.add_step("head.fixed");
    REQUIRE(t.plugin_problems().empty());
    set(t, "calibration.gaze.eye_model.use_glints", c.glints);
    set(t, "calibration.gaze.eye_model.settle", 0.4);
    set(t, "calibration.gaze.eye_model.collect", 0.3);
    set(t, "pipeline.eye.center.window", 1000.0);  // the steady center over 1 s (2 by default): waited for below
    // As fast as the frames render, in their own time (tests/rendered_support.hpp).
    t.commands().invoke("tracking.start", {{"pacing", "as_fast_as_possible"}});
    REQUIRE(wait_for([&] { return t.stats().live_processed > 30; }, 60.0));
    auto* source = dynamic_cast<RenderedEyeSource*>(t.source());
    REQUIRE(source);
    // The grid also sets the torsion reference at its center target (PLUGINS-SPEC 8.5.1), and the
    // rendered eye's torsion swings ±2° all the time (0.23 Hz). Torsion is zero at the reference moment,
    // while kappa is fitted at the grid's mean torsion; where the two differ, gaze turns kappa by the
    // difference. Measured 2026-11-22 with the swing on during the grid: on the goggles with the pupil,
    // 0.50 to 0.51° after the move, against 0.40 to 0.44° with no reference. That is a limit of the
    // method, not of following the head, so here the eye holds its torsion while it is calibrated, then
    // swings again, and gaze turns kappa by the torsion measured: after the move 0.33° with the pupil,
    // 0.08° with the vector, 0.09° on the desk (with no torsion measured, 0.42, 0.29 and 0.14°).
    const double swing = source->params().torsion;
    set(t, "source.rendered.torsion", 0.0);
    t.commands().invoke("calibration.start", {{"component", "gaze.eye_model"}, {"procedure", "grid"}});
    REQUIRE(wait_for([&] { return t.calibration_status()["active"] == false; }, 120.0));
    REQUIRE(t.calibration_status()["result"]["ok"] == true);
    set(t, "source.rendered.torsion", swing);
    REQUIRE(t.models().get("oi/model/torsion_reference"));
    const auto model = t.models().get("oi/model/eye");
    REQUIRE(model);
    INFO(model->values.dump());
    REQUIRE(model->values["left"].contains("center_seen_px"));
    REQUIRE(model->values["right"].contains("center_seen_px"));

    // The head where it was calibrated, the eyes moving on their own (±12°).
    REQUIRE(oi::test::wait_frame_time(t, 1.3));  // the steady center's window
    const GazeAfter still = gaze_after(t, *source, 40);
    // Then 2 mm to the left, 1.5 mm down and rolled 2° (right ear down): a head drifting in a chin
    // rest, goggles slipping.
    const RenderedEyeParams before = source->params();
    set(t, "source.rendered.head_y", 2.0);
    set(t, "source.rendered.head_z", -1.5);
    set(t, "source.rendered.head_roll", 2.0);
    const RenderedEyeParams after = source->params();
    set(t, "pipeline.head.slip.range", 5.0);  // within 5 mm
    REQUIRE(oi::test::wait_frame_time(t, 1.3));
    const GazeAfter followed = gaze_after(t, *source, 40);
    const auto head_sample = t.latest_sample();
    REQUIRE(head_sample);
    const auto head_at = head_sample->read<out::HeadPosition>();
    const auto head_turned = head_sample->read<out::HeadOrientation>();
    set(t, "pipeline.head.slip.range", 1.0);  // flagged beyond 1 mm
    set(t, "calibration.gaze.eye_model.follow_head", false);
    const GazeAfter not_followed = gaze_after(t, *source, 40);
    t.commands().invoke("tracking.stop");

    REQUIRE(still.error.size() >= 30);
    REQUIRE(followed.error.size() >= 30);
    REQUIRE(not_followed.error.size() >= 30);
    // The truth: each eye's true move, as one move of the head.
    std::array<std::optional<Vec3>, kEyeCount> true_moves;
    EyePlaces at{};
    double true_farthest = 0;
    for (const Eye eye : kEyes) {
      const auto i = static_cast<std::size_t>(index(eye));
      const Vec3 a = rendered_subject_eye(before, eye), b = rendered_subject_eye(after, eye);
      at[i] = a;
      true_moves[i] = Vec3{.x = 0, .y = b.y - a.y, .z = b.z - a.z};
      true_farthest = std::max(true_farthest, std::hypot(b.y - a.y, b.z - a.z));
    }
    HeadMove truth;
    REQUIRE(head_move_from_eyes(at, true_moves, 0.0, truth));
    const double left = median(followed.left), up = median(followed.up), roll = median(followed.roll);
    WARN(c.setup << (c.glints ? ", vector" : ", pupil") << ": head moved left " << left << ", up " << up << " mm, roll "
                 << roll << "° (truth " << truth.left_mm << ", " << truth.up_mm << ", " << truth.roll_deg
                 << "); still at calibration " << median(still.left) << ", " << median(still.up) << ", "
                 << median(still.roll));
    WARN(c.setup << (c.glints ? ", vector" : ", pupil") << ": gaze error median / 95th: before the move "
                 << median(still.error) << " / " << percentile(still.error, 0.95) << "°, after it followed "
                 << median(followed.error) << " / " << percentile(followed.error, 0.95) << "°, not followed "
                 << median(not_followed.error) << " / " << percentile(not_followed.error, 0.95) << "°");
    // Where the head was calibrated: no move.
    CHECK_THAT(median(still.left), Catch::Matchers::WithinAbs(0.0, 0.1));
    CHECK_THAT(median(still.up), Catch::Matchers::WithinAbs(0.0, 0.1));
    CHECK(still.beyond == 0);
    // The move, as the truth. Measured 2026-11-17: within 0.02 mm and 0.06°.
    CHECK_THAT(left, Catch::Matchers::WithinAbs(truth.left_mm, 0.1));
    CHECK_THAT(up, Catch::Matchers::WithinAbs(truth.up_mm, 0.1));
    CHECK_THAT(roll, Catch::Matchers::WithinAbs(truth.roll_deg, 0.3));
    CHECK_THAT(median(followed.moved), Catch::Matchers::WithinAbs(true_farthest, 0.1));
    CHECK(followed.beyond == 0);                                                // within 5 mm
    CHECK(not_followed.beyond == static_cast<int>(not_followed.error.size()));  // beyond 1 mm
    // What moved, from the rig: the goggles' cameras are on the head (they slipped), the desk's on
    // the world (the head moved).
    const bool on_head = std::string(c.setup) == "goggles";
    CHECK(followed.slipped == (on_head ? static_cast<int>(followed.error.size()) : 0));
    // The head (PLUGINS-SPEC 8.12 part 4): on the desk, head.fixed, where the calibration found it
    // (the move since is the slip, above); on the goggles, no head step and no sensor: no head.
    if (on_head) {
      CHECK_FALSE(head_at.good());
    } else {
      REQUIRE(head_at.good());
      REQUIRE(head_turned.good());
      const Vec3 l = rendered_subject_eye(before, Eye::Left), r = rendered_subject_eye(before, Eye::Right);
      const double true_roll = std::atan2(l.z - r.z, l.y - r.y) * 180 / kPi;
      WARN(c.setup << ": the head fixed at (" << head_at->position.y << ", " << head_at->position.z << ") mm, rolled "
                   << head_turned->euler.x << "°; where it was calibrated (" << (l.y + r.y) / 2 << ", "
                   << (l.z + r.z) / 2 << "), " << true_roll << "°");
      CHECK_THAT(head_at->position.y, Catch::Matchers::WithinAbs((l.y + r.y) / 2, 0.15));
      CHECK_THAT(head_at->position.z, Catch::Matchers::WithinAbs((l.z + r.z) / 2, 0.15));
      CHECK_THAT(head_turned->euler.x, Catch::Matchers::WithinAbs(true_roll, 0.3));
    }
    // Gaze, followed, nearly as good as before the move. Measured 2026-11-18, the head's roll rigid (the
    // eyes rolled with it) and each eye's model moved by the poses (PLUGINS-SPEC 8.12 part 5), each
    // frame's worse eye, h or v, the median: on the goggles with the pupil 0.25° after against 0.23°
    // before, with the pupil-to-glint vector 0.29° against 0.14°, on the desk 0.14° against 0.10°
    // (with the linear follow it replaced, 0.48, 0.38 and 0.42°); not followed, 3.7° (the vector) to
    // 14° (the pupil) off. Before the move it depends on where the eyes happened to look, so the limit
    // is the same for all.
    CHECK(median(followed.error) < 0.45);
    CHECK(median(not_followed.error) > 2.0);
  }
}

TEST_CASE("tracking the slip: the eye model's grid measures each eye's cornea, near the rendered eye's", "[rendered]") {
  // eye.center's k, fitted on the glints at the targets, gives where the cornea's center is: the
  // rendered eyes are Le Grand's, the cornea's center 5.7 mm in front of the center of rotation.
  Tracker t;
  REQUIRE(t.load_profile("Realistic synthetic eyes, one camera per eye").empty());
  (void)t.add_step("eye.center");
  set(t, "calibration.gaze.eye_model.settle", 0.4);
  set(t, "calibration.gaze.eye_model.collect", 0.3);
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 30; }, 60.0));
  t.commands().invoke("calibration.start", {{"component", "gaze.eye_model"}, {"procedure", "grid"}});
  REQUIRE(wait_for([&] { return t.calibration_status()["active"] == false; }, 120.0));
  REQUIRE(t.calibration_status()["result"]["ok"] == true);
  const auto model = t.models().get("oi/model/eye");
  REQUIRE(model);
  t.commands().invoke("tracking.stop");
  for (const Eye eye : kEyes) {
    const char* key = eye == Eye::Left ? "left" : "right";
    INFO(key << ": " << model->values[key].dump());
    const Json& fitted = model->values[key]["fitted"];
    CHECK(std::find(fitted.begin(), fitted.end(), Json("cornea")) != fitted.end());
    ModelEye m;
    REQUIRE(model_eye(model->values[key], m));
    WARN(key << " eye: the cornea's center " << m.eye.shape.cornea_offset_mm << " mm, the pupil " << m.eye.shape.pupil_distance_mm
              << " mm");
    CHECK_THAT(m.eye.shape.cornea_offset_mm, Catch::Matchers::WithinAbs(5.7, 0.4));
  }
}
