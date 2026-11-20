// Steps that read ahead (PLUGINS-SPEC 23.3, 23.4, 23.8 step 3): a lookahead is a delay. Such a step
// runs beside the live path, that far behind the newest sample, its outputs join the sample later,
// the delay goes along connections, a step of the live path can't read it, the same samples give
// the same numbers live and reprocessed, a longer lookahead may be used when reprocessing only, and
// where the samples stop (a recording's end, a seek) the window is cut short and says so.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <mutex>
#include <random>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "openiris/clock.hpp"
#include "openiris/lookahead.hpp"
#include "openiris/past.hpp"
#include "openiris/pipeline.hpp"
#include "openiris/settings.hpp"
#include "openiris/tracker.hpp"

using namespace oi;
namespace fs = std::filesystem;

namespace {

double time_scale() {
  const char* s = std::getenv("OI_TEST_TIME_SCALE");
  return s ? std::max(1.0, std::atof(s)) : 1.0;
}

bool wait_for(const std::function<bool()>& done, double seconds) {
  const double end = now() + seconds * time_scale();
  while (now() < end) {
    if (done()) return true;
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  return done();
}

fs::path temp_folder(const std::string& name) {
  static std::mt19937_64 rng(std::random_device{}());
  fs::path p = fs::temp_directory_path() / ("openiris2-test-" + name + "-" + std::to_string(rng()));
  fs::create_directories(p);
  return p;
}

void remove_folder(const fs::path& p) {
  std::error_code ec;
  fs::remove_all(p, ec);
}

std::vector<std::string> split(const std::string& line) {
  std::vector<std::string> out;
  std::stringstream ss(line);
  std::string cell;
  while (std::getline(ss, cell, '\t')) out.push_back(cell);
  return out;
}

struct Table {
  std::vector<std::string> header;
  std::vector<std::vector<std::string>> rows;
  [[nodiscard]] int column(const std::string& name) const {
    for (std::size_t i = 0; i < header.size(); ++i) {
      if (header[i] == name) return static_cast<int>(i);
    }
    return -1;
  }
};

Table read_tsv(const fs::path& file) {
  Table t;
  std::ifstream in(file);
  std::string line;
  if (std::getline(in, line)) t.header = split(line);
  while (std::getline(in, line)) t.rows.push_back(split(line));
  return t;
}

Json read_json(const fs::path& file) {
  std::ifstream in(file);
  return Json::parse(in);
}

/// The one file in `folder` whose name ends in `suffix`.
fs::path file_ending(const fs::path& folder, const std::string& suffix) {
  for (const auto& e : fs::directory_iterator(folder)) {
    const std::string n = e.path().filename().string();
    if (n.size() >= suffix.size() && n.compare(n.size() - suffix.size(), suffix.size(), suffix) == 0) return e.path();
  }
  return {};
}

// ---- Test steps ----

/// What the steps that read ahead saw, across threads.
struct Seen {
  std::mutex mutex;
  int missing = 0;  // samples in a window without what the step reads
  int resets = 0;
  int max_ahead = 0;
  std::set<double> ahead_seconds;
  void forget() {
    std::lock_guard lock(mutex);
    missing = resets = max_ahead = 0;
    ahead_seconds.clear();
  }
};
Seen& seen() {
  static Seen s;
  return s;
}

/// The live path's: its frame's number (oi/iris/size's diameter), for the steps after it to read.
class FrameProbe : public Stage {
 public:
  [[nodiscard]] std::string name() const override { return "test.frame"; }
  void declare(Declarations& d) override {
    d.describe("Frame probe (tests)", "For tests", "Its frame's number.", "For tests.");
    out_ = d.provide<out::IrisSize>("Its frame's number, as the diameter.");
  }
  void process(ViewContext& v) override {
    v.write(out_, Status::Good).diameter = static_cast<double>(v.sample.info.frame_number);
  }

 private:
  Out<out::IrisSize> out_;
};

/// Reads `ms` back and ahead (`reprocessing_ms` ahead when reprocessing, if more): the sum of the
/// frame numbers in its window (oi/eyelids/opening: upper the sum, lower how many before, opening
/// how many after, upper_deg the lookahead in ms, lower_deg 1 when the past was cut short,
/// opening_deg 1 when the lookahead was).
class AheadProbe : public Stage {
 public:
  AheadProbe(std::string name, double past_ms, double ahead_ms, double reprocessing_ms = 0)
      : name_(std::move(name)), past_ms_(past_ms), ahead_ms_(ahead_ms), reprocessing_ms_(reprocessing_ms) {}
  [[nodiscard]] std::string name() const override { return name_; }
  void declare(Declarations& d) override {
    d.describe("Ahead probe (tests)", "For tests", "Sums the frame numbers around each sample.", "For tests.");
    in_ = d.require<out::IrisSize>("The frame numbers.");
    out_ = d.provide<out::EyelidsOpening>("The sum of its window's frame numbers, and its window.");
    if (past_ms_ > 0) d.reads_past(past_ms_, "The frames before.");
    d.reads_ahead(ahead_ms_, "The frames after.");
    if (reprocessing_ms_ > 0) d.reads_ahead_when_reprocessing(reprocessing_ms_);
  }
  void reset() override {
    std::lock_guard lock(seen().mutex);
    ++seen().resets;
  }
  void process(ViewContext& v) override {
    int missing = 0;
    double sum = 0;
    auto add = [&](const SampleBlock* s) {
      const auto f = s->get(in_, v.view);
      if (f.good()) {
        sum += f->diameter;
      } else {
        ++missing;
      }
    };
    add(&v.sample);
    for (int k = 1; k <= v.past.count(); ++k) add(v.past.at(k));
    for (int k = 1; k <= v.ahead.count(); ++k) add(v.ahead.at(k));
    const bool cut = v.past.cut() || v.ahead.cut();
    auto& o = v.write(out_, cut ? Status::CutShort : Status::Good);
    o.upper = sum;
    o.lower = v.past.count();
    o.opening = v.ahead.count();
    o.upper_deg = v.ahead.seconds() * 1000.0;
    o.lower_deg = v.past.cut() ? 1 : 0;
    o.opening_deg = v.ahead.cut() ? 1 : 0;
    std::lock_guard lock(seen().mutex);
    seen().missing += missing;
    seen().max_ahead = std::max(seen().max_ahead, v.ahead.count());
    seen().ahead_seconds.insert(std::round(v.ahead.seconds() * 1e6) / 1e6);
  }

 private:
  std::string name_;
  double past_ms_, ahead_ms_, reprocessing_ms_;
  In<out::IrisSize> in_;
  Out<out::EyelidsOpening> out_;
};

/// Reads test.ahead's outputs 5 ms ahead: behind by both lookaheads. Counts the samples of its
/// window that don't have test.ahead's outputs yet (none should).
class Ahead2Probe : public Stage {
 public:
  [[nodiscard]] std::string name() const override { return "test.ahead2"; }
  void declare(Declarations& d) override {
    d.describe("Ahead probe 2 (tests)", "For tests", "Reads another lookahead's outputs ahead.", "For tests.");
    in_ = d.require<out::EyelidsOpening>("test.ahead's sums.");
    out_ = d.provide<out::EyelidsLandmarks>("The sum of test.ahead's sums ahead, as the inner corner's x.");
    d.reads_ahead(5, "test.ahead's sums after this sample.");
  }
  void process(ViewContext& v) override {
    int missing = 0;
    double sum = 0;
    for (int k = 1; k <= v.ahead.count(); ++k) {
      const SampleBlock* s = v.ahead.at(k);
      const auto o = s->get(in_, v.view);
      if (!s->ahead_there(0) || (o.status() != Status::Good && o.status() != Status::CutShort)) {
        ++missing;
      } else {
        sum += o->upper;
      }
    }
    v.write(out_, v.ahead.cut() ? Status::CutShort : Status::Good).inner_corner = {sum, static_cast<double>(v.ahead.count())};
    std::lock_guard lock(seen().mutex);
    seen().missing += missing;
  }

 private:
  In<out::EyelidsOpening> in_;
  Out<out::EyelidsLandmarks> out_;
};

/// A step of the live path that reads test.ahead's outputs: refused.
class LiveReader : public Stage {
 public:
  [[nodiscard]] std::string name() const override { return "test.live_reader"; }
  void declare(Declarations& d) override {
    d.describe("Live reader (tests)", "For tests", "Wants a delayed output.", "For tests.");
    in_ = d.require<out::EyelidsOpening>("What test.ahead gives later.");
  }
  void process(ViewContext&) override {}

 private:
  In<out::EyelidsOpening> in_;
};

/// A step that reads ahead and the image: refused (the frames are gone when it runs).
class ImageAhead : public Stage {
 public:
  [[nodiscard]] std::string name() const override { return "test.image_ahead"; }
  void declare(Declarations& d) override {
    d.describe("Image ahead (tests)", "For tests", "Reads ahead and the image.", "For tests.");
    (void)d.require<out::Image>("The eye's image.");
    out_ = d.provide<out::IrisCenter>("Nothing.");
    d.reads_ahead(5, "The frames after.");
  }
  void process(ViewContext&) override {}

 private:
  Out<out::IrisCenter> out_;
};

void register_probes() {
  static const bool done = [] {
    auto& r = StageRegistry::instance();
    r.add({"test.frame", "", [] { return std::make_unique<FrameProbe>(); }});
    r.add({"test.ahead", "", [] { return std::make_unique<AheadProbe>("test.ahead", 10, 10); }});
    r.add({"test.ahead20", "", [] { return std::make_unique<AheadProbe>("test.ahead20", 20, 20); }});
    r.add({"test.ahead_long", "", [] { return std::make_unique<AheadProbe>("test.ahead_long", 0, 8, 40); }});
    r.add({"test.ahead2", "", [] { return std::make_unique<Ahead2Probe>(); }});
    r.add({"test.live_reader", "", [] { return std::make_unique<LiveReader>(); }});
    r.add({"test.image_ahead", "", [] { return std::make_unique<ImageAhead>(); }});
    return true;
  }();
  (void)done;
}

/// One sample as a consumer saw it: its frame, the newest published then, and test.ahead's outputs.
struct Got {
  std::uint64_t frame = 0;
  std::int64_t position = -1;  // in the file played
  std::uint64_t newest = 0;
  Status status = Status::NotMeasured;
  double sum = kNaN, before = kNaN, after = kNaN, past_cut = kNaN, ahead_cut = kNaN;
  bool second = false;  // test.ahead2's outputs were there too
  Status second_status = Status::NotMeasured;
};

Got got(const SampleBlock& s, const Tracker& t) {
  Got g;
  g.frame = s.info.frame_number;
  g.position = s.info.source_position;
  const SampleRef latest = t.latest_sample();
  g.newest = latest ? latest->info.frame_number : 0;
  if (const auto o = s.read<out::EyelidsOpening>(0)) {
    g.status = o.status();
    g.sum = o->upper;
    g.before = o->lower;
    g.after = o->opening;
    g.past_cut = o->lower_deg;
    g.ahead_cut = o->opening_deg;
  }
  const auto second = s.read<out::EyelidsLandmarks>(0);
  g.second = static_cast<bool>(second);
  g.second_status = second.status();
  return g;
}

}  // namespace

// ---- The windows ----

TEST_CASE("lookahead: the windows before and after a sample, and where they're cut short") {
  Settings settings;
  Declarations d(settings, "test.", "test", 0);
  const auto out = d.provide<out::IrisSize>();
  const auto layout = SampleLayout::build({d.take()}, {Eye::Left});
  SamplePool pool(layout, 64);
  PastSamples ring;
  ring.reserve(32);
  for (int i = 0; i < 10; ++i) {  // 100 Hz
    SampleRef r = pool.acquire();
    r.writable()->info.hw_timestamp = i * 0.010;
    r.writable()->write(out, 0, Status::Good).diameter = i;
    ring.push(r);
  }
  // The sample at 50 ms is 4 places from the newest (90 ms).
  const std::size_t here = 4;
  REQUIRE(ring.at(here).get(out)->diameter == 5.0);
  const Ahead a(&ring, 0.030, 0.050, 0.010, here, false);
  REQUIRE(a.count() == 3);
  CHECK(a.at(1)->get(out)->diameter == 6.0);
  CHECK(a.at(3)->get(out)->diameter == 8.0);
  CHECK(a.at(4) == nullptr);
  CHECK_FALSE(a.cut());
  // The samples stop at 90 ms: a lookahead of 60 ms is cut short, once no more will come.
  CHECK_FALSE(Ahead(&ring, 0.060, 0.050, 0.010, here, false).cut());
  CHECK(Ahead(&ring, 0.060, 0.050, 0.010, here, true).cut());
  CHECK(Ahead(&ring, 0.060, 0.050, 0.010, here, true).count() == 4);
  // The past of the same sample, from the one before it.
  const Past p(&ring, 0.030, 0.050, 0.010, here + 1);
  REQUIRE(p.count() == 3);
  CHECK(p.at(1)->get(out)->diameter == 4.0);
  CHECK_FALSE(p.cut());
  // Before the first sample kept, the past is cut short: tracking started 50 ms before.
  CHECK(Past(&ring, 0.080, 0.050, 0.010, here + 1).cut());
  CHECK(Past(&ring, 0.080, 0.050, 0.010, here + 1).count() == 5);
}

TEST_CASE("lookahead: each step runs at its delay, and each consumer gets the sample once its outputs are there") {
  register_probes();
  seen().forget();
  Settings settings;
  // A live step, test.ahead (10 ms) and test.ahead2 (5 ms more, reading test.ahead's outputs).
  FrameProbe frame;
  AheadProbe first("test.ahead", 10, 10);
  Ahead2Probe second;
  Declarations d0(settings, "test.", "test.frame", 0);
  frame.declare(d0);
  Declarations d1(settings, "test.", "test.ahead", 1);
  first.declare(d1);
  Declarations d2(settings, "test.", "test.ahead2", 2);
  second.declare(d2);
  const auto layout = SampleLayout::build({d0.take(), d1.take(), d2.take()}, {Eye::Left});
  REQUIRE(layout->ahead_count() == 2);
  SamplePool pool(layout, 256);
  Lookaheads ahead;
  ahead.configure({{"test.ahead", 0, {&first}, 0.010, 0.010, 0.010}, {"test.ahead2", 1, {&second}, 0.0, 0.005, 0.015}}, 64,
                  0.001);
  std::vector<std::uint64_t> early, late;  // frames, as each consumer got them
  std::vector<bool> early_had_second;
  ahead.add(1, [&](const SampleRef& s) {
    early.push_back(s->info.frame_number);
    early_had_second.push_back(s->ahead_there(1));
  });
  ahead.add(3, [&](const SampleRef& s) { late.push_back(s->info.frame_number); });
  const auto snap = settings.snapshot();
  for (int i = 0; i < 100; ++i) {  // 1000 Hz
    SampleRef r = pool.acquire();
    SampleBlock& b = *r.writable();
    b.info.frame_number = static_cast<std::uint64_t>(i);
    b.info.hw_timestamp = i / 1000.0;
    b.info.views[0].tracked = true;
    ViewInfo info = b.info.views[0];
    const EyeImage image{nullptr, Eye::Left, {}, {}};
    ViewContext v{image, 0, *snap, b, info, Models()};
    frame.process(v);  // the live path
    ahead.push(r, *snap, nullptr);
    // Sample i - 10 has test.ahead's outputs, i - 15 test.ahead2's: each delay behind the newest.
    CHECK(early.size() == static_cast<std::size_t>(std::max(0, i - 9)));
    CHECK(late.size() == static_cast<std::size_t>(std::max(0, i - 14)));
  }
  // The first consumer didn't wait for test.ahead2: it never had its outputs.
  CHECK(std::none_of(early_had_second.begin(), early_had_second.end(), [](bool b) { return b; }));
  ahead.flush(*snap, nullptr);  // the end: everything, the windows cut short
  CHECK(early.size() == 100);
  CHECK(late.size() == 100);
  for (std::size_t i = 0; i < late.size(); ++i) CHECK(late[i] == i);  // in order
  std::lock_guard lock(seen().mutex);
  CHECK(seen().missing == 0);  // test.ahead2 always had test.ahead's outputs in its window
}

// ---- In the tracker ----

TEST_CASE("lookahead: the step runs beside the live path, its outputs a lookahead late; the others don't wait") {
  register_probes();
  seen().forget();
  Tracker t;
  t.settings().set("source.synthetic.frame_rate", 1000.0);
  t.add_step("test.frame");
  t.add_step("test.ahead");
  t.add_step("test.ahead2");
  REQUIRE(t.plugin_problems().empty());
  // Its windows and delays, as the Data pipeline shows them: the delay goes along connections.
  const auto windows = t.ahead_windows(*t.settings().snapshot(), false);
  REQUIRE(windows.size() == 2);
  CHECK(windows[0].step == "test.ahead");
  CHECK(windows[0].past_ms == 10.0);
  CHECK(windows[0].lookahead_ms == 10.0);
  CHECK(windows[0].delay_ms == 10.0);
  CHECK(windows[1].step == "test.ahead2");
  CHECK(windows[1].delay_ms == 15.0);
  const Json listed = t.pipeline_list()["steps"];
  CHECK(listed["test.ahead"]["reads_ahead"]["delay_ms"] == 10.0);
  CHECK(listed["test.ahead2"]["reads_ahead"]["delay_ms"] == 15.0);
  CHECK_FALSE(listed["test.frame"].contains("reads_ahead"));

  // Published (the live thread): the live path's outputs are there, the lookaheads' aren't yet.
  std::atomic<int> published{0}, published_wrong{0}, live_listener{0}, live_listener_wrong{0};
  t.on_sample([&](const SampleRef& s) {
    ++published;
    if (s->ahead_done() != 0 || s->read<out::EyelidsOpening>(0) || !s->read<out::IrisSize>(0)) ++published_wrong;
  });
  // A listener that reads only the live path's outputs is one of those: it doesn't wait.
  t.on_sample(
      [&](const SampleRef& s) {
        ++live_listener;
        if (s->ahead_done() != 0) ++live_listener_wrong;
      },
      {"oi/iris/size"});
  // Those that read the lookaheads' outputs get each sample once they're there, in order.
  std::mutex m;
  std::vector<Got> first, second;
  t.on_sample(
      [&](const SampleRef& s) {
        std::lock_guard lock(m);
        first.push_back(got(*s, t));
      },
      {"oi/eyelids/opening"});
  t.on_sample(
      [&](const SampleRef& s) {
        std::lock_guard lock(m);
        second.push_back(got(*s, t));
      },
      {"oi/eyelids/landmarks"});
  t.start(Pacing::AsFastAsPossible);
  REQUIRE(wait_for(
      [&] {
        std::lock_guard lock(m);
        return second.size() >= 800;
      },
      30.0));
  t.stop();
  CHECK(published > 0);
  CHECK(published_wrong == 0);
  CHECK(live_listener > 0);
  CHECK(live_listener_wrong == 0);
  std::lock_guard lock(m);
  int good = 0, before_second = 0;
  for (std::size_t i = 0; i < first.size(); ++i) {
    const Got& g = first[i];
    if (i > 0) CHECK(g.frame == first[i - 1].frame + 1);  // every sample, in order
    REQUIRE(g.status != Status::NotMeasured);             // its outputs are there
    if (g.status != Status::Good) continue;
    ++good;
    // 10 ms at 1000 Hz: ten samples each side, the sum of frames f - 10 … f + 10, and the newest
    // published at least 10 frames on when it ran.
    CHECK(g.before == 10.0);
    CHECK(g.after == 10.0);
    CHECK(g.sum == 21.0 * static_cast<double>(g.frame));
    CHECK(g.newest >= g.frame + 10);
    before_second += g.second ? 0 : 1;
  }
  CHECK(good > 500);
  CHECK(before_second > 500);  // it got them before test.ahead2 had added its own
  int good2 = 0;
  for (const Got& g : second) {
    REQUIRE(g.second);
    if (g.second_status != Status::Good) continue;
    ++good2;
    // Behind by both lookaheads; when tracking stops, what's left is done with what there is.
    if (g.frame + 20 <= second.back().frame) CHECK(g.newest >= g.frame + 15);
  }
  CHECK(good2 > 500);
  std::lock_guard lock2(seen().mutex);
  CHECK(seen().missing == 0);
}

TEST_CASE("lookahead: a step of the live path can't read a delayed output; one that reads ahead can't use the image") {
  register_probes();
  Tracker t;
  t.add_step("test.frame");
  t.add_step("test.ahead");
  t.add_step("test.live_reader");
  auto problem = [&](const std::string& part) {
    const auto problems = t.plugin_problems();
    return std::any_of(problems.begin(), problems.end(), [&](const std::string& p) { return p.find(part) != std::string::npos; });
  };
  CHECK(problem("test.live_reader reads oi/eyelids/opening from test.ahead, which reads ahead"));
  REQUIRE_THROWS(t.start(Pacing::AsFastAsPossible));
  // Connected by name: refused, the same.
  CHECK_THROWS_WITH(t.connect_step("test.live_reader", "oi/eyelids/opening", "test.ahead"),
                    Catch::Matchers::ContainsSubstring("test.live_reader reads oi/eyelids/opening from test.ahead, which reads ahead"));
  // It isn't offered as a connection to a step of the live path.
  const Json candidates = t.pipeline_list()["steps"]["test.live_reader"]["inputs"]["oi/eyelids/opening"]["candidates"];
  CHECK(std::find(candidates.begin(), candidates.end(), Json("test.ahead")) == candidates.end());
  t.remove_step("test.live_reader");
  CHECK(t.plugin_problems().empty());
  t.add_step("test.image_ahead");
  CHECK(problem("test.image_ahead reads ahead, so it runs after its frame's images are gone: it can't use the image"));
}

TEST_CASE("lookahead: live and reprocessed give the same numbers; at the recording's end the window is cut short") {
  register_probes();
  const fs::path data = temp_folder("lookahead");
  fs::path live;
  {
    Tracker t;
    t.settings().set("source.synthetic.frame_rate", 250.0);
    t.settings().set("recording.folder", data.string());
    t.add_step("test.frame");
    t.add_step("test.ahead20");
    REQUIRE(t.plugin_problems().empty());
    t.start(Pacing::AsFastAsPossible, "live");  // recording from the first frame
    REQUIRE(wait_for([&] { return t.stats().recorder.framesets_written > 400; }, 30.0));
    t.stop();
    for (const auto& e : fs::directory_iterator(data)) live = e.path();
  }
  REQUIRE_FALSE(live.empty());
  Tracker t;
  t.settings().set("recording.folder", data.string());
  t.add_step("test.frame");
  t.add_step("test.ahead20");
  t.commands().invoke("playback.open", {{"path", live.string()}});
  const fs::path again = t.reprocess({{"name", "again"}});
  REQUIRE(t.wait_until_finished(60.0 * time_scale()));
  t.stop();

  // The sidecars say which window the outputs were made with, and how late they were.
  for (const auto& folder : {live, again}) {
    const Json side = read_json(file_ending(folder, ".json"));
    REQUIRE(side.contains("lookaheads"));
    const Json& w = side["lookaheads"][0];
    CHECK(w["step"] == "test.ahead20");
    CHECK(w["window"] == "live");  // it declares no other for reprocessing
    CHECK(w["lookahead_ms"] == 20.0);
    CHECK(w["past_ms"] == 20.0);
    CHECK(w["delay_ms"] == 20.0);
  }
  const Table a = read_tsv(file_ending(live, "_samples.tsv"));
  const Table b = read_tsv(file_ending(again, "_samples.tsv"));
  REQUIRE(a.header == b.header);
  const int frame = a.column("frame_number");
  std::vector<int> cols;
  for (std::size_t i = 0; i < a.header.size(); ++i) {
    if (a.header[i].rfind("left_eyelids_opening", 0) == 0 || a.header[i].rfind("right_eyelids_opening", 0) == 0) {
      cols.push_back(static_cast<int>(i));
    }
  }
  REQUIRE(cols.size() >= 12);  // each eye's status and six numbers
  std::map<std::string, const std::vector<std::string>*> by_frame;
  for (const auto& r : b.rows) by_frame[r[static_cast<std::size_t>(frame)]] = &r;
  // The reprocessed recording ends where the recording's frames do: its last 20 ms are cut short,
  // the live one's weren't (tracking went on). Every other row is the same.
  const long last = std::stol(b.rows.back()[static_cast<std::size_t>(frame)]);
  const int status = b.column("left_eyelids_opening_status");
  REQUIRE(status >= 0);
  int same = 0, compared = 0;
  for (const auto& r : a.rows) {
    const auto it = by_frame.find(r[static_cast<std::size_t>(frame)]);
    if (it == by_frame.end() || std::stol(r[static_cast<std::size_t>(frame)]) > last - 5) continue;
    ++compared;
    bool equal = true;
    for (int c : cols) equal = equal && r[static_cast<std::size_t>(c)] == (*it->second)[static_cast<std::size_t>(c)];
    same += equal ? 1 : 0;
  }
  CHECK(compared > 300);
  CHECK(same == compared);
  // The first rows: no past, in both (the recording starts with tracking).
  CHECK(a.rows.front()[static_cast<std::size_t>(status)] == "cut_short");
  CHECK(b.rows.front()[static_cast<std::size_t>(status)] == "cut_short");
  // The end: the last rows' lookahead cut short, down to nothing after the last frame.
  const int after = b.column("left_eyelids_opening");  // the field named like its output: the count after
  REQUIRE(after >= 0);
  CHECK(b.rows.back()[static_cast<std::size_t>(status)] == "cut_short");
  CHECK(std::stod(b.rows.back()[static_cast<std::size_t>(after)]) == 0.0);
  CHECK(b.rows[b.rows.size() - 3][static_cast<std::size_t>(status)] == "cut_short");
  CHECK(std::stod(b.rows[b.rows.size() - 3][static_cast<std::size_t>(after)]) == 2.0);
  CHECK(b.rows[b.rows.size() - 10][static_cast<std::size_t>(status)] == "good");
  remove_folder(data);
}

TEST_CASE("lookahead: a longer lookahead used only when reprocessing, and the sidecar says so") {
  register_probes();
  seen().forget();
  const fs::path data = temp_folder("lookahead-long");
  fs::path live;
  {
    Tracker t;
    t.settings().set("source.synthetic.frame_rate", 250.0);
    t.settings().set("recording.folder", data.string());
    t.add_step("test.frame");
    t.add_step("test.ahead_long");  // 8 ms live, 40 ms reprocessing
    REQUIRE(t.plugin_problems().empty());
    CHECK(t.pipeline_list()["steps"]["test.ahead_long"]["reads_ahead"]["reprocessing_lookahead_ms"] == 40.0);
    t.start(Pacing::AsFastAsPossible, "live");
    REQUIRE(wait_for([&] { return t.stats().recorder.framesets_written > 200; }, 30.0));
    t.stop();
    for (const auto& e : fs::directory_iterator(data)) live = e.path();
  }
  {
    std::lock_guard lock(seen().mutex);
    CHECK(seen().ahead_seconds == std::set<double>{0.008});
    CHECK(seen().max_ahead == 2);  // 8 ms at 250 Hz
  }
  seen().forget();
  Tracker t;
  t.settings().set("recording.folder", data.string());
  t.add_step("test.frame");
  t.add_step("test.ahead_long");
  t.commands().invoke("playback.open", {{"path", live.string()}});
  const fs::path again = t.reprocess({{"name", "again"}});
  REQUIRE(t.wait_until_finished(60.0 * time_scale()));
  t.stop();
  {
    std::lock_guard lock(seen().mutex);
    CHECK(seen().ahead_seconds == std::set<double>{0.040});
    CHECK(seen().max_ahead == 10);  // 40 ms
  }
  const Json a = read_json(file_ending(live, ".json"))["lookaheads"][0];
  const Json b = read_json(file_ending(again, ".json"))["lookaheads"][0];
  CHECK(a["window"] == "live");
  CHECK(a["lookahead_ms"] == 8.0);
  CHECK(b["window"] == "reprocessing");
  CHECK(b["lookahead_ms"] == 40.0);
  CHECK(b["delay_ms"] == 40.0);
  // And each row says how far it looked ahead.
  const Table rows = read_tsv(file_ending(again, "_samples.tsv"));
  const int ms = rows.column("left_eyelids_opening_upper_deg");
  REQUIRE(ms >= 0);
  CHECK(std::stod(rows.rows[100][static_cast<std::size_t>(ms)]) == 40.0);
  remove_folder(data);
}

TEST_CASE("lookahead: across a jump (a seek, a file looping) the windows end, and fill again") {
  register_probes();
  const fs::path data = temp_folder("lookahead-seek");
  fs::path live;
  {
    Tracker t;
    t.settings().set("source.synthetic.frame_rate", 250.0);
    t.settings().set("recording.folder", data.string());
    t.start(Pacing::AsFastAsPossible, "live");
    REQUIRE(wait_for([&] { return t.stats().recorder.framesets_written > 150; }, 30.0));
    t.stop();
    for (const auto& e : fs::directory_iterator(data)) live = e.path();
  }
  seen().forget();
  Tracker t;
  t.add_step("test.frame");
  t.add_step("test.ahead20");
  t.commands().invoke("playback.open", {{"path", live.string()}, {"loop", true}});
  REQUIRE(t.plugin_problems().empty());
  std::mutex m;
  std::vector<Got> g;
  t.on_sample(
      [&](const SampleRef& s) {
        std::lock_guard lock(m);
        g.push_back(got(*s, t));
      },
      {"oi/eyelids/opening"});
  int resets_at_start = 0;
  t.start(Pacing::AsFastAsPossible);  // the file plays to its end, then again from its start: a jump
  {
    std::lock_guard lock(seen().mutex);
    resets_at_start = seen().resets;
  }
  REQUIRE(wait_for(
      [&] {
        std::lock_guard lock(m);
        for (std::size_t i = 1; i < g.size(); ++i) {
          if (g[i].position < g[i - 1].position && i + 20 < g.size()) return true;
        }
        return false;
      },
      30.0));
  t.stop();
  std::lock_guard lock(m);
  int jumps = 0;
  for (std::size_t i = 1; i + 10 < g.size(); ++i) {
    if (g[i].position >= g[i - 1].position) continue;
    ++jumps;
    // Before the jump: nothing more after it, the lookahead cut short.
    CHECK(g[i - 1].status == Status::CutShort);
    CHECK(g[i - 1].ahead_cut == 1.0);
    CHECK(g[i - 1].after == 0.0);
    // After it: nothing before, the past cut short; then filled again.
    CHECK(g[i].status == Status::CutShort);
    CHECK(g[i].past_cut == 1.0);
    CHECK(g[i].before == 0.0);
    CHECK(g[i + 10].before == 5.0);  // 20 ms at 250 Hz
    CHECK(g[i + 10].status == Status::Good);
  }
  CHECK(jumps >= 1);
  std::lock_guard lock2(seen().mutex);
  CHECK(seen().resets > resets_at_start);  // the steps that read ahead were reset at the jump
  remove_folder(data);
}
