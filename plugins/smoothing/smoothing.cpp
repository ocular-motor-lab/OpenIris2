// "gaze.smooth": each eye's angles in the head averaged over the samples within ±window of each one, a
// zero-phase moving average. The first step that reads ahead (PLUGINS-SPEC 23.3): it declares how
// far back and ahead it reads (one setting, both sides), and the core runs it that far behind the
// live path, beside it, handing it the samples before and after (ViewContext::past, ahead).
#include "smoothing.hpp"

#include <algorithm>
#include <cmath>
#include <memory>

#include "openiris/outputs.hpp"
#include "openiris/pipeline.hpp"
#include "smoothing/outputs.hpp"  // the plugin's own outputs (PLUGINS-SPEC 18.10)

namespace oi {

namespace {

class GazeSmooth : public Stage {
 public:
  [[nodiscard]] std::string name() const override { return "gaze.smooth"; }

  void declare(Declarations& d) override {
    d.describe("Smoothed gaze", "Eye angles averaged around each sample: zero phase",
               "Each eye's angles in the head, horizontal and vertical, averaged over the samples just before and just after each one: less noise, "
               "and no lag, since it reads as far ahead as back. Its outputs come that much later than the "
               "live path's (0.02 s by default); nothing else waits for them. Needs a gaze calibration.",
               "A zero-phase moving average of oi/eye/angles (h and v, the eye in the head; not the torsion) over ±window, the samples with good angles. "
               "It reads ahead (PLUGINS-SPEC 23.3): the core runs it `window` behind the newest frame set, off "
               "the live path. Where the samples stop before the window does (a recording's start or end, a "
               "seek), both sides are cut to the shorter one, so it stays zero phase, and the status is "
               "cut_short. Not measured when the sample's own angles aren't.");
    const std::string window = d.prefix() + "window";
    window_ = Param<double>{d.settings().declare_double(
        window, 0.02, 0.001, 0.5, "s",
        "How far back and how far ahead it averages each eye's gaze. Its outputs come this much later than "
        "the live path's. Read when tracking starts.", Live::Idle)};
    gaze_ = d.require<out::EyeAngles>("Each eye's angles in the head, from the calibration.");
    out_ = d.provide<out::smoothing::Gaze>("Each eye's angles, averaged over ±window.");
    d.reads_past_setting(window, "The samples just before: one half of the average.");
    d.reads_ahead_setting(window, "The samples just after: the other half, so the average has no lag (zero phase).");
  }

  void process(ViewContext& v) override {
    const auto here = v.get(gaze_);
    if (!here.good()) {
      // Its own angles aren't measured (a blink, no calibration yet): neither is the average.
      v.write(out_, here ? here.status() : Status::NotMeasured);
      return;
    }
    const double now = sample_time(v.sample.info);
    const double window = v.ahead.seconds();
    // Where the samples stop before the window does, both sides are cut to the shorter one.
    double half = window;
    const bool cut = v.past.cut() || v.ahead.cut();
    if (v.past.cut()) half = std::min(half, v.past.count() > 0 ? now - sample_time(v.past.at(v.past.count())->info) : 0.0);
    if (v.ahead.cut()) half = std::min(half, v.ahead.count() > 0 ? sample_time(v.ahead.at(v.ahead.count())->info) - now : 0.0);
    const int eye = v.instance(Scope::Eye);
    double h = here->h, vv = here->v;
    int n = 1;
    auto add = [&](const SampleBlock* s) {
      if (!s || std::abs(sample_time(s->info) - now) > half + 1e-6) return false;
      const auto g = s->get(gaze_, eye);
      if (g.good()) {
        h += g->h;
        vv += g->v;
        ++n;
      }
      return true;
    };
    for (int k = 1; k <= v.past.count() && add(v.past.at(k)); ++k) {
    }
    for (int k = 1; k <= v.ahead.count() && add(v.ahead.at(k)); ++k) {
    }
    auto& o = v.write(out_, cut ? Status::CutShort : Status::Good);
    o.h = h / n;
    o.v = vv / n;
    o.window = half;
    o.samples = n;
  }

 private:
  Param<double> window_;
  In<out::EyeAngles> gaze_;
  Out<out::smoothing::Gaze> out_;
};

}  // namespace

void register_smoothing_steps() {
  StageRegistry::instance().add(
      {"gaze.smooth", "Eye angles averaged around each sample: zero phase", [] { return std::make_unique<GazeSmooth>(); }});
}

}  // namespace oi
