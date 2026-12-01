// Where an eye's globe is this frame, as an eye step reads it (PLUGINS-SPEC 8.12 part 4): the head
// this frame and the slip predicted for it, the globe placed with them (globe_setup, globe_now), and
// the eye model moved as far as the globe has since the calibration found it. The one way every step
// that reads the eye's center (torsion, the eyelids, P1 and P4) finds it.
#pragma once

#include <memory>

#include "openiris/eye_model.hpp"
#include "openiris/outputs.hpp"
#include "openiris/pipeline.hpp"

namespace oi {

struct Model;

/// What places the globe this frame, as the step that wants it reads them: the cameras' model, the
/// eye model, the head model (where the calibration found the eye), the head (oi.head.fixed,
/// oi.head.sensor) and the slip predicted for it (oi.head.slip), each but the cameras' when the profile
/// has its step.
struct GlobeInputs {
  In<out::HeadPosition> position;
  In<out::HeadOrientation> orientation;
  In<out::HeadSlip> slip;
  ModelIn eye_model;
  ModelIn head_model;
  /// All five, and the rig; `eye_model_note`: what the step takes from the eye model.
  void declare(Declarations& d, std::string eye_model_note);
};

/// The head and the slip this frame, as they place the globe: read through a step's inputs, or by
/// their outputs' names from a sample (head_now, for an interface drawing the eye model).
struct HeadNow {
  bool head = false;  ///< oi/head/position and orientation both measured: `pose`.
  Pose pose;
  bool slip = false;  ///< oi/head/slip measured: left and up (mm), roll (deg).
  double left = 0.0, up = 0.0, roll = 0.0;
};
/// The head and the slip in `sample`, read by name (oi/head/position, oi/head/orientation,
/// oi/head/slip): what the eye model's step reads through its inputs.
[[nodiscard]] HeadNow head_now(const SampleBlock& sample);

/// One view's globe, every frame: the eye model's when a calibration found the eye, else the default
/// eye model (a typical eye where the rig says eyes usually are; never for a measure, only for where
/// to look), in this view's own camera. Set up again only when the cameras' model, the eye model or
/// the camera change (pointer compares otherwise); placed every frame with the head and the slip. One
/// per step instance (a view's), so nothing is shared between threads.
class GlobeOf {
 public:
  /// Where the globe is and shows this frame (`known` false when nothing places it).
  const GlobeInView& operator()(const ViewContext& v, const GlobeInputs& in);
  /// The same for eye `eye` seen by camera `camera` of `sample`, with the cameras' model `rig`, the
  /// eye model `model` and the head model `head_model` (the eye model's own calibration's apply,
  /// which fits them).
  const GlobeInView& operator()(const SampleBlock& sample, std::shared_ptr<const Rig> rig,
                                std::shared_ptr<const Model> model, std::shared_ptr<const Model> head_model, int eye,
                                int camera, const GlobeInputs& in);
  /// The same with the head and the slip given (an interface's, read by name: head_now).
  const GlobeInView& operator()(const SampleBlock& sample, std::shared_ptr<const Rig> rig,
                                std::shared_ptr<const Model> model, std::shared_ptr<const Model> head_model, int eye,
                                int camera, const HeadNow& now);
  /// The default eye before a calibration is the subject's kind of eye's typical one (PLUGINS-SPEC 8.5.4): set up again when that kind changes. A step's call does
  /// this itself; an interface drawing where the model puts something calls it before the call with the sample.
  void use_subject_eye(const SettingsSnapshot& settings, int eye);
  /// Where it showed with the head as the calibration found it and no slip, as of the last call.
  [[nodiscard]] const GlobeInView& found() const { return found_; }
  [[nodiscard]] const GlobeSetup& setup() const { return setup_; }
  /// The eye model's geometry `model` (made with `model_mm_per_px`, on the pupil or with `glints` on
  /// the pupil-to-glint vector) where the globe is now, as of the last call, and its pixel size
  /// there. In the model's own camera: the model as calibrated, its center moved in the image (the
  /// globe's, or the vector's, vector_zero), the camera turned as seen from the globe, and its size
  /// as the camera's distance changes the pixel size at the pupil, by as much as the poses have
  /// moved them since the calibration found the head (nothing moved: the model exactly). In another
  /// camera of the same eye, on the pupil: the model's eye where the globe shows there. False when
  /// the globe isn't the calibration's (none found the eye, or nothing places it in this camera).
  bool geometry(const EyeGeometry& model, double model_mm_per_px, bool glints, EyeGeometry& out,
                double& mm_per_px) const;
  /// The eye in 3D in this view's camera now, as of the last call (PLUGINS-SPEC 8.5.3), the head's
  /// frame: the eye model's (its center, shape and kappa, as its calibration found them), in the
  /// model's own camera that camera moved as the head and the slip have moved it since, in another
  /// camera of the same eye that camera where it is now, its lens the rig's. Before a calibration
  /// (`calibrated` false) the default eye's, a typical eye where the rig says eyes usually are: for
  /// where to look, never for a measure. False when nothing places it in this camera.
  bool eye_now(Eye3D& out) const;

 private:
  std::shared_ptr<const Rig> rig_;
  std::shared_ptr<const Model> model_, head_model_;
  int camera_ = -2;
  int eye_ = -1;  ///< The eye the setup is for: a view's eye can change while it runs (what its camera sees was changed), and the setup is the eye's.
  /// The subject's kind of eye as of the last call by a step's view (`subject.population`, and its edited text): the default eye is its typical one.
  std::string population_key_;
  Eye3D default_eye_;
  bool has_default_eye_ = false;
  GlobeSetup setup_;
  GlobeInView globe_;
  GlobeInView found_;
};

/// The iris's radius in a view's image (px, iris_radius_px) for a step: half how wide the eye model
/// has the iris look, else the width a calibration uses over the pixel size at the pupil. Worked out
/// again only when the settings, the eye model, the rig or the camera change. NaN when
/// unknown.
class IrisRadiusOf {
 public:
  double operator()(const ViewContext& v, const ModelIn& eye_model);

 private:
  const SettingsSnapshot* settings_ = nullptr;
  std::shared_ptr<const Model> model_;
  std::shared_ptr<const Rig> rig_;
  int camera_ = -2;
  double px_ = kNaN;
};

/// The eye model on a view's image as its step has it this frame, for an interface's eye mark
/// (PLUGINS-SPEC 10), from what the sample and the models already hold, nothing of it in the sample:
/// the eye model's eye (`eye_model`'s) on the view its gaze is from, its camera moved as the head
/// and the slip have moved it when `follow` (as the step's place_eyes: GlobeOf, with head_now), turned
/// to `orientation` (oi/eye/orientation's), through eye_in_image. One per view drawn: it keeps
/// the globe's setup between frames (pointer compares on the rig and the models).
class EyeModelOnImage {
 public:
  bool operator()(const SampleBlock& sample, int view, const Quaternion& orientation, std::shared_ptr<const Rig> rig,
                  std::shared_ptr<const Model> eye_model, std::shared_ptr<const Model> head_model, bool follow,
                  EyeInImage& out);

 private:
  GlobeOf globe_;
  std::shared_ptr<const Model> decoded_;
  int eye_ = -1;
  bool valid_ = false;
  Eye3D eye3d_;
};

}  // namespace oi
