// The subject's fixations in a stretch of a file, for a calibration whose targets weren't recorded
// (PLUGINS-SPEC 8.8.3): the frames' rough gaze (the calibration's, from its model in effect or its
// default) split into fixations by their dispersion, the fixations grouped into one cluster per
// target, and the clusters matched to a grid's targets to suggest where each was. The person types
// in (or accepts) each target's angles; the grid's fit does the rest. Pure arithmetic, no tracker
// types: tested on its own.
#pragma once

#include <cstddef>
#include <optional>
#include <vector>

#include "openiris/calibration.hpp"

namespace oi {

/// One frame's rough gaze: when (s, the file's time) and where (Fick angles, deg; NaN: no gaze on
/// that frame, a blink or the pupil lost).
struct GazePoint {
  double t = kNaN;
  double h = kNaN;
  double v = kNaN;
};

struct FixationSettings {
  /// How far a fixation's frames are from its center, at most, deg; more when the gaze is noisier
  /// (fixation_spread()).
  double spread_deg = 1.0;
  /// The gaze beyond the spread this long (s, and at least two frames) ends a fixation: a saccade,
  /// not one noisy frame.
  double leave_seconds = 0.02;
  /// The shortest fixation, s.
  double min_seconds = 0.15;
  /// Frames further apart than this (s) end a fixation: frames lost, or not measured between them.
  double max_gap_seconds = 0.1;
  /// Fixations whose centers are closer than this (deg) are on one target.
  double radius_deg = 2.0;
  /// A cluster held for less than this altogether (s) is offered discarded.
  double short_seconds = 0.3;
};

/// A fixation: points `first` to `last` (inclusive), and where the gaze was (their mean).
struct Fixation {
  std::size_t first = 0;
  std::size_t last = 0;
  double h = kNaN;
  double v = kNaN;
  double start = kNaN;  ///< s: its first point's time
  double end = kNaN;    ///< s: its last point's
};

/// The fixations on one target.
struct FixationCluster {
  double h = kNaN;   ///< Where the rough gaze was: its fixations' centers weighted by how long each lasted.
  double v = kNaN;
  double seconds = 0;  ///< Its fixations' lengths added.
  double start = kNaN;  ///< When its first fixation began, s.
  std::vector<std::size_t> fixations;  ///< Indices into the fixations, in time order.
  bool keep = true;    ///< False: offered discarded (shorter than FixationSettings::short_seconds).
};

/// How far a fixation's frames may be from its center (deg): spread_deg, or 3.5 times the gaze's
/// noise (from the median step between consecutive frames) when that's more.
double fixation_spread(const std::vector<GazePoint>& points, const FixationSettings& settings);

/// The fixations in `points` (in time order): from a frame, each following frame within the spread
/// (fixation_spread()) of the center so far joins it; a frame beyond is passed over, and the gaze
/// staying beyond for leave_seconds ends it, as does a frame without gaze or a gap longer than
/// max_gap_seconds. One lasting at least min_seconds is a fixation; the next starts where the gaze
/// left. In time order. (A dispersion window, I-DT, grows with the frames as noise spreads them:
/// long fixations at a high rate broke apart.)
std::vector<Fixation> find_fixations(const std::vector<GazePoint>& points, const FixationSettings& settings);

/// The fixations grouped by target: the two closest clusters merged while their centers are closer
/// than radius_deg. In the order their first fixation began (the order the targets were shown).
std::vector<FixationCluster> cluster_fixations(const std::vector<Fixation>& fixations, const FixationSettings& settings);

/// The clusters matched to targets: each cluster's target, or none. The rough gaze is about right
/// in its directions and roughly in its gain, but its zero may be anywhere: the clusters are moved
/// and scaled (0.5 to 2 times) together onto the targets, one cluster per target, a cluster further
/// than half the closest two targets' distance from any left without one. The matching that places
/// the most fixation time wins; then the closest.
struct TargetMatch {
  std::vector<std::optional<Target>> targets;  ///< Per cluster.
  /// How far the clusters spread against the targets (1: as far): far from 1, the targets' amplitude
  /// isn't the one shown, or the rough gaze's gain is off. NaN: nothing matched.
  double scale = kNaN;
};
TargetMatch match_targets(const std::vector<FixationCluster>& clusters, const std::vector<Target>& targets);

}  // namespace oi
