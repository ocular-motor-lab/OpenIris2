// How long each step takes (SPEC 17.3): the rings, the engine's numbers for steps that sleep a known time (live, reading ahead,
// analysis), parts that add up to the process time, the recording's summary, and what the measuring itself costs.
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <thread>

#include "openiris/analysis.hpp"
#include "openiris/clock.hpp"
#include "openiris/lookahead.hpp"
#include "openiris/pipeline.hpp"
#include "openiris/step_timing.hpp"
#include "openiris/tracker.hpp"
#include "test_family.hpp"

using namespace oi;
using Catch::Approx;
namespace fs = std::filesystem;

namespace {

bool wait_for(const std::function<bool()>& done, double seconds) {
  const double end = now() + seconds;
  while (now() < end) {
    if (done()) return true;
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  return done();
}

void sleep_ms(double ms) { std::this_thread::sleep_for(std::chrono::duration<double, std::milli>(ms)); }

// Each takes 2, 1, 1 and 1 ms.
class SleepSet : public FrameSetStage {
 public:
  void declare(Declarations& d) override {
    d.describe("Sleeps (tests)", "For tests", "Sleeps 2 ms.", "For tests.");
    head_ = d.provide<out::HeadAngles>();
  }
  void process(FrameSetContext& c) override {
    sleep_ms(2.0);
    c.sample.write(head_, 0, Status::Good);
  }

 private:
  Out<out::HeadAngles> head_;
};

class SleepEye : public Stage {
 public:
  void declare(Declarations& d) override {
    d.describe("Sleeps (tests)", "For tests", "Sleeps 1 ms.", "For tests.");
    out_ = d.provide<out::IrisSize>("A number.");
  }
  void process(ViewContext& v) override {
    sleep_ms(1.0);
    v.write(out_, Status::Good).diameter = 1.0;
  }

 private:
  Out<out::IrisSize> out_;
};

class SleepAhead : public Stage {
 public:
  void declare(Declarations& d) override {
    d.describe("Sleeps ahead (tests)", "For tests", "Reads ahead and sleeps 1 ms.", "For tests.");
    in_ = d.require<out::IrisSize>("A number.");
    out_ = d.provide<out::EyelidsOpening>("A number.");
    d.reads_ahead(5, "The frames after.");
  }
  void process(ViewContext& v) override {
    sleep_ms(1.0);
    v.write(out_, Status::Good).upper = 1.0;
  }

 private:
  In<out::IrisSize> in_;
  Out<out::EyelidsOpening> out_;
};

class SleepAnalysis : public Analysis {
 public:
  void declare(Declarations& d) override { d.describe("Sleeps (tests)", "For tests", "Sleeps 1 ms.", "For tests."); }
  void process(const SampleBlock&, const SettingsSnapshot&, std::vector<AnalysisEvent>&) override { sleep_ms(1.0); }
};

// Nothing: what the pipeline's own timing costs shows against it.
class Noop : public Stage {
 public:
  void declare(Declarations& d) override { d.describe("Nothing (tests)", "For tests", "Does nothing.", "For tests."); }
  void process(ViewContext&) override {}
};

void register_sleepers() {
  static const bool done = [] {
    declare_test_family();
    FrameSetStageRegistry::instance().add({"test", "sleep_set", "", [] { return std::make_unique<SleepSet>(); }});
    StageRegistry::instance().add({"test", "sleep_eye", "", [] { return std::make_unique<SleepEye>(); }});
    StageRegistry::instance().add({"test", "sleep_ahead", "", [] { return std::make_unique<SleepAhead>(); }});
    AnalysisRegistry::instance().add({"test", "sleep_analysis", "Sleeps 1 ms per sample (tests).", [] { return std::make_unique<SleepAnalysis>(); }});
    return true;
  }();
  (void)done;
}

/// The entry of `list` that has all of these members.
const Json* find_entry(const Json& list, const std::string& kind, const std::string& step = "", int view = -1) {
  for (const auto& e : list) {
    if (e.value("kind", "") != kind) continue;
    if (!step.empty() && e.value("step", "") != step) continue;
    if (view >= 0 && e.value("view", -1) != view) continue;
    return &e;
  }
  return nullptr;
}

double mean_ms(const Json* entry) { return entry && entry->at("mean_ms").is_number() ? entry->at("mean_ms").get<double>() : kNaN; }

}  // namespace

TEST_CASE("step timing: a ring gives the mean over a window of records, and over everything since a mark") {
  // Two columns; the second did not run in every record.
  TimingRing ring(2, 100);
  CHECK(std::isnan(ring.newest()));
  CHECK(ring.window(0).records == 0);
  for (int i = 0; i < 10; ++i) {
    const double record[2] = {1.0 + i, i % 2 == 0 ? 0.5 : kNaN};
    ring.push(100.0 + i, record);
  }
  CHECK(ring.newest() == 109.0);
  const TimingSums all = ring.window(0);
  CHECK(all.records == 10);
  CHECK(all.sum[0] == Approx(55.0));
  CHECK(all.ran[1] == 5);
  CHECK(all.sum[1] == Approx(2.5));
  CHECK(all.first_time == 100.0);
  const TimingSums last = ring.window(107.0);  // the records made at 107, 108 and 109
  CHECK(last.records == 3);
  CHECK(last.sum[0] == Approx(8.0 + 9.0 + 10.0));
  CHECK(last.ran[1] == 1);
  // The ring keeps its capacity's worth, less a margin the writer may be overwriting: the mean is of the newest.
  const TimingSums start = ring.totals();
  for (int i = 0; i < 500; ++i) {
    const double record[2] = {2.0, 2.0};
    ring.push(200.0 + i, record);
  }
  const TimingSums window = ring.window(0);
  CHECK(window.records < 100);
  CHECK(window.records > 60);
  CHECK(window.sum[0] / static_cast<double>(window.ran[0]) == Approx(2.0));
  // Over everything since a mark: exact, however much the ring forgot.
  const TimingSums end = ring.totals();
  CHECK(end.records - start.records == 500);
  CHECK(end.sum[0] - start.sum[0] == Approx(1000.0));
  CHECK(end.ran[1] - start.ran[1] == 500);
}

TEST_CASE("step timing: the engine says nothing before tracking, then each step's time") {
  register_sleepers();
  Tracker t;
  CHECK(t.commands().invoke("pipeline.timing") == Json{{"tracking", false}});
  CHECK_THROWS_AS(t.commands().invoke("pipeline.timing", {{"seconds", 0}}), CommandError);
  CHECK(t.commands().is_query("pipeline.timing"));

  t.add_step("oi.test.sleep_set");
  t.add_step("oi.test.sleep_eye");
  t.add_step("oi.test.sleep_ahead");
  t.set_analysis(Json::array({"oi.test.sleep_analysis"}));
  REQUIRE(t.plugin_problems().empty());
  const fs::path data = fs::temp_directory_path() / ("openiris_step_timing_" + std::to_string(static_cast<long long>(now() * 1e6)));
  fs::create_directories(data);
  t.settings().set("source.cameras.synthetic.frame_rate", 100.0);
  t.settings().set("recording.folder", data.string());
  t.start();
  REQUIRE(wait_for([&] { return t.stats().live_processed > 60; }, 20));
  const std::string folder = t.commands().invoke("recording.start", {{"name", "timing"}}).at("folder").get<std::string>();
  REQUIRE(wait_for([&] { return t.stats().recorder.framesets_written > 60; }, 20));
  const Json shorter = t.commands().invoke("pipeline.timing", {{"seconds", 0.3}});
  const Json r = t.commands().invoke("pipeline.timing");
  CHECK(r["tracking"] == true);
  t.commands().invoke("recording.stop");
  t.stop();

  INFO(r.dump(1));
  CHECK(r["window_s"] == kStepTimingSeconds);
  // The cameras' nominal period, as the source reported it at the start (the synthetic source reports its default rate until it has
  // drawn a frame, whatever the setting was edited to: the shares are of that).
  const double period_ms = r["period_ms"].get<double>();
  CHECK(period_ms > 0);
  const std::uint64_t frames = r["frames"].get<std::uint64_t>();
  REQUIRE(frames > 100);
  CHECK(r["span_s"].get<double>() > 0.9);
  // A shorter window is fewer frames.
  CHECK(shorter["frames"].get<std::uint64_t>() < frames);
  CHECK(shorter["window_s"] == 0.3);

  const Json& live = r["live"];
  const double process = live["process_ms"].get<double>();
  CHECK(process > 3.0);  // the frame-set step's 2 ms and the eye step's 1 ms at least

  // A step that sleeps a known time reports about that time (a sleep takes at least that, and a loaded machine adds some).
  const Json* set = find_entry(live["parts"], "frame_set", "oi.test.sleep_set");
  REQUIRE(set);
  CHECK(mean_ms(set) >= 2.0);
  CHECK(mean_ms(set) < 5.0);
  CHECK((*set)["ran"].get<double>() > 0.99);
  const Json* eye_left = find_entry(live["eye_steps"], "eye", "oi.test.sleep_eye", 0);
  const Json* eye_right = find_entry(live["eye_steps"], "eye", "oi.test.sleep_eye", 1);
  REQUIRE(eye_left);
  REQUIRE(eye_right);
  CHECK((*eye_left)["eye"] == "left");
  CHECK((*eye_right)["eye"] == "right");
  for (const Json* e : {eye_left, eye_right}) {
    CHECK(mean_ms(e) >= 1.0);
    CHECK(mean_ms(e) < 4.0);
  }
  // The eyes run at the same time: the frame waited for the slower eye, whose steps sum to what the part says (at least each eye's).
  const Json* eyes = find_entry(live["parts"], "eyes");
  REQUIRE(eyes);
  CHECK(mean_ms(eyes) >= 1.0);
  double left_sum = 0, right_sum = 0;
  for (const auto& e : live["eye_steps"]) {
    if (e["eye"] == "left" && e["mean_ms"].is_number()) left_sum += e["mean_ms"].get<double>() * e["ran"].get<double>();
    if (e["eye"] == "right" && e["mean_ms"].is_number()) right_sum += e["mean_ms"].get<double>() * e["ran"].get<double>();
  }
  CHECK(mean_ms(eyes) >= std::max(left_sum, right_sum) - 1e-6);
  CHECK(mean_ms(eyes) <= left_sum + right_sum + 1e-6);

  // The parts add up to the process time: their means (each over the frames it ran on) times how often it ran, and their shares.
  double parts_ms = 0, parts_share = 0;
  for (const auto& p : live["parts"]) {
    parts_ms += p["mean_ms"].get<double>() * p["ran"].get<double>();
    parts_share += p["share"].get<double>();
  }
  CHECK(parts_ms == Approx(process).epsilon(1e-6));
  CHECK(parts_share == Approx(live["share"].get<double>()).epsilon(1e-6));
  CHECK(live["share"].get<double>() == Approx(process / period_ms).epsilon(1e-6));  // of the frame period the cameras' rate gives
  // In the order the live thread does them.
  {
    std::vector<std::string> kinds;
    for (const auto& p : live["parts"]) kinds.push_back(p["kind"].get<std::string>());
    CHECK(kinds == std::vector<std::string>{"frame_set", "eyes", "calibration", "other"});  // the default profile has the eye model
  }
  const Json* other = find_entry(live["parts"], "other");
  REQUIRE(other);
  CHECK(mean_ms(other) > -1e-9);  // what is left is never less than nothing
  CHECK(mean_ms(other) < process);

  // Off the live path: each on its thread, each view of a step that reads ahead.
  const Json& off = r["off_path"];
  const Json* ahead_left = find_entry(off, "read_ahead", "oi.test.sleep_ahead", 0);
  REQUIRE(ahead_left);
  CHECK((*ahead_left)["thread"] == "read_ahead");
  CHECK(mean_ms(ahead_left) >= 1.0);
  CHECK(mean_ms(ahead_left) < 4.0);
  const Json* analysis = find_entry(off, "analysis", "oi.test.sleep_analysis");
  REQUIRE(analysis);
  CHECK((*analysis)["thread"] == "analysis");
  CHECK(mean_ms(analysis) >= 1.0);
  CHECK(mean_ms(analysis) < 4.0);

  // The recording says how long each step took over the whole recording: the same figures, from its start to its stop.
  Json side;
  {
    std::ifstream in(fs::path(folder) / "timing_samples.json");
    side = Json::parse(in);
  }
  REQUIRE(side["summary"].contains("step_timing"));
  const Json& recorded = side["summary"]["step_timing"];
  CHECK(recorded["frames"].get<std::uint64_t>() > 50);
  const Json* recorded_set = find_entry(recorded["live"]["parts"], "frame_set", "oi.test.sleep_set");
  REQUIRE(recorded_set);
  CHECK(mean_ms(recorded_set) >= 2.0);
  CHECK(mean_ms(recorded_set) < 5.0);
  CHECK(find_entry(recorded["off_path"], "read_ahead", "oi.test.sleep_ahead", 1));
  fs::remove_all(data);
}

TEST_CASE("step timing: what the measuring costs, per frame, against what a frame takes") {
  register_sleepers();
  // The clock read each step costs, and what a record costs, as they are made here, the least of several runs (other programs
  // load this machine; a run only ever takes longer than it must).
  auto least = [](const std::function<double()>& run) {
    double best = 1e9;
    for (int i = 0; i < 7; ++i) best = std::min(best, run());
    return best;
  };
  constexpr int kReads = 200000;
  const double clock_ns = least([&] {
    volatile double sink = 0;
    const double began = now();
    for (int i = 0; i < kReads; ++i) sink = sink + now();
    return (now() - began) / kReads * 1e9;
  });
  // A record of a typical profile: 3 parts, a frame-set step, a calibration, 8 eye steps on each of two views.
  TimingRing ring(3 + 1 + 1 + 16, 12500);
  std::vector<double> record(ring.width(), 1e-5);
  constexpr int kRecords = 100000;
  const double push_ns = least([&] {
    const double began = now();
    for (int i = 0; i < kRecords; ++i) ring.push(static_cast<double>(i), record.data());
    return (now() - began) / kRecords * 1e9;
  });

  // The pipeline itself, with and without its clock: eight steps that do nothing. (The bare loop is what Pipeline::process was.)
  Settings settings;
  constexpr int kSteps = 8;
  std::vector<std::unique_ptr<Noop>> stages;
  std::vector<ComponentDeclaration> decls;
  for (int i = 0; i < kSteps; ++i) {
    stages.push_back(std::make_unique<Noop>());
    Declarations d(settings, "test.", "oi.test.noop" + std::to_string(i), i);
    stages.back()->declare(d);
    decls.push_back(d.take());
  }
  const auto layout = SampleLayout::build(decls, {Eye::Left});
  SamplePool pool(layout, 4);
  SampleRef ref = pool.acquire();
  SampleBlock& b = *ref.writable();
  b.info.views[0].tracked = true;
  ViewInfo info = b.info.views[0];
  const auto snap = settings.snapshot();
  const EyeImage image{nullptr, Eye::Left, {}, {}};
  ViewContext v{image, 0, *snap, b, info, Models()};
  Pipeline pipeline(Eye::Left);
  for (auto& s : stages) pipeline.add(std::make_unique<Noop>());
  constexpr int kFrames = 200000;
  const double timed_ns = least([&] {
    const double began = now();
    for (int i = 0; i < kFrames; ++i) pipeline.process(v);
    return (now() - began) / kFrames * 1e9;
  });
  const double bare_ns = least([&] {
    const double began = now();
    for (int i = 0; i < kFrames; ++i) {
      for (auto& s : stages) s->process(v);
    }
    return (now() - began) / kFrames * 1e9;
  });
  const double per_step_ns = (timed_ns - bare_ns) / kSteps;
  // Per frame on the live path: a pipeline each for two eyes (in parallel: the slower is waited for), the record, and the clock around
  // each frame-set step, calibration and the source.
  const double frame_ns = (timed_ns - bare_ns) + push_ns + 6 * clock_ns;
  WARN("step timing costs: clock read " << clock_ns << " ns; a record of " << ring.width() << " columns " << push_ns << " ns; "
       << kSteps << " steps in a pipeline " << (timed_ns - bare_ns) << " ns more than bare (" << per_step_ns << " ns a step); about "
       << frame_ns << " ns a frame for a profile of " << kSteps << " eye steps");
  // A frame at 1000 Hz is a million ns, and its process time (SPEC 14) about 180 000: the measuring is a small part of one. The bound
  // is generous (a loaded machine), what is measured goes in the decision's record.
  CHECK(per_step_ns < 500.0);
  CHECK(push_ns < 5000.0);
  CHECK(frame_ns < 10000.0);
}
