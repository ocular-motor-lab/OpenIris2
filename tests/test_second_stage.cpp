// The eye model's second stage (PLUGINS-SPEC 8.5.3, D547) on its own: a ridge on what the model leaves at the targets,
// scored on targets left out. It removes a known smooth error, does nothing where there is none or too little to tell, holds
// its edge value beyond the targets' range (so it never steps), takes only the model's own h and v as inputs (the pupil's size is
// not one), and keeps what it fitted in a record that gives the same correction back.
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <random>

#include "openiris/gaze_second_stage.hpp"
#include "openiris/measures.hpp"

using namespace oi;
using Catch::Approx;
namespace ss = oi::second_stage;

namespace {

/// A systematic error the model leaves, as a function of the model's own gaze (deg): what the target is, less what the model says.
void leaves(double h, double v, double& dh, double& dv) {
  const double x = h / 20.0, y = v / 20.0;
  dh = 2.0 * x * y + 1.2 * x * x;
  dv = -1.5 * y * y + 0.8 * x * y;
}

/// The 3 × 3 grid of the model's own gaze (±10°), a target each, `per_target` observations of it each (a run that moved the pupil's
/// size gives three), which share the target's weight.
std::vector<ss::Row> grid(int per_target = 1, double noise = 0.0, bool leave_error = true, unsigned seed = 7) {
  std::mt19937 rng(seed);
  std::normal_distribution<double> n01(0.0, 1.0);
  std::vector<ss::Row> rows;
  int target = 0;
  for (const double v : {-10.0, 0.0, 10.0}) {
    for (const double h : {-10.0, 0.0, 10.0}) {
      const double jitter_h = noise * n01(rng), jitter_v = noise * n01(rng);
      for (int i = 0; i < per_target; ++i) {
        double dh = 0, dv = 0;
        if (leave_error) leaves(h, v, dh, dv);
        rows.push_back({.model_h = h, .model_v = v, .target_h = h + dh + jitter_h, .target_v = v + dv + jitter_v,
                        .weight = 1.0 / static_cast<double>(per_target), .target = target});
      }
      ++target;
    }
  }
  return rows;
}

}  // namespace

TEST_CASE("the second stage: a smooth error the model leaves is removed, and the targets left out say so") {
  const auto rows = grid();
  const ss::Fit f = ss::fit(rows, ss::Order::Quadratic, 0.0, 1.0);
  INFO(f.why);
  REQUIRE(f.applied);
  CHECK(f.targets == 9);
  CHECK(f.coef_h.size() == 5);  // h, v, h·v, h², v²: the crossed term is a quadratic's
  CHECK(f.terms() == std::vector<std::string>{"h", "v", "h·v", "h²", "v²"});  // only the model's own h and v, and what is made of them
  CHECK(f.model_rms > 0.3);                         // the model's own error: the error it leaves
  CHECK(f.fitted_rms < 0.05 * f.model_rms);
  CHECK(f.held_out_rms < 0.2 * f.model_rms);        // and on a target left out, fitted on the other eight
  CHECK(f.held_out_rms >= f.fitted_rms - 1e-12);    // never better than on the targets it was fitted on
  CHECK(f.per_target.size() == 9);
  // Between the targets, inside the range: the error back.
  for (const auto& [h, v] : std::vector<std::pair<double, double>>{{3, -4}, {-6, 7}, {9, 1}}) {
    double dh = 0, dv = 0, th = 0, tv = 0;
    f.correction(h, v, dh, dv);
    leaves(h, v, th, tv);
    INFO(h << ", " << v);
    CHECK(std::hypot(dh - th, dv - tv) < 0.08);
  }
  // A linear map can't: the error is quadratic.
  const ss::Fit linear = ss::fit(rows, ss::Order::Linear, 0.0, 1.0);
  REQUIRE(linear.fitted);
  CHECK(linear.coef_h.size() == 2);
  CHECK(linear.held_out_rms > 2.0 * f.held_out_rms);
}

TEST_CASE("the second stage: where it does not beat the model on the targets left out it is not kept: the gaze is the model's, and the numbers say why") {
  // What the model leaves is noise, 0.05° a target: nothing a map of the gaze can tell.
  const auto rows = grid(1, 0.05, false);
  const ss::Fit f = ss::fit(rows, ss::Order::Quadratic, 0.0, 1.0);
  REQUIRE(f.fitted);                                  // fitted and scored, so the numbers are there to read
  CHECK_FALSE(f.applied);
  CHECK(f.why.find("not kept") == 0);
  CHECK_FALSE(f.large);                               // a stage that is not kept is not said to be large
  CHECK(f.held_out_rms > 0.9 * f.model_rms);          // not a tenth better
  double dh = 1, dv = 1;
  f.correction(3, 3, dh, dv);
  CHECK(dh == 0.0);                                   // the gaze is the model's own
  CHECK(dv == 0.0);
  const nlohmann::json j = f.to_json();               // the record says so, with the numbers of what was fitted
  CHECK(j["applied"] == false);
  CHECK(j["why"].get<std::string>().find("not kept") == 0);
  CHECK(j["per_target"].size() == 9);
  CHECK(j["rms_deg"]["held_out"].get<double>() == Approx(f.held_out_rms));
  ss::Fit back;
  CHECK_FALSE(ss::Fit::from_json(j, back));           // and nothing applies it
  // The same noise fitted with almost no penalty fits the grid and not what it was left out: the two errors say it, and it is not kept.
  const ss::Fit overfit = ss::fit(rows, ss::Order::Quadratic, 1e-4, 1.0);
  REQUIRE(overfit.fitted);
  CHECK(overfit.lambda_given);
  CHECK(overfit.lambda == 1e-4);
  CHECK(overfit.fitted_rms < 0.7 * overfit.model_rms);
  CHECK(overfit.held_out_rms > overfit.model_rms);
  CHECK_FALSE(overfit.applied);
  // A heavy penalty typed: the correction is nothing, whatever the targets say, and so it is not better than the model's.
  const ss::Fit heavy = ss::fit(grid(), ss::Order::Quadratic, 1e6, 1.0);
  REQUIRE(heavy.fitted);
  CHECK(heavy.max_correction_deg < 1e-3);
  CHECK_FALSE(heavy.applied);
  // The margin: kept when the targets left out are a tenth better or more, not otherwise.
  const ss::Fit real = ss::fit(grid(), ss::Order::Quadratic, 0.0, 1.0);
  REQUIRE(real.applied);
  CHECK(real.held_out_rms <= (1.0 - ss::kKeepMargin) * real.model_rms);
}

TEST_CASE("the second stage: too few targets for its terms, it is not fitted and says why") {
  auto some = [](std::size_t targets) {
    auto rows = grid();
    rows.resize(targets);  // one observation a target
    return rows;
  };
  const ss::Fit quadratic = ss::fit(some(5), ss::Order::Quadratic, 0.0, 1.0);
  CHECK_FALSE(quadratic.applied);
  CHECK(quadratic.why.find("too few targets") == 0);
  double dh = 1, dv = 1;
  quadratic.correction(3, 3, dh, dv);
  CHECK(dh == 0.0);  // gaze is the model's own
  CHECK(dv == 0.0);
  CHECK(ss::fit(some(5), ss::Order::Linear, 0.0, 1.0).fitted);  // two terms, five targets: enough to tell (and score)
  CHECK_FALSE(ss::fit(some(6), ss::Order::Off, 0.0, 1.0).applied);
  CHECK(quadratic.to_json().value("applied", true) == false);
  CHECK(quadratic.to_json().value("why", std::string()).find("too few targets") == 0);
}

TEST_CASE("the second stage: beyond the targets' range it holds its edge value: no step, no extrapolation") {
  const ss::Fit f = ss::fit(grid(), ss::Order::Quadratic, 0.0, 1.0);
  REQUIRE(f.applied);
  for (const double v : {-10.0, 0.0, 6.0, 10.0}) {
    double edge_h = 0, edge_v = 0, past_h = 0, past_v = 0, in_h = 0, in_v = 0;
    f.correction(10.0, v, edge_h, edge_v);
    f.correction(10.0 + 25.0, v, past_h, past_v);
    f.correction(10.0 - 0.01, v, in_h, in_v);
    INFO("v " << v);
    CHECK(past_h == edge_h);  // held, however far
    CHECK(past_v == edge_v);
    CHECK(std::abs(in_h - edge_h) < 0.005);  // and across the edge no more than the slope inside: no step
    CHECK(std::abs(in_v - edge_v) < 0.005);
  }
  // Walking across the whole range and out of it, no sample jumps from the one before beyond what a 0.1° step of the map does.
  double was_h = 0, was_v = 0, worst = 0;
  f.correction(-20.0, -20.0, was_h, was_v);
  for (int i = 1; i <= 800; ++i) {
    const double g = -20.0 + 0.05 * i;
    double dh = 0, dv = 0;
    f.correction(g, g * 0.5, dh, dv);
    worst = std::max(worst, std::hypot(dh - was_h, dv - was_v));
    was_h = dh;
    was_v = dv;
  }
  CHECK(worst < 0.01);
}

TEST_CASE("the second stage: a target's several observations count once, and leave out together") {
  const ss::Fit one = ss::fit(grid(1), ss::Order::Quadratic, 0.0, 1.0);
  const ss::Fit three = ss::fit(grid(3), ss::Order::Quadratic, 0.0, 1.0);  // a run that moved the pupil's size: three each, a third of the weight
  REQUIRE(one.applied);
  REQUIRE(three.applied);
  CHECK(three.targets == 9);  // a target is one, however many observations it gave
  CHECK(three.per_target.size() == 9);
  CHECK(three.lambda == one.lambda);
  for (std::size_t k = 0; k < one.coef_h.size(); ++k) {
    CHECK(three.coef_h[k] == Approx(one.coef_h[k]).margin(1e-9));
    CHECK(three.coef_v[k] == Approx(one.coef_v[k]).margin(1e-9));
  }
  CHECK(three.held_out_rms == Approx(one.held_out_rms).margin(1e-9));  // the three left out together, as the one is
  CHECK(three.model_rms == Approx(one.model_rms));
}

TEST_CASE("the second stage: a correction larger than the limit is said to be large") {
  const auto rows = grid();
  const ss::Fit quiet = ss::fit(rows, ss::Order::Quadratic, 0.0, 5.0);
  const ss::Fit loud = ss::fit(rows, ss::Order::Quadratic, 0.0, 0.2);
  REQUIRE(quiet.applied);
  REQUIRE(loud.applied);
  CHECK(quiet.max_correction_deg == Approx(loud.max_correction_deg));
  CHECK(quiet.max_correction_deg > 0.5);  // over the whole range, as the error it was fitted on is
  CHECK_FALSE(quiet.large);
  CHECK(loud.large);
}

TEST_CASE("the second stage: its record gives the same correction back, with the residuals before and after per target") {
  const ss::Fit f = ss::fit(grid(3), ss::Order::Quadratic, 0.0, 1.0);
  REQUIRE(f.applied);
  const nlohmann::json j = f.to_json();
  CHECK(j["order"] == "quadratic");
  CHECK(j["applied"] == true);
  REQUIRE(j["per_target"].size() == 9);
  for (const auto& t : j["per_target"]) {
    for (const char* key : {"h", "v", "model_h", "model_v", "correction_h", "correction_v", "model_deg", "fitted_deg", "held_out_deg"}) {
      INFO(key);
      CHECK(t.contains(key));
    }
  }
  CHECK(j["rms_deg"]["model"].get<double>() == Approx(f.model_rms));
  CHECK(j["rms_deg"]["held_out"].get<double>() == Approx(f.held_out_rms));
  CHECK(j["range"]["h"][0].get<double>() == -10.0);
  CHECK_FALSE(j.contains("pupil_reference_mm"));  // nothing of the pupil's size in it
  CHECK_FALSE(j["range"].contains("pupil_mm"));
  ss::Fit back;
  REQUIRE(ss::Fit::from_json(nlohmann::json::parse(j.dump()), back));
  for (const auto& [h, v] : std::vector<std::pair<double, double>>{{3, -4}, {-12, 20}, {0, 0}}) {
    double ah = 0, av = 0, bh = 0, bv = 0;
    f.correction(h, v, ah, av);
    back.correction(h, v, bh, bv);
    CHECK(bh == Approx(ah));
    CHECK(bv == Approx(av));
  }
  // What isn't a stage's, or wasn't applied, is none.
  ss::Fit none;
  CHECK_FALSE(ss::Fit::from_json(nlohmann::json::object(), none));
  CHECK_FALSE(ss::Fit::from_json(ss::fit(grid(), ss::Order::Off, 0.0, 1.0).to_json(), none));
  nlohmann::json broken = j;
  broken["coef_h"] = nlohmann::json::array({1.0});
  CHECK_FALSE(ss::Fit::from_json(broken, none));
}
