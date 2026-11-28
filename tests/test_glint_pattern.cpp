// The lights' glints found together: the model's arrangement laid on the spots found (glint_pattern.hpp).
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <map>
#include <set>
#include <vector>

#include "openiris/clock.hpp"
#include "openiris/glint_pattern.hpp"
#include "openiris/glint_search.hpp"
#include "openiris/rendered_eye.hpp"
#include "openiris/rig.hpp"
#include "openiris/tracker.hpp"

using namespace oi;
using Catch::Matchers::WithinAbs;

namespace {
PatternSpot spot(double x, double y, double light = 100.0) { return {.at = {x, y}, .light = light}; }
}  // namespace

TEST_CASE("one light: its glint is the spot nearest where the model has it, within the gate; the center is that glint") {
  const std::vector<Point> predicted = {{100.0, 80.0}};
  // A brighter spot farther off does not win; one beyond the gate is not the light's.
  const std::vector<PatternSpot> spots = {spot(130.0, 90.0, 900.0), spot(103.0, 82.0), spot(140.0, 140.0)};
  const PatternMatch m = match_pattern(predicted, spots, 20.0);
  REQUIRE(m.matched == 1);
  CHECK(m.spot_of_light[0] == 1);
  CHECK_THAT(m.center.x, WithinAbs(103.0, 1e-9));
  CHECK_THAT(m.center.y, WithinAbs(82.0, 1e-9));
  // Only spots beyond the gate: none, and no center.
  const PatternMatch none = match_pattern(predicted, std::vector<PatternSpot>{spot(160.0, 80.0), spot(100.0, 140.0)}, 20.0);
  CHECK(none.matched == 0);
  CHECK(std::isnan(none.center.x));
  // No spots, no gate: none.
  CHECK(match_pattern(predicted, {}, 20.0).matched == 0);
  CHECK(match_pattern(predicted, spots, 0.0).matched == 0);
}

TEST_CASE("several lights: the pattern as a whole may be shifted from the model's, and a spot that does not fit it is left out") {
  // Four lights in a square 40 px across, the model's places.
  const std::vector<Point> predicted = {{100.0, 100.0}, {140.0, 100.0}, {140.0, 140.0}, {100.0, 140.0}};
  // The eye is 18 px right and 11 px down of where the model has it (a head that moved), the spots in another order, and a decoy where the zero shift would
  // put light 0's neighbor.
  std::vector<PatternSpot> spots = {spot(158.5, 151.0), spot(118.0, 111.0), spot(118.5, 150.5), spot(158.0, 110.5), spot(140.0, 100.0, 50.0)};
  const PatternMatch m = match_pattern(predicted, spots, 25.0);
  REQUIRE(m.matched == 4);
  CHECK(m.spot_of_light[0] == 1);
  CHECK(m.spot_of_light[1] == 3);
  CHECK(m.spot_of_light[2] == 0);
  CHECK(m.spot_of_light[3] == 2);
  // The decoy is nobody's; the shift is about what moved it (the prior pulls it a little toward none).
  CHECK(m.shift.x > 14.0);
  CHECK(m.shift.x < 18.5);
  CHECK(m.shift.y > 8.5);
  CHECK_THAT(m.center.x, WithinAbs((158.5 + 118.0 + 118.5 + 158.0) / 4, 1e-9));
  CHECK_THAT(m.center.y, WithinAbs((151.0 + 111.0 + 150.5 + 110.5) / 4, 1e-9));
}

TEST_CASE("several lights: one without a glint (hidden, beyond the cornea) leaves the others' center; a lone spot far from the model's place is not taken") {
  const std::vector<Point> predicted = {{100.0, 100.0}, {140.0, 100.0}, {kNaN, kNaN}, {100.0, 140.0}};  // light 2: the model has no place for it
  const std::vector<PatternSpot> spots = {spot(101.0, 100.5), spot(141.0, 100.0), spot(250.0, 250.0)};   // light 3's is not there; a far spot
  const PatternMatch m = match_pattern(predicted, spots, 15.0);
  REQUIRE(m.matched == 2);
  CHECK(m.spot_of_light[0] == 0);
  CHECK(m.spot_of_light[1] == 1);
  CHECK(m.spot_of_light[2] == -1);
  CHECK(m.spot_of_light[3] == -1);
  CHECK_THAT(m.center.x, WithinAbs(121.0, 1e-9));
  // The shift stays near none: nothing says the pattern moved.
  CHECK(std::hypot(m.shift.x, m.shift.y) < 1.0);
}

TEST_CASE("a spot serves one light, and a light takes one spot") {
  const std::vector<Point> predicted = {{100.0, 100.0}, {108.0, 100.0}};
  // One spot between them: it is the nearer light's, the other has none.
  const PatternMatch m = match_pattern(predicted, std::vector<PatternSpot>{spot(101.0, 100.0)}, 20.0);
  REQUIRE(m.matched == 1);
  CHECK(m.spot_of_light[0] == 0);
  CHECK(m.spot_of_light[1] == -1);
}

namespace {
bool wait_until(const std::function<bool()>& done, double seconds) {
  const double end = now() + seconds;
  while (now() < end) {
    if (done()) return true;
    sleep_until(now() + 0.01);
  }
  return done();
}
}  // namespace

TEST_CASE("the glint stage on rendered eyes with several lights: the model's pattern laid on the spots, each glint labeled with its light, the center their mean", "[rendered]") {
  // The profile's own lights: each eye's LED and the other eye's (the rig lists both for each camera; the other's makes no glint on this eye). The model places
  // both; the pattern is laid on the spots, and the light that has none is left without.
  for (const char* lights : {"the profile's"}) {
    INFO("lights: " << lights);
    Tracker t;
    REQUIRE(t.load_profile("Realistic synthetic eyes, one camera per eye").empty());
    t.commands().invoke("settings.set", {{"path", "pipeline.glints.blob.search"}, {"value", "model"}});
    t.commands().invoke("tracking.start", {{"pacing", "as_fast_as_possible"}});
    REQUIRE(wait_until([&] { return t.stats().live_processed > 60; }, 60.0));
    auto* source = dynamic_cast<RenderedEyeSource*>(t.source());
    REQUIRE(source);
    const RenderedEyeParams p = source->params();
    // Which of the rig's lights reach each eye (its beam holds the eye): the others are not looked for, and an eye has columns for these only, numbered as the lights are.
    const auto rig = t.settings().snapshot()->rig_ptr();
    REQUIRE(rig);
    const std::array<std::vector<int>, kEyeCount> reach = {lights_reaching(rig->shared.lights, 0), lights_reaching(rig->shared.lights, 1)};
    REQUIRE(rig->shared.lights.size() == 2);
    CHECK(reach[0] == std::vector<int>{0});  // each eye's own LED: the other's is outside its beam
    CHECK(reach[1] == std::vector<int>{1});
    t.commands().invoke("recording.outputs", {{"outputs", {"oi/glints"}}});
    const Json columns = t.commands().invoke("recording.columns", Json::object())["columns"];
    const auto has_name = [&](const std::string& name) { return std::find(columns.begin(), columns.end(), name) != columns.end(); };
    CHECK(has_name("left_glints_1_position_x"));
    CHECK(has_name("left_glints_1_size"));
    CHECK_FALSE(has_name("left_glints_2_position_x"));  // light 2 doesn't reach the left eye
    CHECK(has_name("right_glints_2_position_x"));       // the right eye's first column is light 2
    CHECK_FALSE(has_name("right_glints_1_position_x"));
    // Which of the renderer's LEDs a rig light is, for each eye: the rig's order is its own (a camera's lights are the goggles' both, the other eye's first for
    // one of them), so a label is right when it is always the same LED's real glint.
    std::map<std::pair<int, int>, std::map<int, int>> led_of;  // (eye, source) -> LED -> frames
    int frames = 0, with_labels = 0, not_a_glint = 0, twice = 0;
    double worst_center = 0;
    std::uint64_t last = 0;
    for (int snap = 0; snap < 60; ++snap) {
      const std::uint64_t at = t.stats().live_processed;
      REQUIRE(wait_until([&] { return t.stats().live_processed >= at + 6; }, 30.0));
      const auto sample = t.latest_sample();
      if (!sample || sample->info.frame_number == last) continue;
      last = sample->info.frame_number;
      for (const Eye eye : kEyes) {
        const int view = sample->layout().view_of(eye);
        if (view < 0) continue;
        const auto state = source->state(index(eye), eye, sample->info.frame_number);
        if (!state) continue;
        const RenderedEyeTruth truth = rendered_eye_truth(p, index(eye), eye, *state);
        const auto g = sample->read<out::Glints>(view);
        if (!g.good()) continue;
        ++frames;
        int labeled = 0;
        double mx = 0, my = 0;
        std::set<int> leds_used;
        for (int k = 0; k < g->glints.count; ++k) {
          const auto& item = g->glints.items[static_cast<std::size_t>(k)];
          if (!std::isfinite(item.position.x)) continue;  // slot k is light k: a light with no glint leaves its slot NaN
          CHECK(std::find(reach[static_cast<std::size_t>(index(eye))].begin(), reach[static_cast<std::size_t>(index(eye))].end(), k) !=
                reach[static_cast<std::size_t>(index(eye))].end());  // only a light that reaches the eye has a glint
          CHECK(item.size > 1.0);  // its area, px²: a few pixels across
          ++labeled;
          mx += item.position.x;
          my += item.position.y;
          int led = -1;
          for (int l = 0; l < truth.leds; ++l) {
            const PurkinjeImage& pi = truth.purkinje[static_cast<std::size_t>(l)][0];
            if (pi.visible && std::hypot(item.position.x - pi.x, item.position.y - pi.y) < 2.0) led = l;
          }
          if (led < 0) {
            ++not_a_glint;
            continue;
          }
          ++led_of[{index(eye), k}][led];
          if (!leds_used.insert(led).second) ++twice;
        }
        if (labeled > 0) {
          ++with_labels;
          worst_center = std::max(worst_center, std::hypot(glints_center(*g).x - mx / labeled, glints_center(*g).y - my / labeled));
        }
      }
    }
    int consistent = 0, total = 0;
    for (const auto& [key, leds] : led_of) {
      int most = 0, all = 0;
      for (const auto& [led, n] : leds) {
        most = std::max(most, n);
        all += n;
      }
      consistent += most;
      total += all;
    }
    WARN(lights << ": " << frames << " eye frames, " << with_labels << " with labeled glints; " << total << " labeled glints on a real glint, " << not_a_glint
                << " on none; the same light always the same LED on " << consistent << " of " << total << "; two lights on one LED " << twice
                << "; the center off the labeled mean by at most " << worst_center << " px");
    REQUIRE(frames >= 40);
    CHECK(with_labels > frames / 2);
    CHECK(not_a_glint == 0);
    CHECK(twice == 0);
    CHECK(consistent == total);
    CHECK(worst_center < 1e-9);
    t.commands().invoke("tracking.stop");
  }
}

TEST_CASE("a speck where a light with no glint should show is not that light's glint; a glint of its size is") {
  const std::vector<Point> predicted = {{100.0, 100.0}, {160.0, 100.0}};
  PatternSpot glint = spot(100.5, 100.0, 5000.0);
  glint.size = 10.0;
  PatternSpot speck = spot(163.0, 102.0, 900.0);
  speck.size = 1.8;
  const PatternMatch with_speck = match_pattern(predicted, std::vector<PatternSpot>{glint, speck}, 30.0);
  REQUIRE(with_speck.matched == 1);
  CHECK(with_speck.spot_of_light[0] == 0);
  CHECK(with_speck.spot_of_light[1] == -1);
  CHECK_THAT(with_speck.center.x, WithinAbs(100.5, 1e-9));
  // A second glint of a size with the first is the other light's.
  PatternSpot second = spot(160.5, 100.5, 900.0);
  second.size = 9.0;
  const PatternMatch both = match_pattern(predicted, std::vector<PatternSpot>{glint, second}, 30.0);
  REQUIRE(both.matched == 2);
  CHECK_THAT(both.center.x, WithinAbs(130.5, 1e-9));
}

TEST_CASE("the interface works out where the model puts each light's glint, as the glint stage does: the glints it finds are there", "[rendered]") {
  // The overlay of kind lights and the search radius's preview draw GlintPlacesOnImage's places (nothing of them is in the sample). The stage found its glints by the
  // same prediction, so each labeled glint is near the place of its light, and a light with no glint has none or one the stage did not take.
  Tracker t;
  REQUIRE(t.load_profile("Realistic synthetic eyes, one camera per eye").empty());
  t.commands().invoke("settings.set", {{"path", "pipeline.glints.blob.search"}, {"value", "model"}});
  t.commands().invoke("tracking.start", {{"pacing", "as_fast_as_possible"}});
  REQUIRE(wait_until([&] { return t.stats().live_processed > 60; }, 60.0));
  std::array<GlintPlacesOnImage, kMaxViews> places_of;
  int frames = 0, with_places = 0, labeled = 0, near = 0;
  double worst = 0;
  std::uint64_t last = 0;
  for (int snap = 0; snap < 40; ++snap) {
    const std::uint64_t at = t.stats().live_processed;
    REQUIRE(wait_until([&] { return t.stats().live_processed >= at + 6; }, 30.0));
    const auto sample = t.latest_sample();
    if (!sample || sample->info.frame_number == last) continue;
    last = sample->info.frame_number;
    const auto settings = t.settings().snapshot();
    for (const Eye eye : kEyes) {
      const int view = sample->layout().view_of(eye);
      if (view < 0) continue;
      ++frames;
      GlintPlaces places;
      if (!places_of[static_cast<std::size_t>(view)](*sample, view, *settings, settings->rig_ptr(), t.models().get("oi/model/eye"), t.models().get("oi/model/head"), places)) continue;
      ++with_places;
      CHECK(places.mm_per_px > 0);
      const auto g = sample->read<out::Glints>(view);
      if (!g.good()) continue;
      for (int k = 0; k < g->glints.count; ++k) {
        const auto& item = g->glints.items[static_cast<std::size_t>(k)];
        if (!std::isfinite(item.position.x) || k >= places.lights.lights) continue;  // slot k is light k
        const Point place = places.lights.at[static_cast<std::size_t>(k)];
        if (std::isnan(place.x)) continue;
        ++labeled;
        const double d = std::hypot(item.position.x - place.x, item.position.y - place.y);
        worst = std::max(worst, d);
        near += d < 15.0 / places.mm_per_px * 0.021;  // 15 px at the rig's default scale
      }
    }
  }
  WARN(frames << " eye frames, " << with_places << " with places; " << labeled << " labeled glints, " << near << " within the gate of their light's place, the farthest " << worst << " px");
  REQUIRE(frames >= 40);
  CHECK(with_places > frames / 2);
  CHECK(labeled > frames / 2);
  CHECK(near == labeled);
  t.commands().invoke("tracking.stop");
}
