// The simulated subject (PLUGINS-SPEC 8.12): a calibration's target is shown to it, and it looks at
// it kSimulatedReactionS later in the frames' time, each eye from its own place; the sources that
// simulate eyes only ask where each eye looks.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <algorithm>
#include <cmath>

#include "openiris/eye_places.hpp"
#include "openiris/simulated_subject.hpp"

using namespace oi;
using Catch::Matchers::WithinAbs;

namespace {
/// The tremor is under this (deg), on each axis.
constexpr double kTremorBound = 0.0101;
}  // namespace

TEST_CASE("simulated subject: it looks at a target kSimulatedReactionS after it shows, in the frames' time, each eye from its own place") {
  SimulatedSubject subject;
  const EyePlaces places = usual_eye_places();
  CHECK_FALSE(subject.gaze(1.0, places));  // no target: the source's eyes move as they do

  subject.frame_at(2.0);
  subject.frame_at(1.5);  // an older frame (another camera's): the newest stays
  CHECK(subject.look_at({6, -4}, 600.0) == 2.0);  // shown from the newest frame's time
  CHECK_FALSE(subject.gaze(2.0 + kSimulatedReactionS - 0.01, places));  // not yet
  const auto looking = subject.gaze(2.0 + kSimulatedReactionS + 0.001, places);  // just after (not on the float's edge)
  REQUIRE(looking);
  for (std::size_t e = 0; e < places.size(); ++e) {
    const Target own = eye_target({6, -4}, places[e], 600.0);  // parallax: each eye's own line
    CHECK_THAT((*looking)[e].h, WithinAbs(own.h, kTremorBound));
    CHECK_THAT((*looking)[e].v, WithinAbs(own.v, kTremorBound));
  }
  CHECK((*looking)[0].h != (*looking)[1].h);

  subject.look_away();
  CHECK_FALSE(subject.gaze(3.0, places));
}

TEST_CASE("simulated subject: far away both eyes look along one line; the frames' clock starts again with the source") {
  SimulatedSubject subject;
  const EyePlaces places = usual_eye_places();
  subject.frame_at(5.0);
  subject.restart();
  subject.frame_at(0.5);
  CHECK(subject.look_at({7, -3}, kFarAway) == 0.5);
  const auto looking = subject.gaze(0.5 + kSimulatedReactionS + 0.4, places);
  REQUIRE(looking);
  for (const Target& eye : *looking) {
    CHECK_THAT(eye.h, WithinAbs(7.0, kTremorBound));
    CHECK_THAT(eye.v, WithinAbs(-3.0, kTremorBound));
  }
  // It holds still on the target: only the tremor moves it.
  const auto later = subject.gaze(0.5 + kSimulatedReactionS + 1.7, places);
  REQUIRE(later);
  CHECK_THAT((*later)[0].h, WithinAbs((*looking)[0].h, 2 * kTremorBound));
}

TEST_CASE("simulated subject: the saccades step, are bounded, repeat exactly, and differ by salt") {
  bool steps = false, salts = false;
  for (int k = 0; k < 40; ++k) {
    const double t0 = 0.6 * k;
    CHECK(saccade_offset(t0 + 0.2, 17) == saccade_offset(t0 + 0.5, 17));  // held between steps
    CHECK(saccade_offset(t0 + 0.2, 17) == saccade_offset(t0 + 0.2, 17));
    steps = steps || saccade_offset(t0 + 0.2, 17) != saccade_offset(t0 + 0.8, 17);
    salts = salts || saccade_offset(t0 + 0.2, 17) != saccade_offset(t0 + 0.2, 91);
    for (const double at : {0.0, 0.01, 0.02, 0.03, 0.2}) CHECK(std::abs(saccade_offset(t0 + at, 17)) <= 0.4);
  }
  CHECK(steps);
  CHECK(salts);
}
