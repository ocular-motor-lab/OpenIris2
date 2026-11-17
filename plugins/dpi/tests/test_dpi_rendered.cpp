// The dpi plugin on the rendered eyes' DPI setup (the core's, RENDERED-EYE-SPEC): ray-traced eyes
// seen by a DPI camera, with P1 to P4 from the cornea and the lens, and their exact positions.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "dpi.hpp"

#include "openiris/calibration.hpp"
#include "openiris/clock.hpp"
#include "openiris/outputs.hpp"
#include "dpi/outputs.hpp"  // the plugin's own outputs (PLUGINS-SPEC 18.10)
#include "openiris/source.hpp"
#include "openiris/tracker.hpp"
#include "openiris/rendered_eye.hpp"

using namespace oi;

namespace {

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
/// was rendered (as plugins/rendered/tests does it).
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
/// looked at it for 0.3 s (30 frames at 100 Hz). The rendered eyes turn to a target 0.15 s after
/// it appears, and a frame's time (hw_timestamp) counts from when the source started, no earlier
/// than `started` (now() before tracking.start). A wait on the frames, not on the clock: a busy
/// computer renders and tracks them late.
bool look_at(Tracker& t, double started, double h, double v) {
  t.source()->show_target(true, h, v, kFarAway);
  const double from = now() - started + 0.15 + 0.3;
  return wait_for([&] {
    const auto s = t.latest_sample();
    return s && s->info.hw_timestamp >= from;
  }, 60.0);
}

}  // namespace

TEST_CASE("dpi on rendered eyes: the tracker with its profile follows P1 and P4", "[rendered]") {
  Tracker t;
  REQUIRE(t.load_profile("Synthetic DPI rig (realistic)").empty());
  REQUIRE(t.plugin_problems().empty());
  t.commands().invoke("tracking.start");
  const double start = now();
  while (t.stats().live_processed < 20 && now() - start < 60) sleep_until(now() + 0.05);
  REQUIRE(t.stats().live_processed >= 20);
  REQUIRE(SourceRegistry::instance().plugin_of("rendered") == "core");
  const RenderedEyeParams p = dpi_setup();
  int compared = 0;
  double worst_pupil = 0, worst1 = 0, worst4 = 0;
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
      ++compared;
    }
    sleep_until(now() + 0.07);
  }
  t.commands().invoke("tracking.stop");
  REQUIRE(compared >= 12);
  WARN("rendered DPI eyes, tracked with their profile: pupil within " << worst_pupil << " px, P1 within " << worst1
                                                                       << " px, P4 within " << worst4 << " px of the truth");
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
  const double started = now();
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 20; }, 60.0));
  t.commands().invoke("calibration.start", {{"plugin", "gaze.dpi"}, {"procedure", "grid"}});
  REQUIRE(wait_for([&] { return t.calibration_status()["active"] == false; }, 120.0));
  const Json result = t.calibration_status()["result"];
  INFO(result.dump());
  REQUIRE(result["ok"] == true);
  WARN("gaze.dpi on rendered eyes: " << result["message"].get<std::string>());
  const auto model = t.models().get("dpi/model/gaze");
  REQUIRE(model);
  for (const char* eye : {"left", "right"}) {
    INFO(eye << " eye: " << model->quality.dump());
    CHECK(model->quality[std::string(eye) + "_left_out_deg"].get<double>() < 0.3);
  }
  REQUIRE(look_at(t, started, 4.0, -3.0));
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

TEST_CASE("dpi: an average eye's P4 - P1 is Le Grand's, as the rendered eyes trace it (PLUGINS-SPEC 8.8)", "[rendered]") {
  // gaze.dpi's map before a grid turns P4 - P1 on a sphere of kP4P1AverageRadiusMm: the slope of
  // P4 - P1 per degree in the rendered eye, at its pixel size, over ±6°.
  const RenderedEyeParams p = dpi_setup();
  constexpr double kRad = 3.14159265358979323846 / 180.0;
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
      const double radius = mm_per_deg / kRad;
      INFO("camera " << cam << (axis == 0 ? " horizontal" : " vertical") << ": " << radius << " mm");
      CHECK(std::abs(radius - dpi::kP4P1AverageRadiusMm) < 0.03 * dpi::kP4P1AverageRadiusMm);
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
  const double started = now();
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 20; }, 60.0));
  t.commands().invoke("calibration.start", {{"plugin", "gaze.dpi"}, {"procedure", "one_point"}});
  REQUIRE(wait_for([&] { return t.calibration_status()["active"] == false; }, 60.0));
  const Json result = t.calibration_status()["result"];
  INFO(result.dump());
  REQUIRE(result["ok"] == true);
  const auto model = t.models().get("dpi/model/gaze");
  REQUIRE(model);
  CHECK(model->values["default"] == true);
  for (const auto& [h, v] : std::vector<std::pair<double, double>>{{4.0, -3.0}, {-5.0, 4.0}}) {
    REQUIRE(look_at(t, started, h, v));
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
  int on_skin = 0, on_edge = 0, p4_near_edge = 0, frames = 0;
  double worst_p1 = 0, worst_p4 = 0;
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

    // The pupil as a step without an ellipse gives it: a circle as large.
    Ellipse pupil;
    pupil.center = {truth.pupil_x, truth.pupil_y};
    pupil.major = pupil.minor = 2.0 * std::sqrt(truth.pupil_area / 3.14159265358979323846);
    pupil.angle = 0;
    const double p4_inside = 0.5 * pupil.major - std::hypot(t4.x - pupil.center.x, t4.y - pupil.center.y);
    INFO("pupil at " << pupil.center.x << ", " << pupil.center.y << ", radius " << 0.5 * pupil.major << "; P4 "
                     << p4_inside << " px inside its edge");
    // P4 near the pupil's edge may be left out (its smoothed spot joins the edge), never misplaced.
    const dpi::Spot p4 = dpi::find_p4(image, pupil, {p1.x, p1.y}, p4p, w);
    if (p4_inside > 6) REQUIRE(p4.good());
    if (p4.good()) {
      worst_p4 = std::max(worst_p4, std::hypot(p4.x - t4.x, p4.y - t4.y));
    } else {
      ++p4_near_edge;
    }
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
                             << on_edge << "; P4 left out near the pupil's edge on " << p4_near_edge);
  REQUIRE(frames >= 16);
  CHECK(on_edge > 0);
  CHECK(on_skin > 0);
  CHECK(worst_p1 < 1.0);
  CHECK(worst_p4 < 0.5);
}
