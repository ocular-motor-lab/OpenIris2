// The lights' glints found together (PLUGINS-SPEC 8.5.3; the PI, 2026-11-25: "search for all of them at once as we can have a prior for their arrangement not only
// their location", "for gaze tracking for now, the center of the pattern is what matters", and, of DPI's P1, "if there is only one light, that is the center of
// the one reflection"). The eye model predicts where each light's reflection shows on the cornea; the spots found in the image are laid on that arrangement: which
// spot is which light's, and how far the whole pattern is from where the model has it (a head that moved since, an eye unlike the model, one shift for every
// light). A spot that does not fit the arrangement is left out; a light with none has no glint; the center of the pattern is the mean of the glints matched.
#pragma once

#include <array>
#include <cmath>
#include <numbers>
#include <span>

#include "openiris/outputs.hpp"
#include "openiris/output_types.hpp"
#include "openiris/measures.hpp"

namespace oi {

/// A spot found in the image, and how much light it has.
struct PatternSpot {
  Point at{kNaN, kNaN};  ///< px
  double light = 0.0;    ///< The brightness above the floor, summed over the spot: what tells a light's reflection from a faint one.
  double size = kNaN;    ///< Equivalent diameter, px (NaN: not given): a speck beside a glint is much smaller than it.
};

struct PatternMatch {
  /// Per light (the order of the predictions): the spot it is matched to (an index into the spots given), -1: none.
  std::array<int, kMaxLights> spot_of_light{};
  int matched = 0;           ///< How many lights have a spot.
  Point shift{0.0, 0.0};     ///< px: where the pattern is from where the model has it, as fitted (zero when it did not move).
  Point center{kNaN, kNaN};  ///< The mean of the matched spots; NaN when none.
  double cost = 0.0;         ///< px²: what the match left over (the spots' distances from the pattern, the lights without a spot at the gate's size, the shift).
  int asked = 0;             ///< How many lights the model had a place for.
  int strong = 0;            ///< How many of the matched spots are strong: a tenth of the brightest spot's light or more.
  double score = 0.0;        ///< What the match won: the strong spots, a quarter for each weaker one's share, less what the shift and the spots' distances from their places took.
  PatternMatch() { spot_of_light.fill(-1); }
};

/// Lays the arrangement `predicted` (one place per light; a NaN place: the model has none for that light) on `spots`. `gate_px` is the search size: a light's spot is
/// within it of where the model has the light (one light alone: the nearest such spot), or the whole pattern is shifted, up to three gates on the word of two lights,
/// and each light's spot is then within a quarter of it of its shifted place. The shift is a prior-weighted fit (`shift_weight`). Each light takes at most one spot
/// and each spot serves at most one light. A spot is strong with a tenth of the brightest spot's light; specks and flecks are not, and no match rests on them: one
/// light alone needs a strong spot within the gate, several lights need a strong spot, and a pattern shifted by more than a quarter of the gate needs two (a shift
/// that two lights agree on is evidence, one that a single glint and a speck agree on is clutter's). Of the ways to lay it the one with the most strong spots wins,
/// the least shift and the closest fit among equals, and a long shift or a loose fit can outweigh a strong spot (the score). Returns no match (`matched` 0) when none
/// rests on a strong spot. At most kMaxLights lights.
[[nodiscard]] PatternMatch match_pattern(std::span<const Point> predicted, std::span<const PatternSpot> spots, double gate_px, double shift_weight = 1.0);

/// The radius of a glint's reflection, px, from its `size` (its area, px², oi/glints): √(area / π), a disk's. 0 when it isn't known. What a mask round the glint is made from.
[[nodiscard]] inline double glint_radius(double area) { return std::isfinite(area) && area > 0 ? std::sqrt(area / std::numbers::pi) : 0.0; }

/// The first glint of an eye, for a step that wants one: the first slot that has one. The slots aren't packed: with the lights known, slot k is light k and a light
/// whose glint wasn't found leaves its slot NaN, so the first with a glint may be a later light's; with no light known, the slots are the bright spots by nearness
/// to the pupil and this is the nearest. NaN without a glint.
[[nodiscard]] inline Point first_glint(const out::Glints& g) {
  for (int k = 0; k < g.glints.count; ++k) {
    const Point& at = g.glints.items[static_cast<std::size_t>(k)].position;
    if (std::isfinite(at.x) && std::isfinite(at.y)) return at;
  }
  return {kNaN, kNaN};
}

/// The center of an eye's glints' pattern, for a step that wants one point: the mean of the positions of the glints found. With the lights known (the model's
/// arrangement laid on the spots) they are the lights' own; with one light, the center of its one reflection (the PI, 2026-11-25: "if there is only one light, that
/// is the center of the one reflection"); with no light known and one glint (`max_count` 1, as the P4 profiles set it) that glint. NaN without a glint. The mean of the
/// glints' image positions is not the reflection of a light at the lights' mean position: the glint is a nonlinear function of the light's place, and the two differ
/// by a fraction of a pixel to a few as the lights spread and the eye turns, so what predicts it (the eye model) must average the same lights' glints: the slots'
/// numbers say which.
[[nodiscard]] inline Point glints_center(const out::Glints& g) {
  double sx = 0, sy = 0;
  int n = 0;
  for (int k = 0; k < g.glints.count; ++k) {
    const Point& at = g.glints.items[static_cast<std::size_t>(k)].position;
    if (!std::isfinite(at.x) || !std::isfinite(at.y)) continue;
    sx += at.x;
    sy += at.y;
    ++n;
  }
  return n > 0 ? Point{sx / n, sy / n} : Point{kNaN, kNaN};
}

}  // namespace oi
