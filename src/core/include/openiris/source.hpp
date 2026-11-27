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

#include "openiris/frame.hpp"
#include "openiris/frameset.hpp"
#include "openiris/registry.hpp"
#include "openiris/rig.hpp"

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

class FrameSource {
 public:
  virtual ~FrameSource() = default;

  [[nodiscard]] virtual std::string name() const = 0;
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

  /// Declares the source's own settings (under "source.<name>.").
  virtual void declare_settings(Settings& settings) {}

  /// The eye population the source draws its eyes from (PLUGINS-SPEC 8.5.4), by name: the rendered eyes' is the
  /// schematic eye. The subject's population follows it when the source is chosen; a camera that sees a real
  /// subject says none: the profile's (`subject.population`) holds.
  [[nodiscard]] virtual std::string eye_population() const { return {}; }

  /// What the source knows of camera `camera`'s place and lens (PLUGINS-SPEC 8.9): the rendered
  /// eyes and the synthetic eyes know theirs exactly, a headset may. The rig starts from it where the
  /// profile gives none; none: the rig's defaults.
  [[nodiscard]] virtual std::optional<CameraRig> camera_rig(int camera) const { return std::nullopt; }
  /// What names camera `camera`: the source and the camera ("spinnaker/12345678" by serial,
  /// "synthetic/0" by its place); a source whose geometry follows its settings says which
  /// ("rendered/goggles/one per eye/0"). Named differently, a camera's rig starts again from the
  /// source's unless it was set (sync_rig). Empty: a recording playing gives its own rig.
  [[nodiscard]] virtual std::string camera_key(int camera) const { return name() + "/" + std::to_string(camera); }
  /// What the source knows of what its cameras share: the lights, where the eyes are. None: the
  /// defaults (no lights, 63 mm between the eyes).
  [[nodiscard]] virtual std::optional<RigShared> rig_shared() const { return std::nullopt; }
  /// What names the rig, for what its cameras share ("spinnaker", "rendered/goggles/one per eye"):
  /// named differently, it starts again from the source's. Empty: a recording playing.
  [[nodiscard]] virtual std::string rig_key() const { return name(); }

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

  /// Optional (cameras with a movable ROI): one frame of the whole sensor, taken now, without
  /// changing the ROI the camera streams. Used to center the ROI on the eye (UI-SPEC 5.2). A real
  /// camera may reconfigure briefly to take it. Returns false if the source can't.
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
  /// screen of the app's shows them (calibration.status: drawn_by_source), and its window stays free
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
};

using FrameSourcePtr = std::unique_ptr<FrameSource>;

/// What a camera of the rig would see of a typical subject's eyes, both looking at the display's
/// center (PLUGINS-SPEC 8.9): the previews of Settings, Rig, drawn by a source that simulates eyes.
struct RigPreviewRequest {
  CameraRig camera;  ///< Its lens, mirror and place (focal_px: in an image pixel's, once scaled).
  RigShared shared;  ///< The lights, where the eyes are.
  bool left = false, right = false;  ///< The eyes it sees.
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

/// A template (PLUGINS-SPEC 8.15) read from what `source` knows of its cameras: how many it has, each one's place (the rig a source
/// gives, camera_rig(), else the default for the eye it sees) and what it sees, the lights it gives, and the eye population it draws.
/// How a kind of source gave its geometry before templates; a template built from it is what a person applies.
[[nodiscard]] RigTemplate rig_template_of(std::string name, std::string description, const FrameSource& source);

/// A kind of source added by a plugin (PLUGINS-SPEC 17), or the core's rendered eyes: a profile's
/// source type, and the command source.<name> that chooses it. The core's other sources (synthetic,
/// samples, video, recording, webcam) are in core_source_types(), with no command of their own to choose them.
struct SourceInfo {
  std::string name;         ///< "spinnaker": the profile's source type.
  std::string description;  ///< The help of source.<name>.
  /// Makes the source from the profile's source object ({"type": name, …}) with `cameras` cameras (PLUGINS-SPEC 8.15): the rig's
  /// count, given as a value. 0: the type's own count. Opens no device (FrameSource::open() does); throws with a clear message if it
  /// can't be made. A count outside min_cameras to max_cameras never reaches it; a source whose cameras are a file's (the
  /// videos, the samples) checks the count against the file's.
  std::function<FrameSourcePtr(const nlohmann::json& spec, int cameras)> create;
  /// Optional: the devices connected now, for the command <name>.list: {"devices": [{"title":
  /// "Blackfly S BFS-U3-16S2M", "detail": "serial 12345", …}]}, each with its own fields too; an
  /// interface shows the title and the detail.
  std::function<nlohmann::json()> list;
  std::string title;    ///< For people, in the source list: "Realistic synthetic eyes". Empty: the name.
  std::string summary;  ///< One line under the title: what it is. Empty: none.
  /// Optional, for a source that simulates eyes: draws what a camera of a rig would see (rig.preview).
  std::function<RigPreviewImage(const RigPreviewRequest&)> preview;
  /// How many cameras this kind of source can have: the rig's count must be in this range, and a profile that asks for another doesn't
  /// load, with the reason (the synthetic eyes two at most, a headset two, a webcam one).
  int min_cameras = 1;
  int max_cameras = kMaxCameras;
  /// Its templates (PLUGINS-SPEC 8.15), given the profile's source object: the arrangements of the rig it knows, named for people;
  /// the first is the default. Empty (or unset): it has none.
  std::function<std::vector<RigTemplate>(const nlohmann::json& spec)> templates;
  /// Its source object names files (the videos, a recording): not a camera type a new profile starts from, whose files are the person's.
  bool files = false;
};

/// The core's own sources, built by name, with no command to choose them: synthetic, samples, video, recording and webcam,
/// as the registry's entries are (their title, summary, limits and templates).
[[nodiscard]] const std::vector<SourceInfo>& core_source_types();
/// The kind of source named `name`: the core's or a plugin's that is on.
[[nodiscard]] std::optional<SourceInfo> source_type(const std::string& name);

/// The sources of the plugins that are on (registry.hpp), and the core's own that draw rig
/// previews: the rendered eyes.
class SourceRegistry : public Registry<SourceInfo> {
 public:
  static SourceRegistry& instance();
};

/// Registers the core's sources that go through the registry (the rendered eyes,
/// RENDERED-EYE-SPEC), once; load_plugins() calls it first, as for the core's stages.
void register_builtin_sources();

}  // namespace oi
