// The events plugin against known ground truth: synthetic saccades (every 0.6 s, 30 ms long) and
// scripted blinks. Its analysis comes from the loaded plugin, as in the programs. Saccades read the
// gaze of both eyes together (PLUGINS-SPEC 7); blinks, each eye's pupil.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <thread>

#include "rig_support.hpp"
#include "openiris/analysis.hpp"
#include "openiris/plugin_loader.hpp"
#include "openiris/synthetic.hpp"
#include "openiris/tracker.hpp"

using namespace oi;

namespace {

constexpr const char* kThreshold = "analysis.events.saccades.velocity.threshold";
constexpr double kSyntheticThreshold = 100.0;  // deg/s

// Where the synthetic eyes look (deg) for a pupil at (x, y): they turn the pupil 150 px per unit sine
// around where it is looking straight ahead.
std::pair<double, double> gaze_of(Eye e, double x, double y, const SyntheticParams& p) {
  double x0 = 0, y0 = 0;
  synthetic_gaze_position(e, 0, 0, p, x0, y0);
  auto angle = [](double d) { return std::asin(std::clamp(d / 150.0, -1.0, 1.0)) * kDegPerRad; };
  return {angle(x - x0), angle(y0 - y)};
}

// Samples as the live path makes them (PLUGINS-SPEC 3.10): a pupil stage provides the pupil center
// of two views (left, right), a calibration the gaze of both eyes together, and the analysis
// plugins come after them.
struct Run {
  Settings settings;
  std::vector<AnalysisPtr> plugins;
  Out<out::PupilCenter> center;
  Out<out::GazeConjugateAngles> gaze;
  SampleLayoutPtr layout;
  std::vector<std::unique_ptr<SampleBlock>> samples;

  explicit Run(const std::vector<std::string>& names) {
    load_plugins();
    for (const auto& n : names) plugins.push_back(AnalysisRegistry::instance().create(n));
    Declarations pupil(settings, "test.", "oi.test.pupil", 0);
    center = pupil.provide<out::PupilCenter>();
    Declarations calibration(settings, "test.", "oi.test.gaze", 1);
    gaze = calibration.provide<out::GazeConjugateAngles>();
    std::vector<ComponentDeclaration> declarations{pupil.take(), calibration.take()};
    for (auto& d : declare_analysis(plugins, settings, 2)) declarations.push_back(std::move(d));
    layout = SampleLayout::build(declarations, {Eye::Left, Eye::Right});
    // The synthetic eyes' smooth movement reaches about 70°/s, faster than real pursuit: above the
    // default threshold (30°/s), below their saccades.
    if (settings.index_of(kThreshold) >= 0) settings.set(kThreshold, kSyntheticThreshold);
  }

  /// Both eyes' gaze lost on this sample (a blink of both, no calibration yet).
  void lose_gaze(SampleBlock& s) const { s.write(gaze, 0, Status::NotMeasured); }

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
      double h = 0, v = 0;
      for (Eye e : kEyes) {
        const int view_index = layout->view_of(e);
        auto& view = s->info.views[static_cast<std::size_t>(view_index)];
        view.tracked = true;
        view.hw_timestamp = s->info.hw_timestamp;
        const auto t = synthetic_truth(e, s->info.hw_timestamp, p);
        const double x = t.centroid_x + noise_px * rnd(), y = t.centroid_y + noise_px * rnd();
        s->set(center, view_index, {.center = {x, y}}, Status::Good);
        const auto [eh, ev] = gaze_of(e, x, y, p);
        h += eh / kEyeCount;
        v += ev / kEyeCount;
      }
      s->set(gaze, 0, {.h = h, .v = v}, Status::Good);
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
  Run run({"events.saccades.velocity"});
  run.synthetic(12.0, p);
  const auto events = run.analyze();

  // Truth: a saccade starts every 0.6 s; it's big enough to detect if the gaze moves more than 2°
  // between just before and just after it.
  auto gaze_at = [&](double t) {
    double h = 0, v = 0;
    for (Eye e : kEyes) {
      const auto truth = synthetic_truth(e, t, p);
      const auto [eh, ev] = gaze_of(e, truth.centroid_x, truth.centroid_y, p);
      h += eh / kEyeCount;
      v += ev / kEyeCount;
    }
    return std::pair{h, v};
  };
  int expected = 0, found = 0, false_alarms = 0;
  std::vector<double> onsets;
  for (const auto& e : events) {
    if (e.type == "saccade_start") {
      REQUIRE(e.data["eye"] == "both");
      onsets.push_back(e.data["onset_t"].get<double>());
    }
  }
  for (int k = 1; k < 20; ++k) {
    const double t0 = k * 0.6;
    const auto [ah, av] = gaze_at(t0 - 0.001);
    const auto [bh, bv] = gaze_at(t0 + 0.031);
    if (std::hypot(bh - ah, bv - av) < 2.0) continue;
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
  Run run({"events.blinks.status"});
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
  Run run({"events.saccades.velocity"});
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
  SECTION("a saccade during which the gaze is lost") {
    SyntheticParams p;
    Run run({"events.saccades.velocity"});
    run.synthetic(1.0, p);
    // The gaze lost partway through the saccade at 0.6 s, after its start was announced.
    for (auto& s : run.samples) {
      const double t = s->info.hw_timestamp;
      if (t >= 0.612 && t < 0.640) run.lose_gaze(*s);
    }
    int open = 0;
    bool lost = false;
    for (const auto& e : run.analyze()) {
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
    Run run({"events.blinks.status"});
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
    Run run({"events.saccades.velocity", "events.blinks.status"});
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
    REQUIRE(saccades == 1);  // both eyes' gaze: the left eye's still gives it
    REQUIRE(blinks == 1);
  }
}

TEST_CASE("live analysis: the tracker reports saccades as events while tracking, once gaze is calibrated", "[slow]") {
  Tracker t;
  test::use_rig_of_source(t);  // the rig is the profile's: this test's source draws with its own
  REQUIRE(t.analysis_config().size() == 2);
  t.settings().set("source.synthetic.frame_rate", 500.0);
  // The synthetic eyes' rig: 150 px per unit sine of an average eye (10.4 mm): 0.0693 mm per pixel.
  t.settings().set(kThreshold, kSyntheticThreshold);
  t.start();
  auto saccades = [&] {
    int n = 0;
    for (const auto& e : t.recent_events()) {
      if (e.source == "events.saccades.velocity" && e.message.rfind("saccade_start", 0) == 0) ++n;
    }
    return n;
  };
  const char* scale = std::getenv("OI_TEST_TIME_SCALE");
  const double slow = scale ? std::max(1.0, std::atof(scale)) : 1.0;
  std::this_thread::sleep_for(std::chrono::duration<double>(1.3 * slow));
  REQUIRE(saccades() == 0);  // no gaze before a calibration: no saccades
  // One target gives gaze (the 3D eye model from an average eye, PLUGINS-SPEC 8.8).
  t.commands().invoke("calibration.start", {{"component", "oi.gaze.model_fit"}, {"procedure", "one_point"}});
  const auto until = std::chrono::steady_clock::now() + std::chrono::duration<double>(20.0 * slow);
  while (t.calibration_status()["active"] == true && std::chrono::steady_clock::now() < until) {
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
  }
  REQUIRE(t.calibration_status()["result"]["ok"] == true);
  // A saccade every 0.6 s: two within a few seconds, even with the computer busy.
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::duration<double>(6.0 * slow);
  while (saccades() < 2 && std::chrono::steady_clock::now() < deadline) {
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
  }
  t.stop();
  REQUIRE(saccades() >= 2);
  REQUIRE_THROWS_AS(t.set_analysis(Json::array({"no.such.component"})), CommandError);
  t.set_analysis(Json::array());
  REQUIRE(t.analysis_config().empty());
}

