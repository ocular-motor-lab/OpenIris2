// The sam plugin's geometry, without the network: the edge of a mask from its logits, a robust
// circle, the iris from an iris mask cut by the lids and a sclera mask beside it, the first look
// for the iris, the head's movement taken out, and the skin around the eye found again.
#include <catch2/catch_approx.hpp>
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstdint>
#include <functional>
#include <vector>

#include "sam.hpp"

using Catch::Approx;
using oi::sam::Pt;

namespace {

/// Logits of a disc: positive inside, the signed distance to its edge (what SAM's look like
/// near an edge, up to scale).
std::vector<float> disc(int w, int h, double cx, double cy, double r) {
  std::vector<float> L(static_cast<std::size_t>(w) * static_cast<std::size_t>(h));
  for (int y = 0; y < h; ++y) {
    for (int x = 0; x < w; ++x)
      L[static_cast<std::size_t>(y * w + x)] = static_cast<float>(r - std::hypot(x - cx, y - cy));
  }
  return L;
}

}  // namespace

TEST_CASE("sam: a mask's edge is where its logits cross zero, to a fraction of a pixel", "[sam]") {
  const int w = 120, h = 100;
  const auto L = disc(w, h, 60.3, 47.8, 30.0);
  Pt c;
  int area = 0;
  const auto edge = oi::sam::mask_edge(L.data(), w, h, c, area);
  REQUIRE(edge.size() > 150);
  for (const Pt& p : edge) CHECK(std::hypot(p.x - 60.3, p.y - 47.8) == Approx(30.0).margin(0.05));
  CHECK(c.x == Approx(60.3).margin(0.1));
  CHECK(c.y == Approx(47.8).margin(0.1));
  CHECK(area == Approx(3.14159 * 900).epsilon(0.02));
}

TEST_CASE("sam: only the largest part of a mask counts", "[sam]") {
  const int w = 160, h = 80;
  auto L = disc(w, h, 40, 40, 25);
  const auto small = disc(w, h, 130, 40, 8);
  for (std::size_t i = 0; i < L.size(); ++i) L[i] = std::max(L[i], small[i]);
  Pt c;
  int area = 0;
  const auto edge = oi::sam::mask_edge(L.data(), w, h, c, area);
  for (const Pt& p : edge) CHECK(p.x < 70);
  CHECK(c.x == Approx(40).margin(0.1));
}

TEST_CASE("sam: a mask's outline leaves out the edges of holes in it", "[sam]") {
  // An iris with a reflection in it: a hole of radius 6 at (70, 40) in a disc of radius 30.
  const int w = 120, h = 100;
  auto L = disc(w, h, 60, 50, 30);
  const auto hole = disc(w, h, 70, 40, 6);
  for (std::size_t i = 0; i < L.size(); ++i) L[i] = std::min(L[i], -hole[i]);
  Pt c;
  int area = 0;
  const auto edge = oi::sam::mask_edge(L.data(), w, h, c, area);
  REQUIRE(!edge.empty());
  for (const Pt& p : edge) CHECK(std::hypot(p.x - 60, p.y - 50) == Approx(30.0).margin(0.05));
}

TEST_CASE("sam: a robust circle ignores the points that aren't on it", "[sam]") {
  std::vector<Pt> p;
  for (int i = 0; i < 120; ++i) {
    const double a = i * 3.0 * 3.14159265358979323846 / 180.0;
    p.push_back({100 + 40 * std::cos(a), 80 + 40 * std::sin(a)});
  }
  for (int i = 0; i < 30; ++i) p.push_back({80.0 + i, 60.0});  // a lid's straight edge, inside the circle
  oi::sam::Circle c;
  REQUIRE(oi::sam::robust_circle(p, c));
  CHECK(c.cx == Approx(100).margin(0.05));
  CHECK(c.cy == Approx(80).margin(0.05));
  CHECK(c.r == Approx(40).margin(0.05));
  CHECK(c.n == 120);
  CHECK(c.arc > 300);
}

TEST_CASE("sam: the iris is the circle through its edge next to the sclera, not the lids'", "[sam]") {
  // An iris of radius 40 at (150, 100), its top and bottom hidden by lids at y = 75 and y = 130; the
  // sclera on both sides, between the lids, up to 110 px from the center.
  const int w = 300, h = 200;
  const double cx = 150.4, cy = 100.6, r = 40.0, top = 75.0, bottom = 130.0;
  std::vector<float> iris(static_cast<std::size_t>(w * h)), sclera(static_cast<std::size_t>(w * h));
  for (int y = 0; y < h; ++y) {
    for (int x = 0; x < w; ++x) {
      const double d = r - std::hypot(x - cx, y - cy);
      const double lids = std::min(y - top, bottom - y);
      const auto i = static_cast<std::size_t>(y * w + x);
      iris[i] = static_cast<float>(std::min(d, lids));
      sclera[i] = static_cast<float>(std::min({-d, lids, 110.0 - std::abs(x - cx)}));
    }
  }
  const auto identity = [](Pt p) { return p; };
  const auto fit = oi::sam::iris_from_masks(iris.data(), sclera.data(), w, h, 0.0, identity, identity);
  REQUIRE(fit.ok);
  CHECK(fit.circle.cx == Approx(cx).margin(0.1));
  CHECK(fit.circle.cy == Approx(cy).margin(0.1));
  CHECK(fit.circle.r == Approx(r).margin(0.1));
  CHECK(fit.circle.rms < 0.1);
  // The centroid of what shows is pulled toward the bigger part (below the center here): the
  // circle, not the centroid, is the iris's center.
  CHECK(std::abs(fit.centroid.y - cy) > 0.5);
}

TEST_CASE("sam: maps between the network's image and the camera's carry the circle into the camera", "[sam]") {
  const int w = 256, h = 256;
  // In the network's image the iris is at (128, 128), radius 50; the camera sees it at half the size,
  // offset by (300, 200).
  const auto iris = disc(w, h, 128, 128, 50);
  std::vector<float> sclera(iris.size());
  for (std::size_t i = 0; i < iris.size(); ++i) sclera[i] = -iris[i];
  const auto to_camera = [](Pt p) { return Pt{300 + 0.5 * p.x, 200 + 0.5 * p.y}; };
  const auto to_image = [](Pt p) { return Pt{(p.x - 300) * 2, (p.y - 200) * 2}; };
  const auto fit = oi::sam::iris_from_masks(iris.data(), sclera.data(), w, h, 25.0, to_camera, to_image);
  REQUIRE(fit.ok);
  CHECK(fit.circle.cx == Approx(364).margin(0.05));
  CHECK(fit.circle.cy == Approx(264).margin(0.05));
  CHECK(fit.circle.r == Approx(25).margin(0.05));
}

TEST_CASE("sam: the first look finds a dark disc ringed by brighter pixels", "[sam]") {
  const int w = 512, h = 384;
  std::vector<std::uint8_t> g(static_cast<std::size_t>(w * h), 120);
  for (int y = 0; y < h; ++y) {
    for (int x = 0; x < w; ++x) {
      const double d = std::hypot(x - 300.0, y - 170.0);
      if (d < 90) g[static_cast<std::size_t>(y * w + x)] = 220;  // the white of the eye
      if (d < 45) g[static_cast<std::size_t>(y * w + x)] = 40;   // the iris
    }
  }
  Pt c;
  double r = 0;
  REQUIRE(oi::sam::find_dark_disc(g.data(), w, h, w, {20, 30, 45, 65, 90}, c, r));
  CHECK(c.x == Approx(300).margin(6));
  CHECK(c.y == Approx(170).margin(6));
  CHECK(r == 45);
}

TEST_CASE("sam: the head's movement comes out with the eye's corners", "[sam]") {
  // At the reference: corners 60 px apart, level, their midpoint at (300, 200); the iris 8 px to
  // the right of it and 3 px up. Then the head shifts, rolls 10° and comes closer (1.25 times
  // bigger) with the eye still: the iris moves with the corners, and comes back to the same place.
  const oi::sam::HeadPlace ref{300.0, 200.0, 0.0, 60.0};
  const double roll = 10.0 * 3.14159265358979323846 / 180.0, grow = 1.25;
  const oi::sam::HeadPlace now{340.0, 180.0, roll, 60.0 * grow};
  const double ix = 8.0, iy = -3.0;  // in the reference's frame
  double x = now.x + grow * (std::cos(roll) * ix - std::sin(roll) * iy);
  double y = now.y + grow * (std::sin(roll) * ix + std::cos(roll) * iy);
  oi::sam::to_reference(now, ref, x, y);
  CHECK(x == Approx(308.0).margin(1e-9));
  CHECK(y == Approx(197.0).margin(1e-9));
}

namespace {

/// Skin, made up: freckles and creases (Gaussian spots, light and dark, 2 to 10 px) on a slow
/// shading, as a function of the skin's own coordinates, so a moved image is drawn exactly rather
/// than resampled. The same every run (its own random numbers).
struct Skin {
  struct Spot {
    double x, y, s, a;
  };
  std::vector<Spot> spots;
  Skin(double w, double h) {
    std::uint64_t state = 12345;
    auto next = [&] {
      state = state * 6364136223846793005ULL + 1442695040888963407ULL;
      return static_cast<double>(state >> 11) / 9007199254740992.0;  // [0, 1)
    };
    for (int i = 0; i < 900; ++i) {
      spots.push_back({-100 + (w + 200) * next(), -100 + (h + 200) * next(), 2 + 8 * next(), (next() - 0.5) * 120});
    }
  }
  [[nodiscard]] double at(double x, double y) const {
    double v = 128 + 20 * std::sin(x / 37.0) * std::cos(y / 29.0);
    for (const auto& p : spots) {
      const double d2 = (x - p.x) * (x - p.x) + (y - p.y) * (y - p.y);
      if (d2 < 16 * p.s * p.s) v += p.a * std::exp(-d2 / (2 * p.s * p.s));
    }
    return v;
  }
};

/// A w x h gray image: the skin moved by the similarity s about c (each pixel shows the skin's
/// point that s carried there), with an eye drawn on top where `eye` says (its value, or < 0: skin).
std::vector<std::uint8_t> draw(const Skin& skin, int w, int h, Pt c, const oi::sam::Similarity& s,
                               const std::function<double(double, double)>& eye) {
  std::vector<std::uint8_t> g(static_cast<std::size_t>(w) * static_cast<std::size_t>(h));
  const double A = 1 + s.a, B = s.b, n = A * A + B * B;
  for (int y = 0; y < h; ++y) {
    for (int x = 0; x < w; ++x) {
      double v = eye(x, y);
      if (v < 0) {
        // s^-1: u = conj(A + iB) (q - c - t) / |A + iB|^2.
        const double qx = x - c.x - s.tx, qy = y - c.y - s.ty;
        v = skin.at(c.x + (A * qx + B * qy) / n, c.y + (-B * qx + A * qy) / n);
      }
      g[static_cast<std::size_t>(y * w + x)] = static_cast<std::uint8_t>(std::clamp(std::lround(v), 0L, 255L));
    }
  }
  return g;
}

/// An eye: the white of the eye (an ellipse 100 x 32 px across) and a dark iris (radius 28) at
/// `iris`, both around `at`.
std::function<double(double, double)> eye_at(Pt at, Pt iris) {
  return [=](double x, double y) {
    if (std::hypot(x - iris.x, y - iris.y) < 28) return 40.0;
    const double u = (x - at.x) / 100.0, v = (y - at.y) / 32.0;
    return u * u + v * v < 1 ? 215.0 : -1.0;
  };
}

}  // namespace

TEST_CASE("sam: the skin around the eye is found again shifted, turned and nearer, the eye left out", "[sam]") {
  const int w = 640, h = 420;
  const Skin skin(w, h);
  // The eye's region: 300 x 180 px around (320, 210); its middle (80% x 56%) is left out.
  const oi::sam::Box region{170, 120, 469, 299};
  const Pt c{(170 + 469) / 2.0, (120 + 299) / 2.0};
  // At the reference the eye looks to the right; then the head moves (23.4 px right, 17.8 px up,
  // 3° clockwise, 4% nearer) while the eye turns left in it, 40 px from where the head carried it.
  const auto ref = draw(skin, w, h, c, {}, eye_at(c, {c.x + 20, c.y}));
  const double roll = 3.0 * 3.14159265358979323846 / 180.0, grow = 1.04;
  const oi::sam::Similarity moved{grow * std::cos(roll) - 1, grow * std::sin(roll), 23.4, -17.8};
  const Pt eye_now{c.x + moved.tx, c.y + moved.ty};
  const auto now = draw(skin, w, h, c, moved, eye_at(eye_now, {eye_now.x - 20, eye_now.y}));

  oi::sam::SkinPatch patch;
  REQUIRE(patch.set(ref.data(), w, h, w, region, 0.8, 0.56));
  CHECK(patch.center().x == Approx(c.x));
  CHECK(patch.center().y == Approx(c.y));
  // Against itself: nothing moved.
  oi::sam::Similarity same;
  double match = 0;
  REQUIRE(patch.find(ref.data(), w, h, w, same, match));
  CHECK(same.tx == Approx(0).margin(0.01));
  CHECK(same.ty == Approx(0).margin(0.01));
  CHECK(match > 0.999);
  // Moved: from where it was (no movement), as on the next frame.
  oi::sam::Similarity s;
  REQUIRE(patch.find(now.data(), w, h, w, s, match));
  CHECK(s.tx == Approx(moved.tx).margin(0.05));
  CHECK(s.ty == Approx(moved.ty).margin(0.05));
  CHECK(s.roll() * 180 / 3.14159265358979323846 == Approx(3.0).margin(0.02));
  CHECK(s.scale() == Approx(grow).margin(0.0005));
  CHECK(match > 0.99);

  // The iris carried back by the skin's movement lands where the eye turned it in the head (20 px
  // left of the region's center), not where the head alone would have it.
  const oi::sam::HeadPlace at_ref{c.x, c.y, 0.0, 1.0};
  const oi::sam::HeadPlace at_now{c.x + s.tx, c.y + s.ty, s.roll(), s.scale()};
  double x = eye_now.x - 20, y = eye_now.y;
  oi::sam::to_reference(at_now, at_ref, x, y);
  CHECK(x == Approx(c.x - 20 / grow * std::cos(roll)).margin(0.1));
}

TEST_CASE("sam: the skin is found again after a jump, and not in an image with no texture", "[sam]") {
  const int w = 640, h = 420;
  const Skin skin(w, h);
  const oi::sam::Box region{170, 120, 469, 299};
  const Pt c{(170 + 469) / 2.0, (120 + 299) / 2.0};
  const auto no_eye = [](double, double) { return -1.0; };
  const auto ref = draw(skin, w, h, c, {}, no_eye);
  oi::sam::SkinPatch patch;
  REQUIRE(patch.set(ref.data(), w, h, w, region, 0.8, 0.56));
  // 55 px left and 30 px down since the last frame it was found in: past what the steps alone reach.
  const oi::sam::Similarity jump{0.0, 0.0, -55.0, 30.0};
  const auto now = draw(skin, w, h, c, jump, no_eye);
  oi::sam::Similarity s;
  double match = 0;
  REQUIRE(patch.find(now.data(), w, h, w, s, match));
  CHECK(s.tx == Approx(-55.0).margin(0.05));
  CHECK(s.ty == Approx(30.0).margin(0.05));
  CHECK(match > 0.99);

  // A flat gray frame (a letterbox, a lens cap) has nothing to follow.
  const std::vector<std::uint8_t> flat(static_cast<std::size_t>(w) * static_cast<std::size_t>(h), 90);
  oi::sam::SkinPatch none;
  CHECK_FALSE(none.set(flat.data(), w, h, w, region, 0.8, 0.56));
}
