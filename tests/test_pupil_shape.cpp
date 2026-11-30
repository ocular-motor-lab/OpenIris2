// The pupil's shape as harmonics of the radius (D534, #99), on ellipses and an egg with known numbers.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cmath>
#include <numbers>
#include <random>
#include <vector>

#include "openiris/glint_search.hpp"
#include "openiris/pupil_shape.hpp"

using namespace oi;
using Catch::Matchers::WithinAbs;

namespace {

constexpr int kRays = 32;

/// The radii at kRays angles, seen from (ox, oy), of an ellipse centered (0, 0) with semi-axes a, b, its long axis `angle` rad from +x.
std::vector<float> ellipse_radii(double a, double b, double angle, double ox, double oy, double noise = 0.0, unsigned seed = 1) {
  std::mt19937 gen(seed);
  std::normal_distribution<double> n(0.0, 1.0);
  const double ca = std::cos(angle), sa = std::sin(angle);
  std::vector<float> radii(kRays);
  for (int i = 0; i < kRays; ++i) {
    const double t = kTwoPi * i / kRays;
    const double dx = std::cos(t), dy = std::sin(t);
    // The ray from (ox, oy) in the ellipse's own axes.
    const double px = ca * ox + sa * oy, py = -sa * ox + ca * oy, ux = ca * dx + sa * dy, uy = -sa * dx + ca * dy;
    const double A = ux * ux / (a * a) + uy * uy / (b * b), B = 2 * (px * ux / (a * a) + py * uy / (b * b)),
                 C = px * px / (a * a) + py * py / (b * b) - 1;
    radii[static_cast<std::size_t>(i)] = static_cast<float>((-B + std::sqrt(B * B - 4 * A * C)) / (2 * A) + noise * n(gen));
  }
  return radii;
}

}  // namespace

TEST_CASE("a whole ellipse seen from off its center: the center, the size and the ellipse come back", "[pupil][shape]") {
  const double a = 36, b = 31, angle = 0.4;
  auto radii = ellipse_radii(a, b, angle, 3.0, -2.0);
  const PupilShapeFit fit = fit_pupil_shape(3.0, -2.0, radii.data(), kRays, 3);
  REQUIRE(fit.fitted);
  CHECK_THAT(fit.center.x, WithinAbs(0.0, 0.05));
  CHECK_THAT(fit.center.y, WithinAbs(0.0, 0.05));
  CHECK_THAT(fit.radius, WithinAbs(33.4, 0.1));  // an ellipse's r0 is a little under (a + b) / 2
  // Order 2: amplitude about (a − b) / 2, the long axis at atan2(b, a) / 2.
  const double amp = std::hypot(fit.a[0], fit.b[0]);
  CHECK_THAT(amp, WithinAbs(2.5, 0.15));
  CHECK_THAT(0.5 * std::atan2(fit.b[0], fit.a[0]), WithinAbs(angle, 0.03));
  CHECK_THAT(fit.gap, WithinAbs(0.0, 1e-9));
  CHECK(fit.rejected == 0);
  CHECK(fit.positive);
  CHECK(fit.convex);
}

TEST_CASE("the fitted curve follows the edge within noise", "[pupil][shape]") {
  auto radii = ellipse_radii(36, 31, 1.1, 0.0, 0.0, 0.4, 7);
  const PupilShapeFit fit = fit_pupil_shape(0.0, 0.0, radii.data(), kRays, 4);
  REQUIRE(fit.fitted);
  double worst = 0;
  for (int i = 0; i < kRays; ++i) {
    const double t = kTwoPi * i / kRays;
    // The curve is about the fitted center, a hair from (0, 0): compare by the radius at the same direction.
    worst = std::max(worst, std::abs(fit.radius_at(t) - radii[static_cast<std::size_t>(i)]));
  }
  CHECK(worst < 1.5);
}

TEST_CASE("a hidden stretch is filled, and said", "[pupil][shape]") {
  // A third of the edge unseen, as under a lid: the center is found from the rest, the gap is its length.
  auto radii = ellipse_radii(34, 34, 0.0, 2.0, 1.0);
  for (int i = 20; i < 31; ++i) radii[static_cast<std::size_t>(i)] = std::numeric_limits<float>::quiet_NaN();  // 11 rays: 123.75°
  const PupilShapeFit fit = fit_pupil_shape(2.0, 1.0, radii.data(), kRays, 3);
  REQUIRE(fit.fitted);
  CHECK_THAT(fit.center.x, WithinAbs(0.0, 0.5));
  CHECK_THAT(fit.center.y, WithinAbs(0.0, 0.5));
  CHECK_THAT(fit.radius, WithinAbs(34.0, 0.5));
  // 11 rays unseen: the seen neighbors are 12 steps apart, less the step the rays are apart.
  CHECK_THAT(fit.gap, WithinAbs(11 * 360.0 / kRays, 0.5));
}

TEST_CASE("an egg shows in order 3", "[pupil][shape]") {
  // r(θ) = 33 + 2 cos 2θ + 1.2 cos 3θ: elongated along x, blunt toward +x and pointed toward −x.
  std::vector<float> radii(kRays);
  for (int i = 0; i < kRays; ++i) {
    const double t = kTwoPi * i / kRays;
    radii[static_cast<std::size_t>(i)] = static_cast<float>(33 + 2 * std::cos(2 * t) + 1.2 * std::cos(3 * t));
  }
  const PupilShapeFit fit = fit_pupil_shape(0.0, 0.0, radii.data(), kRays, 3);
  REQUIRE(fit.fitted);
  CHECK_THAT(fit.a[0], WithinAbs(2.0, 0.2));
  // The default prior shrinks order 3 a fifth even with the whole edge seen (precision 4 against the data's 16): the price of a prior
  // that is not the person's own.
  CHECK_THAT(fit.a[1], WithinAbs(1.2, 0.3));
  CHECK_THAT(fit.b[1], WithinAbs(0.0, 0.2));
}

TEST_CASE("a ray far from the rest is down-weighted and counted", "[pupil][shape]") {
  auto radii = ellipse_radii(34, 34, 0.0, 0.0, 0.0);
  radii[5] -= 9.0f;  // a glint's halo stopped the ray short
  const PupilShapeFit fit = fit_pupil_shape(0.0, 0.0, radii.data(), kRays, 3);
  REQUIRE(fit.fitted);
  CHECK_THAT(fit.radius, WithinAbs(34.0, 0.3));
  CHECK(fit.rejected == 1);
}

TEST_CASE("too little of the edge: no shape", "[pupil][shape]") {
  auto radii = ellipse_radii(34, 34, 0.0, 0.0, 0.0);
  for (int i = 5; i < kRays; ++i) radii[static_cast<std::size_t>(i)] = std::numeric_limits<float>::quiet_NaN();  // 5 rays seen
  const PupilShapeFit fit = fit_pupil_shape(0.0, 0.0, radii.data(), kRays, 3);
  CHECK_FALSE(fit.fitted);
}

TEST_CASE("with a lid over the pupil the fit beats filling the gap by interpolating the radius", "[pupil][shape]") {
  // The pupil is round, 34 px; the lid's rays are unseen. The center of the fit stays within a px or two of the true one.
  auto radii = ellipse_radii(34, 34, 0.0, 0.0, 6.0);  // seen from below its center, as the visible part's centroid would be
  for (int i = 18; i < 31; ++i) radii[static_cast<std::size_t>(i)] = std::numeric_limits<float>::quiet_NaN();  // the top: θ from 202° to 330°
  const PupilShapeFit fit = fit_pupil_shape(0.0, 6.0, radii.data(), kRays, 3);
  REQUIRE(fit.fitted);
  CHECK(std::hypot(fit.center.x, fit.center.y) < 1.5);
}

TEST_CASE("the signs of the harmonics: cosine toward right, sine toward down", "[pupil][shape]") {
  // Image axes: θ from +x (right) toward +y (down). r = 33 + 2 cos 3θ is longest toward right; r = 33 + 2 sin 2θ is longest at 45°,
  // down and to the right.
  std::vector<float> cosine(kRays), sine(kRays);
  for (int i = 0; i < kRays; ++i) {
    const double t = kTwoPi * i / kRays;
    cosine[static_cast<std::size_t>(i)] = static_cast<float>(33 + 2 * std::cos(3 * t));
    sine[static_cast<std::size_t>(i)] = static_cast<float>(33 + 2 * std::sin(2 * t));
  }
  const PupilShapeFit c = fit_pupil_shape(0.0, 0.0, cosine.data(), kRays, 3);
  const PupilShapeFit s = fit_pupil_shape(0.0, 0.0, sine.data(), kRays, 3);
  REQUIRE(c.fitted);
  REQUIRE(s.fitted);
  CHECK(c.a[1] > 1.5);                                  // order 3, the longest radius at θ = 0: toward +x
  CHECK(s.b[0] > 1.5);                                  // order 2
  CHECK(s.radius_at(kPi / 4) > s.radius_at(3 * kPi / 4) + 3.0);  // longest toward (+x, +y): down and to the right
}

TEST_CASE("the prior's exponent: a steeper one leaves less in the high orders", "[pupil][shape]") {
  auto radii = ellipse_radii(34, 34, 0.0, 0.0, 0.0, 1.0, 11);  // a circle, 1 px of noise
  const PupilShapeFit soft = fit_pupil_shape(0.0, 0.0, radii.data(), kRays, 5, PupilShapePrior{.order2 = 0.8, .exponent = 1.0});
  const PupilShapeFit steep = fit_pupil_shape(0.0, 0.0, radii.data(), kRays, 5, PupilShapePrior{.order2 = 0.8, .exponent = 6.0});
  REQUIRE(soft.fitted);
  REQUIRE(steep.fitted);
  auto high = [](const PupilShapeFit& f) {  // orders 4 to 6
    double s = 0;
    for (int k = 2; k < 5; ++k) s += std::hypot(f.a[static_cast<std::size_t>(k)], f.b[static_cast<std::size_t>(k)]);
    return s;
  };
  CHECK(high(steep) < high(soft));
}

TEST_CASE("rays that stop on a lid are hidden, those on the pupil's edge are not", "[pupil][shape]") {
  // A round pupil of radius 30 at (0, 0); the eye's opening a box from y = −20 (the upper lid, up in the image) to y = +45, wide.
  const std::vector<Point> opening = {{-80, 45}, {80, 45}, {80, -20}, {-80, -20}};
  std::vector<float> radii = ellipse_radii(30, 30, 0.0, 0.0, 0.0);
  // The upper lid cuts the pupil at y = −20: the rays up there end on the lid, at y = −20 (r = 20 / sin(angle)) not 30.
  for (int i = 0; i < kRays; ++i) {
    const double t = kTwoPi * i / kRays, y = 30 * std::sin(t);
    if (y < -20) radii[static_cast<std::size_t>(i)] = static_cast<float>(-20.0 / std::sin(t));
  }
  int cut = 0;
  for (int i = 0; i < kRays; ++i) cut += 30 * std::sin(kTwoPi * i / kRays) < -20 ? 1 : 0;
  REQUIRE(cut > 3);
  const int hidden = hide_rays_at_lids(0.0, 0.0, radii.data(), kRays, opening.data(), static_cast<int>(opening.size()), 2.0);
  // The rays that end on the lid, and the ones within 2 px of it; not those that end on the pupil's edge.
  CHECK(hidden >= cut);
  CHECK(hidden <= cut + 2);
  int hidden_below = 0;
  for (int i = 0; i < kRays; ++i) {
    if (std::sin(kTwoPi * i / kRays) > 0 && std::isnan(radii[static_cast<std::size_t>(i)])) ++hidden_below;
  }
  CHECK(hidden_below == 0);
  // The fit then fills what the lid hid, and says how long: the round pupil comes back.
  const PupilShapeFit fit = fit_pupil_shape(0.0, 0.0, radii.data(), kRays, 3);
  REQUIRE(fit.fitted);
  CHECK_THAT(fit.radius, WithinAbs(30.0, 1.0));
  CHECK_THAT(fit.center.y, WithinAbs(0.0, 1.0));
  CHECK(fit.gap > 60.0);
}

TEST_CASE("the prior's spread is in mm at the eye: the same spread is tighter on a coarser camera", "[pupil][shape]") {
  // At the scale the defaults were made at, 0.05 mm is the 1.1 px (a precision of 0.8 px⁻²) the prior always was.
  const PupilShapePrior at_defaults = pupil_shape_prior(0.05, 4.0, kSizeDefaultsMmPerPx);
  CHECK_THAT(at_defaults.order2, WithinAbs(0.8, 0.01));
  CHECK(at_defaults.exponent == 4.0);
  // Twice the mm a pixel is: the same mm are half the pixels, a spread half as wide, four times the precision.
  CHECK_THAT(pupil_shape_prior(0.05, 4.0, 2 * kSizeDefaultsMmPerPx).order2, WithinAbs(4 * at_defaults.order2, 1e-9));
  // No scale at the eye: the 1.1 px, and the exponent as given.
  CHECK(pupil_shape_prior(0.05, 3.0, kNaN).order2 == PupilShapePrior{}.order2);
  CHECK(pupil_shape_prior(0.05, 3.0, 0.0).order2 == PupilShapePrior{}.order2);
  CHECK(pupil_shape_prior(0.05, 3.0, kNaN).exponent == 3.0);
  // In the fit: the same ellipse, the same mm, on a camera twice as coarse leaves less of the ellipse.
  auto radii = ellipse_radii(36, 31, 1.1, 0.0, 0.0, 0.4, 7);
  const PupilShapeFit fine = fit_pupil_shape(0.0, 0.0, radii.data(), kRays, 3, pupil_shape_prior(0.05, 4.0, kSizeDefaultsMmPerPx));
  const PupilShapeFit coarse = fit_pupil_shape(0.0, 0.0, radii.data(), kRays, 3, pupil_shape_prior(0.05, 4.0, 2 * kSizeDefaultsMmPerPx));
  REQUIRE(fine.fitted);
  REQUIRE(coarse.fitted);
  CHECK(std::hypot(coarse.a[0], coarse.b[0]) < std::hypot(fine.a[0], fine.b[0]));
}
