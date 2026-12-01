// The dpi plugin (docs/spec/DPI-SPEC.md): the DPI stages on synthetic eye images with known
// pupil, P1 and P4 positions. No real DPI images are available yet (DPI-SPEC 8).
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>
#include <numbers>
#include <random>
#include <set>

#include "dpi.hpp"
#include "glint_as_p1.hpp"
#include "openiris/eye_places.hpp"
#include "openiris/monitor.hpp"
#include "openiris/pupil.hpp"
#include "openiris/outputs.hpp"
#include "dpi/outputs.hpp"  // the plugin's own outputs (PLUGINS-SPEC 18.10)
#include "openiris/pipeline.hpp"
#include "openiris/plugin_loader.hpp"
#include "openiris/profiles.hpp"
#include "openiris/recording.hpp"
#include "openiris/rig.hpp"
#include "openiris/source.hpp"
#include "openiris/synthetic.hpp"
#include "openiris/tracker.hpp"

using namespace oi;
using Catch::Approx;

namespace {

/// A DPI-like eye image: a dark elliptical pupil on a uniform iris, a saturated P1 and a dim
/// Gaussian P4, all at known sub-pixel positions. Pixel centers are at integers (SPEC 9.1); each
/// pixel is the mean of 4 × 4 samples over its area, so edges are anti-aliased.
struct Scene {
  int width = 480;
  int height = 400;
  double pupil_x = 240.37;
  double pupil_y = 199.62;
  double pupil_a = 105;  // semi-axes
  double pupil_b = 95;
  double pupil_angle = 25;  // deg, from +x toward +y
  double pupil_level = 20;
  double iris_level = 120;
  bool p1 = true;
  double p1_x = 215.3;
  double p1_y = 172.8;
  double p1_amplitude = 600;  // saturates: a flat core about 8 px across
  double p1_sigma = 3;
  bool p4 = true;
  double p4_x = 268.9;
  double p4_y = 221.4;
  double p4_amplitude = 110;
  double p4_sigma = 1.5;
  /// A bright fleck that is neither (a reflection off something else), off when its amplitude is 0.
  double fleck_x = 205;
  double fleck_y = 230;
  double fleck_amplitude = 0;
  double fleck_sigma = 1.5;
  /// The lid's skin lit by the light, saturated, from this row down (NaN: none).
  double skin_y = std::numeric_limits<double>::quiet_NaN();
  double noise = 0;  // gray levels
  unsigned seed = 1;

  /// A point on the pupil's edge, at parametric angle t (deg).
  [[nodiscard]] Point edge(double t_deg) const {
    const double t = t_deg * kRadPerDeg;
    const double th = pupil_angle * kRadPerDeg;
    const double u = pupil_a * std::cos(t);
    const double v = pupil_b * std::sin(t);
    return {pupil_x + u * std::cos(th) - v * std::sin(th), pupil_y + u * std::sin(th) + v * std::cos(th)};
  }
};

double spot(double x, double y, double cx, double cy, double amplitude, double sigma) {
  const double r2 = (x - cx) * (x - cx) + (y - cy) * (y - cy);
  if (r2 > 49 * sigma * sigma) return 0;
  return amplitude * std::exp(-r2 / (2 * sigma * sigma));
}

double scene_value(const Scene& s, double x, double y) {
  const double th = s.pupil_angle * kRadPerDeg;
  const double dx = x - s.pupil_x;
  const double dy = y - s.pupil_y;
  const double u = (dx * std::cos(th) + dy * std::sin(th)) / s.pupil_a;
  const double v = (-dx * std::sin(th) + dy * std::cos(th)) / s.pupil_b;
  double value = u * u + v * v <= 1 ? s.pupil_level : s.iris_level;
  if (y >= s.skin_y) value = 255;
  if (s.p1) value += spot(x, y, s.p1_x, s.p1_y, s.p1_amplitude, s.p1_sigma);
  if (s.p4) value += spot(x, y, s.p4_x, s.p4_y, s.p4_amplitude, s.p4_sigma);
  if (s.fleck_amplitude > 0) value += spot(x, y, s.fleck_x, s.fleck_y, s.fleck_amplitude, s.fleck_sigma);
  return std::min(value, 255.0);
}

struct Rendered {
  FramePool pool{1, 480, 400};
  FrameRef frame;

  void render(const Scene& s) {
    frame.reset();  // the pool has one frame: give it back first
    frame = pool.acquire();
    Frame& f = *frame.writable();
    f.resize(s.width, s.height);
    f.mutable_info().roi = Rect{0, 0, s.width, s.height};
    std::mt19937 rng(s.seed);
    std::normal_distribution<double> noise(0.0, 1.0);
    constexpr int kSub = 4;
    for (int y = 0; y < s.height; ++y) {
      std::uint8_t* row = f.mutable_row(y);
      for (int x = 0; x < s.width; ++x) {
        double sum = 0;
        for (int j = 0; j < kSub; ++j) {
          for (int i = 0; i < kSub; ++i) {
            sum += scene_value(s, x - 0.5 + (i + 0.5) / kSub, y - 0.5 + (j + 0.5) / kSub);
          }
        }
        double v = sum / (kSub * kSub);
        if (s.noise > 0) v += s.noise * noise(rng);
        row[x] = static_cast<std::uint8_t>(std::clamp(std::lround(v), 0L, 255L));
      }
    }
  }
  [[nodiscard]] EyeImage image() const { return EyeImage{frame.get(), Eye::Left, {}, {}}; }
};

// Thresholds for the scenes: the pupil threshold halfway between pupil and iris (so the edge
// found is the true edge), the P1 threshold as Ryan's default.
// The pupil as DPI reads it, the core's pupil step's (oi.pupil.centroid), from a rough center as the
// first pass gives it, the rays out to well past the scene's pupil.
PupilMeasure scene_pupil(const EyeImage& image, Point rough) {
  PupilParams p;
  p.threshold = 70;
  p.max_radius = 200;
  PupilMeasure approx = approximate_pupil(image, p);
  approx.cx = rough.x;
  approx.cy = rough.y;
  return refine_pupil(image, approx, p);
}
Ellipse ellipse_of(const PupilMeasure& m) { return moment_ellipse(m.cx, m.cy, m.mu20, m.mu02, m.mu11); }
dpi::P1Params p1_params() { return {}; }
dpi::P4Params p4_params() {
  dpi::P4Params p;
  p.threshold = 50;  // the scenes' pupil is 20 gray: P4's level is 70, halfway to the iris
  return p;
}

double distance(double x0, double y0, double x1, double y1) { return std::hypot(x1 - x0, y1 - y0); }

/// The DPI stages for one view, declared as the tracker does (in the order they run), with a
/// sample laid out from their declarations.
struct Pipeline1 {
  Settings settings;
  std::vector<StagePtr> stages;
  SampleLayoutPtr layout;

  explicit Pipeline1(const std::vector<std::string>& names) {
    load_plugins();  // the DPI stages come from the dpi plugin's module
    std::vector<ComponentDeclaration> declared;
    int k = 0;
    {
      // The source: the eye's image and the cameras' model (PLUGINS-SPEC 3.2, 8.14).
      Declarations source(settings, "source.test.", "source", k++);
      (void)source.provide<out::ImageEye>();
      declared.push_back(source.take());
    }
    for (const auto& n : names) {
      auto s = StageRegistry::instance().create(n);
      REQUIRE(s);
      Declarations d(settings, settings_address("pipeline", n), n, k++);
      s->declare(d);
      declared.push_back(d.take());
      stages.push_back(std::move(s));
    }
    layout = SampleLayout::build(declared, {Eye::Left, Eye::Right});  // throws if they don't fit
    REQUIRE(settings.set("pipeline.pupil.threshold", 70.0).empty());
    REQUIRE(settings.set("pipeline.glints.threshold", 245.0).empty());
    // The sizes are in mm at the eye (D523) and the drawn eyes have no scale of their own: the sizes the pixels were, at the rig's.
    const double mm_per_px = eye_view(settings.snapshot()->rig_ptr()->camera(0), 0).mm_per_px;
    for (const auto& [path, px] : {std::pair<const char*, double>{"pipeline.glints.blob.min_diameter", 1.5},
                                   {"pipeline.glints.blob.max_diameter", 40.0},
                                   {"pipeline.pupil.min_radius", 4.0},
                                   {"pipeline.dpi.p4.blob.min_diameter", 0.5},
                                   {"pipeline.dpi.p4.blob.edge_margin", 3.0},
                                   {"pipeline.dpi.p4.blob.p1_exclusion", 40.0}}) {
      (void)settings.set(path, px * mm_per_px);  // a stage the list doesn't have has no such setting
    }
  }

  std::unique_ptr<SampleBlock> run(const EyeImage& image) {
    const auto snap = settings.snapshot();
    auto sample = SampleBlock::make(layout);
    const int view = layout->view_of(Eye::Left);
    ViewContext v{image, view, *snap, *sample, sample->info.views[static_cast<std::size_t>(view)]};
    for (auto& s : stages) s->process(v);
    return sample;
  }
};

const std::vector<std::string> kDpiStages = {"oi.pupil_approx.blob", "oi.glints.blob", "oi.pupil.centroid", "dpi.p4.blob"};

}  // namespace

TEST_CASE("DPI smoothing keeps flat areas flat and spots where they are") {
  Scene s;
  s.p4 = false;
  Rendered r;
  r.render(s);
  Smoothed sm;
  // Radius 0 copies the pixels.
  sm.compute(r.image(), Rect{10, 10, 20, 20}, 0);
  REQUIRE(sm.area() == Rect{10, 10, 20, 20});
  for (int y = 10; y < 30; ++y) {
    for (int x = 10; x < 30; ++x) REQUIRE(sm.at(x, y) == r.frame->at(x, y));
  }
  // The iris stays at its level; the corner of the image repeats its edge.
  sm.compute(r.image(), Rect{-5, -5, 30, 30}, 2);
  REQUIRE(sm.area() == Rect{0, 0, 25, 25});
  REQUIRE(sm.at(0, 0) == Approx(s.iris_level).margin(1e-3));
  REQUIRE(sm.at(12, 12) == Approx(s.iris_level).margin(1e-3));
  // A symmetric spot stays centered: its brightness-weighted centroid doesn't move.
  sm.compute(r.image(), Rect{195, 152, 41, 41}, 3);
  double m = 0, mx = 0, my = 0;
  for (int y = 152; y < 193; ++y) {
    for (int x = 195; x < 236; ++x) {
      const double w = std::max(0.0, sm.at(x, y) - 100.0);
      m += w;
      mx += w * x;
      my += w * y;
    }
  }
  REQUIRE(mx / m == Approx(s.p1_x).margin(0.02));
  REQUIRE(my / m == Approx(s.p1_y).margin(0.02));
}

TEST_CASE("the pupil step finds the true ellipse, with P1 and P4 in the pupil") {
  Rendered r;
  double max_err = 0;
  for (double angle : {0.0, 25.0, -60.0, 90.0}) {
    for (double shift : {0.0, 0.31, 0.77}) {
      Scene s;
      s.pupil_angle = angle;
      s.pupil_x += shift;
      s.pupil_y -= shift / 2;
      s.p1_x += shift;
      s.p4_x += shift;
      r.render(s);
      // A rough center a few pixels off, as the first pass gives.
      const PupilMeasure pupil = scene_pupil(r.image(), {s.pupil_x + 3.4, s.pupil_y - 2.2});
      INFO("angle " << angle << ", shift " << shift);
      REQUIRE(pupil.good());
      max_err = std::max(max_err, distance(pupil.cx, pupil.cy, s.pupil_x, s.pupil_y));
      const Ellipse e = ellipse_of(pupil);
      REQUIRE(e.major == Approx(2 * s.pupil_a).margin(1.0));
      REQUIRE(e.minor == Approx(2 * s.pupil_b).margin(1.0));
      // Same axis, modulo 180°.
      const double da = std::remainder(e.angle - angle, 180.0);
      REQUIRE(std::abs(da) < 1.0);
      REQUIRE(pupil.area == Approx(kPi * s.pupil_a * s.pupil_b).epsilon(0.01));
      // P1 and P4 are inside: every ray passes them to the edge.
      REQUIRE(pupil.quality > 0.99);
    }
  }
  INFO("max pupil center error " << max_err << " px");
  REQUIRE(max_err < 0.05);
}

TEST_CASE("a reflection on the pupil's edge doesn't dent the pupil, and lowers its quality") {
  Rendered r;
  for (double t : {200.0, 300.0, 45.0}) {
    Scene s;
    const Point at = s.edge(t);
    s.p1_x = at.x;
    s.p1_y = at.y;
    r.render(s);
    const PupilMeasure pupil = scene_pupil(r.image(), {s.pupil_x, s.pupil_y});
    INFO("P1 on the edge at " << t << " deg");
    REQUIRE(pupil.good());
    REQUIRE(distance(pupil.cx, pupil.cy, s.pupil_x, s.pupil_y) < 0.1);
    REQUIRE(pupil.quality < 0.995);  // the edge behind it unseen
    REQUIRE(pupil.quality > 0.9);
  }
}

TEST_CASE("no dark region: no pupil") {
  Scene s;
  s.pupil_level = s.iris_level;  // no pupil
  Rendered r;
  r.render(s);
  PupilParams p;
  p.threshold = 70;
  REQUIRE(refine_pupil(r.image(), approximate_pupil(r.image(), p), p).status == Status::NoPupil);
  // A rough center outside the image altogether.
  s.pupil_level = 20;
  r.render(s);
  REQUIRE(scene_pupil(r.image(), {-1000, -1000}).status == Status::OutOfRoi);
}

TEST_CASE("P1 and P4 are found at their true positions") {
  Rendered r;
  dpi::Workspace w;
  double max_p1 = 0, max_p4 = 0;
  for (double dx : {0.0, 0.23, 0.5, 0.81}) {
    for (double dy : {0.0, 0.37, 0.66}) {
      Scene s;
      s.p1_x += dx;
      s.p1_y += dy;
      s.p4_x -= dy;
      s.p4_y += dx;
      r.render(s);
      const auto p1 = dpi::find_p1(r.image(), {s.pupil_x + 2, s.pupil_y - 3}, p1_params(), w);
      REQUIRE(p1.good());
      max_p1 = std::max(max_p1, distance(p1.x, p1.y, s.p1_x, s.p1_y));
      // The saturated core is about 8.4 px across; the size, from the brightness above the
      // threshold (weights that taper off at the rim), is a little smaller.
      REQUIRE(p1.size > 4);
      REQUIRE(p1.size < 9);
      Ellipse pupil;
      pupil.center = {s.pupil_x, s.pupil_y};
      pupil.major = 2 * s.pupil_a;
      pupil.minor = 2 * s.pupil_b;
      pupil.angle = s.pupil_angle;
      const auto p4 = dpi::find_p4(r.image(), pupil, {p1.x, p1.y}, p4_params(), w);
      REQUIRE(p4.good());
      max_p4 = std::max(max_p4, distance(p4.x, p4.y, s.p4_x, s.p4_y));
      REQUIRE(p4.size > 1);
      REQUIRE(p4.size < 6);
    }
  }
  INFO("max P1 error " << max_p1 << " px, max P4 error " << max_p4 << " px");
  REQUIRE(max_p1 < 0.05);
  REQUIRE(max_p4 < 0.08);
}

TEST_CASE("P4's centroid isn't pulled toward the pixel centers: noise-free, within 0.01 px at every sub-pixel phase") {
  // Measured on the pixel grid, a spot a few pixels across is off by up to 0.06 px (0.026 mean) depending on where it falls in a pixel; resampled four times finer
  // (kP4Resample), by 0.006 (0.003 mean). The scene's P4 is a Gaussian (σ 1.5 px) seen through the same smoothing, at 64 phases of the pixel.
  Rendered r;
  dpi::Workspace w;
  double worst = 0, sum = 0;
  int n = 0;
  for (int a = 0; a < 8; ++a) {
    for (int b = 0; b < 8; ++b) {
      Scene s;
      s.p4_x += a / 8.0;
      s.p4_y += b / 8.0;
      r.render(s);
      Ellipse pupil;
      pupil.center = {s.pupil_x, s.pupil_y};
      pupil.major = 2 * s.pupil_a;
      pupil.minor = 2 * s.pupil_b;
      pupil.angle = s.pupil_angle;
      const auto p4 = dpi::find_p4(r.image(), pupil, {s.p1_x, s.p1_y}, p4_params(), w);
      REQUIRE(p4.good());
      const double e = distance(p4.x, p4.y, s.p4_x, s.p4_y);
      worst = std::max(worst, e);
      sum += e;
      ++n;
    }
  }
  INFO("mean error " << sum / n << " px, worst " << worst << " px");
  CHECK(worst < 0.01);
  CHECK(sum / n < 0.005);
}

TEST_CASE("with sensor noise, the pupil, P1 and P4 stay sub-pixel") {
  Rendered r;
  dpi::Workspace w;
  double sum_pupil = 0, sum_p1 = 0, sum_p4 = 0;
  constexpr int kN = 12;
  for (int i = 0; i < kN; ++i) {
    Scene s;
    s.noise = 3;
    s.seed = static_cast<unsigned>(i + 1);
    s.p1_x += 0.07 * i;
    s.p4_y -= 0.05 * i;
    r.render(s);
    const PupilMeasure pupil = scene_pupil(r.image(), {s.pupil_x - 2, s.pupil_y + 1});
    REQUIRE(pupil.good());
    sum_pupil += distance(pupil.cx, pupil.cy, s.pupil_x, s.pupil_y);
    const auto p1 = dpi::find_p1(r.image(), {pupil.cx, pupil.cy}, p1_params(), w);
    REQUIRE(p1.good());
    sum_p1 += distance(p1.x, p1.y, s.p1_x, s.p1_y);
    const auto p4 = dpi::find_p4(r.image(), ellipse_of(pupil), {p1.x, p1.y}, p4_params(), w);
    REQUIRE(p4.good());
    sum_p4 += distance(p4.x, p4.y, s.p4_x, s.p4_y);
  }
  INFO("mean errors: pupil " << sum_pupil / kN << ", P1 " << sum_p1 / kN << ", P4 " << sum_p4 / kN << " px");
  REQUIRE(sum_pupil / kN < 0.1);
  REQUIRE(sum_p1 / kN < 0.1);
  REQUIRE(sum_p4 / kN < 0.1);
}

TEST_CASE("P1's rough position is the largest bright region: a saturated P4 doesn't pull it away") {
  // A P4 that saturates too, over a smaller area than P1 (an image too bright for DPI, or a small,
  // bright LED): the centroid of every bright pixel (Ryan's rule) lands between them, off P1. The
  // largest bright region is P1. (The rendered eyes' P4
  // saturates only in its center at their default exposure, too little to show this.)
  Rendered r;
  dpi::Workspace w;
  Scene s;
  s.p4_amplitude = 600;
  s.p4_sigma = 2.5;  // a saturated core about 6.5 px across, against P1's 8.4
  r.render(s);
  dpi::P1Params p = p1_params();
  const Point around{s.pupil_x + 2, s.pupil_y - 3};
  p.rough = dpi::P1Params::Rough::All;
  const auto all = dpi::find_p1(r.image(), around, p, w);
  INFO("all bright pixels: " << (all.good() ? distance(all.x, all.y, s.p1_x, s.p1_y) : -1.0) << " px from P1");
  CHECK((!all.good() || distance(all.x, all.y, s.p1_x, s.p1_y) > 1));
  p.rough = dpi::P1Params::Rough::Largest;
  const auto largest = dpi::find_p1(r.image(), around, p, w);
  REQUIRE(largest.good());
  CHECK(distance(largest.x, largest.y, s.p1_x, s.p1_y) < 0.05);
}

TEST_CASE("P1 has a size range: the lit skin below the lid isn't P1, nor is a spot too narrow or too wide") {
  // The largest bright region near the pupil is the skin, lit by the light (an ordinary tracker's
  // camera, which sees the lids): wider than the widest P1, it's set aside.
  Rendered r;
  dpi::Workspace w;
  Scene s;
  s.skin_y = 330;
  r.render(s);
  const Point around{s.pupil_x + 2, s.pupil_y - 3};
  dpi::P1Params p = p1_params();
  p.max_diameter = 1000;  // no limit: the skin is the largest region
  const auto skin = dpi::find_p1(r.image(), around, p, w);
  CHECK((!skin.good() || distance(skin.x, skin.y, s.p1_x, s.p1_y) > 10));
  p = p1_params();
  const auto p1 = dpi::find_p1(r.image(), around, p, w);
  REQUIRE(p1.good());
  CHECK(distance(p1.x, p1.y, s.p1_x, s.p1_y) < 0.05);

  SECTION("P1 next to the skin: the skin is left out of P1's square") {
    Scene near = s;
    near.p1_y = s.skin_y - 22;  // the square (40 px) reaches well into the skin
    r.render(near);
    const auto q = dpi::find_p1(r.image(), around, p, w);
    REQUIRE(q.good());
    CHECK(distance(q.x, q.y, near.p1_x, near.p1_y) < 0.05);
  }
  SECTION("wider than the widest") {
    p.max_diameter = 5;  // P1's saturated core is about 8 px across
    CHECK(dpi::find_p1(r.image(), around, p, w).status == Status::Failed);
  }
  SECTION("narrower than the narrowest") {
    p.min_diameter = 12;
    CHECK(dpi::find_p1(r.image(), around, p, w).status == Status::Failed);
  }
}

TEST_CASE("with rough = lights, P1 is searched around where the light puts it, not around the pupil") {
  // P1 37 px from the pupil's center, beyond a pupil search circle of 20 px; a brighter, larger
  // spot (a second light, a lit fleck) by the pupil's center, far from where the light puts P1.
  Rendered r;
  dpi::Workspace w;
  Scene s;
  s.fleck_x = s.pupil_x + 3;
  s.fleck_y = s.pupil_y + 4;
  s.fleck_amplitude = 600;
  s.fleck_sigma = 4;
  r.render(s);
  const Point around{s.pupil_x, s.pupil_y};
  dpi::P1Params p = p1_params();
  p.search_radius = 20;
  p.predicted_radius = 15;
  REQUIRE(p.rough == dpi::P1Params::Rough::Lights);
  const auto p1 = dpi::find_p1(r.image(), around, p, w, {s.p1_x + 4, s.p1_y - 3});
  REQUIRE(p1.good());
  CHECK(distance(p1.x, p1.y, s.p1_x, s.p1_y) < 0.05);
  // Without a prediction, as largest: around the pupil, the fleck.
  const auto largest = dpi::find_p1(r.image(), around, p, w);
  REQUIRE(largest.good());
  CHECK(distance(largest.x, largest.y, s.fleck_x, s.fleck_y) < 0.5);
  // Nothing bright near where the light puts it: not found, the fleck not taken instead.
  CHECK(dpi::find_p1(r.image(), around, p, w, {s.p1_x + 60, s.p1_y + 60}).status == Status::Failed);
}

TEST_CASE("P4 is searched around where it should be: a dim P4 is found by a brighter fleck in the pupil") {
  Rendered r;
  dpi::Workspace w;
  Scene s;
  s.p4_amplitude = 90;  // dim: about 12 above P4's level once smoothed, the fleck 50
  s.fleck_amplitude = 150;
  r.render(s);
  Ellipse pupil;
  pupil.center = {s.pupil_x, s.pupil_y};
  pupil.major = 2 * s.pupil_a;
  pupil.minor = 2 * s.pupil_b;
  pupil.angle = s.pupil_angle;
  dpi::P4Params p = p4_params();
  p.search_radius = 20;
  const Point predicted{s.p4_x + 3, s.p4_y - 2};  // a little off, as a prediction is
  const auto p4 = dpi::find_p4(r.image(), pupil, {s.p1_x, s.p1_y}, p, w, predicted);
  REQUIRE(p4.good());
  CHECK(distance(p4.x, p4.y, s.p4_x, s.p4_y) < 0.1);
  // Anywhere in the pupil (no prediction, or a search radius of 0): the brightest, the fleck.
  for (const auto& [where, radius] : std::vector<std::pair<Point, double>>{{{}, 20.0}, {predicted, 0.0}}) {
    p.search_radius = radius;
    const auto any = dpi::find_p4(r.image(), pupil, {s.p1_x, s.p1_y}, p, w, where);
    REQUIRE(any.good());
    CHECK(distance(any.x, any.y, s.fleck_x, s.fleck_y) < 0.1);
  }
}

TEST_CASE("P4's level follows the pupil's brightness: the same P4 is found over a dark or a bright pupil") {
  // The level is the pupil's average plus the setting (20 gray levels by default), worked out every frame: a pupil that brightens (the room's light, the exposure,
  // the gain) takes it along. A level fixed at 70 would have all of a pupil of 80 or 100 above it.
  Rendered r;
  dpi::Workspace w;
  const dpi::P4Params p;  // the defaults
  for (const double pupil_level : {5.0, 20.0, 50.0, 80.0, 100.0}) {
    Scene s;
    s.pupil_level = pupil_level;
    s.iris_level = 160;  // brighter than every pupil here
    r.render(s);
    Ellipse pupil;
    pupil.center = {s.pupil_x, s.pupil_y};
    pupil.major = 2 * s.pupil_a;
    pupil.minor = 2 * s.pupil_b;
    pupil.angle = s.pupil_angle;
    const auto p4 = dpi::find_p4(r.image(), pupil, {s.p1_x, s.p1_y}, p, w);
    INFO("pupil at " << pupil_level << " gray levels");
    REQUIRE(p4.good());
    CHECK(w.level == Approx(pupil_level + p.threshold).margin(0.5));  // the level it gives: the pupil's average plus the setting
    CHECK(distance(p4.x, p4.y, s.p4_x, s.p4_y) < 0.1);
    CHECK(p4.size > 1);
    CHECK(p4.size < 6);
    // The setting is the offset above the average: P4 is about 76 gray levels over the pupil once smoothed (110 × 1.5² / (1.5² + 1)), so a threshold above that
    // leaves nothing above the level, over a dark pupil as over a bright one.
    dpi::P4Params high = p;
    high.threshold = 90;
    CHECK(dpi::find_p4(r.image(), pupil, {s.p1_x, s.p1_y}, high, w).status == Status::Failed);
  }
}

TEST_CASE("P4's spot must lie inside the pupil: one that reaches outside it at all is set aside") {
  Rendered r;
  dpi::Workspace w;
  Scene base;
  Ellipse pupil;
  pupil.center = {base.pupil_x, base.pupil_y};
  pupil.major = 2 * base.pupil_a;
  pupil.minor = 2 * base.pupil_b;
  pupil.angle = base.pupil_angle;
  SECTION("P1 on the pupil's edge, half on the iris, when P1 was found elsewhere: P4 is still P4") {
    // P1 found on something else (the skin) leaves the real P1 unexcluded: its inner half is the
    // brightest thing in the pupil, but its spot runs onto the iris.
    Scene s;
    const Point at = s.edge(250);
    s.p1_x = at.x;
    s.p1_y = at.y;
    r.render(s);
    const auto p4 = dpi::find_p4(r.image(), pupil, {s.pupil_x, s.pupil_y + 180}, p4_params(), w);
    REQUIRE(p4.good());
    CHECK(distance(p4.x, p4.y, s.p4_x, s.p4_y) < 0.08);
  }
  SECTION("a P4 on the pupil's edge, wide enough to show inside the edge margin, isn't taken") {
    Scene s;
    const Point at = s.edge(120);
    s.p4_x = at.x;
    s.p4_y = at.y;
    s.p4_sigma = 3;
    s.p4_amplitude = 200;  // 3 px inside the edge, still well above P4's level
    r.render(s);
    CHECK(dpi::find_p4(r.image(), pupil, {s.p1_x, s.p1_y}, p4_params(), w).status == Status::Failed);
  }
  SECTION("a P4 close to the edge, its spot all inside, is found") {
    Scene s;
    const Point at = s.edge(120);
    s.p4_x = at.x + 8 * (s.pupil_x - at.x) / distance(at.x, at.y, s.pupil_x, s.pupil_y);
    s.p4_y = at.y + 8 * (s.pupil_y - at.y) / distance(at.x, at.y, s.pupil_x, s.pupil_y);
    r.render(s);
    const auto p4 = dpi::find_p4(r.image(), pupil, {s.p1_x, s.p1_y}, p4_params(), w);
    REQUIRE(p4.good());
    CHECK(distance(p4.x, p4.y, s.p4_x, s.p4_y) < 0.08);
  }
}

TEST_CASE("P4 isn't taken near P1, near the pupil's edge, or when it isn't there") {
  Rendered r;
  dpi::Workspace w;
  Scene base;
  Ellipse pupil;
  pupil.center = {base.pupil_x, base.pupil_y};
  pupil.major = 2 * base.pupil_a;
  pupil.minor = 2 * base.pupil_b;
  pupil.angle = base.pupil_angle;
  SECTION("within the P1 exclusion: left out, and nothing else is bright enough") {
    Scene s;
    s.p4_x = s.p1_x + 20;
    s.p4_y = s.p1_y + 15;
    r.render(s);
    const auto p1 = dpi::find_p1(r.image(), pupil.center, p1_params(), w);
    REQUIRE(p1.good());
    REQUIRE(dpi::find_p4(r.image(), pupil, {p1.x, p1.y}, p4_params(), w).status == Status::Failed);
  }
  SECTION("within the edge margin") {
    Scene s;
    const Point at = s.edge(120);
    s.p4_x = at.x;
    s.p4_y = at.y;
    r.render(s);
    // With no margin, iris pixels at the edge count: the brightest is the bright side of the edge.
    dpi::P4Params p = p4_params();
    p.edge_margin = 8;
    REQUIRE(dpi::find_p4(r.image(), pupil, {s.p1_x, s.p1_y}, p, w).status == Status::Failed);
  }
  SECTION("no P4 in the image") {
    Scene s;
    s.p4 = false;
    r.render(s);
    REQUIRE(dpi::find_p4(r.image(), pupil, {s.p1_x, s.p1_y}, p4_params(), w).status == Status::Failed);
  }
  SECTION("a single bright pixel is too narrow") {
    Scene s;
    s.p4 = false;
    r.render(s);
    const int x = static_cast<int>(std::lround(s.p4_x));
    const int y = static_cast<int>(std::lround(s.p4_y));
    r.frame.writable()->mutable_row(y)[x] = 250;
    dpi::P4Params p = p4_params();
    p.blur = 0;
    REQUIRE(dpi::find_p4(r.image(), pupil, {s.p1_x, s.p1_y}, p, w).status == Status::Failed);
  }
  SECTION("an empty mask") {
    Ellipse tiny = pupil;
    tiny.major = tiny.minor = 4;
    r.render(base);
    REQUIRE(dpi::find_p4(r.image(), tiny, {base.p1_x, base.p1_y}, p4_params(), w).status == Status::Failed);
  }
}

TEST_CASE("the DPI stages run as a pipeline and write their outputs") {
  Pipeline1 pl(kDpiStages);
  Rendered r;
  Scene s;
  r.render(s);
  const auto sample = pl.run(r.image());
  const int view = pl.layout->view_of(Eye::Left);

  const auto center = sample->read<out::PupilCenter>(view);
  REQUIRE(center.good());
  REQUIRE(distance(center->center.x, center->center.y, s.pupil_x, s.pupil_y) < 0.05);
  REQUIRE(center.header->quality > 0.99);
  REQUIRE(sample->read<out::PupilEllipse>(view)->ellipse.major == Approx(2 * s.pupil_a).margin(1.0));
  REQUIRE(sample->read<out::PupilSize>(view)->area == Approx(kPi * s.pupil_a * s.pupil_b).epsilon(0.01));

  // P1 is the eye's glint, the first; its center, with one light, is the center of the pattern.
  const auto glints = sample->read<out::Glints>(view);
  REQUIRE(glints.good());
  REQUIRE(glints->glints.count == 1);
  const Point p1_at = glints_center(*glints);
  REQUIRE(distance(p1_at.x, p1_at.y, s.p1_x, s.p1_y) < 0.05);
  REQUIRE(glints->glints.items[0].position.x == p1_at.x);

  const auto p4 = sample->read<out::dpi::P4>(view);
  REQUIRE(p4.good());
  REQUIRE(distance(p4->position.x, p4->position.y, s.p4_x, s.p4_y) < 0.08);
  CHECK(p4->level == Approx(s.pupil_level + 20.0).margin(0.5));  // P4's level, as the Eyes tab's zoom draws it: the pupil's average plus the setting's default
  // Its size is an area, px² of the frame, as a glint's: a spot 1 to 6 px across (the diameters the stage's own spot is checked to above) is π/4 of that squared.
  CHECK(p4->size > std::numbers::pi / 4 * 1.0);
  CHECK(p4->size < std::numbers::pi / 4 * 36.0);
  const auto signal = sample->read<out::dpi::P4MinusP1>(view);
  REQUIRE(signal.good());
  REQUIRE(signal->minus_p1.x == p4->position.x - p1_at.x);
  REQUIRE(signal->minus_p1.y == p4->position.y - p1_at.y);
}

TEST_CASE("P4's level is given on a frame with no P4, where the zoom on it is most wanted; not without a pupil or P1") {
  Pipeline1 pl(kDpiStages);
  Rendered r;
  const int view = pl.layout->view_of(Eye::Left);
  {
    Scene s;
    s.p4 = false;
    r.render(s);
    const auto sample = pl.run(r.image());
    const auto p4 = sample->read<out::dpi::P4>(view);
    CHECK(p4.status() == Status::Failed);
    CHECK(p4->level == Approx(s.pupil_level + 20.0).margin(0.5));
    CHECK(std::isnan(p4->position.x));
  }
  {
    Scene s;
    s.p1 = false;  // Ryan's rule: no P1, no P4, and no level worked out
    r.render(s);
    const auto sample = pl.run(r.image());
    const auto p4 = sample->read<out::dpi::P4>(view);
    CHECK(p4.status() == Status::Failed);
    CHECK(std::isnan(p4->level));
  }
}

TEST_CASE("without P1 there's no P4 (Ryan's rule), and without a pupil neither") {
  Pipeline1 pl(kDpiStages);
  Rendered r;
  const int view = pl.layout->view_of(Eye::Left);
  {
    Scene s;
    s.p1 = false;
    r.render(s);
    const auto sample = pl.run(r.image());
    REQUIRE(sample->read<out::PupilCenter>(view).good());
    REQUIRE(sample->read<out::Glints>(view)->glints.count == 0);
    REQUIRE(sample->read<out::dpi::P4>(view).status() == Status::Failed);
    REQUIRE(sample->read<out::dpi::P4MinusP1>(view).status() == Status::Failed);
    REQUIRE(std::isnan(sample->read<out::dpi::P4MinusP1>(view)->minus_p1.x));
  }
  {
    Scene s;
    s.pupil_level = s.iris_level;
    r.render(s);
    const auto sample = pl.run(r.image());
    REQUIRE(sample->read<out::PupilCenter>(view).status() == Status::NoPupil);
    REQUIRE(sample->read<out::Glints>(view)->glints.count == 1);  // P1 is searched anywhere without a pupil
    REQUIRE(sample->read<out::dpi::P4>(view).status() == Status::NoPupil);
    REQUIRE(sample->read<out::dpi::P4MinusP1>(view).status() == Status::NoPupil);
  }
}

TEST_CASE("P4 is searched in the pupil step's ellipse") {
  // The core's pupil step gives the pupil's ellipse, from its area's moments: P4 searches inside it.
  Pipeline1 pl(kDpiStages);
  Rendered r;
  Scene s;  // an elliptical pupil, 210 by 190 px, turned 25°
  r.render(s);
  const auto sample = pl.run(r.image());
  const int view = pl.layout->view_of(Eye::Left);
  const auto ellipse = sample->read<out::PupilEllipse>(view);
  REQUIRE(ellipse.good());
  CHECK(ellipse->ellipse.major == Approx(2 * s.pupil_a).margin(1.0));
  CHECK(ellipse->ellipse.minor == Approx(2 * s.pupil_b).margin(1.0));
  const auto p4 = sample->read<out::dpi::P4>(view);
  REQUIRE(p4.good());
  REQUIRE(distance(p4->position.x, p4->position.y, s.p4_x, s.p4_y) < 0.08);
}

TEST_CASE("P4 needs the glints (P1 is the center of their pattern) and a pupil before it: the layout check says so") {
  load_plugins();
  Settings settings;
  auto p4 = StageRegistry::instance().create("dpi.p4.blob");
  REQUIRE(p4);
  Declarations d(settings, "pipeline.dpi.p4.blob.", "dpi.p4.blob", 0);
  p4->declare(d);
  try {
    (void)SampleLayout::build({d.take()}, {Eye::Left, Eye::Right});
    FAIL("dpi.p4.blob alone should not fit");
  } catch (const LayoutError& e) {
    const auto& problems = e.problems();
    auto mentions = [&](const std::string& id) {
      return std::any_of(problems.begin(), problems.end(), [&](const std::string& p) { return p.find(id) != std::string::npos; });
    };
    REQUIRE(mentions("oi/glints"));  // P1: the center of the glints' pattern, from whichever step finds them
    REQUIRE(mentions("oi/pupil/center"));
  }
}

TEST_CASE("the DPI stages are in components.describe, with their outputs and settings") {
  Tracker t;
  const Json all = t.commands().invoke("components.describe")["components"];
  auto find = [&](const std::string& id) {
    for (const auto& p : all) {
      if (p["id"] == id) return p;
    }
    FAIL("no component " << id);
    return Json();
  };
  auto ids = [](const Json& ports) {
    std::vector<std::string> out;
    for (const auto& p : ports) out.push_back(p["id"]);
    return out;
  };
  auto settings = [](const Json& p) {
    std::vector<std::string> out;
    for (const auto& s : p["settings"]) out.push_back(s["path"]);
    return out;
  };
  auto has = [](const std::vector<std::string>& v, const std::string& x) { return std::find(v.begin(), v.end(), x) != v.end(); };

  // P1 is the core's glint detector: one stage for the core and DPI, with all of P1's options.
  const Json glint = find("oi.glints.blob");
  CHECK(ids(glint["outputs"]) == std::vector<std::string>{"oi/glints"});
  CHECK(has(settings(glint), "pipeline.glints.threshold"));
  CHECK(has(settings(glint), "pipeline.glints.blob.blur"));
  CHECK_FALSE(has(settings(glint), "pipeline.glints.blob.roi_radius"));  // a glint is measured on its own pixels: no window to size
  CHECK(has(settings(glint), "pipeline.glints.blob.min_diameter"));
  CHECK(has(settings(glint), "pipeline.glints.blob.max_diameter"));
  CHECK(has(settings(glint), "pipeline.glints.blob.search"));
  CHECK(has(settings(glint), "pipeline.glints.blob.search_radius"));
  CHECK(has(settings(glint), "pipeline.glints.blob.pick"));
  CHECK(has(settings(glint), "pipeline.glints.blob.max_count"));
  CHECK(glint["developer"].get<std::string>().find("Ressmeyer") != std::string::npos);
  CHECK_FALSE(std::any_of(all.begin(), all.end(), [](const Json& c) { return c["id"] == "glints.p1"; }));  // gone: there is one glint detector

  const Json p4 = find("dpi.p4.blob");
  CHECK(ids(p4["outputs"]) == std::vector<std::string>{"dpi/p4", "dpi/p4/predicted", "dpi/p4/minus_p1"});
  const auto in = ids(p4["inputs"]);
  CHECK(has(in, "oi/glints"));
  CHECK(has(in, "oi/pupil/center"));
  CHECK_FALSE(has(settings(p4), "pipeline.dpi.p4.blob.roi_radius"));  // nor is P4
  CHECK(has(settings(p4), "pipeline.dpi.p4.blob.edge_margin"));
  CHECK(has(settings(p4), "pipeline.dpi.p4.blob.search_radius"));
  CHECK(has(settings(p4), "pipeline.dpi.p4.blob.threshold"));  // P4's own: gray levels above the pupil's average
  CHECK_FALSE(has(settings(p4), "pipeline.pupil.threshold"));  // not the pupil's
}

TEST_CASE("the DPI rig profile's stages fit together, with Ryan's settings") {
  load_plugins();  // the profiles come with the dpi plugin's module
  const auto& profiles = built_in_profiles();
  const auto it = std::find_if(profiles.begin(), profiles.end(), [](const Json& p) { return p["name"] == "DPI binocular rig"; });
  REQUIRE(it != profiles.end());
  REQUIRE(validate_profile(*it).empty());
  Tracker t;
  if (SourceRegistry::instance().find("spinnaker.cameras").has_value()) {
    REQUIRE(t.load_profile("DPI binocular rig").empty());
    CHECK(t.settings().to_json().at("pipeline.pupil.threshold.left") == 30.0);
    CHECK(t.settings().to_json().at("pipeline.glints.threshold.right") == 245.0);
  } else {
    // Without the Spinnaker SDK, the same pipeline on synthetic eyes.
    t.set_pipeline((*it)["pipeline"]);
    t.set_calibration((*it)["calibration"]);
  }
  // Calibrated by dpi.gaze.eye_model, which reads P1 and P4.
  CHECK((*it)["calibration"] == Json::array({"dpi.gaze.eye_model"}));
  CHECK(t.plugin_problems().empty());
  // Its Monitor panel plots P4 − P1, x and y, for both eyes.
  REQUIRE((*it)["monitor"]["panels"][0] == "dpi/p4/minus_p1");
  const Pipeline1 pl(kDpiStages);
  const auto columns = panel_columns("dpi/p4/minus_p1", pl.layout.get(), pl.settings.to_json());
  CHECK(columns.size() == 4);
  CHECK(std::find(columns.begin(), columns.end(), "left_dpi_p4_minus_p1_x") != columns.end());
  CHECK(std::find(columns.begin(), columns.end(), "right_dpi_p4_minus_p1_y") != columns.end());
}

TEST_CASE("the DPI profiles record P4 and its signal, not where P4 was expected: that one is the Recording's to tick") {
  // dpi/p4/predicted is worked out from P1, the pupil and the eye model, all of which a recording has, and it is there to be drawn: so the profiles' record list leaves it out,
  // and the Recording's list of outputs shows it unchecked. A list that takes everything has it too.
  load_plugins();
  const Pipeline1 pl(kDpiStages);
  const auto names_of = [&](const std::vector<std::string>& list) {
    const SampleTable table(*pl.layout, list, pl.settings.to_json());  // named: its columns are read from it
    std::set<std::string> names;
    for (const Column& c : table.columns()) names.insert(c.name);
    return names;
  };
  for (const char* name : {"Synthetic DPI rig (basic)", "Synthetic DPI rig (realistic)", "DPI binocular rig"}) {
    INFO(name);
    const auto& profiles = built_in_profiles();
    const auto it = std::find_if(profiles.begin(), profiles.end(), [&](const Json& p) { return p["name"] == name; });
    REQUIRE(it != profiles.end());
    REQUIRE(validate_profile(*it).empty());
    const std::vector<std::string> list = (*it)["record"]["outputs"].get<std::vector<std::string>>();
    CHECK_FALSE(record_list_has(list, "dpi/p4/predicted"));
    CHECK(record_list_names(list, "dpi/p4"));
    CHECK(record_list_names(list, "dpi/p4/minus_p1"));
    CHECK(record_list_has(list, "oi/glints"));  // the core's, by its prefix
    const auto recorded = names_of(list);
    for (const char* column : {"left_dpi_p4_position_x", "left_dpi_p4_size", "left_dpi_p4_level", "left_dpi_p4_minus_p1_x", "left_glints_1_position_x", "right_pupil_center_x"}) {
      CHECK(recorded.count(column) == 1);
    }
    CHECK(recorded.count("left_dpi_p4_predicted_position_x") == 0);
    CHECK(recorded.count("left_dpi_p4_predicted_search") == 0);
  }
  // Ticked in (or a list that takes everything), it is there: nothing about the output stops it.
  CHECK(names_of({"*"}).count("left_dpi_p4_predicted_position_x") == 1);
  CHECK(names_of({"oi/*", "dpi/p4", "dpi/p4/predicted"}).count("left_dpi_p4_predicted_position_x") == 1);
}

TEST_CASE("synthetic eyes with P4: the DPI profile's stages follow the truth as the eyes move") {
  // The settings of the plugin's profile, so this checks them too.
  load_plugins();  // the profiles come with the dpi plugin's module
  const auto& profiles = built_in_profiles();
  const auto it =
      std::find_if(profiles.begin(), profiles.end(), [](const Json& p) { return p["name"] == "Synthetic DPI rig (basic)"; });
  REQUIRE(it != profiles.end());
  Pipeline1 pl(kDpiStages);
  SyntheticParams sp;
  for (const auto& [path, value] : (*it)["settings"].items()) {
    if (path.rfind("pipeline.", 0) == 0) REQUIRE(pl.settings.set_json(path, value, ChangeOrigin::Profile).empty());
  }
  sp.p4 = (*it)["settings"].value("source.cameras.synthetic.p4", false);
  REQUIRE(sp.p4);
  sp.noise = 2;
  // The profile's search is in mm at the eye (5.5 mm: 80 px on its source's camera, 0.0693 mm a pixel); this bare pipeline has no source, so its rig is the
  // typical default one, a pixel of another size: the same 80 px there.
  {
    const double mm_per_px = eye_view(camera_rig(*pl.settings.snapshot(), 0), 0).mm_per_px;
    REQUIRE(mm_per_px > 0);
    REQUIRE(pl.settings.set("pipeline.glints.blob.search_radius", 80.0 * mm_per_px).empty());
    // The sizes the profile sets are in mm too, at its source's 0.0693 mm a pixel: the same pixels here.
    for (const char* path : {"pipeline.glints.blob.min_diameter", "pipeline.glints.blob.max_diameter", "pipeline.dpi.p4.blob.p1_exclusion"}) {
      if (!(*it)["settings"].contains(path)) continue;
      REQUIRE(pl.settings.set(path, (*it)["settings"][path].get<double>() / (10.4 / 150.0) * mm_per_px).empty());
    }
  }

  FramePool pool{1, sp.width, sp.height};
  const int view = pl.layout->view_of(Eye::Left);
  double max_pupil = 0, max_p1 = 0, max_p4 = 0, sum_p1 = 0, sum_p4 = 0;
  double min_dx = 1e9, max_dx = -1e9;
  int n = 0;
  for (double t = 0; t < 4.0; t += 0.037) {
    FrameRef frame = pool.acquire();
    frame.writable()->resize(sp.width, sp.height);
    frame.writable()->mutable_info().roi = Rect{0, 0, sp.width, sp.height};
    const SyntheticTruth truth = synthetic_truth(Eye::Left, t, sp);
    REQUIRE(truth.p4);
    render_synthetic_eye(*frame.writable(), truth, sp.noise, static_cast<std::uint64_t>(t * 1000) + 1);
    const auto sample = pl.run(EyeImage{frame.get(), Eye::Left, {}, {}});
    INFO("t = " << t << ", pupil " << truth.cx << "," << truth.cy << " r " << truth.radius << ", glint " << truth.glint_x << "," << truth.glint_y << ", p4 " << truth.p4_x << "," << truth.p4_y);
    const auto pupil = sample->read<out::PupilCenter>(view);
    const auto glints = sample->read<out::Glints>(view);
    const auto p4 = sample->read<out::dpi::P4>(view);
    const auto signal = sample->read<out::dpi::P4MinusP1>(view);
    REQUIRE(pupil.good());
    REQUIRE(glints.good());
    REQUIRE(glints->glints.count >= 1);
    const Point p1_at = glints_center(*glints);
    REQUIRE(p4.good());
    REQUIRE(signal.good());
    max_pupil = std::max(max_pupil, distance(pupil->center.x, pupil->center.y, truth.centroid_x, truth.centroid_y));
    const double e1 = distance(p1_at.x, p1_at.y, truth.glint_x, truth.glint_y);
    const double e4 = distance(p4->position.x, p4->position.y, truth.p4_x, truth.p4_y);
    max_p1 = std::max(max_p1, e1);
    max_p4 = std::max(max_p4, e4);
    sum_p1 += e1;
    sum_p4 += e4;
    min_dx = std::min(min_dx, signal->minus_p1.x);
    max_dx = std::max(max_dx, signal->minus_p1.x);
    ++n;
    frame.reset();
  }
  INFO("max errors: pupil " << max_pupil << ", P1 " << max_p1 << ", P4 " << max_p4 << " px; mean P1 " << sum_p1 / n
                            << ", P4 " << sum_p4 / n << " px; P4 - P1 x from " << min_dx << " to " << max_dx);
  // Small spots (about 3 px) and noise: a P1 on the pupil's edge, half on the brighter iris, is
  // pulled toward it by a few tenths of a pixel.
  CHECK(max_pupil < 0.2);
  CHECK(max_p1 < 0.5);
  CHECK(max_p4 < 0.4);
  CHECK(sum_p1 / n < 0.15);
  CHECK(sum_p4 / n < 0.15);
  // P4 - P1 follows the eye's rotation: it moves by 0.4 of the pupil's movement.
  CHECK(max_dx - min_dx > 10);
}

// Not run by ctest (hidden): `openiris_tests "[.timing]"` prints the time per eye image.
TEST_CASE("DPI stages: time per eye image", "[.timing]") {
  Pipeline1 pl(kDpiStages);
  REQUIRE(pl.settings.set("pipeline.pupil_approx.blob.step", 8).empty());
  Rendered r;
  Scene s;
  s.noise = 2;
  r.render(s);
  const EyeImage image = r.image();
  for (int i = 0; i < 20; ++i) (void)pl.run(image);  // warm up
  constexpr int kN = 500;
  const auto t0 = std::chrono::steady_clock::now();
  for (int i = 0; i < kN; ++i) (void)pl.run(image);
  const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / kN;
  WARN("DPI pipeline on " << s.width << " x " << s.height << ", search radius 200 px: " << ms << " ms per eye image");
}

TEST_CASE("P1 is the glint stage, and P4 looks for itself the same way: one search, the same options (the PI, 2026-11-25)") {
  // The glint stage and dpi.p4.blob declare `search` (model, pupil or anywhere) and `search_radius` (mm at the eye) through glint_search.hpp: the same type, choices, range and units.
  Pipeline1 blob({"oi.pupil_approx.blob", "oi.glints.blob", "oi.pupil.centroid"});
  Pipeline1 four({"oi.pupil_approx.blob", "oi.glints.blob", "oi.pupil.centroid", "dpi.p4.blob"});
  auto find = [](const Pipeline1& pl, const std::string& path) {
    for (const auto& d : pl.settings.descriptors()) {
      if (d.path == path) return d;
    }
    FAIL("no setting " << path);
    return ParamDesc{};
  };
  // P4 looks for itself the same way (the PI: "window and search radius for P4 but not for P1"): the same options, its own default size, and each says what it
  // looks for in its label; the measuring windows are called that, not "window".
  for (const char* name : {"search", "search_radius"}) {
    INFO(name);
    const std::string eye = std::string(name) == "search_radius" ? ".left" : "";  // the radius is per eye, as every radius is
    const ParamDesc a = find(blob, std::string("pipeline.glints.blob.") + name + eye);
    const ParamDesc c = find(four, std::string("pipeline.dpi.p4.blob.") + name + eye);
    CHECK(a.type == c.type);
    CHECK(a.min == c.min);
    CHECK(a.max == c.max);
    CHECK(a.units == c.units);
    CHECK(a.choices == c.choices);
    CHECK(a.preview.kind == c.preview.kind);  // both draw a circle round where they look (the Eyes tab lists them)
  }
  CHECK(find(four, "pipeline.dpi.p4.blob.search_radius.left").label == "P4 search radius");
  CHECK(find(blob, "pipeline.glints.blob.search_radius.left").label == "Glint search radius");
  CHECK(find(blob, "pipeline.glints.blob.min_diameter.left").label == "Smallest glint");
  CHECK(find(blob, "pipeline.glints.blob.max_diameter.left").label == "Largest glint");
  const ParamDesc radius = find(blob, "pipeline.glints.blob.search_radius.left");
  CHECK(radius.units == "mm");
  const ParamDesc mode = find(blob, "pipeline.glints.blob.search");
  CHECK(mode.choices == std::vector<std::string>{"model", "pupil", "anywhere"});
  // The glint stage looks around the pupil by default (the lights' glints are found together by the model's arrangement with `model`, PLUGINS-SPEC 8.5.3); DPI's profiles say `model`.
  CHECK(std::get<std::string>(mode.default_value) == "pupil");
  // No setting is in pixels or pupil radii where it is a distance at the eye.
  for (const auto& d : blob.settings.descriptors()) CHECK(d.units != "pupil radii");
}
