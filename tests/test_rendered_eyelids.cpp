// The eyelids for infrared cameras (PLUGINS-SPEC 24) against the rendered eyes' truth: the lids'
// margins at the pupil's column and the eye's corners, with ordinary lashes and with mascara.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "openiris/clock.hpp"
#include "openiris/eye_model.hpp"
#include "openiris/tracker.hpp"
#include "openiris/rendered_eye.hpp"

using namespace oi;

namespace {

double median(std::vector<double> v) {
  if (v.empty()) return kNaN;
  std::nth_element(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(v.size() / 2), v.end());
  return v[v.size() / 2];
}

}  // namespace

TEST_CASE("rendered eyes: the eye's corners, where the lids meet, either side of the pupil", "[rendered]") {
  const RenderedEyeParams p;
  for (const Eye eye : kEyes) {
    const RenderedEyeTruth t = rendered_eye_truth(p, eye == Eye::Left ? 0 : 1, rendered_eye_looking(eye, 0, 0, 0, p));
    INFO(to_string(eye) << " eye");
    REQUIRE(std::isfinite(t.corner_temporal_x));
    REQUIRE(std::isfinite(t.corner_nasal_x));
    // Either side of the pupil, and the margins above and below it.
    CHECK((t.corner_temporal_x - t.pupil_x) * (t.corner_nasal_x - t.pupil_x) < 0);
    CHECK(t.upper_lid_y < t.pupil_y);
    CHECK(t.lower_lid_y > t.pupil_y);
  }
}

TEST_CASE("rendered eyes: eyelids.edges finds the lids against the truth, with lashes and with mascara", "[rendered]") {
  for (const bool mascara : {false, true}) {
    INFO((mascara ? "mascara" : "ordinary lashes"));
    Tracker t;
    REQUIRE(t.load_profile("Realistic synthetic eyes, one camera per eye").empty());
    t.settings().set("source.rendered.mascara", mascara);
    // The whole sensor: the profile's window cuts the upper lid off.
    for (int c = 0; c < 2; ++c) {
      const std::string roi = "source.rendered.camera" + std::to_string(c) + ".roi.";
      t.settings().set(roi + "x", std::int64_t{0});
      t.settings().set(roi + "y", std::int64_t{0});
      t.settings().set(roi + "width", std::int64_t{0});
      t.settings().set(roi + "height", std::int64_t{0});
    }
    t.add_step("eyelids.edges");
    REQUIRE(t.plugin_problems().empty());
    // As fast as possible, not in real time: every frame is rendered and tracked, so the step sees
    // the frames one after another however busy the computer is. In real time a busy computer
    // skips frames, and the latest sample can stay the same one for a while: one frame would then
    // count as many. A frame's time is its own (its number over the rate), and the truth is taken
    // at it, so the pace doesn't change what's checked.
    t.commands().invoke("tracking.start", {{"pacing", "as_fast_as_possible"}});
    // 60 frames first, however slowly they come: it fails only when they stop for 30 s.
    std::uint64_t seen = t.stats().live_processed;
    double grew = now();
    while (seen < 60) {
      REQUIRE(now() - grew < 30.0);
      sleep_until(now() + 0.01);
      if (const std::uint64_t c = t.stats().live_processed; c != seen) {
        seen = c;
        grew = now();
      }
    }
    RenderedEyeParams p;  // the truth: the profile changes only the frame rate and the ROIs
    p.mascara = mascara;
    std::vector<double> upper_err, lower_err;  // signed: + below the truth
    double iris = kNaN;
    int open = 0;
    std::optional<std::uint64_t> last;  // the last sample counted: 20 different ones
    grew = now();
    for (int k = 0; k < 20; ++k) {
      auto s = t.latest_sample();
      REQUIRE(s);
      while (last && s->info.sequence == *last) {
        REQUIRE(now() - grew < 30.0);
        sleep_until(now() + 0.01);
        s = t.latest_sample();
        REQUIRE(s);
      }
      last = s->info.sequence;
      grew = now();
      for (const Eye eye : kEyes) {
        const int view = s->layout().view_of(eye);
        REQUIRE(view >= 0);
        const ViewInfo& vi = s->info.views[static_cast<std::size_t>(view)];
        const RenderedEyeTruth truth = rendered_eye_truth(p, vi.camera, eye, rendered_eye_state(eye, vi.hw_timestamp, p));
        if (!(truth.lower_lid_y - truth.upper_lid_y > 0.5 * truth.iris_diameter)) continue;  // a blink
        ++open;
        const auto o = s->read<out::EyelidsOpening>(eye);
        if (!o) continue;
        if (std::isfinite(o->upper)) upper_err.push_back(o->upper - truth.upper_lid_y);
        if (std::isfinite(o->lower)) lower_err.push_back(o->lower - truth.lower_lid_y);
        iris = truth.iris_diameter;
      }
      sleep_until(now() + 0.1);
    }
    t.commands().invoke("tracking.stop");
    REQUIRE(open >= 20);
    const double found_up = static_cast<double>(upper_err.size()) / open;
    const double found_lo = static_cast<double>(lower_err.size()) / open;
    auto absolute = [](std::vector<double> v) {
      for (auto& x : v) x = std::abs(x);
      return v;
    };
    const double up = median(absolute(upper_err)), lo = median(absolute(lower_err));
    WARN((mascara ? "mascara" : "ordinary lashes")
         << ": upper lid found in " << found_up * 100 << " % of open eyes, " << up << " px from the truth (median; "
         << median(upper_err) << " signed, + below); lower lid " << found_lo * 100 << " %, " << lo << " px ("
         << median(lower_err) << " signed); the iris " << iris << " px across");
    CHECK(found_up >= 0.9);
    CHECK(found_lo >= 0.8);
    // Within 2.5 % of the iris's diameter (0.3 mm) in the median; with mascara's thick lashes over the
    // margin, 3.5 % (measured: 1.4 to 2.2 px and 3 to 4 px, the upper lid 5 to 6 px with mascara).
    const double bar = (mascara ? 0.035 : 0.025) * iris;
    CHECK(up < bar);
    CHECK(lo < bar);
  }
}

TEST_CASE("rendered eyes: eyelids.edges on the eye model: the corners found, the lids through them, in degrees",
          "[rendered]") {
  Tracker t;
  REQUIRE(t.load_profile("Realistic synthetic eyes, one camera per eye").empty());
  auto& set = t.settings();
  for (int c = 0; c < 2; ++c) {
    const std::string roi = "source.rendered.camera" + std::to_string(c) + ".roi.";
    for (const char* k : {"x", "y", "width", "height"}) set.set(roi + k, std::int64_t{0});  // the whole sensor
    t.commands().invoke("rig.reset", {{"camera", c}});  // the rig the eyes are rendered with
  }
  t.add_step("eyelids.edges");
  t.commands().invoke("calibration.set", {{"plugins", Json::array({"gaze.eye_model"})}});
  INFO(Json(t.plugin_problems()).dump());
  REQUIRE(t.plugin_problems().empty());
  // As fast as possible: every frame tracked, the frames' own times (see the test above).
  t.commands().invoke("tracking.start", {{"pacing", "as_fast_as_possible"}});
  // Waits until `done`, failing only when the frames stop coming for 30 s.
  auto wait_for = [&](const std::function<bool()>& done) {
    std::uint64_t seen = t.stats().live_processed;
    double grew = now();
    while (!done()) {
      if (now() - grew > 30.0) return false;
      sleep_until(now() + 0.01);
      if (const std::uint64_t c = t.stats().live_processed; c != seen) {
        seen = c;
        grew = now();
      }
    }
    return true;
  };
  REQUIRE(wait_for([&] { return t.stats().live_processed >= 20; }));

  RenderedEyeParams p;  // the truth: the profile changes only the frame rate and the ROIs
  // Each eye against the truth on 20 different samples: the corners, the lids at the pupil's column,
  // and on the eye model each lid's elevation.
  struct Errors {
    std::vector<double> inner, outer, upper, lower, upper_deg, lower_deg;
    std::array<std::vector<double>, 2> inner_x;  // each eye's inner corner, x: does it move?
    double iris = kNaN;
  };
  auto measure = [&] {
    Errors e;
    std::optional<std::uint64_t> last;
    for (int k = 0; k < 20; ++k) {
      auto s = t.latest_sample();
      REQUIRE(wait_for([&] {
        s = t.latest_sample();
        return s && (!last || s->info.sequence != *last);
      }));
      last = s->info.sequence;
      for (const Eye eye : kEyes) {
        const int view = s->layout().view_of(eye);
        REQUIRE(view >= 0);
        const ViewInfo& vi = s->info.views[static_cast<std::size_t>(view)];
        const RenderedEyeTruth truth = rendered_eye_truth(p, vi.camera, eye, rendered_eye_state(eye, vi.hw_timestamp, p));
        e.iris = truth.iris_diameter;
        if (const auto lm = s->read<out::EyelidsLandmarks>(eye); lm) {
          e.inner_x[static_cast<std::size_t>(index(eye))].push_back(lm->inner_corner.x);
          e.inner.push_back(std::hypot(lm->inner_corner.x - truth.corner_nasal_x, lm->inner_corner.y - truth.corner_nasal_y));
          e.outer.push_back(
              std::hypot(lm->outer_corner.x - truth.corner_temporal_x, lm->outer_corner.y - truth.corner_temporal_y));
        }
        if (!(truth.lower_lid_y - truth.upper_lid_y > 0.5 * truth.iris_diameter)) continue;  // a blink
        const auto o = s->read<out::EyelidsOpening>(eye);
        if (!o) continue;
        if (std::isfinite(o->upper)) e.upper.push_back(std::abs(o->upper - truth.upper_lid_y));
        if (std::isfinite(o->lower)) e.lower.push_back(std::abs(o->lower - truth.lower_lid_y));
        if (std::isfinite(o->upper_deg)) e.upper_deg.push_back(o->upper_deg - truth.upper_lid_deg);
        if (std::isfinite(o->lower_deg)) e.lower_deg.push_back(o->lower_deg - truth.lower_lid_deg);
      }
      sleep_until(now() + 0.05);
    }
    return e;
  };

  // Without the model first, for comparison: the corners held where the free arches met.
  auto corners_held = [&] {
    const auto s = t.latest_sample();
    if (!s) return false;
    for (const Eye eye : kEyes) {
      if (!s->read<out::EyelidsLandmarks>(eye)) return false;
    }
    return true;
  };
  REQUIRE(wait_for(corners_held));
  const Errors free = measure();

  // The eye model placed where the truth puts the globe (the rig's camera, typical kappa).
  t.commands().invoke("calibration.start", {{"plugin", "gaze.eye_model"}, {"procedure", "by_hand"}});
  REQUIRE(t.commands().invoke("calibration.placing")["images"].size() == 2);
  Json placed = Json::object();
  for (const Eye eye : kEyes) {
    const RenderedEyeTruth c = rendered_eye_truth(p, index(eye), eye, rendered_eye_looking(eye, 0, 0, 0, p));
    placed[to_string(eye)] = {{"center", {c.center_x, c.center_y}},
                              {"mm_per_px", c.mm_per_px},
                              {"shape", eye_shape_json(EyeShape{})},
                              {"kappa_deg", {eye == Eye::Left ? 5.0 : -5.0, 0.0}}};
  }
  t.commands().invoke("calibration.place", {{"placed", placed}});
  INFO(t.calibration_status().dump());
  REQUIRE(t.calibration_status()["result"]["ok"] == true);

  // The corners found over the first seconds: then each lid comes in degrees. How long, in the frames'
  // own time.
  auto frame_time = [&] {
    const auto s = t.latest_sample();
    return s ? s->info.views[0].hw_timestamp : kNaN;
  };
  const double placed_at = frame_time();
  auto on_model = [&] {
    const auto s = t.latest_sample();
    if (!s) return false;
    for (const Eye eye : kEyes) {
      const auto o = s->read<out::EyelidsOpening>(eye);
      if (!o || !std::isfinite(o->upper_deg)) return false;
    }
    return true;
  };
  REQUIRE(wait_for(on_model));
  const double found_after = frame_time() - placed_at;
  const Errors globe = measure();

  // Then the corners moved by hand to where the truth puts them (decision 1), with the same globe.
  t.commands().invoke("calibration.start", {{"plugin", "gaze.eye_model"}, {"procedure", "by_hand"}});
  const Json offered = t.commands().invoke("calibration.placing");
  for (const Eye eye : kEyes) {
    INFO(offered.dump());
    CHECK(offered["placing"]["eyes"][to_string(eye)].contains("corners"));  // the step's, to start from
    const RenderedEyeTruth c = rendered_eye_truth(p, index(eye), eye, rendered_eye_looking(eye, 0, 0, 0, p));
    placed[to_string(eye)]["corners"] = {{"inner", {c.corner_nasal_x, c.corner_nasal_y}},
                                         {"outer", {c.corner_temporal_x, c.corner_temporal_y}}};
  }
  t.commands().invoke("calibration.place", {{"placed", placed}});
  REQUIRE(t.calibration_status()["result"]["ok"] == true);
  // Each lid's fullness found again over the first seconds (decision 8): 3 s of frames.
  const double placed_again = frame_time();
  REQUIRE(wait_for([&] { return frame_time() - placed_again >= 3.0; }));
  const Errors by_hand = measure();
  t.commands().invoke("tracking.stop");

  auto absolute = [](std::vector<double> v) {
    for (auto& x : v) x = std::abs(x);
    return v;
  };
  auto spread = [](std::vector<double> v) {  // how much an error changes from sample to sample: its IQR
    if (v.size() < 4) return kNaN;
    std::sort(v.begin(), v.end());
    return v[v.size() * 3 / 4] - v[v.size() / 4];
  };
  const double iris = globe.iris;
  WARN("the corners from the truth (median, and their IQR over 20 samples), the iris "
       << iris << " px across: free arches, inner " << median(free.inner) << " px (" << spread(free.inner) << "), outer "
       << median(free.outer) << " px (" << spread(free.outer) << "); on the eye model (found " << found_after
       << " s of frames after placing), inner " << median(globe.inner) << " px (" << spread(globe.inner) << "), outer "
       << median(globe.outer) << " px (" << spread(globe.outer) << ")");
  WARN("at the pupil's column: free arches, upper lid " << median(free.upper) << " px, lower " << median(free.lower)
                                                        << " px; on the eye model, upper " << median(globe.upper)
                                                        << " px, lower " << median(globe.lower)
                                                        << " px; each lid's elevation, upper " << median(globe.upper_deg)
                                                        << "° (signed), lower " << median(globe.lower_deg) << "°");
  WARN("the corners placed by hand at the truth: inner " << median(by_hand.inner) << " px, outer "
                                                        << median(by_hand.outer) << " px; at the pupil's column, upper lid "
                                                        << median(by_hand.upper) << " px, lower " << median(by_hand.lower)
                                                        << " px; each lid's elevation, upper " << median(by_hand.upper_deg)
                                                        << "° (signed), lower " << median(by_hand.lower_deg) << "°");
  REQUIRE(globe.inner.size() >= 20);
  REQUIRE(globe.upper.size() >= 10);
  REQUIRE(by_hand.upper.size() >= 10);
  // Measured 2026-11-20, through the camera's lens (PLUGINS-SPEC 24.10, 8.5.3): the corners the step
  // finds are 0.1 to 0.3 iris diameters from the truth, from run to run (the columns see the lids'
  // middles), closer than the free arches' and fixed; the lids at the pupil's column within 2.5 % of
  // the iris. With those corners the lids' sphere goes to its bound (16.1 mm, the rendered lids'
  // 13.8: the arches near the pupil don't pin it), so each lid's elevation is 5 to 6° low (3.5 to 4°
  // seen orthographically, which put the sphere there too). Placed by hand at the truth, the corners
  // stay there exactly, the lids within 5 % and their elevation within 1.5°.
  CHECK(median(globe.inner) < 0.45 * iris);
  CHECK(median(globe.outer) < 0.45 * iris);
  CHECK(median(globe.inner) < median(free.inner));
  CHECK(median(globe.outer) < median(free.outer));
  for (const auto& xs : globe.inner_x) {  // fixed on the head: the same in every sample
    REQUIRE(!xs.empty());
    CHECK(*std::max_element(xs.begin(), xs.end()) - *std::min_element(xs.begin(), xs.end()) < 1e-6);
  }
  CHECK(median(globe.upper) < 0.025 * iris);
  CHECK(median(globe.lower) < 0.025 * iris);
  CHECK(median(absolute(globe.upper_deg)) < 7.0);
  CHECK(median(absolute(globe.lower_deg)) < 7.0);
  CHECK(median(by_hand.inner) < 1.0);
  CHECK(median(by_hand.outer) < 1.0);
  CHECK(median(by_hand.upper) < 0.05 * iris);
  CHECK(median(by_hand.lower) < 0.05 * iris);
  CHECK(median(absolute(by_hand.upper_deg)) < 2.0);
  CHECK(median(absolute(by_hand.lower_deg)) < 2.0);
}
