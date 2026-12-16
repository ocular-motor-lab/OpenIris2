// P4 on the rendered eyes' DPI setup (the core's, RENDERED-EYE-SPEC): ray-traced eyes
// seen by a camera on the bench, with P1 to P4 from the cornea and the lens, and their exact positions.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "openiris/p4.hpp"
#include "glint_as_p1.hpp"

#include "openiris/calibration.hpp"
#include "openiris/euler.hpp"
#include "openiris/eye_model.hpp"
#include "openiris/eye_population.hpp"
#include "openiris/gaze_regression.hpp"
#include "openiris/clock.hpp"
#include "openiris/outputs.hpp"
#include "openiris/plugin_loader.hpp"
#include "openiris/simulated_subject.hpp"
#include "openiris/source.hpp"
#include "openiris/tracker.hpp"
#include "openiris/rendered_eye.hpp"
#include "test_family.hpp"

using namespace oi;
using Catch::Matchers::WithinRel;

namespace {

/// What the rendered eyes are: Le Grand's, whose lens the renderer draws (the `le-grand` population's), and its P1 and P4.
const Purkinje& le_grand() {
  static const Purkinje purkinje = EyePopulations::instance().find("le-grand")->purkinje();
  return purkinje;
}

/// The rendered DPI setup, as the profile "Synthetic DPI rig (realistic)" has it (the region and the exposure
/// don't change the truth).
RenderedEyeParams p4_setup() {
  RenderedEyeParams p;
  p.setup = RenderedSetup::Dpi;
  p.lights = RenderedLights::One;
  p.frame_rate = 100;
  return p;
}

/// The truth of a frame the tracker's rendered source made, from its view: the eye at the time it
/// was rendered (as tests/test_rendered_eye.cpp does it).
RenderedEyeTruth truth_of(const ViewInfo& vi, const RenderedEyeParams& p) {
  const Eye eye = vi.camera == 0 ? Eye::Left : Eye::Right;
  return rendered_eye_truth(p, vi.camera, rendered_eye_state(eye, vi.hw_timestamp, p));
}

/// The rig's lights are every camera's (PLUGINS-SPEC 8.15): a camera's picture has the reflections of all of them, and the glint step finds them all,
/// each labelled by its light, and gives their center (`glints_center`: the mean of their positions). What the truth says to compare with is the same
/// mean over the lights whose P1 shows, and the mean of those lights' P4.
struct Pattern {
  Point p1{kNaN, kNaN};
  Point p4{kNaN, kNaN};
  int lights = 0;   ///< Those with P1 showing.
  int with_p4 = 0;  ///< Those with P4 showing too.
};

Pattern pattern_of(const RenderedEyeTruth& truth) {
  Pattern out;
  double x1 = 0, y1 = 0, x4 = 0, y4 = 0;
  for (int j = 0; j < truth.leds; ++j) {
    const PurkinjeImage& q1 = truth.purkinje[static_cast<std::size_t>(j)][0];
    const PurkinjeImage& q4 = truth.purkinje[static_cast<std::size_t>(j)][3];
    if (!q1.visible) continue;
    x1 += q1.x;
    y1 += q1.y;
    ++out.lights;
    if (!q4.visible) continue;
    x4 += q4.x;
    y4 += q4.y;
    ++out.with_p4;
  }
  if (out.lights > 0) out.p1 = {x1 / out.lights, y1 / out.lights};
  if (out.with_p4 > 0) out.p4 = {x4 / out.with_p4, y4 / out.with_p4};
  return out;
}

/// How far `found` is from the nearest light's P4 (the stage keeps one P4: the nearest to where the pattern's center puts it), px.
double nearest_p4(const RenderedEyeTruth& truth, const Point& found) {
  double nearest = std::numeric_limits<double>::infinity();
  for (int j = 0; j < truth.leds; ++j) {
    const PurkinjeImage& q4 = truth.purkinje[static_cast<std::size_t>(j)][3];
    if (q4.visible) nearest = std::min(nearest, std::hypot(found.x - q4.x, found.y - q4.y));
  }
  return nearest;
}

bool wait_for(const std::function<bool()>& done, double seconds) {
  const double end = now() + seconds;
  while (now() < end) {
    if (done()) return true;
    sleep_until(now() + 0.01);
  }
  return done();
}

void set(Tracker& t, const std::string& path, const Json& value) {
  t.commands().invoke("settings.set", {{"path", path}, {"value", value}});
}

/// Shows the eyes a target, then waits until the latest sample is from a frame taken once they had
/// looked at it for 0.3 s. The rendered eyes turn to a target kSimulatedReactionS after it appears, in the
/// frames' own time (hw_timestamp), counted from the source's newest frame, which `look_at` returns: ahead of
/// the latest sample's by as much as the pipeline lags (a fixed margin, as this once took, fails on a busy
/// computer: the sample comes from before the eyes turned and both eyes read where the source's own motion
/// has them). A wait on the frames, not on the clock: as fast as they render, or late on a busy computer.
bool look_at(Tracker& t, double h, double v) {
  if (!t.latest_sample()) return false;
  const double from = t.source()->subject()->look_at({h, v}, kFarAway) + kSimulatedReactionS + 0.3;
  return wait_for([&] {
    const auto s = t.latest_sample();
    return s && s->info.time >= from;
  }, 60.0);
}

/// The rig the rendered source gives, as oi.glints.blob and oi.p4.blob read it: its camera with the
/// sensor's size (so its pose), its LEDs from the eye, and where the eye's center of rotation shows.
struct RigView {
  EyeView view;
  std::vector<Vec3> lights;
  Point center;
};

RigView rig_view(const RenderedEyeParams& p, int camera, Eye eye) {
  const RenderedRig g = rendered_rig(p, camera);  // its lights
  RigView v;
  v.view = eye_view(rendered_camera_rig(p, camera), index(eye));
  for (int k = 0; k < g.leds; ++k) {
    const auto& l = g.led[static_cast<std::size_t>(k)];
    v.lights.push_back(l.distance * direction_of_angles(l.azimuth, l.elevation));
  }
  REQUIRE(v.view.rig_camera.project(v.view.place, v.center.x, v.center.y));
  return v;
}

}  // namespace

TEST_CASE("P4 on rendered eyes: the tracker with its profile follows P1 and P4", "[rendered]") {
  // Also where P1 and P4 are looked for: before any calibration, from the default eye model (the DPI
  // camera is on the world; the eyes look around).
  Tracker t;
  REQUIRE(t.load_profile("Synthetic DPI rig (realistic)").empty());
  REQUIRE(t.plugin_problems().empty());
  t.commands().invoke("tracking.start");
  const double start = now();
  while (t.stats().live_processed < 20 && now() - start < 60) sleep_until(now() + 0.05);
  REQUIRE(t.stats().live_processed >= 20);
  REQUIRE(SourceRegistry::instance().plugin_of("oi.cameras.rendered") == "core");
  auto* source = dynamic_cast<RenderedEyeSource*>(t.source());
  REQUIRE(source);
  const RenderedEyeParams p = source->params();  // the rig it was handed: both lights, every camera draws them
  const double search_mm = std::get<double>(t.settings().snapshot()->value(t.settings().index_of("pipeline.p4.blob.search_radius.left")));
  int compared = 0;
  double worst_pupil = 0, worst1 = 0, worst4 = 0, worst4_predicted = 0;
  for (int k = 0; k < 12; ++k) {
    const auto s = t.latest_sample();
    REQUIRE(s);
    for (const Eye eye : kEyes) {
      const int view = s->layout().view_of(eye);
      REQUIRE(view >= 0);
      const ViewInfo& vi = s->info.views[static_cast<std::size_t>(view)];
      const RenderedEyeTruth truth = truth_of(vi, p);
      const Pattern pattern = pattern_of(truth);
      if (truth.pupil_edge_visible < 1.0 || pattern.lights != truth.leds || pattern.with_p4 != truth.leds) continue;  // a blink, a lash: not every light shows
      INFO(to_string(eye) << " eye, frame " << vi.frame_number);
      const auto pupil = s->read<out::PupilCenter>(eye);
      const auto glints = s->read<out::Glints>(eye);
      const auto p4 = s->read<out::P4>(eye);
      const auto signal = s->read<out::P4MinusP1>(eye);
      REQUIRE(pupil.good());
      REQUIRE(glints.good());
      REQUIRE(glints->glints.count >= 1);
      REQUIRE(p4.good());
      REQUIRE(signal.good());
      REQUIRE(glints->glints.count == truth.leds);  // every light's reflection, found
      const Point p1_at = glints_center(*glints);   // P1: the pattern's center, the mean of the lights' reflections
      const double ep = std::hypot(pupil->center.x - truth.pupil_x, pupil->center.y - truth.pupil_y);
      const double e1 = std::hypot(p1_at.x - pattern.p1.x, p1_at.y - pattern.p1.y);
      const double e4 = nearest_p4(truth, p4->position);
      INFO("pupil " << ep << " px, P1 " << e1 << " px, P4 " << e4 << " px from the truth");
      CHECK(ep < 1.0);
      CHECK(e1 < 0.5);
      CHECK(e4 < 0.5);
      worst_pupil = std::max(worst_pupil, ep);
      worst1 = std::max(worst1, e1);
      worst4 = std::max(worst4, e4);
      const auto p4_predicted = s->read<out::P4Predicted>(eye);
      REQUIRE(p4_predicted.good());
      const double e4p = std::hypot(p4_predicted->position.x - pattern.p4.x, p4_predicted->position.y - pattern.p4.y) * truth.mm_per_px;
      CHECK(e4p < 0.3);
      // The search around it is the setting's size in mm (P4's 1.5 mm: the same search as the glint step's), at the scale the globe in view gives: a circle of twice
      // that across at the eye, within a few percent of the truth's pixel size.
      CHECK_THAT(p4_predicted->search * truth.mm_per_px, WithinRel(2.0 * search_mm, 0.05));
      worst4_predicted = std::max(worst4_predicted, e4p);
      ++compared;
    }
    sleep_until(now() + 0.07);
  }
  t.commands().invoke("tracking.stop");
  REQUIRE(compared >= 12);
  WARN("rendered DPI eyes, tracked with their profile: pupil within " << worst_pupil << " px, P1 within " << worst1
                                                                       << " px, P4 within " << worst4
                                                                       << " px of the truth; where P4 is looked for, from the default eye model: within "
                                                                       << worst4_predicted << " mm");
}

TEST_CASE("P4 on rendered eyes: oi.gaze.eye_model calibrates from P1 and P4 with the profile", "[rendered]") {
  // The rendered eyes look at each target (0.15 s after it appears) and hold still on it, so the
  // fit's error on left-out targets and the gaze on a new target say how well P1 and P4 follow the
  // eye's rotation through the profile's stages.
  Tracker t;
  REQUIRE(t.load_profile("Synthetic DPI rig (realistic)").empty());  // calibrated by oi.gaze.eye_model
  REQUIRE(t.plugin_problems().empty());
  set(t, "calibration.gaze.eye_model.settle", 0.3);
  set(t, "calibration.gaze.eye_model.collect", 0.3);
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 20; }, 60.0));
  t.commands().invoke("calibration.start", {{"component", "oi.gaze.eye_model"}, {"procedure", "grid"}});
  REQUIRE(wait_for([&] { return t.calibration_status()["active"] == false; }, 120.0));
  const Json result = t.calibration_status()["result"];
  INFO(result.dump());
  REQUIRE(result["ok"] == true);
  WARN("oi.gaze.eye_model on rendered eyes: " << result["message"].get<std::string>());
  const auto model = t.models().get("oi/eye/model");
  REQUIRE(model);
  for (const char* eye : {"left", "right"}) {
    INFO(eye << " eye: " << model->quality.dump());
    CHECK(model->quality["error_deg"][eye].get<double>() < 0.3);  // at the targets: the model's own
  }
  REQUIRE(look_at(t, 4.0, -3.0));
  const auto s = t.latest_sample();
  REQUIRE(s);
  for (const Eye eye : kEyes) {
    INFO(to_string(eye) << " eye");
    const auto gaze = s->read<out::EyeAngles>(eye);
    REQUIRE(gaze.good());
    INFO("gaze " << gaze->h << ", " << gaze->v << " deg");
    CHECK(std::abs(gaze->h - 4.0) < 0.5);
    CHECK(std::abs(gaze->v + 3.0) < 0.5);
  }
  t.commands().invoke("tracking.stop");
}

TEST_CASE("P4: an average eye's P4 - P1 is what its lens makes of it, as the rendered eyes trace it (PLUGINS-SPEC 8.5.4)", "[rendered]") {
  // oi.gaze.eye_model's map before a grid turns P4 - P1 on the sphere the eye's cornea and lens give (EyePopulation::purkinje, paraxially): the slope of
  // P4 - P1 per degree in the rendered eye, at its pixel size, over ±6°, which is the ray tracer's.
  REQUIRE(le_grand().valid());
  const RenderedEyeParams p = p4_setup();
  for (int cam = 0; cam < 2; ++cam) {
    const Eye eye = cam == 0 ? Eye::Left : Eye::Right;
    for (int axis = 0; axis < 2; ++axis) {
      auto p4_p1 = [&](double a) {
        const auto t = rendered_eye_truth(p, cam, rendered_eye_looking(eye, 0.0, axis == 0 ? a : 0.0, axis == 1 ? a : 0.0, p));
        const auto& p1 = t.purkinje[0][0];
        const auto& p4 = t.purkinje[0][3];
        REQUIRE(p1.found);
        REQUIRE(p4.found);
        return std::pair{axis == 0 ? p4.x - p1.x : p4.y - p1.y, t.mm_per_px};
      };
      const auto [lo, mm_lo] = p4_p1(-6.0);
      const auto [hi, mm_hi] = p4_p1(6.0);
      const double mm_per_deg = std::abs(hi - lo) / 12.0 * 0.5 * (mm_lo + mm_hi);
      const double radius = mm_per_deg / kRadPerDeg;
      INFO("camera " << cam << (axis == 0 ? " horizontal" : " vertical") << ": " << radius << " mm");
      // The paraxial map against the aspheric eye's trace (D619): 1.5 % off before the conics, 4.2 % off after (the cornea and the lens flatten away from the axis, which
      // the paraxial sphere does not know), so the limit is 5 %; a grid measures the real slope.
      CHECK(std::abs(radius - le_grand().turn_radius_mm) < 0.05 * le_grand().turn_radius_mm);
    }
  }
}

TEST_CASE("P4 on rendered eyes: before a grid, one target and an average eye (PLUGINS-SPEC 8.8)", "[rendered]") {
  // The profile has the camera's place and pixel size: one target, no grid, gives gaze from Le
  // Grand's eye's P4 - P1, checked against where the rendered eyes look.
  Tracker t;
  REQUIRE(t.load_profile("Synthetic DPI rig (realistic)").empty());
  set(t, "calibration.gaze.eye_model.settle", 0.3);
  // Collected for the default 0.8 s, not 0.3 s as in the grid: one target needs 3 frames, and a
  // busy computer tracks only a few a second.
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 20; }, 60.0));
  t.commands().invoke("calibration.start", {{"component", "oi.gaze.eye_model"}, {"procedure", "one_point"}});
  REQUIRE(wait_for([&] { return t.calibration_status()["active"] == false; }, 60.0));
  const Json result = t.calibration_status()["result"];
  INFO(result.dump());
  REQUIRE(result["ok"] == true);
  const auto model = t.models().get("oi/eye/model");
  REQUIRE(model);
  for (const char* eye : {"left", "right"}) {  // an average eye's: Le Grand's sphere
    INFO(eye << ": " << model->values.dump());
    REQUIRE(model->values[eye].contains("p4"));
    // P4 off the average lens, the population's, traced through the cornea the model has.
    const EyePopulation& le = *EyePopulations::instance().find("le-grand");
    const Json& lens = model->values[eye]["p4"]["lens_mm"];
    CHECK(std::abs(lens["thickness"].get<double>() - le.mm(le.optics.lens_thickness)) < 1e-9);
    CHECK(std::abs(lens["back_radius"].get<double>() - le.mm(le.optics.lens_back_radius)) < 1e-9);
    CHECK(std::abs(lens["front_radius"].get<double>() - le.mm(le.optics.lens_front_radius)) < 1e-9);
  }
  for (const auto& [h, v] : std::vector<std::pair<double, double>>{{4.0, -3.0}, {-5.0, 4.0}}) {
    REQUIRE(look_at(t, h, v));
    const auto s = t.latest_sample();
    REQUIRE(s);
    for (const Eye eye : kEyes) {
      INFO(to_string(eye) << " eye looking at " << h << ", " << v);
      const auto gaze = s->read<out::EyeAngles>(eye);
      REQUIRE(gaze.good());
      INFO("gaze " << gaze->h << ", " << gaze->v << " deg");
      CHECK(std::abs(gaze->h - h) < 0.5);
      CHECK(std::abs(gaze->v - v) < 0.5);
    }
  }
  t.commands().invoke("tracking.stop");
}

TEST_CASE("P4 on the goggles' rendered eyes: P1 isn't the lit skin, P4 isn't P1 on the pupil's edge", "[rendered]") {
  // An ordinary tracker's camera (the goggles: one LED below, the whole eye and its lids in view)
  // at the stages' defaults. The light saturates the skin below the lower lid, the largest bright
  // region near the pupil; P1 sits on the pupil's lower edge, half on the iris; P4 is a dim spot
  // in the upper half of the pupil.
  RenderedEyeParams p;  // goggles, one LED
  FramePool pool(1, p.width, p.height);
  P4Workspace w;
  p4_test::P1Params p1p;
  p1p.threshold = 230;    // the glint threshold's default
  p1p.max_diameter = 20;  // P1 size set for this camera: P1 is about 10 px across, patches of lit skin 30
  p4_test::P1Params unlimited = p1p;
  unlimited.max_diameter = 1000;
  P4Params p4p;  // the default threshold: 10 gray levels above the pupil's average (about 29 here, P4's level 39)
  int on_skin = 0, on_edge = 0, p4_near_edge = 0, frames = 0, default_size_wrong = 0;
  double worst_p1 = 0, worst_p4 = 0, worst_prediction = 0, worst_lights = 0, worst_p4_prediction = 0, worst_p4_near = 0;
  double mm_per_px = 0, pupil_radius = 0;
  for (int i = 0; i < 20; ++i) {
    const int camera = i % 2;  // both eyes
    const Eye eye = rendered_eyes_of(p, camera)[0].eye;
    const double time = 0.3 * i;
    FrameRef ref = pool.acquire();
    Frame& f = *ref.writable();
    f.resize(p.width, p.height);
    f.mutable_info().roi = Rect{0, 0, p.width, p.height};
    const RenderedEyeState state = rendered_eye_state(eye, time, p);
    render_rendered_eye(f, p, camera, state, Rect{0, 0, p.width, p.height}, static_cast<std::uint64_t>(i + 1));
    const RenderedEyeTruth truth = rendered_eye_truth(p, camera, eye, state);
    const PurkinjeImage& t1 = truth.purkinje[0][0];
    const PurkinjeImage& t4 = truth.purkinje[0][3];
    if (!t1.visible || !t4.visible) continue;
    ++frames;
    const EyeImage image{ref.get(), eye, {}, {}};
    const Point around{truth.pupil_x + 2, truth.pupil_y - 3};
    INFO("camera " << camera << ", t = " << time << " s: P1 at " << t1.x << ", " << t1.y << "; P4 at " << t4.x << ", " << t4.y);

    // Without a widest P1, the skin is taken for P1 on some frames.
    const GlintSpot any = p4_test::find_p1(image, around, unlimited, w);
    if (!any.good() || std::hypot(any.x - t1.x, any.y - t1.y) > 10) ++on_skin;
    const GlintSpot p1 = p4_test::find_p1(image, around, p1p, w);
    INFO("P1 found at " << p1.x << ", " << p1.y << ", " << p1.minor << " to " << p1.major << " px wide");
    REQUIRE(p1.good());
    worst_p1 = std::max(worst_p1, std::hypot(p1.x - t1.x, p1.y - t1.y));

    // Searched where the rig's light puts it, P1 is found at the default size range (5-40 px),
    // which lets patches of lit skin through by size.
    const RigView rig = rig_view(p, camera, eye);
    mm_per_px = rig.view.mm_per_px;
    // The rig's default eye, its pupil at the rough center (what oi.glints.blob's search = model predicts).
    const Eye3D on_rig{.rest_center = rig.view.place, .shape = {}, .alpha_h = 0.0, .alpha_v = 0.0, .camera = rig.view.rig_camera};
    Vec3 axis;
    Point predicted;
    REQUIRE(eye_pupil_axis(on_rig, around.x, around.y, axis));
    REQUIRE(eye_glint(on_rig, axis, on_rig.rest_center + rig.lights[0], predicted.x, predicted.y));
    worst_prediction = std::max(worst_prediction, std::hypot(predicted.x - t1.x, predicted.y - t1.y) * mm_per_px);
    p4_test::P1Params lit;  // the defaults: lights, searched within 100 px of where the light puts P1
    lit.threshold = 230;
    REQUIRE(lit.rough == p4_test::P1Params::Rough::Lights);
    const GlintSpot by_lights = p4_test::find_p1(image, around, lit, w, predicted);
    INFO("P1 from the light at " << predicted.x << ", " << predicted.y << "; found at " << by_lights.x << ", "
                                 << by_lights.y);
    REQUIRE(by_lights.good());
    worst_lights = std::max(worst_lights, std::hypot(by_lights.x - t1.x, by_lights.y - t1.y));
    p4_test::P1Params largest = lit;
    largest.rough = p4_test::P1Params::Rough::Largest;
    const GlintSpot by_size = p4_test::find_p1(image, around, largest, w);
    if (!by_size.good() || std::hypot(by_size.x - t1.x, by_size.y - t1.y) > 10) ++default_size_wrong;

    // The pupil as a step without an ellipse gives it: a circle as large.
    Ellipse pupil;
    pupil.center = {truth.pupil_x, truth.pupil_y};
    pupil.major = pupil.minor = 2.0 * std::sqrt(truth.pupil_area / kPi);
    pupil.angle = 0;
    const double p4_inside = 0.5 * pupil.major - std::hypot(t4.x - pupil.center.x, t4.y - pupil.center.y);
    INFO("pupil at " << pupil.center.x << ", " << pupil.center.y << ", radius " << 0.5 * pupil.major << "; P4 "
                     << p4_inside << " px inside its edge");
    pupil_radius = 0.5 * pupil.major;
    // P4 near the pupil's edge may be left out (its smoothed spot joins the edge), never misplaced.
    const GlintSpot p4 = find_p4(image, pupil, {p1.x, p1.y}, p4p, w);
    // Measured with the conic surfaces (D619): a P4 6.5 px inside the edge is not found, so the margin is 8 px (it was 6).
    if (p4_inside > 8) REQUIRE(p4.good());
    if (p4.good()) {
      worst_p4 = std::max(worst_p4, std::hypot(p4.x - t4.x, p4.y - t4.y));
    } else {
      ++p4_near_edge;
    }
    // Searched where P1 and the pupil put it (the default search radius, 40 px): the same.
    const Point p4_where = p4_predicted({p1.x, p1.y}, pupil.center, rig.center, EyeShape{}, le_grand());
    worst_p4_prediction = std::max(worst_p4_prediction, std::hypot(p4_where.x - t4.x, p4_where.y - t4.y) * mm_per_px);
    const GlintSpot p4_near = find_p4(image, pupil, {p1.x, p1.y}, p4p, w, p4_where);
    INFO("P4 predicted at " << p4_where.x << ", " << p4_where.y);
    REQUIRE(p4_near.good() == p4.good());
    if (p4_near.good()) worst_p4_near = std::max(worst_p4_near, std::hypot(p4_near.x - t4.x, p4_near.y - t4.y));
    // With P1 found on the skin, P1 isn't excluded. Where it's on the pupil's edge, partly beyond
    // it (its saturated core is about 8 px across), it still isn't taken for P4: P4 is, or none.
    const double from_edge = 0.5 * pupil.major - std::hypot(t1.x - pupil.center.x, t1.y - pupil.center.y);
    if (from_edge < 3) {
      ++on_edge;
      const GlintSpot wrong = find_p4(image, pupil, {truth.pupil_x, truth.pupil_y + 150}, p4p, w);
      if (wrong.good()) CHECK(std::hypot(wrong.x - t4.x, wrong.y - t4.y) < 0.5);
    }
  }
  WARN("goggles: P1 within " << worst_p1 << " px, P4 within " << worst_p4 << " px of the truth on " << frames
                             << " frames; without a widest P1, P1 wrong on " << on_skin << "; P1 on the pupil's edge on "
                             << on_edge << "; P4 left out near the pupil's edge on " << p4_near_edge
                             << ". From the light, at the default P1 size: P1 within " << worst_lights
                             << " px (where it puts it, within " << worst_prediction
                             << " mm), where the largest region at that size is wrong on " << default_size_wrong
                             << ". P4 where it should be within " << worst_p4_prediction << " mm, found within "
                             << worst_p4_near << " px. (" << mm_per_px << " mm per px; the pupil about "
                             << pupil_radius << " px in radius)");
  REQUIRE(frames >= 16);
  CHECK(on_edge > 0);
  CHECK(on_skin > 0);
  CHECK(worst_p1 < 1.0);
  CHECK(worst_p4 < 0.5);
  CHECK(default_size_wrong > 0);
  CHECK(worst_lights < 1.0);
  CHECK(worst_prediction < 1.0);
  CHECK(worst_p4_prediction < 0.3);
  CHECK(worst_p4_near < 0.5);
}

TEST_CASE("P4: where P1 and the pupil put P4 (p4_predicted), against the rendered eyes' truth", "[rendered]") {
  // Every light layout of the goggles, and the DPI camera; both eyes, gaze over ±20° × ±15°; each
  // light's P1 and P4 where both show; the globe where it shows (as a calibration finds it).
  double worst = 0;
  int n = 0;
  for (const auto& [setup, lights] : std::vector<std::pair<RenderedSetup, RenderedLights>>{
           {RenderedSetup::Goggles, RenderedLights::One},
           {RenderedSetup::Goggles, RenderedLights::Two},
           {RenderedSetup::Goggles, RenderedLights::Ring},
           {RenderedSetup::Goggles, RenderedLights::Coaxial},
           {RenderedSetup::Dpi, RenderedLights::One}}) {
    RenderedEyeParams p;
    p.setup = setup;
    p.lights = lights;
    p.motion = 0;
    p.torsion = 0;
    for (int camera = 0; camera < 2; ++camera) {
      const Eye eye = rendered_eyes_of(p, camera)[0].eye;
      for (double h = -20; h <= 20; h += 5) {
        for (double v = -15; v <= 15; v += 5) {
          const RenderedEyeTruth t = rendered_eye_truth(p, camera, eye, rendered_eye_looking(eye, 0, h, v, p));
          if (!std::isfinite(t.pupil_x)) continue;
          const Point pupil{t.pupil_x, t.pupil_y};
          for (int j = 0; j < t.leds; ++j) {
            const PurkinjeImage& t1 = t.purkinje[static_cast<std::size_t>(j)][0];
            const PurkinjeImage& t4 = t.purkinje[static_cast<std::size_t>(j)][3];
            if (!t1.visible || !t4.visible) continue;
            INFO(to_string(setup) << ", lights " << to_string(lights) << ", camera " << camera << ", looking at " << h
                                  << ", " << v << ": light " << j);
            const Point q = p4_predicted({t1.x, t1.y}, pupil, {t.center_x, t.center_y}, EyeShape{}, le_grand());
            worst = std::max(worst, std::hypot(q.x - t4.x, q.y - t4.y) * t.mm_per_px);
            ++n;
          }
        }
      }
    }
  }
  WARN("P4 where P1, the pupil and the globe put it, over " << n << " reflections: within " << worst
                                                            << " mm of the truth");
  REQUIRE(n > 500);
  // The paraxial prior against the aspheric eye's trace (D619): the worst of 1088 reflections was 0.16 mm before the conics, 0.30 mm of 952 after; the search around it is 1.5 mm.
  CHECK(worst < 0.4);
}

TEST_CASE("P4 on the goggles' rendered eyes, tracked: P1 and P4 found where they should be", "[rendered]") {
  // The stages themselves, in the tracker: the rig the rendered source gives (its cameras, with the
  // sensor's size, and its LEDs, one per camera, each also in front of the other eye), the whole
  // 640 x 480 image (the lit skin below the lids in view), and the stages' defaults (P1, the glint step's, size 5-40 px,
  // search = model, within 3 mm of where the lights put it; P4 within 1.5 mm of where P1 and the pupil put it).
  Tracker t;
  REQUIRE(t.load_profile("Realistic synthetic eyes, one camera per eye").empty());
  for (int c = 0; c < 2; ++c) {
    const std::string cam = "source.cameras.rendered.camera" + std::to_string(c) + ".roi.";
    REQUIRE(t.settings().set(cam + "x", 0).empty());
    REQUIRE(t.settings().set(cam + "y", 0).empty());
    REQUIRE(t.settings().set(cam + "width", 640).empty());
    REQUIRE(t.settings().set(cam + "height", 480).empty());
  }
  t.set_pipeline(Json{{"eye", Json::array({"oi.pupil_approx.blob", "oi.glints.blob", "oi.pupil.centroid", "oi.p4.blob"})}});
  REQUIRE(t.settings().set("pipeline.glints.blob.search", std::string("model")).empty());
  REQUIRE(t.settings().set("pipeline.glints.blob.min_diameter", 0.22).empty());  // mm at the eye: 5 px at the goggles' 0.0447 mm a pixel; P1 is about 10 px across here, a speck is not
  REQUIRE(t.settings().set("pipeline.glints.blob.max_count", 1).empty());
  // No torsion step: the eye model alone.
  t.commands().invoke("calibration.set", {{"steps", Json::array({"oi.gaze.eye_model"})}});
  INFO(Json(t.plugin_problems()).dump());
  REQUIRE(t.plugin_problems().empty());
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 20; }, 60.0));
  auto* source = dynamic_cast<RenderedEyeSource*>(t.source());
  REQUIRE(source);
  const RenderedEyeParams p = source->params();  // the rig it was handed: both lights, every camera draws them
  int compared = 0, compared4 = 0;
  double worst = 0, worst4 = 0, worst4_predicted = 0;
  for (int k = 0; k < 12; ++k) {
    const auto s = t.latest_sample();
    REQUIRE(s);
    for (const Eye eye : kEyes) {
      const int view = s->layout().view_of(eye);
      REQUIRE(view >= 0);
      const ViewInfo& vi = s->info.views[static_cast<std::size_t>(view)];
      const RenderedEyeTruth truth = truth_of(vi, p);
      const Pattern pattern = pattern_of(truth);
      if (pattern.lights == 0) continue;
      const auto glints = s->read<out::Glints>(eye);
      REQUIRE(glints.good());
      REQUIRE(glints->glints.count >= 1);
      // Each reflection found is one of the lights' P1 (the step may keep one or both: the test keeps one at most, and one light may be hidden).
      std::vector<int> lights;
      for (int g = 0; g < glints->glints.count; ++g) {
        const auto& item = glints->glints.items[static_cast<std::size_t>(g)];
        if (!std::isfinite(item.position.x)) continue;  // slot k is light k: a light with no glint leaves its slot NaN
        int near = -1;
        double nearest = std::numeric_limits<double>::infinity();
        for (int j = 0; j < truth.leds; ++j) {
          const PurkinjeImage& q1 = truth.purkinje[static_cast<std::size_t>(j)][0];
          if (!q1.visible) continue;
          if (const double d = std::hypot(item.position.x - q1.x, item.position.y - q1.y); d < nearest) {
            nearest = d;
            near = j;
          }
        }
        INFO(to_string(eye) << " eye, frame " << vi.frame_number << ": glint " << g << " found at " << item.position.x << ", " << item.position.y);
        REQUIRE(near >= 0);
        CHECK(nearest < 1.0);
        worst = std::max(worst, nearest);
        lights.push_back(near);
      }
      REQUIRE_FALSE(lights.empty());
      ++compared;
      // P4, where it shows well inside the pupil (near the edge it may be left out, never misplaced): the mean of the P4s of the lights found.
      const auto p4 = s->read<out::P4>(eye);
      const auto p4_predicted = s->read<out::P4Predicted>(eye);
      REQUIRE(p4_predicted.good());
      bool all_show = true;
      double x4 = 0, y4 = 0;
      for (const int j : lights) {
        const PurkinjeImage& q4 = truth.purkinje[static_cast<std::size_t>(j)][3];
        all_show = all_show && q4.visible;
        x4 += q4.x / static_cast<double>(lights.size());
        y4 += q4.y / static_cast<double>(lights.size());
      }
      if (!all_show) continue;
      const double e4p = std::hypot(p4_predicted->position.x - x4, p4_predicted->position.y - y4) * truth.mm_per_px;
      CHECK(e4p < 0.5);
      worst4_predicted = std::max(worst4_predicted, e4p);
      if (p4.good()) {
        const double e4 = nearest_p4(truth, p4->position);
        CHECK(e4 < 1.0);
        worst4 = std::max(worst4, e4);
        ++compared4;
      }
    }
    sleep_until(now() + 0.07);
  }
  t.commands().invoke("tracking.stop");
  REQUIRE(compared >= 12);
  CHECK(compared4 >= 6);
  WARN("goggles, tracked: P1 within " << worst << " px of the truth; P4 within " << worst4 << " px on " << compared4
                                      << " frames, where it should be within " << worst4_predicted << " mm");
}

TEST_CASE("P4 on rendered eyes: P1 and P4 looked for where the eye model, the head and the slip put them "
          "(PLUGINS-SPEC 8.12 part 4)",
          "[rendered]") {
  // The DPI camera is on the world, a head-fixed setup (oi.head.fixed, the profile's); with the slip's
  // steps added (off by default): the eye's center from P1 and P4 (oi.eye.center) and the slip
  // (oi.head.slip). Calibrated with one target (oi.gaze.eye_model), then the head drifting 1.5 mm left and 1 mm
  // down: the slip moves the globe, and with it where P1 and P4 are looked for.
  Tracker t;
  REQUIRE(t.load_profile("Synthetic DPI rig (realistic)").empty());
  (void)t.add_step("oi.eye.center");
  (void)t.add_step("oi.head.slip");
  INFO(Json(t.plugin_problems()).dump());
  REQUIRE(t.plugin_problems().empty());
  set(t, "source.cameras.rendered.motion", 0.0);  // still, looking where it's shown
  set(t, "calibration.gaze.eye_model.settle", 0.4);
  set(t, "calibration.gaze.eye_model.collect", 0.3);
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 30; }, 60.0));
  t.commands().invoke("calibration.start", {{"component", "oi.gaze.eye_model"}, {"procedure", "one_point"}});
  REQUIRE(wait_for([&] { return t.calibration_status()["active"] == false; }, 60.0));
  INFO(t.calibration_status().dump());
  REQUIRE(t.calibration_status()["result"]["ok"] == true);
  set(t, "source.cameras.rendered.head_y", -1.5);  // 1.5 mm left
  set(t, "source.cameras.rendered.head_z", 1.0);   // 1 mm down
  REQUIRE(look_at(t, 3, -2));
  sleep_until(now() + 2.5);  // the eye's center's steady window
  auto* source = dynamic_cast<RenderedEyeSource*>(t.source());
  REQUIRE(source);
  double worst1 = 0, worst4 = 0, worst_gaze = 0, slip_left = kNaN, slip_up = kNaN;
  int compared = 0;
  for (int k = 0; k < 10; ++k) {
    const auto s = t.latest_sample();
    REQUIRE(s);
    if (const auto slip = s->read<out::HeadSlip>(); slip.good()) {
      slip_left = slip->left;
      slip_up = slip->up;
    }
    for (const Eye eye : kEyes) {
      // Gaze, from P1 and P4 with one target's average eye, where the eyes look after the drift.
      const auto gaze = s->read<out::EyeAngles>(eye);
      REQUIRE(gaze.good());
      worst_gaze = std::max(worst_gaze, std::hypot(gaze->h - 3, gaze->v + 2));
      const ViewInfo& vi = s->info.views[static_cast<std::size_t>(s->layout().view_of(eye))];
      const auto seen = source->truth(vi.camera, eye, vi.frame_number);  // as the source rendered that frame
      if (!seen) continue;
      const RenderedEyeTruth& truth = *seen;
      const Pattern pattern = pattern_of(truth);
      if (pattern.lights != truth.leds || pattern.with_p4 != truth.leds) continue;
      const auto glints = s->read<out::Glints>(eye);
      const auto p4 = s->read<out::P4Predicted>(eye);
      REQUIRE(glints.good());
      REQUIRE(glints->glints.count == truth.leds);  // every light's reflection, found
      REQUIRE(p4.good());
      const Point p1_at = glints_center(*glints);  // the pattern's center, the mean of the lights' reflections
      worst1 = std::max(worst1, std::hypot(p1_at.x - pattern.p1.x, p1_at.y - pattern.p1.y) * truth.mm_per_px);
      worst4 = std::max(worst4, std::hypot(p4->position.x - pattern.p4.x, p4->position.y - pattern.p4.y) * truth.mm_per_px);
      ++compared;
    }
    sleep_until(now() + 0.05);
  }
  t.commands().invoke("tracking.stop");
  WARN("the DPI camera, the head drifted 1.5 mm left and 1 mm down after one target: the slip " << slip_left << ", "
                                                                                                << slip_up
                                                                                                << " mm; P1 found within "
                                                                                                << worst1 << " mm, P4 within "
                                                                                                << worst4 << " mm; gaze within "
                                                                                                << worst_gaze << "°");
  REQUIRE(compared >= 10);
  CHECK(std::abs(slip_left - 1.5) < 0.1);
  CHECK(std::abs(slip_up + 1.0) < 0.1);
  CHECK(worst1 < 0.05);  // found where it is (the search is where the slip puts the globe, else the pupil's neighborhood); P4's prediction below is the model's, measured:
  CHECK(worst4 < 0.2);   // and 0.31 mm
  CHECK(worst_gaze < 0.5);  // one target: an average eye
}


namespace {

/// The regression oi.gaze.eye_model was before P4-SPEC 9 (PLUGINS-SPEC 8.6, 8.10): ridge regression on P1
/// and P4 as two points, the shift rule, 9 targets at ±8°; kept here to compare with.
GazeRegressionSetup p4_regression_setup() {
  GazeRegressionSetup s;
  s.model = &out::GazeRegressionModel::def();  // the profile has no oi.gaze.regression to fit it too
  s.inputs = {{"p1", &out::Glints::def(), false, true}, {"p4", &out::P4::def(), false, true}};
  s.amplitude = 8;
  s.invariance_mm = 3;
  s.average_radius_mm = le_grand().turn_radius_mm;
  s.average_weights = {-1.0, 1.0};
  return s;
}

class P4Regression : public GazeRegression {
 public:
  P4Regression() : GazeRegression(p4_regression_setup()) {}

 protected:
  void declare_inputs(Declarations& d) override {
    d.describe("Regression (P1 and P4, for tests)", "For tests", "The regression oi.gaze.eye_model was.", "For tests.");
    glints_ = d.require<out::Glints>("Per eye: P1 is the center of their pattern.");
    p4_ = d.require<out::P4>("Per eye.");
  }
  bool read(const SampleBlock& s, int group, int k, std::vector<double>& x, double& quality) const override {
    const int view = tracked_view(s, group);
    if (view < 0) return false;
    if (k == 0) {
      const auto p = s.get(glints_, view);
      if (!good(p, quality) || p->glints.count < 1) return false;
      const Point at = glints_center(*p);
      x.push_back(at.x);
      x.push_back(at.y);
      return true;
    }
    const auto p = s.get(p4_, view);
    if (!good(p, quality)) return false;
    x.push_back(p->position.x);
    x.push_back(p->position.y);
    return true;
  }

 private:
  In<out::Glints> glints_;
  In<out::P4> p4_;
};

}  // namespace

TEST_CASE("P4 on rendered eyes: the eye model with P1 and P4 against the regression it replaced (P4-SPEC 9)",
          "[rendered]") {
  // The same grid (9 targets at ±8°) for each, then where the eyes look between the targets and
  // beyond them: each one's error against where the rendered eyes look.
  static const bool registered = [] {
    load_plugins();  // the core's families, outputs and stages first
    declare_test_family();
    CalibrationRegistry::instance().add({"test", "p4_regression", "For tests.", [] { return std::make_unique<P4Regression>(); }});
    return true;
  }();
  (void)registered;
  const std::vector<std::pair<double, double>> inside{{4, 4},  {-4, 4}, {4, -4}, {-4, -4}, {0, 6},
                                                      {6, 0},  {0, -6}, {-6, 0}, {2, -3},  {-3, 2}};
  const std::vector<std::pair<double, double>> beyond{{9, 0}, {-9, 0}, {0, 9}, {0, -9}};
  struct Errors {
    std::vector<double> inside, beyond;
    std::string message;
  };
  auto errors_of = [&](const std::string& plugin) {
    Errors out;
    Tracker t;
    REQUIRE(t.load_profile("Synthetic DPI rig (realistic)").empty());
    if (plugin != "oi.gaze.eye_model") t.commands().invoke("calibration.set", {{"steps", Json::array({plugin})}});
    INFO(Json(t.plugin_problems()).dump());
    REQUIRE(t.plugin_problems().empty());
    set(t, settings_address("calibration", plugin) + "settle", 0.3);
    set(t, settings_address("calibration", plugin) + "collect", 0.3);
    set(t, "source.cameras.rendered.frame_rate", 30.0);  // half the profile's: half the rendering, 9 frames a target
    if (plugin == "oi.gaze.eye_model") {
      set(t, "calibration.gaze.eye_model.amplitude", 8.0);  // as the regression's
    }
    // As fast as the frames render, in their own time: the calibration's targets and the eyes count it.
    t.commands().invoke("tracking.start", {{"pacing", "as_fast_as_possible"}});
    REQUIRE(wait_for([&] { return t.stats().live_processed > 20; }, 60.0));
    t.commands().invoke("calibration.start", {{"component", plugin}, {"procedure", "grid"}});
    REQUIRE(wait_for([&] { return t.calibration_status()["active"] == false; }, 120.0));
    const Json result = t.calibration_status()["result"];
    INFO(result.dump());
    REQUIRE(result["ok"] == true);
    out.message = result["message"].get<std::string>();
    for (const auto* points : {&inside, &beyond}) {
      for (const auto& [h, v] : *points) {
        REQUIRE(look_at(t, h, v));
        const auto s = t.latest_sample();
        REQUIRE(s);
        for (const Eye eye : kEyes) {
          const auto gaze = s->read<out::EyeAngles>(eye);
          if (!gaze.good()) continue;  // P4 behind the iris
          (points == &inside ? out.inside : out.beyond).push_back(std::hypot(gaze->h - h, gaze->v - v));
        }
      }
    }
    t.commands().invoke("tracking.stop");
    return out;
  };
  auto worst = [](const std::vector<double>& v) { return v.empty() ? kNaN : *std::max_element(v.begin(), v.end()); };
  auto middle = [](std::vector<double> v) {
    if (v.empty()) return kNaN;
    std::nth_element(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(v.size() / 2), v.end());
    return v[v.size() / 2];
  };
  const Errors model = errors_of("oi.gaze.eye_model");
  const Errors regression = errors_of("oi.test.p4_regression");
  WARN("medians between the targets: the eye model " << middle(model.inside) << "°, the regression "
                                                      << middle(regression.inside) << "°; beyond: "
                                                      << middle(model.beyond) << "° and " << middle(regression.beyond)
                                                      << "°");
  WARN("between the targets (within ±8°): the eye model within " << worst(model.inside) << "° on "
                                                                 << model.inside.size() << ", the regression within "
                                                                 << worst(regression.inside) << "° on "
                                                                 << regression.inside.size() << "; beyond (±9°): "
                                                                 << worst(model.beyond) << "° on " << model.beyond.size()
                                                                 << " and " << worst(regression.beyond) << "° on "
                                                                 << regression.beyond.size() << ". The eye model: "
                                                                 << model.message << ". The regression: "
                                                                 << regression.message);
  REQUIRE(model.inside.size() == 2 * inside.size());
  REQUIRE(regression.inside.size() == 2 * inside.size());
  // As good within the grid (measured 2026-11-21, the model alone: 0.22° against 0.23° at worst);
  // beyond it, the sphere extrapolates better (0.21° against 0.26°). With P4's threshold 10 and smoothing 1 (D600, 2026-12-03) the
  // model's worst was 0.25-0.26° and the regression's 0.20° (its medians 0.108° and 0.129°): the margin is 0.07°, the worst of 20 points being noisy.
  CHECK(worst(model.inside) < worst(regression.inside) + 0.07);
  CHECK(worst(model.inside) < 0.3);
}

TEST_CASE("P4 on rendered eyes, experiment: after a grid, the head drifts (no slip steps)", "[rendered][experiment]") {
  // The same grid as above, then the head 1.5 mm left and 1 mm down with the slip's steps off (the profile's default). P1 and P4 move with the head
  // alike, so what is left is the light's direction from the eye (1.8 mm at 300 mm is 0.34°), which P4 − P1 sees (2026-12-02: 0.35° with P1's weight
  // pinned at 1; 0.9° to 1.0° when the fit could take P1's weight 1.08, R 6.1 mm).
  Tracker t;
  REQUIRE(t.load_profile("Synthetic DPI rig (realistic)").empty());
  REQUIRE(t.plugin_problems().empty());
  set(t, "source.cameras.rendered.motion", 0.0);
  set(t, "calibration.gaze.eye_model.settle", 0.3);
  set(t, "calibration.gaze.eye_model.collect", 0.3);
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 20; }, 60.0));
  t.commands().invoke("calibration.start", {{"component", "oi.gaze.eye_model"}, {"procedure", "grid"}});
  REQUIRE(wait_for([&] { return t.calibration_status()["active"] == false; }, 120.0));
  REQUIRE(t.calibration_status()["result"]["ok"] == true);
  const auto model = t.models().get("oi/eye/model");
  REQUIRE(model);
  const Json p4_values = model->values["left"]["p4"];
  auto error_at = [&](double h, double v) {
    REQUIRE(look_at(t, h, v));
    sleep_until(now() + 1.0);
    const auto s = t.latest_sample();
    REQUIRE(s);
    std::array<double, 2> e{};
    for (const Eye eye : kEyes) {
      const auto gaze = s->read<out::EyeAngles>(eye);
      REQUIRE(gaze.good());
      e[static_cast<std::size_t>(index(eye))] = std::hypot(gaze->h - h, gaze->v - v);
    }
    return e;
  };
  const auto before = error_at(3, -2);
  set(t, "source.cameras.rendered.head_y", -1.5);
  set(t, "source.cameras.rendered.head_z", 1.0);
  const auto after = error_at(3, -2);
  t.commands().invoke("tracking.stop");
  WARN("after a grid (the lens " << p4_values["lens_mm"]["thickness"].get<double>() << " mm thick, its back radius " << p4_values["lens_mm"]["back_radius"].get<double>()
                                 << " mm): gaze error at (3, -2) before the drift "
                                    << before[0] << "° / " << before[1] << "° (left / right), after 1.5 mm left and 1 mm down " << after[0] << "° / " << after[1] << "°");
}

TEST_CASE("P4 on rendered eyes, experiment: an eye off its population's lens (berkeley-emmetropic, widths)", "[rendered][experiment]") {
  // The rendered eyes are Le Grand's (the lens the renderer draws), the eye model's population the Berkeley emmetropic one, whose lens has widths
  // and a mean that is not Le Grand's: the lens depth, thickness and back radius are free within them (D590), one mix of them what the grid pins. What
  // the fit does with an eye its population doesn't describe, and the gaze it gives, against the same grid with Le Grand's own population.
  const std::vector<std::pair<double, double>> inside{{4, 4}, {-4, 4}, {4, -4}, {-4, -4}, {0, 6}, {6, 0}, {0, -6}, {-6, 0}, {2, -3}, {-3, 2}};
  const std::vector<std::pair<double, double>> beyond{{9, 0}, {-9, 0}, {0, 9}, {0, -9}};
  auto run = [&](const std::string& population) {
    Tracker t;
    REQUIRE(t.load_profile("Synthetic DPI rig (realistic)").empty());
    set(t, "subject.population", population);
    set(t, "calibration.gaze.eye_model.settle", 0.3);
    set(t, "calibration.gaze.eye_model.collect", 0.3);
    set(t, "calibration.gaze.eye_model.amplitude", 8.0);
    set(t, "source.cameras.rendered.frame_rate", 30.0);
    t.commands().invoke("tracking.start", {{"pacing", "as_fast_as_possible"}});
    REQUIRE(wait_for([&] { return t.stats().live_processed > 20; }, 60.0));
    t.commands().invoke("calibration.start", {{"component", "oi.gaze.eye_model"}, {"procedure", "grid"}});
    REQUIRE(wait_for([&] { return t.calibration_status()["active"] == false; }, 120.0));
    const Json result = t.calibration_status()["result"];
    INFO(result.dump());
    REQUIRE(result["ok"] == true);
    std::vector<double> in, out;
    for (const auto* points : {&inside, &beyond}) {
      for (const auto& [h, v] : *points) {
        REQUIRE(look_at(t, h, v));
        const auto s = t.latest_sample();
        REQUIRE(s);
        for (const Eye eye : kEyes) {
          const auto gaze = s->read<out::EyeAngles>(eye);
          if (!gaze.good()) continue;
          const double error = std::hypot(gaze->h - h, gaze->v - v);
          (points == &inside ? in : out).push_back(error);
          if (error > 1.0) {
            const auto glints = s->read<out::Glints>(eye);
            const auto p4 = s->read<out::P4>(eye);
            std::ostringstream seen;
            if (glints.good() && p4.good()) {
              const Point p1 = glints_center(*glints);
              seen << "P1 " << p1.x << ", " << p1.y << " P4 " << p4->position.x << ", " << p4->position.y << " P4 - P1 " << p4->position.x - p1.x << ", "
                   << p4->position.y - p1.y << " (" << glints->glints.count << " glints)";
            }
            WARN(population << ": " << to_string(eye) << " eye at (" << h << ", " << v << ") reads (" << gaze->h << ", " << gaze->v << ") at sample "
                             << s->info.time << ": " << seen.str());
          }
        }
      }
    }
    const auto model = t.models().get("oi/eye/model");
    REQUIRE(model);
    // With P4 both angles of the line of sight are fitted, alpha and kappa; the pupil's decentration is theirs to give, not a number of the model.
    for (const char* key : {"left", "right"}) {
      const Json& fitted = model->values[key]["fitted"];
      CHECK(std::find(fitted.begin(), fitted.end(), Json("alpha")) != fitted.end());
      CHECK(std::find(fitted.begin(), fitted.end(), Json("kappa")) != fitted.end());
      CHECK(std::find(fitted.begin(), fitted.end(), Json("pupil_decentration")) == fitted.end());
      CHECK(model->values[key].contains("kappa_deg"));
      CHECK_FALSE(model->values[key].contains("pupil_decentration_deg"));
    }
    t.commands().invoke("tracking.stop");
    const double worst_in = in.empty() ? kNaN : *std::max_element(in.begin(), in.end());
    const double worst_out = out.empty() ? kNaN : *std::max_element(out.begin(), out.end());
    WARN(population << ": between the targets within " << worst_in << "° on " << in.size() << ", beyond within " << worst_out << "° on " << out.size()
                    << "; left eye's P4 " << model->values["left"]["p4"].dump() << "; cornea " << model->values["left"]["cornea_radius_mm"] << " mm; fitted " << model->values["left"]["fitted"].dump()
                    << "; priors " << model->values["left"]["priors"].dump());
    if (worst_in > 1.0 || worst_out > 1.0) {  // a grid that went wrong: what it said
      WARN(population << ": a grid that went wrong: " << result["message"].get<std::string>() << "; left " << model->values["left"].dump().substr(0, 3000));
    }
    return worst_in;
  };
  const double own = run("le-grand");
  const double off = run("berkeley-emmetropic");
  CHECK(own < 0.3);
  CHECK(off < 0.5);
}
