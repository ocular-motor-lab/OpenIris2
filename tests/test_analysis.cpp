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

// Samples as the live path makes them (PLUGINS-SPEC 3.10): a pupil stage provides the pupil center
// of two views (left, right), and the analysis plugins come after it.
struct Run {
  Settings settings;
  std::vector<AnalysisPluginPtr> plugins;
  Out<out::PupilCenter> center;
  SampleLayoutPtr layout;
  std::vector<std::unique_ptr<SampleBlock>> samples;

  explicit Run(const std::vector<std::string>& names) {
    register_builtin_analysis();
    for (const auto& n : names) plugins.push_back(AnalysisRegistry::instance().create(n));
    Declarations pupil(settings, "test.", "test.pupil", 0);
    center = pupil.provide<out::PupilCenter>();
    std::vector<PluginDeclaration> declarations{pupil.take()};
    for (auto& d : declare_analysis(plugins, settings, 1)) declarations.push_back(std::move(d));
    layout = SampleLayout::build(declarations, {Eye::Left, Eye::Right});
  }

  // Samples at 1000 Hz from the synthetic truth (pupil centroids, slight noise).
  void synthetic(double seconds, const SyntheticParams& p, double noise_px = 0.05) {
    unsigned seed = 1;
    auto rnd = [&] {
      seed = seed * 1103515245u + 12345u;
      return ((seed >> 8) & 0xffff) / 65535.0 - 0.5;
    };
    for (int i = 0; i < static_cast<int>(seconds * 1000); ++i) {
      auto s = SampleBlock::make(layout);
      s->info.frame_number = static_cast<std::uint64_t>(i);
      s->info.hw_timestamp = i / 1000.0;
      s->info.times.arrival = s->info.hw_timestamp;
      for (Eye e : kEyes) {
        const int v = layout->view_of(e);
        auto& view = s->info.views[static_cast<std::size_t>(v)];
        view.tracked = true;
        view.hw_timestamp = s->info.hw_timestamp;
        const auto t = synthetic_truth(e, s->info.hw_timestamp, p);
        s->set(center, v, {.center = {t.centroid_x + noise_px * rnd(), t.centroid_y + noise_px * rnd()}}, Status::Good);
      }
      samples.push_back(std::move(s));
    }
  }

  std::vector<AnalysisEvent> analyze() {
    std::vector<const SampleBlock*> in;
    for (const auto& s : samples) in.push_back(s.get());
    return run_analysis(in, plugins, settings);
  }
};

}  // namespace

TEST_CASE("saccade detection finds the synthetic saccades, on time, without false alarms") {
  SyntheticParams p;
  Run run({"saccades.velocity"});
  run.synthetic(12.0, p);
  const auto events = run.analyze();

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
  SyntheticParams p;
  p.motion = 0;
  Run run({"blinks.status"});
  run.synthetic(2.0, p);
  // A 100 ms blink at 0.5 s, and a 5 ms dropout (noise) at 1.2 s.
  for (auto& s : run.samples) {
    const double t = s->info.hw_timestamp;
    if ((t >= 0.5 && t < 0.6) || (t >= 1.2 && t < 1.205)) {
      for (Eye e : kEyes) s->write(run.center, run.layout->view_of(e), Status::NoPupil);
    }
  }
  const auto events = run.analyze();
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

TEST_CASE("analysis events are dated when they happened, not when they were decided") {
  SyntheticParams p;
  Run run({"saccades.velocity"});
  run.synthetic(3.0, p);  // here the host clock is the camera's: arrival = hw_timestamp
  int starts = 0;
  for (const auto& e : run.analyze()) {
    if (e.type != "saccade_start") continue;
    ++starts;
    // Decided a few ms in, dated back to the onset.
    REQUIRE(std::abs(e.time - e.data["onset_t"].get<double>()) < 1e-9);
    REQUIRE(e.time < static_cast<double>(e.frame_number) / 1000.0);
  }
  REQUIRE(starts >= 4);
}

TEST_CASE("every saccade or blink that started ends, and says why when it was cut short") {
  SECTION("a saccade during which the pupil is lost") {
    SyntheticParams p;
    Run run({"saccades.velocity"});
    run.synthetic(1.0, p);
    // The pupil lost partway through the saccade at 0.6 s, after its start was announced.
    for (auto& s : run.samples) {
      const double t = s->info.hw_timestamp;
      if (t >= 0.612 && t < 0.640) {
        for (Eye e : kEyes) s->write(run.center, run.layout->view_of(e), Status::NoPupil);
      }
    }
    int open = 0;
    bool lost = false;
    for (const auto& e : run.analyze()) {
      if (e.data["eye"] != "left") continue;
      if (e.type == "saccade_start") ++open;
      if (e.type == "saccade_end") {
        --open;
        if (e.data.value("ended", "") == "lost") lost = true;
      }
      REQUIRE(open >= 0);
      REQUIRE(open <= 1);
    }
    REQUIRE(open == 0);
    REQUIRE(lost);
  }
  SECTION("a blink longer than the maximum ends as too long, once") {
    SyntheticParams p;
    p.motion = 0;
    Run run({"blinks.status"});
    run.synthetic(3.0, p);
    for (auto& s : run.samples) {
      const double t = s->info.hw_timestamp;
      if (t >= 0.5 && t < 2.0) {
        for (Eye e : kEyes) s->write(run.center, run.layout->view_of(e), Status::NoPupil);
      }
    }
    int starts = 0, ends = 0;
    for (const auto& e : run.analyze()) {
      if (e.data["eye"] != "left") continue;
      if (e.type == "blink_start") ++starts;
      if (e.type == "blink_end") {
        ++ends;
        REQUIRE(e.data["ended"] == "too_long");
        REQUIRE(e.data["duration_s"].get<double>() > 1.0);
        REQUIRE(e.time < 1.6);  // when it became too long, not when the pupil came back
      }
    }
    REQUIRE(starts == 1);
    REQUIRE(ends == 1);
  }
  SECTION("what's going on when tracking stops, or the samples jump") {
    SyntheticParams p;
    Run run({"saccades.velocity", "blinks.status"});
    run.synthetic(0.62, p);  // stops in the middle of the saccade at 0.6 s
    for (auto& s : run.samples) {
      if (s->info.hw_timestamp >= 0.3) {  // and the right pupil lost since 0.3 s: a blink going on
        s->write(run.center, run.layout->view_of(Eye::Right), Status::NoPupil);
      }
    }
    auto events = run.analyze();
    std::vector<AnalysisEvent> closing;
    for (auto& plugin : run.plugins) plugin->close_spans(0.62, 620, closing);
    int saccades = 0, blinks = 0;
    for (const auto& e : closing) {
      REQUIRE(e.data["ended"] == "interrupted");
      saccades += e.type == "saccade_end";
      blinks += e.type == "blink_end";
    }
    REQUIRE(saccades == 1);  // the left eye's: the right one has no pupil
    REQUIRE(blinks == 1);
  }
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
std::atomic<int> slow_plugin_calls{0};
class SlowPlugin : public AnalysisPlugin {
 public:
  [[nodiscard]] std::string name() const override { return "test.slow"; }
  void declare(Declarations& d) override { d.describe("Slow (tests)", "Sleeps.", "Sleeps 20 ms per sample."); }
  void process(const SampleBlock&, const SettingsSnapshot&, std::vector<AnalysisEvent>&) override {
    ++slow_plugin_calls;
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
  const auto started = std::chrono::steady_clock::now();
  t.start();
  std::this_thread::sleep_for(std::chrono::seconds(3));
  const auto st = t.stats();
  const int analyzed = slow_plugin_calls.load();
  const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
  slow_plugin_on = false;  // stopping lets the analysis thread finish its queue: make that quick
  t.stop();
  // Run inline, 20 ms per sample would hold the live path to 50 Hz, however fast the machine: at
  // most seconds / 0.02 samples. On its own thread the live path isn't held back: it processes
  // well over that (twice, here), even on a loaded machine that skips some of the 500 Hz.
  const double inline_bound = seconds / 0.020;
  INFO("live processed " << st.live_processed << ", skipped " << st.live_skipped << "; analyzed " << analyzed
                         << ", dropped " << st.analysis_dropped << "; inline, at most " << inline_bound);
  REQUIRE(static_cast<double>(analyzed) <= inline_bound + 2);  // the plugin really is that slow
  REQUIRE(static_cast<double>(st.live_processed) > 2 * inline_bound);
  // What the plugin couldn't take waits in the analysis queue (1024 samples), then is dropped and
  // counted: dropped once more samples came than it analyzed and the queue holds.
  if (st.live_processed > static_cast<std::uint64_t>(analyzed) + 1024 + 50) REQUIRE(st.analysis_dropped > 0);
}
