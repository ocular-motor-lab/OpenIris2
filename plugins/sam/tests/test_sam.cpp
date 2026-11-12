// The sam plugin's geometry, without the network: the edge of a mask from its logits, a robust
// circle, the iris from an iris mask cut by the lids and a sclera mask beside it, and the first look
// for the iris.
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstdint>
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
  const oi::sam::EyeCorners ref{300.0, 200.0, 0.0, 60.0};
  const double roll = 10.0 * 3.14159265358979323846 / 180.0, grow = 1.25;
  const oi::sam::EyeCorners now{340.0, 180.0, roll, 60.0 * grow};
  const double ix = 8.0, iy = -3.0;  // in the reference's frame
  double x = now.x + grow * (std::cos(roll) * ix - std::sin(roll) * iy);
  double y = now.y + grow * (std::sin(roll) * ix + std::cos(roll) * iy);
  oi::sam::to_reference(now, ref, x, y);
  CHECK(x == Approx(308.0).margin(1e-9));
  CHECK(y == Approx(197.0).margin(1e-9));
}
