// The latency test's analyses, validated like the paper: the simulated loop knows its true
// latency, and known added delays must show up in the measurement.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <vector>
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

TEST_CASE("the simulated loop's measured latency matches its true latency, and added delays add up", "[slow]") {
  // A real-time accuracy test: under sanitizers (5–15x slower) a 1000 Hz loop can't run.
  if (const char* scale = std::getenv("OI_TEST_TIME_SCALE"); scale && std::atof(scale) > 1.0) {
    SKIP("real-time test, skipped in slow (sanitizer) builds");
  }
  Tracker t;
  double base_measured = 0;
  double base_low = 0;
  double base_high = 0;
  for (double added : {0.0, 1.0 / 144, 2.0 / 144}) {
    LatencySimulation sim;
    sim.display_rate = 144;
    sim.added_delay = added;
    double truth = 0;
    double truth_mean = 0;
    std::vector<double> truths;
    const auto r = run_latency_simulation(t, sim, 4.0, &truth, &truth_mean, &truths);
    // The test's premise: the loop ran in real time, its camera at 1 kHz. On an idle machine about
    // 400 of the display's 500 frames (144 Hz, 3.5 s) bring an update; with the whole suite
    // running, still 380. Six of these tests at once with the suite left 14 to 27: no loop at all,
    // nothing to measure. Then the test says so and skips, as under sanitizers, instead of failing.
    const auto st = t.stats();
    const double grabbed = st.grabbed.empty() ? 0.0 : static_cast<double>(st.grabbed[0]);
    const double lost = st.camera_gaps.empty() ? 0.0 : static_cast<double>(st.camera_gaps[0]);
    if (r.updates < 200 || lost > 0.05 * (grabbed + lost)) {
      SKIP("the machine is too loaded to run the 1 kHz loop in real time: " << r.updates
           << " display updates (about 400 when it runs), the camera lost " << lost << " of " << grabbed + lost << " frames");
    }
    REQUIRE(truths.size() > 50);
    // The true latency is a whole number of display frames (1/144 s), the same for every frame on
    // an idle machine. On a loaded one some frames miss the render deadline, so it spreads over
    // several display frames, and its median jumps a whole frame (7 ms) when the share of late
    // frames crosses a half; the measured median, on the camera's 1 ms clock, then falls between.
    // So the measurement is compared with the middle half of the truth (its 25th to 75th
    // percentiles), which on an idle machine are both the median: the test is as strict as before.
    auto quantile = [&](double q) { return truths[static_cast<std::size_t>(q * static_cast<double>(truths.size() - 1))]; };
    const double low = quantile(0.25);
    const double high = quantile(0.75);
    INFO("added " << added * 1000 << " ms: truth " << truth * 1000 << " ms (25-75%: " << low * 1000 << "-" << high * 1000
                  << ", mean " << truth_mean * 1000 << "), median " << r.median * 1000 << " ms (sd " << r.sd * 1000
                  << "), alignment " << r.alignment * 1000 << " ms, velocity " << r.velocity_median * 1000
                  << " ms, updates " << r.updates);
    REQUIRE(r.updates > 50);
    REQUIRE(truth > 0);
    // The camera samples at 1 kHz, so each measured update is within about 1 ms of the display:
    // the median within 2 ms of the truth's middle half.
    REQUIRE(r.median > low - 0.002);
    REQUIRE(r.median < high + 0.002);
    // The alignment is a least-squares fit, so it follows the mean latency (which differs from the
    // median when some frames miss the render deadline, e.g. on a loaded machine).
    REQUIRE(std::abs(r.alignment - truth_mean) < 0.002);
    if (added == 0.0) {
      base_measured = r.median;
      base_low = low;
      base_high = high;
    } else {
      // The paper's validation: the added delay shows up in the measurement, as in the truth
      // (within the truth's middle half, give or take the camera's 2 ms).
      REQUIRE(r.median - base_measured > (low - base_high) - 0.002);
      REQUIRE(r.median - base_measured < (high - base_low) + 0.002);
    }
  }
}
