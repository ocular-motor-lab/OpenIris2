// The analysis thread (PLUGINS-SPEC 7): an analysis plugin never delays the live path. The
// analysis shipped with OpenIris 2 (saccades and blinks) is tested with its plugin
// (plugins/events/tests).
#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <chrono>
#include <thread>

#include "openiris/analysis.hpp"
#include "openiris/tracker.hpp"

using namespace oi;

namespace {
// Takes 20 ms per sample while `slow_plugin_on`: far too slow for 500 Hz.
std::atomic<bool> slow_plugin_on{true};
std::atomic<int> slow_plugin_calls{0};
class SlowPlugin : public AnalysisPlugin {
 public:
  [[nodiscard]] std::string name() const override { return "test.slow"; }
  void declare(Declarations& d) override { d.describe("Slow (tests)", "For tests", "Sleeps.", "Sleeps 20 ms per sample."); }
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
