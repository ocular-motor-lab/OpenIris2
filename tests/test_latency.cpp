// The latency test's analyses, validated like the paper: the simulated loop knows its true
// latency, and known added delays must show up in the measurement.
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstdlib>

#include "openiris/latency.hpp"
#include "openiris/tracker.hpp"

using namespace oi;

TEST_CASE("latency analyses recover a known lag on clean staircase traces") {
  // A triangle wave shown at 144 Hz, sampled at 1000 Hz; the second trace lags by 3 frames.
  const double rate = 144.0;
  const int lag_frames = 3;
  LatencyTrace tr;
  auto path = [](double t) {
    const double period = 2.0;
    double ph = std::fmod(t, period) / period;
    return 100 + 60 * (ph < 0.5 ? (4 * ph - 1) : (3 - 4 * ph));
  };
  for (int i = 0; i < 6000; ++i) {
    const double t = i / 1000.0;
    const auto k = static_cast<long>(std::floor(t * rate));
    tr.t.push_back(t);
    tr.y1.push_back(path(k / rate));
    tr.y2.push_back(path((k - lag_frames) / rate));
  }
  const auto r = analyze_latency(tr);
  const double expected = lag_frames / rate;
  INFO("median " << r.median << " alignment " << r.alignment << " velocity " << r.velocity_median << " expected " << expected);
  REQUIRE(r.updates > 100);
  REQUIRE(std::abs(r.median - expected) < 0.0015);
  REQUIRE(std::abs(r.alignment - expected) < 0.0015);
  REQUIRE(std::abs(r.velocity_median - expected) < 0.004);
}

TEST_CASE("the simulated loop's measured latency matches its true latency, and added delays add up") {
  // A real-time accuracy test: under sanitizers (5–15x slower) a 1000 Hz loop can't run.
  if (const char* scale = std::getenv("OI_TEST_TIME_SCALE"); scale && std::atof(scale) > 1.0) {
    SKIP("real-time test, skipped in slow (sanitizer) builds");
  }
  Tracker t;
  double base_truth = 0;
  double base_measured = 0;
  for (double added : {0.0, 1.0 / 144, 2.0 / 144}) {
    LatencySimulation sim;
    sim.display_rate = 144;
    sim.added_delay = added;
    double truth = 0;
    double truth_mean = 0;
    const auto r = run_latency_simulation(t, sim, 4.0, &truth, &truth_mean);
    INFO("added " << added * 1000 << " ms: truth " << truth * 1000 << " ms (mean " << truth_mean * 1000 << "), median " << r.median * 1000
                  << " ms (sd " << r.sd * 1000 << "), alignment " << r.alignment * 1000 << " ms, velocity "
                  << r.velocity_median * 1000 << " ms, updates " << r.updates);
    REQUIRE(r.updates > 50);
    REQUIRE(truth > 0);
    // The camera samples at 1 kHz, so each measured update is within about 1 ms of the display.
    REQUIRE(std::abs(r.median - truth) < 0.002);
    // The alignment is a least-squares fit, so it follows the mean latency (which differs from the
    // median when some frames miss the render deadline, e.g. on a loaded machine).
    REQUIRE(std::abs(r.alignment - truth_mean) < 0.002);
    if (added == 0.0) {
      base_truth = truth;
      base_measured = r.median;
    } else {
      // The paper's validation: the added delay shows up in the measurement.
      REQUIRE(std::abs((r.median - base_measured) - (truth - base_truth)) < 0.002);
    }
  }
}
