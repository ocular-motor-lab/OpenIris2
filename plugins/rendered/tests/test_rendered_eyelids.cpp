// The eyelids for infrared cameras (PLUGINS-SPEC 24) against the rendered eyes' truth: the lids'
// margins at the pupil's column and the eye's corners, with ordinary lashes and with mascara.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <optional>
#include <string>
#include <vector>

#include "openiris/clock.hpp"
#include "openiris/tracker.hpp"
#include "rendered_eye.hpp"

using namespace oi;

namespace {

double median(std::vector<double> v) {
  if (v.empty()) return kNaN;
  std::nth_element(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(v.size() / 2), v.end());
  return v[v.size() / 2];
}

}  // namespace

TEST_CASE("rendered eyes: the eye's corners, where the lids meet, either side of the pupil", "[rendered]") {
  const RenderedEyeParams p;
  for (const Eye eye : kEyes) {
    const RenderedEyeTruth t = rendered_eye_truth(p, eye == Eye::Left ? 0 : 1, rendered_eye_looking(eye, 0, 0, 0, p));
    INFO(to_string(eye) << " eye");
    REQUIRE(std::isfinite(t.corner_temporal_x));
    REQUIRE(std::isfinite(t.corner_nasal_x));
    // Either side of the pupil, and the margins above and below it.
    CHECK((t.corner_temporal_x - t.pupil_x) * (t.corner_nasal_x - t.pupil_x) < 0);
    CHECK(t.upper_lid_y < t.pupil_y);
    CHECK(t.lower_lid_y > t.pupil_y);
  }
}

TEST_CASE("rendered eyes: eyelids.edges finds the lids against the truth, with lashes and with mascara", "[rendered]") {
  for (const bool mascara : {false, true}) {
    INFO((mascara ? "mascara" : "ordinary lashes"));
    Tracker t;
    REQUIRE(t.load_profile("Realistic synthetic eyes, one camera per eye").empty());
    t.settings().set("source.rendered.mascara", mascara);
    // The whole sensor: the profile's window cuts the upper lid off.
    for (int c = 0; c < 2; ++c) {
      const std::string roi = "source.rendered.camera" + std::to_string(c) + ".roi.";
      t.settings().set(roi + "x", std::int64_t{0});
      t.settings().set(roi + "y", std::int64_t{0});
      t.settings().set(roi + "width", std::int64_t{0});
      t.settings().set(roi + "height", std::int64_t{0});
    }
    t.add_step("eyelids.edges");
    REQUIRE(t.plugin_problems().empty());
    t.commands().invoke("tracking.start");
    const double start = now();
    while (t.stats().live_processed < 60 && now() - start < 60) sleep_until(now() + 0.05);
    REQUIRE(t.stats().live_processed >= 60);
    RenderedEyeParams p;  // the truth: the profile changes only the frame rate and the ROIs
    p.mascara = mascara;
    std::vector<double> upper_err, lower_err;  // signed: + below the truth
    double iris = kNaN;
    int open = 0;
    for (int k = 0; k < 20; ++k) {
      const auto s = t.latest_sample();
      REQUIRE(s);
      for (const Eye eye : kEyes) {
        const int view = s->layout().view_of(eye);
        REQUIRE(view >= 0);
        const ViewInfo& vi = s->info.views[static_cast<std::size_t>(view)];
        const RenderedEyeTruth truth = rendered_eye_truth(p, vi.camera, eye, rendered_eye_state(eye, vi.hw_timestamp, p));
        if (!(truth.lower_lid_y - truth.upper_lid_y > 0.5 * truth.iris_diameter)) continue;  // a blink
        ++open;
        const auto o = s->read<out::EyelidsOpening>(eye);
        if (!o) continue;
        if (std::isfinite(o->upper)) upper_err.push_back(o->upper - truth.upper_lid_y);
        if (std::isfinite(o->lower)) lower_err.push_back(o->lower - truth.lower_lid_y);
        iris = truth.iris_diameter;
      }
      sleep_until(now() + 0.1);
    }
    t.commands().invoke("tracking.stop");
    REQUIRE(open >= 20);
    const double found_up = static_cast<double>(upper_err.size()) / open;
    const double found_lo = static_cast<double>(lower_err.size()) / open;
    auto absolute = [](std::vector<double> v) {
      for (auto& x : v) x = std::abs(x);
      return v;
    };
    const double up = median(absolute(upper_err)), lo = median(absolute(lower_err));
    WARN((mascara ? "mascara" : "ordinary lashes")
         << ": upper lid found in " << found_up * 100 << " % of open eyes, " << up << " px from the truth (median; "
         << median(upper_err) << " signed, + below); lower lid " << found_lo * 100 << " %, " << lo << " px ("
         << median(lower_err) << " signed); the iris " << iris << " px across");
    CHECK(found_up >= 0.9);
    CHECK(found_lo >= 0.8);
    // Within 2.5 % of the iris's diameter (0.3 mm) in the median; with mascara's thick lashes over the
    // margin, 3.5 % (measured: 1.4 to 2.2 px and 3 to 4 px, the upper lid 5 to 6 px with mascara).
    const double bar = (mascara ? 0.035 : 0.025) * iris;
    CHECK(up < bar);
    CHECK(lo < bar);
  }
}
