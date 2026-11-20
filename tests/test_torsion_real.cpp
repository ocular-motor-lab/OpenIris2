// Torsion on real irises: the OpenIris demo videos (needs OpenCV and the sample videos from the
// OpenIris repository). The subject rolls the head in front of cameras that stay still, so both
// eyes' irises turn about the same in the images: how well the two eyes agree measures the method.
// OI_TORSION_OUT=file.tsv writes each frame's torsion, for a closer look.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "openiris/tracker.hpp"
#include "openiris/video_source.hpp"

using namespace oi;
namespace fs = std::filesystem;

namespace {

/// The demo videos' calibration, beside them: the Demo video profile loads it (profiles.cpp).
constexpr const char* kDemoCalibration = "JorgeCalibration.json";

/// Set torsion reference on the steadiest look, the head still (frame 215, in the middle of frames
/// 190 to 240): the videos paused just before it, the procedure takes the next frame (one target on
/// a file, SPEC 16.9). A frame with some head roll in it costs every frame after it.
void set_steady_reference(Tracker& t) {
  auto position = std::make_shared<std::atomic<std::int64_t>>(-1);
  const int listener = t.on_sample([position](const SampleRef& s) { *position = s->info.source_position; });
  auto wait = [](const std::function<bool()>& done, double seconds) {
    const auto end = std::chrono::steady_clock::now() + std::chrono::duration<double>(seconds);
    while (!done() && std::chrono::steady_clock::now() < end) std::this_thread::sleep_for(std::chrono::milliseconds(5));
    return done();
  };
  t.commands().invoke("tracking.start");
  t.commands().invoke("playback.pause");
  t.commands().invoke("playback.seek", {{"position", 214}});
  REQUIRE(wait([&] { return *position == 214; }, 30.0));
  t.commands().invoke("calibration.start", {{"plugin", "torsion.reference"}, {"procedure", "reference"}});
  t.commands().invoke("playback.step", {{"frames", 1}});
  REQUIRE(wait([&] { return t.calibration_status()["active"] == false; }, 30.0));
  INFO(t.calibration_status().dump());
  REQUIRE(t.calibration_status()["result"]["ok"] == true);
  t.remove_sample_listener(listener);
  // Back to the start, playing, for the run that measures.
  t.commands().invoke("playback.seek", {{"position", 0}});
  t.commands().invoke("playback.play");
  t.commands().invoke("tracking.stop");
}

/// The median absolute deviation, as a standard deviation.
double robust_sd(std::vector<double> x) {
  std::sort(x.begin(), x.end());
  const double median = x[x.size() / 2];
  for (double& v : x) v = std::abs(v - median);
  std::sort(x.begin(), x.end());
  return 1.4826 * x[x.size() / 2];
}

}  // namespace

TEST_CASE("torsion on the demo videos: the two eyes agree") {
  const auto files = find_sample_videos();
  if (!video_files_supported() || files.size() != 2) SKIP("needs OpenCV and the sample videos");
  Tracker t;
  t.commands().invoke("pipeline.set", {{"eye", {"pupil.centroid.approx", "glints.blob", "pupil.centroid", "torsion.iris"}}});
  t.commands().invoke("calibration.set", {{"plugins", Json::array({"torsion.reference"})}});
  t.set_analysis(Json::array({"blinks.status"}));
  t.commands().invoke("playback.videos", {{"files", files}, {"loop", false}});
  REQUIRE(t.plugin_problems().empty());
  set_steady_reference(t);
  struct Row {
    std::int64_t frame = 0;
    std::array<Status, 2> status{};
    std::array<double, 2> angle{kNaN, kNaN}, quality{kNaN, kNaN};
    std::array<int, 2> wedges{};  // with a dot (a weight in the fit), its size positive
  };
  std::mutex mu;
  std::vector<Row> rows;
  t.on_sample([&](const SampleRef& s) {
    Row r;
    for (const Eye eye : kEyes) {
      const int view = s->layout().view_of(eye);
      const auto e = static_cast<std::size_t>(eye);
      r.frame = static_cast<std::int64_t>(s->info.views[static_cast<std::size_t>(view)].frame_number);
      const auto z = s->read<out::TorsionAngle>(view);
      r.status[e] = z.status();
      r.angle[e] = z.good() ? z->angle : kNaN;
      r.quality[e] = z.header ? z.header->quality : kNaN;
      if (z.good()) {
        for (int w = 0; w < z->wedges.count; ++w) {
          const auto wi = static_cast<std::size_t>(w);
          r.wedges[e] += std::isfinite(z->wedges.points[wi].x) && z->wedge_size.values[wi] > 0 ? 1 : 0;
        }
      }
    }
    const std::lock_guard lock(mu);
    rows.push_back(r);
  });
  t.start(Pacing::AsFastAsPossible);
  REQUIRE(t.wait_until_finished(300.0));
  t.stop();
  REQUIRE(t.models().get("oi/model/torsion_reference")->values["left"].contains("pattern"));
  std::sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) { return a.frame < b.frame; });
  if (const char* out = std::getenv("OI_TORSION_OUT")) {
    std::FILE* f = std::fopen(out, "w");
    REQUIRE(f);
    std::fprintf(f, "frame\tlstatus\tlangle\tlquality\trstatus\trangle\trquality\n");
    for (const Row& r : rows) {
      std::fprintf(f, "%lld\t%d\t%.4f\t%.4f\t%d\t%.4f\t%.4f\n", static_cast<long long>(r.frame), static_cast<int>(r.status[0]),
                   r.angle[0], r.quality[0], static_cast<int>(r.status[1]), r.angle[1], r.quality[1]);
    }
    std::fclose(f);
  }
  // After the reference: how often both eyes are measured, and how far apart they are; and the
  // wedges that counted, each with its dot (the overlay).
  int after = 0;
  std::vector<double> diff;
  double wedges = 0;
  int measured = 0;
  for (const Row& r : rows) {
    if (r.frame < 250) continue;
    ++after;
    if (r.status[0] == Status::Good && r.status[1] == Status::Good) diff.push_back(r.angle[0] - r.angle[1]);
    for (std::size_t e = 0; e < 2; ++e) {
      if (r.status[e] == Status::Good) wedges += r.wedges[e], ++measured;
    }
  }
  REQUIRE(measured > 0);
  CHECK(wedges / measured > 6);
  REQUIRE(after > 3000);
  REQUIRE(diff.size() > 100);
  std::vector<double> sorted = diff;
  std::sort(sorted.begin(), sorted.end());
  const double median = sorted[sorted.size() / 2];
  const double both = static_cast<double>(diff.size()) / after;
  const double sd = robust_sd(diff);
  const double far = static_cast<double>(std::count_if(diff.begin(), diff.end(), [&](double d) { return std::abs(d - median) > 2; })) /
                     static_cast<double>(diff.size());
  // Today, the reference one frame's pattern (frame 215, PLUGINS-SPEC 3.2 (b)) and torsion looked for
  // within 25 deg: both measured in 87 % of the frames, 0.59 deg apart (robust SD), more than 2 deg
  // apart in 0.19 %, about 11 of the 12 wedges counted (within 15 deg: 83 %, 0.57 deg, 0.16 %). With the mean of frames 190 to 240 as the reference (until 2026-11-19): 83 %,
  // 0.53 deg and 0.2 %. On the earlier, more compressed demo videos (until
  // 2026-11-16): 86 %, 0.68 deg and 1.4 %; before the wedges and the clip (then with the reference
  // at 660 to 760 and the frames from 800): 55 %, 1.4 deg and 15 %.
  CHECK(both > 0.75);
  CHECK(sd < 0.7);
  CHECK(far < 0.01);
  WARN("torsion on the demo videos: both eyes measured in " << 100 * both << " % of the frames; left minus right "
                                                            << sd << " deg (robust SD), beyond 2 deg in " << 100 * far
                                                            << " %; " << wedges / measured << " wedges of 12 counted");
}

// The Demo video profile loads its calibration (PLUGINS-SPEC 8.7): the torsion reference is in
// effect from the first frame, and the reference's own frames read zero.
TEST_CASE("torsion on the demo videos: the Demo video profile loads its reference") {
  const auto files = find_sample_videos();
  if (!video_files_supported() || files.size() != 2) SKIP("needs OpenCV and the sample videos");
  if (!fs::exists(fs::path(files[0]).parent_path() / kDemoCalibration)) SKIP("needs the demo videos' calibration beside them");
  Tracker t;
  const auto problems = t.load_profile("Demo video");
  INFO((problems.empty() ? std::string() : problems[0]));
  CHECK(problems.empty());
  const auto ref = t.models().get("oi/model/torsion_reference");
  REQUIRE(ref);
  CHECK(ref->source == "loaded");
  CHECK(ref->values["left"].contains("pattern"));
  CHECK(ref->values["right"].contains("pattern"));
  t.commands().invoke("playback.videos", {{"files", files}, {"loop", false}});
  std::mutex mu;
  std::vector<std::array<double, 3>> rows;  // frame, left, right (NaN: not measured)
  t.on_sample([&](const SampleRef& s) {
    std::array<double, 3> r{kNaN, kNaN, kNaN};
    for (const Eye eye : kEyes) {
      const int view = s->layout().view_of(eye);
      r[0] = static_cast<double>(s->info.views[static_cast<std::size_t>(view)].frame_number);
      const auto z = s->read<out::TorsionAngle>(view);
      if (z.good()) r[eye == Eye::Left ? 1 : 2] = z->angle;
    }
    const std::lock_guard lock(mu);
    rows.push_back(r);
  });
  t.start(Pacing::AsFastAsPossible);
  REQUIRE(t.wait_until_finished(300.0));
  t.stop();
  // Before the reference's frames (0 to 190), measured; on them, about zero.
  int before = 0, before_both = 0;
  std::vector<double> on[2];
  for (const auto& r : rows) {
    if (r[0] < 190) {
      ++before;
      before_both += std::isfinite(r[1]) && std::isfinite(r[2]) ? 1 : 0;
    } else if (r[0] <= 240) {
      for (int e = 0; e < 2; ++e) {
        if (std::isfinite(r[static_cast<std::size_t>(e) + 1])) on[e].push_back(std::abs(r[static_cast<std::size_t>(e) + 1]));
      }
    }
  }
  REQUIRE(before > 150);
  CHECK(static_cast<double>(before_both) / before > 0.8);
  for (auto& v : on) {
    REQUIRE(v.size() > 30);
    std::sort(v.begin(), v.end());
    CHECK(v[v.size() / 2] < 0.2);
  }
  WARN("the Demo video profile: both eyes measured in " << 100.0 * before_both / before << " % of frames 0 to 190; on the "
       "reference's frames the median |torsion| is " << on[0][on[0].size() / 2] << " and " << on[1][on[1].size() / 2] << " deg");
}

// Makes the demo videos' calibration again, when the videos change: the Demo video profile's
// steps, the torsion reference from the steadiest look, saved beside the videos. Hidden: run it by
// its tag, [.demo-calibration].
TEST_CASE("torsion on the demo videos: their calibration, made again", "[.demo-calibration]") {
  const auto files = find_sample_videos();
  if (!video_files_supported() || files.size() != 2) SKIP("needs OpenCV and the sample videos");
  Tracker t;
  (void)t.load_profile("Demo video");  // its calibration may be missing: it's being made
  t.commands().invoke("playback.videos", {{"files", files}, {"loop", false}});
  set_steady_reference(t);
  t.start(Pacing::AsFastAsPossible);
  REQUIRE(t.wait_until_finished(300.0));
  t.stop();
  const auto ref = t.models().get("oi/model/torsion_reference");
  REQUIRE(ref);
  REQUIRE(ref->values["left"].contains("pattern"));
  REQUIRE(ref->values["right"].contains("pattern"));
  const fs::path out = fs::path(files[0]).parent_path() / kDemoCalibration;
  const Json r = t.commands().invoke("calibration.save", {{"file", out.string()}});
  CHECK(r["models"] == Json::array({"oi/model/torsion_reference"}));
  WARN("the demo videos' calibration: " << r["file"].get<std::string>());
}
