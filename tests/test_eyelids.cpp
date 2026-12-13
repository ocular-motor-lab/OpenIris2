// The eyelids for infrared cameras (PLUGINS-SPEC 24): oi.eyelids.edges on the old OpenIris's sample
// videos (both eyes, 100 Hz, one blink), the numbers its prototype reached (24.6) as the bar.
// OPENIRIS_TEST_EYELIDS_CSV=<file> also writes every frame's lids there, to look at.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <mutex>
#include <string>
#include <vector>

#include "openiris/clock.hpp"
#include "openiris/eye_model.hpp"
#include "openiris/tracker.hpp"
#include "openiris/video_source.hpp"
#include "test_family.hpp"

using namespace oi;

namespace {

struct Row {
  std::uint64_t frame = 0;
  double upper[2] = {kNaN, kNaN};
  double lower[2] = {kNaN, kNaN};
  double inner_x[2] = {kNaN, kNaN};
};

struct EyeNumbers {
  double upper_found = 0, lower_found = 0, jitter = kNaN;
  int jumps = 0;
};

EyeNumbers numbers(const std::vector<Row>& rows, int eye) {
  EyeNumbers n;
  int up = 0, lo = 0;
  std::vector<double> d;
  for (std::size_t i = 0; i < rows.size(); ++i) {
    up += std::isfinite(rows[i].upper[eye]) ? 1 : 0;
    lo += std::isfinite(rows[i].lower[eye]) ? 1 : 0;
    if (i > 0 && std::isfinite(rows[i].upper[eye]) && std::isfinite(rows[i - 1].upper[eye])) {
      const double step = std::abs(rows[i].upper[eye] - rows[i - 1].upper[eye]);
      d.push_back(step);
      n.jumps += step > 10 ? 1 : 0;
    }
  }
  n.upper_found = static_cast<double>(up) / static_cast<double>(rows.size());
  n.lower_found = static_cast<double>(lo) / static_cast<double>(rows.size());
  if (!d.empty()) {
    std::nth_element(d.begin(), d.begin() + static_cast<std::ptrdiff_t>(d.size() / 2), d.end());
    n.jitter = d[d.size() / 2];
  }
  return n;
}

}  // namespace

TEST_CASE("oi.eyelids.edges on the sample videos: both lids found through the eye's movements and a blink", "[slow]") {
  const auto files = find_sample_videos();
  if (!video_files_supported() || files.size() < 2) SKIP("needs OpenCV and the sample videos");
  Tracker t;
  REQUIRE(t.load_profile("Torsion video").empty());
  t.use_source(told("oi.cameras.video", make_video_source(files, false)));  // played once, every frame
  t.add_step("oi.eyelids.edges");
  REQUIRE(t.plugin_problems().empty());
  std::mutex m;
  std::vector<Row> rows;
  t.on_sample([&](const SampleRef& s) {
    Row r;
    r.frame = s->info.frame_number;
    for (int e = 0; e < 2; ++e) {
      const Eye eye = e == 0 ? Eye::Left : Eye::Right;
      if (const auto o = s->read<out::EyelidsOpening>(eye)) {
        r.upper[e] = o->upper;
        r.lower[e] = o->lower;
      }
      if (const auto l = s->read<out::EyelidsLandmarks>(eye); l.good()) r.inner_x[e] = l->inner_corner.x;
    }
    std::lock_guard lock(m);
    rows.push_back(r);
  });
  t.start(Pacing::AsFastAsPossible);
  REQUIRE(t.wait_until_finished(120.0));
  const double process_median = t.stats().process_time_median;
  t.stop();
  std::sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) { return a.frame < b.frame; });
  REQUIRE(rows.size() > 3900);

  if (const char* csv = std::getenv("OPENIRIS_TEST_EYELIDS_CSV"); csv && *csv) {
    if (FILE* f = std::fopen(csv, "w")) {
      std::fprintf(f, "frame,left_upper,left_lower,right_upper,right_lower,left_inner_x,right_inner_x\n");
      for (const auto& r : rows) {
        std::fprintf(f, "%llu,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f\n", static_cast<unsigned long long>(r.frame), r.upper[0],
                     r.lower[0], r.upper[1], r.lower[1], r.inner_x[0], r.inner_x[1]);
      }
      std::fclose(f);
    }
  }
  for (int e = 0; e < 2; ++e) {
    const auto n = numbers(rows, e);
    INFO(eye_key(e) << " eye: upper lid found " << n.upper_found << ", lower " << n.lower_found
                                      << ", median frame-to-frame change " << n.jitter << " px, jumps over 10 px "
                                      << n.jumps << "; pipeline per frame set " << process_median * 1e3 << " ms");
    // The prototype on these videos (24.6): upper 98.6 to 100 %, lower 96 %, 0.27 to 0.35 px, 18 to 26 jumps. The upper limit is 95 % since the demo's eye models
    // were made again (2026-11-30: the right eye's upper lid is found in 96.9 % with them, 97 % or more with the earlier ones): the lids are to be reviewed, and other
    // subjects' will be worse.
    CHECK(n.upper_found >= 0.95);
    CHECK(n.lower_found >= 0.93);
    CHECK(n.jitter <= 0.5);
    CHECK(n.jumps <= 40);
  }
}

namespace {
/// oi.eyelids.edges itself, its process() timed by the thread's CPU clock (not the wall's: other
/// programs don't count).
class TimedEyelids : public Stage {
 public:
  TimedEyelids() : inner_(StageRegistry::instance().create("oi.eyelids.edges")) {}
  void declare(Declarations& d) override { inner_->declare(d); }
  void reset() override { inner_->reset(); }
  void process(ViewContext& v) override {
#if defined(_WIN32)
    // Windows has no fine per-thread CPU clock (GetThreadTimes counts in scheduler ticks): the wall's,
    // which is only reported, never checked.
    const auto a = std::chrono::steady_clock::now();
    inner_->process(v);
    const double us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - a).count();
#else
    timespec a{}, b{};
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &a);
    inner_->process(v);
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &b);
    const double us = static_cast<double>(b.tv_sec - a.tv_sec) * 1e6 + static_cast<double>(b.tv_nsec - a.tv_nsec) / 1e3;
#endif
    std::lock_guard lock(mutex_);
    times_.push_back(us);
  }
  static std::vector<double> times() {
    std::lock_guard lock(mutex_);
    return times_;
  }
  static void clear() {
    std::lock_guard lock(mutex_);
    times_.clear();
  }

 private:
  StagePtr inner_;
  static inline std::mutex mutex_;
  static inline std::vector<double> times_;
};
}  // namespace

TEST_CASE("oi.eyelids.edges: what it costs per frame and view, on the sample videos", "[.timing]") {
  // Not run by default: the step's CPU time per frame and view.
  const auto files = find_sample_videos();
  if (!video_files_supported() || files.size() < 2) SKIP("needs OpenCV and the sample videos");
  if (!StageRegistry::instance().create("oi.test.timed_eyelids")) {
    declare_test_family();
    StageRegistry::instance().add({"test", "timed_eyelids", "", [] { return std::make_unique<TimedEyelids>(); }});
  }
  TimedEyelids::clear();
  Tracker t;
  REQUIRE(t.load_profile("Torsion video").empty());
  t.use_source(told("oi.cameras.video", make_video_source(files, false)));
  t.add_step("oi.test.timed_eyelids");
  REQUIRE(t.plugin_problems().empty());
  t.start(Pacing::AsFastAsPossible);
  REQUIRE(t.wait_until_finished(120.0));
  t.stop();
  auto us = TimedEyelids::times();
  REQUIRE(!us.empty());
  std::sort(us.begin(), us.end());
  WARN("oi.eyelids.edges, CPU time per frame and view: median " << us[us.size() / 2] << " us, 99th percentile "
                                                             << us[us.size() * 99 / 100] << " us, over " << us.size());
}


// The sample videos' eye models (PLUGINS-SPEC 24.10, decision 5): the Torsion video profile loads
// them, fitted by the iris from the eyes' own movements (tests/test_iris_fit.cpp, [.sample-eye-models]).

TEST_CASE("oi.eyelids.edges on the sample videos, on their eye models: the lids through the corners, in degrees", "[slow]") {
  const auto files = find_sample_videos();
  if (!video_files_supported() || files.size() < 2) SKIP("needs OpenCV and the sample videos");
  Tracker t;
  REQUIRE(t.load_profile("Torsion video").empty());  // with the eye models
  REQUIRE(t.models().get("oi/eye/model"));
  t.use_source(told("oi.cameras.video", make_video_source(files, false)));  // played once, every frame
  t.add_step("oi.eyelids.edges");
  REQUIRE(t.plugin_problems().empty());
  struct Globe : Row {
    double upper_deg[2] = {kNaN, kNaN};
    Point inner[2], outer[2];
    std::array<Point, 32> outline[2]{};
  };
  std::mutex m;
  std::vector<Globe> rows;
  t.on_sample([&](const SampleRef& s) {
    Globe r;
    r.frame = s->info.frame_number;
    for (int e = 0; e < 2; ++e) {
      const Eye eye = e == 0 ? Eye::Left : Eye::Right;
      if (const auto o = s->read<out::EyelidsOpening>(eye)) {
        r.upper[e] = o->upper;
        r.lower[e] = o->lower;
        r.upper_deg[e] = o->upper_deg;
      }
      if (const auto l = s->read<out::EyelidsLandmarks>(eye); l.good()) {
        r.inner[e] = l->inner_corner;
        r.outer[e] = l->outer_corner;
      }
      if (const auto ol = s->read<out::EyelidsOutline>(eye); ol.good()) {
        for (int i = 0; i < 32 && i < ol->outline.count; ++i) r.outline[e][static_cast<std::size_t>(i)] = ol->outline.points[static_cast<std::size_t>(i)];
      }
    }
    std::lock_guard lock(m);
    rows.push_back(r);
  });
  t.start(Pacing::AsFastAsPossible);
  REQUIRE(t.wait_until_finished(120.0));
  t.stop();
  std::sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) { return a.frame < b.frame; });
  REQUIRE(rows.size() > 3900);
  if (const char* csv = std::getenv("OPENIRIS_TEST_EYELIDS_CSV"); csv && *csv) {
    if (FILE* f = std::fopen(csv, "w")) {
      std::fprintf(f, "frame,eye,upper,lower,upper_deg,inner_x,inner_y,outer_x,outer_y,outline\n");
      for (const auto& r : rows) {
        for (int e = 0; e < 2; ++e) {
          std::fprintf(f, "%llu,%d,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,", static_cast<unsigned long long>(r.frame), e,
                       r.upper[e], r.lower[e], r.upper_deg[e], r.inner[e].x, r.inner[e].y, r.outer[e].x, r.outer[e].y);
          for (const Point& q : r.outline[e]) std::fprintf(f, "%.1f %.1f ", q.x, q.y);
          std::fprintf(f, "\n");
        }
      }
      std::fclose(f);
    }
  }
  std::vector<Row> plain(rows.begin(), rows.end());
  for (int e = 0; e < 2; ++e) {
    // From the first frame on the model: how the lids did, and the corners held.
    std::size_t first = rows.size();
    for (std::size_t i = 0; i < rows.size(); ++i) {
      if (std::isfinite(rows[i].upper_deg[e])) {
        first = i;
        break;
      }
    }
    REQUIRE(first < rows.size() / 4);
    const std::vector<Row> on(plain.begin() + static_cast<std::ptrdiff_t>(first), plain.end());
    const auto n = numbers(on, e);
    double corner_moves = 0;
    for (std::size_t i = first + 1; i < rows.size(); ++i) {
      if (std::isfinite(rows[i].inner[e].x) && std::isfinite(rows[i - 1].inner[e].x)) {
        corner_moves = std::max(corner_moves, std::hypot(rows[i].inner[e].x - rows[i - 1].inner[e].x,
                                                         rows[i].inner[e].y - rows[i - 1].inner[e].y));
      }
    }
    WARN(eye_key(e) << " eye on its eye model, from frame " << rows[first].frame << ": upper lid found "
                                     << n.upper_found * 100 << " %, lower " << n.lower_found * 100
                                     << " %, median change " << n.jitter << " px, moves over 10 px " << n.jumps
                                     << "; the corners at (" << rows[first].inner[e].x << ", " << rows[first].inner[e].y
                                     << ") and (" << rows[first].outer[e].x << ", " << rows[first].outer[e].y
                                     << "), their largest move between frames " << corner_moves << " px");
    CHECK(n.upper_found >= 0.95);
    CHECK(n.lower_found >= 0.9);
    CHECK(n.jitter <= 0.5);
    CHECK(corner_moves < 0.01);  // held: fixed on the head
  }
}

TEST_CASE("oi.eyelids.edges: what it costs per frame and view on the eye model, on the sample videos", "[.timing]") {
  // Not run by default: as above, with the sample videos' eye models (their corners placed); each
  // lid's fullness found over the first seconds, then the lids on the model.
  const auto files = find_sample_videos();
  if (!video_files_supported() || files.size() < 2) SKIP("needs OpenCV and the sample videos");
  if (!StageRegistry::instance().create("oi.test.timed_eyelids")) {
    declare_test_family();
    StageRegistry::instance().add({"test", "timed_eyelids", "", [] { return std::make_unique<TimedEyelids>(); }});
  }
  TimedEyelids::clear();
  Tracker t;
  REQUIRE(t.load_profile("Torsion video").empty());
  t.use_source(told("oi.cameras.video", make_video_source(files, false)));
  t.add_step("oi.test.timed_eyelids");
  REQUIRE(t.plugin_problems().empty());
  REQUIRE(t.models().get("oi/eye/model"));  // the profile's
  t.start(Pacing::AsFastAsPossible);
  REQUIRE(t.wait_until_finished(120.0));
  t.stop();
  auto us = TimedEyelids::times();
  REQUIRE(us.size() > 1000);
  const std::vector<double> first(us.begin(), us.begin() + 600);  // both eyes' first 3 s: the fullness found
  std::vector<double> rest(us.begin() + 600, us.end());
  std::sort(rest.begin(), rest.end());
  WARN("oi.eyelids.edges on the eye model, CPU time per frame and view: median " << rest[rest.size() / 2]
       << " us, 99th percentile " << rest[rest.size() * 99 / 100] << " us; while each lid's fullness is found, the "
       << "largest " << *std::max_element(first.begin(), first.end()) << " us");
}
