// Analysis plugins against known ground truth: synthetic saccades (every 0.6 s, 30 ms long) and
// scripted blinks.
#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <thread>

#include "openiris/analysis.hpp"
#include "openiris/synthetic.hpp"
#include "openiris/tracker.hpp"

using namespace oi;

namespace {

// Samples at 1000 Hz from the synthetic truth (pupil centroids, slight noise).
std::vector<Sample> synthetic_samples(double seconds, const SyntheticParams& p, double noise_px = 0.05) {
  std::vector<Sample> out;
  unsigned seed = 1;
  auto rnd = [&] {
    seed = seed * 1103515245u + 12345u;
    return ((seed >> 8) & 0xffff) / 65535.0 - 0.5;
  };
  for (int i = 0; i < static_cast<int>(seconds * 1000); ++i) {
    Sample s;
    s.frame_number = static_cast<std::uint64_t>(i);
    s.hw_timestamp = i / 1000.0;
    s.times.arrival = s.hw_timestamp;
    for (Eye e : kEyes) {
      auto& r = s.eyes[static_cast<std::size_t>(index(e))];
      const auto t = synthetic_truth(e, s.hw_timestamp, p);
      r.eye = e;
      r.tracked = true;
      r.hw_timestamp = s.hw_timestamp;
      r.pupil.status = Status::Good;
      r.pupil.cx = t.centroid_x + noise_px * rnd();
      r.pupil.cy = t.centroid_y + noise_px * rnd();
    }
    out.push_back(s);
  }
  return out;
}

}  // namespace

TEST_CASE("saccade detection finds the synthetic saccades, on time, without false alarms") {
  register_builtin_analysis();
  SyntheticParams p;
  const auto samples = synthetic_samples(12.0, p);
  std::vector<AnalysisPluginPtr> plugins;
  plugins.push_back(AnalysisRegistry::instance().create("saccades.velocity"));
  Settings settings;
  const auto events = run_analysis(samples, plugins, settings);

  // Truth: a saccade starts every 0.6 s; it's big enough to detect if the left pupil moves more
  // than 6 px between just before and just after it.
  int expected = 0, found = 0, false_alarms = 0;
  std::vector<double> onsets;
  for (const auto& e : events) {
    if (e.type == "saccade_start" && e.data["eye"] == "left") onsets.push_back(e.data["onset_t"].get<double>());
  }
  for (int k = 1; k < 20; ++k) {
    const double t0 = k * 0.6;
    const auto a = synthetic_truth(Eye::Left, t0 - 0.001, p);
    const auto b = synthetic_truth(Eye::Left, t0 + 0.031, p);
    if (std::hypot(b.centroid_x - a.centroid_x, b.centroid_y - a.centroid_y) < 6.0) continue;
    ++expected;
    for (double o : onsets) {
      if (std::abs(o - t0) < 0.006) {  // onset within 6 ms of the truth
        ++found;
        break;
      }
    }
  }
  for (double o : onsets) {
    const double nearest = std::round(o / 0.6) * 0.6;
    if (std::abs(o - nearest) > 0.02) ++false_alarms;
  }
  INFO("expected " << expected << ", found " << found << ", false alarms " << false_alarms << ", onsets " << onsets.size());
  REQUIRE(expected >= 8);
  REQUIRE(found == expected);
  REQUIRE(false_alarms == 0);
}

TEST_CASE("blink detection reports blinks longer than the minimum, with their duration") {
  register_builtin_analysis();
  SyntheticParams p;
  p.motion = 0;
  auto samples = synthetic_samples(2.0, p);
  // A 100 ms blink at 0.5 s, and a 5 ms dropout (noise) at 1.2 s.
  for (auto& s : samples) {
    const double t = s.hw_timestamp;
    if ((t >= 0.5 && t < 0.6) || (t >= 1.2 && t < 1.205)) {
      for (auto& r : s.eyes) r.pupil.status = Status::NoPupil;
    }
  }
  std::vector<AnalysisPluginPtr> plugins;
  plugins.push_back(AnalysisRegistry::instance().create("blinks.status"));
  Settings settings;
  const auto events = run_analysis(samples, plugins, settings);
  int starts = 0, ends = 0;
  for (const auto& e : events) {
    if (e.type == "blink_start") ++starts;
    if (e.type == "blink_end") {
      ++ends;
      REQUIRE(std::abs(e.data["duration_s"].get<double>() - 0.1) < 0.002);
    }
  }
  REQUIRE(starts == 2);  // one per eye: the 5 ms dropout isn't a blink
  REQUIRE(ends == 2);
}

TEST_CASE("live analysis: the tracker reports saccades as events while tracking") {
  Tracker t;
  REQUIRE(t.analysis_config().size() == 2);
  t.settings().set("source.synthetic.frame_rate", 500.0);
  t.start();
  const char* scale = std::getenv("OI_TEST_TIME_SCALE");
  std::this_thread::sleep_for(std::chrono::duration<double>(2.5 * (scale ? std::max(1.0, std::atof(scale)) : 1.0)));
  t.stop();
  int saccades = 0;
  for (const auto& e : t.recent_events()) {
    if (e.source == "saccades.velocity" && e.message.rfind("saccade_start", 0) == 0) ++saccades;
  }
  REQUIRE(saccades >= 2);  // a saccade every 0.6 s
  REQUIRE_THROWS_AS(t.set_analysis(Json::array({"no.such.plugin"})), CommandError);
  t.set_analysis(Json::array());
  REQUIRE(t.analysis_config().empty());
}

namespace {
// Takes 20 ms per sample while `slow_plugin_on`: far too slow for 500 Hz.
std::atomic<bool> slow_plugin_on{true};
class SlowPlugin : public AnalysisPlugin {
 public:
  [[nodiscard]] std::string name() const override { return "test.slow"; }
  void process(const Sample&, const SettingsSnapshot&, std::vector<AnalysisEvent>&) override {
    if (slow_plugin_on) std::this_thread::sleep_for(std::chrono::milliseconds(20));
  }
};
}  // namespace

TEST_CASE("a slow analysis plugin never delays the live path: it runs on its own thread and misses samples instead") {
  static const bool added = [] {
    AnalysisRegistry::instance().add({"test.slow", "Sleeps 5 ms per sample (tests).", [] { return std::make_unique<SlowPlugin>(); }});
    return true;
  }();
  (void)added;
  Tracker t;
  t.set_analysis(Json::array({"test.slow"}));
  t.settings().set("source.synthetic.frame_rate", 500.0);
  t.start();
  std::this_thread::sleep_for(std::chrono::seconds(3));
  const auto st = t.stats();
  slow_plugin_on = false;  // stopping lets the analysis thread finish its queue: make that quick
  t.stop();
  // Run inline, 20 ms per sample would hold the live path to 50 Hz: about 90% of frames skipped.
  // On its own thread the live path keeps up (a loaded machine may still skip some).
  REQUIRE(st.live_processed > 500);
  REQUIRE(st.live_skipped < st.live_processed);
  REQUIRE(st.analysis_dropped > 0);                   // the plugin couldn't keep up: counted
}
