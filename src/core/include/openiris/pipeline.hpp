// Pipelines (spec 11): a fixed sequence of slots, each holding zero or one stage, plus extras.
//
//   1 pupil (approx) → 2 eyelids/mask → 3 glints → 4 pupil (refined) → 5 iris → 6 torsion → 7 extras
//
// Dependencies follow from position. Stages are registered by name and created from profiles.
// One Pipeline per eye: a stage instance may keep state across frames, because on the live path
// each eye's frames go through in order.
#pragma once

#include <array>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "openiris/measures.hpp"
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

class Stage {
 public:
  virtual ~Stage() = default;
  [[nodiscard]] virtual Slot slot() const = 0;
  [[nodiscard]] virtual std::string name() const = 0;
  /// Declares settings under `prefix` (e.g. "pipeline.pupil.") and resolves handles to them.
  virtual void declare_settings(Settings& settings, const std::string& prefix) {}
  virtual void process(const EyeImage& image, const SettingsSnapshot& settings, EyeResult& result) = 0;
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

 private:
  std::vector<StageInfo> stages_;
};

/// Registers the built-in stages (called once by the engine).
void register_builtin_stages();
void register_glint_stages();

class Pipeline {
 public:
  explicit Pipeline(Eye eye) : eye_(eye) {}
  [[nodiscard]] Eye eye() const { return eye_; }

  /// Puts a stage in its slot (replacing any) or appends it to the extras.
  void set(StagePtr stage);
  void clear(Slot slot);
  [[nodiscard]] const Stage* stage(Slot slot) const { return slots_[static_cast<std::size_t>(slot)].get(); }

  void declare_settings(Settings& settings);
  void process(const EyeImage& image, const SettingsSnapshot& settings, EyeResult& result);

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
  /// Declares settings under `prefix` ("pipeline.<name>.").
  virtual void declare_settings(Settings& settings, const std::string& prefix) {}
  /// Called when tracking starts: forget what earlier frames showed.
  virtual void reset() {}
  /// May move the eyes (set.eyes: which camera and region each eye pipeline looks at), and fill
  /// the sample: head and face, and eye measures that the eye pipelines then add to.
  virtual void process(FrameSet& set, const SettingsSnapshot& settings, Sample& sample) = 0;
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

 private:
  std::vector<FrameSetStageInfo> stages_;
};

/// Registers the face stages, when this build has them (OpenCV with its DNN module).
void register_face_stages();
/// Registers the fixed-value stages ("head.fixed"): what a setup doesn't measure, from settings.
void register_fixed_stages();

}  // namespace oi
