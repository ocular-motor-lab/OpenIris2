// A square of an image, rotated: how a view that a stage defines by four corners is resampled
// (PLUGINS-SPEC 4.1). The webcam stages cut each eye's image this way; the interface draws it.
#pragma once

#include <array>

#include "openiris/measures.hpp"

namespace oi {

struct Point2 {
  double x = 0.0;
  double y = 0.0;
};

/// A square of an image, rotated: `size` px wide, centered at (cx, cy), rotated by `angle`
/// (radians, from +x toward +y). Resampled to `pixels` x `pixels`, its pixel (u, v) comes from
/// to_image(u, v). Pixel centers are at integer coordinates.
struct RotatedSquare {
  double cx = 0.0;
  double cy = 0.0;
  double size = 0.0;
  double angle = 0.0;

  /// The affine map from the resampled image (pixels x pixels) to the image: x = m[0] u + m[1] v
  /// + m[2], y = m[3] u + m[4] v + m[5].
  [[nodiscard]] std::array<double, 6> transform(int pixels) const;
  [[nodiscard]] Point2 to_image(Point2 p, int pixels) const;
  /// The smallest whole-pixel rectangle that contains the square.
  [[nodiscard]] Rect bounding_box() const;
};

}  // namespace oi
