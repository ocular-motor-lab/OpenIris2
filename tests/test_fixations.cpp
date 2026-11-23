// The subject's fixations in a stretch of a file (PLUGINS-SPEC 8.8.3), on their own: a recorded
// calibration paradigm whose targets weren't recorded, its rough gaze off in zero and gain, gives one
// cluster per target in the order they were shown, and the clusters find the grid's targets.
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <random>

#include "openiris/fixations.hpp"

using namespace oi;
using Catch::Approx;

namespace {

/// The subject looks at each target in turn for `hold` s, at `rate` Hz, with saccades of 40 ms
/// between them; the rough gaze is the truth times `gain` plus `zero`, with noise.
std::vector<GazePoint> paradigm(const std::vector<Target>& order, double hold, double rate, double gain, Target zero,
                                double noise, unsigned seed = 1) {
  std::mt19937 rng(seed);
  std::normal_distribution<double> n01(0, 1);
  std::vector<GazePoint> out;
  double t = 0;
  const double dt = 1.0 / rate;
  Target from = order.front();
  for (std::size_t k = 0; k < order.size(); ++k) {
    const Target& to = order[k];
    if (k > 0) {
      for (double s = 0; s < 0.04; s += dt, t += dt) {
        const double a = s / 0.04;
        out.push_back({t, gain * (from.h + a * (to.h - from.h)) + zero.h, gain * (from.v + a * (to.v - from.v)) + zero.v});
      }
    }
    for (double s = 0; s < hold; s += dt, t += dt) {
      out.push_back({t, gain * to.h + zero.h + noise * n01(rng), gain * to.v + zero.v + noise * n01(rng)});
    }
    from = to;
  }
  return out;
}

}  // namespace

TEST_CASE("A recorded grid: one cluster per target, in order, and the grid's targets found", "[fixations]") {
  const std::vector<Target> grid = calibration_targets(9, 10.0, 1.0);
  // Shown in another order than the grid's, the center twice (first and last).
  std::vector<Target> order = {grid[0], grid[3], grid[1], grid[7], grid[5], grid[2], grid[8], grid[4], grid[6], grid[0]};
  const auto points = paradigm(order, 1.0, 250, 1.25, {3.0, -2.0}, 0.15);
  FixationSettings s;
  const auto fixations = find_fixations(points, s);
  // Each look one fixation (the noise never takes a frame 1° from its center).
  REQUIRE(fixations.size() == order.size());
  for (const auto& f : fixations) CHECK(f.end - f.start > 0.9);
  const auto clusters = cluster_fixations(fixations, s);
  // The center seen twice: one cluster, first, with both looks.
  REQUIRE(clusters.size() == 9);
  CHECK(clusters[0].fixations.size() == 2);
  CHECK(clusters[0].seconds > 1.9);
  for (std::size_t k = 1; k < clusters.size(); ++k) {
    CHECK(clusters[k].keep);
    CHECK(clusters[k].h == Approx(1.25 * order[k].h + 3.0).margin(0.05));
    CHECK(clusters[k].v == Approx(1.25 * order[k].v - 2.0).margin(0.05));
  }
  const TargetMatch m = match_targets(clusters, grid);
  CHECK(m.scale == Approx(1.25).margin(0.01));
  for (std::size_t k = 0; k < clusters.size(); ++k) {
    REQUIRE(m.targets[k].has_value());
    CHECK(m.targets[k]->h == order[k].h);
    CHECK(m.targets[k]->v == order[k].v);
  }
}

TEST_CASE("Blinks split a fixation, not its cluster; a glance elsewhere is offered discarded", "[fixations]") {
  const std::vector<Target> grid = calibration_targets(9, 10.0, 1.0);
  auto points = paradigm({grid[0], grid[1], grid[2]}, 1.2, 500, 1.0, {0, 0}, 0.1);
  // A blink in the middle of the first look: 150 ms without gaze.
  for (auto& p : points) {
    if (p.t > 0.5 && p.t < 0.65) p.h = p.v = kNaN;
  }
  // A glance at somewhere no target is, 0.2 s, after the last look.
  const double t0 = points.back().t;
  for (int k = 1; k <= 100; ++k) points.push_back({t0 + 0.04 + k * 0.002, -4.0, 6.0});
  FixationSettings s;
  const auto fixations = find_fixations(points, s);
  REQUIRE(fixations.size() == 5);  // the first look in two, the other two, the glance
  const auto clusters = cluster_fixations(fixations, s);
  REQUIRE(clusters.size() == 4);
  CHECK(clusters[0].fixations.size() == 2);
  CHECK(clusters[3].h == Approx(-4.0));
  CHECK_FALSE(clusters[3].keep);  // 0.2 s altogether
  // Matching takes the kept ones only: the glance gets no target.
  const TargetMatch m = match_targets(clusters, grid);
  for (std::size_t k = 0; k < 3; ++k) {
    REQUIRE(m.targets[k].has_value());
    CHECK(m.targets[k]->h == grid[k].h);
  }
  CHECK_FALSE(m.targets[3].has_value());
}

TEST_CASE("Fixations need their length and their stillness", "[fixations]") {
  FixationSettings s;
  std::vector<GazePoint> points;
  // 0.1 s still: shorter than a fixation.
  for (int k = 0; k < 25; ++k) points.push_back({k * 0.004, 0, 0});
  // A gap of 0.3 s, then a drift of 30°/s for 1 s: never within 1° of where it was for 0.15 s.
  for (int k = 0; k < 250; ++k) points.push_back({0.4 + k * 0.004, 30.0 * k * 0.004, 0});
  CHECK(find_fixations(points, s).empty());
  // The same points still: one fixation, the frames from the gap on.
  for (int k = 25; k < 275; ++k) points[static_cast<std::size_t>(k)].h = 5.0;
  const auto f = find_fixations(points, s);
  REQUIRE(f.size() == 1);
  CHECK(f[0].first == 25);
  CHECK(f[0].last == 274);
  CHECK(f[0].h == Approx(5.0));
}

TEST_CASE("Clusters closer than the radius are one target; farther, two", "[fixations]") {
  std::vector<Fixation> fixations = {{0, 0, 0.0, 0.0, 0.0, 1.0}, {0, 0, 1.5, 0.0, 2.0, 3.0}, {0, 0, 4.0, 0.0, 4.0, 5.0}};
  FixationSettings s;
  s.radius_deg = 2.0;
  auto c = cluster_fixations(fixations, s);
  REQUIRE(c.size() == 2);
  CHECK(c[0].h == Approx(0.75));
  CHECK(c[1].h == Approx(4.0));
  s.radius_deg = 1.0;
  CHECK(cluster_fixations(fixations, s).size() == 3);
}

TEST_CASE("Noisy video at 30 frames a second: the spread widens to the noise, one cluster per target", "[fixations]") {
  // The clinic's nine positions at ±20°, held 1.5 s each, filmed at 30 fps; the gaze 0.5° noisy.
  const std::vector<Target> grid = calibration_targets(9, 20.0, 1.0);
  std::vector<Target> order = {grid[0], grid[2], grid[3], grid[5], grid[8], grid[7], grid[6], grid[4], grid[1]};
  const auto points = paradigm(order, 1.5, 30, 0.9, {-5.0, 4.0}, 0.5, 7);
  FixationSettings s;
  CHECK(fixation_spread(points, s) > 1.4);  // 3.5 times the noise
  const auto clusters = cluster_fixations(find_fixations(points, s), s);
  REQUIRE(clusters.size() == order.size());
  const TargetMatch m = match_targets(clusters, grid);
  CHECK(m.scale == Approx(0.9).margin(0.03));
  for (std::size_t k = 0; k < clusters.size(); ++k) {
    REQUIRE(m.targets[k].has_value());
    CHECK(m.targets[k]->h == order[k].h);
    CHECK(m.targets[k]->v == order[k].v);
  }
}
