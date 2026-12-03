// The dpi plugin (docs/spec/DPI-SPEC.md): dual Purkinje imaging. The algorithms of its stages
// ("dpi.p4.blob", "dpi.eye.center"), exposed for its tests, and its registration. The pupil is the core's
// (oi.pupil.centroid).
//
// The method is Ryan Ressmeyer's, from his OpenIrisDPI plugin for OpenIris
// (github.com/ryan-ressmeyer/OpenIrisDPI; Ressmeyer et al., J. Neurosci. Methods 2026, 110693).
// This is a new implementation written from a reading of that plugin and its wiki; no code was
// copied. DPI-SPEC 7 lists what differs.
#pragma once

#include <cstdint>
#include <optional>
#include <vector>

#include "openiris/eye_model.hpp"
#include "openiris/eye_population.hpp"
#include "openiris/glint_find.hpp"
#include "openiris/output_types.hpp"
#include "openiris/pipeline.hpp"
#include "openiris/smoothing.hpp"

namespace oi {
/// Registers the DPI stages (plugin.cpp, once, when the plugin loads).
void register_dpi_stages();
/// Registers dpi.gaze.eye_model, gaze from P4 − P1 (calibration_dpi.cpp).
void register_dpi_calibration();
}  // namespace oi

namespace oi::dpi {

/// What the subject's eye makes of P1 and P4 (DPI-SPEC 9, PLUGINS-SPEC 8.5.4): the sphere P4 − P1 turns on as the eye turns (about 6.4 mm in Le Grand's
/// eye, as the rendered eyes trace it), and how many times P1's offset P4 moves with the light, the other way (about 1.76), both from the subject's population's
/// cornea and lens (`EyePopulation::purkinje`): dpi.gaze.eye_model's map before a grid and where P4 is looked for (p4_predicted). Worked out again only when the
/// population changes.
class PurkinjeOf {
 public:
  [[nodiscard]] const Purkinje& operator()(const SettingsSnapshot& settings) {
    const std::string key = subject_population_key(settings);
    if (!ready_ || key != key_) {
      key_ = key;
      value_ = population_of(settings).purkinje();
      ready_ = true;
    }
    return value_;
  }

 private:
  std::string key_;
  Purkinje value_;
  bool ready_ = false;
};
/// P4 − P1's sphere in an eye of shape `shape`: the population's lens at the eye's size.
[[nodiscard]] inline double p4_p1_radius_mm(const Purkinje& purkinje, const EyeShape& shape) { return purkinje.turn_radius_for(shape); }
/// The eye's center from P1 and P4 (DPI-SPEC 9, the slip), in an eye of shape `shape` (the eye
/// model's, or the default's): P1 − k (P4 − P1) doesn't move when the eye turns, k the cornea's
/// center's distance from the center of rotation against P4 − P1's sphere (5.7 / 6.4 in Le Grand's:
/// P1 turns with the cornea's center, P4 − P1 on its sphere). NaN when the lens gives no P4 or P4 − P1 doesn't turn with the eye.
[[nodiscard]] inline Point eye_center_from_p1_p4(Point p1, Point p4, const EyeShape& shape, const Purkinje& purkinje) {
  const double radius = purkinje.turn_radius_for(shape);
  if (!purkinje.valid() || !(std::abs(radius) > 0)) return {kNaN, kNaN};
  const double k = shape.cornea_offset_mm / radius;
  return {p1.x - k * (p4.x - p1.x), p1.y - k * (p4.y - p1.y)};
}

/// What a grid of targets says of P1 and P4 (DPI-SPEC 9): each moves with the eye's turn, `u` px per mm on the sphere, as `zero + gain u` (the head moves both alike):
/// P1 with the cornea's center, P4 with its own image, which is what a cornea and a lens make of the turn (PLUGINS-SPEC 8.5.4). One light gives these two gains
/// and the zeros and no more of the eye's optics (the identifiability note of 2026-12-02: the cornea's center, and one mix of the rest in P4's).
struct TurnGains {
  Point zero1, zero4;           ///< P1 and P4 with the eye straight ahead (u = 0), px.
  double a1_mm = kNaN;          ///< P1's gain: the cornea's center's distance from the eye's rotation center.
  double a4_mm = kNaN;          ///< P4's gain; P4 − P1 turns on a4_mm − a1_mm.
  double rms1_px = kNaN, largest1_px = kNaN;  ///< What P1 leaves off its line, px.
  double rms4_px = kNaN, largest4_px = kNaN;  ///< The same for P4: what the line leaves of the optics (its aberration), for the eye model's second stage.
};
/// Fits the gains and zeros by linear least squares, the x and y of each image sharing its gain; false when there are too few points or they don't separate.
[[nodiscard]] bool fit_turn_gains(const std::vector<Point>& u, const std::vector<Point>& p1, const std::vector<Point>& p4, TurnGains& out);

/// A reflection measured by its brightness above a level (DPI-SPEC 4).
using Spot = GlintSpot;  // P4 is measured as a glint is (glint_find.hpp)

struct P4Params {
  /// P4's level, in gray levels above the average of the smoothed pupil pixels it is searched in (find_p4 works the average out every frame): relative, so it
  /// follows the pupil's brightness when the light, the exposure or the gain change.
  double threshold = 20;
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
  std::vector<std::uint8_t> place;  ///< P4: each pixel's place (outside the pupil, inside, searched, left out).
  std::vector<int> stack;
  double level = kNaN;  ///< P4: the level find_p4 worked out for the frame (the mean of the searched pixels plus the threshold); NaN when there was no pupil to search.
};


/// Where P4 shows (DPI-SPEC 7), px, from P1, the pupil and where the eye's center of rotation
/// shows (each px), in an eye of shape `shape` with the lens `purkinje` gives: P4 − P1 turns on its sphere
/// (p4_p1_radius_mm) as the pupil turns on its own, and moves `against_p1` times P1's offset from where the
/// cornea's center shows, the other way. P1 says where the light is: no rig needed but the center,
/// and an error there moves P4 only about 0.16 times as much. NaN when the lens gives no P4.
[[nodiscard]] Point p4_predicted(Point p1, Point pupil, Point center, const EyeShape& shape, const Purkinje& purkinje);

/// P4 (DPI-SPEC 2, step 5): the brightest smoothed pixel inside `pupil` shrunk by the edge margin,
/// away from `p1` (ignored when NaN) and within search_radius of `predicted` (anywhere when NaN or
/// the radius is 0). P4's level is the mean of the smoothed image over the pixels searched
/// (the pupil shrunk by the edge margin, P1's disk left out) plus `threshold`. Its spot, the
/// pixels brighter than the level connected to it, must lie inside the pupil: one that reaches
/// outside it at all (the iris at the edge, a reflection half on the iris) is set aside and the
/// next brightest tried (up to three in all); so is, with a maximum diameter, a spot wider than it
/// (P3). The spot's position is the centroid of its brightness above the level on the image
/// resampled finer than its pixels. Failed when nothing searched is brighter than the level, or its
/// narrowest width is below min_diameter.
Spot find_p4(const EyeImage& image, const Ellipse& pupil, Point p1, const P4Params& p, Workspace& w,
             Point predicted = {});

}  // namespace oi::dpi
