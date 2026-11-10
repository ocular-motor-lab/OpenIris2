// Pipelines (spec 11): a fixed sequence of slots, each holding zero or one stage, plus extras.
//
//   1 pupil (approx) → 2 eyelids/mask → 3 glints → 4 pupil (refined) → 5 iris → 6 torsion → 7 extras
//
// Stages are registered by name and created from profiles. Each declares what it reads and
// provides (declare(), PLUGINS-SPEC 3.10) and works through handles on the frame's sample; the
// layout's load check makes sure what a stage reads comes before it. One Pipeline per view: a
// stage instance may keep state across frames, because on the live path each view's frames go
// through in order.
#pragma once

#include <array>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "openiris/measures.hpp"
#include "openiris/output_store.hpp"
#include "openiris/sample.hpp"
#include "openiris/settings.hpp"

namespace oi {

enum class Slot : std::uint8_t { PupilApprox, EyelidsMask, Glints, Pupil, Iris, Torsion, Extras };
inline constexpr int kSlotCount = 7;
const char* to_string(Slot slot);

/// The image region a pipeline works on: one eye's part of a frame.
struct EyeImage {
  const Frame* frame = nullptr;
  Eye eye = Eye::Left;
  Rect region;  ///< Full-sensor coordinates, within the frame's ROI.
  /// When set, the view is this quadrilateral (PLUGINS-SPEC 4.1) and `region` its bounding box: a
  /// stage that needs the eye image resamples it, at its own resolution.
  Corners corners;

  /// Pixel at full-sensor coordinates (must be inside the frame's ROI).
  [[nodiscard]] std::uint8_t at(int x, int y) const {
    const Rect& roi = frame->info().roi;
    return frame->at(x - roi.x, y - roi.y);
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
  [[nodiscard]] virtual Slot slot() const = 0;
  [[nodiscard]] virtual std::string name() const = 0;
  /// Describes the stage, declares its settings (under d.prefix(), e.g. "pipeline.pupil.") and
  /// what it provides and reads, keeping the handles.
  virtual void declare(Declarations& d) = 0;
  /// Forget what earlier frames showed (tracking starts).
  virtual void reset() {}
  virtual void process(ViewContext& v) = 0;
};

using StagePtr = std::unique_ptr<Stage>;

struct StageInfo {
  std::string name;  ///< e.g. "pupil.centroid"
  Slot slot;
  std::string description;
  std::function<StagePtr()> create;
};

/// The stages compiled into this build.
class StageRegistry {
 public:
  static StageRegistry& instance();
  void add(StageInfo info);
  [[nodiscard]] const std::vector<StageInfo>& stages() const { return stages_; }
  [[nodiscard]] StagePtr create(const std::string& name) const;  ///< nullptr if unknown.
  /// Who registered it: "core", or a plugin's name (PLUGINS-SPEC 17); empty if unknown.
  [[nodiscard]] std::string plugin_of(const std::string& name) const;

 private:
  std::vector<StageInfo> stages_;
  std::map<std::string, std::string> plugins_;
};

/// Registers the built-in stages (called once by the engine).
void register_builtin_stages();
void register_glint_stages();
/// The torsion stages: "torsion.iris", a wrapper that measures nothing yet (PLUGINS-SPEC 8.5).
void register_torsion_stages();

class Pipeline {
 public:
  explicit Pipeline(Eye eye) : eye_(eye) {}
  [[nodiscard]] Eye eye() const { return eye_; }

  /// Puts a stage in its slot (replacing any) or appends it to the extras.
  void set(StagePtr stage);
  void clear(Slot slot);
  [[nodiscard]] const Stage* stage(Slot slot) const { return slots_[static_cast<std::size_t>(slot)].get(); }

  /// The stages in the order they run: the slots, then the extras.
  [[nodiscard]] std::vector<Stage*> stages() const;
  void reset();
  void process(ViewContext& v);

 private:
  Eye eye_;
  std::array<StagePtr, kSlotCount> slots_{};
  std::vector<StagePtr> extras_;
};

/// Settings prefix of a slot: "pipeline.pupil_approx.", "pipeline.pupil."…
std::string slot_prefix(Slot slot);

/// A stage that sees the whole frame set, once per set, before the eye pipelines (PLUGINS-SPEC
/// 4.2): face detection, head pose, finding the eyes in a wide image. Frame-set stages run in the
/// order the profile lists them. One instance per run, so it may keep state across frames.
class FrameSetStage {
 public:
  virtual ~FrameSetStage() = default;
  [[nodiscard]] virtual std::string name() const = 0;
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

class FrameSetStageRegistry {
 public:
  static FrameSetStageRegistry& instance();
  void add(FrameSetStageInfo info);
  [[nodiscard]] const std::vector<FrameSetStageInfo>& stages() const { return stages_; }
  [[nodiscard]] FrameSetStagePtr create(const std::string& name) const;  ///< nullptr if unknown.
  /// Who registered it: "core", or a plugin's name (PLUGINS-SPEC 17); empty if unknown.
  [[nodiscard]] std::string plugin_of(const std::string& name) const;

 private:
  std::vector<FrameSetStageInfo> stages_;
  std::map<std::string, std::string> plugins_;
};

/// Registers the face stages, when this build has them (OpenCV with its DNN module).
void register_face_stages();
/// Registers the fixed-value stages ("head.fixed"): what a setup doesn't measure, from settings.
void register_fixed_stages();

}  // namespace oi
