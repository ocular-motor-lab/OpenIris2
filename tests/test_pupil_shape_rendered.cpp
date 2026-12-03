// The pupil's fitted shape (D534, #99) against the rendered eyes' truth with the upper lid brought down
// over the pupil: the renderer knows where the whole pupil is, and how much of its edge the lids hide,
// so the area centroid and the fit can each be held against what they are after. Three ways: the lids not
// read (the default: a ray that stops on a lid's margin is taken for the pupil's edge), the eyelids step's
// outline read, and the true lids read (pipeline.pupil.centroid.use_lids).
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <optional>
#include <sstream>
#include <string>
#include <memory>
#include <vector>

#include "openiris/clock.hpp"
#include "openiris/eye_model.hpp"
#include "openiris/pipeline.hpp"
#include "openiris/rendered_eye.hpp"
#include "openiris/stats.hpp"
#include "openiris/tracker.hpp"
#include "rendered_support.hpp"
#include "test_family.hpp"

using namespace oi;

namespace {

/// The rendered subject's parameters the test's lids step reads the truth with.
RenderedEyeParams g_truth;

/// A step that gives the eyelids' outline from the renderer's truth: each lid the parabola through the eye's corners and its margin at the
/// pupil's column, as the eyelids step draws them. What the pupil step does when the lids are right.
class TruthLids : public Stage {
 public:
  void declare(Declarations& d) override {
    d.describe("True lids (test)", "The rendered eye's lids", "For tests.", "The eyelids' outline, from the renderer's truth.");
    (void)d.require<out::ImageEye>("The eye's image.");
    outline_ = d.provide<out::EyelidsOutline>("The lids.");
  }
  void process(ViewContext& v) override {
    const RenderedEyeTruth t = rendered_eye_truth(g_truth, v.info.camera, v.eye(), rendered_eye_state(v.eye(), v.info.hw_timestamp, g_truth));
    const bool temporal_left = t.corner_temporal_x < t.corner_nasal_x;
    const Point left{temporal_left ? t.corner_temporal_x : t.corner_nasal_x, temporal_left ? t.corner_temporal_y : t.corner_nasal_y};
    const Point right{temporal_left ? t.corner_nasal_x : t.corner_temporal_x, temporal_left ? t.corner_nasal_y : t.corner_temporal_y};
    if (!std::isfinite(left.x) || !std::isfinite(right.x) || !std::isfinite(t.pupil_x) || !std::isfinite(t.upper_lid_y) ||
        !std::isfinite(t.lower_lid_y) || !(t.pupil_x > left.x && t.pupil_x < right.x)) {
      v.write(outline_, Status::Failed);
      return;
    }
    // The parabola through the corners and a margin at the pupil's column (Lagrange's).
    auto lid = [&](double margin_y, double x) {
      const double x0 = left.x, x1 = t.pupil_x, x2 = right.x;
      return left.y * (x - x1) * (x - x2) / ((x0 - x1) * (x0 - x2)) + margin_y * (x - x0) * (x - x2) / ((x1 - x0) * (x1 - x2)) +
             right.y * (x - x0) * (x - x1) / ((x2 - x0) * (x2 - x1));
    };
    auto& ol = v.write(outline_, Status::Good, 1.0);
    constexpr int kHalf = 16;
    ol.outline.count = 2 * kHalf;
    for (int i = 0; i <= kHalf; ++i) {
      const double x = left.x + (right.x - left.x) * i / kHalf;
      ol.outline.points[static_cast<std::size_t>(i)] = Point{x, lid(t.lower_lid_y, x)};
    }
    for (int i = 1; i < kHalf; ++i) {
      const double x = right.x - (right.x - left.x) * i / kHalf;
      ol.outline.points[static_cast<std::size_t>(kHalf + i)] = Point{x, lid(t.upper_lid_y, x)};
    }
  }

 private:
  Out<out::EyelidsOutline> outline_;
};

struct ViewScore {
  double visible;                 ///< The truth: the share of the pupil's edge the lids leave seen.
  double size_seen;               ///< The size of the part of the pupil they leave seen (seen_size), over the whole pupil's.
  double center_area, center_fit; ///< Distance from the true center, px.
  double size_blob, size_fit;     ///< Area-equivalent radius over the true one.
  double quality, gap;            ///< What the fit says of itself.
  double lids_found = 0, lid_error = 0;  ///< The eyelids step: whether it gave an outline, and how far its upper margin is from the truth's, px.
};

/// The area-equivalent radius, over the disc's, of the part of a disc that a chord leaves when `edge` of its edge is on that part's side:
/// a segment of central angle θ = 2π edge has the area r² (θ − sin θ) / 2.
double seen_size(double edge) {
  const double theta = kTwoPi * std::clamp(edge, 0.0, 1.0);
  return std::sqrt((theta - std::sin(theta)) / kTwoPi);
}

/// Whether two states of the eye are the same: the gaze, the torsion, the pupil and the lids.
bool same_state(const RenderedEyeState& a, const RenderedEyeState& b) {
  auto near = [](double x, double y) { return std::abs(x - y) < 1e-9; };
  return near(a.h, b.h) && near(a.v, b.v) && near(a.torsion, b.torsion) && near(a.pupil_diameter, b.pupil_diameter) &&
         near(a.upper_lid, b.upper_lid) && near(a.lower_lid, b.lower_lid);
}

/// A number to `places` decimal places.
std::string fixed(double x, int places) {
  std::ostringstream o;
  o << std::fixed << std::setprecision(places) << x;
  return o.str();
}

}  // namespace

TEST_CASE("rendered eyes: the fitted pupil shape against the truth with the upper lid over the pupil", "[rendered][pupil][shape]") {
  std::vector<ViewScore> all;
  // Each lid height twice: the lids' margin taken for the pupil's edge as it is by default, and the eyelids' outline read (pipeline.pupil.centroid.use_lids).
  if (!StageRegistry::instance().create("oi.test.truth_lids")) {
    declare_test_family();
    StageRegistry::instance().add({"test", "truth_lids", "", [] { return std::make_unique<TruthLids>(); }});
  }
  enum class Lids { NotRead, Step, True };
  for (const Lids mode : {Lids::NotRead, Lids::Step, Lids::True})
  for (const double lid : {18.0, 6.0, 2.0, -1.0}) {
    const bool lids = mode != Lids::NotRead;  // the upper margin's height, deg, straight ahead: the default, then down over the pupil
    Tracker t;
    REQUIRE(t.load_profile("Realistic synthetic eyes, one camera per eye").empty());
    REQUIRE(t.settings().set("source.cameras.rendered.motion", 0.0).empty());   // still, looking straight ahead
    REQUIRE(t.settings().set("source.cameras.rendered.torsion", 0.0).empty());
    REQUIRE(t.settings().set("source.cameras.rendered.upper_lid", lid).empty());
    g_truth = RenderedEyeParams{};
    g_truth.motion = 0.0;
    g_truth.torsion = 0.0;
    g_truth.upper_lid = lid;
    if (lids) {
      // The profile has no eyelids step (it is one to add): the eyelids step for its own lids, the truth's step for the true ones.
      REQUIRE_FALSE(t.add_step(mode == Lids::True ? "oi.test.truth_lids" : "oi.eyelids.edges").empty());
      REQUIRE(t.settings().set("pipeline.pupil.centroid.use_lids", true).empty());
    }
    REQUIRE(t.plugin_problems().empty());
    t.commands().invoke("tracking.start", {{"pacing", "as_fast_as_possible"}});
    // 3 s of the frames' own time first (the eyelids step holds the eye's corners over 2 s), however slowly they come.
    REQUIRE(test::wait_frame_time(t, 3.0));
    double grew = now();
    RenderedEyeParams p;  // the truth: the profile changes only the frame rate and the ROIs
    p.motion = 0.0;
    p.torsion = 0.0;
    p.upper_lid = lid;
    std::vector<ViewScore> frames;
    const auto* source = dynamic_cast<const RenderedEyeSource*>(t.source());
    REQUIRE(source);
    int drawn_otherwise = 0;  // views whose frame the source drew in another state than the truth's
    std::ostringstream first_otherwise;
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
        const RenderedEyeState state = rendered_eye_state(eye, vi.hw_timestamp, p);
        // The frame read is the one the truth describes: the source drew it with the truth's lid, gaze and pupil (the lid's setting reached it
        // before the first frame, the lid neither followed the eye nor blinked, the frame's time is the truth's).
        if (const auto drawn = source->state(vi.camera, eye, vi.frame_number); !drawn || !same_state(*drawn, state)) {
          if (++drawn_otherwise == 1) {
            first_otherwise << to_string(eye) << " eye, frame " << vi.frame_number << ": "
                            << (drawn ? "drawn with the upper lid at " + std::to_string(drawn->upper_lid) + " deg" : std::string("not kept by the source"));
          }
        }
        const RenderedEyeTruth truth = rendered_eye_truth(p, vi.camera, eye, state);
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
        double lids_found = 0, lid_error = kNaN;
        if (mode == Lids::Step) {
          const auto o = s->read<out::EyelidsOpening>(eye);
          lids_found = o.good() ? 1.0 : 0.0;
          if (o.good()) lid_error = std::abs(o->upper - truth.upper_lid_y);
        }
        frames.push_back({truth.pupil_edge_visible, seen_size(truth.pupil_edge_visible),
                          std::hypot(c->center.x - truth.pupil_x, c->center.y - truth.pupil_y),
                          std::hypot(h->center.x - truth.pupil_x, h->center.y - truth.pupil_y), std::sqrt(z->area / kPi) / true_r,
                          std::sqrt(sq) / true_r, h.header->quality, h->gap, lids_found, lid_error});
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
    // Every line of the report shorter than the console's 80 columns, its numbers to fixed places. Catch2 breaks a longer line after a '.'
    // or a '-', inside a number, at a place that moves with the numbers before it; a reader that doesn't join them again goes on to the next
    // case's numbers: the lids not read at -1° once read as a whole pupil, 0.05 px off, from the eyelids step's case at 18° below it.
    WARN((mode == Lids::True ? "true lids read" : lids ? "eyelids step read" : "lids not read") << ", upper lid " << fixed(lid, 0) << " deg ("
         << frames.size() << " views):\n  edge seen " << fixed(med(&ViewScore::visible) * 100, 1) << " % (truth)"
         << "\n  center error, median: area centroid " << fixed(med(&ViewScore::center_area), 2) << " px, fit " << fixed(med(&ViewScore::center_fit), 2)
         << " px\n  size over the truth: blob " << fixed(med(&ViewScore::size_blob), 3) << ", fit " << fixed(med(&ViewScore::size_fit), 3)
         << "; seen part " << fixed(med(&ViewScore::size_seen), 3) << "\n  the fit's quality " << fixed(med(&ViewScore::quality), 2) << ", gap "
         << fixed(med(&ViewScore::gap), 1) << " deg\n  the eyelids step: the lids in " << fixed(med(&ViewScore::lids_found) * 100, 0)
         << " % of them, " << fixed(med(&ViewScore::lid_error), 1) << " px off the truth");
    {
      // Every frame read was drawn as the truth has it.
      INFO(first_otherwise.str());
      CHECK(drawn_otherwise == 0);
    }
    // The lids not read, the blob is the part of the pupil the lids leave: its size is the size of a disc's part cut off by a chord with the
    // truth's share of the edge seen (within 8 %: the lid's margin is curved, and darker than the skin above it). A whole pupil under a lid
    // at -1° (a frame drawn with the lid up) would be 27 % over.
    if (mode == Lids::NotRead) CHECK(std::abs(med(&ViewScore::size_blob) - med(&ViewScore::size_seen)) < 0.08);
    // The eye open (the default lid): the area centroid and the fit are both on the truth, and the fit gives up nothing.
    if (lid == 18.0 && mode == Lids::NotRead) {
      CHECK(med(&ViewScore::center_area) < 0.5);
      CHECK(med(&ViewScore::center_fit) < 0.5);
      CHECK(std::abs(med(&ViewScore::size_fit) - 1.0) < 0.05);
    }
    // The lid brought down over part of the pupil, the lids not read: the lid's margin is taken for the pupil's edge (the rays that meet it
    // are seen), so the fit is no better than the centroid, and says so only by chance: what is checked is that it is not worse.
    if (lid == 6.0 && mode == Lids::NotRead) CHECK(med(&ViewScore::center_fit) < med(&ViewScore::center_area) + 0.5);
    // Read off, as it is by default, or the eyelids step's, whichever the lids it found: the eye open is as well measured either way.
    if (lid == 18.0) CHECK(med(&ViewScore::center_fit) < 0.5);
    // The true lids read (the rays that stop on a lid are unseen): with a third of the pupil's edge under the lid, the fit's center is
    // under 0.7 of the area centroid's error and its size within 5 % of the truth's (the blob's is 6 % low); the gap says there is one.
    // With nearly half of it under, the center is still the better of the two.
    if (mode == Lids::True && lid == 2.0) {
      CHECK(med(&ViewScore::center_fit) < 0.7 * med(&ViewScore::center_area));
      CHECK(std::abs(med(&ViewScore::size_fit) - 1.0) < 0.05);
      CHECK(med(&ViewScore::gap) > 60.0);
    }
    if (mode == Lids::True && lid == -1.0) CHECK(med(&ViewScore::center_fit) < med(&ViewScore::center_area));
    // The eyelids step's own outline, with the lid over the pupil, is far from the truth's (it distrusts a pupil with a lid over it: about
    // 40 px at 6°): reading it changes little. Not asserted: it is where the lids stand, and what a better eyelids step would improve.
    all.insert(all.end(), frames.begin(), frames.end());
  }
  CHECK(all.size() >= 40);
}
