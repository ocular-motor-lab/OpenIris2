// An estimate of a gaze calibration's error on frames it was not fitted on (PLUGINS-SPEC 8.8.6, D568): the whole calibration refitted on
// some of a run's targets and scored on the rest, for every gaze calibration by one mechanism, with no code of its own in any of them.
//
//   - A run of one pass (the grid shown once): each target left out in turn, with every look at it (the center is looked at twice),
//     fitted on the others, and scored on the target. A target outside the others' places (a corner of a 3 × 3 grid) is scored by
//     extrapolation, so the estimate reads high there; each such target says so (`extrapolated`).
//   - A run of several passes (ProcedureInfo::repeats): each pass left out in turn, fitted on the others, scored on the pass: a new
//     look at every place calibrated. With two passes it is the split-half, each way round.
//
// A target's error is the angle between the target's direction for that eye and the gaze the left-out fit gives for the median of the
// frames collected there: the calibration's accuracy, not the scatter of single frames. Each target counts once in the totals. The
// refit is the calibration's own fit() on the subset, so the 3D eye model's second stage (its keep rule) and a regression's smoothing
// are chosen again inside it. Not estimated, with the reason: one target, no targets, or a fit that cannot be made without a target.
#pragma once

#include <array>
#include <mutex>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "openiris/calibration.hpp"

namespace oi {

struct ErrorEstimate {
  /// Whose gaze: each eye's angles (`left`, `right`), or both eyes' together (`both`, a calibration fitted on both at once).
  static constexpr int kLeft = 0, kRight = 1, kBoth = 2, kKeys = 3;
  static constexpr const char* kKeyNames[kKeys] = {"left", "right", "both"};

  bool estimated = false;
  /// "leave_one_pass_out" or "leave_one_target_out"; empty when not estimated.
  std::string method;
  /// Not estimated: why, for people ("one target"). A partial one (some fits could not be made) says so in `note`.
  std::string why, note;
  int passes = 1;  ///< Passes of the grid the run showed.
  int folds = 0;   ///< Refits made.

  struct Place {
    Target at;                    ///< Where the target was, from the point between the eyes (h, v, deg).
    bool extrapolated = false;    ///< Outside the others' places: scored by extrapolation (leave one target out only).
    std::array<double, kKeys> error_deg{kNaN, kNaN, kNaN};  ///< NaN: not scored for that key.
  };
  std::vector<Place> places;

  struct Total {
    double rms_deg = kNaN, max_deg = kNaN;  ///< Over the places, each counting once.
    int targets = 0;                        ///< How many places were scored.
  };
  std::array<Total, kKeys> total;

  /// Per pass left out (several passes only): its error over the places, per key.
  struct Pass {
    int pass = 0;
    std::array<double, kKeys> rms_deg{kNaN, kNaN, kNaN};
  };
  std::vector<Pass> per_pass;

  /// The largest of the keys' RMS: the headline.
  [[nodiscard]] double headline_deg() const;
  /// In words, for people: "estimated error 0.42° left, 0.38° right (largest 0.91°), leaving each target out in turn; ...".
  [[nodiscard]] std::string summary() const;
  /// In words: how it was made and how to read it ("left out each target in turn: the 4 corners are extrapolated, so it reads high").
  [[nodiscard]] std::string label() const;
  /// For `quality.estimate` of the model, `calibration.status`'s result and a refit's answer; always an object that says `estimated` and,
  /// when it was not, `why`.
  [[nodiscard]] nlohmann::json to_json() const;
};

/// Estimates the error of `calibration`'s `procedure` from the samples the run collected (each with its eyes' own directions to the
/// target, place_eye_targets(), and its pass). `models`: the models in effect before the run, what the fit read. `apply_lock`: held
/// around each apply() when the calibration is also running live (the core's), none for an instance of its own (a refit). Off the live
/// thread: it fits once per target (or pass) and applies the calibration to every frame left out once.
[[nodiscard]] ErrorEstimate estimate_error(Calibration& calibration, const std::string& procedure, const std::vector<TaggedSample>& samples,
                                           ModelStore& models, const SettingsSnapshot& settings, std::mutex* apply_lock = nullptr);

/// Puts `estimate` in the quality of the first of `models`, the calibration's own (the eye model before the head model), as `estimate`. A
/// model that has none of its own to give (one target, which corrects a model) keeps `previous`'s, the model it corrects, when it has one.
void attach_estimate(std::vector<Model>& models, const ErrorEstimate& estimate, const Model* previous = nullptr);

}  // namespace oi
