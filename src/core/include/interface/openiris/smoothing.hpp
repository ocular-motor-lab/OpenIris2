// Smoothing an eye image before its thresholds, for grainy images: a binomial kernel, shared by the
// steps that offer it (pipeline.pupil.blur, pipeline.dpi.p4.blob.blur).
#pragma once

#include <array>
#include <cstddef>
#include <vector>

#include "openiris/pipeline.hpp"

namespace oi {

/// Largest smoothing radius, px.
inline constexpr int kMaxBlur = 10;

/// The binomial kernel of radius r, clamped to 0…kMaxBlur: 2r + 1 taps summing to 1 ([1 2 1]/4
/// for r = 1, [1 4 6 4 1]/16 for r = 2), close to a Gaussian of σ = √(r / 2). Its reach is exactly
/// r px: a bright spot spreads no farther than that.
std::array<float, 2 * kMaxBlur + 1> binomial_kernel(int radius);

/// Part of an eye image smoothed with the binomial kernel of radius r. Pixels beyond the eye's
/// region repeat its edge. Keeps its memory between frames.
class Smoothed {
 public:
  /// Smooths `area` (full-sensor coordinates), clipped to the eye's region.
  void compute(const EyeImage& image, const Rect& area, int radius);
  /// What was smoothed (empty if the area was outside the region).
  [[nodiscard]] const Rect& area() const { return area_; }
  /// Full-sensor coordinates, inside area().
  [[nodiscard]] float at(int x, int y) const {
    return values_[static_cast<std::size_t>(y - area_.y) * static_cast<std::size_t>(area_.width) +
                   static_cast<std::size_t>(x - area_.x)];
  }
  /// The smoothed image between pixels (pixel centers at integers): bicubic (Catmull-Rom) through the 4 × 4 pixels around (x, y), the area's edge repeated beyond it.
  /// Where a spot's centroid is measured finer than the pixel grid, which has none of the grid's pull toward the pixel centers.
  [[nodiscard]] double sample(double x, double y) const;

 private:
  Rect area_;
  std::vector<float> values_;
  std::vector<float> rows_;  // after the horizontal pass
  std::vector<float> line_;  // one source row, padded
};

}  // namespace oi
