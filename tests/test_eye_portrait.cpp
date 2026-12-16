// A kind of eye drawn (src/core/eye_model/eye_portrait.cpp; PLUGINS-SPEC 8.5.4, the Eye model tab): both eyes from the front, looking at infinity, a light just below
// the camera.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include "openiris/eye_population.hpp"
#include "openiris/eye_portrait.hpp"

using namespace oi;

namespace {

/// The dark of the pupils (under a third of the picture's median), the left half's and the right half's: how many pixels, and where their middle is.
struct Pupils {
  long left_n = 0, right_n = 0;
  double left_x = 0.0, right_x = 0.0;
  int brightest = 0;
};
Pupils pupils_of(const GrayImage& image) {
  std::vector<std::uint8_t> sorted = image.pixels;
  std::nth_element(sorted.begin(), sorted.begin() + static_cast<std::ptrdiff_t>(sorted.size() / 2), sorted.end());
  const double dark = 0.35 * sorted[sorted.size() / 2];
  Pupils out;
  for (int y = 0; y < image.height; ++y) {
    for (int x = 0; x < image.width; ++x) {
      const int v = image.pixels[static_cast<std::size_t>(y) * static_cast<std::size_t>(image.width) + static_cast<std::size_t>(x)];
      out.brightest = std::max(out.brightest, v);
      if (v >= dark) continue;
      (x < image.width / 2 ? out.left_n : out.right_n) += 1;
      (x < image.width / 2 ? out.left_x : out.right_x) += x;
    }
  }
  if (out.left_n > 0) out.left_x /= static_cast<double>(out.left_n);
  if (out.right_n > 0) out.right_x /= static_cast<double>(out.right_n);
  return out;
}

EyePopulation human() {
  const EyePopulation* kind = EyePopulations::instance().find("human");
  REQUIRE(kind != nullptr);
  return *kind;
}

}  // namespace

TEST_CASE("eye portrait: two dark pupils mirrored about the middle, and the light's reflection", "[eye-portrait]") {
  const GrayImage image = render_eye_portrait(human(), 640);
  REQUIRE(image.width == 640);
  CHECK(image.height == static_cast<int>(std::lround(640 * 0.42)));
  REQUIRE(image.pixels.size() == static_cast<std::size_t>(image.width) * static_cast<std::size_t>(image.height));
  const Pupils p = pupils_of(image);
  // A pupil each, the same size (the eyes are mirror images of each other, the camera on the midline) ...
  CHECK(p.left_n > 500);
  CHECK(p.right_n > 500);
  CHECK(std::abs(static_cast<double>(p.left_n - p.right_n)) < 0.1 * static_cast<double>(p.left_n));
  // ... and their middles as far from the picture's middle on each side (alpha puts each a little temporal, the same way for both).
  CHECK(std::abs(p.left_x + p.right_x - (image.width - 1)) < 3.0);
  // The light's reflection in the cornea is the brightest thing.
  CHECK(p.brightest == 255);
}

TEST_CASE("eye portrait: the same eye at twice the size is the same picture", "[eye-portrait]") {
  EyePopulation big = human();
  big.radius_mm *= 2.0;  // every part is a fraction of it, and the eyes' distance too: the framing follows
  const GrayImage a = render_eye_portrait(human(), 640);
  const GrayImage b = render_eye_portrait(big, 640);
  REQUIRE(a.width == b.width);
  REQUIRE(a.height == b.height);
  // The pupils are the same size and in the same place ...
  const Pupils pa = pupils_of(a), pb = pupils_of(b);
  CHECK(std::abs(static_cast<double>(pa.left_n - pb.left_n)) < 0.03 * static_cast<double>(pa.left_n));
  CHECK(std::abs(static_cast<double>(pa.right_n - pb.right_n)) < 0.03 * static_cast<double>(pa.right_n));
  CHECK(std::abs(pa.left_x - pb.left_x) < 1.0);
  CHECK(std::abs(pa.right_x - pb.right_x) < 1.0);
  // ... and the pictures differ by no more than the skin's grain does: its texture is a fixed size in millimeters (about 3.5 gray levels over the
  // whole picture, 2 in the eyes), not scaled with the eye.
  double sum = 0.0;
  for (std::size_t i = 0; i < a.pixels.size(); ++i) sum += std::abs(static_cast<int>(a.pixels[i]) - static_cast<int>(b.pixels[i]));
  CHECK(sum / static_cast<double>(a.pixels.size()) < 5.0);
}

TEST_CASE("eye portrait: a wider pupil range makes bigger pupils", "[eye-portrait]") {
  EyePopulation wide = human();
  wide.set_mm(wide.pupil_min, 1.5 * wide.mm(wide.pupil_min));
  wide.set_mm(wide.pupil_max, 1.5 * wide.mm(wide.pupil_max));
  const Pupils a = pupils_of(render_eye_portrait(human(), 640));
  const Pupils b = pupils_of(render_eye_portrait(wide, 640));
  CHECK(b.left_n > 1.4 * static_cast<double>(a.left_n));
  CHECK(b.right_n > 1.4 * static_cast<double>(a.right_n));
}
