// What the gaze calibrations by regression share (PLUGINS-SPEC 8.6): gaze.pupil and gaze.embedding
// (calibration_regression.cpp), gaze.dpi (plugins/dpi). Each is a thin subclass: its inputs are
// fixed and typed, declared in declare_inputs() with require<…>() and can_use<…>() and read in
// read(). This base does the rest with the regression library (regression.hpp): the targets, one
// target (an average eye's map before a grid, the drift after one: PLUGINS-SPEC 8.8), the fit
// (ridge, order and λ chosen by left-out targets), the declared invariance to a shift of the eye
// image, fallback fits for missing optional inputs, the weights, the model and its provenance, and
// apply(), which allocates nothing.
//
// A new combination of inputs is a new subclass.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <string>
#include <vector>

#include "openiris/calibration.hpp"
#include "openiris/eye_model.hpp"
#include "openiris/outputs.hpp"
#include "openiris/regression.hpp"

namespace oi {

/// What a regression calibration fits, and its defaults.
struct GazeRegressionSetup {
  struct Input {
    std::string name;              ///< "pupil", "glint": in the model and its messages.
    const OutputDef* def = nullptr;  ///< The output it comes from (the model records its hash).
    bool optional = false;         ///< Fallback fits are made without it; read when it's there.
    bool position = false;         ///< x, y in the eye image: shifts with the image (the invariance).
  };
  std::string model_id;            ///< "oi/model/gaze_pupil"
  std::vector<Input> inputs;       ///< In the order read() numbers them.
  bool binocular = false;          ///< One fit for both eyes (frame-scope inputs), else one per eye.
  RegressionOptions options;       ///< What's tried; the settings narrow it.
  bool order_setting = true;       ///< Offer a choice of order (false: options.orders as given).
  double lambda = 0;               ///< The penalty's default (0: chosen by left-out targets).
  int targets = 9;                 ///< 9 (3 x 3), 13 (3 x 3 and 4 between) or 25 (5 x 5).
  double amplitude = 10;           ///< deg, the outer targets.
  double settle = 0.6;             ///< s, before collecting at a target.
  double collect = 0.8;            ///< s, collected per target.
  double invariance_mm = 0;        ///< Default range of the declared invariance (0: none, no setting).
  /// Before a grid, one target sets an average eye's linear map (PLUGINS-SPEC 8.8): input 0 (a
  /// position, x and y px) turning on a sphere of this radius around the eye's center, seen from
  /// the view's camera at its pixel size. 0: no default, a grid first (a network's numbers).
  double average_radius_mm = 0;
};

class GazeRegression : public CalibrationPlugin {
 public:
  explicit GazeRegression(GazeRegressionSetup setup);

  void declare(Declarations& d) final;
  [[nodiscard]] std::vector<ProcedureInfo> procedures(const SettingsSnapshot& s) const final;
  FitResult fit(const std::string& procedure, const std::vector<TaggedSample>& samples, const ModelStore& models,
                const SettingsSnapshot& s) final;
  void apply(SampleBlock& s, const ModelStore& models, const SettingsSnapshot& settings) final;

 protected:
  /// describe(), and the inputs in setup's order: require<…>() or can_use<…>() (optional ones).
  virtual void declare_inputs(Declarations& d) = 0;
  /// Input k for an eye (group 0 left, 1 right) or both (2): appends its numbers to `x`, multiplies
  /// `quality` by its own, and is false when it isn't there or isn't good. No allocation once `x`
  /// has room (the base reserves it).
  virtual bool read(const SampleBlock& s, int group, int k, std::vector<double>& x, double& quality) const = 0;

  /// For read(): the view that films an eye this frame, or -1.
  static int tracked_view(const SampleBlock& s, int eye);
  /// For read(): whether an output's slot is good; multiplies `quality` by its own, if it has one.
  template <OutputType T>
  static bool good(const Output<T>& o, double& quality) {
    if (!o.good()) return false;
    if (!std::isnan(o.header->quality)) quality *= std::clamp(static_cast<double>(o.header->quality), 0.0, 1.0);
    return true;
  }

 private:
  struct Variant {
    std::vector<int> inputs;  ///< Indices into setup's inputs.
    std::vector<int> sizes;   ///< Numbers per input.
    RegressionFit fit;
  };
  struct Decoded {
    std::vector<Variant> variants;  ///< The full fit first.
    std::array<double, 2> offset{0, 0};
  };
  bool average_ = false;                      // the model is an average eye's map (no grid)
  double range_h_ = kNaN, range_v_ = kNaN;    // the grid's outermost targets, deg

  [[nodiscard]] std::vector<int> groups() const;
  [[nodiscard]] RegressionOptions options(const SettingsSnapshot& s) const;
  [[nodiscard]] std::vector<RegressionRow> rows_for(const std::vector<TaggedSample>& samples, int group,
                                                    const std::vector<int>& set, bool by_quality, double r_px,
                                                    std::vector<int>& sizes) const;
  [[nodiscard]] nlohmann::json inputs_json(const SampleLayout& layout, const std::vector<int>& used) const;
  void decode(const std::shared_ptr<const Model>& model);
  void write(SampleBlock& s, int group, Status status, double h, double v, double quality, double distance,
             Label basis = kNoLabel);
  /// One target: the drift after a grid (re-zeroes the fitted map, and records how far off it was),
  /// or an average eye's map (average_map()) before one.
  FitResult one_target(const std::vector<TaggedSample>& samples, const ModelStore& models, const SettingsSnapshot& s);
  FitResult average_map(const std::vector<TaggedSample>& samples, const SettingsSnapshot& s);

  GazeRegressionSetup setup_;
  Param<std::string> order_, targets_, weighting_;
  Param<double> lambda_, amplitude_, settle_, collect_, invariance_, distance_;
  std::string amplitude_path_;
  ViewGeometry geo_;  // the pixel size at the eye and the camera's place: the view's
  In<out::IrisSize> iris_;
  Out<out::GazeAngles> angles_;
  Out<out::GazeScreenPoint> screen_;
  Out<out::GazeConjugateAngles> both_angles_;
  Out<out::GazeConjugateScreenPoint> both_screen_;
  // Per eye: both eyes together and the vergence from them (PLUGINS-SPEC 20), this frame's eyes.
  BothEyesGaze both_eyes_;
  std::array<BothEyesGaze::EyeGaze, kEyeCount> eyes_now_{};
  std::shared_ptr<const Model> decoded_;
  bool valid_ = false;
  std::array<Decoded, 3> decoded_groups_{};
  std::vector<std::vector<double>> values_;
  std::vector<double> x_, work_;
};

}  // namespace oi
