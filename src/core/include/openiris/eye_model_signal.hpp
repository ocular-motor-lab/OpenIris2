// A signal the 3D eye model computes gaze from (PLUGINS-SPEC 8.8.2): a plugin adds its inputs, its
// fit and gaze from it; the eye model does the rest with it (placing by hand, one target, the grid,
// the globe, the head and the slip), the pupil placing the globe as always.
//
//   class DpiSignal : public EyeModelSignal { ... };              // the plugin's
//   CalibrationRegistry::instance().add({"gaze", "model_fit", "...",                  // dpi.gaze.model_fit
//       [] { return make_eye_model_calibration(std::make_unique<DpiSignal>()); }});
#pragma once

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

class EyeModelSignal {
 public:
  virtual ~EyeModelSignal() = default;
  /// Describes the calibration (in place of the eye model's) and declares the signal's inputs; the
  /// eye model's own (the pupil, required) are already declared.
  virtual void declare(Declarations& d) = 0;
  /// The signal's numbers on a sample for eye `eye` (0 left, 1 right). False when it isn't there:
  /// no gaze on that frame.
  virtual bool read(const SampleBlock& s, int eye, std::vector<double>& values) const = 0;
  /// Its part of the eye's model, written to `values` (kept under the eye's `signal`): from the
  /// procedure's observations ("by_hand": one, the frame placed on, its direction from the pupil;
  /// "one_point"; "grid"), with the eye's geometry the pupil fit gave (the camera's direction and
  /// roll, kappa) and the pixel size. `previous`: its values in the eye model in effect (null when
  /// none), which one target re-places rather than fits again. `population`: the subject's kind of eye,
  /// whose cornea and lens a signal made of the eye's optics (P4) starts from. False: not fitted
  /// (`message` says why).
  virtual bool fit(const std::string& procedure, const std::vector<SignalObservation>& obs, const EyeGeometry& eye,
                   double mm_per_px, const EyePopulation& population, const nlohmann::json& previous, nlohmann::json& values,
                   std::string& message) const = 0;
  /// Gaze from its numbers with its fitted values and the eye's geometry; `shift`: how far the slip
  /// has moved the globe in the image (px). False: not measured.
  virtual bool gaze(const std::vector<double>& signal, const EyeGeometry& eye, double mm_per_px,
                    const nlohmann::json& values, Point shift, double& h, double& v) const = 0;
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
/// registration gives it), giving oi/model/eye.
[[nodiscard]] CalibrationPtr make_eye_model_calibration(std::unique_ptr<EyeModelSignal> signal);

}  // namespace oi
