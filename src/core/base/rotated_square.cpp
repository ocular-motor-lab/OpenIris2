#include "openiris/rotated_square.hpp"

#include <cmath>

namespace oi {

std::array<double, 6> RotatedSquare::transform(int pixels) const {
  const double k = size / pixels;
  const double c = k * std::cos(angle);
  const double s = k * std::sin(angle);
  const double half = (pixels - 1) / 2.0;
  return {c, -s, cx - c * half + s * half, s, c, cy - s * half - c * half};
}

Point2 RotatedSquare::to_image(Point2 p, int pixels) const {
  const auto m = transform(pixels);
  return {m[0] * p.x + m[1] * p.y + m[2], m[3] * p.x + m[4] * p.y + m[5]};
}

Rect RotatedSquare::bounding_box() const {
  const double half = size / 2 * (std::abs(std::cos(angle)) + std::abs(std::sin(angle)));
  const int left = static_cast<int>(std::floor(cx - half));
  const int top = static_cast<int>(std::floor(cy - half));
  const int right = static_cast<int>(std::ceil(cx + half));
  const int bottom = static_cast<int>(std::ceil(cy + half));
  return {left, top, right - left, bottom - top};
}

}  // namespace oi
