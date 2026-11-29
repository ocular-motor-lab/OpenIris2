// The pupil's fitted shape (D534, #99) against the rendered eyes' truth with the upper lid brought down
// over the pupil: the renderer knows where the whole pupil is, and how much of its edge the lids hide,
// so the area centroid and the fit can each be held against what they are after.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "openiris/clock.hpp"
#include "openiris/eye_model.hpp"
#include "openiris/rendered_eye.hpp"
#include "openiris/stats.hpp"
#include "openiris/tracker.hpp"

using namespace oi;

namespace {

struct ViewScore {
  double visible;                 ///< The truth: the share of the pupil's edge the lids leave seen.
  double center_area, center_fit; ///< Distance from the true center, px.
  double size_blob, size_fit;     ///< Area-equivalent radius over the true one.
  double quality, gap;            ///< What the fit says of itself.
};

}  // namespace

TEST_CASE("rendered eyes: the fitted pupil shape against the truth with the upper lid over the pupil", "[rendered][pupil][shape]") {
  std::vector<ViewScore> all;
  for (const double lid : {18.0, 6.0, 2.0, -1.0}) {  // the upper margin's height, deg, straight ahead: the default, then down over the pupil
    Tracker t;
    REQUIRE(t.load_profile("Realistic synthetic eyes, one camera per eye").empty());
    REQUIRE(t.settings().set("source.rendered.motion", 0.0).empty());   // still, looking straight ahead
    REQUIRE(t.settings().set("source.rendered.torsion", 0.0).empty());
    REQUIRE(t.settings().set("source.rendered.upper_lid", lid).empty());
    REQUIRE(t.plugin_problems().empty());
    t.commands().invoke("tracking.start", {{"pacing", "as_fast_as_possible"}});
    // 60 frames first, however slowly they come: it fails only when they stop for 30 s.
    std::uint64_t seen = t.stats().live_processed;
    double grew = now();
    while (seen < 60) {
      REQUIRE(now() - grew < 30.0);
      sleep_until(now() + 0.01);
      if (const std::uint64_t c = t.stats().live_processed; c != seen) {
        seen = c;
        grew = now();
      }
    }
    RenderedEyeParams p;  // the truth: the profile changes only the frame rate and the ROIs
    p.motion = 0.0;
    p.torsion = 0.0;
    p.upper_lid = lid;
    std::vector<ViewScore> frames;
    std::optional<std::uint64_t> last;
    grew = now();
    for (int k = 0; k < 12; ++k) {
      auto s = t.latest_sample();
      REQUIRE(s);
      while (last && s->info.sequence == *last) {
        REQUIRE(now() - grew < 30.0);
        sleep_until(now() + 0.01);
        s = t.latest_sample();
        REQUIRE(s);
      }
      last = s->info.sequence;
      grew = now();
      for (const Eye eye : kEyes) {
        const int view = s->layout().view_of(eye);
        REQUIRE(view >= 0);
        const ViewInfo& vi = s->info.views[static_cast<std::size_t>(view)];
        const RenderedEyeTruth truth = rendered_eye_truth(p, vi.camera, eye, rendered_eye_state(eye, vi.hw_timestamp, p));
        const auto c = s->read<out::PupilCenter>(eye);
        const auto z = s->read<out::PupilSize>(eye);
        const auto h = s->read<out::PupilShape>(eye);
        if (!c.good() || !z.good() || !h.good() || !std::isfinite(h->center.x) || !std::isfinite(truth.pupil_x)) continue;
        // The fit's area-equivalent radius: r0² plus half the squares of the harmonics' amplitudes (order 1 is zero about its center).
        double sq = h->radius * h->radius;
        for (int i = 0; i < h->cosines.count; ++i) {
          sq += 0.5 * (h->cosines.values[static_cast<std::size_t>(i)] * h->cosines.values[static_cast<std::size_t>(i)] +
                       h->sines.values[static_cast<std::size_t>(i)] * h->sines.values[static_cast<std::size_t>(i)]);
        }
        const double true_r = std::sqrt(truth.pupil_area / kPi);
        frames.push_back({truth.pupil_edge_visible, std::hypot(c->center.x - truth.pupil_x, c->center.y - truth.pupil_y),
                          std::hypot(h->center.x - truth.pupil_x, h->center.y - truth.pupil_y), std::sqrt(z->area / kPi) / true_r,
                          std::sqrt(sq) / true_r, h.header->quality, h->gap});
      }
      sleep_until(now() + 0.1);
    }
    t.commands().invoke("tracking.stop");
    REQUIRE(frames.size() >= 8);
    auto med = [&](double ViewScore::*field) {
      std::vector<double> v;
      for (const ViewScore& f : frames) v.push_back(f.*field);
      return median(v);
    };
    WARN("upper lid " << lid << " deg: edge seen " << med(&ViewScore::visible) * 100 << " % (truth); center error, median: area centroid "
                      << med(&ViewScore::center_area) << " px, fit " << med(&ViewScore::center_fit) << " px; size over the truth: blob "
                      << med(&ViewScore::size_blob) << ", fit " << med(&ViewScore::size_fit) << "; the fit's quality " << med(&ViewScore::quality)
                      << ", gap " << med(&ViewScore::gap) << " deg (" << frames.size() << " views)");
    // The eye open (the default lid): the area centroid and the fit are both on the truth, and the fit gives up nothing.
    if (lid == 18.0) {
      CHECK(med(&ViewScore::center_area) < 0.5);
      CHECK(med(&ViewScore::center_fit) < 0.5);
      CHECK(std::abs(med(&ViewScore::size_fit) - 1.0) < 0.05);
    }
    // The lid brought down over part of the pupil. Measured: the lid's margin is taken for the pupil's edge (the rays that meet it are
    // seen), so the fit is no better than the centroid but a few tenths of a px, which is where it stands until the pupil step reads the
    // lids: what is checked is that it is not worse.
    if (lid == 6.0) CHECK(med(&ViewScore::center_fit) < med(&ViewScore::center_area) + 0.5);
    all.insert(all.end(), frames.begin(), frames.end());
  }
  CHECK(all.size() >= 40);
}
