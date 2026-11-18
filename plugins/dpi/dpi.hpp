// The dpi plugin (docs/spec/DPI-SPEC.md): dual Purkinje imaging. The algorithms of its stages
// ("pupil.hull", "glints.p1", "dpi.p4"), exposed for its tests, and its registration.
//
// The method is Ryan Ressmeyer's, from his OpenIrisDPI plugin for OpenIris
// (github.com/ryan-ressmeyer/OpenIrisDPI; Ressmeyer et al., J. Neurosci. Methods 2026, 110693).
// This is a new implementation written from a reading of that plugin and its wiki; no code was
// copied. DPI-SPEC 7 lists what differs.
#pragma once

#include <cstdint>
#include <vector>

#include "openiris/eye_model.hpp"
#include "openiris/output_types.hpp"
#include "openiris/pipeline.hpp"
#include "openiris/smoothing.hpp"

namespace oi {
/// Registers the three DPI stages (plugin.cpp, once, when the plugin loads).
void register_dpi_stages();
/// Registers gaze.dpi, gaze from P4 − P1 (calibration_dpi.cpp).
void register_dpi_calibration();
}  // namespace oi

namespace oi::dpi {

/// The sphere P4 − P1 turns on in an average eye (Le Grand's), mm: gaze.dpi's map before a grid
/// (PLUGINS-SPEC 8.8), and where P4 is looked for (p4_predicted).
inline constexpr double kP4P1AverageRadiusMm = 6.5;
/// How P4 − P1 follows the light, in the same eye: it moves this many times P1's offset from where
/// the cornea's center shows, the other way (p4_predicted). Fitted on the rendered eyes, which
/// trace Le Grand's eye: every light layout, gaze over ±20° × ±15°.
inline constexpr double kP4AgainstP1Offset = 1.73;
/// The eye's center from P1 and P4 (DPI-SPEC 9, the slip): P1 − k (P4 − P1) doesn't move when the eye
/// turns, k the cornea's center's distance from the center of rotation against P4 − P1's sphere
/// (5.7 / 6.5: P1 turns with the cornea's center, P4 − P1 on its sphere).
inline constexpr double kCenterFromP4 = EyePopulation::cornea_offset_mm / kP4P1AverageRadiusMm;
[[nodiscard]] inline Point eye_center_from_p1_p4(Point p1, Point p4) {
  return {p1.x - kCenterFromP4 * (p4.x - p1.x), p1.y - kCenterFromP4 * (p4.y - p1.y)};
}

/// A reflection measured by its brightness above a background level (DPI-SPEC 4).
struct Spot {
  Status status = Status::NotMeasured;
  double x = kNaN;  ///< Brightness-weighted centroid, full-sensor px.
  double y = kNaN;
  double major = kNaN;  ///< Full axes of the moment ellipse (4√λ), px.
  double minor = kNaN;
  double angle = kNaN;  ///< Of the major axis, deg, from +x toward +y.
  double size = kNaN;   ///< √(major × minor): a uniform disk's diameter, 4σ for a Gaussian.
  double mass = 0;      ///< Summed brightness above the background (gray levels × px).
  [[nodiscard]] bool good() const { return status == Status::Good; }
};

struct HullParams {
  double threshold = 30;       ///< Gray level; darker is pupil (pipeline.pupil.threshold).
  double search_radius = 200;  ///< px around the rough center (pipeline.dpi.search_radius).
  int blur = 2;                ///< Smoothing radius, px (pipeline.dpi.blur).
};

struct HullPupil {
  Status status = Status::NotMeasured;
  double quality = kNaN;  ///< Fraction of the edge points on the hull's outline (not cut into).
  Point center;           ///< Centroid of the hull.
  double area = kNaN;     ///< px²
  double diameter = kNaN; ///< Of the circle with the same area.
  Ellipse ellipse;        ///< With the hull's first and second moments.
  std::vector<Point> hull;  ///< The hull's corners, in order.
  int dark_pixels = 0;
};

struct P1Params {
  double threshold = 245;      ///< Gray level; brighter can be P1 (pipeline.glints.threshold).
  double search_radius = 200;  ///< px around the rough pupil center.
  double roi_radius = 40;      ///< Half-width of the square where P1 is measured, px.
  double min_diameter = 5;     ///< Narrowest width of a real P1, px.
  /// Widest P1, px. A bright region or spot wider than this (the lid's skin or the sclera, lit by
  /// the light) isn't P1.
  double max_diameter = 40;
  int blur = 2;
  /// Where the rough position is (pipeline.glints.p1.rough). Lights: in the bright region nearest
  /// where the rig's light puts P1 (find_p1's `predicted`), of those reaching within
  /// predicted_radius of it and with at least a quarter of the most light there; Largest without a
  /// prediction. Largest: in the largest bright region (the most light above the threshold), so
  /// another bright reflection (a saturated P4, a second light, a lit fleck of skin) can't pull it
  /// off P1. All: the centroid of every bright region, as Ryan's plugin does. Largest and All
  /// search within search_radius of the rough pupil center.
  enum class Rough : std::uint8_t { Lights, Largest, All };
  Rough rough = Rough::Lights;
  double predicted_radius = 100;  ///< px: P1 is searched this close to where the light puts it (Lights).
};

struct P4Params {
  double background = 30;    ///< Brightness above this counts (the pupil threshold).
  double roi_radius = 15;    ///< Half-width of the square where P4 is measured, px.
  double min_diameter = 0.5; ///< Narrowest width of a real P4, px.
  /// Widest P4, px (0: no limit, Ryan's rule). A brighter spot that's wider (P3, the reflection
  /// from the front of the lens, is larger than P4) is set aside and the next brightest tried.
  double max_diameter = 0;
  double edge_margin = 3;    ///< The pupil is shrunk by this much, px.
  double p1_exclusion = 40;  ///< Pixels this close to P1 are ignored, px.
  /// P4's brightest pixel is this close to where it's predicted (find_p4's `predicted`), px; 0, or
  /// no prediction: anywhere in the pupil.
  double search_radius = 40;
  int blur = 2;
};

/// Working memory of one stage instance: nothing is allocated per frame once warmed up.
struct Workspace {
  Smoothed smoothed;
  std::vector<Point> points;
  std::vector<int> top;
  std::vector<int> bottom;
  std::vector<double> angles;
  std::vector<int> cells;  ///< P1's coarse grid: which bright region each bright block is in.
  std::vector<float> light;  ///< P1's coarse grid: each bright block's brightness above the threshold.
  struct Region {
    double x = 0, y = 0;  ///< Centroid of its blocks.
    double light = 0;     ///< Brightness above the threshold, summed.
    double off = 0;       ///< Distance to where the light puts P1, px.
    int label = 0;        ///< Its number in `cells`.
  };
  std::vector<Region> regions;  ///< P1: the regions near where the lights put it.
  std::vector<std::uint8_t> chosen;  ///< P1: which bright regions are P1's, by their number in `cells`.
  std::vector<std::uint8_t> place;  ///< P4: each pixel's place (outside the pupil, inside, searched, left out).
  std::vector<int> stack;
};

/// The pupil (DPI-SPEC 2, step 3): within the search circle around `rough`, each row's and column's
/// outermost pixels darker than the threshold, the edge placed where the smoothed gray level
/// crosses it; their convex hull, and the hull polygon's exact moments. NoPupil with fewer than a
/// few dark pixels.
void find_pupil(const EyeImage& image, Point rough, const HullParams& p, Workspace& w, HullPupil& out);

/// P1 (DPI-SPEC 2, step 4, 7): the bright blocks, in regions of blocks touching or one block
/// apart; those reaching into the search circle and no wider than max_diameter can be P1. With
/// rough = lights and a prediction (`predicted`, where the light puts P1), the circle is
/// predicted_radius around it and P1 is the region nearest it of those with a quarter of the most
/// light there. Otherwise the circle is search_radius around `around` (anywhere in the eye's
/// region when `around` is NaN) and P1 is the region with the most light above the threshold
/// (largest, or lights with no prediction), or all of them (as Ryan's). Then measured in a square
/// around it on that one's or those regions' pixels. Failed when nothing is bright enough in the
/// circle, or the spot's narrowest width is below min_diameter or its widest above max_diameter.
Spot find_p1(const EyeImage& image, Point around, const P1Params& p, Workspace& w, Point predicted = {});

/// Where P4 shows (DPI-SPEC 7), px, from P1, the pupil and where the eye's center of rotation
/// shows (each px): in a typical eye (Le Grand's), P4 − P1 turns on a sphere of
/// kP4P1AverageRadiusMm as the pupil turns on its own (EyePopulation::pupil_distance_mm), and moves
/// kP4AgainstP1Offset times P1's offset from where the cornea's center shows, the other way. P1
/// says where the light is: no rig needed but the center, and an error there moves P4 only about
/// 0.16 times as much.
[[nodiscard]] Point p4_predicted(Point p1, Point pupil, Point center);

/// P4 (DPI-SPEC 2, step 5): the brightest smoothed pixel inside `pupil` shrunk by the edge margin,
/// away from `p1` (ignored when NaN) and within search_radius of `predicted` (anywhere when NaN or
/// the radius is 0), then measured in a square around it on the pixels of that same mask, the
/// search circle aside. Its spot, the pixels brighter than the background connected to it, must
/// lie inside the pupil: one that reaches outside it at all (the iris at the edge, a reflection
/// half on the iris) is set aside and the next brightest tried. So is, with a maximum diameter, a
/// spot wider than it (a few times in all). Failed when nothing searched is brighter than the
/// background, or its narrowest width is below min_diameter.
Spot find_p4(const EyeImage& image, const Ellipse& pupil, Point p1, const P4Params& p, Workspace& w,
             Point predicted = {});

}  // namespace oi::dpi
