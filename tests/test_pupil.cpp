// Pupil accuracy against the synthetic ground truth (spec 20).
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>

#include "openiris/pupil.hpp"
#include "openiris/synthetic.hpp"

using namespace oi;

namespace {

struct Rendered {
  FramePool pool{1, 320, 240};
  FrameRef frame;
  SyntheticTruth truth;
};

void render(Rendered& r, const SyntheticParams& p, double t, Eye eye = Eye::Left) {
  r.frame.reset();  // the pool has one frame: give it back first
  r.frame = r.pool.acquire();
  r.frame.writable()->resize(p.width, p.height);
  r.frame.writable()->mutable_info().roi = Rect{0, 0, p.width, p.height};
  r.truth = synthetic_truth(eye, t, p);
  render_synthetic_eye(*r.frame.writable(), r.truth, p.noise, static_cast<std::uint64_t>(t * 1000));
}

PupilMeasure measure(const Rendered& r, PupilParams pp = {}) {
  EyeImage img{r.frame.get(), Eye::Left, {}, {}};
  return refine_pupil(img, approximate_pupil(img, pp), pp);
}

}  // namespace

TEST_CASE("the centroid matches the truth on a noise-free irregular pupil") {
  SyntheticParams p;
  p.noise = 0;
  p.glint = false;
  Rendered r;
  double max_err = 0;
  for (double t = 0; t < 3.0; t += 0.137) {
    render(r, p, t);
    const auto m = measure(r);
    REQUIRE(m.good());
    max_err = std::max(max_err, std::hypot(m.cx - r.truth.centroid_x, m.cy - r.truth.centroid_y));
    REQUIRE(std::abs(m.area - r.truth.area()) / r.truth.area() < 0.02);
  }
  INFO("max centroid error " << max_err << " px");
  REQUIRE(max_err < 0.05);
}

TEST_CASE("the centroid stays accurate with sensor noise") {
  SyntheticParams p;
  p.noise = 3;
  p.glint = false;
  Rendered r;
  double sum = 0;
  int n = 0;
  for (double t = 0; t < 3.0; t += 0.05) {
    render(r, p, t);
    const auto m = measure(r);
    REQUIRE(m.good());
    sum += std::hypot(m.cx - r.truth.centroid_x, m.cy - r.truth.centroid_y);
    ++n;
  }
  INFO("mean centroid error " << sum / n << " px");
  REQUIRE(sum / n < 0.15);
}

TEST_CASE("the radial shape follows the true edge") {
  SyntheticParams p;
  p.noise = 0;
  p.glint = false;
  Rendered r;
  render(r, p, 1.234);
  PupilParams pp;
  pp.angles = 64;
  const auto m = measure(r, pp);
  REQUIRE(m.angles == 64);
  double max_err = 0;
  for (int i = 0; i < m.angles; ++i) {
    REQUIRE_FALSE(std::isnan(m.radii[static_cast<std::size_t>(i)]));
    // The ray starts at the measured centroid, which equals the true center here.
    max_err = std::max(max_err, std::abs(m.radii[static_cast<std::size_t>(i)] - r.truth.radius_at(m.angle(i))));
  }
  INFO("max radius error " << max_err << " px");
  REQUIRE(max_err < 0.35);
  REQUIRE(m.quality == 1.0);
}

TEST_CASE("radii hidden by a glint are NaN, and quality drops") {
  SyntheticParams p;
  p.noise = 0;
  p.glint = true;
  p.pupil_radius = 28;
  Rendered r;
  // Put the glint right on the lower-right edge of the pupil.
  render(r, p, 0.0);
  SyntheticTruth t = r.truth;
  const double edge = t.radius_at(std::atan2(1.0, 1.0));
  t.glint_x = t.cx + edge * std::cos(std::numbers::pi / 4);
  t.glint_y = t.cy + edge * std::sin(std::numbers::pi / 4);
  render_synthetic_eye(*r.frame.writable(), t, 0, 1);
  PupilParams pp;
  pp.angles = 32;
  const auto m = measure(r, pp);
  REQUIRE(m.good());
  int nan = 0;
  for (int i = 0; i < m.angles; ++i) nan += std::isnan(m.radii[static_cast<std::size_t>(i)]) ? 1 : 0;
  REQUIRE(nan >= 1);
  REQUIRE(std::isnan(m.radii[4]));  // 45° = 4 of 32
  REQUIRE(m.quality < 1.0);
}

TEST_CASE("the first pass finds the pupil, not the eyelashes and other dark things around it") {
  // An eye drawn by hand: skin, an iris, a pupil with two reflections in it, and, as dark as the
  // pupil: a crease above the lid, lashes hanging over the iris, a shadow in the eye's corner.
  constexpr int kW = 320, kH = 240;
  constexpr double kPx = 170.3, kPy = 140.6, kPr = 26;
  FramePool pool(1, kW, kH);
  FrameRef ref = pool.acquire();
  Frame& f = *ref.writable();
  f.resize(kW, kH);
  f.mutable_info().roi = Rect{0, 0, kW, kH};
  auto lash = [&](double x, double y) {
    for (int k = 0; k < 60; ++k) {
      const double x0 = 95 + 2.5 * k, len = 30 + 10 * std::sin(k);
      const double dx = 0.25 * std::sin(1.7 * k), dy = 1.0;  // nearly straight down
      const double tt = std::clamp(((x - x0) * dx + (y - 70) * dy) / (dx * dx + dy * dy), 0.0, len);
      if (std::hypot(x - (x0 + tt * dx), y - (70 + tt * dy)) < 1.2) return true;
    }
    return false;
  };
  double sx = 0, sy = 0, n = 0;  // the pupil, reflections included
  for (int y = 0; y < kH; ++y) {
    for (int x = 0; x < kW; ++x) {
      double v = 170;                                                   // skin and sclera
      if (std::hypot(x - kPx, y - kPy) < 62) v = 110;                  // iris
      if (std::hypot(x - kPx, y - kPy) < kPr) v = 20, sx += x, sy += y, n += 1;  // pupil
      if (std::hypot(x - (kPx + 8), y - (kPy + 14)) < 4) v = 255;     // P1
      if (std::hypot(x - (kPx - 10), y - (kPy + 12)) < 5) v = 170;    // P4
      if (std::abs(y - (52 + 0.002 * (x - 170) * (x - 170))) < 4) v = 25;  // the lid's crease
      if (x > 40 && x < 52 && y > 100 && y < 190) v = 30;              // a shadow in the corner
      if (lash(x, y)) v = 15;
      f.mutable_row(y)[x] = static_cast<std::uint8_t>(v);
    }
  }
  const double cx = sx / n, cy = sy / n;
  const EyeImage img{&f, Eye::Left, {}, {}};
  PupilParams pp;
  pp.max_radius = 40;
  // The centroid of every dark pixel, the first pass before it looked for the widest dark region, is
  // pulled far up by the lashes and the crease.
  double ax = 0, ay = 0, an = 0;
  for (int y = 0; y < kH; y += 4)
    for (int x = 0; x < kW; x += 4)
      if (f.at(x, y) < pp.threshold) ax += x, ay += y, an += 1;
  REQUIRE(std::hypot(ax / an - cx, ay / an - cy) > 30);
  const PupilMeasure first = approximate_pupil(img, pp);
  REQUIRE(first.good());
  REQUIRE(std::hypot(first.cx - cx, first.cy - cy) < 1.5);
  REQUIRE(std::abs(first.area / n - 1) < 0.15);
  const PupilMeasure m = refine_pupil(img, first, pp);
  REQUIRE(m.good());
  REQUIRE(std::hypot(m.cx - cx, m.cy - cy) < 0.3);
}

TEST_CASE("the first pass takes the widest dark region: a pupil beside a thick dark line") {
  // A dark bar 12 px thick and 200 long has more dark pixels than the pupil, but a narrower disc fits it.
  FramePool pool(1, 320, 240);
  FrameRef ref = pool.acquire();
  Frame& f = *ref.writable();
  f.resize(320, 240);
  f.mutable_info().roi = Rect{0, 0, 320, 240};
  for (int y = 0; y < 240; ++y) {
    for (int x = 0; x < 320; ++x) {
      double v = 150;
      if (std::hypot(x - 230.0, y - 150.0) < 20) v = 20;
      if (y >= 40 && y < 52 && x >= 20 && x < 220) v = 20;
      f.mutable_row(y)[x] = static_cast<std::uint8_t>(v);
    }
  }
  const PupilMeasure m = approximate_pupil(EyeImage{&f, Eye::Left, {}, {}}, PupilParams{});
  REQUIRE(m.good());
  REQUIRE(std::abs(m.cx - 230) < 1.5);
  REQUIRE(std::abs(m.cy - 150) < 1.5);
}

TEST_CASE("no pupil is reported as no_pupil") {
  FramePool pool(1, 64, 64);
  FrameRef f = pool.acquire();
  f.writable()->resize(64, 64);
  f.writable()->mutable_info().roi = Rect{0, 0, 64, 64};
  for (int y = 0; y < 64; ++y)
    for (int x = 0; x < 64; ++x) f.writable()->mutable_row(y)[x] = 200;
  EyeImage img{f.get(), Eye::Left, {}, {}};
  PupilParams pp;
  const auto approx = approximate_pupil(img, pp);
  REQUIRE(approx.status == Status::NoPupil);
  REQUIRE(refine_pupil(img, approx, pp).status == Status::NoPupil);
}

TEST_CASE("an eye region restricts the search and uses full-sensor coordinates") {
  SyntheticParams p;
  p.noise = 0;
  p.glint = false;
  p.motion = 0;
  Rendered r;
  render(r, p, 0.0);
  // A region around the pupil: the result is still in full-sensor coordinates.
  EyeImage img{r.frame.get(), Eye::Left, Rect{100, 60, 120, 120}, {}};
  PupilParams pp;
  const auto m = refine_pupil(img, approximate_pupil(img, pp), pp);
  REQUIRE(m.good());
  REQUIRE(std::abs(m.cx - r.truth.centroid_x) < 0.05);
  REQUIRE(std::abs(m.cy - r.truth.centroid_y) < 0.05);
}

TEST_CASE("a ray stopped short by something else is marked unseen") {
  SyntheticParams p;
  p.noise = 0;
  p.glint = false;
  p.motion = 0;
  Rendered r;
  render(r, p, 0.0);
  // A bright speck inside the pupil, beside ray 8 (90°) but not on it: like a glint's halo.
  Frame& f = *r.frame.writable();
  const int sx = static_cast<int>(std::round(r.truth.cx)) + 2;
  const int sy = static_cast<int>(std::round(r.truth.cy + 0.5 * r.truth.radius));
  for (int y = sy - 1; y <= sy + 1; ++y)
    for (int x = sx - 1; x <= sx + 1; ++x) f.mutable_row(y)[x] = 150;
  PupilParams pp;
  pp.angles = 32;
  const auto m = measure(r, pp);
  REQUIRE(m.good());
  for (int i = 0; i < m.angles; ++i) {
    const float rad = m.radii[static_cast<std::size_t>(i)];
    if (!std::isnan(rad)) REQUIRE(rad > 0.75 * r.truth.radius);  // no short radius survives
  }
}

TEST_CASE("accuracy holds over a long sequence with glint, noise and saccades") {
  SyntheticParams p;  // defaults: glint on, noise 2, motion 1
  Rendered r;
  double worst = 0;
  double worst_t = 0;
  int bad = 0;
  int n = 0;
  for (double t = 0; t < 20.0; t += 0.0031) {
    render(r, p, t);
    const auto m = measure(r);
    REQUIRE(m.good());
    const double err = std::hypot(m.cx - r.truth.centroid_x, m.cy - r.truth.centroid_y);
    if (err > worst) {
      worst = err;
      worst_t = t;
    }
    bad += err > 0.5 ? 1 : 0;
    ++n;
  }
  INFO("worst error " << worst << " px at t = " << worst_t << " s; " << bad << " of " << n << " frames above 0.5 px");
  CHECK(bad == 0);
  CHECK(worst < 0.3);
}

TEST_CASE("a glint at the pupil's center doesn't hide the edge") {
  SyntheticParams p;
  p.noise = 1;
  p.motion = 0;
  Rendered r;
  render(r, p, 0.0);
  SyntheticTruth t = r.truth;
  t.glint = true;
  t.glint_x = t.centroid_x;  // right where the rays start
  t.glint_y = t.centroid_y;
  render_synthetic_eye(*r.frame.writable(), t, 1.0, 7);
  const auto m = measure(r);
  REQUIRE(m.good());
  REQUIRE(m.quality > 0.9);
  REQUIRE(std::hypot(m.cx - t.centroid_x, m.cy - t.centroid_y) < 0.2);
}

namespace {
GlintsMeasure measure_glints(const Rendered& r, int max_count = 2) {
  Settings s;
  auto stage = StageRegistry::instance().create("glints.blob");
  REQUIRE(stage);
  // The first pupil pass comes before it, as in a profile.
  Declarations first(s, "test.", "test.approx", 0);
  const auto center = first.provide<out::PupilApproxCenter>();
  const auto size = first.provide<out::PupilApproxSize>();
  Declarations glints(s, "pipeline.glints.", "glints.blob", 1);
  stage->declare(glints);
  const auto layout = SampleLayout::build({first.take(), glints.take()}, {Eye::Left});
  s.set("pipeline.glints.max_count", std::int64_t{max_count});
  const EyeImage img{r.frame.get(), Eye::Left, {}, {}};
  auto sample = SampleBlock::make(layout);
  const PupilMeasure approx = approximate_pupil(img, PupilParams{});
  sample->set(center, 0, {.center = {approx.cx, approx.cy}}, approx.status);
  sample->set(size, 0, {.area = approx.area, .diameter = approx.diameter}, approx.status);
  const auto snap = s.snapshot();
  ViewContext v{img, 0, *snap, *sample, sample->info.views[0]};
  stage->process(v);
  // As a GlintsMeasure, which the checks below read.
  const auto g = sample->read<out::GlintsPoints>(0);
  GlintsMeasure m;
  m.status = g.status();
  m.count = g->glints.count;
  for (int k = 0; k < m.count; ++k) {
    const auto& item = g->glints.items[static_cast<std::size_t>(k)];
    m.items[static_cast<std::size_t>(k)] = Glint{item.position.x, item.position.y, item.size};
  }
  return m;
}
}  // namespace

TEST_CASE("glints are found where the synthetic glint is, to a fraction of a pixel") {
  register_builtin_stages();
  SyntheticParams p;
  p.glint = true;
  Rendered r;
  for (double noise : {0.0, 2.0}) {
    p.noise = noise;
    double worst = 0;
    for (double t = 0; t < 5.0; t += 0.0731) {
      render(r, p, t);
      const auto g = measure_glints(r);
      REQUIRE(g.count == 1);
      worst = std::max(worst, std::hypot(g.items[0].x - r.truth.glint_x, g.items[0].y - r.truth.glint_y));
      REQUIRE(g.items[0].size > 1.0);
    }
    INFO("noise " << noise << ": worst glint error " << worst << " px");
    // A saturated glint is only a few pixels across and its edges depend on what's behind it
    // (pupil or iris), which limits any centroid to about 0.2 px.
    REQUIRE(worst < (noise == 0 ? 0.25 : 0.3));
  }
}

TEST_CASE("no glint, no glints; and max_count 0 keeps none") {
  register_builtin_stages();
  SyntheticParams p;
  p.glint = false;
  Rendered r;
  render(r, p, 1.0);
  REQUIRE(measure_glints(r).count == 0);
  p.glint = true;
  render(r, p, 1.0);
  REQUIRE(measure_glints(r, 0).count == 0);
}
