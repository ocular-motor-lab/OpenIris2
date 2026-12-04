// Frame sources (spec 12.1, 12.2): cameras, videos, recordings, synthetic eyes.
//
// A source may also give outputs of its own besides its images (PLUGINS-SPEC 9.1): what its
// hardware measures with each frame (a headset's head pose). It declares them as a frame-set step
// does, writes them into each frame's sample before the frame-set steps run, and is the step
// "source" that other steps' inputs connect to.
//
// The engine runs one thread per camera, each calling grab() in a loop. A source paces itself:
// grab() blocks until the camera's next frame is due (real time), or returns at once when the
// engine processes as fast as it can (offline). Seekable sources (videos, recordings) can also
// pause and seek; while paused they keep delivering the current frame, so changing a setting
// re-processes it (spec 16).
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json_fwd.hpp>

#include "openiris/eye_population.hpp"
#include "openiris/frame.hpp"
#include "openiris/frameset.hpp"
#include "openiris/registry.hpp"
#include "openiris/rig.hpp"
#include "openiris/standard_settings.hpp"

namespace oi {

class Declarations;
class SampleBlock;
class Settings;
class SimulatedSubject;

/// Which eyes see a calibration target (PLUGINS-SPEC 20.4): both, or one while the other is covered.
enum class TargetEyes { Both, Left, Right };

/// The step ID of a source's own outputs (PLUGINS-SPEC 9.1), whatever the source: connections to
/// it hold when a recording takes the place of the source that made it.
inline constexpr const char* kSourceStep = "source";

struct CameraInfo {
  std::string name;
  FrameRole role = FrameRole::Eye;
  int width = 0;
  int height = 0;
  double frame_rate = 0.0;
  /// The camera can give color (yuv420 frames, SPEC 8.1), which it does when a step uses color
  /// (FrameSource::set_color()). False: luminance only (gray8), as infrared cameras give.
  bool color = false;
  /// What its frames' `hw_timestamp` measures: said in the sidecar, so a reader knows (SPEC 9.5). Every source sets it.
  CameraClock clock = CameraClock::Hardware;
  /// The camera's raw `hw_timestamp` that is set time 0, where the source knows it (a recording gives its recorded session's); NaN:
  /// camera_time_zero() decides from the clock (SPEC 9.5).
  double clock_zero = std::numeric_limits<double>::quiet_NaN();
};

/// What a camera says of itself (PLUGINS-SPEC 8.15), asked for with FrameSource::report(), not sent with
/// each frame (a frame carries FrameInfo's exposure and gain): the device, and what it applied of what
/// was asked of it. A setting stays what was requested; this is what the camera did with it.
struct CameraReport {
  std::string device;  ///< What the device is, for people ("Blackfly S BFS-U3-16S2M", "synthetic left").
  std::string serial;  ///< Its serial number; empty where a device has none.
  int sensor_width = 0;   ///< The whole sensor's size (0: not known).
  int sensor_height = 0;
  Rect roi;            ///< The window of the sensor it sends now; empty: not known.
  double exposure_ms = std::numeric_limits<double>::quiet_NaN();  ///< Applied; NaN: it can't say.
  double gain_db = std::numeric_limits<double>::quiet_NaN();      ///< Applied; NaN: it can't say.
  /// Why the window, exposure, gain or frame rate differ from what was asked, for people ("exposure
  /// limited by the frame rate"); empty when they don't.
  std::string note;
};

/// Whether the exposure (ms) or gain (dB) a camera applied is not what was asked. A camera rounds to its steps, so
/// a few µs or hundredths of a dB are no difference; a value it can't say (NaN) is none.
[[nodiscard]] inline bool exposure_differs(double asked_ms, double applied_ms) {
  return std::isfinite(applied_ms) && std::abs(applied_ms - asked_ms) > std::max(0.005, 0.005 * asked_ms);
}
[[nodiscard]] inline bool gain_differs(double asked_db, double applied_db) {
  return std::isfinite(applied_db) && std::abs(applied_db - asked_db) > 0.05;
}

/// The note of a simulated camera's report (CameraReport::note): what it limited of what was asked,
/// a window the sensor can't give or a frame rate the exposure doesn't allow, joined by "; ". `asked_roi`
/// empty: the whole sensor was asked for.
[[nodiscard]] std::string simulated_camera_note(const Rect& asked_roi, const Rect& roi, double asked_rate, double rate);

/// The fixed list of capabilities (spec 12.2).
struct Capabilities {
  bool seekable = false;
  bool movable_roi = false;
  bool exposure_control = false;
  bool hardware_timestamps = false;
  bool illuminator_geometry = false;
};

/// How a source paces frames.
enum class Pacing : std::uint8_t {
  RealTime,  ///< Frames come at the camera's rate; if processing falls behind, the live path skips.
  AsFastAsPossible,  ///< Offline: every frame is processed, as fast as the machine allows.
};

/// A source is a component (PLUGINS-SPEC 25.6): registered with its family, `cameras` for one that delivers the cameras'
/// frames, and its method, and told its ID by the registry that makes it (Component::id(): "oi.cameras.webcam",
/// "spinnaker.cameras"). Its settings are under settings_prefix().
class FrameSource : public Component {
 public:
  virtual ~FrameSource() = default;

  /// Where its own settings are (PLUGINS-SPEC 25.4): "source.<its ID without the core's oi>.", so "source.cameras.webcam." and
  /// "source.spinnaker.cameras.". A source says no path of its own: it makes each from this.
  [[nodiscard]] std::string settings_prefix() const { return settings_address("source", id()); }
  [[nodiscard]] virtual std::vector<CameraInfo> cameras() const = 0;
  [[nodiscard]] virtual Capabilities capabilities() const { return {}; }
  /// Which camera and region shows each eye (the first, when several cameras see one).
  [[nodiscard]] virtual std::array<EyeRegion, kEyeCount> eye_mapping() const = 0;
  /// Every view (PLUGINS-SPEC 19.4): each eye as each camera sees it, with its region, the left
  /// eye's first. Default: the eyes eye_mapping() gives, one view each.
  [[nodiscard]] virtual std::vector<EyeRegion> views() const;
  /// The eye camera `camera` sees (0 left, 1 right), as its views say; −1 when it sees both, or none.
  [[nodiscard]] int eye_seen_by(int camera) const;
  /// Optional (PLUGINS-SPEC 8.15): what camera `camera` is and what it applied of what was asked of it
  /// (source.describe gives it to interfaces). Called from any thread, while the source runs or is
  /// being opened: it must not block, so a source whose own lock is held through open() keeps the
  /// report under another. Default: none (a camera or file that can't say).
  [[nodiscard]] virtual std::optional<CameraReport> report(int camera) const { return std::nullopt; }
  /// Frames a camera took that never reached grab(), by what its driver knows of why, counted since the source started.
  struct CameraLossCounts {
    std::uint64_t incomplete = 0;  ///< arrived with data missing (the cable, the USB link): thrown away
    std::uint64_t no_buffer = 0;   ///< the driver had no free buffer for it, or it never arrived whole
    std::uint64_t dropped = 0;     ///< taken off the driver's queue before grab() asked for it: the engine too slow to read
    std::uint64_t overflow = 0;    ///< never sent: the camera's own queue overflowed, the link not taking its frames fast enough
  };
  /// Optional (D560): whether the cameras take each frame together, one triggering the others, so the frames of a set are the
  /// ones with the same `frame_number`. A source whose cameras run on their own clocks says false: the engine then makes the sets by
  /// time, each of the first camera's frames with each other camera's nearest within half a period, and a frame in no set is still
  /// recorded. Default: together (one camera, a simulation, a file; what every source did before it could say).
  [[nodiscard]] virtual bool cameras_triggered_together() const { return true; }
  /// A camera's clock read at a known moment of the engine's (D560): `camera_time` is its `hw_timestamp` clock, latched between
  /// `host_before` and `host_after` on now()'s clock; `count` tells a new one from the last.
  struct ClockLatch {
    double camera_time = 0;
    double host_before = 0;
    double host_after = 0;
    std::uint64_t count = 0;
  };
  /// Optional (D560): camera `camera`'s newest clock latch, for mapping its clock onto the engine's without the frames' transfer
  /// delay. The source latches on its own (on the camera's thread, every second or so); this only reads the newest. Called from
  /// the engine's sync thread; must not block. Default: none (the engine fits the frames' earliest arrivals instead).
  [[nodiscard]] virtual std::optional<ClockLatch> clock_latch(int camera) const { return std::nullopt; }
  /// Optional (a file): the number of the frame set at `position` (0 to frame_count() - 1), as its samples' `frame_number` has it and the
  /// events' frame numbers refer to it (SPEC 9.5); increasing with the position. Default: the position (a plain video's frame index from 0).
  [[nodiscard]] virtual std::uint64_t frame_set_at(std::int64_t position) const { return static_cast<std::uint64_t>(std::max<std::int64_t>(position, 0)); }
  /// Optional: camera `camera`'s losses as its driver counts them, to say why frame numbers jumped (the engine's `frames` log
  /// entries). Called from any thread, about once a second and from status; must not block. Default: none (can't say).
  [[nodiscard]] virtual std::optional<CameraLossCounts> camera_loss_counts(int camera) const { return std::nullopt; }

  /// Declares the source's own settings, the extras (under settings_prefix()). The standards it offers are the core's
  /// (D538, standard_settings.hpp): frame_rate_limits() and camera_controls() say which, with their limits, and
  /// declare_source_settings() declares both, and refuses a source that declares anything outside its address.
  virtual void declare_settings(Settings& settings) {}
  /// The standard `<its address>frame_rate` (Hz) and its limits; none: the source has no rate of its own to set.
  [[nodiscard]] virtual std::optional<NumberLimits> frame_rate_limits() const { return std::nullopt; }
  /// The standard `<its address>trigger` (D585): whether the cameras are triggered together by hardware (true) or each runs free on its own clock
  /// (false), with its default; none: the source can't say or choose (a webcam, a headset, a file). Where it is declared, cameras_triggered_together()
  /// should follow it. What it does is the source's own.
  [[nodiscard]] virtual std::optional<bool> trigger_default() const { return std::nullopt; }
  /// Typical modes of the source's cameras (D585), each an image size and a frame rate picked together in the Rig's Cameras card, with
  /// "Custom" after them; they travel with the frame rate standard (`ParamDesc::modes`). Default: none, only Custom. Not checked against the
  /// limits: a camera gives the nearest it has.
  [[nodiscard]] virtual std::vector<CameraMode> frame_modes() const { return {}; }
  /// What camera `camera` offers of the standard per-camera settings, `<its address>camera<N>.*`; none: the source has no such
  /// camera slot. Asked for each of kMaxCameras slots, whatever the rig's count.
  [[nodiscard]] virtual std::optional<CameraControls> camera_controls(int camera) const { return std::nullopt; }

  /// Optional (PLUGINS-SPEC 9.1): the outputs the source gives besides its images, declared as a
  /// frame-set step declares them (provide<T>(), describe()). Called whenever the pipeline is built
  /// (a profile loading, a source chosen, Start), so what it gives may follow settings that apply
  /// at Start. Its settings are declare_settings()'s. Default: none.
  virtual void declare(Declarations& d) {}
  /// For each frame set, on the live thread, before the frame-set steps: writes the outputs it
  /// declared for the set's frames (found by their numbers, times or positions). Called only when
  /// it declared some. Must not block, nor allocate after a run's first frame (a recording maps its
  /// columns then): what came with each frame is the source's to keep until then.
  virtual void write(const FrameSet& set, SampleBlock& sample) {}

  /// Whether to keep color (SPEC 8.1): called by the engine when tracking starts, before open(),
  /// with true when a step of the profile uses color. Cameras that give color (CameraInfo::color)
  /// then fill yuv420 frames; otherwise every frame is gray8, and nothing is spent on color.
  /// Default: ignored (cameras that give only luminance).
  virtual void set_color(bool color) {}

  /// Takes the hardware (opens the camera). Called by the engine when tracking starts, before it
  /// asks for the frame sizes, and never before: choosing a source (a profile, the source list)
  /// must not touch the device (UI-SPEC 4). Throws with a clear message if the device can't be
  /// opened. close() gives it back when tracking stops. Sources without hardware need neither.
  virtual void open() {}
  virtual void close() {}
  virtual void start(Pacing pacing) { pacing_ = pacing; }
  /// Makes blocked grab() calls return false soon.
  virtual void stop() {}

  /// Fills `frame` with the next image of `camera`: pixels (resize() first) and info. Blocks until
  /// it's due. Returns false when stopped or when a non-looping source ends.
  virtual bool grab(int camera, Frame& frame) = 0;

  // Seekable sources only (capabilities().seekable).
  [[nodiscard]] virtual std::int64_t frame_count() const { return 0; }
  [[nodiscard]] virtual std::int64_t position() const { return 0; }
  virtual void seek(std::int64_t position) {}
  virtual void set_paused(bool paused) {}
  [[nodiscard]] virtual bool paused() const { return false; }
  virtual void set_looping(bool looping) {}

  /// Optional (cameras with a movable ROI): one frame of the whole sensor, taken now, in the sensor's own axes (`info().roi` the whole
  /// sensor), without changing the ROI the camera streams: Center eyes finds the eye in it when the frame the pipeline has does not show
  /// it (UI-SPEC 5.2, D583). It is called from a command's thread while the cameras run; a source that can only give it by moving its
  /// window may let the frames of other parts of the sensor reach the pipeline for a moment, but never stops the stream (a camera that
  /// can't change the size of its window while it streams takes the sensor in tiles: the Teledyne cameras). Returns false when this
  /// camera never can (no movable ROI, no such camera); throws std::exception, whose text says why, when it can but did not this time
  /// (the cameras are not open, the camera did not answer): the reason is shown to the person.
  virtual bool grab_full_frame(int camera, Frame& frame) { return false; }

  /// The subject of a source that simulates the eyes (simulated_subject.hpp): what a calibration's
  /// targets are shown to, which looks at them. nullptr: a real camera or a recording, whose subject
  /// sees the targets on their own.
  virtual SimulatedSubject* subject() { return nullptr; }

  /// A calibration target is shown (or hidden) on a display the source draws (PLUGINS-SPEC 20.4): the
  /// Fick angles of the line of sight to it from the point between the eyes (h right, v up), on a
  /// screen square to straight ahead at `distance_mm` from that point; kFarAway: so far that both eyes
  /// look along that line. `eyes`: the eyes that see it, the run's choice: a headset, which shows each
  /// eye its own image, draws it for those only; the other eye is still measured. Called beside
  /// subject()'s look_at, which is for a source that simulates the eyes; cameras ignore it.
  virtual void show_target(bool visible, double h_deg, double v_deg, double distance_mm, TargetEyes eyes) {}
  /// The luminance of the display behind the targets (a fraction of its range, 0 black to 1 white; the calibration's `calibration.background`, CalibrationBackground),
  /// asked as it changes while a run shows its targets. A source that draws a display (a headset) shows it; the others ignore it.
  virtual void show_background(double level) {}
  /// Whether show_target puts the targets where the subject sees them (a headset's displays): then no
  /// screen of the app's shows them (calibration.status: shown_by "source"), and its window stays free
  /// to watch the procedure.
  [[nodiscard]] virtual bool draws_targets() const { return false; }
  /// Whether the target show_target last asked for is where the subject sees it yet: a headset's
  /// display opens with the first target, which takes a moment (a calibration's settle starts once it
  /// is). True for a source that draws none.
  [[nodiscard]] virtual bool target_shown() const { return true; }

  /// Why this source may send no frames while it runs, for people (a headset's cameras while it isn't
  /// worn): said with the tracker's warning that a camera has gone quiet (SPEC 15.2). Empty: nothing
  /// to add to "unplugged or stopped".
  [[nodiscard]] virtual std::string when_no_frames() const { return {}; }

 protected:
  Pacing pacing_ = Pacing::RealTime;

 private:
  friend void check_source_settings(FrameSource& source);
  /// The settings of its own it was last checked on (check_source_settings): kept for as long as it lives, because a
  /// source keeps what it declared on (a pointer, its handles) until it is declared on the engine's.
  std::shared_ptr<Settings> checked_on_;
};

using FrameSourcePtr = std::unique_ptr<FrameSource>;

/// What a camera of the rig would see of a typical subject's eyes, both looking at the display's
/// center (PLUGINS-SPEC 8.9): the previews of Settings, Rig, drawn by a source that simulates eyes.
struct RigPreviewRequest {
  CameraRig camera;  ///< Its lens, mirror and place (focal_px: in an image pixel's, once scaled).
  RigShared shared;  ///< The lights, where the eyes are.
  bool left = false, right = false;  ///< The eyes it sees.
  std::string population_name;       ///< The subject's kind of eye (`subject.population`), drawn in the preview.
  EyePopulation population;          ///< Its globe, with the subject's edits (`population_of`).
  double display_distance = kDefaultDisplayDistanceMm;  ///< mm: where the eyes look, straight ahead.
  int width = 320, height = 240;     ///< The image: the camera's sensor, scaled.
};
struct RigPreviewImage {
  int width = 0, height = 0;
  std::vector<std::uint8_t> pixels;  ///< 8-bit gray, rows packed.
};

/// What camera `camera` of `source` sees, as the rig's `sees` says it ("left eye", "right eye", "both eyes", "face", "scene",
/// "retina", "nothing"): from its role and its views.
[[nodiscard]] std::string camera_view_of(const FrameSource& source, int camera);

/// A source as it registers (PLUGINS-SPEC 17, 25.6), the core's and a plugin's alike: what a profile's source type names, and
/// what `source.set` chooses.
struct SourceInfo {
  static constexpr const char* kKind = "source";
  static constexpr const char* kArea = "source";
  std::string family;       ///< What it measures: "cameras" for one that delivers the cameras' frames.
  std::string method;       ///< "webcam"; a plugin's only source of a family may have none ("spinnaker.cameras").
  std::string description;  ///< What it is, for the help.
  /// Makes the source from the profile's source object ({"type": its ID, …}) with `cameras` cameras (PLUGINS-SPEC 8.15): the rig's
  /// count, given as a value. 0: the type's own count. Opens no device (FrameSource::open() does); throws with a clear message if it
  /// can't be made. A count outside min_cameras to max_cameras never reaches it; a source whose cameras are a file's (the
  /// videos, the samples) checks the count against the file's.
  std::function<FrameSourcePtr(const nlohmann::json& spec, int cameras)> create;
  /// Optional: the devices connected now, for the command source.devices: {"devices": [{"title":
  /// "Blackfly S BFS-U3-16S2M", "detail": "serial 12345", …}]}, each with its own fields too; an
  /// interface shows the title and the detail.
  std::function<nlohmann::json()> devices;
  std::string title;    ///< For people, in the source list: "Realistic synthetic eyes". Empty: the ID.
  std::string summary;  ///< One line under the title: what it is. Empty: none.
  /// Optional, for a source that simulates eyes: draws what a camera of a rig would see (rig.preview).
  std::function<RigPreviewImage(const RigPreviewRequest&)> preview;
  /// How many cameras this kind of source can have: the rig's count must be in this range, and a profile that asks for another doesn't
  /// load, with the reason (the synthetic eyes two at most, a headset two, a webcam one).
  int min_cameras = 1;
  int max_cameras = kMaxCameras;
  /// Its source object names files (the videos, a recording): not a camera type a new profile starts from, whose files are the
  /// person's, and not one `source.set` chooses (playback.videos and playback.open open files, on the engine's computer only).
  bool files = false;
  /// What its source object holds besides "type" ("files", "frame_rate"): the keys `create` reads. One that is not here
  /// is refused by source.set, and a profile that has one loads and says so (docs/interfaces.md, rule 1).
  std::vector<std::string> object_keys;
  std::string id;  ///< Composed by the registry (PLUGINS-SPEC 25.2): "oi.cameras.webcam".
};

/// The sources: the core's (register_builtin_sources) and those of the plugins that are on (registry.hpp).
class SourceRegistry : public ComponentRegistry<SourceInfo> {
 public:
  static SourceRegistry& instance();
};

/// The source of a profile that names none, and the one a tracker starts with: the basic synthetic eyes.
inline constexpr const char* kDefaultSource = "oi.cameras.synthetic";
/// The core's two sources that play files in place of the cameras (SPEC 16): videos, one for each camera, and a recorded
/// session. What plays is named by its source's ID (a playback's `kind`): one of these, or a file reader's.
inline constexpr const char* kVideoSource = "oi.cameras.video";
inline constexpr const char* kRecordingSource = "oi.cameras.recording";

/// Registers the core's sources (the synthetic and the rendered eyes, the sample videos, videos, a recording, a webcam, the
/// latency test's), once; load_plugins() calls it first, as for the core's stages.
void register_builtin_sources();

}  // namespace oi
