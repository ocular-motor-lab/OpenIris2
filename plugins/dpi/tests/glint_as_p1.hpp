// The tests' view of P1 as the core's glint detector finds it (glint_find.hpp): the helper the plugin's own P1 stage had, kept for the scene tests (what the first glint is
// on a rendered or drawn eye) after P1 became the core's one glint detector (the PI, 2026-11-25).
#pragma once

#include <cmath>
#include <vector>

#include "openiris/glint_find.hpp"
#include "openiris/glint_pattern.hpp"
#include "dpi.hpp"

namespace oi::dpi {

struct P1Params {
  double threshold = 245;      ///< Gray level; brighter can be P1.
  double search_radius = 200;  ///< px around the rough pupil center.
  double roi_radius = 40;      ///< Half-width of the square where P1 is measured, px.
  double min_diameter = 5;
  double max_diameter = 40;
  int blur = 2;
  /// Lights: round where the light puts P1 (`predicted`), the nearest region with a quarter of the most light there (the largest without a prediction). Largest: the region with the most
  /// light, round `around`. All: the centroid of every region, as Ryan's plugin does.
  enum class Rough : std::uint8_t { Lights, Largest, All };
  Rough rough = Rough::Lights;
  double predicted_radius = 100;  ///< px: P1 is searched this close to where the light puts it (Lights).
};

/// The first glint, as the glint stage finds it with one light: `around` the rough pupil (NaN: the eye's whole region), or round `predicted`.
inline GlintSpot find_p1(const EyeImage& image, Point around, const P1Params& p, Workspace&, Point predicted = {}) {
  static GlintFinder finder;  // the tests are one thread
  using Rough = P1Params::Rough;
  GlintFindParams f;
  f.threshold = p.threshold;
  f.roi_radius = p.roi_radius;
  f.min_diameter = p.min_diameter;
  f.max_diameter = p.max_diameter;
  f.blur = p.blur;
  const bool near_light = p.rough == Rough::Lights && std::isfinite(predicted.x) && std::isfinite(predicted.y);
  const Rough rule = p.rough == Rough::Lights && !near_light ? Rough::Largest : p.rough;
  const Point c0 = near_light ? predicted : around;
  const bool circle = std::isfinite(c0.x) && std::isfinite(c0.y);
  const std::vector<GlintRegion> regions = finder.find(image, circle ? std::span<const Point>(&c0, 1) : std::span<const Point>(), circle ? (near_light ? p.predicted_radius : p.search_radius) : kNaN, f);
  GlintSpot failed;
  failed.status = Status::Failed;
  if (regions.empty()) return failed;
  if (rule == Rough::All) {
    std::vector<int> labels;
    double sx = 0, sy = 0;
    for (const GlintRegion& r : regions) {
      labels.push_back(r.label);
      sx += r.at.x;
      sy += r.at.y;
    }
    return finder.measure(image, labels, {sx / static_cast<double>(regions.size()), sy / static_cast<double>(regions.size())}, f);
  }
  const int i = choose_glint(regions, near_light ? predicted : Point{kNaN, kNaN}, rule == Rough::Largest ? GlintPick::Largest : GlintPick::Nearest);
  if (i < 0) return failed;
  const int label[1] = {regions[static_cast<std::size_t>(i)].label};
  return finder.measure(image, label, regions[static_cast<std::size_t>(i)].at, f);
}

}  // namespace oi::dpi
