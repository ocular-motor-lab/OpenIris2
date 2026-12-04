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

#include "rig_support.hpp"
#include "openiris/tracker.hpp"
#include "openiris/video_source.hpp"

using namespace oi;
namespace fs = std::filesystem;

namespace {

/// The demo videos' calibration, beside them, which the Torsion video profile loads in this order: their
/// eye models (fitted by the iris from the eyes' movements, made by the test tagged
/// [.sample-eye-models]), then one target over the steadiest look, which sets gaze's zero and the
/// torsion reference.
constexpr const char* kDemoEyeModels = "JorgeEyeModels.json";
constexpr const char* kDemoOneTarget = "JorgeOneTarget.json";

/// One target on the steadiest look, the head still: frames 190 to 240, the subject looking at the
/// center throughout (one target over a stretch of a file, SPEC 16.9). It moves each globe so the
/// look reads straight ahead and, asked to (torsion_with_one_target: a reference is in effect from
/// the eye models), sets the torsion reference from the best of those frames (both pupils steady and
/// roundest). A frame with some head roll in it costs every frame after it. Leaves tracking stopped,
/// the file back at its start.
Json set_steady_reference(Tracker& t) {
  auto wait = [](const std::function<bool()>& done, double seconds) {
    const auto end = std::chrono::steady_clock::now() + std::chrono::duration<double>(seconds);
    while (!done() && std::chrono::steady_clock::now() < end) std::this_thread::sleep_for(std::chrono::milliseconds(5));
    return done();
  };
  REQUIRE(t.settings().set("calibration.gaze.eye_model.torsion_with_one_target", true).empty());
  t.commands().invoke("calibration.start",
                      {{"component", "oi.gaze.eye_model"}, {"procedure", "one_point"}, {"window", Json::array({190, 240})}});
  REQUIRE(wait([&] { return t.calibration_status()["active"] == false; }, 60.0));
  const Json result = t.calibration_status()["result"];
  INFO(result.dump());
  REQUIRE(result["ok"] == true);
  CHECK(result["window"] == Json::array({190, 240}));
  CHECK(result["samples"] == 51);
  t.commands().invoke("tracking.stop");  // the run through the stretch ends: the file plays again
  return result;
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

TEST_CASE("torsion on the demo videos: the two eyes agree", "[slow]") {
  const auto files = find_sample_videos();
  if (!video_files_supported() || files.size() != 2) SKIP("needs OpenCV and the sample videos");
  Tracker t;
  test::use_rig_of_source(t);  // the rig is the profile's: the synthetic eyes' cameras, which the videos stand in for
  t.commands().invoke("pipeline.set", {{"eye", {"oi.pupil_approx.blob", "oi.glints.blob", "oi.pupil.centroid", "oi.torsion.iris"}}});
  t.commands().invoke("calibration.set", {{"steps", Json::array({"oi.gaze.eye_model"})}});
  // The pupil alone: the glints step is in the pipeline, which would make the one target below the pupil-to-glint vector (PLUGINS-SPEC 8.10); the
  // two eyes agree to 0.30° with the pupil, 0.48° with the vector (the limit below is 0.4°).
  t.commands().invoke("pipeline.connect", {{"step", "oi.gaze.eye_model"}, {"input", "oi/glints"}, {"from", nullptr}});
  t.commands().invoke("playback.videos", {{"files", files}, {"loop", false}});
  REQUIRE(t.plugin_problems().empty());
  // The eye models first: the iris is read through them.
  t.commands().invoke("calibration.load",
                      {{"file", (fs::path(files[0]).parent_path() / kDemoEyeModels).string()}});
  REQUIRE(t.models().get("oi/eye/model"));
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
      // Its rings and wedges, an output of their own, on the frames where the torsion is measured.
      const auto rings = s->read<out::TorsionRings>(view);
      CHECK(rings.good() == z.good());
      if (rings.good()) {
        for (int w = 0; w < rings->wedges.count; ++w) {
          const auto wi = static_cast<std::size_t>(w);
          r.wedges[e] += std::isfinite(rings->wedges.points[wi].x) && rings->wedge_size.values[wi] > 0 ? 1 : 0;
        }
      }
    }
    const std::lock_guard lock(mu);
    rows.push_back(r);
  });
  t.start(Pacing::AsFastAsPossible);
  REQUIRE(t.wait_until_finished(300.0));
  t.stop();
  REQUIRE(t.models().get("oi/torsion/reference")->values["left"].contains("pattern"));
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
  // Measured 2026-11-21, the iris read through the cornea of the demo's eye models, their globes
  // fitted by the iris (tests/test_iris_fit.cpp), on the iris's tissue (PLUGINS-SPEC 8.5.1), the
  // eye models fitted again on those rings (one reference frame for the whole fit, from the frames
  // alone) and the reference retaken: both measured in 97 % of the frames, 0.27 deg apart (robust SD),
  // more than 2 deg apart in 0.03 %, about 11.5 of the 12 wedges counted; 0.25 to 0.29 deg with
  // other reference frames for the fit, or on the full-quality recordings made lossless. On the eye models fitted on the earlier rings: 96 %, 0.29 deg (with the pupil's size
  // from its area, not its ellipse's longest axis: 95 %, 0.31 deg, 0.03 % beyond 2 deg); on rings
  // at a fixed share of the iris's radius (until the same day): 0.27 deg and 0.06 %; the demo's
  // pupil barely changes size (0.92 to 1.06 of the reference's), so it can't show what the tissue's
  // rings are for. With the globes
  // placed from the glints (a light assumed at the camera), 25 px off horizontally, it was 62 %;
  // read in the image (until torsion needed an eye model), 87 %, 0.59 deg and 0.19 %.
  CHECK(both > 0.9);
  CHECK(sd < 0.4);
  CHECK(far < 0.01);
  WARN("torsion on the demo videos: both eyes measured in " << 100 * both << " % of the frames; left minus right "
                                                            << sd << " deg (robust SD), beyond 2 deg in " << 100 * far
                                                            << " %; " << wedges / measured << " wedges of 12 counted");
}

// The Torsion video profile loads its calibration (PLUGINS-SPEC 8.7): the torsion reference is in
// effect from the first frame, and the reference's own frames read zero.
TEST_CASE("torsion on the demo videos: the Torsion video profile loads its reference", "[slow]") {
  const auto files = find_sample_videos();
  if (!video_files_supported() || files.size() != 2) SKIP("needs OpenCV and the sample videos");
  if (!fs::exists(fs::path(files[0]).parent_path() / kDemoOneTarget)) SKIP("needs the demo videos' calibration beside them");
  Tracker t;
  const auto problems = t.load_profile("Torsion video");
  INFO((problems.empty() ? std::string() : problems[0]));
  CHECK(problems.empty());
  REQUIRE(t.models().get("oi/eye/model"));
  const auto ref = t.models().get("oi/torsion/reference");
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
  WARN("the Torsion video profile: both eyes measured in " << 100.0 * before_both / before << " % of frames 0 to 190; on the "
       "reference's frames the median |torsion| is " << on[0][on[0].size() / 2] << " and " << on[1][on[1].size() / 2] << " deg");
}

// Makes the demo videos' one target again, when the videos or their eye models change: the Torsion video
// profile's steps and eye models, one target over the steadiest look (gaze's zero and the torsion
// reference), saved beside the videos. Hidden: run it by its tag, [.demo-calibration].
TEST_CASE("torsion on the demo videos: their calibration, made again", "[.demo-calibration]") {
  const auto files = find_sample_videos();
  if (!video_files_supported() || files.size() != 2) SKIP("needs OpenCV and the sample videos");
  Tracker t;
  (void)t.load_profile("Torsion video");  // its one target may be missing: it's being made
  // From the eye models alone: the profile also loads the one target this replaces, whose eye model
  // the new one would start from.
  t.commands().invoke("models.reset", Json::object());
  t.commands().invoke("calibration.load", {{"file", (fs::path(files[0]).parent_path() / kDemoEyeModels).string()}});
  REQUIRE(t.models().get("oi/eye/model"));
  REQUIRE_FALSE(t.models().get("oi/eye/model")->run.empty());  // loaded with the run that fitted it
  t.commands().invoke("playback.videos", {{"files", files}, {"loop", false}});
  set_steady_reference(t);
  const auto ref = t.models().get("oi/torsion/reference");
  REQUIRE(ref);
  REQUIRE(ref->values["left"].contains("pattern"));
  REQUIRE(ref->values["right"].contains("pattern"));
  // The calibration record (its models, the runs behind them with their frames), beside the videos:
  // the eye model, the head model and the torsion reference.
  const fs::path out = fs::path(files[0]).parent_path() / kDemoOneTarget;
  t.commands().invoke("calibration.save", {{"file", out.string()}});
  CHECK(read_calibration_record(out)["models"].size() == 3);
  WARN("the demo videos' calibration: " << out.string());
}
