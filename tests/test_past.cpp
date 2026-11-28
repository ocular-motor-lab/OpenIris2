// The window of the past (PLUGINS-SPEC 23.3): steps declare how far back they read; the core keeps
// the samples before this one and hands each step only as far back as it declared.
#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <chrono>
#include <cmath>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "openiris/past.hpp"
#include "openiris/pipeline.hpp"
#include "openiris/settings.hpp"
#include "openiris/tracker.hpp"

using namespace oi;

namespace {

/// A layout with one output, as one step would declare it.
SampleLayoutPtr one_output_layout(Settings& settings, Out<out::EyelidsOpening>& out) {
  Declarations d(settings, "test.", "test", 0);
  out = d.provide<out::EyelidsOpening>();
  return SampleLayout::build({d.take()}, {Eye::Left});
}

/// A sample of `pool` taken at `t` seconds, its output saying `value`.
SampleRef sample_at(SamplePool& pool, Out<out::EyelidsOpening> out, double t, double value) {
  SampleRef r = pool.acquire();
  REQUIRE(r);
  r.writable()->info.hw_timestamp = t;
  r.writable()->write(out, 0, Status::Good).upper = value;
  return r;
}

bool wait_for(const std::function<bool()>& done, double seconds) {
  const auto end = std::chrono::steady_clock::now() + std::chrono::duration<double>(seconds);
  while (std::chrono::steady_clock::now() < end) {
    if (done()) return true;
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  return done();
}

}  // namespace

TEST_CASE("past: the samples kept, newest first, and a step's window by time") {
  Settings settings;
  Out<out::EyelidsOpening> out;
  const auto layout = one_output_layout(settings, out);
  SamplePool pool(layout, 16);
  PastSamples past;
  past.reserve(5);
  REQUIRE(past.capacity() == 5);
  for (int i = 0; i < 8; ++i) past.push(sample_at(pool, out, i * 0.010, i));  // 100 Hz
  // Only the newest five are kept; the others went back to the pool.
  REQUIRE(past.size() == 5);
  REQUIRE(pool.available() == 16 - 5);
  for (std::size_t k = 0; k < 5; ++k) REQUIRE(past.at(k).get(out)->upper == 7.0 - static_cast<double>(k));

  // A step processing the sample at 80 ms, with a window of 30 ms, sees 70, 60 and 50 ms.
  const Past w(&past, 0.030, 0.080, 0.010);
  REQUIRE(w.count() == 3);
  REQUIRE(w.at(1)->get(out)->upper == 7.0);
  REQUIRE(w.at(3)->get(out)->upper == 5.0);
  REQUIRE(w.at(0) == nullptr);
  REQUIRE(w.at(4) == nullptr);
  // A window longer than what's kept sees what's kept.
  REQUIRE(Past(&past, 10.0, 0.080, 0.010).count() == 5);
  // No window: nothing.
  REQUIRE(Past(&past, 0.0, 0.080, 0.010).count() == 0);
  REQUIRE(Past{}.count() == 0);
}

TEST_CASE("past: samples without times count by the frame period; clearing lets every sample go") {
  Settings settings;
  Out<out::EyelidsOpening> out;
  const auto layout = one_output_layout(settings, out);
  SamplePool pool(layout, 16);
  PastSamples past;
  past.reserve(10);
  for (int i = 0; i < 6; ++i) past.push(sample_at(pool, out, kNaN, i));
  // 25 ms at 100 Hz: two whole frame periods.
  REQUIRE(Past(&past, 0.025, kNaN, 0.010).count() == 2);
  past.clear();
  REQUIRE(past.size() == 0);
  REQUIRE(pool.available() == 16);
  REQUIRE(Past(&past, 1.0, 0.0, 0.010).count() == 0);
}

TEST_CASE("past: a sample of another layout (the profile changed) empties the window first") {
  Settings settings;
  Out<out::EyelidsOpening> out;
  const auto a = one_output_layout(settings, out);
  const auto b = one_output_layout(settings, out);
  SamplePool pa(a, 4);
  SamplePool pb(b, 4);
  PastSamples past;
  past.reserve(4);
  past.push(sample_at(pa, out, 0.0, 1));
  past.push(sample_at(pa, out, 0.01, 2));
  past.push(sample_at(pb, out, 0.02, 3));
  REQUIRE(past.size() == 1);
  REQUIRE(pa.available() == 4);
  REQUIRE(past.at(0).get(out)->upper == 3.0);
}

namespace {

/// Writes its frame's number into its own output, and checks what it reads back from the past: each
/// earlier sample's number, one less each step back, and how many there were.
class PastProbe : public Stage {
 public:
  explicit PastProbe(std::string name, double ms, bool from_setting) : name_(std::move(name)), ms_(ms), from_setting_(from_setting) {}
  [[nodiscard]] std::string name() const override { return name_; }
  void declare(Declarations& d) override {
    d.describe("Past probe (tests)", "For tests", "Reads its own earlier outputs.", "For tests.");
    out_ = d.provide<out::EyelidsOpening>("Its frame's number, in `upper`.");
    if (from_setting_) {
      d.settings().declare_double(d.prefix() + "window", ms_ / 1000.0, 0.0, 1.0, "s", "How far back it reads (seconds, as every window setting).");
      d.reads_past_setting(d.prefix() + "window", "Its own earlier numbers.");
    } else if (ms_ > 0) {
      d.reads_past(ms_, "Its own earlier numbers.");
    }
  }
  void process(ViewContext& v) override {
    const auto frame = static_cast<double>(v.sample.info.frame_number);
    v.write(out_, Status::Good).upper = frame;
    std::lock_guard lock(mutex_);
    ++frames_;
    max_count_ = std::max(max_count_, v.past.count());
    if (v.past.at(v.past.count() + 1) != nullptr) ++wrong_;
    for (int k = 1; k <= v.past.count(); ++k) {
      const auto earlier = v.past.at(k)->get(out_, v.view);
      if (!earlier.good() || earlier->upper != frame - k) ++wrong_;
      if (sample_time(v.sample.info) - sample_time(v.past.at(k)->info) > v.past.seconds() + 1e-6) ++wrong_;
    }
  }
  struct Seen {
    int frames = 0, max_count = 0, wrong = 0;
  };
  static Seen seen(const std::string& name) {
    std::lock_guard lock(mutex_);
    (void)name;
    return {frames_, max_count_, wrong_};
  }
  static void forget() {
    std::lock_guard lock(mutex_);
    frames_ = max_count_ = wrong_ = 0;
  }

 private:
  std::string name_;
  double ms_;
  bool from_setting_;
  Out<out::EyelidsOpening> out_;
  static inline std::mutex mutex_;
  static inline int frames_ = 0, max_count_ = 0, wrong_ = 0;
};

void register_probes() {
  static const bool done = [] {
    StageRegistry::instance().add({"test.past_20ms", "", [] { return std::make_unique<PastProbe>("test.past_20ms", 20.0, false); }});
    StageRegistry::instance().add({"test.past_none", "", [] { return std::make_unique<PastProbe>("test.past_none", 0.0, false); }});
    StageRegistry::instance().add({"test.past_setting", "", [] { return std::make_unique<PastProbe>("test.past_setting", 10.0, true); }});
    return true;
  }();
  (void)done;
}

/// Tracks synthetic eyes at 1000 Hz, as fast as possible, with `step` among the eye steps, for a
/// few hundred frames; what the step saw.
PastProbe::Seen run(const std::string& step) {
  register_probes();
  PastProbe::forget();
  Tracker t;
  t.settings().set("source.synthetic.frame_rate", 1000.0);
  t.add_step(step);
  REQUIRE(t.plugin_problems().empty());
  t.start(Pacing::AsFastAsPossible);
  REQUIRE(wait_for([&] { return PastProbe::seen(step).frames >= 600; }, 30.0));
  t.stop();
  return PastProbe::seen(step);
}

}  // namespace

TEST_CASE("past: a step reads its own outputs of the samples before, as far back as it declared") {
  // 20 ms at 1000 Hz: the 20 samples before this one, each its frame's number, one less each step.
  const auto seen = run("test.past_20ms");
  CHECK(seen.wrong == 0);
  CHECK(seen.max_count == 20);
}

TEST_CASE("past: a step that declares no window sees none") {
  const auto seen = run("test.past_none");
  CHECK(seen.wrong == 0);
  CHECK(seen.max_count == 0);
}

TEST_CASE("past: a step's window can come from one of its own settings, read at Start") {
  const auto seen = run("test.past_setting");  // 10 ms
  CHECK(seen.wrong == 0);
  CHECK(seen.max_count == 10);
}
