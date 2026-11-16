// Torsion on real irises: the OpenIris demo videos (needs OpenCV and the sample videos from the
// OpenIris repository). The subject rolls the head in front of cameras that stay still, so both
// eyes' irises turn about the same in the images: how well the two eyes agree measures the method.
// OI_TORSION_OUT=file.tsv writes each frame's torsion, for a closer look.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <string>
#include <vector>

#include "openiris/tracker.hpp"
#include "openiris/video_source.hpp"

using namespace oi;

namespace {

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
  // The reference: the steadiest look, the head still (frames 190 to 240), as Set torsion reference
  // would take it; its model holds the time span, and the torsion step completes it. A window
  // with some head roll in it blurs the reference and costs every frame after it.
  const double rate = t.source()->cameras()[0].frame_rate;
  Model m;
  m.id = "oi/model/torsion_reference";
  m.source = "typed";
  m.values = {{"left", {{"from", 190 / rate}, {"to", 240 / rate}}}, {"right", {{"from", 190 / rate}, {"to", 240 / rate}}}};
  t.models().set(m);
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
  // Today: both measured in 83 % of the frames, 0.53 deg apart (robust SD), more than 2 deg apart in
  // 0.2 %, about 11 of the 12 wedges counted. On the earlier, more compressed demo videos (until
  // 2026-11-16): 86 %, 0.68 deg and 1.4 %; before the wedges and the clip (then with the reference
  // at 660 to 760 and the frames from 800): 55 %, 1.4 deg and 15 %.
  CHECK(both > 0.75);
  CHECK(sd < 0.7);
  CHECK(far < 0.01);
  WARN("torsion on the demo videos: both eyes measured in " << 100 * both << " % of the frames; left minus right "
                                                            << sd << " deg (robust SD), beyond 2 deg in " << 100 * far
                                                            << " %; " << wedges / measured << " wedges of 12 counted");
}
