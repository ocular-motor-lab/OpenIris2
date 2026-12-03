// What the gaze calibrations by regression share (PLUGINS-SPEC 8.6): oi.gaze.regression and webcam.gaze.embedding
// (calibration_regression.cpp). Each is a thin subclass: its inputs are
// fixed and typed, declared in declare_inputs() with require<…>() and can_use<…>() and read in
// read(). This base does the rest with the regression library (regression.hpp): the targets, one
// target (an average eye's map before a grid, the drift after one: PLUGINS-SPEC 8.8), the fit
// (ridge, linear unless more terms are asked for, λ chosen by left-out targets), the rule that a
// common shift of the eye image's points isn't gaze (a penalty in the fit, PLUGINS-SPEC 8.10),
// fallback fits for missing optional inputs, the weights, the model and its provenance, and apply(),
// which allocates nothing.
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
    bool position = false;         ///< x, y in the eye image: shifts with the image (the shift rule).
  };
  const OutputDef* model = nullptr;  ///< The model it fits: &out::GazeRegressionModel::def()
  std::vector<Input> inputs;       ///< In the order read() numbers them.
  bool binocular = false;          ///< One fit for both eyes (frame-scope inputs), else one per eye.
  RegressionOptions options;       ///< What's tried; the settings narrow it.
  bool terms_setting = true;       ///< Offer quadratic, cubic and interaction terms (false: options.terms as given).
  double lambda = 0;               ///< The penalty's default (0: chosen by left-out targets).
  int targets = 9;                 ///< 9 (3 x 3) or 13 (the 9 and one in the middle of each quadrant).
  double amplitude = 10;           ///< deg, the outer targets.
  double settle = 0.6;             ///< s, before collecting at a target.
  double collect = 0.8;            ///< s, collected per target.
  /// The shift rule's default range (PLUGINS-SPEC 8.10, decision 12): a shift of all the eye
  /// image's points together by up to this much isn't gaze. 0: no rule, and no setting (inputs that
  /// aren't points in an image, such as a network's numbers).
  double invariance_mm = 0;
  /// Before a grid, one target sets an average eye's linear map (PLUGINS-SPEC 8.8): a point turning
  /// on a sphere of this radius around the eye's center, seen from the view's camera at its pixel
  /// size. 0: no default, a grid first (a network's numbers).
  double average_radius_mm = 0;
  /// That point, from the position inputs: each input's weight (input 0 alone by default; DPI's is
  /// P4 − P1: {−1, +1}).
  std::vector<double> average_weights{1.0};
  /// Offers "Calibrate on the reference tracker" (OMLAB-SPEC 5.1): fitted to another tracker's gaze
  /// given with the frames (oi/eye/reference), every frame a target, instead of to targets.
  bool teachable = false;
};

class GazeRegression : public Calibration {
 public:
  explicit GazeRegression(GazeRegressionSetup setup);

  void declare(Declarations& d) final;
  [[nodiscard]] std::vector<ProcedureInfo> procedures(const SettingsSnapshot& s) const final;
  FitResult fit(const std::string& procedure, const std::vector<TaggedSample>& samples, const Models& models,
                const SettingsSnapshot& s) final;
  void apply(SampleBlock& s, const Models& models, const SettingsSnapshot& settings) final;

 protected:
  /// describe(), and the inputs in setup's order: require<…>() or can_use<…>() (optional ones).
  virtual void declare_inputs(Declarations& d) = 0;
  /// What this calibration promises (docs/interfaces.md), called when everything is declared: its component's mark and
  /// its procedures' (Declarations::mark, mark_procedure). Nothing by default: a mark is each calibration's own, never
  /// this class's, which several register.
  virtual void declare_promise(Declarations& d) { (void)d; }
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
  /// A model decoded (per group: its fits and its offset).
  struct Decoding {
    std::array<Decoded, 3> groups{};
    std::size_t max_values = 0;  ///< The most numbers one of its fits takes.
    bool valid = false;          ///< Some group has a fit to apply.
    std::string problem;         ///< Why it isn't applied, when it isn't; none when it is, or there is no model.
  };

  [[nodiscard]] std::vector<int> groups() const;
  [[nodiscard]] RegressionOptions options(const SettingsSnapshot& s) const;
  [[nodiscard]] std::vector<RegressionRow> rows_for(const std::vector<TaggedSample>& samples, int group,
                                                    const std::vector<int>& set, bool by_quality,
                                                    std::vector<int>& sizes) const;
  /// The shift rule's shifts for a set of inputs: all its position inputs moved together by ±r px,
  /// in x, y and both; none with fewer than two.
  [[nodiscard]] std::vector<std::vector<double>> shifts_for(const std::vector<int>& set, const std::vector<int>& sizes,
                                                            double r_px) const;
  [[nodiscard]] nlohmann::json inputs_json(const SampleLayout& layout, const std::vector<int>& used) const;
  /// A model's fits and offsets, decoded: it touches nothing of the object, so a fit can hold a decode of its own (fit() and apply()
  /// run on different threads: see decoded_).
  [[nodiscard]] Decoding decode(const Model* model) const;
  /// apply()'s: decodes the model that came into effect and keeps it (decoded_), with the buffers apply() works in.
  void keep(const std::shared_ptr<const Model>& model);
  void write(SampleBlock& s, int group, Status status, double h, double v, double quality);
  /// One target: the drift after a grid (re-zeroes the fitted map, and records how far off it was),
  /// or an average eye's map (average_map()) before one.
  FitResult one_target(const std::vector<TaggedSample>& samples, const Models& models, const SettingsSnapshot& s);
  FitResult average_map(const std::vector<TaggedSample>& samples, const Models& models, const SettingsSnapshot& s);
  /// Taught by the reference tracker (OMLAB-SPEC 5.1): every frame collected, its target the
  /// reference's gaze, frames with the head turned away or the reference's eyes moving left out;
  /// the left-out error by fifths of the file, frame by frame.
  FitResult teach(const std::vector<TaggedSample>& samples, const SettingsSnapshot& s);
  In<out::EyeReference> reference_;
  In<out::HeadCameraPose> head_;
  Param<double> teach_head_, teach_speed_;

  GazeRegressionSetup setup_;
  Param<bool> quadratic_, cubic_, interactions_;
  Param<std::string> targets_, weighting_, aspect_;
  Param<double> lambda_, amplitude_, settle_, collect_, invariance_;
  Param<int> repeats_;  // how many times the whole grid is shown
  std::string targets_path_;  // the grid's number of targets
  ModelOut model_;     // what it fits (setup_.model)
  // The points on the screen (GazeOnScreen): what places the eyes against it this frame (PLUGINS-SPEC 8.12 part 4), the head
  // model, the head and the slip.
  ModelIn head_model_;  // where the eyes are in the head
  GazeOnScreen::Inputs screen_inputs_;
  GazeOnScreen on_screen_;
  std::string amplitude_path_, aspect_path_, repeats_path_;
  In<out::IrisSize> iris_;
  Out<out::EyeAngles> angles_;
  Out<out::GazeScreenPoint> screen_;
  Out<out::GazeConjugateAngles> both_angles_;
  Out<out::GazeConjugateScreenPoint> both_screen_;
  // Per eye: both eyes together and the vergence from them (PLUGINS-SPEC 20), this frame's eyes.
  BothEyesGaze both_eyes_;
  std::array<BothEyesGaze::EyeGaze, kEyeCount> eyes_now_{};
  // What apply() keeps: the model in effect, decoded once, and the buffers it works in. Written and read by apply() alone, on the live
  // thread (under the engine's apply lock, which a result's points take too). fit() runs on another, under none: it never touches
  // these (the one-target fit decodes the model in effect for itself and works in its own buffers).
  std::shared_ptr<const Model> decoded_;
  bool valid_ = false;
  std::array<Decoded, 3> decoded_groups_{};
  std::vector<std::vector<double>> values_;
  std::vector<double> x_, work_;
};

}  // namespace oi
