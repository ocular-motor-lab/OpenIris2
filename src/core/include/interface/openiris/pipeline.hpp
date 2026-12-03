// Pipelines (PLUGINS-SPEC 18): each eye's steps, any number of them, in the order their
// connections give (steps.hpp): a stage is placed by what it reads and produces.
//
// Stages are registered by family and method (registry.hpp) and created from profiles. Each declares what it reads and
// provides (declare(), PLUGINS-SPEC 3.10) and works through handles on the frame's sample; the
// layout's load check makes sure what a stage reads comes before it. One Pipeline per view: a
// stage instance may keep state across frames, because on the live path each view's frames go
// through in order.
#pragma once

#include <algorithm>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "openiris/debug_image.hpp"
#include "openiris/measures.hpp"
#include "openiris/output_store.hpp"
#include "openiris/past.hpp"
#include "openiris/registry.hpp"
#include "openiris/sample.hpp"
#include "openiris/settings.hpp"
#include "openiris/step_image.hpp"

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
  /// The frame has color: only for a step that declared it uses `oi/image/color` (SPEC 8.1), on a camera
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

struct ViewContext {
  const EyeImage& image;
  int view;  ///< The instance of per-view outputs (PLUGINS-SPEC 3.10).
  const SettingsSnapshot& settings;
  SampleBlock& sample;
  ViewInfo& info;  ///< The core's record of the view (a stage may say what size it shows it at).
  /// The models in effect (PLUGINS-SPEC 3.3), through the stage's handles: get() only copies a
  /// pointer. None where there are none (tests).
  Models models{};
  /// The samples before this one, back as far as the step declared (Declarations::reads_past,
  /// PLUGINS-SPEC 23.3): set by the pipeline before each step runs. Empty for a step of one frame.
  Past past{};
  /// The samples after this one, as far ahead as a step that reads ahead declared
  /// (Declarations::reads_ahead): set by the core before it runs. Empty for every other step.
  Ahead ahead{};
  /// Where the pipeline finds the past for each step: the core's samples, this sample's time
  /// (the samples' `time`: a set with none has none, and is not placed), and the nominal frame period for samples without times. Null: no past (tests).
  const PastSamples* past_samples = nullptr;
  double now = kNaN;
  double period = 0.0;
  /// The images this view's steps give this frame (PLUGINS-SPEC 3.2): set by the pipeline.
  StepImages* images = nullptr;
  /// The debug images of the step running (PLUGINS-SPEC 10): where they go, and its own slots there
  /// by its handles' index. Set by the pipeline; none in tests that run a step alone.
  DebugImages* debug_images = nullptr;
  const int* debug_slots = nullptr;
  int debug_count = 0;

  [[nodiscard]] Eye eye() const { return image.eye; }
  /// The instance of an output of this scope that this view is about (PLUGINS-SPEC 3.10): the view's
  /// own, its eye's, or the frame set's one.
  [[nodiscard]] int instance(Scope scope) const {
    return scope == Scope::View ? view : scope == Scope::Eye ? index(eye()) : 0;
  }
  template <OutputType T>
  [[nodiscard]] Output<T> get(In<T> in) const {
    return sample.get(in, instance(T::kScope));
  }
  template <OutputType T>
  T& write(Out<T> out, Status status, double quality = kNaN) {
    return sample.write(out, instance(T::kScope), status, quality);
  }
  template <OutputType T>
  void set(Out<T> out, const T& value, Status status, double quality = kNaN) {
    sample.set(out, instance(T::kScope), value, status, quality);
  }
  /// This frame's buffer for an image the step gives (PLUGINS-SPEC 3.2): its room kept from frame
  /// to frame. The step sizes it, fills it and says Good once made.
  StepImage& write(const ImageOut& out) const;
  /// An image a step of this view gave this frame (an earlier step's), or nullptr. The view's own
  /// camera image is `image`.
  [[nodiscard]] const StepImage* get(const ImageIn& in) const;
  /// A debug image the step declared, to fill this frame and mark made, or nullptr: only while
  /// debug mode is on and someone on this computer looks at it (PLUGINS-SPEC 10). Costs one atomic
  /// read when nobody looks.
  [[nodiscard]] DebugImage* debug(const DebugImageOut& out) const;
};

class Stage : public Component {
 public:
  virtual ~Stage() = default;
  /// Describes the stage, declares its own settings (under d.prefix(), its step's address:
  /// "pipeline.pupil.centroid.") and what it provides and reads, keeping the handles.
  virtual void declare(Declarations& d) = 0;
  /// Forget what earlier frames showed (tracking starts).
  virtual void reset() {}
  virtual void process(ViewContext& v) = 0;
};

using StagePtr = std::unique_ptr<Stage>;

struct StageInfo {
  static constexpr const char* kKind = "eye_stage";
  static constexpr const char* kArea = "pipeline";
  std::string family;  ///< A declared family (families.hpp): "pupil".
  std::string method;  ///< "centroid"; a plugin's only eye stage of a family may have none.
  std::string description;
  std::function<StagePtr()> create;
  std::string id = {};  ///< Composed by the registry: "oi.pupil.centroid".
};

/// The eye stages of the plugins that are on (registry.hpp).
class StageRegistry : public ComponentRegistry<StageInfo> {
 public:
  static StageRegistry& instance();
};

/// Registers the built-in stages (called once by the engine).
void register_builtin_stages();
void register_glint_stages();
/// P4 and the eye's center from it and P1: "oi.p4.blob", "oi.eye.center" (docs/spec/P4-SPEC.md).
void register_p4_stages();
/// Torsion: the stage "oi.torsion.iris", from the iris pattern, against the torsion reference the 3D
/// eye model's procedures set (PLUGINS-SPEC 8.5, 8.5.1).
void register_torsion_stages();
/// The eyelids for infrared cameras: "oi.eyelids.edges" (PLUGINS-SPEC 24).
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
  /// The stages from `first` on read ahead (PLUGINS-SPEC 23.3): they come after the others, and
  /// never run on the live path; the core runs them later, one at a time (stage(), lookahead.hpp).
  void set_ahead_from(std::size_t first) { ahead_from_ = first; }
  [[nodiscard]] std::size_t ahead_from() const { return std::min(ahead_from_, stages_.size()); }
  [[nodiscard]] Stage* stage(std::size_t i) const { return i < stages_.size() ? stages_[i].get() : nullptr; }
  /// Resets the stages of the live path (a jump): those that read ahead are reset by their own thread.
  void reset();
  /// Resets every stage (tracking starts).
  void reset_all();
  /// The live path's stages, in order. Times each (step_seconds()).
  void process(ViewContext& v);
  /// How long each live stage took on the last frame this pipeline processed (s), in the order they run: from the end of the stage
  /// before to the end of this one, so what the pipeline does for the stage (its window of the past, its debug images) is in it.
  /// NaN for a stage that did not run. The thread that ran the frame writes them; the live thread reads them once it is done with
  /// the eyes, and clears them (clear_step_seconds) for the next frame.
  [[nodiscard]] const std::vector<double>& step_seconds() const { return step_seconds_; }
  void clear_step_seconds() { std::fill(step_seconds_.begin(), step_seconds_.end(), kNaN); }
  /// The images its steps gave on the last frame processed (PLUGINS-SPEC 3.2).
  [[nodiscard]] const StepImages& images() const { return images_; }
  /// Where its steps' debug images go (PLUGINS-SPEC 10): each live step's slots in `board`, in
  /// the order the steps run. Set once they're declared; a reorder drops them.
  void set_debug(std::shared_ptr<DebugImages> board, std::vector<std::vector<int>> slots);

 private:
  Eye eye_;
  StepImages images_;
  std::shared_ptr<DebugImages> debug_;
  std::vector<std::vector<int>> debug_slots_;
  std::vector<StagePtr> stages_;
  std::vector<double> step_seconds_;
  std::vector<double> windows_;
  std::size_t ahead_from_ = static_cast<std::size_t>(-1);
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

/// What a frame-set step gets on one frame set: the frames (and the eyes' regions it may move), the
/// settings, the frame's sample, the models in effect and the past, as an eye step gets them
/// (ViewContext).
struct FrameSetContext {
  FrameSet& set;
  const SettingsSnapshot& settings;
  SampleBlock& sample;
  /// The models in effect (PLUGINS-SPEC 3.3), through the step's handles. None where there are
  /// none (tests).
  Models models{};
  /// The samples before this one, back as far as the step declared (Declarations::reads_past,
  /// PLUGINS-SPEC 23.3). Empty for a step of one frame.
  Past past{};
};

class FrameSetStage : public Component {
 public:
  virtual ~FrameSetStage() = default;
  /// The views it gives on each camera that sees the face, and sets the regions of every frame.
  /// Known before it's declared: the views make the samples' layout.
  [[nodiscard]] virtual ViewsGiven views_given() const { return ViewsGiven::None; }
  /// As Stage::declare; settings under d.prefix() ("pipeline.head.slip.").
  virtual void declare(Declarations& d) = 0;
  /// Called when tracking starts: forget what earlier frames showed.
  virtual void reset() {}
  /// May move the eyes (c.set.eyes: which camera and region each view looks at: the `oi/eyes/regions`
  /// it gives), and writes its outputs into the sample (head, face…).
  virtual void process(FrameSetContext& c) = 0;
};

using FrameSetStagePtr = std::unique_ptr<FrameSetStage>;

struct FrameSetStageInfo {
  static constexpr const char* kKind = "frame_set_stage";
  static constexpr const char* kArea = "pipeline";
  std::string family;  ///< A declared family (families.hpp): "head".
  std::string method;  ///< "slip"; a plugin's only whole-frame stage of a family may have none.
  std::string description;
  std::function<FrameSetStagePtr()> create;
  std::string id = {};  ///< Composed by the registry: "oi.head.slip".
};

/// The whole-frame stages of the plugins that are on (registry.hpp).
class FrameSetStageRegistry : public ComponentRegistry<FrameSetStageInfo> {
 public:
  static FrameSetStageRegistry& instance();
};

/// The head's frame-set steps (PLUGINS-SPEC 8.12 part 4): "oi.head.fixed" (a head-fixed setup's head) and
/// "oi.head.sensor" (a head-free setup's, from a tracker or the face); and the calibration "oi.head.reference_fit"
/// (a tracker's rest), in stages_head.cpp.
void register_head_stages();
/// The slip estimator, "oi.head.slip" (PLUGINS-SPEC 8.12 parts 2b and 4): how far the head moved against its
/// cameras, from the frames before, in stages_slip_estimator.cpp.
void register_slip_estimator_stages();

}  // namespace oi
