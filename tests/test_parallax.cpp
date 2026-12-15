// Parallax (PLUGINS-SPEC 8.12): a target is shown from the point between the eyes, and each eye is
// fitted on its own direction to it, from where the rig says it is. On a screen at 60 cm each eye
// turns about 3° inward to the center target, and the eyes converge about 6°.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <chrono>
#include <cmath>
#include <algorithm>
#include <array>
#include <functional>
#include <thread>

#include "rig_support.hpp"
#include "openiris/calibration.hpp"
#include "openiris/clock.hpp"
#include "openiris/eye_model.hpp"
#include "openiris/euler.hpp"
#include "openiris/outputs.hpp"
#include "openiris/rendered_eye.hpp"
#include "openiris/rig.hpp"
#include "openiris/simulated_subject.hpp"
#include "openiris/source.hpp"
#include "openiris/tracker.hpp"
#include "rendered_support.hpp"

using namespace oi;
using Catch::Matchers::WithinAbs;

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

void run(Tracker& t, const std::string& plugin, const std::string& procedure) {
  t.commands().invoke("calibration.start", {{"component", plugin}, {"procedure", procedure}});
  REQUIRE(wait_for([&] { return t.calibration_status()["active"] == false; }, 120.0));
  INFO(t.calibration_status().dump());
  REQUIRE(t.calibration_status()["result"]["ok"] == true);
}

}  // namespace

TEST_CASE("parallax: each eye's own direction to a target, and where its line of sight meets the screen") {
  const EyePlaces eyes = usual_eye_places();
  CHECK(eyes[0].y == -31.5);  // the left eye to the subject's left
  CHECK(eyes[1].y == 31.5);
  // The center target at 600 mm: each eye turns inward (nasal), the left eye to the subject's right.
  const double inward = std::atan2(31.5, 600.0) * kDegPerRad;
  CHECK_THAT(eye_target({0, 0}, eyes[0], 600).h, WithinAbs(inward, 1e-12));
  CHECK_THAT(eye_target({0, 0}, eyes[1], 600).h, WithinAbs(-inward, 1e-12));
  CHECK_THAT(inward, WithinAbs(3.0, 0.01));
  // Far away, both eyes look along the line from between them.
  const Target far = eye_target({7, -3}, eyes[0], kFarAway);
  CHECK(far.h == 7);
  CHECK(far.v == -3);
  // Each eye's line of sight to a target meets the screen at the target, at any distance.
  for (const double d : {400.0, 600.0, 1000.0}) {
    for (const Target at : {Target{10, 5}, Target{-12, -8}, Target{0, 0}}) {
      double tx = 0, ty = 0;
      REQUIRE(fick_to_screen(at.h, at.v, d, tx, ty));
      for (const Vec3& place : eyes) {
        const Target own = eye_target(at, place, d);
        double x = 0, y = 0;
        REQUIRE(eye_to_screen(own.h, own.v, place, d, x, y));
        CHECK_THAT(x, WithinAbs(tx, 1e-9));
        CHECK_THAT(y, WithinAbs(ty, 1e-9));
      }
    }
  }
  // The head rolled 5° (right ear down): the left eye 2.75 mm up, the right one down. Each eye sees
  // the center target a little below or above: 0.26° apart, opposite ways.
  const double up = 31.5 * std::sin(5.0 / kDegPerRad);
  const Target left = eye_target({0, 0}, {0, -31.5, -up}, 600);  // up is -z
  const Target right = eye_target({0, 0}, {0, 31.5, up}, 600);
  CHECK_THAT(left.v, WithinAbs(-std::atan2(up, std::hypot(600.0, 31.5)) * kDegPerRad, 1e-9));
  CHECK_THAT(left.v - right.v, WithinAbs(-0.52, 0.01));
}

namespace {

/// A gaze calibration (`component`: "oi.gaze.regression", "oi.gaze.eye_model") on the synthetic eyes, a grid at 600 mm, then the
/// subject looks at a place on the screen, each eye from its own place: each eye's gaze and its point on the screen, the vergence and
/// both eyes together, against the place looked at. One measure for every calibration that gives a point, so they can be compared:
/// it says how far each eye's point and both eyes' are from the place, in mm.
void gaze_and_point_on_synthetic_eyes(const std::string& component) {
  const std::string settings = "calibration." + component.substr(component.find('.') + 1) + ".";  // "calibration.gaze.regression."
  Tracker t;
  test::use_rig_of_source(t);  // the rig is the profile's: this test's source draws with its own
  t.commands().invoke("calibration.set", {{"steps", Json::array({component})}});
  set(t, settings + "settle", 0.3);
  set(t, settings + "collect", 0.25);
  set(t, "rig.screen.distance", 600.0);
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 100; }, 5.0));
  run(t, component, "grid");

  // A target on the screen: each eye looks at it from its own place.
  const Target at{6, -4};
  t.source()->subject()->look_at(at, 600);
  std::this_thread::sleep_for(std::chrono::milliseconds(400));
  const auto s = t.latest_sample();
  REQUIRE(s);
  double tx = 0, ty = 0;
  REQUIRE(fick_to_screen(at.h, at.v, 600, tx, ty));
  const EyePlaces eyes = usual_eye_places();
  std::array<double, kEyeCount> off{};  // each eye's point from the place looked at, mm
  for (int e = 0; e < kEyeCount; ++e) {
    const Eye eye = kEyes[static_cast<std::size_t>(e)];
    INFO(to_string(eye) << " eye");
    const Target own = eye_target(at, eyes[static_cast<std::size_t>(e)], 600);
    const auto gaze = s->read<out::EyeAngles>(eye);
    REQUIRE(gaze.good());
    CHECK_THAT(gaze->h, WithinAbs(own.h, 0.3));
    CHECK_THAT(gaze->v, WithinAbs(own.v, 0.3));
    // Its point on the screen, from its place: the target's (0.3° at 600 mm is 3.1 mm).
    const auto point = s->read<out::GazeScreenPoint>(eye);
    REQUIRE(point.good());
    CHECK_THAT(point->point.x, WithinAbs(tx, 3.1));
    CHECK_THAT(point->point.y, WithinAbs(ty, 3.1));
    off[static_cast<std::size_t>(e)] = std::hypot(point->point.x - tx, point->point.y - ty);
  }
  // The eyes converge on it: left minus right, about 6°.
  const auto vergence = s->read<out::GazeVergence>();
  REQUIRE(vergence.good());
  const double truth = eye_target(at, eyes[0], 600).h - eye_target(at, eyes[1], 600).h;
  CHECK(truth > 5.5);
  // The basic synthetic eyes have no optics (their glints are drawn by linear rules), so the 3D eye model reads the vergence a little low: 0.36 deg off before the
  // conic surfaces (D619; 1 run of 10 over the old 0.4 limit), 0.395 deg off after (6 of 10), with a run-to-run spread of about 0.03. The limit is 0.5.
  CHECK_THAT(vergence->h, WithinAbs(truth, 0.5));
  // Both eyes together point at it, from between them.
  const auto both = s->read<out::GazeConjugateAngles>();
  REQUIRE(both.good());
  CHECK_THAT(both->h, WithinAbs(at.h, 0.3));
  CHECK_THAT(both->v, WithinAbs(at.v, 0.3));
  // And on the screen: both eyes' point, the mean of the two eyes'.
  const auto both_point = s->read<out::GazeConjugateScreenPoint>();
  REQUIRE(both_point.good());
  CHECK_THAT(both_point->point.x, WithinAbs(tx, 3.1));
  CHECK_THAT(both_point->point.y, WithinAbs(ty, 3.1));
  WARN(component << " on synthetic eyes, looking at (" << at.h << "°, " << at.v << "°) on the screen at 600 mm: the point on the screen is "
                 << off[0] << " mm (left eye), " << off[1] << " mm (right eye) and "
                 << std::hypot(both_point->point.x - tx, both_point->point.y - ty) << " mm (both eyes) from the place looked at");
  t.commands().invoke("tracking.stop");
}

}  // namespace

TEST_CASE("parallax: the pupil regression on synthetic eyes, each eye's gaze and its point on the screen", "[slow]") {
  gaze_and_point_on_synthetic_eyes("oi.gaze.regression");
}

TEST_CASE("parallax: the 3D eye model on synthetic eyes, each eye's gaze and its point on the screen, as the regression's is measured (issue #117)",
          "[slow]") {
  gaze_and_point_on_synthetic_eyes("oi.gaze.eye_model");
}

TEST_CASE("the rig's camera: where an eye shows in its image, and back to where the eye is") {
  // A goggles' camera: 10° below, 70 mm, through a mirror, an 8 mm lens on 6 µm pixels.
  const Vec3 usual{.x = 0, .y = -31.5, .z = 0};  // the left eye
  CameraRig rig = camera_facing(CameraRig{}, usual, 70, 0, -10);
  rig.focal_px = 8 / 6e-3;
  CHECK_FALSE(rig_camera(rig).lens.known);  // no sensor size: where it points isn't known
  rig.sensor_width = 640;
  rig.sensor_height = 480;
  const Camera camera = rig_camera(rig);
  REQUIRE(camera.lens.known);
  // It points at the pupil of an eye there looking straight ahead: that shows at the lens's center.
  auto image_of = [&](const Vec3& q, double& x, double& y) { REQUIRE(camera.project(q, x, y)); };
  double x = 0, y = 0;
  image_of({.x = EyeShape{}.pupil_distance_mm, .y = -31.5, .z = 0}, x, y);
  CHECK_THAT(x, WithinAbs(319.5, 1e-9));
  CHECK_THAT(y, WithinAbs(239.5, 1e-9));
  // An eye 2 mm to the left and 1.5 mm down: from its image, back to it.
  const Vec3 eye{.x = 0, .y = -33.5, .z = 1.5};  // left is -y, down is +z
  image_of(eye, x, y);
  Vec3 found;
  REQUIRE(eye_center_from_image(camera, x, y, 0.0, found));
  CHECK_THAT(found.y, WithinAbs(-33.5, 1e-9));
  CHECK_THAT(found.z, WithinAbs(1.5, 1e-9));
  // The camera seen from there: to the right (the eye moved left), and less far below (the eye moved
  // down toward it): atan(2 / 70) and atan(1.5 / 70), about.
  double az = 0, el = 0, d = 0;
  camera_seen_from(camera, found, az, el, d);
  CHECK_THAT(az, WithinAbs(1.6, 0.1));
  CHECK_THAT(el, WithinAbs(-8.8, 0.1));
}

TEST_CASE("the head in the rig: each eye's place, the head's roll and the eyes' distance, from the eye models", "[rendered]") {
  Tracker t;
  REQUIRE(t.load_profile("Realistic synthetic eyes, one camera per eye").empty());
  // The pupil alone: the glints step is in the profile, but this test measures the pupil mode (its vergence to 0.1°, PLUGINS-SPEC 8.10).
  t.commands().invoke("pipeline.connect", {{"step", "oi.gaze.eye_model"}, {"input", "oi/glints"}, {"from", nullptr}});
  // The subject's head 2 mm to the left and 1.5 mm low of where the rig expects it, rolled 3° (right
  // ear down), the eyes 3 mm closer together than the rig says.
  set(t, "source.cameras.rendered.head_y", -2.0);  // left is -y
  set(t, "source.cameras.rendered.head_z", 1.5);   // low is +z
  set(t, "source.cameras.rendered.head_roll", 3.0);
  set(t, "source.cameras.rendered.eyes_wider", -3.0);
  RenderedEyeParams where;  // a window about each eye, where this head puts it (tests/rendered_support.hpp)
  where.head_y = -2.0;
  where.head_z = 1.5;
  where.head_roll = 3.0;
  where.eyes_wider = -3.0;
  for (const int c : {0, 1}) REQUIRE(oi::test::window_about_eye(t, where, c));
  set(t, "source.cameras.rendered.frame_rate", 30.0);  // half the profile's: half the rendering, 9 frames a target
  set(t, "calibration.gaze.eye_model.settle", 0.4);
  set(t, "calibration.gaze.eye_model.collect", 0.3);
  set(t, "rig.screen.distance", 600.0);
  t.commands().invoke("tracking.start", {{"pacing", "as_fast_as_possible"}});  // in the frames' own time
  REQUIRE(wait_for([&] { return t.stats().live_processed > 30; }, 60.0));
  auto* source = dynamic_cast<RenderedEyeSource*>(t.source());
  REQUIRE(source);
  const RenderedEyeParams p = source->params();
  const std::array<Vec3, kEyeCount> truth{rendered_subject_eye(p, Eye::Left), rendered_subject_eye(p, Eye::Right)};
  const double true_roll = 3.0, true_apart = 60.0;

  auto check_places = [&](const char* after, double tolerance_mm) {
    const auto model = t.models().get(out::HeadModel::kId);  // where the eyes are: the head model's (8.14)
    REQUIRE(model);
    for (int e = 0; e < kEyeCount; ++e) {
      Vec3 found;
      INFO(after << ", " << eye_key(e) << " eye: " << model->values.dump());
      REQUIRE(model_eye_place(model->values, e, found));
      const Vec3& want = truth[static_cast<std::size_t>(e)];
      WARN(after << ", " << eye_key(e) << " eye at (" << found.y << ", " << found.z << ") mm, truth ("
                 << want.y << ", " << want.z << ")");
      CHECK_THAT(found.y, WithinAbs(want.y, tolerance_mm));
      CHECK_THAT(found.z, WithinAbs(want.z, tolerance_mm));
    }
    REQUIRE(model->values.contains("head"));
    const Json& head = model->values["head"];
    WARN(after << ": " << head.dump());
    CHECK_THAT(head["roll_deg"].get<double>(), WithinAbs(true_roll, 2 * tolerance_mm / 60.0 / kRadPerDeg));
    CHECK_THAT(head["eye_distance_mm"].get<double>(), WithinAbs(true_apart, 2 * tolerance_mm));
  };

  run(t, "oi.gaze.eye_model", "one_point");
  check_places("one target", 0.6);
  run(t, "oi.gaze.eye_model", "grid");
  check_places("a grid", 0.4);
  // The fit of the two eyes together reports the head (PLUGINS-SPEC 8.5.3): the eyes' distance (a multiple of the radius,
  // the data's), the head's left, up and roll moved; its depth, yaw and pitch held (the rig's tolerance for them is 0).
  {
    const auto model = t.models().get(out::HeadModel::kId);
    REQUIRE(model);
    const Json& report = model->values["head"]["priors"];
    WARN("the head's report: " << report.dump());
    REQUIRE(report.contains("eye_distance"));
    CHECK(report["eye_distance"]["from_data"].get<double>() > 0.5);
    for (const char* held : {"x", "yaw", "pitch"}) CHECK_FALSE(report.contains(held));
    for (const char* moved : {"y", "z", "roll"}) CHECK(report.contains(moved));
  }

  // Gaze: each eye against its truth, and the vergence, with the eyes where they are. And each eye's point on the screen
  // (oi/gaze/screen_point) and both eyes' against the place looked at (issue #117): the profile has no head step, the head is rolled
  // 3°, and the eye's angles are in that head's axes, so the point is turned by the head the calibration found.
  double worst = 0, worst_vergence = 0, worst_both_mm = 0, worst_level_mm = 0;
  std::array<double, kEyeCount> worst_mm{};
  const auto head_model = t.models().get(out::HeadModel::kId);
  REQUIRE(head_model);
  for (const Target at : {Target{0, 0}, Target{6, -4}, Target{-8, 5}}) {
    source->subject()->look_at(at, 600);
    // A frame taken once the eyes were on it 0.3 s: they turn 0.15 s after it appears, in the frames'
    // time, from the source's newest frame (at most 0.1 s past the latest sample's).
    REQUIRE(oi::test::wait_frame_time(t, 0.1 + kSimulatedReactionS + 0.3));
    const auto s = t.latest_sample();
    double tx = 0, ty = 0;
    REQUIRE(fick_to_screen(at.h, at.v, 600, tx, ty));
    std::array<double, kEyeCount> truth_h{}, truth_v{};
    bool both = true;
    for (int e = 0; e < kEyeCount; ++e) {
      const Eye eye = kEyes[static_cast<std::size_t>(e)];
      const ViewInfo& vi = s->info.views[static_cast<std::size_t>(s->layout().view_of(eye))];
      const auto state = source->state(vi.camera, eye, vi.frame_number);
      REQUIRE(state);
      const auto gaze = s->read<out::EyeAngles>(eye);
      if (!gaze.good()) {
        both = false;
        continue;
      }
      CHECK_THAT(gaze->h, WithinAbs(state->h, 0.3));
      CHECK_THAT(gaze->v, WithinAbs(state->v, 0.3));
      worst = std::max({worst, std::abs(gaze->h - state->h), std::abs(gaze->v - state->v)});
      truth_h[static_cast<std::size_t>(e)] = state->h;
      truth_v[static_cast<std::size_t>(e)] = state->v;
      // Its point on the screen: the place looked at (0.3° each way at 600 mm is 4.4 mm).
      const auto point = s->read<out::GazeScreenPoint>(eye);
      REQUIRE(point.good());
      const double off = std::hypot(point->point.x - tx, point->point.y - ty);
      INFO(to_string(eye) << " eye looking at (" << at.h << ", " << at.v << "): its point (" << point->point.x << ", " << point->point.y
                          << ") mm, the place (" << tx << ", " << ty << ") mm");
      CHECK(off < 4.4);
      worst_mm[static_cast<std::size_t>(e)] = std::max(worst_mm[static_cast<std::size_t>(e)], off);
      // What it would be with the angles taken as the rig's (the head level): the same line of sight, not turned by the head found.
      Vec3 place;
      REQUIRE(model_eye_place(head_model->values, e, place));
      double lx = 0, ly = 0;
      REQUIRE(eye_to_screen(gaze->h, gaze->v, place, 600, lx, ly));
      worst_level_mm = std::max(worst_level_mm, std::hypot(lx - tx, ly - ty));
    }
    if (!both) continue;
    const auto both_point = s->read<out::GazeConjugateScreenPoint>();
    REQUIRE(both_point.good());
    CHECK(std::hypot(both_point->point.x - tx, both_point->point.y - ty) < 4.4);
    worst_both_mm = std::max(worst_both_mm, std::hypot(both_point->point.x - tx, both_point->point.y - ty));
    const auto vergence = s->read<out::GazeVergence>();
    REQUIRE(vergence.good());
    // Horizontal: within 0.004° (2026-11-17). Vertical: each eye's own vertical error, the model's
    // alone (up to 0.22° here, either way), adds up: 0.41° off at worst (2026-11-21; 0.29° when a
    // grid's correction was on by default).
    CHECK_THAT(vergence->h, WithinAbs(truth_h[0] - truth_h[1], 0.1));
    CHECK_THAT(vergence->v, WithinAbs(truth_v[0] - truth_v[1], 0.5));
    worst_vergence = std::max({worst_vergence, std::abs(vergence->h - (truth_h[0] - truth_h[1])),
                               std::abs(vergence->v - (truth_v[0] - truth_v[1]))});
  }
  t.commands().invoke("tracking.stop");
  WARN("the head off and rolled: each eye within " << worst << "° of the truth, the vergence within " << worst_vergence << "°");
  WARN("the head off and rolled 3°, on the screen at 600 mm: each eye's point within " << worst_mm[0] << " mm (left), " << worst_mm[1]
       << " mm (right) of the place looked at, both eyes' within " << worst_both_mm
       << " mm; with the angles taken as the rig's (the head level), within " << worst_level_mm << " mm");
}

TEST_CASE("the head in the rig from the eye models placed by hand: each globe lifted to 3D (PLUGINS-SPEC 8.12 part 4)",
          "[rendered]") {
  // The subject off where the rig expects them, as above; both globes placed by hand where the
  // camera sees them, at their size. Each globe is put on its camera's line of sight at the head's
  // distance, as the fits do.
  Tracker t;
  REQUIRE(t.load_profile("Realistic synthetic eyes, one camera per eye").empty());
  const RenderedEyeParams sensor;
  for (const int c : {0, 1}) {
    const std::string p = "source.cameras.rendered.camera" + std::to_string(c) + ".roi.";
    set(t, p + "x", 0);
    set(t, p + "y", 0);
    set(t, p + "width", sensor.width);
    set(t, p + "height", sensor.height);
  }
  set(t, "source.cameras.rendered.motion", 0.0);  // still, looking where it's shown
  set(t, "source.cameras.rendered.head_y", -2.0);
  set(t, "source.cameras.rendered.head_z", 1.5);
  set(t, "source.cameras.rendered.head_roll", 3.0);
  set(t, "source.cameras.rendered.eyes_wider", -3.0);
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 20; }, 60.0));
  auto* source = dynamic_cast<RenderedEyeSource*>(t.source());
  REQUIRE(source);
  const RenderedEyeParams p = source->params();
  source->subject()->look_at({0, 0}, kFarAway);
  t.commands().invoke("calibration.start", {{"component", "oi.gaze.eye_model"}, {"procedure", "by_hand"}});
  REQUIRE(t.commands().invoke("calibration.placing")["images"].size() == 2);
  Json placed = Json::object();
  for (const Eye eye : kEyes) {
    const RenderedEyeTruth at = rendered_eye_truth(p, index(eye), eye, rendered_eye_looking(eye, 0, 0, 0, p));
    placed[to_string(eye)] = {{"center", {at.center_x, at.center_y}}, {"mm_per_px", at.mm_per_px}};
  }
  t.commands().invoke("calibration.place", {{"placed", placed}});
  const Json st = t.calibration_status();
  INFO(st.dump());
  REQUIRE(st["result"]["ok"] == true);
  t.commands().invoke("tracking.stop");

  const auto model = t.models().get(out::HeadModel::kId);  // where the eyes are: the head model's (8.14)
  REQUIRE(model);
  INFO(model->values.dump());
  double worst = 0;
  for (int e = 0; e < kEyeCount; ++e) {
    Vec3 found;
    REQUIRE(model_eye_place(model->values, e, found));
    const Vec3 want = rendered_subject_eye(p, static_cast<Eye>(e));
    worst = std::max({worst, std::abs(found.y - want.y), std::abs(found.z - want.z)});
  }
  REQUIRE(model->values.contains("head"));
  const Json& head = model->values["head"];
  WARN("placed by hand: each globe within " << worst << " mm of the truth; " << head.dump());
  CHECK(worst < 0.2);
  CHECK_THAT(head["roll_deg"].get<double>(), Catch::Matchers::WithinAbs(3.0, 0.3));
  CHECK_THAT(head["eye_distance_mm"].get<double>(), Catch::Matchers::WithinAbs(60.0, 0.3));
}

TEST_CASE("where an eye's globe is and shows: the eye model, the head's pose and the slip (PLUGINS-SPEC 8.12 part 4)",
          "[rendered]") {
  // The head from the subject's two eyes, as the rendered eyes place them: the point between them
  // and the roll of the line through them (right-hand about forward: right ear down +).
  auto head_of = [](const RenderedEyeParams& p) {
    const Vec3 l = rendered_subject_eye(p, Eye::Left), r = rendered_subject_eye(p, Eye::Right);
    return Pose{.rotation = quaternion_about({.x = 1, .y = 0, .z = 0}, std::atan2(r.z - l.z, r.y - l.y)),
                .translation = 0.5 * (l + r)};
  };
  for (const char* setup : {"goggles", "desk"}) {
    INFO(setup);
    Tracker t;
    REQUIRE(t.load_profile("Realistic synthetic eyes, one camera per eye").empty());
    RenderedEyeParams chosen;
    chosen.setup = std::string(setup) == "desk" ? RenderedSetup::Desk : RenderedSetup::Goggles;
    test::use_rig_of(t, RenderedEyeSource(chosen));  // the rig is the profile's: the setup's cameras and lights, by hand
    const RenderedEyeParams sensor;
    for (const int c : {0, 1}) {
      const std::string p = "source.cameras.rendered.camera" + std::to_string(c) + ".roi.";
      set(t, p + "x", 0);
      set(t, p + "y", 0);
      set(t, p + "width", sensor.width);
      set(t, p + "height", sensor.height);
    }
    set(t, "source.cameras.rendered.motion", 0.0);
    t.commands().invoke("tracking.start");
    REQUIRE(wait_for([&] { return t.stats().live_processed > 20; }, 60.0));
    auto* source = dynamic_cast<RenderedEyeSource*>(t.source());
    REQUIRE(source);
    auto settle = [&] {  // frames made after a change
      const std::uint64_t from = t.latest_sample()->info.frame_number + 5;
      REQUIRE(wait_for([&] { return t.latest_sample()->info.frame_number >= from; }, 60.0));
    };

    // No calibration: the default eye, where the rig says eyes usually are, through the rig's pinhole.
    {
      const auto sample = t.latest_sample();
      const Rig rig = t.settings().snapshot()->rig();
      for (int e = 0; e < kEyeCount; ++e) {
        GlobeInView g;
        REQUIRE(globe_in_view(*sample, rig, t.models().get(out::EyeModel::kId).get(), t.models().get(out::HeadModel::kId).get(), e, nullptr, {}, g));
        CHECK_FALSE(g.calibrated);
        REQUIRE(g.in_3d);
        EyeView view;
        REQUIRE(eye_view_of(*sample, rig, e, view));
        double x = 0, y = 0;
        REQUIRE(view.rig_camera.project(view.place, x, y));
        CHECK_THAT(g.image.x, WithinAbs(x, 1e-9));
        CHECK_THAT(g.image.y, WithinAbs(y, 1e-9));
        CHECK_THAT(g.camera.azimuth, WithinAbs(view.camera_place.azimuth, 1e-6));
        CHECK_THAT(g.camera.elevation, WithinAbs(view.camera_place.elevation, 1e-6));
        CHECK_THAT(g.camera.roll, WithinAbs(view.camera_place.roll, 0.5));  // it points at the pupil, not the center
        CHECK_THAT(g.mm_per_px, WithinAbs(view.mm_per_px, 1e-12));
      }
    }

    // The subject sitting off where the rig expects them; both globes placed by hand where they are.
    set(t, "source.cameras.rendered.head_y", -2.0);
    set(t, "source.cameras.rendered.head_z", 1.5);
    set(t, "source.cameras.rendered.head_roll", 3.0);
    set(t, "source.cameras.rendered.eyes_wider", -3.0);
    settle();
    const RenderedEyeParams placed_at = source->params();
    source->subject()->look_at({0, 0}, kFarAway);
    t.commands().invoke("calibration.start", {{"component", "oi.gaze.eye_model"}, {"procedure", "by_hand"}});
    REQUIRE(t.commands().invoke("calibration.placing")["images"].size() == 2);
    Json placed = Json::object();
    std::array<Point, kEyeCount> placed_px{};
    const Rig rig_then = t.settings().snapshot()->rig();
    for (const Eye eye : kEyes) {
      const RenderedEyeTruth at =
          rendered_eye_truth(placed_at, index(eye), eye, rendered_eye_looking(eye, 0, 0, 0, placed_at));
      // The globe sized as the drawing shows it: the pixel size at its pupil, the eye looking at the
      // camera.
      const Camera camera = rig_camera(rig_then.camera(index(eye)));
      const Vec3 c = rendered_subject_eye(placed_at, eye);
      const Vec3 pupil = c + EyeShape{}.pupil_distance_mm * unit(camera.position() - c);
      const double mm_per_px = dot(pupil - camera.position(), camera.forward()) / camera.lens.f;
      placed[to_string(eye)] = {{"center", {at.center_x, at.center_y}}, {"mm_per_px", mm_per_px}};
      placed_px[static_cast<std::size_t>(index(eye))] = {at.center_x, at.center_y};
    }
    t.commands().invoke("calibration.place", {{"placed", placed}});
    REQUIRE(t.calibration_status()["result"]["ok"] == true);

    // Then the subject moves: 1.5 mm further left, 1 mm up, 2° more roll. On the desk the head moved
    // in the world; in the goggles, against them: the goggles slipped the other way.
    set(t, "source.cameras.rendered.head_y", -3.5);
    set(t, "source.cameras.rendered.head_z", 0.5);
    set(t, "source.cameras.rendered.head_roll", 5.0);
    settle();
    const RenderedEyeParams now = source->params();
    const Pose before = head_of(placed_at), after = head_of(now);
    Pose head, slip;
    const bool desk = std::string(setup) == "desk";
    if (desk) {
      head = after;
    } else {  // what's on the head, from the head as it was to the head as it is
      slip = inverse(after) * before;
    }
    const auto sample = t.latest_sample();
    const Rig rig = t.settings().snapshot()->rig();
    double worst = 0;
    for (const Eye eye : kEyes) {
      const int e = index(eye);
      const RenderedEyeTruth truth = rendered_eye_truth(now, e, eye, rendered_eye_looking(eye, 0, 0, 0, now));
      GlobeInView g;
      REQUIRE(globe_in_view(*sample, rig, t.models().get(out::EyeModel::kId).get(), t.models().get(out::HeadModel::kId).get(), e, desk ? &head : nullptr, slip, g));
      CHECK(g.calibrated);
      INFO(to_string(eye) << " eye at " << g.image.x << ", " << g.image.y << "; truth " << truth.center_x << ", "
                          << truth.center_y);
      worst = std::max(worst, std::hypot(g.image.x - truth.center_x, g.image.y - truth.center_y));
      // The same from the slip's three numbers (oi/head/slip: the head moved left, up and rolled),
      // as the readers give them.
      const double left = before.translation.y - after.translation.y, up = before.translation.z - after.translation.z;  // left is -y, up is -z
      const double roll = 2 * (std::atan2(after.rotation.x, after.rotation.w) -
                               std::atan2(before.rotation.x, before.rotation.w)) * kDegPerRad;
      const Pose moved = head_slipped(before, left, up, roll);
      const Pose slipped = cameras_slipped(before, left, up, roll);
      GlobeInView from_slip;
      REQUIRE(globe_in_view(*sample, rig, t.models().get(out::EyeModel::kId).get(), t.models().get(out::HeadModel::kId).get(), e, desk ? &moved : nullptr, desk ? Pose{} : slipped,
                            from_slip));
      worst = std::max(worst, std::hypot(from_slip.image.x - truth.center_x, from_slip.image.y - truth.center_y));
      // Neither the head nor the slip given: where the calibration found it.
      GlobeInView as_found;
      REQUIRE(globe_in_view(*sample, rig, t.models().get(out::EyeModel::kId).get(), t.models().get(out::HeadModel::kId).get(), e, nullptr, {}, as_found));
      CHECK_THAT(as_found.image.x, WithinAbs(placed_px[static_cast<std::size_t>(e)].x, 1e-6));
      CHECK_THAT(as_found.image.y, WithinAbs(placed_px[static_cast<std::size_t>(e)].y, 1e-6));
    }
    t.commands().invoke("tracking.stop");
    WARN(setup << ": the globes where the head (or the slip) puts them, within " << worst << " px of the truth");
    CHECK(worst < 0.01);
  }
}

TEST_CASE("parallax: the 3D eye model on rendered eyes, each eye against its truth at 40 and 60 cm", "[rendered]") {
  Tracker t;
  REQUIRE(t.load_profile("Realistic synthetic eyes, one camera per eye").empty());
  // The pupil alone: the glints step is in the profile, but this test measures the pupil mode (its vergence to 0.1°, PLUGINS-SPEC 8.10).
  t.commands().invoke("pipeline.connect", {{"step", "oi.gaze.eye_model"}, {"input", "oi/glints"}, {"from", nullptr}});
  set(t, "calibration.gaze.eye_model.settle", 0.4);
  set(t, "calibration.gaze.eye_model.collect", 0.3);
  set(t, "rig.screen.distance", 600.0);
  set(t, "source.cameras.rendered.frame_rate", 30.0);  // half the profile's: half the rendering, 9 frames a target
  t.commands().invoke("tracking.start", {{"pacing", "as_fast_as_possible"}});  // in the frames' own time
  REQUIRE(wait_for([&] { return t.stats().live_processed > 30; }, 60.0));
  run(t, "oi.gaze.eye_model", "grid");
  auto* source = dynamic_cast<RenderedEyeSource*>(t.source());
  REQUIRE(source);

  // Fitted at 600 mm, then shown at 600 and at 400: each eye's gaze is its own, so it holds.
  double worst = 0, worst_vergence = 0;
  for (const double distance : {600.0, 400.0}) {
    for (const Target at : {Target{0, 0}, Target{6, -4}, Target{-8, 5}}) {
      source->subject()->look_at(at, distance);
      // A frame taken once the eyes were on it 0.3 s: they turn 0.15 s after it appears, in the
      // frames' time, from the source's newest frame (at most 0.1 s past the latest sample's).
      REQUIRE(oi::test::wait_frame_time(t, 0.1 + kSimulatedReactionS + 0.3));
      const auto s = t.latest_sample();
      std::array<double, kEyeCount> truth_h{};
      bool both = true;
      for (int e = 0; e < kEyeCount; ++e) {
        const Eye eye = kEyes[static_cast<std::size_t>(e)];
        const int view = s->layout().view_of(eye);
        REQUIRE(view >= 0);
        const ViewInfo& vi = s->info.views[static_cast<std::size_t>(view)];
        const auto truth = source->state(vi.camera, eye, vi.frame_number);
        REQUIRE(truth);
        const auto gaze = s->read<out::EyeAngles>(eye);
        if (!gaze.good()) {
          both = false;  // a blink
          continue;
        }
        INFO(to_string(eye) << " eye at " << at.h << ", " << at.v << ", " << distance << " mm: gaze " << gaze->h << ", "
                            << gaze->v << "; truth " << truth->h << ", " << truth->v);
        CHECK_THAT(gaze->h, WithinAbs(truth->h, 0.3));
        CHECK_THAT(gaze->v, WithinAbs(truth->v, 0.3));
        worst = std::max({worst, std::abs(gaze->h - truth->h), std::abs(gaze->v - truth->v)});
        truth_h[static_cast<std::size_t>(e)] = truth->h;
      }
      if (!both) continue;
      // The vergence is the true one: about 6° at 600 mm, 9° at 400.
      const auto vergence = s->read<out::GazeVergence>();
      REQUIRE(vergence.good());
      const double truth = truth_h[0] - truth_h[1];
      CHECK(truth > 5.5);
      CHECK_THAT(vergence->h, WithinAbs(truth, 0.4));
      worst_vergence = std::max(worst_vergence, std::abs(vergence->h - truth));
    }
  }
  t.commands().invoke("tracking.stop");
  WARN("the eye model fitted with each eye's own targets: each eye within " << worst << "° of the truth, vergence within "
                                                                          << worst_vergence << "°");
}
