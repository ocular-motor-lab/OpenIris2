// How the glints are found in an eye's image (P4-SPEC 2 and 7; the PI, 2026-11-25: "I want DPI to just use the same glint detector. There is no reason for them to be
// different", "we do want to keep all the features in the merged one"): one detector for the core's oi.glints.blob and P4's P1. The method is Ryan Ressmeyer's P1, from
// his OpenIrisDPI plugin (github.com/ryan-ressmeyer/OpenIrisDPI; Ressmeyer et al., J. Neurosci. Methods 2026, 110693), re-implemented, not copied, and kept whole: the
// image smoothed first, bright blocks of it grouped into regions (blocks touching or a gap apart, so a lash across lit skin does not cut it into pieces), a region
// wider than the widest glint set aside (the lid's skin, the sclera), and each glint then measured on its own region's pixels by centroid and second moments, whatever
// else is bright in the square.
#pragma once

#include <numbers>
#include <span>
#include <vector>

#include "openiris/measures.hpp"
#include "openiris/output_types.hpp"
#include "openiris/pipeline.hpp"
#include "openiris/pupil.hpp"
#include "openiris/smoothing.hpp"

namespace oi {

/// A bright spot measured (Ryan's spot measure).
struct GlintSpot {
  Status status = Status::NotMeasured;
  double x = kNaN;  ///< Brightness-weighted centroid, full-sensor px.
  double y = kNaN;
  double major = kNaN;  ///< Full axes of the moment ellipse (4√λ), px.
  double minor = kNaN;
  double angle = kNaN;  ///< Of the major axis, deg, from +x toward +y.
  double size = kNaN;   ///< √(major × minor): a uniform disk's diameter, 4σ for a Gaussian.
  /// The area of the moment ellipse, π/4 × major × minor, px² of the image it was measured in: a uniform disk's own area, π/4 × size². The glints' `size`
  /// (oi/glints) is this, in px² of the sensor's frame: the image measured is that frame's pixels (the stage reads the frame as it is, only smoothed), so
  /// nothing is rescaled; a step that measures a resampled image multiplies it by the square of the factor (original pixels per measured pixel).
  double area = kNaN;
  double mass = 0;      ///< Summed brightness above the background (gray levels × px).
  [[nodiscard]] bool good() const { return status == Status::Good; }
};

/// Brightness above `level` in `rect` of the smoothed image, where `use` says so (per pixel): centroid and second moments. Failed when nothing is above the level or the
/// spot's narrowest width is below `min_diameter`. With `up` above 1, on the image resampled `up` times finer (Smoothed::sample, bicubic): the spot's edge is then
/// found between pixels, not at their centers, which takes the pull of the pixel grid out of the centroid (about 0.03 px on a spot a few pixels across, in the
/// plugin's tests, to 0.003 px at 4; a part of what noise leaves is not). A pixel's sub-samples all follow `use` of the pixel.
template <class Use>
GlintSpot measure_spot(const Smoothed& s, const Rect& rect, double level, double min_diameter, Use use, int up = 1) {
  GlintSpot spot;
  // Sums about the rectangle's center, so the second moments don't lose precision.
  const double ox = rect.x + 0.5 * (rect.width - 1);
  const double oy = rect.y + 0.5 * (rect.height - 1);
  const int n = std::max(1, up);
  const double share = 1.0 / (static_cast<double>(n) * n);  // each sub-sample's part of its pixel: the mass stays in gray levels × px
  double m = 0, mx = 0, my = 0, mxx = 0, myy = 0, mxy = 0;
  for (int y = rect.y; y < rect.y + rect.height; ++y) {
    for (int x = rect.x; x < rect.x + rect.width; ++x) {
      if (n == 1 && !(s.at(x, y) > level)) continue;  // the pixel's own value says so first: `use` can cost more
      if (!use(x, y)) continue;
      // The pixel's n × n sub-samples at the centers of equal squares of it: the pixel itself when n is 1.
      for (int j = 0; j < n; ++j) {
        const double fy = y - 0.5 + (j + 0.5) / n;
        for (int i = 0; i < n; ++i) {
          const double fx = x - 0.5 + (i + 0.5) / n;
          const double w = (n == 1 ? s.at(x, y) : s.sample(fx, fy)) - level;
          if (w <= 0) continue;
          const double dx = fx - ox, dy = fy - oy;
          const double wp = w * share;
          m += wp;
          mx += wp * dx;
          my += wp * dy;
          mxx += wp * dx * dx;
          myy += wp * dy * dy;
          mxy += wp * dx * dy;
        }
      }
    }
  }
  if (m <= 0) {
    spot.status = Status::Failed;
    return spot;
  }
  const double cx = mx / m;
  const double cy = my / m;
  const Ellipse e = moment_ellipse(ox + cx, oy + cy, mxx / m - cx * cx, myy / m - cy * cy, mxy / m - cx * cy);
  spot.x = e.center.x;
  spot.y = e.center.y;
  spot.major = e.major;
  spot.minor = e.minor;
  spot.angle = e.angle;
  spot.size = std::sqrt(e.major * e.minor);
  spot.area = std::numbers::pi / 4.0 * e.major * e.minor;
  spot.mass = m;
  spot.status = e.minor >= min_diameter ? Status::Good : Status::Failed;
  return spot;
}

struct GlintFindParams {
  double threshold = 230;   ///< Gray level; brighter can be a glint (pipeline.glints.threshold).
  double min_diameter = 5;  ///< Narrowest width of a glint, px.
  /// Widest glint, px. A bright region or spot wider than this (the lid's skin or the sclera, lit by the light) is not one.
  double max_diameter = 40;
  int blur = 2;  ///< The smoothing radius (a binomial kernel), px.
};

/// One bright region of the image: blocks touching or a gap apart, reaching into a circle and no wider than the widest glint.
struct GlintRegion {
  Point at;             ///< The mean of its blocks' centers, px: where to measure.
  double light = 0;     ///< Brightness above the threshold, summed over its blocks.
  double size_px = 0;   ///< Its widest side, px.
  int label = 0;        ///< What `measure` takes it by.
  Rect box;             ///< Where its pixels are, with the rim of blocks touching it, px: what `measure` reads.
};

/// How the first glint is chosen among the bright regions of a search.
enum class GlintPick : std::uint8_t { Nearest, Largest, All };
/// A region needs this share of the most light in the search to be the first glint (P1) when it is chosen by where it is: P2 to P4 have far less; a lit fleck of skin or iris
/// a fifth of a saturated P1's or less.
inline constexpr double kFirstGlintLight = 0.25;
/// The region of the first glint: Nearest, the one nearest `nearest_to` of those with a quarter of the most light (the largest when nothing says where, `nearest_to` NaN);
/// Largest, the one with the most light. -1: no region. (All is every region's: the caller takes their centroid and measures them together.)
[[nodiscard]] int choose_glint(std::span<const GlintRegion> regions, Point nearest_to, GlintPick pick);

/// Finds the bright regions of an eye's image and measures the ones asked for. Keeps its memory between frames (one per stage instance).
class GlintFinder {
 public:
  /// The regions reaching into a circle of `radius_px` round any of `centers` (none, or no radius: anywhere in the eye's region), no wider than
  /// `params.max_diameter`. Valid until the next call.
  const std::vector<GlintRegion>& find(const EyeImage& image, std::span<const Point> centers, double radius_px, const GlintFindParams& params);
  /// The glint of the regions `labels` (together: Ryan's `all`), measured on those regions' pixels and the rim of blocks touching them, in the smoothed image `find` made:
  /// nothing else bright counts (the lit skin, a fleck of the iris), so there is no window to size. Failed when too narrow or wider than `max_diameter`. After `find`.
  GlintSpot measure(std::span<const int> labels, const GlintFindParams& params);

 private:
  Smoothed smoothed_;
  Rect area_;  ///< What `find` smoothed: the blocks' grid is on it.
  int step_ = 1, gw_ = 0, gh_ = 0;
  std::vector<int> cells_;    ///< The coarse grid: which region each bright block is in (0: dark).
  std::vector<float> light_;  ///< Each bright block's brightness above the threshold.
  std::vector<std::uint8_t> chosen_;  ///< By region number: measured as the glint.
  std::vector<int> stack_;
  std::vector<GlintRegion> regions_;
};

}  // namespace oi
