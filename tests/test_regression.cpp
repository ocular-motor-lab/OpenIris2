// The regression behind oi.gaze.regression, the eye model's second stage and webcam.gaze.embedding (PLUGINS-SPEC 8.6, 8.10), on its own:
// it recovers known maps (linear by default, more terms when asked), reproduces SaccadeJS's published
// fit, and learns that a common shift of the eye image isn't a change of gaze from a rule in the fit.
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <random>

#include <nlohmann/json.hpp>

#include "openiris/measures.hpp"
#include "openiris/regression.hpp"

using namespace oi;
using Catch::Approx;

namespace {

// A 3 x 3 grid (±10 deg) plus 4 between, 20 frames each, inputs from a map plus noise.
template <class F>
std::vector<RegressionRow> grid_rows(F inputs_of, double noise, int frames = 20, unsigned seed = 1) {
  std::mt19937 rng(seed);
  std::normal_distribution<double> n01(0, 1);
  std::vector<std::pair<double, double>> targets;
  for (double v : {10.0, 0.0, -10.0})
    for (double h : {-10.0, 0.0, 10.0}) targets.emplace_back(h, v);
  for (double h : {-5.0, 5.0})
    for (double v : {5.0, -5.0}) targets.emplace_back(h, v);
  std::vector<RegressionRow> rows;
  for (std::size_t g = 0; g < targets.size(); ++g) {
    for (int f = 0; f < frames; ++f) {
      RegressionRow r;
      r.h = targets[g].first;
      r.v = targets[g].second;
      r.group = static_cast<int>(g);
      r.x = inputs_of(r.h, r.v);
      for (auto& x : r.x) x += noise * n01(rng);
      rows.push_back(r);
    }
  }
  return rows;
}

double error_at(const RegressionFit& fit, const std::vector<double>& x, double h, double v) {
  std::vector<double> work;
  double ph = 0, pv = 0;
  fit.predict(x.data(), ph, pv, work);
  return std::hypot(ph - h, pv - v);
}

}  // namespace

TEST_CASE("regression: a linear map is recovered, linear by default") {
  // A pupil moving 12 px per degree, rotated a little, plus an offset.
  auto pupil = [](double h, double v) { return std::vector<double>{320 + 12 * h + 1.5 * v, 240 - 11 * v + 0.8 * h}; };
  const auto rows = grid_rows(pupil, 0.3);
  const RegressionFit fit = fit_regression(rows, {});
  REQUIRE(fit.ok);
  REQUIRE(fit.terms.linear());
  REQUIRE(fit.features() == 2);
  REQUIRE(fit.groups == 13);
  REQUIRE(fit.loo_error < 0.1);
  REQUIRE(error_at(fit, pupil(3, -7), 3, -7) < 0.1);
}

TEST_CASE("regression: a curved map needs quadratic and interaction terms, which are options") {
  // The pupil's image position flattens toward the edges (as the eye's rotation does).
  auto pupil = [](double h, double v) {
    const double k = kRadPerDeg;
    return std::vector<double>{320 + 600 * std::sin(h * k) + 40 * std::sin(h * k) * std::sin(v * k) * 10,
                               240 - 600 * std::sin(v * k) + 30 * std::pow(std::sin(h * k) * 5, 2)};
  };
  const auto rows = grid_rows(pupil, 0.2);
  const RegressionFit lin = fit_regression(rows, {});  // the default: linear
  REQUIRE(lin.ok);
  REQUIRE(lin.terms.linear());
  RegressionOptions more;
  more.terms = {.quadratic = true, .interactions = true};
  const RegressionFit fit = fit_regression(rows, more);
  REQUIRE(fit.ok);
  REQUIRE(fit.terms == more.terms);
  REQUIRE(fit.features() == 2 + 2 + 1);
  REQUIRE(fit.loo_error < 0.5 * lin.loo_error);
  REQUIRE(error_at(fit, pupil(6, 4), 6, 4) < 0.15);
  // Cubic terms: one more per input.
  RegressionOptions cubic = more;
  cubic.terms.cubic = true;
  const RegressionFit c = fit_regression(rows, cubic);
  REQUIRE(c.ok);
  REQUIRE(c.features() == 2 + 2 + 2 + 1);
  REQUIRE(error_at(c, pupil(6, 4), 6, 4) < 0.15);
  REQUIRE(regression_terms_text(cubic.terms) == "linear, quadratic, cubic and interactions");
  // With too many inputs for them, only the linear terms.
  RegressionOptions few = more;
  few.max_terms_inputs = 1;
  REQUIRE(fit_regression(rows, few).terms.linear());
}

TEST_CASE("regression: with SaccadeJS's options it gives SaccadeJS's published kernel") {
  std::ifstream in(std::filesystem::path(OPENIRIS_SOURCE_DIR) / "plugins/webcam/tests/data/ridge_case.json");
  const auto c = nlohmann::json::parse(in);
  std::vector<RegressionRow> rows;
  for (std::size_t i = 0; i < c["embeddings"].size(); ++i) {
    RegressionRow r;
    r.x = c["embeddings"][i].get<std::vector<double>>();
    r.w = c["weights"][i].get<double>();
    r.h = c["coords"][i][0].get<double>() - c["center"].get<double>();
    r.v = c["coords"][i][1].get<double>() - c["center"].get<double>();
    r.group = static_cast<int>(i);
    rows.push_back(r);
  }
  RegressionOptions o;
  o.lambdas = {c["lambda"].get<double>()};
  o.intercept = false;
  o.standardize = false;
  o.weight_eps = c["epsilon"].get<double>();
  const RegressionFit fit = fit_regression(rows, o);
  REQUIRE(fit.ok);
  double worst = 0;
  for (std::size_t i = 0; i < 128; ++i) {
    worst = std::max(worst, std::abs(fit.coef_h[i] - c["kernel"][i][0].get<double>()));
    worst = std::max(worst, std::abs(fit.coef_v[i] - c["kernel"][i][1].get<double>()));
  }
  REQUIRE(worst < 1e-5);
}

TEST_CASE("regression: a rule in the fit teaches it that a common shift of the eye image isn't gaze") {
  // Pupil and P1 both move with gaze (P1 less), and both move together when the camera slips.
  auto eye = [](double h, double v, double sx, double sy) {
    return std::vector<double>{320 + 12 * h + sx, 240 - 12 * v + sy, 330 + 5 * h + sx, 250 - 5 * v + sy};
  };
  const auto still = grid_rows([&](double h, double v) { return eye(h, v, 0, 0); }, 0.3);
  // Without the rule: a fit on raw pupil and P1 can't tell a slip from gaze.
  const RegressionFit plain = fit_regression(still, {});
  REQUIRE(plain.ok);
  // With it: the fitted gaze shouldn't change when both points move together by ±r px (PLUGINS-SPEC
  // 8.10, decision 12). No made-up frames: the rows are the same.
  RegressionOptions rule;
  constexpr double r = 20;
  for (double dx : {-r, 0.0, r}) {
    for (double dy : {-r, 0.0, r}) {
      if (dx != 0 || dy != 0) rule.invariant_shifts.push_back({dx, dy, dx, dy});
    }
  }
  const RegressionFit inv = fit_regression(still, rule);
  REQUIRE(inv.ok);
  REQUIRE(inv.rows == plain.rows);
  // A camera slip of 15 px, looking at (4, -3): only the fit with the rule stays right.
  const auto slipped = eye(4, -3, 15, -10);
  const double e_plain = error_at(plain, slipped, 4, -3);
  const double e_inv = error_at(inv, slipped, 4, -3);
  WARN("after a 15 px slip: plain fit " << e_plain << " deg off, with the rule " << e_inv << " deg");
  REQUIRE(e_inv < 0.3);
  REQUIRE(e_plain > 1.0);
  // It learns the difference: the pupil's and P1's weights nearly cancel, without being forced to.
  const double sum_x = inv.coef_h[0] / inv.scale[0] + inv.coef_h[2] / inv.scale[2];
  REQUIRE(std::abs(sum_x) < 0.01 * std::abs(inv.coef_h[0] / inv.scale[0]));
  // Still right with the camera where it was, and on the targets left out.
  REQUIRE(error_at(inv, eye(4, -3, 0, 0), 4, -3) < 0.15);
  REQUIRE(inv.loo_error < 0.15);
  // A shift of the wrong size is refused.
  RegressionOptions bad;
  bad.invariant_shifts = {{1.0, 1.0}};
  REQUIRE_FALSE(fit_regression(still, bad).ok);
}

TEST_CASE("regression: refuses what it can't fit") {
  REQUIRE_FALSE(fit_regression({}, {}).ok);
  std::vector<RegressionRow> rows(3);
  for (auto& r : rows) r.x = {1.0, 2.0};
  rows[1].x = {1.0};
  REQUIRE_FALSE(fit_regression(rows, {}).ok);
}

TEST_CASE("regression: the left-out error frame by frame, for targets that change within a group (a reference tracker)") {
  // Every frame its own target, as when another tracker's gaze teaches the fit (OMLAB-SPEC 5.1):
  // gaze wandering smoothly, the stretches of the recording as the groups left out.
  std::mt19937 rng(7);
  std::normal_distribution<double> n01(0, 1);
  std::vector<RegressionRow> rows;
  const int n = 1000;
  for (int i = 0; i < n; ++i) {
    RegressionRow r;
    r.h = 12 * std::sin(i * 0.013);
    r.v = 8 * std::cos(i * 0.021);
    r.x = {320 + 12 * r.h + n01(rng) * 1.2, 240 - 11 * r.v + n01(rng) * 1.2};  // 0.1 deg of noise
    r.group = i * 5 / n;
    rows.push_back(r);
  }
  RegressionOptions by_row;
  by_row.loo_by_row = true;
  const RegressionFit f = fit_regression(rows, by_row);
  REQUIRE(f.ok);
  REQUIRE(f.groups == 5);
  // About the noise, frame by frame: sqrt(0.1² + 0.11²) ≈ 0.15 deg.
  CHECK(f.loo_error > 0.08);
  CHECK(f.loo_error < 0.25);
  // By group it compares each stretch's mean, where the noise averages away: a different number.
  const RegressionFit g = fit_regression(rows, {});
  REQUIRE(g.ok);
  CHECK(g.loo_error < f.loo_error / 3);
}
