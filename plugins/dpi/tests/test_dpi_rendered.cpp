// The dpi plugin on the rendered eyes' DPI setup (the core's, RENDERED-EYE-SPEC): ray-traced eyes
// seen by a DPI camera, with P1 to P4 from the cornea and the lens, and their exact positions.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <algorithm>
#include <cmath>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "dpi.hpp"

#include "openiris/calibration.hpp"
#include "openiris/eye_model.hpp"
#include "openiris/eye_population.hpp"
#include "openiris/gaze_regression.hpp"
#include "openiris/clock.hpp"
#include "openiris/outputs.hpp"
#include "dpi/outputs.hpp"  // the plugin's own outputs (PLUGINS-SPEC 18.10)
#include "openiris/simulated_subject.hpp"
#include "openiris/source.hpp"
#include "openiris/tracker.hpp"
#include "openiris/rendered_eye.hpp"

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
RenderedEyeParams dpi_setup() {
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
/// looked at it for 0.3 s. The rendered eyes turn to a target 0.15 s after it appears, in the
/// frames' own time (hw_timestamp), from the source's newest frame: at most 0.1 s past the latest
/// sample's. A wait on the frames, not on the clock: as fast as they render, or late on a busy
/// computer.
bool look_at(Tracker& t, double h, double v) {
  const auto s0 = t.latest_sample();
  if (!s0) return false;
  t.source()->subject()->look_at({h, v}, kFarAway);
  const double from = s0->info.hw_timestamp + 0.1 + kSimulatedReactionS + 0.3;
  return wait_for([&] {
    const auto s = t.latest_sample();
    return s && s->info.hw_timestamp >= from;
  }, 60.0);
}

/// The rig the rendered source gives, as glints.p1 and dpi.p4 read it: its camera with the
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
    v.lights.push_back({.x = l.distance * std::cos(l.elevation * kRadPerDeg) * std::cos(l.azimuth * kRadPerDeg),
                        .y = -l.distance * std::cos(l.elevation * kRadPerDeg) * std::sin(l.azimuth * kRadPerDeg),
                        .z = l.distance * std::sin(l.elevation * kRadPerDeg)});
  }
  REQUIRE(v.view.rig_camera.project(v.view.place, v.center.x, v.center.y));
  return v;
}

}  // namespace

TEST_CASE("dpi on rendered eyes: the tracker with its profile follows P1 and P4", "[rendered]") {
  // Also where P1 and P4 are looked for: before any calibration, from the default eye model (the DPI
  // camera is on the world; the eyes look around).
  Tracker t;
  REQUIRE(t.load_profile("Synthetic DPI rig (realistic)").empty());
  REQUIRE(t.plugin_problems().empty());
  t.commands().invoke("tracking.start");
  const double start = now();
  while (t.stats().live_processed < 20 && now() - start < 60) sleep_until(now() + 0.05);
  REQUIRE(t.stats().live_processed >= 20);
  REQUIRE(SourceRegistry::instance().plugin_of("rendered") == "core");
  const RenderedEyeParams p = dpi_setup();
  const double search_mm = std::get<double>(t.settings().snapshot()->value(t.settings().index_of("pipeline.glints.p1.search_radius.left")));
  int compared = 0;
  double worst_pupil = 0, worst1 = 0, worst4 = 0, worst1_predicted = 0, worst4_predicted = 0;
  for (int k = 0; k < 12; ++k) {
    const auto s = t.latest_sample();
    REQUIRE(s);
    for (const Eye eye : kEyes) {
      const int view = s->layout().view_of(eye);
      REQUIRE(view >= 0);
      const ViewInfo& vi = s->info.views[static_cast<std::size_t>(view)];
      const RenderedEyeTruth truth = truth_of(vi, p);
      const PurkinjeImage& t1 = truth.purkinje[0][0];
      const PurkinjeImage& t4 = truth.purkinje[0][3];
      if (truth.pupil_edge_visible < 1.0 || !t1.visible || !t4.visible) continue;  // a blink, a lash
      INFO(to_string(eye) << " eye, frame " << vi.frame_number);
      const auto pupil = s->read<out::PupilCenter>(eye);
      const auto p1 = s->read<out::dpi::P1>(eye);
      const auto p4 = s->read<out::dpi::P4>(eye);
      const auto signal = s->read<out::dpi::P4P1>(eye);
      REQUIRE(pupil.good());
      REQUIRE(p1.good());
      REQUIRE(p4.good());
      REQUIRE(signal.good());
      const double ep = std::hypot(pupil->center.x - truth.pupil_x, pupil->center.y - truth.pupil_y);
      const double e1 = std::hypot(p1->p1.x - t1.x, p1->p1.y - t1.y);
      const double e4 = std::hypot(p4->p4.x - t4.x, p4->p4.y - t4.y);
      INFO("pupil " << ep << " px, P1 " << e1 << " px, P4 " << e4 << " px from the truth");
      CHECK(ep < 1.0);
      CHECK(e1 < 0.5);
      CHECK(e4 < 0.5);
      worst_pupil = std::max(worst_pupil, ep);
      worst1 = std::max(worst1, e1);
      worst4 = std::max(worst4, e4);
      const auto p1_predicted = s->read<out::dpi::P1Predicted>(eye);
      const auto p4_predicted = s->read<out::dpi::P4Predicted>(eye);
      REQUIRE(p1_predicted.good());
      REQUIRE(p4_predicted.good());
      const double e1p = std::hypot(p1_predicted->position.x - t1.x, p1_predicted->position.y - t1.y) * truth.mm_per_px;
      const double e4p = std::hypot(p4_predicted->position.x - t4.x, p4_predicted->position.y - t4.y) * truth.mm_per_px;
      CHECK(e1p < 0.5);
      CHECK(e4p < 0.3);
      // The search around it is the setting's size in mm (the profile's 3 mm: the same search as every glint step's), at the scale the globe in view gives: a
      // circle of twice that across at the eye, within a few percent of the truth's pixel size.
      CHECK_THAT(p1_predicted->search * truth.mm_per_px, WithinRel(2.0 * search_mm, 0.05));
      worst1_predicted = std::max(worst1_predicted, e1p);
      worst4_predicted = std::max(worst4_predicted, e4p);
      ++compared;
    }
    sleep_until(now() + 0.07);
  }
  t.commands().invoke("tracking.stop");
  REQUIRE(compared >= 12);
  WARN("rendered DPI eyes, tracked with their profile: pupil within " << worst_pupil << " px, P1 within " << worst1
                                                                       << " px, P4 within " << worst4
                                                                       << " px of the truth; where they're looked for, from "
                                                                          "the default eye model: P1 within "
                                                                       << worst1_predicted << " mm, P4 within "
                                                                       << worst4_predicted << " mm");
}

TEST_CASE("dpi on rendered eyes: gaze.dpi calibrates from P1 and P4 with the profile", "[rendered]") {
  // The rendered eyes look at each target (0.15 s after it appears) and hold still on it, so the
  // fit's error on left-out targets and the gaze on a new target say how well P1 and P4 follow the
  // eye's rotation through the profile's stages.
  Tracker t;
  REQUIRE(t.load_profile("Synthetic DPI rig (realistic)").empty());  // calibrated by gaze.dpi
  REQUIRE(t.plugin_problems().empty());
  set(t, "calibration.gaze.dpi.settle", 0.3);
  set(t, "calibration.gaze.dpi.collect", 0.3);
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 20; }, 60.0));
  t.commands().invoke("calibration.start", {{"component", "gaze.dpi"}, {"procedure", "grid"}});
  REQUIRE(wait_for([&] { return t.calibration_status()["active"] == false; }, 120.0));
  const Json result = t.calibration_status()["result"];
  INFO(result.dump());
  REQUIRE(result["ok"] == true);
  WARN("gaze.dpi on rendered eyes: " << result["message"].get<std::string>());
  const auto model = t.models().get("oi/model/eye");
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
    const auto gaze = s->read<out::GazeAngles>(eye);
    REQUIRE(gaze.good());
    INFO("gaze " << gaze->h << ", " << gaze->v << " deg");
    CHECK(std::abs(gaze->h - 4.0) < 0.5);
    CHECK(std::abs(gaze->v + 3.0) < 0.5);
  }
  t.commands().invoke("tracking.stop");
}

TEST_CASE("dpi: an average eye's P4 - P1 is what its lens makes of it, as the rendered eyes trace it (PLUGINS-SPEC 8.5.4)", "[rendered]") {
  // gaze.dpi's map before a grid turns P4 - P1 on the sphere the eye's cornea and lens give (EyePopulation::purkinje, paraxially): the slope of
  // P4 - P1 per degree in the rendered eye, at its pixel size, over ±6°, which is the ray tracer's.
  REQUIRE(le_grand().valid());
  const RenderedEyeParams p = dpi_setup();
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
      CHECK(std::abs(radius - le_grand().turn_radius_mm) < 0.03 * le_grand().turn_radius_mm);
    }
  }
}

TEST_CASE("dpi on rendered eyes: before a grid, one target and an average eye (PLUGINS-SPEC 8.8)", "[rendered]") {
  // The profile has the camera's place and pixel size: one target, no grid, gives gaze from Le
  // Grand's eye's P4 - P1, checked against where the rendered eyes look.
  Tracker t;
  REQUIRE(t.load_profile("Synthetic DPI rig (realistic)").empty());
  set(t, "calibration.gaze.dpi.settle", 0.3);
  // Collected for the default 0.8 s, not 0.3 s as in the grid: one target needs 3 frames, and a
  // busy computer tracks only a few a second.
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 20; }, 60.0));
  t.commands().invoke("calibration.start", {{"component", "gaze.dpi"}, {"procedure", "one_point"}});
  REQUIRE(wait_for([&] { return t.calibration_status()["active"] == false; }, 60.0));
  const Json result = t.calibration_status()["result"];
  INFO(result.dump());
  REQUIRE(result["ok"] == true);
  const auto model = t.models().get("oi/model/eye");
  REQUIRE(model);
  for (const char* eye : {"left", "right"}) {  // an average eye's: Le Grand's sphere, P1's weight 1
    INFO(eye << ": " << model->values.dump());
    REQUIRE(model->values[eye].contains("signal"));
    CHECK(model->values[eye]["signal"]["radius_mm"].get<double>() == le_grand().turn_radius_mm);
    CHECK(model->values[eye]["signal"]["p1_weight"].get<double>() == 1.0);
  }
  for (const auto& [h, v] : std::vector<std::pair<double, double>>{{4.0, -3.0}, {-5.0, 4.0}}) {
    REQUIRE(look_at(t, h, v));
    const auto s = t.latest_sample();
    REQUIRE(s);
    for (const Eye eye : kEyes) {
      INFO(to_string(eye) << " eye looking at " << h << ", " << v);
      const auto gaze = s->read<out::GazeAngles>(eye);
      REQUIRE(gaze.good());
      INFO("gaze " << gaze->h << ", " << gaze->v << " deg");
      CHECK(std::abs(gaze->h - h) < 0.5);
      CHECK(std::abs(gaze->v - v) < 0.5);
    }
  }
  t.commands().invoke("tracking.stop");
}

TEST_CASE("dpi on the goggles' rendered eyes: P1 isn't the lit skin, P4 isn't P1 on the pupil's edge", "[rendered]") {
  // An ordinary tracker's camera (the goggles: one LED below, the whole eye and its lids in view)
  // at the stages' defaults. The light saturates the skin below the lower lid, the largest bright
  // region near the pupil; P1 sits on the pupil's lower edge, half on the iris; P4 is a dim spot
  // in the upper half of the pupil.
  RenderedEyeParams p;  // goggles, one LED
  FramePool pool(1, p.width, p.height);
  dpi::Workspace w;
  dpi::P1Params p1p;
  p1p.threshold = 230;    // the glint threshold's default
  p1p.max_diameter = 20;  // P1 size set for this camera: P1 is about 10 px across, patches of lit skin 30
  dpi::P1Params unlimited = p1p;
  unlimited.max_diameter = 1000;
  dpi::P4Params p4p;
  p4p.background = 60;  // the pupil threshold's default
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
    const dpi::Spot any = dpi::find_p1(image, around, unlimited, w);
    if (!any.good() || std::hypot(any.x - t1.x, any.y - t1.y) > 10) ++on_skin;
    const dpi::Spot p1 = dpi::find_p1(image, around, p1p, w);
    INFO("P1 found at " << p1.x << ", " << p1.y << ", " << p1.minor << " to " << p1.major << " px wide");
    REQUIRE(p1.good());
    worst_p1 = std::max(worst_p1, std::hypot(p1.x - t1.x, p1.y - t1.y));

    // Searched where the rig's light puts it, P1 is found at the default size range (5-40 px),
    // which lets patches of lit skin through by size.
    const RigView rig = rig_view(p, camera, eye);
    mm_per_px = rig.view.mm_per_px;
    // The rig's default eye, its pupil at the rough center (glints.p1's dpi/p1_predicted).
    const Eye3D on_rig{.rest_center = rig.view.place, .shape = {}, .kappa_h = 0.0, .kappa_v = 0.0, .camera = rig.view.rig_camera};
    Vec3 axis;
    Point predicted;
    REQUIRE(eye_pupil_axis(on_rig, around.x, around.y, axis));
    REQUIRE(eye_glint(on_rig, axis, on_rig.rest_center + rig.lights[0], predicted.x, predicted.y));
    worst_prediction = std::max(worst_prediction, std::hypot(predicted.x - t1.x, predicted.y - t1.y) * mm_per_px);
    dpi::P1Params lit;  // the defaults: lights, searched within 100 px of where the light puts P1
    lit.threshold = 230;
    REQUIRE(lit.rough == dpi::P1Params::Rough::Lights);
    const dpi::Spot by_lights = dpi::find_p1(image, around, lit, w, predicted);
    INFO("P1 from the light at " << predicted.x << ", " << predicted.y << "; found at " << by_lights.x << ", "
                                 << by_lights.y);
    REQUIRE(by_lights.good());
    worst_lights = std::max(worst_lights, std::hypot(by_lights.x - t1.x, by_lights.y - t1.y));
    dpi::P1Params largest = lit;
    largest.rough = dpi::P1Params::Rough::Largest;
    const dpi::Spot by_size = dpi::find_p1(image, around, largest, w);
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
    const dpi::Spot p4 = dpi::find_p4(image, pupil, {p1.x, p1.y}, p4p, w);
    if (p4_inside > 6) REQUIRE(p4.good());
    if (p4.good()) {
      worst_p4 = std::max(worst_p4, std::hypot(p4.x - t4.x, p4.y - t4.y));
    } else {
      ++p4_near_edge;
    }
    // Searched where P1 and the pupil put it (the default search radius, 40 px): the same.
    const Point p4_where = dpi::p4_predicted({p1.x, p1.y}, pupil.center, rig.center, EyeShape{}, le_grand());
    worst_p4_prediction = std::max(worst_p4_prediction, std::hypot(p4_where.x - t4.x, p4_where.y - t4.y) * mm_per_px);
    const dpi::Spot p4_near = dpi::find_p4(image, pupil, {p1.x, p1.y}, p4p, w, p4_where);
    INFO("P4 predicted at " << p4_where.x << ", " << p4_where.y);
    REQUIRE(p4_near.good() == p4.good());
    if (p4_near.good()) worst_p4_near = std::max(worst_p4_near, std::hypot(p4_near.x - t4.x, p4_near.y - t4.y));
    // With P1 found on the skin, P1 isn't excluded. Where it's on the pupil's edge, partly beyond
    // it (its saturated core is about 8 px across), it still isn't taken for P4: P4 is, or none.
    const double from_edge = 0.5 * pupil.major - std::hypot(t1.x - pupil.center.x, t1.y - pupil.center.y);
    if (from_edge < 3) {
      ++on_edge;
      const dpi::Spot wrong = dpi::find_p4(image, pupil, {truth.pupil_x, truth.pupil_y + 150}, p4p, w);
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

TEST_CASE("dpi: where P1 and the pupil put P4 (p4_predicted), against the rendered eyes' truth", "[rendered]") {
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
            const Point q = dpi::p4_predicted({t1.x, t1.y}, pupil, {t.center_x, t.center_y}, EyeShape{}, le_grand());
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
  CHECK(worst < 0.3);
}

TEST_CASE("dpi on the goggles' rendered eyes, tracked: P1 and P4 found where they should be", "[rendered]") {
  // The stages themselves, in the tracker: the rig the rendered source gives (its cameras, with the
  // sensor's size, and its LEDs, one per camera, each also in front of the other eye), the whole
  // 640 x 480 image (the lit skin below the lids in view), and the stages' defaults (P1 size 5-40 px,
  // rough = lights, searched within 100 px of where the light puts it; P4 within 40 px of where P1
  // and the pupil put it).
  Tracker t;
  REQUIRE(t.load_profile("Realistic synthetic eyes, one camera per eye").empty());
  for (int c = 0; c < 2; ++c) {
    const std::string cam = "source.rendered.camera" + std::to_string(c) + ".roi.";
    REQUIRE(t.settings().set(cam + "x", 0).empty());
    REQUIRE(t.settings().set(cam + "y", 0).empty());
    REQUIRE(t.settings().set(cam + "width", 640).empty());
    REQUIRE(t.settings().set(cam + "height", 480).empty());
  }
  t.set_pipeline(Json{{"eye", Json::array({"pupil.centroid.approx", "glints.p1", "pupil.centroid", "dpi.p4"})}});
  // No torsion step: the eye model alone.
  t.commands().invoke("calibration.set", {{"steps", Json::array({"gaze.eye_model"})}});
  INFO(Json(t.plugin_problems()).dump());
  REQUIRE(t.plugin_problems().empty());
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 20; }, 60.0));
  RenderedEyeParams p;  // the profile's: goggles, one LED per camera
  p.frame_rate = 60;
  int compared = 0, compared4 = 0;
  double worst = 0, worst_predicted = 0, worst4 = 0, worst4_predicted = 0;
  for (int k = 0; k < 12; ++k) {
    const auto s = t.latest_sample();
    REQUIRE(s);
    for (const Eye eye : kEyes) {
      const int view = s->layout().view_of(eye);
      REQUIRE(view >= 0);
      const ViewInfo& vi = s->info.views[static_cast<std::size_t>(view)];
      const RenderedEyeTruth truth = truth_of(vi, p);
      const PurkinjeImage& t1 = truth.purkinje[0][0];
      if (!t1.visible) continue;
      INFO(to_string(eye) << " eye, frame " << vi.frame_number << ": P1 at " << t1.x << ", " << t1.y);
      const auto p1 = s->read<out::dpi::P1>(eye);
      const auto predicted = s->read<out::dpi::P1Predicted>(eye);
      REQUIRE(p1.good());
      REQUIRE(predicted.good());
      INFO("found at " << p1->p1.x << ", " << p1->p1.y << "; the light puts it at " << predicted->position.x << ", "
                       << predicted->position.y);
      const double e = std::hypot(p1->p1.x - t1.x, p1->p1.y - t1.y);
      const double ep = std::hypot(predicted->position.x - t1.x, predicted->position.y - t1.y) * truth.mm_per_px;
      CHECK(e < 1.0);
      CHECK(ep < 1.0);
      worst = std::max(worst, e);
      worst_predicted = std::max(worst_predicted, ep);
      ++compared;
      // P4, where it shows well inside the pupil (near the edge it may be left out, never misplaced).
      const PurkinjeImage& t4 = truth.purkinje[0][3];
      const auto p4 = s->read<out::dpi::P4>(eye);
      const auto p4_predicted = s->read<out::dpi::P4Predicted>(eye);
      REQUIRE(p4_predicted.good());
      if (!t4.visible) continue;
      const double e4p = std::hypot(p4_predicted->position.x - t4.x, p4_predicted->position.y - t4.y) * truth.mm_per_px;
      CHECK(e4p < 0.5);
      worst4_predicted = std::max(worst4_predicted, e4p);
      if (p4.good()) {
        const double e4 = std::hypot(p4->p4.x - t4.x, p4->p4.y - t4.y);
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
  WARN("goggles, tracked: P1 within " << worst << " px of the truth, where the light puts it within " << worst_predicted
                                      << " mm; P4 within " << worst4 << " px on " << compared4
                                      << " frames, where it should be within " << worst4_predicted << " mm");
}

TEST_CASE("dpi on rendered eyes: P1 and P4 looked for where the eye model, the head and the slip put them "
          "(PLUGINS-SPEC 8.12 part 4)",
          "[rendered]") {
  // The DPI camera is on the world, a head-fixed setup (head.fixed, the profile's); with the slip's
  // steps added (off by default): the eye's center from P1 and P4 (dpi.center) and the slip
  // (head.slip). Calibrated with one target (gaze.dpi), then the head drifting 1.5 mm left and 1 mm
  // down: the slip moves the globe, and with it where P1 and P4 are looked for.
  Tracker t;
  REQUIRE(t.load_profile("Synthetic DPI rig (realistic)").empty());
  (void)t.add_step("dpi.center");
  (void)t.add_step("head.slip");
  INFO(Json(t.plugin_problems()).dump());
  REQUIRE(t.plugin_problems().empty());
  set(t, "source.rendered.motion", 0.0);  // still, looking where it's shown
  set(t, "calibration.gaze.dpi.settle", 0.4);
  set(t, "calibration.gaze.dpi.collect", 0.3);
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 30; }, 60.0));
  t.commands().invoke("calibration.start", {{"component", "gaze.dpi"}, {"procedure", "one_point"}});
  REQUIRE(wait_for([&] { return t.calibration_status()["active"] == false; }, 60.0));
  INFO(t.calibration_status().dump());
  REQUIRE(t.calibration_status()["result"]["ok"] == true);
  set(t, "source.rendered.head_y", 1.5);
  set(t, "source.rendered.head_z", -1.0);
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
      const auto gaze = s->read<out::GazeAngles>(eye);
      REQUIRE(gaze.good());
      worst_gaze = std::max(worst_gaze, std::hypot(gaze->h - 3, gaze->v + 2));
      const ViewInfo& vi = s->info.views[static_cast<std::size_t>(s->layout().view_of(eye))];
      const auto seen = source->truth(vi.camera, eye, vi.frame_number);  // as the source rendered that frame
      if (!seen) continue;
      const RenderedEyeTruth& truth = *seen;
      const PurkinjeImage& t1 = truth.purkinje[0][0];
      const PurkinjeImage& t4 = truth.purkinje[0][3];
      if (!t1.visible || !t4.visible) continue;
      const auto p1 = s->read<out::dpi::P1Predicted>(eye);
      const auto p4 = s->read<out::dpi::P4Predicted>(eye);
      REQUIRE(p1.good());
      REQUIRE(p4.good());
      worst1 = std::max(worst1, std::hypot(p1->position.x - t1.x, p1->position.y - t1.y) * truth.mm_per_px);
      worst4 = std::max(worst4, std::hypot(p4->position.x - t4.x, p4->position.y - t4.y) * truth.mm_per_px);
      ++compared;
    }
    sleep_until(now() + 0.05);
  }
  t.commands().invoke("tracking.stop");
  WARN("the DPI camera, the head drifted 1.5 mm left and 1 mm down after one target: the slip " << slip_left << ", "
                                                                                                << slip_up
                                                                                                << " mm; P1 looked for within "
                                                                                                << worst1 << " mm, P4 within "
                                                                                                << worst4 << " mm; gaze within "
                                                                                                << worst_gaze << "°");
  REQUIRE(compared >= 10);
  CHECK(std::abs(slip_left - 1.5) < 0.1);
  CHECK(std::abs(slip_up + 1.0) < 0.1);
  CHECK(worst1 < 0.15);  // without the slip step: 0.80 mm off (measured 2026-11-17)
  CHECK(worst4 < 0.2);   // and 0.31 mm
  CHECK(worst_gaze < 0.5);  // one target: an average eye
}


namespace {

/// The regression gaze.dpi was before DPI-SPEC 9 (PLUGINS-SPEC 8.6, 8.10): ridge regression on P1
/// and P4 as two points, the shift rule, 9 targets at ±8°; kept here to compare with.
GazeRegressionSetup dpi_regression_setup() {
  GazeRegressionSetup s;
  s.model = &out::ModelGazePupil::def();  // the profile has no gaze.pupil to fit it too
  s.inputs = {{"p1", &out::dpi::P1::def(), false, true}, {"p4", &out::dpi::P4::def(), false, true}};
  s.amplitude = 8;
  s.invariance_mm = 3;
  s.average_radius_mm = le_grand().turn_radius_mm;
  s.average_weights = {-1.0, 1.0};
  return s;
}

class DpiRegression : public GazeRegression {
 public:
  DpiRegression() : GazeRegression(dpi_regression_setup()) {}
  [[nodiscard]] std::string name() const override { return "test.dpi_regression"; }

 protected:
  void declare_inputs(Declarations& d) override {
    d.describe("Regression (DPI, for tests)", "For tests", "The regression gaze.dpi was.", "For tests.");
    p1_ = d.require<out::dpi::P1>("Per eye.");
    p4_ = d.require<out::dpi::P4>("Per eye.");
  }
  bool read(const SampleBlock& s, int group, int k, std::vector<double>& x, double& quality) const override {
    const int view = tracked_view(s, group);
    if (view < 0) return false;
    if (k == 0) {
      const auto p = s.get(p1_, view);
      if (!good(p, quality)) return false;
      x.push_back(p->p1.x);
      x.push_back(p->p1.y);
      return true;
    }
    const auto p = s.get(p4_, view);
    if (!good(p, quality)) return false;
    x.push_back(p->p4.x);
    x.push_back(p->p4.y);
    return true;
  }

 private:
  In<out::dpi::P1> p1_;
  In<out::dpi::P4> p4_;
};

}  // namespace

TEST_CASE("dpi on rendered eyes: the eye model with P1 and P4 against the regression it replaced (DPI-SPEC 9)",
          "[rendered]") {
  // The same grid (9 targets at ±8°) for each, then where the eyes look between the targets and
  // beyond them: each one's error against where the rendered eyes look.
  static const bool registered = [] {
    CalibrationRegistry::instance().add(
        {"test.dpi_regression", "For tests.", [] { return std::make_unique<DpiRegression>(); }});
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
    if (plugin != "gaze.dpi") t.commands().invoke("calibration.set", {{"steps", Json::array({plugin})}});
    INFO(Json(t.plugin_problems()).dump());
    REQUIRE(t.plugin_problems().empty());
    set(t, "calibration." + plugin + ".settle", 0.3);
    set(t, "calibration." + plugin + ".collect", 0.3);
    set(t, "source.rendered.frame_rate", 30.0);  // half the profile's: half the rendering, 9 frames a target
    if (plugin == "gaze.dpi") {
      set(t, "calibration.gaze.dpi.amplitude", 8.0);  // as the regression's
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
          const auto gaze = s->read<out::GazeAngles>(eye);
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
  const Errors model = errors_of("gaze.dpi");
  const Errors regression = errors_of("test.dpi_regression");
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
  // beyond it, the sphere extrapolates better (0.21° against 0.26°).
  CHECK(worst(model.inside) < worst(regression.inside) + 0.05);
  CHECK(worst(model.inside) < 0.3);
}
