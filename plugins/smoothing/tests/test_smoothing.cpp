// smoothing.gaze.smooth (PLUGINS-SPEC 23.8, step 3): each eye's gaze averaged over ±window, zero phase, run by
// the core's lookahead (lookahead.hpp) over samples made here: a gaze step writes known gaze, the
// smoothing step reads it back and ahead.
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <numbers>
#include <vector>

#include "openiris/lookahead.hpp"
#include "openiris/plugin_loader.hpp"
#include "openiris/settings.hpp"
#include "smoothing/outputs.hpp"

using namespace oi;
using Catch::Approx;

namespace {

/// One eye's view, a step that gives gaze (the live path's), and smoothing.gaze.smooth after it, reading
/// ahead: as the tracker lays them out (PLUGINS-SPEC 23.3).
struct Run {
  Settings settings;
  StagePtr smooth;
  Out<out::EyeAngles> gaze;
  SampleLayoutPtr layout;
  std::unique_ptr<SamplePool> pool;
  Lookaheads ahead;
  std::vector<SampleRef> out;  // what came out, in order

  explicit Run(double window_ms) {
    load_plugins();
    smooth = StageRegistry::instance().create("smoothing.gaze.smooth");
    REQUIRE(smooth);
    Declarations g(settings, "test.", "oi.test.gaze", 0);
    gaze = g.provide<out::EyeAngles>();
    Declarations s(settings, "pipeline.smoothing.gaze.smooth.", "smoothing.gaze.smooth", 1);
    smooth->declare(s);
    REQUIRE(s.declaration().reads_ahead);
    settings.set("pipeline.smoothing.gaze.smooth.window", window_ms / 1000.0);  // the setting is in seconds
    layout = SampleLayout::build({g.take(), s.take()}, {Eye::Left});
    REQUIRE(layout->ahead_count() == 1);
    pool = std::make_unique<SamplePool>(layout, 4096);
    AheadStep step;
    step.step = "smoothing.gaze.smooth";
    step.views = {smooth.get()};
    step.past = step.lookahead = step.delay = window_ms / 1000.0;
    ahead.configure({step}, 512, 0.001);
    ahead.add(ahead.all(), [this](const SampleRef& r) { out.push_back(r); });
  }

  /// A sample at t (s) whose gaze is (h, v), or not measured.
  void push(double t, double h, double v, bool good = true, bool jump = false) {
    SampleRef r = pool->acquire();
    REQUIRE(r);
    SampleBlock& b = *r.writable();
    b.info.hw_timestamp = t;
    b.info.frame_number = static_cast<std::uint64_t>(std::llround(t * 1000));
    b.info.discontinuity = jump;
    b.info.views[0].tracked = true;
    if (good) {
      auto& g = b.write(gaze, 0, Status::Good);
      g.h = h;
      g.v = v;
    } else {
      b.write(gaze, 0, Status::Blink);
    }
    const auto snap = settings.snapshot();
    ahead.push(r, *snap, nullptr);
  }
  void end() { ahead.flush(*settings.snapshot(), nullptr); }

  [[nodiscard]] Output<out::smoothing::Gaze> smoothed(std::size_t i) const { return out.at(i)->read<out::smoothing::Gaze>(Eye::Left); }
};

}  // namespace

TEST_CASE("smoothing.gaze.smooth: a ramp comes through unchanged, no lag; a sine loses its noise, not its phase") {
  Run run(20.0);
  // 1000 Hz, 1 s: a ramp of 50°/s and a 2 Hz sine of 5°, with noise of ±0.5° alternating.
  for (int i = 0; i < 1000; ++i) {
    const double t = i / 1000.0;
    const double noise = (i % 2 == 0 ? 0.5 : -0.5);
    run.push(t, 50.0 * t, 5.0 * std::sin(kTwoPi * 2 * t) + noise);
  }
  // 20 ms behind: the last 20 samples aren't out yet.
  REQUIRE(run.out.size() == 980);
  run.end();
  REQUIRE(run.out.size() == 1000);
  int checked = 0;
  for (std::size_t i = 100; i < 900; ++i) {
    const double t = static_cast<double>(i) / 1000.0;
    const auto s = run.smoothed(i);
    REQUIRE(s.good());
    CHECK(s->samples == 41.0);  // ±20 samples and this one
    CHECK(s->window == Approx(0.020));  // seconds
    CHECK(s->h == Approx(50.0 * t).margin(1e-9));  // no lag
    // The mean of a sine over ±20 ms is the sine times sinc: in phase, slightly smaller; the
    // alternating noise averages to ±0.5/41.
    const double sinc = std::sin(kTwoPi * 2 * 0.0205) / (kTwoPi * 2 * 0.0205);
    CHECK(s->v == Approx(5.0 * std::sin(kTwoPi * 2 * t) * sinc).margin(0.02));
    ++checked;
  }
  CHECK(checked == 800);
}

TEST_CASE("smoothing.gaze.smooth: at the start and the end the window is cut to the shorter side, and says so") {
  Run run(20.0);
  for (int i = 0; i < 200; ++i) run.push(i / 1000.0, 50.0 * i / 1000.0, 0.0);
  run.end();
  REQUIRE(run.out.size() == 200);
  // The first sample: nothing before it, so nothing after it either.
  CHECK(run.smoothed(0).status() == Status::CutShort);
  CHECK(run.smoothed(0)->samples == 1.0);
  // 5 ms in: ±5 ms.
  CHECK(run.smoothed(5).status() == Status::CutShort);
  CHECK(run.smoothed(5)->window == Approx(0.005));
  CHECK(run.smoothed(5)->samples == 11.0);
  CHECK(run.smoothed(5)->h == Approx(50.0 * 0.005).margin(1e-9));  // still no lag
  // Whole windows from 20 ms to 20 ms before the end.
  CHECK(run.smoothed(20).status() == Status::Good);
  CHECK(run.smoothed(179).status() == Status::Good);
  // The end: 3 ms left after sample 196.
  CHECK(run.smoothed(196).status() == Status::CutShort);
  CHECK(run.smoothed(196)->window == Approx(0.003));
  CHECK(run.smoothed(196)->h == Approx(50.0 * 0.196).margin(1e-9));
  CHECK(run.smoothed(199)->samples == 1.0);
}

TEST_CASE("smoothing.gaze.smooth: a blink isn't averaged in; a sample without gaze has none") {
  Run run(10.0);
  for (int i = 0; i < 100; ++i) run.push(i / 1000.0, 1.0, 2.0, i < 40 || i > 45);
  run.end();
  CHECK(run.smoothed(42).status() == Status::Blink);
  CHECK(run.smoothed(36).good());
  CHECK(run.smoothed(36)->samples == 21.0 - 6.0);  // ±10 ms, less the six blinking samples
  CHECK(run.smoothed(36)->h == Approx(1.0));
}

TEST_CASE("smoothing.gaze.smooth: across a seek the window ends, then fills again") {
  Run run(10.0);
  for (int i = 0; i < 50; ++i) run.push(i / 1000.0, 0.0, 0.0);
  // A seek back to 0.5 s: the samples before it are done with what there was.
  for (int i = 0; i < 50; ++i) run.push(0.5 + i / 1000.0, 10.0, 0.0, true, i == 0);
  run.end();
  REQUIRE(run.out.size() == 100);
  CHECK(run.smoothed(45).status() == Status::CutShort);  // 4 ms left before the seek
  CHECK(run.smoothed(45)->h == Approx(0.0));             // nothing from after it
  CHECK(run.smoothed(50).status() == Status::CutShort);  // nothing before, after the seek
  CHECK(run.smoothed(50)->h == Approx(10.0));
  CHECK(run.smoothed(65).status() == Status::Good);      // filled again
}
