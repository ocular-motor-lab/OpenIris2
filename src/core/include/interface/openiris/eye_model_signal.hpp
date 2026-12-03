// A signal the 3D eye model computes gaze from (PLUGINS-SPEC 8.8.2): a plugin adds its inputs, its
// model and gaze from it; the eye model does the rest with it (placing by hand, one target, the grid,
// the globe, the head and the slip), the pupil placing the globe as always. A grid is one fit: the
// signal's numbers are shown by the eye (its cornea, its place, the camera) with parameters of the
// signal's own, beside the pupil and the glint.
//
//   class DpiSignal : public EyeModelSignal { ... };              // the plugin's
//   CalibrationRegistry::instance().add({"gaze", "eye_model", "...",                  // dpi.gaze.eye_model
//       [] { return make_eye_model_calibration(std::make_unique<DpiSignal>()); }});
#pragma once

#include <limits>
#include <memory>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "openiris/calibration.hpp"
#include "openiris/eye_model.hpp"
#include "openiris/eye_population.hpp"

namespace oi {

/// One target as the signal saw it: this eye's direction to it (what gaze should be there) and the
/// signal's numbers, each the median over the target's frames.
struct SignalObservation {
  double h = 0.0;  ///< deg, Fick, the subject's signs.
  double v = 0.0;
  std::vector<double> values;
};

/// The eye as a signal's model sees it: the eye (in the head's frame, through its camera), where the lights are (the same frame), and what the
/// glints seen are off where the lights taken put them (px; the fit's glint offset, 0 with the rig's lights).
struct SignalEye {
  const Eye3D& eye;
  const std::vector<Vec3>& lights;
  Point glint_offset{0.0, 0.0};
};

/// A parameter a signal adds to the eye model's joint fit (PLUGINS-SPEC 8.5.3's priors): where it starts, its prior's mean and width (0 holds it where
/// it starts, infinity leaves it to the data), the step of its derivative and its bounds, in its own units.
struct SignalParameter {
  std::string name;
  double value = 0.0, mean = 0.0, width = 0.0, step = 1e-3;
  double lo = -std::numeric_limits<double>::infinity(), hi = std::numeric_limits<double>::infinity();
};

class EyeModelSignal {
 public:
  virtual ~EyeModelSignal() = default;
  /// Describes the calibration (in place of the eye model's) and declares the signal's inputs; the
  /// eye model's own (the pupil, required) are already declared.
  virtual void declare(Declarations& d) = 0;
  /// The signal's numbers on a sample for eye `eye` (0 left, 1 right). False when it isn't there:
  /// no gaze on that frame.
  virtual bool read(const SampleBlock& s, int eye, std::vector<double>& values) const = 0;
  /// Its parameters in a grid's joint fit, for a subject of `population`: what its model of the numbers (`predict`) needs beyond the eye
  /// (the optics P4 comes from, say), each with the prior the population gives it.
  [[nodiscard]] virtual std::vector<SignalParameter> parameters(const EyePopulation& population) const {
    (void)population;
    return {};
  }
  /// How well it measures, px: the weight of its numbers' residuals in the joint fit, and of the glint's (the eye model's own, P1 to a signal that reads it).
  [[nodiscard]] virtual double noise_px() const { return 0.0; }
  /// Where its numbers show with the fit's eye (the head's frame, through its camera) when the pupil's axis is `axis` and its parameters
  /// are `parameters`: `values` as `read()` gives them, NaN for those the eye model has already (the glint), `sigma` the spread of each
  /// (px), the measurement's and what the model leaves. False when the eye can't show them (the fit steps back).
  virtual bool predict(const EyePopulation& population, const Eye3D& eye, const Vec3& axis, const std::vector<double>& parameters,
                       std::vector<double>& values, std::vector<double>& sigma) const {
    (void)population;
    (void)eye;
    (void)axis;
    (void)parameters;
    values.clear();
    sigma.clear();
    return false;
  }
  /// Its part of the eye's model after a grid's joint fit, written to `values` (kept under the eye's `signal`): from the fitted eye and its fitted
  /// `parameters`, and what each target showed (`obs`, with this eye's direction to it), so what the model leaves at the targets is said.
  /// False: not fitted (`message` says why).
  virtual bool settle(const EyePopulation& population, const SignalEye& eye, const std::vector<double>& parameters,
                      const std::vector<SignalObservation>& obs, nlohmann::json& values, std::string& message) const {
    (void)population;
    (void)eye;
    (void)parameters;
    (void)obs;
    (void)values;
    message = "this signal has no model of its own";
    return false;
  }
  /// Its part of the eye's model with one target or by hand ("one_point", "by_hand"): re-placed, from the procedure's observations (by hand: one, the
  /// frame placed on, its direction from the pupil) with the eye as the model has it. `previous`: its values in the eye model in effect (null when
  /// none: an average eye, `population`'s kind of eye, whose cornea and lens a signal made of the eye's optics (P4) starts from). False: not
  /// placed (`message` says why).
  virtual bool fit(const std::string& procedure, const std::vector<SignalObservation>& obs, const SignalEye& eye, const EyePopulation& population,
                   const nlohmann::json& previous, nlohmann::json& values, std::string& message) const = 0;
  /// Gaze from its numbers with its fitted values, the eye where its globe is on this frame. False: not measured.
  virtual bool gaze(const std::vector<double>& signal, const SignalEye& eye, const nlohmann::json& values, double& h, double& v) const = 0;
  /// Its points in the eye's image for people to watch while it calibrates (Calibration::
  /// signal_points): their names, the first what gaze is from ("P4 − P1"); the eye model adds the
  /// pupil after them. None: the pupil only.
  [[nodiscard]] virtual std::vector<std::string> point_names() const { return {}; }
  /// Those points from its numbers (read()): two numbers each in `xy`, in point_names()' order.
  virtual void points(const std::vector<double>& signal, std::vector<double>& xy) const {
    (void)signal;
    xy.clear();
  }
  /// Where its numbers put the eye's center in the image, for an eye of shape `shape` (the one the
  /// fit gives), as the plugin's own eye-center step gives oi/eye/center (which the slip estimator uses when a step gives it): what a fit keeps as where
  /// it saw the center (center_seen_px), so the slip compares like with like. False: the eye model's
  /// own (the pupil and the first glint, as oi.head.slip works it out). `population`: the subject's kind of eye.
  virtual bool center(const std::vector<double>& signal, const EyeShape& shape, const EyePopulation& population, Point& c) const {
    (void)signal;
    (void)shape;
    (void)population;
    (void)c;
    return false;
  }
};

/// The 3D eye model computing gaze from `signal`, as a calibration (its ID and its settings' address are the ones its
/// registration gives it), giving oi/eye/model.
[[nodiscard]] CalibrationPtr make_eye_model_calibration(std::unique_ptr<EyeModelSignal> signal);

}  // namespace oi
