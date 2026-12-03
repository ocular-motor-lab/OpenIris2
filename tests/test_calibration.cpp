// Calibration (PLUGINS-SPEC 8): procedures, models and calibrated data, end to end on synthetic
// eyes that look at the targets they're shown.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <random>
#include <sstream>
#include <thread>

#include "rig_support.hpp"
#include "openiris/calibration.hpp"
#include "openiris/euler.hpp"
#include "openiris/eye_model.hpp"
#include "openiris/eye_population.hpp"
#include "openiris/clock.hpp"
#include "openiris/component_catalog.hpp"
#include "openiris/rig.hpp"
#include "openiris/simulated_subject.hpp"
#include "openiris/synthetic.hpp"
#include "openiris/tracker.hpp"
#include "test_family.hpp"

using namespace oi;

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

}  // namespace

TEST_CASE("a calibration's targets by how many: 3 in a row, 5 in a cross, 9 in a grid, 13 with the quadrants' middles; "
          "4:3 puts the top and bottom ones at three quarters of the sides' distance") {
  auto has = [](const std::vector<Target>& t, double h, double v) {
    return std::any_of(t.begin(), t.end(), [&](const Target& x) { return x.h == h && x.v == v; });
  };
  for (const auto& count : calibration_target_counts()) {
    const auto t = calibration_targets(std::stoi(count), 10, 1.0);
    INFO(count);
    REQUIRE(t.size() == static_cast<std::size_t>(std::stoi(count)));
    CHECK((t[0].h == 0 && t[0].v == 0));  // the center first
    CHECK(has(t, -10, 0));
    CHECK(has(t, 10, 0));
  }
  const auto row = calibration_targets(3, 10, 1.0);
  CHECK(std::all_of(row.begin(), row.end(), [](const Target& x) { return x.v == 0; }));
  const auto cross = calibration_targets(5, 10, 1.0);
  CHECK((has(cross, 0, 10) && has(cross, 0, -10) && !has(cross, 10, 10)));
  const auto grid = calibration_targets(9, 10, 1.0);
  CHECK((grid[1].h == -10 && grid[1].v == 10));  // then from the top, left to right
  CHECK((grid[8].h == 10 && grid[8].v == -10));
  const auto thirteen = calibration_targets(13, 10, 1.0);
  CHECK((has(thirteen, -5, 5) && has(thirteen, 5, 5) && has(thirteen, -5, -5) && has(thirteen, 5, -5)));
  CHECK(calibration_targets(25, 10, 1.0).empty());
  CHECK(aspect_ratio("4:3") == 4.0 / 3.0);
  CHECK(aspect_ratio("16:9") == 16.0 / 9.0);
  const auto wide = calibration_targets(13, 12, aspect_ratio("4:3"));
  CHECK((has(wide, -12, 9) && has(wide, 12, -9) && has(wide, -6, 4.5) && has(wide, 12, 0)));
  for (const auto& a : calibration_target_aspects()) CHECK(aspect_ratio(a) >= 1.0);  // never taller than wide
}

TEST_CASE("targets are Fick angles: drawn where that line of sight meets the screen, and back (PLUGINS-SPEC 8.3)") {
  using Catch::Matchers::WithinAbs;
  constexpr double d = 600;
  double x = 0, y = 0;
  // Straight across and straight up: the plain tangents.
  REQUIRE(fick_to_screen(15, 0, d, x, y));
  CHECK_THAT(x, WithinAbs(d * std::tan(15 * kRadPerDeg), 1e-9));
  CHECK_THAT(y, WithinAbs(0, 1e-9));
  REQUIRE(fick_to_screen(0, 15, d, x, y));
  CHECK_THAT(x, WithinAbs(0, 1e-9));
  CHECK_THAT(y, WithinAbs(d * std::tan(15 * kRadPerDeg), 1e-9));
  // A corner: the vertical is the Fick elevation, so the target sits higher than straight up's,
  // by 1 / cos h (3.5 % at 15°: 5.7 mm at 600 mm).
  REQUIRE(fick_to_screen(15, 15, d, x, y));
  CHECK_THAT(x, WithinAbs(d * std::tan(15 * kRadPerDeg), 1e-9));
  CHECK_THAT(y, WithinAbs(d * std::tan(15 * kRadPerDeg) / std::cos(15 * kRadPerDeg), 1e-9));
  // That point's line of sight is 15° up from the horizontal plane: the Fick elevation, asin of
  // the direction's up component.
  const double up = y / std::sqrt(x * x + y * y + d * d);
  CHECK_THAT(std::asin(up) * kDegPerRad, WithinAbs(15, 1e-9));
  // And back, everywhere a target goes.
  for (double h : {-30.0, -12.5, 0.0, 7.0, 25.0}) {
    for (double v : {-20.0, -3.0, 0.0, 9.5, 20.0}) {
      REQUIRE(fick_to_screen(h, v, d, x, y));
      double h2 = 0, v2 = 0;
      screen_to_fick(x, y, d, h2, v2);
      CHECK_THAT(h2, WithinAbs(h, 1e-9));
      CHECK_THAT(v2, WithinAbs(v, 1e-9));
    }
  }
  CHECK_FALSE(fick_to_screen(95, 0, d, x, y));  // behind the subject
}

TEST_CASE("the model store replaces and clears the fitted models, and keeps the given ones apart") {
  ModelStore store;
  store.set({"oi/gaze/regression_model", "fitted", "test", kNaN, "", {{"a", 1}}, {}});
  REQUIRE(store.get("oi/gaze/regression_model"));
  CHECK(store.get("oi/gaze/regression_model")->values["a"] == 1);
  store.set({"oi/gaze/regression_model", "fitted", "test", kNaN, "", {{"a", 2}}, {}});
  CHECK(store.get("oi/gaze/regression_model")->values["a"] == 2);
  CHECK(store.all().size() == 1);
  store.clear("oi/gaze/regression_model");
  CHECK_FALSE(store.get("oi/gaze/regression_model"));
  store.set({"oi/gaze/regression_model", "fitted", "test", kNaN, "", {{"a", 3}}, {}});
  CHECK(store.all().size() == 1);
  store.clear_all();
  CHECK_FALSE(store.get("oi/gaze/regression_model"));
  CHECK(store.all().empty());
}

TEST_CASE("calibrations describe their procedures in the catalog") {
  Tracker t;  // registers the built-in plugins
  const auto gaze = describe_components("oi.gaze.regression");
  REQUIRE(gaze.size() == 1);
  CHECK(gaze[0]["kind"] == "calibration");
  REQUIRE(gaze[0].contains("procedures"));
  CHECK(gaze[0]["procedures"][0]["outputs"][0]["id"] == "oi/gaze/regression_model");
  bool fits_its_model = false;  // an output of the step (PLUGINS-SPEC 3.3)
  for (const auto& o : gaze[0]["outputs"]) fits_its_model = fits_its_model || o["id"] == "oi/gaze/regression_model";
  CHECK(fits_its_model);
}

TEST_CASE("a procedure needs tracking, and its calibration in use") {
  Tracker t;
  REQUIRE_THROWS_AS(t.commands().invoke("calibration.start", {{"component", "oi.gaze.eye_model"}}), CommandError);
  t.commands().invoke("calibration.set", {{"steps", Json::array()}});
  t.set_analysis(Json::array({"events.blinks.status"}));  // no gaze calibration: no saccades (PLUGINS-SPEC 7)
  t.commands().invoke("tracking.start");
  REQUIRE_THROWS_AS(t.commands().invoke("calibration.start", {{"component", "oi.gaze.eye_model"}}), CommandError);
  t.commands().invoke("tracking.stop");
}

TEST_CASE("a 9-point gaze calibration on synthetic eyes gives gaze in degrees", "[slow]") {
  Tracker t;
  test::use_rig_of_source(t);  // the rig is the profile's: this test's source draws with its own
  t.commands().invoke("calibration.set", {{"steps", Json::array({"oi.gaze.regression"})}});
  // Short phases, so the test is quick: the synthetic subject gets to a target in 0.15 s.
  t.commands().invoke("settings.set", {{"path", "calibration.gaze.regression.settle"}, {"value", 0.3}});
  t.commands().invoke("settings.set", {{"path", "calibration.gaze.regression.collect"}, {"value", 0.25}});
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 100; }, 5.0));

  // Uncalibrated: no gaze.
  {
    const auto s = t.latest_sample();
    REQUIRE(s);
    CHECK_FALSE(s->read<out::EyeAngles>(Eye::Left).good());
  }

  const Json started = t.commands().invoke("calibration.start", {{"component", "oi.gaze.regression"}, {"procedure", "grid"}});
  CHECK(started["active"] == true);
  CHECK(started["targets"] == 10);  // the 9, and the center again last
  REQUIRE(wait_for([&] { return t.calibration_status()["active"] == false; }, 20.0));
  const Json result = t.calibration_status()["result"];
  INFO(result.dump());
  REQUIRE(result["ok"] == true);

  const auto model = t.models().get("oi/gaze/regression_model");
  REQUIRE(model);
  CHECK(model->source == "fitted");
  CHECK(!model->wall_time.empty());
  for (const char* eye : {"left", "right"}) {
    INFO(eye);
    // On targets left out of the fit: small but not zero.
    CHECK(model->quality[std::string(eye) + "_left_out_deg"].get<double>() < 0.3);
  }

  // The subject now looks somewhere new: the calibrated gaze says where.
  t.source()->subject()->look_at({6.0, -4.0}, kFarAway);
  std::this_thread::sleep_for(std::chrono::milliseconds(400));
  const auto s = t.latest_sample();
  REQUIRE(s);
  for (int e = 0; e < kEyeCount; ++e) {
    INFO("eye " << e);
    const auto gaze = s->read<out::EyeAngles>(kEyes[static_cast<std::size_t>(e)]);
    REQUIRE(gaze.good());
    CHECK_THAT(gaze->h, Catch::Matchers::WithinAbs(6.0, 0.5));
    CHECK_THAT(gaze->v, Catch::Matchers::WithinAbs(-4.0, 0.5));
  }
  // The same calibration gives both eyes together and the vergence (PLUGINS-SPEC 20): the
  // synthetic eyes look at the same point, so they don't converge.
  const auto both = s->read<out::GazeConjugateAngles>();
  REQUIRE(both.good());
  CHECK_THAT(both->h, Catch::Matchers::WithinAbs(6.0, 0.5));
  CHECK_THAT(both->v, Catch::Matchers::WithinAbs(-4.0, 0.5));
  const auto vergence = s->read<out::GazeVergence>();
  REQUIRE(vergence.good());
  CHECK_THAT(vergence->h, Catch::Matchers::WithinAbs(0.0, 0.5));
  CHECK_THAT(vergence->v, Catch::Matchers::WithinAbs(0.0, 0.5));
  CHECK(std::isnan(vergence->t));  // no torsion measured
  CHECK(std::isnan(vergence->listing_torsion));
  CHECK(std::isnan(both->t));  // a regression has no torsion
  CHECK(std::isnan(both->listing_torsion));
  for (int e = 0; e < kEyeCount; ++e) {
    const auto gaze = s->read<out::EyeAngles>(kEyes[static_cast<std::size_t>(e)]);
    CHECK(std::isnan(gaze->t));
    CHECK(std::isnan(gaze->listing_torsion));
  }
  CHECK(s->read<out::GazeConjugateScreenPoint>().good());

  // Forgetting the model stops the calibrated data.
  t.commands().invoke("models.reset", {{"id", "oi/gaze/regression_model"}});
  CHECK_FALSE(t.models().get("oi/gaze/regression_model"));
  t.commands().invoke("tracking.stop");
}

TEST_CASE("both eyes together and the vergence, from a calibration's per-eye gaze") {
  // PLUGINS-SPEC 20: what every per-eye calibration gives, through BothEyesGaze.
  using Catch::Matchers::WithinAbs;
  Settings settings;
  Declarations d(settings, "calibration.test.", "test", 0);
  BothEyesGaze both;
  both.declare(d, true);
  const auto layout = SampleLayout::build({d.take()}, {Eye::Left, Eye::Right});
  using G = BothEyesGaze::EyeGaze;
  {
    // Converging 4 deg, the left eye 1 deg higher, the tops of the eyes turned 2 deg toward each
    // other (the left eye clockwise, the right counterclockwise, as the subject sees them).
    auto s = SampleBlock::make(layout);
    both.write(*s, {G{.status = Status::Good, .h = 3, .v = 1.5, .torsion = 1, .x = 30, .y = 10, .calibrated = true},
                    G{.status = Status::Good, .h = -1, .v = 0.5, .torsion = -1, .x = -10, .y = 6, .calibrated = true}});
    // Exactly: the half-way rotation of the two eyes' orientations (their Fick angles' quaternions), and the
    // relative rotation left against right in head axes (issue #94), as Fick angles; close to the means and the
    // differences of the angles, which they're not.
    const Quaternion ql = fick_quaternion(3, 1.5, 1), qr = fick_quaternion(-1, 0.5, -1);
    const Quaternion sum{.w = ql.w + qr.w, .x = ql.x + qr.x, .y = ql.y + qr.y, .z = ql.z + qr.z};
    const double n = std::sqrt(sum.w * sum.w + sum.x * sum.x + sum.y * sum.y + sum.z * sum.z);
    const Quaternion half_q{.w = sum.w / n, .x = sum.x / n, .y = sum.y / n, .z = sum.z / n};
    const Euler half = euler_zyx_from_quaternion(half_q);
    const Euler relative = euler_zyx_from_quaternion(quaternion_product(ql, quaternion_inverse(qr)));
    const auto c = s->read<out::GazeConjugateAngles>();
    REQUIRE(c.good());
    CHECK_THAT(c->h, WithinAbs(half.z, 1e-9));
    CHECK_THAT(c->v, WithinAbs(half.y, 1e-9));
    CHECK_THAT(c->t, WithinAbs(half.x, 1e-9));
    // The same, computed apart (the quaternions' sum, normalized, as Fick angles; a script outside the build): close
    // to the means of the angles (1, 1, 0), and not the same.
    CHECK_THAT(c->h, WithinAbs(0.995482192, 1e-6));
    CHECK_THAT(c->v, WithinAbs(1.017452456, 1e-6));
    CHECK_THAT(c->t, WithinAbs(-0.008805770, 1e-6));
    // The Listing torsion of the half-way rotation itself, and the vergence's the left eye's minus the right's.
    CHECK_THAT(c->listing_torsion, WithinAbs(listing_torsion(half_q), 1e-9));
    const auto v = s->read<out::GazeVergence>();
    REQUIRE(v.good());
    CHECK_THAT(v->h, WithinAbs(relative.z, 1e-9));
    CHECK_THAT(v->v, WithinAbs(relative.y, 1e-9));
    CHECK_THAT(v->t, WithinAbs(relative.x, 1e-9));
    CHECK_THAT(v->h, WithinAbs(3.982080666, 1e-6));  // left against right: converging is positive (4 by the angles)
    CHECK_THAT(v->v, WithinAbs(0.965261259, 1e-6));  // the left eye higher is positive (1)
    CHECK_THAT(v->t, WithinAbs(2.016763612, 1e-6));  // incyclovergence is positive (2)
    CHECK_THAT(v->listing_torsion, WithinAbs(listing_torsion(ql) - listing_torsion(qr), 1e-9));
    const auto p = s->read<out::GazeConjugateScreenPoint>();
    REQUIRE(p.good());
    CHECK(p->point.x == 10.0);
    CHECK(p->point.y == 8.0);
  }
  {
    // The left eye lost (a blink), both calibrated: no both together (the right eye alone would
    // jump by half the vergence), with the lost eye's reason; no vergence.
    auto s = SampleBlock::make(layout);
    both.write(*s, {G{.status = Status::NoPupil, .calibrated = true},
                    G{.status = Status::Good, .h = -1, .v = 0.5, .x = -10, .y = 6, .calibrated = true}});
    CHECK(s->read<out::GazeConjugateAngles>().status() == Status::NoPupil);
    CHECK(s->read<out::GazeConjugateScreenPoint>().status() == Status::NoPupil);
    CHECK(s->read<out::GazeVergence>().status() == Status::NoPupil);
  }
  {
    // Only the right eye calibrated (a monocular rig, or the left eye's fit failed): both together
    // is the right eye's, on every frame.
    auto s = SampleBlock::make(layout);
    both.write(*s, {G{}, G{.status = Status::Good, .h = -1, .v = 0.5, .x = -10, .y = 6, .calibrated = true}});
    REQUIRE(s->read<out::GazeConjugateAngles>().good());
    CHECK_THAT(s->read<out::GazeConjugateAngles>()->h, WithinAbs(-1.0, 1e-9));
    CHECK_THAT(s->read<out::GazeConjugateAngles>()->v, WithinAbs(0.5, 1e-9));
    CHECK(s->read<out::GazeConjugateScreenPoint>()->point.x == -10.0);
    CHECK(s->read<out::GazeVergence>().status() == Status::NotMeasured);
  }
  {
    // Torsion in one eye only: h and v vergence, no torsional.
    auto s = SampleBlock::make(layout);
    both.write(*s, {G{.status = Status::Good, .h = 1, .v = 0, .torsion = 3, .calibrated = true},
                    G{.status = Status::Good, .h = 0, .v = 0, .calibrated = true}});
    REQUIRE(s->read<out::GazeVergence>().good());
    CHECK(std::isnan(s->read<out::GazeVergence>()->t));
    CHECK(std::isnan(s->read<out::GazeVergence>()->listing_torsion));
    REQUIRE(s->read<out::GazeConjugateAngles>().good());
    CHECK(std::isnan(s->read<out::GazeConjugateAngles>()->t));  // not measured in both eyes
    CHECK(std::isnan(s->read<out::GazeConjugateAngles>()->listing_torsion));
    CHECK_FALSE(s->read<out::GazeConjugateScreenPoint>().good());  // no screen points given
  }
  {
    // Neither eye: nothing.
    auto s = SampleBlock::make(layout);
    both.write(*s, {G{.status = Status::NotMeasured}, G{.status = Status::NoPupil}});
    CHECK_FALSE(s->read<out::GazeConjugateAngles>().good());
    CHECK_FALSE(s->read<out::GazeVergence>().good());
  }
}

namespace {

/// An eye looking along Fick angles (h, v) with `listing` degrees of torsion beyond Listing's law, as a calibration gives it to
/// BothEyesGaze: its Fick angles, the torsion measured.
BothEyesGaze::EyeGaze eye_with_listing_torsion(double h, double v, double listing) {
  const OrientationAngles a = orientation_angles(eye_orientation(fick_direction(h, v), listing));
  return {.status = Status::Good, .h = a.h, .v = a.v, .torsion = a.t, .calibrated = true};
}

}  // namespace

TEST_CASE("a line of sight on the screen: from the eye's place, turned by the head, for every calibration that gives a point (GazeOnScreen)") {
  // PLUGINS-SPEC 8.3, 8.12: what the regression and the 3D eye model both call for oi/gaze/screen_point. Against the ray and the
  // screen's plane worked out here, apart from the code (which goes through Fick angles): from `place` (mm, the rig's frame: x
  // forward, y right, z down) along `direction`, where x is the screen's distance; x right, y up.
  using Catch::Matchers::WithinAbs;
  auto on_plane = [](const Vec3& place, const Vec3& direction, double distance) {
    const double t = (distance - place.x) / direction.x;
    return Point{place.y + t * direction.y, -(place.z + t * direction.z)};
  };
  const double distance = kDefaultDisplayDistanceMm;  // no screen typed: the rig's default
  const std::vector<std::pair<double, double>> looks = {{4, -3}, {-9, 7}, {0, 0}, {20, 12}};
  // A head model: each eye's place as a calibration found it, and the head those gave, rolled 3° (right ear down).
  const auto head_model = [] {
    auto m = std::make_shared<Model>();
    m->id = "oi/head/model";
    m->values = {{"left", {{"place_mm", {1.5, -30.25, 2.0}}}}, {"right", {{"place_mm", {-0.5, 33.0, -1.0}}}},
                 {"head", {{"forward_mm", 0.0}, {"left_mm", 2.0}, {"up_mm", -1.5}, {"roll_deg", 3.0}}}};
    return std::shared_ptr<const Model>(m);
  }();
  const std::array<Vec3, 2> found_places{Vec3{.x = 1.5, .y = -30.25, .z = 2.0}, Vec3{.x = -0.5, .y = 33.0, .z = -1.0}};
  const Pose found = calibrated_head(head_model->values);
  using NoHeadStep = GazeOnScreen::NoHeadStep;

  for (const bool head_step : {false, true}) {
    for (const bool desk : {false, true}) {  // the eyes' cameras on the world (a desk), or on the head (goggles)
      INFO((head_step ? "a head step" : "no head step") << ", the cameras on the " << (desk ? "world" : "head"));
      Settings settings;
      declare_rig_cameras(settings);
      for (int c = 0; c < kEyeCount; ++c) {
        CameraRig rig = default_camera_rig(c, 0.07);
        rig.head_fixed = !desk;
        set_camera_rig(settings, c, rig, ChangeOrigin::Code);
      }
      Declarations before(settings, "pipeline.test.", "oi.test.head", 0);
      (void)before.provide<out::PupilCenter>();  // an eye step: the eyes have views
      Out<out::HeadPosition> position;
      Out<out::HeadOrientation> orientation;
      if (head_step) {
        position = before.provide<out::HeadPosition>();
        orientation = before.provide<out::HeadOrientation>();
      }
      const auto slip = before.provide<out::HeadSlip>();
      Declarations d(settings, "calibration.test.", "oi.test.gaze", 1);
      const GazeOnScreen::Inputs in{d.can_use<out::HeadPosition>(), d.can_use<out::HeadOrientation>(), d.can_use<out::HeadSlip>()};
      const auto layout = SampleLayout::build({before.take(), d.take()}, {Eye::Left, Eye::Right});
      const auto snap = settings.snapshot();
      auto sample = [&] {
        auto s = SampleBlock::make(layout);
        for (int view = 0; view < 2; ++view) s->info.views[static_cast<std::size_t>(view)].camera = view;
        return s;
      };
      // Each eye's point, and the point from between the eyes, against the ray from `places` along the angles turned by `head`.
      auto check = [&](const GazeOnScreen& g, const std::array<Vec3, 2>& places, const Quaternion& head) {
        for (const auto& [h, v] : looks) {
          INFO("looking at " << h << ", " << v);
          const Vec3 direction = rotate(head, fick_direction(h, v));
          for (int e = 0; e < kEyeCount; ++e) {
            double x = 0, y = 0;
            REQUIRE(g.point(e, h, v, x, y));
            const Point want = on_plane(places[static_cast<std::size_t>(e)], direction, distance);
            CHECK_THAT(x, WithinAbs(want.x, 1e-9));
            CHECK_THAT(y, WithinAbs(want.y, 1e-9));
          }
          double x = 0, y = 0;
          REQUIRE(g.point_between(h, v, x, y));
          const Point want = on_plane(0.5 * (places[0] + places[1]), direction, distance);
          CHECK_THAT(x, WithinAbs(want.x, 1e-9));
          CHECK_THAT(y, WithinAbs(want.y, 1e-9));
        }
      };
      GazeOnScreen g;
      if (!head_step) {
        // No head model: a typical head's eyes of the subject's kind of eye (the human's: half of its 63 mm to each side), the
        // head level.
        auto s = sample();
        const EyePlaces typical = usual_eye_places(population_of(*snap).eye_distance_mm());
        CHECK_THAT(typical[0].y, WithinAbs(-31.5, 0.01));
        g.place(*s, nullptr, *snap, in, NoHeadStep::Level);
        check(g, typical, kNoTurn);
        double x = 0, y = 0;
        REQUIRE(g.point(0, 0.0, 0.0, x, y));  // straight ahead from the left eye: that far left of the screen's center
        CHECK_THAT(x, WithinAbs(typical[0].y, 1e-12));
        CHECK_THAT(y, WithinAbs(0.0, 1e-12));
        // The head model's places. Nothing says how the head is turned: level for a calibration whose angles are the rig's, as
        // found (its roll) for one whose angles are in that head's axes.
        g.place(*s, head_model, *snap, in, NoHeadStep::Level);
        check(g, found_places, kNoTurn);
        g.place(*s, head_model, *snap, in, NoHeadStep::AsFound);
        check(g, found_places, found.rotation);
        // The slip, with no roll: cameras on the world, the head moved and the eyes with it against the screen, so each point moves
        // as far (1.25 mm left, 0.75 mm down); cameras on the head, they slipped and the eyes are where they were.
        s->set(slip, 0, {.left = 1.25, .up = -0.75, .roll = 0.0, .moved = 1.5}, Status::Good);
        g.place(*s, head_model, *snap, in, NoHeadStep::Level);
        std::array<Vec3, 2> moved = found_places;
        if (desk) {
          for (Vec3& p : moved) p = p + Vec3{.x = 0, .y = -1.25, .z = 0.75};  // left is -y, up is -z
        }
        check(g, moved, kNoTurn);
        // A line that points away from the screen doesn't meet it; angles that aren't numbers have no point.
        double nx = 0, ny = 0;
        CHECK_FALSE(g.point(0, 95.0, 0.0, nx, ny));
        CHECK(std::isnan(nx));
        CHECK(std::isnan(ny));
        CHECK_FALSE(g.point(1, kNaN, 0.0, nx, ny));
        CHECK_FALSE(g.point_between(0.0, -91.0, nx, ny));
        continue;
      }
      // A head step gives the head: turned and moved from where the calibration found it. The line of sight is the angles
      // turned by it, whatever the calibration's angles are without one; the eyes whose cameras are on the world moved with it
      // (the head now ∘ the head found⁻¹), those whose cameras are on the head are where they were found.
      const Pose now{.rotation = fick_quaternion(5, -2, 1.5), .translation = {.x = 4, .y = -6, .z = 2.5}};
      auto s = sample();
      s->set(position, 0, {.position = now.translation}, Status::Good);
      s->set(orientation, 0, {.quaternion = now.rotation}, Status::Good);
      std::array<Vec3, 2> places = found_places;
      if (desk) {
        for (Vec3& p : places) p = now(inverse(found)(p));
      }
      for (const NoHeadStep rule : {NoHeadStep::Level, NoHeadStep::AsFound}) {
        g.place(*s, head_model, *snap, in, rule);
        check(g, places, now.rotation);
      }
      // The head step's head not measured this frame: the line can't be put in the world, no point.
      auto lost = sample();
      lost->write(position, 0, Status::NotMeasured);
      lost->write(orientation, 0, Status::NotMeasured);
      g.place(*lost, head_model, *snap, in, NoHeadStep::AsFound);
      double x = 0, y = 0;
      CHECK_FALSE(g.point(0, 4.0, -3.0, x, y));
      CHECK(std::isnan(x));
      CHECK_FALSE(g.point_between(4.0, -3.0, x, y));
      // The head turned away from the screen: the line doesn't reach its plane.
      auto away = sample();
      away->set(position, 0, {.position = Vec3{.x = 0, .y = 0, .z = 0}}, Status::Good);
      away->set(orientation, 0, {.quaternion = fick_quaternion(120, 0, 0)}, Status::Good);
      g.place(*away, head_model, *snap, in, NoHeadStep::AsFound);
      CHECK_FALSE(g.point(1, 4.0, -3.0, x, y));
    }
  }
}

TEST_CASE("the Listing torsion of the eyes together and of the vergence, from known rotations (issue #102)") {
  // The conjugate's is that of the half-way rotation itself; the vergence's the left eye's minus the right's. Checked
  // against rotations whose Listing torsion is known by construction (eye_orientation: Listing's law, then so many degrees
  // about the line of sight), and values computed apart (a script outside the build).
  using Catch::Matchers::WithinAbs;
  Settings settings;
  Declarations d(settings, "calibration.test.", "test", 0);
  BothEyesGaze both;
  both.declare(d, false);
  const auto layout = SampleLayout::build({d.take()}, {Eye::Left, Eye::Right});
  auto write = [&](const BothEyesGaze::EyeGaze& left, const BothEyesGaze::EyeGaze& right) {
    auto s = SampleBlock::make(layout);
    both.write(*s, {left, right});
    REQUIRE(s->read<out::GazeConjugateAngles>().good());
    REQUIRE(s->read<out::GazeVergence>().good());
    return s;
  };
  {
    // The same orientation in both eyes: that eye's angles and Listing torsion, no vergence at all.
    const auto s = write(eye_with_listing_torsion(5, 0, 3), eye_with_listing_torsion(5, 0, 3));
    const auto c = s->read<out::GazeConjugateAngles>();
    CHECK_THAT(c->h, WithinAbs(5.0, 1e-9));
    CHECK_THAT(c->v, WithinAbs(0.0, 1e-9));
    CHECK_THAT(c->t, WithinAbs(3.0, 1e-9));
    CHECK_THAT(c->listing_torsion, WithinAbs(3.0, 1e-9));
    const auto v = s->read<out::GazeVergence>();
    CHECK_THAT(v->h, WithinAbs(0.0, 1e-9));
    CHECK_THAT(v->t, WithinAbs(0.0, 1e-9));
    CHECK_THAT(v->listing_torsion, WithinAbs(0.0, 1e-9));
  }
  {
    // The same line of sight, the eyes turned 2° each way about it (the left clockwise as the subject sees): their half-way
    // rotation is Listing's law's, no deviation; the vergence's is the two together, 4° of incyclovergence.
    const auto s = write(eye_with_listing_torsion(0, 10, 2), eye_with_listing_torsion(0, 10, -2));
    const auto c = s->read<out::GazeConjugateAngles>();
    CHECK_THAT(c->h, WithinAbs(0.0, 1e-9));
    CHECK_THAT(c->v, WithinAbs(10.0, 1e-9));
    CHECK_THAT(c->listing_torsion, WithinAbs(0.0, 1e-9));
    CHECK_THAT(s->read<out::GazeVergence>()->listing_torsion, WithinAbs(4.0, 1e-9));
  }
  {
    // Both eyes converged 10° each, 20° up, turned as Listing's law says (no torsion beyond it). Each eye's Fick torsion is
    // not zero there (Listing's law's false torsion, opposite in the two eyes), so the Fick torsional vergence is 3.28°; the
    // Listing torsion, which does not have that, says there is none; and the half-way rotation has none either.
    const auto s = write(eye_with_listing_torsion(10, 20, 0), eye_with_listing_torsion(-10, 20, 0));
    const auto c = s->read<out::GazeConjugateAngles>();
    CHECK_THAT(c->h, WithinAbs(0.0, 1e-9));
    CHECK_THAT(c->v, WithinAbs(20.145265, 1e-5));
    CHECK_THAT(c->t, WithinAbs(0.0, 1e-9));
    CHECK_THAT(c->listing_torsion, WithinAbs(0.0, 1e-9));
    const auto v = s->read<out::GazeVergence>();
    CHECK_THAT(v->h, WithinAbs(18.775032, 1e-5));
    CHECK_THAT(v->t, WithinAbs(3.277512, 1e-5));
    CHECK_THAT(v->listing_torsion, WithinAbs(0.0, 1e-9));
  }
  {
    // The eyes' own turns about their lines of sight that Listing's law does not explain, +4° and -4°, 25° up and 4° each way:
    // the half-way rotation has none, the vergence's is the difference, 8°.
    const auto s = write(eye_with_listing_torsion(4, 25, 4), eye_with_listing_torsion(-4, 25, -4));
    CHECK_THAT(s->read<out::GazeConjugateAngles>()->listing_torsion, WithinAbs(0.0, 1e-9));
    CHECK_THAT(s->read<out::GazeVergence>()->listing_torsion, WithinAbs(8.0, 1e-9));
    // Both turned +2° the same way: the half-way rotation's is 2°, the vergence's none.
    const auto t = write(eye_with_listing_torsion(4, 25, 2), eye_with_listing_torsion(-4, 25, 2));
    CHECK_THAT(t->read<out::GazeConjugateAngles>()->listing_torsion, WithinAbs(2.0, 1e-9));
    CHECK_THAT(t->read<out::GazeVergence>()->listing_torsion, WithinAbs(0.0, 1e-9));
  }
  {
    // Different lines of sight and different torsions: the vergence's is exactly 3 − (−2.5); the half-way rotation's is
    // near the mean of the two (0.25) but not the mean, the second-order difference of rotations.
    const auto s = write(eye_with_listing_torsion(12, 8, 3), eye_with_listing_torsion(-4, 8.5, -2.5));
    const auto c = s->read<out::GazeConjugateAngles>();
    CHECK_THAT(c->h, WithinAbs(4.009893, 1e-5));
    CHECK_THAT(c->v, WithinAbs(8.479735, 1e-5));
    CHECK_THAT(c->t, WithinAbs(0.541143, 1e-5));
    CHECK_THAT(c->listing_torsion, WithinAbs(0.243749, 1e-5));
    const auto v = s->read<out::GazeVergence>();
    CHECK_THAT(v->h, WithinAbs(14.99487, 1e-5));
    CHECK_THAT(v->listing_torsion, WithinAbs(5.5, 1e-9));
  }
  {
    // One eye calibrated (a monocular rig): both together is that eye's, Listing torsion included.
    auto s = SampleBlock::make(layout);
    both.write(*s, {BothEyesGaze::EyeGaze{}, eye_with_listing_torsion(-6, 3, 2.5)});
    const auto c = s->read<out::GazeConjugateAngles>();
    REQUIRE(c.good());
    CHECK_THAT(c->h, WithinAbs(-6.0, 1e-9));
    CHECK_THAT(c->listing_torsion, WithinAbs(2.5, 1e-9));
    CHECK_FALSE(s->read<out::GazeVergence>().good());
  }
}

TEST_CASE("the eye model is the default calibration") {
  Tracker t;
  CHECK(t.calibration_config().size() == 1);
  CHECK(t.calibration_config()[0]["step"] == "oi.gaze.eye_model");
}

TEST_CASE("a procedure can be stopped, and nothing is fitted") {
  Tracker t;
  test::use_rig_of_source(t);  // the rig is the profile's: this test's source draws with its own
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 50; }, 5.0));
  t.commands().invoke("calibration.start", {{"component", "oi.gaze.eye_model"}, {"procedure", "grid"}});
  REQUIRE(wait_for([&] { return t.calibration_status().value("phase", "") != "waiting"; }, 5.0));
  const Json stopped = t.commands().invoke("calibration.stop");
  CHECK(stopped["active"] == false);
  CHECK(stopped["result"]["message"] == "stopped");
  CHECK_FALSE(t.models().get("oi/eye/model"));
  t.commands().invoke("tracking.stop");
}

namespace {

Quaternion head_q(double yaw, double pitch, double roll) { return quaternion_from_euler_zyx({.z = yaw, .y = pitch, .x = roll}); }

/// The head's steps (PLUGINS-SPEC 8.12 part 4) declared after a test step that provides what they
/// read: oi.head.sensor, oi.head.fixed, and oi.head.reference_fit's fit.
struct HeadBench {
  Settings settings;
  FrameSetStagePtr sensor, fixed;
  CalibrationPtr reference;
  Out<out::HeadTrackerPose> tracker;
  Out<out::HeadCameraPose> camera;
  SampleLayoutPtr layout;
  ModelStore models;
  FrameSet set;

  explicit HeadBench(bool cameras_on_head) {
    register_builtin_stages();
    register_builtin_calibrations();
    sensor = FrameSetStageRegistry::instance().create("oi.head.sensor");
    fixed = FrameSetStageRegistry::instance().create("oi.head.fixed");
    reference = CalibrationRegistry::instance().create("oi.head.reference_fit");
    REQUIRE(sensor);
    REQUIRE(fixed);
    REQUIRE(reference);
    declare_rig_cameras(settings);  // the rig's count (2, the default) and every camera's settings
    for (const int c : {0, 1}) {
      CameraRig rig;
      rig.head_fixed = cameras_on_head;
      set_camera_rig(settings, c, rig, ChangeOrigin::Code);
    }
    Declarations given(settings, "test.", "oi.test.given", 0);
    tracker = given.provide<out::HeadTrackerPose>();
    camera = given.provide<out::HeadCameraPose>();
    Declarations s(settings, "pipeline.head.sensor.", "oi.head.sensor", 1);
    sensor->declare(s);
    Declarations r(settings, "calibration.head.reference_fit.", "oi.head.reference_fit", 2);
    reference->declare(r);
    layout = SampleLayout::build({given.take(), s.take(), r.take()}, {Eye::Left, Eye::Right});
  }
  [[nodiscard]] std::unique_ptr<SampleBlock> blank() const {
    auto b = SampleBlock::make(layout);
    b->info.views[0].camera = 0;
    b->info.views[1].camera = 1;
    return b;
  }
  [[nodiscard]] std::unique_ptr<SampleBlock> with_tracker(double yaw, double pitch, double roll, Vec3 at) const {
    auto b = blank();
    auto& o = b->write(tracker, 0, Status::Good);
    o.quaternion = head_q(yaw, pitch, roll);
    o.euler = {.z = yaw, .y = pitch, .x = roll};
    o.position = at;
    return b;
  }
  void run(FrameSetStage& stage, SampleBlock& b) {
    const auto snap = settings.snapshot();
    FrameSetContext c{.set = set, .settings = *snap, .sample = b, .models = Models(&models)};
    stage.process(c);
  }
};

}  // namespace

TEST_CASE("the head from a tracker: its reference set by a gaze calibration's one target, gravity's up kept") {
  HeadBench bench(true);
  auto& reference = *bench.reference;
  CHECK(reference.joins("oi.gaze.eye_model", "one_point"));
  CHECK(reference.joins("oi.gaze.regression", "one_point"));
  CHECK_FALSE(reference.joins("oi.gaze.eye_model", "grid"));
  CHECK(reference.procedures(*bench.settings.snapshot()).empty());  // no procedure of its own
  std::vector<TaggedSample> samples(20);
  // No tracker: nothing to set, and the run stays the gaze calibration's alone.
  for (auto& t : samples) t.sample = bench.blank();
  CHECK_FALSE(reference.fit("one_point", samples, Models(&bench.models), *bench.settings.snapshot()).ok);
  // At rest: turned 40° right, 5° chin down, right ear 2° down, somewhere in the tracker's space.
  for (auto& t : samples) t.sample = bench.with_tracker(40, -5, 2, {.x = 100, .y = 50, .z = 20});
  auto r = reference.fit("one_point", samples, Models(&bench.models), *bench.settings.snapshot());
  REQUIRE(r.ok);
  REQUIRE(r.models.size() == 1);
  CHECK(r.models[0].id == "oi/head/reference");
  CHECK_THAT(r.models[0].values["yaw_deg"].get<double>(), Catch::Matchers::WithinAbs(40, 1e-9));  // right-hand about down: + to the right
  for (auto& m : r.models) bench.models.set(m);
  // Then turned 50° right, 10 mm along the tracker's x: in the world, 10° right of the heading at
  // rest; pitch and roll still from gravity; the move turned into the head's axes at rest.
  auto s = bench.with_tracker(50, -5, 2, {.x = 110, .y = 50, .z = 20});
  bench.run(*bench.sensor, *s);
  const auto o = s->read<out::HeadOrientation>();
  const auto a = s->read<out::HeadAngles>();
  const auto p = s->read<out::HeadPosition>();
  REQUIRE(o.good());
  REQUIRE(a.good());
  REQUIRE(p.good());
  CHECK_THAT(a->h, Catch::Matchers::WithinAbs(10, 1e-9));  // yaw
  CHECK_THAT(a->v, Catch::Matchers::WithinAbs(-5, 1e-9));  // pitch
  CHECK_THAT(a->t, Catch::Matchers::WithinAbs(2, 1e-9));   // roll
  // The angles are the plain conversion of the quaternion, through the one Euler module.
  const Euler of_quaternion = euler_zyx_from_quaternion(o->quaternion);
  CHECK(a->h == of_quaternion.z);
  CHECK(a->v == of_quaternion.y);
  CHECK(a->t == of_quaternion.x);
  CHECK_THAT(p->position.x, Catch::Matchers::WithinAbs(10 * std::cos(40 * kRadPerDeg), 1e-9));
  CHECK_THAT(p->position.y, Catch::Matchers::WithinAbs(-10 * std::sin(40 * kRadPerDeg), 1e-9));  // y is the right: the move turned left
  CHECK_THAT(p->position.z, Catch::Matchers::WithinAbs(0, 1e-9));
  // No tracker and no face: the head isn't measured.
  s = bench.blank();
  bench.run(*bench.sensor, *s);
  CHECK_FALSE(s->read<out::HeadOrientation>().good());
  CHECK_FALSE(s->read<out::HeadAngles>().good());
}

TEST_CASE("the head from a webcam's view of the face, through where the rig says the camera is") {
  HeadBench bench(false);
  // In front of the subject, 600 mm away, 15° below, facing the face.
  CameraRig webcam = camera_facing(CameraRig{}, Vec3{.x = 0, .y = 0, .z = 0}, 600, 0, -15);
  webcam.head_fixed = false;
  webcam.mirror = false;
  set_camera_rig(bench.settings, 0, webcam, ChangeOrigin::Code);
  auto s = bench.blank();
  auto& c = s->write(bench.camera, 0, Status::Good);
  c.euler = {.z = 0, .y = 0, .x = 0};  // facing the camera
  c.quaternion = head_q(0, 0, 0);
  c.position = head_position_from_camera(0, 0, 600);  // on its axis, 600 mm away
  c.camera = 0;
  bench.run(*bench.sensor, *s);
  const auto a = s->read<out::HeadAngles>();
  const auto p = s->read<out::HeadPosition>();
  REQUIRE(s->read<out::HeadOrientation>().good());
  REQUIRE(a.good());
  REQUIRE(p.good());
  const double yaw = a->h, pitch = a->v, roll = a->t;
  INFO("yaw " << yaw << " pitch " << pitch << " roll " << roll << "; at " << p->position.x << ", " << p->position.y
              << ", " << p->position.z);
  // Facing a camera 15° below: chin 15° down (the camera aims 10.4 mm in front of the head: 0.3°).
  CHECK_THAT(yaw, Catch::Matchers::WithinAbs(0, 1e-9));
  CHECK_THAT(pitch, Catch::Matchers::WithinAbs(-15, 0.5));
  CHECK_THAT(roll, Catch::Matchers::WithinAbs(0, 1e-9));
  CHECK(std::hypot(p->position.x, p->position.y, p->position.z) < 12.0);
}

TEST_CASE("the head fixed: where the rig puts it, as the eye model's calibration found it (a chin rest)") {
  HeadBench bench(false);
  Settings own;
  Declarations f(own, "pipeline.head.fixed.", "oi.head.fixed", 0);
  bench.fixed->declare(f);
  const auto layout = SampleLayout::build({f.take()}, {Eye::Left, Eye::Right});
  auto s = SampleBlock::make(layout);
  const auto snap = own.snapshot();
  FrameSetContext c{.set = bench.set, .settings = *snap, .sample = *s, .models = Models(&bench.models)};
  bench.fixed->process(c);
  // No calibration yet: where the rig expects the head, level.
  auto o = s->read<out::HeadAngles>();
  auto p = s->read<out::HeadPosition>();
  REQUIRE(s->read<out::HeadOrientation>().good());
  REQUIRE(o.good());
  REQUIRE(p.good());
  CHECK_THAT(p->position.y, Catch::Matchers::WithinAbs(0, 1e-12));
  CHECK_THAT(o->t, Catch::Matchers::WithinAbs(0, 1e-12));
  // Where the calibration found it: 2 mm left, 1 mm down, rolled 3° (right ear down).
  Model head;
  head.id = out::HeadModel::kId;
  head.values = {{"head", {{"left_mm", 2.0}, {"up_mm", -1.0}, {"roll_deg", 3.0}, {"eye_distance_mm", 62.0}}}};
  bench.models.set(head);
  s = SampleBlock::make(layout);
  FrameSetContext again{.set = bench.set, .settings = *snap, .sample = *s, .models = Models(&bench.models)};
  bench.fixed->process(again);
  o = s->read<out::HeadAngles>();
  p = s->read<out::HeadPosition>();
  REQUIRE(o.good());
  CHECK_THAT(p->position.y, Catch::Matchers::WithinAbs(-2, 1e-12));  // 2 mm left: -y
  CHECK_THAT(p->position.z, Catch::Matchers::WithinAbs(1, 1e-12));   // 1 mm down: +z
  CHECK_THAT(o->t, Catch::Matchers::WithinAbs(3, 1e-9));
}

TEST_CASE("oi.gaze.regression before a grid: one target places an average eye's map (PLUGINS-SPEC 8.8)", "[slow]") {
  Tracker t;
  test::use_rig_of_source(t);  // the rig is the profile's: this test's source draws with its own
  t.commands().invoke("calibration.set", {{"steps", Json::array({"oi.gaze.regression"})}});
  // The synthetic eyes' rig: 150 px per unit sine of an average eye (10.4 mm): 0.0693 mm per pixel.
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 100; }, 5.0));
  // No grid yet: one target is enough.
  const Json list = t.calibration_list();
  for (const auto& p : list["calibrations"]) {
    for (const auto& proc : p["procedures"]) CHECK(proc["ready"] == true);
  }
  t.commands().invoke("calibration.start", {{"component", "oi.gaze.regression"}, {"procedure", "one_point"}});
  REQUIRE(wait_for([&] { return t.calibration_status()["active"] == false; }, 10.0));
  INFO(t.calibration_status().dump());
  REQUIRE(t.calibration_status()["result"]["ok"] == true);
  const auto model = t.models().get("oi/gaze/regression_model");
  REQUIRE(model);
  CHECK(model->values["basis"] == "average");  // an average eye placed by one target: said once, in the record (PLUGINS-SPEC 8.8)
  CHECK(model->values["drift"].empty());  // nothing to compare with yet
  // The truth: where the synthetic eyes look.
  for (const auto& [h, v] : std::vector<std::pair<double, double>>{{6.0, -4.0}, {-8.0, 5.0}}) {
    t.source()->subject()->look_at({h, v}, kFarAway);
    std::this_thread::sleep_for(std::chrono::milliseconds(400));
    const auto s = t.latest_sample();
    REQUIRE(s);
    for (int e = 0; e < kEyeCount; ++e) {
      INFO("eye " << e << " looking at " << h << ", " << v);
      const auto gaze = s->read<out::EyeAngles>(kEyes[static_cast<std::size_t>(e)]);
      REQUIRE(gaze.good());
      CHECK_THAT(gaze->h, Catch::Matchers::WithinAbs(h, 0.3));
      CHECK_THAT(gaze->v, Catch::Matchers::WithinAbs(v, 0.3));
    }
    const auto both = s->read<out::GazeConjugateAngles>();
    REQUIRE(both.good());
  }
  // And in the data file: no column says it; each eye's quality does for a fallback.
  const std::filesystem::path data =
      std::filesystem::temp_directory_path() / ("openiris2-test-basis-" + std::to_string(std::random_device{}()));
  t.settings().set("recording.folder", data.string());
  const std::string folder = t.commands().invoke("recording.start", {{"name", "basis"}}).at("folder").get<std::string>();
  REQUIRE(wait_for([&] { return t.stats().recorder.framesets_written > 50; }, 5.0));
  t.commands().invoke("recording.stop");
  t.commands().invoke("tracking.stop");
  std::ifstream in(std::filesystem::path(folder) / "basis_samples.tsv");
  std::string header, row;
  REQUIRE(std::getline(in, header));
  REQUIRE(std::getline(in, row));
  auto cells = [](const std::string& line) {
    std::vector<std::string> out;
    std::stringstream ss(line);
    std::string cell;
    while (std::getline(ss, cell, '\t')) out.push_back(cell);
    return out;
  };
  const auto names = cells(header), values = cells(row);
  for (const char* column : {"left_eye_angles_basis", "right_eye_angles_basis", "gaze_conjugate_angles_basis"}) {
    INFO(column);
    CHECK(std::find(names.begin(), names.end(), column) == names.end());
  }
  for (const char* column : {"gaze_conjugate_angles_quality"}) {
    INFO(column);
    const auto it = std::find(names.begin(), names.end(), column);
    REQUIRE(it != names.end());
    const auto i = static_cast<std::size_t>(it - names.begin());
    REQUIRE(i < values.size());
    CHECK(values[i] == "1.000");  // every input was there
  }
  std::error_code ec;
  std::filesystem::remove_all(data, ec);
}

TEST_CASE("one target is Calibrate, 1 target until a model is in effect, then Drift correction (UI-SPEC 12)", "[slow]") {
  Tracker t;
  test::use_rig_of_source(t);  // the rig is the profile's: this test's source draws with its own
  t.commands().invoke("calibration.set", {{"steps", Json::array({"oi.gaze.regression"})}});
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 100; }, 5.0));
  auto one_target = [&] {
    const Json list = t.calibration_list();
    for (const auto& c : list["calibrations"]) {
      for (const auto& proc : c["procedures"]) {
        if (proc["id"] == "one_point") return proc;
      }
    }
    FAIL("no one target");
    return Json();
  };
  auto run = [&] {
    t.commands().invoke("calibration.start", {{"component", "oi.gaze.regression"}, {"procedure", "one_point"}});
    REQUIRE(wait_for([&] { return t.calibration_status()["active"] == false; }, 10.0));
    REQUIRE(t.calibration_status()["result"]["ok"] == true);
    return t.calibration_status()["result"];
  };
  // No model: it calibrates, and says what it places.
  CHECK(one_target()["name"] == "Calibrate, 1 target");
  CHECK(one_target()["description"].get<std::string>().find("average eye's map") != std::string::npos);
  run();
  const auto placed = t.models().get("oi/gaze/regression_model");
  REQUIRE(placed);
  CHECK(placed->by == "oi.gaze.regression: Calibrate, 1 target");
  CHECK(placed->values["drift"].empty());  // nothing to compare with yet
  // The average eye's map is a model in effect: the same button corrects its drift, and records it.
  CHECK(one_target()["name"] == "Drift correction");
  const Json second = run();
  INFO(second.dump());
  const auto corrected = t.models().get("oi/gaze/regression_model");
  REQUIRE(corrected);
  CHECK(corrected->by == "oi.gaze.regression: Drift correction");
  CHECK(corrected->values["drift"].size() == 2);  // one check per eye
  CHECK(corrected->values["drift"][0]["error_deg"].get<double>() < 0.5);
  // A correction names the calibration it corrects, never the correction before it (PLUGINS-SPEC 8.11): the runs
  // between are let go.
  const std::string calibrated_run = placed->run, second_run = corrected->run;
  CHECK(t.models().run(second_run)->from() == calibrated_run);
  const Json third = run();
  const std::string third_run = third["run"].get<std::string>();
  REQUIRE(t.models().run(third_run));
  CHECK(t.models().run(third_run)->from() == calibrated_run);
  CHECK(t.models().run(calibrated_run)->from().empty());
  CHECK_FALSE(t.models().run(second_run));
  // Cleared, it calibrates again.
  t.commands().invoke("models.reset", Json::object());
  CHECK(one_target()["name"] == "Calibrate, 1 target");
  t.commands().invoke("tracking.stop");
}

namespace {
// A calibration that gives one gaze for both eyes, as a webcam network's does (webcam.gaze.embedding),
// fixed: for the traces' test.
class JointGazeForTest : public Calibration {
 public:
  void declare(Declarations& d) override {
    d.describe("Both eyes (test)", "For tests", "One gaze for both eyes (tests).", "Writes 3°, -2°.");
    out_ = d.provide<out::GazeConjugateAngles>();
  }
  [[nodiscard]] std::vector<ProcedureInfo> procedures(const SettingsSnapshot&) const override { return {}; }
  FitResult fit(const std::string&, const std::vector<TaggedSample>&, const Models&, const SettingsSnapshot&) override {
    return {};
  }
  void apply(SampleBlock& s, const Models&, const SettingsSnapshot&) override {
    auto& g = s.write(out_, 0, Status::Good);
    g.h = 3;
    g.v = -2;
  }

 private:
  Out<out::GazeConjugateAngles> out_;
};
}  // namespace

TEST_CASE("the traces carry the gaze for both eyes, for the Calibrate tab's plot") {
  declare_test_family();
  CalibrationRegistry::instance().add({"test", "joint_gaze", "One gaze for both eyes (tests).", [] { return std::make_unique<JointGazeForTest>(); }});
  Tracker t;
  t.settings().set("source.cameras.synthetic.frame_rate", 500.0);
  t.set_calibration(Json::array({"oi.test.joint_gaze"}));
  REQUIRE(t.plugin_problems().empty());
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 50; }, 5.0));
  const auto traces = t.trace_since(-1e300, 200);
  t.commands().invoke("tracking.stop");
  const auto at = std::find(traces.names.begin(), traces.names.end(), "gaze_conjugate_angles_h");
  REQUIRE(at != traces.names.end());
  const auto& h = traces.columns[static_cast<std::size_t>(at - traces.names.begin())];
  REQUIRE_FALSE(h.empty());
  CHECK(h.back() == 3.0f);
}

namespace {
// A calibration with one quick target whose fit throws, as a fit on odd data can: for the failed-fit test.
class ThrowingFitForTest : public Calibration {
 public:
  void declare(Declarations& d) override {
    d.describe("Throws (test)", "For tests", "A fit that throws (tests).", "Nothing.");
    out_ = d.provide<out::GazeConjugateAngles>();
  }
  [[nodiscard]] std::vector<ProcedureInfo> procedures(const SettingsSnapshot&) const override {
    ProcedureInfo p;
    p.id = "once";
    p.name = "Once";
    p.targets = {Target{}};
    p.settle_seconds = 0.05;
    p.collect_seconds = 0.1;
    return {p};
  }
  FitResult fit(const std::string&, const std::vector<TaggedSample>&, const Models&, const SettingsSnapshot&) override {
    throw std::runtime_error("the fit threw");
  }
  void apply(SampleBlock&, const Models&, const SettingsSnapshot&) override {}

 private:
  Out<out::GazeConjugateAngles> out_;
};
}  // namespace

TEST_CASE("a fit that throws ends the procedure as failed, and a new one starts: nothing is left fitting") {
  declare_test_family();
  CalibrationRegistry::instance().add({"test", "throwing_fit", "A fit that throws (tests).", [] { return std::make_unique<ThrowingFitForTest>(); }});
  Tracker t;
  test::use_rig_of_source(t);
  t.set_calibration(Json::array({"oi.test.throwing_fit"}));
  REQUIRE(t.plugin_problems().empty());
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 50; }, 5.0));
  for (int again = 0; again < 2; ++again) {  // the second start is the point: the first one's failure left nothing running
    t.commands().invoke("calibration.start", {{"component", "oi.test.throwing_fit"}, {"procedure", "once"}});
    REQUIRE(wait_for([&] { return !t.calibration_status().value("active", true); }, 10.0));
    const Json result = t.calibration_status()["result"];
    CHECK(result["ok"] == false);
    CHECK(result["message"].get<std::string>().find("the fit threw") != std::string::npos);
    CHECK(t.state() == State::Tracking);  // the run goes on: a failed fit is not a failed run
  }
  t.commands().invoke("tracking.stop");
}

TEST_CASE("the gaze's range is kept in the record and the basis is not a column; the definitions say how to read both (PLUGINS-SPEC 8.8)") {
  GazeRange grid;  // a ±10° grid
  grid.add(-10, -10);
  grid.add(10, 10);
  CHECK(grid.to_json() == Json{{"h", {-10.0, 10.0}}, {"v", {-10.0, 10.0}}});
  const GazeRange none;
  CHECK(none.to_json().is_null());
  // Neither each eye's angles nor both together has a basis; both together has a quality that says what a fallback is, each eye's none (no more columns).
  for (const OutputDef* def : {&out::EyeAngles::def(), &out::GazeConjugateAngles::def()}) {
    INFO(def->id);
    for (const auto& f : def->fields) CHECK(f.id != "basis");
  }
  CHECK(out::EyeAngles::def().quality.empty());
  CHECK_FALSE(out::GazeConjugateAngles::def().quality.empty());
}
