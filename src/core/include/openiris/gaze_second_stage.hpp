// The second stage of the 3D eye model's gaze (PLUGINS-SPEC 8.5.3, D547): an optional ridge regression, per eye, on what
// the model leaves at the targets of a grid. The model stays fixed physics, fitted as well as it can be; this stage is a
// separate, labelled step after it: the model's own gaze goes in, a corrected gaze comes out, both are given
// (`oi/eye/model_angles` and `oi/eye/angles`), and the record keeps what was fitted and how well it held out. It does not
// find what the model is missing and says nothing about outside the targets' range, where it holds its edge value.
// An eye keeps the stage only if it beats the model's own gaze on the targets left out by `kKeepMargin`: otherwise that eye's gaze is the
// model's, and the record says why and keeps the numbers. Pure arithmetic over `regression.hpp`'s ridge, no tracker types: tested on its own.
#pragma once

#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace oi::second_stage {

/// The choice the setting makes: no stage, or a ridge on a linear or a quadratic map of the model's own gaze.
enum class Order { Off, Linear, Quadratic };

[[nodiscard]] Order order_of(const std::string& name);  ///< "off", "linear", "quadratic"; Off for anything else
[[nodiscard]] const char* order_name(Order order);

inline constexpr double kScaleDeg = 20.0;  ///< The gaze angles are divided by it before the ridge, so λ means the same on any grid
inline constexpr double kScaleMm = 1.0;    ///< The pupil's size (mm, from the calibration's median) likewise
/// The stage is kept for an eye only if its error on the targets left out is at most this much below the model's own (a tenth better): with nine
/// noisy targets the penalty chosen by leaving targets out can fit noise (D547), which the error on targets left out shows.
inline constexpr double kKeepMargin = 0.10;

/// One observation of a target: where the model's own gaze was, where the eye was asked to look, and the pupil's size.
/// A target gave one, or three (the pupil's size told them apart), which share its weight and are left out together.
struct Row {
  double model_h = 0, model_v = 0;    ///< The model's own gaze, deg (Fick, the head's axes)
  double target_h = 0, target_v = 0;  ///< Where this eye was asked to look, deg
  double pupil_mm = 0;                ///< The pupil's apparent diameter, mm; NaN: not measured
  double weight = 1.0;
  int target = 0;                     ///< Which target: the unit that is left out
};

/// One eye's stage, fitted: the map, what it was fitted on, and how well it did on the targets, left out and not.
struct Fit {
  Order order = Order::Off;
  bool fitted = false;   ///< A map was fitted and scored on the targets left out (False: too few targets, or nothing to fit)
  bool applied = false;  ///< ... and kept: it beat the model on the targets left out. Only then is it added to the gaze; else `why` says why
  std::string why;
  double lambda = 0;           ///< The ridge's penalty (on features over kScaleDeg and kScaleMm)
  bool lambda_given = false;   ///< Typed (the setting), not chosen by the targets left out
  bool uses_pupil = false;     ///< The pupil's size is a term (the run moved it); `pupil_reference_mm` is its zero
  double pupil_reference_mm = 0;
  double h_min = 0, h_max = 0, v_min = 0, v_max = 0;  ///< What the model's gaze covered at the targets: the map is held at its edge beyond
  double pupil_min = 0, pupil_max = 0;                ///< Likewise the pupil's size
  std::vector<double> coef_h, coef_v;                 ///< Per term (`terms()`), in features over kScaleDeg / kScaleMm
  int targets = 0;
  /// Per target (weighted over its observations): the model's own error, the stage's on the targets it was fitted on, and
  /// on the target left out (fitted on the others, λ chosen among them).
  struct Target {
    double target_h = 0, target_v = 0, model_h = 0, model_v = 0;  ///< The target and the model's gaze there (the target's observations' mean)
    double correction_h = 0, correction_v = 0;                    ///< What the stage adds there
    double model_deg = 0, fitted_deg = 0, held_out_deg = 0;
  };
  std::vector<Target> per_target;
  double model_rms = 0, fitted_rms = 0, held_out_rms = 0;  ///< Over the targets (each counting once), deg
  double max_correction_deg = 0;                           ///< Over the calibrated range (the pupil's too), the largest the stage adds
  bool large = false;                                      ///< ... and above the setting's limit

  /// The terms in order: "h", "v", then for a quadratic "h·v", "h²", "v²", then "pupil" when it is used.
  [[nodiscard]] std::vector<std::string> terms() const;
  /// What the stage adds to a gaze (deg) at the model's own (h, v) and the pupil's size (mm; NaN: its reference, no term of it); nothing
  /// when it was not applied. h, v and the size are held at what the targets covered: it never extrapolates, and never steps.
  void correction(double h, double v, double pupil_mm, double& dh, double& dv) const;

  [[nodiscard]] nlohmann::json to_json() const;
  /// False when the JSON isn't a stage's (or is one that was not fitted or not kept: its numbers are in the record, not used).
  static bool from_json(const nlohmann::json& j, Fit& out);
};

/// Fits the stage on `rows` (the model's own gaze at the targets, where the eye was asked to look): the ridge on the
/// residual, every term shrunk toward no correction (no free constant: a constant offset is the zero's and the drift
/// correction's), λ chosen by leaving each target out, and the whole choice scored the same way, nested. `lambda` 0:
/// chosen by the targets left out, else fixed. `pupil_reference_mm` finite: the pupil's size is a term (centered on it).
/// `large_deg`: the largest correction before it is said to be large. Not fitted (`why` says why) with too few targets; fitted and
/// scored but not applied when its error on the targets left out is not at least `kKeepMargin` below the model's own.
[[nodiscard]] Fit fit(const std::vector<Row>& rows, Order order, double lambda, double pupil_reference_mm, double large_deg);

}  // namespace oi::second_stage
