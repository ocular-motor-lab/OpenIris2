// Pipelines (PLUGINS-SPEC 18): each eye's steps, any number of them, in the order their
// connections give (steps.hpp). No slots: a stage is placed by what it reads and produces.
//
// Stages are registered by name and created from profiles. Each declares what it reads and
// provides (declare(), PLUGINS-SPEC 3.10) and works through handles on the frame's sample; the
// layout's load check makes sure what a stage reads comes before it. One Pipeline per view: a
// stage instance may keep state across frames, because on the live path each view's frames go
// through in order.
#pragma once

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "openiris/measures.hpp"
#include "openiris/output_store.hpp"
#include "openiris/past.hpp"
#include "openiris/registry.hpp"
#include "openiris/sample.hpp"
#include "openiris/settings.hpp"

namespace oi {

/// The image region a pipeline works on: one eye's part of a frame.
struct EyeImage {
  const Frame* frame = nullptr;
  Eye eye = Eye::Left;
  Rect region;  ///< Full-sensor coordinates, within the frame's ROI.
  /// When set, the view is this quadrilateral (PLUGINS-SPEC 4.1) and `region` its bounding box: a
  /// stage that needs the eye image resamples it, at its own resolution.
  Corners corners;

  /// Pixel at full-sensor coordinates (must be inside the frame's ROI): its luminance.
  [[nodiscard]] std::uint8_t at(int x, int y) const {
    const Rect& roi = frame->info().roi;
    return frame->at(x - roi.x, y - roi.y);
  }
  /// The frame has color: only for a step that declared it uses `color` (SPEC 8.1), on a camera
  /// that gives it.
  [[nodiscard]] bool color() const { return frame->color(); }
  /// A region in full-sensor coordinates (within the frame's ROI) as packed RGB (Frame::rgb()).
  void rgb(Rect area, std::uint8_t* out, std::size_t out_stride) const {
    const Rect& roi = frame->info().roi;
    area.x -= roi.x;
    area.y -= roi.y;
    frame->rgb(area, out, out_stride);
  }
};

/// What a stage gets for one view on one frame: the view's pixels, the settings, and the frame's
/// sample, read and written through the stage's handles.
class ModelStore;

struct ViewContext {
  const EyeImage& image;
  int view;  ///< The instance of per-view outputs (PLUGINS-SPEC 3.10).
  const SettingsSnapshot& settings;
  SampleBlock& sample;
  ViewInfo& info;  ///< The core's record of the view (a stage may say what size it shows it at).
  /// The models in effect (PLUGINS-SPEC 3.3): a stage reads those it declared (`reads_model`);
  /// get() only copies a pointer. A stage that completes a model it reads (torsion's reference)
  /// changes its part with update(), rarely, never every frame. Null where there are none (tests).
  ModelStore* models = nullptr;
  /// The samples before this one, back as far as the step declared (Declarations::reads_past,
  /// PLUGINS-SPEC 23.3): set by the pipeline before each step runs. Empty for a step of one frame.
  Past past{};
  /// Where the pipeline finds the past for each step: the core's samples, this sample's time
  /// (sample_time), and the nominal frame period for samples without times. Null: no past (tests).
  const PastSamples* past_samples = nullptr;
  double now = kNaN;
  double period = 0.0;

  [[nodiscard]] Eye eye() const { return image.eye; }
  template <OutputType T>
  [[nodiscard]] Output<T> get(In<T> in) const {
    return sample.get(in, view);
  }
  template <OutputType T>
  T& write(Out<T> out, Status status, double quality = kNaN) {
    return sample.write(out, view, status, quality);
  }
  template <OutputType T>
  void set(Out<T> out, const T& value, Status status, double quality = kNaN) {
    sample.set(out, view, value, status, quality);
  }
};

class Stage {
 public:
  virtual ~Stage() = default;
  [[nodiscard]] virtual std::string name() const = 0;
  /// Describes the stage, declares its own settings (under d.prefix(), "pipeline.<step ID>.")
  /// and what it provides and reads, keeping the handles.
  virtual void declare(Declarations& d) = 0;
  /// Forget what earlier frames showed (tracking starts).
  virtual void reset() {}
  virtual void process(ViewContext& v) = 0;
};

using StagePtr = std::unique_ptr<Stage>;

struct StageInfo {
  std::string name;  ///< e.g. "pupil.centroid"
  std::string description;
  std::function<StagePtr()> create;
};

/// The eye stages of the plugins that are on (registry.hpp).
class StageRegistry : public Registry<StageInfo> {
 public:
  static StageRegistry& instance();
  [[nodiscard]] StagePtr create(const std::string& name) const;  ///< nullptr if unknown.
};

/// Registers the built-in stages (called once by the engine).
void register_builtin_stages();
void register_glint_stages();
/// The torsion stages: "torsion.iris", a wrapper that measures nothing yet (PLUGINS-SPEC 8.5).
void register_torsion_stages();
/// The eyelids for infrared cameras: "eyelids.edges" (PLUGINS-SPEC 24).
void register_eyelid_stages();

/// One eye's steps, in the order they run.
class Pipeline {
 public:
  explicit Pipeline(Eye eye) : eye_(eye) {}
  [[nodiscard]] Eye eye() const { return eye_; }

  /// Adds a stage after the others.
  void add(StagePtr stage);
  /// The stages in the order they run.
  [[nodiscard]] std::vector<Stage*> stages() const;
  /// Puts the stages in another order: order[i] is the stage now at that place.
  void reorder(const std::vector<int>& order);
  /// How far back each stage reads (s), in the order they run (PLUGINS-SPEC 23.3): set when
  /// tracking starts. Missing ones read none.
  void set_windows(std::vector<double> seconds) { windows_ = std::move(seconds); }
  void reset();
  void process(ViewContext& v);

 private:
  Eye eye_;
  std::vector<StagePtr> stages_;
  std::vector<double> windows_;
};

/// A stage that sees the whole frame set, once per set, before the eye pipelines (PLUGINS-SPEC
/// 4.2): face detection, head pose, finding the eyes in a wide image. Frame-set stages run in the
/// order the profile lists them. One instance per run, so it may keep state across frames.
/// The views a frame-set step gives on each camera that sees the face (PLUGINS-SPEC 19.4).
enum class ViewsGiven : std::uint8_t {
  None,
  EachEye,   ///< A view of each eye (eye regions found on the face): eye steps run on them.
  BothEyes,  ///< One view of both eyes together (a strip across them): no eye step runs on it.
};

class FrameSetStage {
 public:
  virtual ~FrameSetStage() = default;
  [[nodiscard]] virtual std::string name() const = 0;
  /// The views it gives on each camera that sees the face, and sets the regions of every frame.
  /// Known before it's declared: the views make the samples' layout.
  [[nodiscard]] virtual ViewsGiven views_given() const { return ViewsGiven::None; }
  /// As Stage::declare; settings under d.prefix() ("pipeline.<name>.").
  virtual void declare(Declarations& d) = 0;
  /// Called when tracking starts: forget what earlier frames showed.
  virtual void reset() {}
  /// May move the eyes (set.eyes: which camera and region each view looks at: the `views` it
  /// gives), and writes its outputs into the sample (head, face…).
  virtual void process(FrameSet& set, const SettingsSnapshot& settings, SampleBlock& sample) = 0;
};

using FrameSetStagePtr = std::unique_ptr<FrameSetStage>;

struct FrameSetStageInfo {
  std::string name;  ///< e.g. "face.mediapipe"
  std::string description;
  std::function<FrameSetStagePtr()> create;
};

/// The whole-frame stages of the plugins that are on (registry.hpp).
class FrameSetStageRegistry : public Registry<FrameSetStageInfo> {
 public:
  static FrameSetStageRegistry& instance();
  [[nodiscard]] FrameSetStagePtr create(const std::string& name) const;  ///< nullptr if unknown.
};

/// Registers the fixed-value stages ("head.fixed"): what a setup doesn't measure, from settings.
void register_fixed_stages();

}  // namespace oi
