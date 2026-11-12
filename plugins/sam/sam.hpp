// The sam plugin: the iris in clinical videos with SAM 2.1 (Meta's Segment Anything 2.1), run by
// ONNX Runtime; and a rough calibration from the iris's size. The geometry here takes no network,
// so the tests run it without the model files.
#pragma once

#include <array>
#include <cstdint>
#include <vector>

namespace oi {
namespace sam {

struct Pt {
  double x = 0.0;
  double y = 0.0;
};

/// The outline of a mask given as logits (> 0 inside), w x h, row-major: where the logits cross zero
/// between neighbouring pixels (linear interpolation, sub-pixel), around the largest connected part
/// inside, toward what's outside it (not the edges of holes in it). Also that part's centroid and
/// area (pixels). Empty if nothing is inside.
std::vector<Pt> mask_edge(const float* logits, int w, int h, Pt& centroid, int& area);

/// Bilinear sample of a w x h float image at (x, y) (pixel centers at integers), clamped at the
/// edges.
float sample_bilinear(const float* image, int w, int h, double x, double y);

struct Circle {
  double cx = 0.0;
  double cy = 0.0;
  double r = 0.0;
  int n = 0;         ///< Points on it (inliers).
  double rms = 0.0;  ///< Of the inliers' distances to it.
  double arc = 0.0;  ///< Degrees of the circle its inliers cover (5° bins).
};

/// A circle through most of the points: a RANSAC start (the circle through three of them that the
/// most agree with, no bigger than twice their spread), then Gauss-Newton on the distances with
/// Tukey's weights (4.685 robust standard deviations), four rounds. False if fewer than 12 points
/// stay.
bool robust_circle(const std::vector<Pt>& points, Circle& out);

/// The same with the radius known (the iris doesn't change size): only the center, from `start`,
/// Gauss-Newton with Tukey's weights. Points well inside the circle (a lid's edge across the iris)
/// fall away. False if fewer than 12 points stay.
bool robust_center(const std::vector<Pt>& points, double radius, Pt start, Circle& out);

/// A rectangle: x0, y0, x1, y1.
struct Box {
  double x0 = 0.0, y0 = 0.0, x1 = 0.0, y1 = 0.0;
};

/// Where the head is next to an eye, in the image: a point that moves with it, its roll (radians,
/// clockwise as the image is shown) and its size (any unit: only ratios count). From the eye's
/// corners on a face mesh (their midpoint, the angle of the line through them, how far apart they
/// are), or from the skin around the eye (where it moved since a reference frame).
struct HeadPlace {
  double x = 0.0, y = 0.0, angle = 0.0, size = 0.0;
};

/// A point seen with the head at `now`, where it would be with the head at `ref`: the head's
/// movement in the image (shift, roll, distance) taken out.
void to_reference(const HeadPlace& now, const HeadPlace& ref, double& x, double& y);

/// A similarity in the image about a point c (shift, roll, scale): c + (u, v) goes to
/// c + (tx, ty) + ((1 + a) u - b v, b u + (1 + a) v).
struct Similarity {
  double a = 0.0, b = 0.0, tx = 0.0, ty = 0.0;
  [[nodiscard]] double roll() const;   ///< Radians, clockwise as the image is shown (y down).
  [[nodiscard]] double scale() const;  ///< 1: the same size.
};

/// The skin around an eye in a reference frame, to find again in later frames: the pixels of a
/// rectangle without the ellipse in its middle (the eye's opening: the eye moves in it, the skin
/// around it with the head), at four scales (each half the last). Found again by Lucas-Kanade
/// alignment of a similarity, inverse compositional (Baker and Matthews 2004), coarse to fine: at
/// each scale, Gauss-Newton steps with the image's gain and offset fitted at each step, and
/// Tukey's weights (4.685 robust standard deviations), so a lid or a reflection that changed
/// counts little.
class SkinPatch {
 public:
  /// The reference: the pixels of `patch` (image pixels, pixel centers at integers) in a gray
  /// image (w x h, `stride` bytes per row), without the ellipse centered in it `hole_w` of its
  /// width across and `hole_h` of its height. False if it has too few pixels or too little texture
  /// to find again.
  bool set(const std::uint8_t* gray, int w, int h, int stride, Box patch, double hole_w, double hole_h);
  [[nodiscard]] bool ready() const { return !levels_.empty(); }
  /// The patch's center: the point c the similarity is about.
  [[nodiscard]] Pt center() const { return center_; }
  /// Where the patch is in another image: the similarity that carries it there, starting from `s`
  /// (the last frame's); when that fails or matches below 0.8, also from the best of the shifts by
  /// up to 64 pixels around it at the coarsest scale, the better match winning. `match`: the
  /// correlation of the patch's pixels with the image's there, once aligned (1: the same). False if
  /// it went away: out of the image, a turn or a change of size past what a head does (an eighth of
  /// a turn, half or twice the size), or no solution.
  bool find(const std::uint8_t* gray, int w, int h, int stride, Similarity& s, double& match) const;

 private:
  struct Level {
    int step = 1;                          ///< Image pixels per pixel at this scale.
    std::vector<float> u, v, t;            ///< Each pixel's place relative to the center, and its value.
    std::vector<std::array<float, 4>> sd;  ///< Its row of the steepest-descent images.
  };
  std::vector<Level> levels_;
  Pt center_;
  Box box_;
};

/// The darkest disc ringed by brighter pixels in a gray image (w x h, `stride` bytes per row): the
/// highest mean of a ring (1.15 to 1.6 radii) minus the mean of a disc (0 to 0.75 radii), over the
/// radii given, on a quarter-size image. For a first look at where the iris is.
/// The disc's center is looked for within `within` (x0, y0, x1, y1 in the image's pixels; empty:
/// anywhere): a region grown to a square has pixels around it that aren't the eye's.
bool find_dark_disc(const std::uint8_t* gray, int w, int h, int stride, const std::vector<double>& radii, Pt& center,
                    double& radius, Box within = {});

/// The iris from SAM's two masks (logits in the same w x h image): the iris mask's edge where the
/// sclera mask lies outside it, `near` and `far` pixels out from the iris's centroid. Points are
/// mapped by `to_camera` (the image's pixel to the camera's) before the fit, so the circle is in the
/// camera's pixels. The radius `r_hint` (camera pixels, 0: unknown) sets near and far (0.06 and
/// 0.14 radii, at least 0.75 and 1.5 pixels).
struct IrisFit {
  bool ok = false;
  Circle circle;
  Pt centroid;             ///< Of the iris mask, camera pixels.
  int area = 0;            ///< Of the iris mask, image pixels.
  int limbus = 0;          ///< Edge points next to the sclera.
  std::vector<Pt> points;  ///< Those points, camera pixels.
};
template <class ToCamera, class ToImage>
IrisFit iris_from_masks(const float* iris, const float* sclera, int w, int h, double r_hint, ToCamera to_camera,
                        ToImage to_image);

}  // namespace sam
}  // namespace oi

#include "sam_impl.hpp"
