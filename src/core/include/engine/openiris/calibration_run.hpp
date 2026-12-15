// A calibration's run (PLUGINS-SPEC 8.4): a calibration's procedure as a pipeline of its own beside
// tracking, while it lasts. The core starts it, hands it each frame in order (a copy of the sample,
// and the cameras' images when it asks for them), does what it asks (show a target, play a stretch of
// the file), answers its commands through it, and when it has collected, fits what it collected with
// its calibration, keeps the models and saves its file. What a run collects, and how, is its own: the
// library's runs here (targets, a stretch of a file, a file's fixations, the reference tracker over a
// whole file) and those a calibration makes itself (placed by hand, refined from eye movements).
#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "openiris/calibration.hpp"
#include "openiris/calibration_file.hpp"
#include "openiris/fixations.hpp"
#include "openiris/rig.hpp"

namespace oi {

/// One frame as a run sees it: the sample for the call (a run copies what it keeps,
/// SampleBlock::copy_of), and its cameras' images when the run asked for them (cameras_every).
struct RunFrame {
  const SampleBlock* sample = nullptr;
  std::shared_ptr<const std::vector<HeldImage>> cameras;
};

/// The frame held, as RunControl::latest gives it: a copy.
struct HeldFrame {
  std::shared_ptr<const SampleBlock> sample;
  std::shared_ptr<const std::vector<HeldImage>> cameras;
};

/// What a run asks of the core, and what it reads from it.
class RunControl {
 public:
  virtual ~RunControl() = default;
  /// Shows the target at `at` (or hides it) to `eyes` (PLUGINS-SPEC 20.4): to a source that simulates
  /// a subject, and to one that draws a display (a headset, for those eyes only). When the target
  /// shows in the frames' time, if the source knows it; NaN otherwise.
  virtual double show_target(bool visible, const Target& at, TargetEyes eyes) = 0;
  /// The luminance behind the targets now (CalibrationBackground: a fraction of the display's range): to a source that draws a display; the status says it too, for
  /// the desktop's target window.
  virtual void show_background(double level) = 0;
  /// Whether the target last shown is where the subject sees it yet (FrameSource::target_shown): a
  /// headset's display takes a moment to open; the settle starts once it is.
  [[nodiscard]] virtual bool target_shown() { return true; }
  /// The file's frames `first` to `last` (positions) played as fast as possible, nothing recorded,
  /// from when the run starts; the file plays again as it was when the run ends. Asked while the run
  /// is made (Calibration::run). Throws CommandError when it can't.
  virtual void play_file(std::int64_t first, std::int64_t last) = 0;
  /// The cameras' images with the frames from now on: about every `seconds` (0: every frame;
  /// negative: none).
  virtual void cameras_every(double seconds) = 0;
  /// The frame shown now (the latest sample and its cameras' images, copies), for a run that holds
  /// one (a placement by hand); throws CommandError when there's none yet.
  [[nodiscard]] virtual HeldFrame latest() = 0;
  /// An event of the run, in the log with its text for people; `data`, when it isn't null, is what a program reads
  /// (a target shown: {"event": "target", ...}, PLUGINS-SPEC 8.3), and `time` the set time it happened at (NaN: the
  /// newest sample's).
  virtual void event(const std::string& text, std::uint64_t frame_number, nlohmann::json data = nullptr, double time = kNaN) = 0;
  /// Its status changed: interfaces read it again.
  virtual void changed() = 0;
  [[nodiscard]] virtual SettingsSnapshotPtr settings() const = 0;
  /// The models in effect (the core's store: what a dry fit reads).
  [[nodiscard]] virtual Models models() const = 0;
  /// The model `id` in effect, or none.
  [[nodiscard]] virtual std::shared_ptr<const Model> model(const std::string& id) const = 0;
  /// The rig in the settings now.
  [[nodiscard]] virtual std::shared_ptr<const Rig> rig() const = 0;
  /// Playing a file (not cameras), its frames and where it is; its frame rate (0: unknown).
  [[nodiscard]] virtual bool on_file() const = 0;
  [[nodiscard]] virtual std::int64_t file_frames() const = 0;
  [[nodiscard]] virtual std::int64_t file_position() const = 0;
  [[nodiscard]] virtual double file_rate() const = 0;
  /// The number of the frame set at the file's `position` (FrameSource::frame_set_at): what a targets file's rows and the samples'
  /// `frame_number` count by.
  [[nodiscard]] virtual std::uint64_t file_frame_set(std::int64_t position) const = 0;
  /// Stops the file's playing (tracking says finished): a run that found what it wanted in it and
  /// now waits for the person (a file's fixations, their targets to type in).
  virtual void stop_file() = 0;
  /// Whether a step in the profile gives `output` (the reference tracker's gaze).
  [[nodiscard]] virtual bool produced(const std::string& output) const = 0;
  /// The run's calibration's step gives this output (its gaze in degrees, for fixations).
  [[nodiscard]] virtual bool step_gives(const std::string& output) const = 0;
  /// The gaze the run's calibration's step gives on a sample (its oi/gaze/conjugate_angles), NaN
  /// without, at the sample's time.
  [[nodiscard]] virtual GazePoint step_gaze(const SampleBlock& s) const = 0;
};

/// What a run collected, for its calibration's fit: the core fits it, keeps the models and the
/// result, and saves its file.
struct RunCollected {
  std::vector<TaggedSample> samples;
  std::vector<Target> targets;  ///< As the file records them (on fixations: those typed in).
  /// How its targets were shown to the eyes (calibration.target_eyes, PLUGINS-SPEC 20.4), and each target's
  /// eyes beside `targets` (empty: both saw every one). Its samples say theirs (TaggedSample::seen_by).
  std::string eyes = "binocular";
  std::vector<TargetEyes> target_eyes;
  /// Which pass of the grid each target is in (the grid shown several times, ProcedureInfo::repeats), beside `targets`; empty: one pass.
  std::vector<int> target_pass;
  double settle_seconds = 0, collect_seconds = 0;
  nlohmann::json window;     ///< One target over a stretch of a file: its first and last frames.
  nlohmann::json background;  ///< The luminance behind the targets as it was (CalibrationBackground::to_json), null when the run showed none.
  nlohmann::json fixations;  ///< On a file's fixations: where they were found and the targets typed in.
  /// On a file that gave its targets: a loaded targets file ({"name", "rows": [[frame_number, h, v], …]}, TargetsFile::to_json) or its own
  /// `oi/target` ({"output": "oi/target"}); null otherwise.
  nlohmann::json targets_file;
  /// Kept beside the file (a frame placed by hand that is the zero, PLUGINS-SPEC 8.8.1).
  std::shared_ptr<const std::vector<HeldImage>> images;
  std::uint64_t frame_number = 0;  ///< The last frame it collected, for the events.
};

/// A calibration's run: made by its calibration (Calibration::run), fed the frames in order on the
/// analysis thread, asked how it stands and what it collected.
class CalibrationRun {
 public:
  virtual ~CalibrationRun() = default;
  /// Each frame, in order (fast: tag and keep; heavy work on a thread of its own).
  virtual void frame(const RunFrame& f) = 0;
  /// The file it played ended before it had what it wanted: it ends with what came.
  virtual void ended() {}
  /// It goes on when tracking stops (a file that ended): it waits for the person (a file's fixations
  /// found, their targets to type in) or works on what it has (refined from eye movements).
  [[nodiscard]] virtual bool outlasts_tracking() const { return false; }
  /// How it stands, for calibration.status: "phase" and "progress" at least, and what its interface
  /// needs (the target shown, the frame held, the window…).
  [[nodiscard]] virtual nlohmann::json status() const = 0;
  /// What it collected, once, when it has: the core then fits it.
  [[nodiscard]] virtual std::optional<RunCollected> collected() = 0;
  /// A command for it (calibration.placing, .preview, .place, .fixations, .refining, .finish), from
  /// the command thread. Throws CommandError when it has none of that name.
  virtual nlohmann::json command(const std::string& name, const nlohmann::json& params);
};

/// The library's runs, as ProcedureInfo says, for Calibration::run's default: live, the targets one
/// after another, to the eyes calibration.target_eyes says (PLUGINS-SPEC 20.4: monocular, both eyes, each
/// target twice, to the left eye then the right); on a file, the next frame for one target (seen by
/// the eyes calibration.target_eyes says; monocular, both eyes, refused), a stretch of it with `options`
/// {"window": [first, last]}, or for more targets the targets the file gives (`options` {"targets_file": path}, or the file's own
/// `oi/target`) and else the subject's fixations; the reference tracker
/// over the whole file (ProcedureInfo::reference). `cameras_at_center`: keep the cameras' images of
/// the frames collected at a target at the center (about ten a second), for a calibration that keeps
/// one of them (the 3D eye model's torsion reference).
[[nodiscard]] std::unique_ptr<CalibrationRun> library_run(Calibration& calibration, const ProcedureInfo& info,
                                                        const nlohmann::json& options, RunControl& core,
                                                        bool cameras_at_center = false);

}  // namespace oi
