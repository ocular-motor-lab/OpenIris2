// Pupil accuracy against the synthetic ground truth (spec 20).
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <random>
#include <vector>

#include "openiris/eye_model.hpp"
#include "openiris/glint_find.hpp"
#include "openiris/glint_pattern.hpp"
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
    // The ray starts at the dark pixels' centroid (D596), which equals the true center here (no noise, no glint).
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
  t.glint_x = t.cx + edge * std::cos(kPi / 4);
  t.glint_y = t.cy + edge * std::sin(kPi / 4);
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
  // The centroid of every dark pixel, the first pass before it was a blob detector, is
  // pulled far up by the lashes and the crease.
  double ax = 0, ay = 0, an = 0;
  for (int y = 0; y < kH; y += 4)
    for (int x = 0; x < kW; x += 4)
      if (f.at(x, y) < pp.threshold) ax += x, ay += y, an += 1;
  REQUIRE(std::hypot(ax / an - cx, ay / an - cy) > 30);
  const PupilMeasure first = approximate_pupil(img, pp);
  REQUIRE(first.good());
  INFO("first pass at (" << first.cx << ", " << first.cy << "), diameter " << first.diameter << "; the pupil at (" << cx << ", " << cy << ")");
  REQUIRE(std::hypot(first.cx - cx, first.cy - cy) < 1.5);
  REQUIRE(std::abs(first.area / n - 1) < 0.15);
  const PupilMeasure m = refine_pupil(img, first, pp);
  REQUIRE(m.good());
  REQUIRE(std::hypot(m.cx - cx, m.cy - cy) < 0.3);
}

TEST_CASE("the first pass takes the pupil, not hair at the picture's side that holds a wider dark disc") {
  // A wide picture, as a camera that sees the brow and the cheek gives (the PI's recording of 2026-12-02): the pupil is 7 % of the width,
  // in its iris on the skin, and down the picture's side a mass of hair as dark as the pupil, wider, a few strands loose from it. The
  // widest dark disc is in the hair (the first pass before D594 took it); the pupil is the blob of a pupil's size and shape most darker
  // than what is around it.
  constexpr int kW = 640, kH = 400;
  constexpr double kPx = 230.4, kPy = 210.7, kPr = 22;
  FramePool pool(1, kW, kH);
  FrameRef ref = pool.acquire();
  Frame& f = *ref.writable();
  f.resize(kW, kH);
  f.mutable_info().roi = Rect{0, 0, kW, kH};
  double sx = 0, sy = 0, n = 0;
  for (int y = 0; y < kH; ++y) {
    for (int x = 0; x < kW; ++x) {
      double v = 170;                                                            // skin
      if (std::hypot(x - kPx, y - kPy) < 60) v = 100;                           // iris
      if (std::hypot(x - kPx, y - kPy) < kPr) v = 25, sx += x, sy += y, n += 1;  // pupil
      if (std::hypot(x - (kPx + 6), y - (kPy + 9)) < 3) v = 255;                // P1
      if (x >= 560 + 12 * std::sin(y / 23.0)) v = 20;                           // hair
      for (int k = 0; k < 4; ++k) {                                              // strands
        if (std::abs(x - (540 - 9 * k + 0.25 * y)) < 1.5 && y > 60 * k) v = 20;
      }
      f.mutable_row(y)[x] = static_cast<std::uint8_t>(v);
    }
  }
  const PupilMeasure m = approximate_pupil(EyeImage{&f, Eye::Left, {}, {}}, PupilParams{});
  REQUIRE(m.good());
  REQUIRE(std::hypot(m.cx - sx / n, m.cy - sy / n) < 1.5);
  REQUIRE(std::abs(m.area / n - 1) < 0.2);
}

TEST_CASE("the first pass takes the pupil, not a longer, thicker dark bar beside it") {
  // A dark bar 12 px thick and 200 long has more dark pixels than the pupil, but it's narrower and long.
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

namespace {

/// A picture drawn by hand: `level(x, y)` is the gray level of each pixel; the region is all of it.
struct Drawn {
  FramePool pool;
  FrameRef ref;
  template <class Level>
  Drawn(int w, int h, Level level) : pool(1, w, h), ref(pool.acquire()) {
    Frame& f = *ref.writable();
    f.resize(w, h);
    f.mutable_info().roi = Rect{0, 0, w, h};
    for (int y = 0; y < h; ++y) {
      for (int x = 0; x < w; ++x) f.mutable_row(y)[x] = static_cast<std::uint8_t>(level(x, y));
    }
  }
  [[nodiscard]] EyeImage image() const { return EyeImage{ref.get(), Eye::Left, {}, {}}; }
};

}  // namespace

TEST_CASE("the first pass finds no pupil in a patch of shade that is not 1.3 times darker than what is around it (D605)") {
  // A round dark patch of a pupil's size, below the threshold (60), in a surround just above it. Its ring is 1.28 times as bright as the
  // patch: shade, a lash's shadow, the lid's crease; a pupil is darker than its iris by more than that. The same patch at 40 is 1.6 times
  // darker, and is taken.
  auto picture = [](double patch) {
    return Drawn(320, 240, [=](int x, int y) {
      if (std::hypot(x - 170.0, y - 120.0) < 20) return patch;
      return std::hypot(x - 170.0, y - 120.0) < 70 ? 64.0 : 150.0;  // the surround, then skin
    });
  };
  const Drawn shade = picture(50);
  const PupilMeasure none = approximate_pupil(shade.image(), PupilParams{});
  REQUIRE(none.status == Status::NoPupil);
  const Drawn dark = picture(40);
  const PupilMeasure m = approximate_pupil(dark.image(), PupilParams{});
  REQUIRE(m.good());
  REQUIRE(std::hypot(m.cx - 170, m.cy - 120) < 1.5);
  REQUIRE(std::abs(m.area / (kPi * 20 * 20) - 1) < 0.15);
}

TEST_CASE("the first pass does not take a dark blob the picture's edge cuts off, however dark: a headset's rim, a lid's shadow at the side (D605)") {
  // A pupil (25 in an iris of 100, on skin of 150), and a black rim at the picture's left edge, a half disc of 40 px radius at 5: darker
  // against the skin than the pupil is against its iris, so the pupil it is not. Where the rim is the only dark thing, there is no pupil
  // (the first pass before D605 took the widest dark disc, the rim); where the pupil itself goes out of the picture, the first pass does
  // not claim it either (find_pupil says so with `at_edge`: the pupil may go on outside).
  auto picture = [](bool rim, double pupil_x) {
    return Drawn(320, 240, [=](int x, int y) {
      if (rim && std::hypot(x - 0.0, y - 120.0) < 40) return 5.0;
      if (std::hypot(x - pupil_x, y - 150.0) < 20) return 25.0;
      if (std::hypot(x - pupil_x, y - 150.0) < 50) return 100.0;
      return 150.0;
    });
  };
  const Drawn both = picture(true, 230);
  const PupilMeasure m = approximate_pupil(both.image(), PupilParams{});
  REQUIRE(m.good());
  REQUIRE(std::hypot(m.cx - 230, m.cy - 150) < 1.5);
  const Drawn rim_only = picture(true, -400);
  REQUIRE(approximate_pupil(rim_only.image(), PupilParams{}).status == Status::NoPupil);
  const Drawn cut = picture(false, 3);  // the pupil's middle 3 px from the edge
  REQUIRE(approximate_pupil(cut.image(), PupilParams{}).status == Status::NoPupil);
  const Drawn whole = picture(false, 60);
  REQUIRE(approximate_pupil(whole.image(), PupilParams{}).good());
}

TEST_CASE("the first pass takes no pupil wider than a known scale says, and none beyond where a known globe lets it be (D606)") {
  // Two pupils on a bright face, each in its own iris: a big one (30 px radius) at (100, 120), the darker, so it wins by contrast; a small one
  // (15 px) at (240, 120). Without a scale or a globe the big one is taken (the picture's shares: 3 % to half its width, 10 to 160 px across).
  auto picture = []() {
    return Drawn(320, 240, [](int x, int y) {
      if (std::hypot(x - 100.0, y - 120.0) < 30) return 10.0;
      if (std::hypot(x - 100.0, y - 120.0) < 65) return 100.0;
      if (std::hypot(x - 240.0, y - 120.0) < 15) return 30.0;
      if (std::hypot(x - 240.0, y - 120.0) < 40) return 100.0;
      return 150.0;
    });
  };
  const Drawn both = picture();
  PupilParams plain;
  const PupilMeasure none = approximate_pupil(both.image(), plain);
  REQUIRE(none.good());
  REQUIRE(std::hypot(none.cx - 100, none.cy - 120) < 1.5);

  // A scale that puts the widest pupil at 50 px across: the big one (60 across) is not a pupil, the small one (30) is.
  PupilParams narrow = plain;
  narrow.widest = 50;
  const PupilMeasure small = approximate_pupil(both.image(), narrow);
  REQUIRE(small.good());
  REQUIRE(std::hypot(small.cx - 240, small.cy - 120) < 1.5);
  // The widest does not widen what the picture's width allows: 50 % of 320 is 160 px across.
  PupilParams wide = plain;
  wide.widest = 500;
  REQUIRE(std::hypot(approximate_pupil(both.image(), wide).cx - 100, approximate_pupil(both.image(), wide).cy - 120) < 1.5);

  // A globe at (240, 120) with a reach of 60 px: the pupil at (100, 120) is 140 px from it, beyond where a pupil can be.
  PupilParams placed = plain;
  placed.globe = {240, 120};
  placed.reach = 60;
  const PupilMeasure near = approximate_pupil(both.image(), placed);
  REQUIRE(near.good());
  REQUIRE(std::hypot(near.cx - 240, near.cy - 120) < 1.5);
  // Where nothing is within the reach, there is no pupil: not the nearest one, not the best of what is there.
  placed.globe = {240, 20};
  placed.reach = 60;
  REQUIRE(approximate_pupil(both.image(), placed).status == Status::NoPupil);
  // A globe without a reach, or a reach without a globe, narrows nothing.
  PupilParams half = plain;
  half.globe = {240, 20};
  REQUIRE(approximate_pupil(both.image(), half).good());
  half = plain;
  half.reach = 10;
  REQUIRE(std::hypot(approximate_pupil(both.image(), half).cx - 100, approximate_pupil(both.image(), half).cy - 120) < 1.5);
}

TEST_CASE("the first pass takes a round blob smaller than the smallest pupil, not an elongated one of the same area (D618)") {
  // A dark ellipse on a lighter iris on skin, `a` px of semi-axis across and `b` up. The smallest pupil is 16 px in radius; a perfect disc may
  // be half of that (8), a blob 1.4 times as long as wide or more needs it whole, in between linearly.
  auto picture = [](double a, double b) {
    return Drawn(320, 240, [=](int x, int y) {
      const double dx = x - 160.0, dy = y - 120.0;
      if (dx * dx / (a * a) + dy * dy / (b * b) < 1.0) return 30.0;
      return std::hypot(dx, dy) < 60 ? 100.0 : 150.0;
    });
  };
  PupilParams p;
  p.min_radius = 16;
  p.coarse_step = 2;
  // A disc of radius 12 (area of 452 px², under the smallest pupil's 804): taken, for it is round.
  const Drawn disc = picture(12, 12);
  const PupilMeasure round = approximate_pupil(disc.image(), p);
  REQUIRE(round.good());
  REQUIRE(std::hypot(round.cx - 160, round.cy - 120) < 1.5);
  // The same area, 1.6 times as long as wide (a = 15.2, b = 9.5): not taken, it is no disc.
  const Drawn bar = picture(12 * std::sqrt(1.6), 12 / std::sqrt(1.6));
  REQUIRE(approximate_pupil(bar.image(), p).status == Status::NoPupil);
  // The same shape taller than the smallest pupil: taken. Shape alone turns away no pupil of a pupil's size (its limit is 3 to 1, D594).
  const Drawn big_bar = picture(18 * std::sqrt(1.6), 18 / std::sqrt(1.6));
  REQUIRE(approximate_pupil(big_bar.image(), p).good());
  // A disc under half of the smallest pupil (radius 6): not taken, round or not.
  const Drawn speck = picture(6, 6);
  REQUIRE(approximate_pupil(speck.image(), p).status == Status::NoPupil);
  // Between (elongation 1.2: the blob needs 12 of the 16): of an area of radius 13.5 taken, of 10.5 not.
  const Drawn near = picture(13.5 * std::sqrt(1.2), 13.5 / std::sqrt(1.2));
  REQUIRE(approximate_pupil(near.image(), p).good());
  const Drawn below = picture(10.5 * std::sqrt(1.2), 10.5 / std::sqrt(1.2));
  REQUIRE(approximate_pupil(below.image(), p).status == Status::NoPupil);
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

TEST_CASE("accuracy holds over a long sequence with glint, noise and saccades", "[slow]") {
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
  auto stage = StageRegistry::instance().create("oi.glints.blob");
  REQUIRE(stage);
  // The first pupil pass comes before it, as in a profile.
  Declarations first(s, "test.", "oi.test.approx", 0);
  const auto center = first.provide<out::PupilApproxCenter>();
  const auto size = first.provide<out::PupilApproxSize>();
  (void)first.provide<out::ImageEye>();  // and the eye's image, as the source gives it
  Declarations glints(s, "pipeline.glints.blob.", "oi.glints.blob", 1);
  stage->declare(glints);
  const auto layout = SampleLayout::build({first.take(), glints.take()}, {Eye::Left});
  s.set("pipeline.glints.blob.max_count", std::int64_t{max_count});
  // The glint's sizes are in mm at the eye (D523), and the drawn eye has no scale of its own: the sizes the pixels were (1.5 and 40 px), at the rig's.
  const double mm_per_px = eye_view(s.snapshot()->rig_ptr()->camera(0), 0).mm_per_px;
  REQUIRE(s.set("pipeline.glints.blob.min_diameter", 1.5 * mm_per_px).empty());
  REQUIRE(s.set("pipeline.glints.blob.max_diameter", 40.0 * mm_per_px).empty());
  const EyeImage img{r.frame.get(), Eye::Left, {}, {}};
  auto sample = SampleBlock::make(layout);
  const PupilMeasure approx = approximate_pupil(img, PupilParams{});
  sample->set(center, 0, {.center = {approx.cx, approx.cy}}, approx.status);
  sample->set(size, 0, {.area = approx.area, .diameter = approx.diameter}, approx.status);
  const auto snap = s.snapshot();
  ViewContext v{img, 0, *snap, *sample, sample->info.views[0]};
  stage->process(v);
  // As a GlintsMeasure, which the checks below read.
  const auto g = sample->read<out::Glints>(0);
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
      INFO("noise " << noise << ", t " << t << ": glint at " << r.truth.glint_x << ", " << r.truth.glint_y << ", pupil at " << r.truth.centroid_x << ", " << r.truth.centroid_y);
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

TEST_CASE("a glint's size is its area in px²: a disk of radius r is π r², measured on the pixels or on a finer sampling of them") {
  // The area is in the sensor's own pixels whatever the sampling the spot is measured at (`up` sub-samples each pixel; the stage reads the frame itself, so it has no other
  // factor): a bright disk on a dark frame, as big as a few glints are.
  FramePool pool{1, 128, 128};
  FrameRef frame = pool.acquire();
  frame.writable()->resize(128, 128);
  frame.writable()->mutable_info().roi = Rect{0, 0, 128, 128};
  const EyeImage img{frame.get(), Eye::Left, {}, {}};
  for (const double radius : {4.0, 6.5, 10.0}) {
    const double cx = 64.3, cy = 63.8;
    for (int y = 0; y < 128; ++y) {
      std::uint8_t* row = frame.writable()->mutable_row(y);
      for (int x = 0; x < 128; ++x) row[x] = std::hypot(x - cx, y - cy) <= radius ? 255 : 10;
    }
    Smoothed smoothed;
    smoothed.compute(img, Rect{0, 0, 128, 128}, 0);
    const double truth = std::numbers::pi * radius * radius;
    double last = 0;
    for (const int up : {1, 3}) {
      const GlintSpot spot = measure_spot(smoothed, smoothed.area(), 230.0, 1.0, [](int, int) { return true; }, up);
      INFO("radius " << radius << ", sampled " << up << " times finer: area " << spot.area << " against " << truth);
      REQUIRE(spot.good());
      CHECK(std::abs(spot.area - truth) / truth < 0.1);
      CHECK(std::abs(spot.area - std::numbers::pi / 4 * spot.size * spot.size) < 1e-9 * spot.area);  // a uniform disk's, π/4 of the equivalent diameter's square
      CHECK(std::hypot(spot.x - cx, spot.y - cy) < 0.2);
      CHECK(std::abs(glint_radius(spot.area) - radius) < 0.1 * radius);  // what the masks of the torsion and the lids take of it
      if (up > 1) CHECK(std::abs(spot.area - last) / last < 0.12);  // the same number in original pixels, not in the finer ones'
      last = spot.area;
    }
  }
  CHECK(glint_radius(kNaN) == 0.0);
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

namespace {

// A grainy eye of few gray levels, like a headset's eye camera (6-bit, shot noise): a pupil of
// radius 30 at a sub-pixel position, 3–4 steps darker than the iris around it, its edge pixels
// partly pupil; noise of about 0.42 √level gray levels; every level a multiple of 4, plus 2.
// Returns the pupil's true center.
Point grainy_eye(Frame& f, unsigned seed) {
  constexpr int kW = 320, kH = 240;
  constexpr double kCx = 160.37, kCy = 118.71, kR = 30.0, kPupil = 22.0, kIris = 36.0;
  f.resize(kW, kH);
  f.mutable_info().roi = Rect{0, 0, kW, kH};
  std::mt19937 rng(seed);
  std::normal_distribution<double> unit(0.0, 1.0);
  for (int y = 0; y < kH; ++y) {
    for (int x = 0; x < kW; ++x) {
      int in = 0;  // of 4 × 4 subpixels
      for (int sy = 0; sy < 4; ++sy) {
        for (int sx = 0; sx < 4; ++sx) {
          in += std::hypot(x + (sx + 0.5) / 4 - 0.5 - kCx, y + (sy + 0.5) / 4 - 0.5 - kCy) < kR;
        }
      }
      const double level = kIris + (kPupil - kIris) * in / 16.0;
      const double v = level + 0.42 * std::sqrt(level) * unit(rng);
      f.mutable_row(y)[x] = static_cast<std::uint8_t>(std::clamp(4 * static_cast<int>(std::floor(v / 4)) + 2, 2, 254));
    }
  }
  return {kCx, kCy};
}

struct Spread {
  double jitter = 0;   // rms distance of the centers from their mean, px
  double error = 0;    // distance of their mean from the truth, px
  double quality = 0;  // mean
};

Spread grainy_spread(int blur, double threshold) {
  FramePool pool(1, 320, 240);
  PupilParams pp;
  pp.threshold = threshold;
  pp.max_radius = 45;
  pp.blur = blur;
  constexpr int kFrames = 40;
  std::vector<Point> c;
  Point truth;
  Spread s;
  for (int i = 0; i < kFrames; ++i) {
    FrameRef ref = pool.acquire();
    truth = grainy_eye(*ref.writable(), 100 + static_cast<unsigned>(i));
    const EyeImage img{ref.get(), Eye::Left, {}, {}};
    const PupilMeasure m = refine_pupil(img, approximate_pupil(img, pp), pp);
    REQUIRE(m.good());
    c.push_back({m.cx, m.cy});
    s.quality += m.quality / kFrames;
  }
  Point mean{0, 0};
  for (const Point& p : c) mean.x += p.x / kFrames, mean.y += p.y / kFrames;
  for (const Point& p : c) s.jitter += (std::pow(p.x - mean.x, 2) + std::pow(p.y - mean.y, 2)) / kFrames;
  s.jitter = std::sqrt(s.jitter);
  s.error = std::hypot(mean.x - truth.x, mean.y - truth.y);
  return s;
}

}  // namespace

TEST_CASE("a threshold near a grainy pupil's level: the rays reach the edge, and smoothing makes the center steadier") {
  // The pupil is at 22, the iris at 36. Just above the pupil's level, noise lifts pupil pixels over the threshold: a ray stopped on the first of them
  // stopped inside the pupil (quality under 0.6, #119); a crossing is the edge only where the levels stay across it, so the rays reach it. Smoothed, the
  // center is still much steadier.
  const Spread raw = grainy_spread(0, 24);
  const Spread smooth = grainy_spread(4, 24);
  INFO("raw: jitter " << raw.jitter << " px, error " << raw.error << " px, quality " << raw.quality);
  INFO("blur 4: jitter " << smooth.jitter << " px, error " << smooth.error << " px, quality " << smooth.quality);
  CHECK(raw.quality > 0.9);
  CHECK(smooth.quality > 0.95);
  CHECK(smooth.jitter < 0.4 * raw.jitter);
  CHECK(smooth.error < 0.05);
}

TEST_CASE("smoothing costs nothing with the threshold midway between a grainy pupil and its iris") {
  // Midway, the plain threshold already works: the centroid averages the noise away. Smoothed, it
  // stays as steady and as accurate, because the second pass reads the image as it is.
  const Spread raw = grainy_spread(0, 29);
  const Spread smooth = grainy_spread(4, 29);
  INFO("raw: jitter " << raw.jitter << " px, error " << raw.error << " px, quality " << raw.quality);
  INFO("blur 4: jitter " << smooth.jitter << " px, error " << smooth.error << " px, quality " << smooth.quality);
  CHECK(smooth.jitter < 1.2 * raw.jitter);
  CHECK(smooth.error < 0.05);
  CHECK(smooth.quality >= raw.quality);
}

TEST_CASE("smoothing leaves glints to the image as it is") {
  // As "radii hidden by a glint are NaN": smoothing dims the glint below the glint level, yet the
  // edge it covers stays unseen; and a glint at the pupil's center still doesn't stop the rays.
  SyntheticParams p;
  p.noise = 0;
  p.glint = true;
  p.pupil_radius = 28;
  Rendered r;
  render(r, p, 0.0);
  SyntheticTruth t = r.truth;
  const double edge = t.radius_at(std::atan2(1.0, 1.0));
  t.glint_x = t.cx + edge * std::cos(kPi / 4);
  t.glint_y = t.cy + edge * std::sin(kPi / 4);
  render_synthetic_eye(*r.frame.writable(), t, 0, 1);
  PupilParams pp;
  pp.angles = 32;
  pp.blur = 4;
  const auto m = measure(r, pp);
  REQUIRE(m.good());
  REQUIRE(std::isnan(m.radii[4]));  // 45° = 4 of 32
  REQUIRE(m.quality < 1.0);

  t.glint_x = t.centroid_x;
  t.glint_y = t.centroid_y;
  render_synthetic_eye(*r.frame.writable(), t, 0, 1);
  const auto c = measure(r, pp);
  REQUIRE(c.good());
  REQUIRE(c.quality == 1.0);
  REQUIRE(std::hypot(c.cx - t.centroid_x, c.cy - t.centroid_y) < 0.1);
}

// ---- find_pupil: the first pass with its level taken from the picture ----

namespace {

/// A hand-painted eye picture: skin, an iris, a dark pupil, with sensor noise, every level times `scale` (the gain), clipped at 255.
struct Painted {
  FramePool pool{1, 640, 480};
  FrameRef frame;
  int w = 640, h = 480;
  std::vector<float> level;  // before the gain and the noise

  explicit Painted(double skin = 150) : level(static_cast<std::size_t>(w) * h, static_cast<float>(skin)) {}
  float& at(int x, int y) { return level[static_cast<std::size_t>(y) * w + x]; }
  void disc(double cx, double cy, double r, float v) {
    for (int y = std::max(0, static_cast<int>(cy - r) - 1); y < std::min(h, static_cast<int>(cy + r) + 2); ++y) {
      for (int x = std::max(0, static_cast<int>(cx - r) - 1); x < std::min(w, static_cast<int>(cx + r) + 2); ++x) {
        const double d = std::hypot(x - cx, y - cy);
        if (d < r + 1) at(x, y) += (v - at(x, y)) * static_cast<float>(std::clamp(r + 0.5 - d, 0.0, 1.0));  // an antialiased edge
      }
    }
  }
  /// The picture at a gain: `scale` times the levels, noise of `noise` gray levels (times the scale: the gain amplifies it), clipped.
  const Frame& render(double scale, double noise = 2.0, unsigned seed = 7) {
    frame.reset();
    frame = pool.acquire();
    Frame& f = *frame.writable();
    f.resize(w, h);
    f.mutable_info().roi = Rect{0, 0, w, h};
    std::mt19937 rng(seed);
    std::normal_distribution<float> n(0.0f, static_cast<float>(noise * scale));
    for (int y = 0; y < h; ++y) {
      for (int x = 0; x < w; ++x) {
        f.mutable_row(y)[x] = static_cast<std::uint8_t>(std::clamp(at(x, y) * scale + n(rng) + 0.5, 0.0, 255.0));
      }
    }
    return f;
  }
};

/// An eye: the iris (radius 110, level 90) in skin, the pupil (radius `r`, level 20) in it, a reflection inside the pupil.
void eye(Painted& p, double cx, double cy, double r = 45) {
  p.disc(cx, cy, 110, 90);
  p.disc(cx, cy, r, 20);
  p.disc(cx - 12, cy - 10, 4, 250);
}

}  // namespace

TEST_CASE("find_pupil finds the pupil whatever the gain, and never reads the threshold") {
  for (const double scale : {0.2, 0.5, 1.0, 1.6, 2.2}) {
    Painted p;
    eye(p, 300, 220);
    const Frame& f = p.render(scale);
    // The threshold is far too low and far too high for this picture, and makes no difference.
    PupilFound first;
    for (const double threshold : {1.0, 60.0, 254.0}) {
      PupilParams pp;
      pp.threshold = threshold;
      const PupilFound found = find_pupil(EyeImage{&f, Eye::Left, {}, {}}, pp);
      INFO("gain " << scale << ", threshold " << threshold << ": " << found.why);
      REQUIRE(found.measure.good());
      if (threshold == 1.0) first = found;
      CHECK(found.level == first.level);
      CHECK(found.measure.cx == first.measure.cx);
    }
    CHECK(std::hypot(first.measure.cx - 300, first.measure.cy - 220) < 1.5);
    CHECK(first.measure.area == Catch::Approx(kPi * 45 * 45).epsilon(0.06));
    // The level is one the pupil step could use as its threshold: between the pupil's gray and the iris's, in the range it was stable over.
    CHECK(first.level > scale * 20);
    CHECK(first.level < std::min(255.0, scale * 90));
    CHECK(first.level_low <= first.level);
    CHECK(first.level <= first.level_high);
    CHECK_FALSE(first.at_edge);
  }
}

TEST_CASE("find_pupil: the pupil is not the shaded corner that is darker than it, a clump of lashes, or a bar") {
  Painted p;
  // A vignette: the picture's corner far darker than the pupil, a smooth gradient into the skin.
  for (int y = 0; y < p.h; ++y) {
    for (int x = 0; x < p.w; ++x) p.at(x, y) *= static_cast<float>(std::clamp(std::hypot(x, y) / 260.0, 0.05, 1.0));
  }
  eye(p, 380, 250, 40);
  p.disc(500, 120, 12, 8);  // a clump of mascara, darker than the pupil, round, but small
  for (int y = 400; y < 412; ++y) {
    for (int x = 60; x < 330; ++x) p.at(x, y) = 10;  // a lid's crease: dark, thick, and long
  }
  for (const double scale : {0.5, 1.0, 1.8}) {
    const Frame& f = p.render(scale);
    const PupilFound found = find_pupil(EyeImage{&f, Eye::Left, {}, {}}, PupilParams{});
    INFO("gain " << scale << ": " << found.why);
    REQUIRE(found.measure.good());
    CHECK(std::hypot(found.measure.cx - 380, found.measure.cy - 250) < 2.0);
  }
}

TEST_CASE("find_pupil: a pupil under the lid is the part that shows; one cut by the picture's edge says so") {
  Painted p;
  eye(p, 300, 220, 45);
  for (int y = 0; y < 210; ++y) {  // the lid: skin over the top of the eye
    for (int x = 0; x < p.w; ++x) p.at(x, y) = 150;
  }
  const Frame& f = p.render(1.0);
  const PupilFound covered = find_pupil(EyeImage{&f, Eye::Left, {}, {}}, PupilParams{});
  REQUIRE(covered.measure.good());
  CHECK(covered.measure.cy > 220);  // the visible part's center is below the pupil's
  CHECK(covered.measure.cy < 245);
  CHECK(std::abs(covered.measure.cx - 300) < 2.0);

  Painted q;
  eye(q, 20, 220, 45);  // the picture ends 20 px from its center
  const Frame& g = q.render(1.0);
  const PupilFound cut = find_pupil(EyeImage{&g, Eye::Left, {}, {}}, PupilParams{});
  REQUIRE(cut.measure.good());
  CHECK(cut.at_edge);
}

TEST_CASE("find_pupil says why it found nothing, and finds nothing") {
  Painted flat;
  PupilFound found = find_pupil(EyeImage{&flat.render(1.0, 0.0), Eye::Left, {}, {}}, PupilParams{});
  CHECK_FALSE(found.measure.good());
  CHECK(found.why.find("contrast") != std::string::npos);
  CHECK(std::isnan(found.level));

  // Lashes and creases, no pupil: dark, thin.
  Painted lashes;
  for (int k = 0; k < 40; ++k) {
    for (int y = 100; y < 300; ++y) lashes.at(100 + 9 * k + (y - 100) / 10, y) = 15;
  }
  found = find_pupil(EyeImage{&lashes.render(1.0), Eye::Left, {}, {}}, PupilParams{});
  CHECK_FALSE(found.measure.good());
  CHECK_FALSE(found.why.empty());

  // A bright pupil on a darker iris (coaxial light) is not what this looks for.
  Painted bright;
  bright.disc(300, 220, 110, 60);
  bright.disc(300, 220, 45, 230);
  found = find_pupil(EyeImage{&bright.render(1.0), Eye::Left, {}, {}}, PupilParams{});
  CHECK_FALSE(found.measure.good());

  // A speck, far under a tenth of the picture's width, is not a pupil: the finder's own floor, whatever the pupil step's smallest radius.
  Painted speck;
  eye(speck, 300, 220, 45);
  speck.disc(300, 220, 100, 150);  // the iris and the pupil gone
  speck.disc(500, 400, 8, 15);
  PupilParams small;
  small.min_radius = 2;
  found = find_pupil(EyeImage{&speck.render(1.0), Eye::Left, {}, {}}, small);
  CHECK_FALSE(found.measure.good());
}
