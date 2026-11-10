// The dpi plugin on the rendered eyes' DPI setup (plugins/rendered): ray-traced eyes seen by a DPI
// camera, with P1 to P4 from the cornea and the lens, and their exact positions. Built only with the
// rendered plugin.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <vector>


#include "dpi.hpp"
#include "openiris/calibration.hpp"
#include "openiris/clock.hpp"
#include "openiris/outputs.hpp"
#include "openiris/source.hpp"
#include "openiris/tracker.hpp"
#include "rendered_eye.hpp"

using namespace oi;

namespace {

/// The rendered DPI setup, as the profile "Rendered eyes, DPI" has it (the region and the exposure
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

struct Rendered {
  FramePool pool{1, 640, 480};
  FrameRef frame;
  void render(const RenderedEyeParams& p, int camera, const RenderedEyeState& s, std::uint64_t seed) {
    frame.reset();
    frame = pool.acquire();
    const Rect roi = rendered_roi(p, camera);
    Frame& f = *frame.writable();
    f.resize(roi.width, roi.height);
    f.mutable_info().roi = roi;
    render_rendered_eye(f, p, camera, s, roi, seed);
  }
};

}  // namespace

TEST_CASE("dpi on rendered eyes: P1's rough search isn't pulled away by a saturated P4", "[rendered]") {
  // At full brightness P4 (and P3) saturate as P1 does. The centroid of every bright pixel (Ryan's
  // rule) then lands between them and the square misses P1; the largest bright region is P1.
  RenderedEyeParams p = dpi_setup();
  for (auto& c : p.cameras) c.roi = Rect{116, 80, 432, 288};
  Rendered r;
  dpi::Workspace w;
  dpi::P1Params pp;
  pp.threshold = 240;
  pp.search_radius = 110;
  pp.roi_radius = 15;
  pp.min_diameter = 2;
  pp.blur = 1;
  int all_missed = 0, largest_missed = 0, n = 0;
  for (int k = 0; k < 20; ++k) {
    const double t = 0.03 * k;
    const RenderedEyeState s = rendered_eye_state(Eye::Left, t, p);
    const RenderedEyeTruth truth = rendered_eye_truth(p, 0, s);
    const PurkinjeImage& t1 = truth.purkinje[0][0];
    const PurkinjeImage& t3 = truth.purkinje[0][2];
    const PurkinjeImage& t4 = truth.purkinje[0][3];
    // Frames with P4 saturated inside the search circle and P3 outside it: P3 can be larger than
    // P1 at this brightness, which no rule based on brightness tells apart (the profile darkens
    // the image so that only P1 saturates).
    if (!t1.visible || !t4.visible) continue;
    if (std::hypot(t4.x - truth.pupil_x, t4.y - truth.pupil_y) > 100) continue;
    if (t3.visible && std::hypot(t3.x - truth.pupil_x, t3.y - truth.pupil_y) < 115) continue;
    r.render(p, 0, s, static_cast<std::uint64_t>(k + 1));
    const EyeImage image{r.frame.get(), Eye::Left, {}, {}};
    const Point around{truth.pupil_x, truth.pupil_y};
    auto missed = [&](bool largest) {
      pp.largest = largest;
      const dpi::Spot spot = dpi::find_p1(image, around, pp, w);
      return !spot.good() || std::hypot(spot.x - t1.x, spot.y - t1.y) > 0.5;
    };
    all_missed += missed(false);
    largest_missed += missed(true);
    ++n;
  }
  INFO(n << " frames: missed with all " << all_missed << ", with largest " << largest_missed);
  REQUIRE(n >= 5);
  CHECK(all_missed > 0);  // the problem is real
  CHECK(largest_missed == 0);
}

TEST_CASE("dpi on rendered eyes: the tracker with its profile follows P1 and P4", "[rendered]") {
  Tracker t;
  REQUIRE(t.load_profile("Rendered eyes, DPI").empty());
  REQUIRE(t.plugin_problems().empty());
  t.commands().invoke("tracking.start");
  const double start = now();
  while (t.stats().live_processed < 20 && now() - start < 60) sleep_until(now() + 0.05);
  REQUIRE(t.stats().live_processed >= 20);
  REQUIRE(SourceRegistry::instance().plugin_of("rendered") == "rendered");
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

TEST_CASE("dpi on rendered eyes: gaze.dpi calibrates on targets, and gaze is where the eyes look", "[rendered]") {
  Tracker t;
  REQUIRE(t.load_profile("Rendered eyes, DPI").empty());
  // Short phases: the rendered subject gets to a target in 0.15 s.
  t.commands().invoke("settings.set", {{"path", "calibration.gaze.dpi.settle"}, {"value", 0.35}});
  t.commands().invoke("settings.set", {{"path", "calibration.gaze.dpi.collect"}, {"value", 0.3}});
  t.commands().invoke("tracking.start");
  double start = now();
  while (t.stats().live_processed < 20 && now() - start < 60) sleep_until(now() + 0.05);
  REQUIRE(t.stats().live_processed >= 20);
  t.commands().invoke("calibration.start", {{"plugin", "gaze.dpi"}, {"procedure", "grid"}});
  start = now();
  while (t.calibration_status()["active"] == true && now() - start < 90) sleep_until(now() + 0.1);
  const nlohmann::json result = t.calibration_status()["result"];
  INFO(result.dump());
  REQUIRE(result["ok"] == true);
  const auto model = t.models().get("dpi/model/gaze");
  REQUIRE(model);
  double fit_error = 0;
  for (const char* eye : {"left", "right"}) fit_error = std::max(fit_error, model->quality["error_deg"][eye].get<double>());
  CHECK(fit_error < 0.1);
  // New places to look, between the targets (±8°): gaze is where the eyes look.
  double worst = 0;
  for (const auto [h, v] : {std::pair{4.0, -3.0}, {-5.0, 2.0}, {1.5, 6.0}}) {
    t.source()->show_target(true, h, v);
    sleep_until(now() + 0.5);
    const auto s = t.latest_sample();
    REQUIRE(s);
    for (const Eye eye : kEyes) {
      INFO(to_string(eye) << " eye, target " << h << ", " << v);
      const auto gaze = s->read<out::GazeAngles>(eye);
      REQUIRE(gaze.good());
      const double err = std::hypot(gaze->h - h, gaze->v - v);
      INFO("gaze " << gaze->h << ", " << gaze->v << ": " << err << " deg off");
      CHECK(err < 0.4);  // a quadratic on 9 targets, between them: about 0.2° measured
      worst = std::max(worst, err);
    }
  }
  t.source()->show_target(false, 0, 0);
  t.commands().invoke("tracking.stop");
  WARN("rendered DPI eyes calibrated with gaze.dpi: fit error " << fit_error << " deg at the targets, within " << worst
                                                                  << " deg elsewhere");
}
