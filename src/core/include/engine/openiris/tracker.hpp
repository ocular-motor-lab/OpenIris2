// The engine (spec 7): frame source → frame pool → sync → live path and recording path.
//
// Threads (spec 7.3):
//   one per camera   grab frames into the pool                       highest priority
//   sync             group all cameras' frames by frame number        high
//   live             run both eyes' pipelines (in parallel), publish  highest
//   analysis         analysis steps, on a copy of every sample     high
//   recorder         write frames and data (see recording.hpp)        high / normal
//
// The live path takes the newest FrameSet (a stale one is skipped and counted); the recording
// path gets every FrameSet. Everything else (UI, traces, recording of samples) reads the published
// sample afterwards. All actions are commands (spec 14.1).
#pragma once

#include <array>
#include <cmath>
#include <atomic>
#include <deque>
#include <functional>
#include <initializer_list>
#include <limits>
#include <map>
#include <memory>
#include <condition_variable>
#include <mutex>
#include <shared_mutex>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "openiris/analysis.hpp"
#include "openiris/calibration.hpp"
#include "openiris/calibration_file.hpp"
#include "openiris/fixations.hpp"
#include "openiris/calibration_run.hpp"
#include "openiris/clock.hpp"
#include "openiris/commands.hpp"
#include "openiris/frame.hpp"
#include "openiris/log.hpp"
#include "openiris/lookahead.hpp"
#include "openiris/output_store.hpp"
#include "openiris/pipeline.hpp"
#include "openiris/step_timing.hpp"
#include "openiris/steps.hpp"
#include "openiris/playback.hpp"
#include "openiris/profiles.hpp"
#include "openiris/queue.hpp"
#include "openiris/recording.hpp"
#include "openiris/sample.hpp"
#include "openiris/settings.hpp"
#include "openiris/source.hpp"
#include "openiris/state.hpp"

namespace oi {

struct LatencyStats {
  std::size_t count = 0;
  double median = kNaN;  ///< seconds
  double p99 = kNaN;
  double p999 = kNaN;
  double max = kNaN;
};

struct TrackerStats {
  State state = State::Idle;
  bool finished = false;                   ///< A non-looping source ended and every frame was processed.
  std::string source;
  std::vector<std::uint64_t> grabbed;      ///< Frames per camera.
  std::vector<std::uint64_t> camera_gaps;  ///< Missing frame numbers per camera: every frame lost before tracking.
  /// Per camera, seconds since its last frame while tracking live cameras (0 otherwise, and for a
  /// file): one unplugged, a headset taken off. Past 2 s, a log entry of the cameras (SPEC 15.2).
  std::vector<double> no_frames_s;
  std::string no_frames_hint;  ///< Why the source may send none, for people (FrameSource::when_no_frames).
  /// Of the camera gaps, per camera, frames lost because no pool frame was free when the camera
  /// had one; the rest the camera itself (or its cable, driver) lost.
  std::vector<std::uint64_t> lost_no_free_frame;
  /// Of those, frames lost while the recording's queue held most of the pool: recording fell behind.
  std::uint64_t lost_recording_behind = 0;
  std::uint64_t pool_exhausted = 0;        ///< Times a camera waited for a free frame (200 µs each), not frames.
  std::uint64_t framesets = 0;
  std::uint64_t unpaired = 0;              ///< Frames dropped for want of a partner: another camera had none of that number.
  /// Frames that never reached tracking or the recording, by cause, as the log's `frames` entries and the recording's
  /// summary.frames_lost count them: lost by the cameras (their own gaps); for want of a free frame while the recording held the
  /// pool, or otherwise (a waiting camera's gaps, and the other cameras' frames left without partners meanwhile); and without a
  /// partner for no such reason (a follower that missed a trigger). What to show people; the counters above are the raw ones.
  struct FramesLost {
    std::uint64_t camera = 0, recording_behind = 0, no_free_frame = 0, unpaired = 0;
    /// What the cameras' drivers say (where they can): frames that arrived incomplete, that found no free driver buffer or
    /// never arrived whole, and that the driver dropped before the engine read them; and what the cameras say they never sent
    /// (their own queue overflowed: the link too slow). Not part of total(): they explain `camera`, and count the same frames.
    std::uint64_t camera_incomplete = 0, camera_no_buffer = 0, camera_dropped = 0, camera_overflow = 0;
    [[nodiscard]] std::uint64_t total() const { return camera + recording_behind + no_free_frame + unpaired; }
  } frames_lost;
  std::uint64_t live_processed = 0;
  std::uint64_t live_skipped = 0;          ///< Dropped before the live path got to them: it fell behind by more than engine.live_lag.
  std::uint64_t analysis_dropped = 0;      ///< Samples the analysis steps missed (their queue was full).
  /// Samples the steps that read ahead missed (their queue was full): those samples never got their
  /// outputs, nor reached the consumers waiting for them (PLUGINS-SPEC 23.3).
  std::uint64_t ahead_dropped = 0;
  double frameset_rate = 0.0;              ///< Hz, last second: frame sets, one frame from each camera.
  /// Hz, last second: each camera's own rate, from its frame numbers and its own clock (hw_timestamp), steady however the frames
  /// arrive; where those don't tell (no clock, numbering restarted), the arrival rate.
  std::vector<double> camera_rate;
  /// Hz, last second: each camera's frames as they reach the engine. Below the camera's rate while the engine is held up (its
  /// driver keeps the frames), above it while it catches up.
  std::vector<double> camera_arrival_rate;
  double live_rate = 0.0;                  ///< Hz, last second.
  LatencyStats latency;                    ///< Arrival → published, last 10 000 samples.
  double process_time_median = kNaN;       ///< Pipeline time per FrameSet, seconds.
  std::size_t pool_in_use = 0;
  std::size_t pool_capacity = 0;
  /// The pool's frames: yuv420 (room for color) only when a step uses color and a camera gives it.
  PixelFormat pool_format = PixelFormat::Gray8;
  bool recording = false;
  std::string recording_folder;
  double recording_started = kNaN;         ///< now() when the recording started; NaN when not recording.
  RecorderStats recorder;
  // While recording (NaN otherwise), checked once a second: the recording's drive.
  double disk_free_bytes = kNaN;           ///< Free on it.
  double recording_bytes_per_second = kNaN;  ///< Written onto it, the last seconds.
  /// At that rate, until the recording stops by itself for want of space (recording.keep_free_mb,
  /// or ten seconds of recording, is kept free so its files close whole).
  double disk_seconds_left = kNaN;
  bool seekable = false;
  bool paused = false;
  std::int64_t position = 0;
  std::int64_t frame_count = 0;
  /// What plays in place of the cameras (SPEC 16), by its source's ID: "oi.cameras.video", "oi.cameras.recording" or a file
  /// reader's ("omlab.cameras"); empty for the cameras.
  std::string playback;
  std::string playback_name;  ///< The recording's session, or the videos' file names.
  std::string playback_title;  ///< What kind of recording plays, for people ("OMLab Mobile recording").
  bool reprocessing = false;  ///< From start to end into a new session: no scrolling.
  bool teaching = false;      ///< From start to end for a calibration taught by the reference (OMLAB-SPEC 5.1).
  bool playback_calibrated = false;  ///< A model was fitted on the file playing: it holds for every frame (SPEC 16.9).
  std::string error;
};

/// What a camera can see (UI-SPEC 5.2, setting rig.camera<N>.sees): "left eye", "right eye",
/// "both eyes", "face", "scene", "retina", "nothing", and any view a plugin registers (at startup,
/// before sources are created).
std::vector<std::string> camera_views();
void register_camera_view(const std::string& name);
/// An image the source's cameras give (PLUGINS-SPEC 3.2), and which cameras give it, for people.
struct CameraImage {
  std::string id;    ///< "oi/image/eye", "oi/image/face", "oi/image/color"
  std::string note;  ///< "Camera 0: left eye; Camera 1: right eye"
};
/// The images a source's cameras give, as each camera sees now (`settings`' rig.camera<N>.sees, else
/// as the source maps it): `oi/image/eye` from a camera on an eye, `oi/image/<what it sees>` from one that
/// sees more (a face, a scene), `oi/image/color` beside them from one that gives it. Each ID once.
std::vector<CameraImage> camera_images(const FrameSource& source, const SettingsSnapshot& settings);

/// The newest published sample and the frames it was measured on, one per camera (empty where a
/// camera had none), so an overlay drawn from the sample sits on its own frame (ENGINE-SPEC 5.8).
struct Display {
  SampleRef sample;
  std::vector<FrameRef> frames;
};

/// Live traces (ENGINE-SPEC 5.10): each row's time and frame set, and a column of numbers per name, named like the samples file's
/// columns ("left_pupil_center_x"), NaN where nothing was measured.
struct Traces {
  /// Each row's time: the set's (SampleInfo::time, SPEC 9.5), in seconds from the source's first set: the real time of the
  /// measurement and what a plot draws by, 0 being the newest row's. NaN where no camera gave a time (no row is drawn).
  std::vector<double> time;
  /// Each row's frame set (its number, the samples' `frame_number`), increasing within a run: the key a client that mirrors the
  /// traces asks for new rows by. (When a row arrived is not kept: it is for debugging, and in `_frames.tsv`.)
  std::vector<std::uint64_t> frame_number;
  /// While a file plays (SPEC 16): each row's time in the file (its frame's), so the Monitor
  /// follows the file through pauses and seeks; NaN for live cameras.
  std::vector<double> file_t;
  /// And each row's frame in the file (-1 live): rows of frames apart in it aren't joined.
  std::vector<std::int64_t> position;
  /// Every how many rows one was kept (thinned to at most max_points): 1 when all were.
  std::size_t stride = 1;
  /// trace_of_file: the time in the file of the frame shown (the newest row's); NaN otherwise.
  double file_now = std::numeric_limits<double>::quiet_NaN();
  std::vector<std::string> names;
  std::vector<std::vector<float>> columns;  ///< One per name, as long as time.
  /// A column by name, or nullptr if the traces don't keep it.
  [[nodiscard]] const std::vector<float>* column(const std::string& name) const {
    for (std::size_t i = 0; i < names.size(); ++i) {
      if (names[i] == name) return &columns[i];
    }
    return nullptr;
  }
};

/// How much of a file's traces is kept around the frame shown (SPEC 16, UI-SPEC 6.1): this much of
/// the file before it and after it, whenever it was processed: four times the Monitor's longest
/// window (the PI, 2026-11-17: "4x that before and after"). Live, the last kTraceHistorySeconds.
inline constexpr double kTraceFileSpanSeconds = 40.0;

/// How long a step's time is averaged over, and how much of it each ring keeps (SPEC 17.3): `pipeline.timing`'s default window. The PI,
/// 2026-11-30: the last 10 seconds, whatever the frame rate.
inline constexpr double kStepTimingSeconds = 10.0;

/// How much of the live traces is kept (UI-SPEC 6.1, D592): the Monitor's longest window (20 s) with room to scroll back while paused.
inline constexpr double kTraceHistorySeconds = 60.0;

/// The rows [first, end) of the newest run whose set time is in [`from`, `until`] (rows in the order they arrived, `time(i)` each one's
/// time): what a paused Monitor shows of a window it has scrolled to.
std::pair<std::size_t, std::size_t> rows_between(const std::function<double(std::size_t)>& time, std::size_t count, double from,
                                                 double until);

/// The first of the rows that hold the last `seconds` of the set time (rows given in the order they arrived, `time(i)` each
/// one's time): from the newest back, while the times go back by at most `seconds` and don't turn (a camera that started over
/// ends it). `count` when the newest has no time (NaN).
std::size_t first_row_of_last(const std::function<double(std::size_t)>& time, std::size_t count, double seconds);

/// The rows of a file's traces around the frame shown (rows given in the order they arrived, the
/// newest the frame shown, `file_t(i)` each one's time in the file): those within `before` and
/// `after` of it in the file, in the file's order, the newest of each frame. `now` is set to the
/// frame shown's time (NaN: no file).
std::vector<std::size_t> file_window_rows(const std::function<double(std::size_t)>& file_t, std::size_t count,
                                          double before, double after, double& now);

/// The statistics from the status command's reply (a remote interface): what it has.
TrackerStats stats_from_json(const Json& status);
/// A state from its name ("tracking"); Idle for anything else.
State state_from_string(const std::string& name);

class Tracker {
 public:
  Tracker();
  ~Tracker();
  Tracker(const Tracker&) = delete;
  Tracker& operator=(const Tracker&) = delete;

  Settings& settings() { return settings_; }
  StateMachine& states() { return states_; }
  CommandRegistry& commands() { return commands_; }
  [[nodiscard]] State state() const { return states_.state(); }

  /// Replaces the frame source (only while idle). Declares its settings, under the address its ID gives: a source its
  /// registry made (SourceRegistry::create) was told its ID, and one made by hand is told the ID it is registered under
  /// first (SourceRegistry::tell); one with no ID is refused. A file playing in place of the cameras (open_videos,
  /// open_file) closes: this chooses the profile's cameras.
  void use_source(FrameSourcePtr source);
  [[nodiscard]] FrameSource* source() { return source_.get(); }

  // Playback and reprocessing (SPEC 16). Local only: their commands are refused remotely.
  /// Videos replace the cameras of the profile's source, one per camera, in camera order (SPEC
  /// 16.1). The profile isn't changed: its camera views, eye regions and models stay.
  void open_videos(const std::vector<std::string>& files, bool loop = true);
  /// A recording becomes the source: an OpenIris recording's folder (SPEC 16.2: its frames, what
  /// each camera saw, its eye regions, its events and its calibration models; the profile's are
  /// set aside until close_playback()), or a file a plugin reads (SPEC 16.8: its frames, what its
  /// cameras saw, its own outputs and messages; the profile's models stay). With `as_recorded`
  /// (OpenIris recordings only), also loads the profile "As recorded" (its stages, plugins and
  /// settings).
  void open_file(const std::string& path, bool as_recorded = false, bool loop = true);
  /// Back to the profile's cameras, with its camera views, eye regions and models.
  void close_playback();
  /// What plays in place of the cameras: null, or {"kind": the ID of the source that plays ("oi.cameras.video",
  /// "oi.cameras.recording" or a file reader's, "omlab.cameras"), "files" or "folder", "session" and "title", "reprocessing"}.
  [[nodiscard]] Json playback() const;
  /// Reprocesses from start to end into a new session (SPEC 16.5): {"path"} or {"files"} (or
  /// what's open), "name" (default "reprocessed"), "as_recorded", "profile" (loaded first).
  /// Returns the session's folder at once; stats().finished says when it's done.
  std::string reprocess(const Json& params);

  /// Starts tracking. With a record name, recording starts with the very first frame (used for
  /// offline processing, where frames flow immediately).
  void start(Pacing pacing = Pacing::RealTime, const std::string& record_name = {});
  void stop();
  /// Starts recording into <recording.folder>/<name>_<date-time>/. Returns the folder.
  std::string start_recording(const std::string& name = {});
  void stop_recording();
  /// Whether the next recording fits and keeps up (the query recording.check): the recordings
  /// folder's drive, its free space as minutes of recording at the current cameras and format,
  /// how fast it writes (measured in the background, never while recording), whether it's a USB
  /// drive or synced; "level" ok, warn or bad, and "problems" [{level, text}] for people. At
  /// most once a second; between, the last answer.
  [[nodiscard]] Json recording_check();

  void add_event(const std::string& source, const std::string& message);
  /// The same, for an event about a given frame (analysis steps: the frame of the sample).
  void add_event(const std::string& source, const std::string& message, std::uint64_t frame_number);
  /// Any event, as made; `time` is set to now if it's NaN, `happened` to `time`. One with no type is a
  /// log entry (its `source` is the log's category, `level` the line's); one with a type is a
  /// pipeline output, a component's event (its fields, and when it happened): it goes to the
  /// recording's events file if the record list has its type, never to the log (PLUGINS-SPEC 3.9).
  void add_event(Event e, LogLevel level = LogLevel::Info);
  /// The frame a log entry made now is on: the latest, while tracking; 0 when there is no timeline.
  [[nodiscard]] std::uint64_t timeline_frame() const;

  // Profiles (spec 13.1).
  [[nodiscard]] std::vector<ProfileInfo> profiles() const;
  /// Loads a profile by name (built-in or user): source, pipeline, settings. Only while idle.
  /// Returns the settings that couldn't be applied (unknown paths, invalid values).
  std::vector<std::string> load_profile(const std::string& name);
  /// Saves the current source, pipeline and settings as a user profile.
  std::string save_profile(const std::string& name, const std::string& description = {});
  /// The setup in use as a profile file's content (unsaved changes included), named as the loaded profile, with its
  /// description: what Export writes to a file the person chooses (D581). Nothing is written or changed here.
  [[nodiscard]] Json export_profile() const;
  /// A profile's content as a file would hold it, without loading it (D587): the one in use is as export_profile gives it, unsaved
  /// changes included; another is the built-in profile's, the recording's own, or the user's file. Throws for a name not listed.
  [[nodiscard]] Json read_profile(const std::string& name) const;
  /// Adds a profile read from a file to the user's profiles (D581): `profile` is its content (any version this build
  /// opens), `name` the name to keep it under (empty: its own). A built-in name, or one of yours without `replace`,
  /// is refused. Changes nothing of the setup in use; returns the file written.
  std::string import_profile(Json profile, const std::string& name, bool replace);
  /// A new profile from scratch (UI-SPEC 4), loaded and saved as yours: the camera type `type`, the rig that type gives when it is chosen,
  /// no steps, every other setting its default; nothing of the setup in use carries over. Returns its file.
  std::string new_profile(const std::string& name, const std::string& type);
  /// Deletes a user profile (built-in ones can't be).
  void delete_profile(const std::string& name);
  /// Renames a user profile (and its file).
  void rename_profile(const std::string& name, const std::string& new_name);
  /// The description of the profile in use, as written now (profile.describe): saved with it.
  void describe_profile(const std::string& description);
  [[nodiscard]] std::string current_description() const;
  /// The profile in use can only play files (its "video_only"), D617.
  [[nodiscard]] bool video_only() const;
  /// Why tracking.start is refused now (a video-only profile with no file open), or empty.
  [[nodiscard]] std::string start_refused() const;
  [[nodiscard]] std::string current_profile() const;
  /// What changed since the profile was loaded or saved (empty: nothing): "pipeline", "source",
  /// "analysis", "calibration", "record", "monitor", "adjust", or a setting's path. The session's
  /// name and participant aren't counted (they change every recording).
  [[nodiscard]] std::vector<std::string> unsaved_changes() const;

 private:
  /// What a profile holds, as it is now (no name).
  [[nodiscard]] Json profile_content() const;

 public:

  // What the UI shows (UI-SPEC 8.3).
  /// The subject parameters for the Adjust tab: base paths of per-eye settings (or plain paths),
  /// in declaration order: the settings that declare a preview (UI-SPEC 5.3).
  [[nodiscard]] std::vector<std::string> adjust_parameters() const;
  /// The Monitor panels, in order ("monitor.panels"; default: horizontal and vertical).
  [[nodiscard]] std::vector<std::string> monitor_panels() const;
  /// Changes the panels for this session; saved with the profile.
  void set_monitor_panels(std::vector<std::string> panels);
  /// The panels' y axes ("monitor.panels" axes; monitor_axes_problem says the form): fixed ranges
  /// and middles, saved with the profile. Setting them checks them (CommandError).
  [[nodiscard]] Json monitor_axes() const;
  void set_monitor_axes(Json axes);
  /// What "reset" goes back to, when it isn't the default: the value the profile gives a setting
  /// (a per-eye path also matches the profile's base path); for the rig's numbers, which profiles
  /// don't keep, the source's (UI-SPEC 4, Rig). Null: the default.
  [[nodiscard]] Json profile_value(const std::string& path) const;
  /// Those values, {path: value}: the settings the profile sets (a per-eye setting may be set by its
  /// base path), and the source's rig numbers.
  [[nodiscard]] Json profile_values() const;
  /// Moves a camera's hardware ROI so the eye is in its middle (command camera.center_roi).
  Json center_roi(int camera);
  /// The same for every camera (command camera.center_roi without a camera): {"cameras": [{"camera", the new ROI | "skipped" | "error"}]}.
  Json center_rois();
  /// Writes into a pupil threshold (`setting`: one eye's, in one of its views) the gray level the pupil is found at in the picture that eye's
  /// camera gives now, over the eye's region (find_pupil: no size, no other setting; command pupil.measure_threshold). Answers {"setting",
  /// "value", "level_low", "level_high", "at_edge"}; throws, writing nothing, when there is no picture or no pupil in it.
  Json measure_pupil_threshold(const std::string& setting);
  /// The same for every eye's pupil threshold, in each of its views (command pupil.measure_threshold without a setting): {"settings": [{"setting",
  /// "label", "eye", "view", and what the one setting answers | "skipped" | "error"}]}; the others are measured whatever one gives.
  Json measure_pupil_thresholds();
  /// Puts every eye's glint threshold back to the level that is usually right, 250 (command glints.reset_threshold): the same answer's shape.
  Json reset_glint_thresholds();
  /// What the source produces, like a component's contract (PLUGINS-SPEC 2): from its cameras and
  /// what each sees (rig.camera<N>.sees). A camera that sees an eye gives "oi/image/eye" (the eye's image); one
  /// that sees the face, the scene or anything else gives "oi/image/<view>" (the whole frame); every
  /// camera gives "samples" (time stamps). {"id", "outputs": [{"id", "note"}], "cameras": [{"name",
  /// "sees"}]}. Also the command source.describe.
  [[nodiscard]] Json source_contract() const;
  // Steps and connections (PLUGINS-SPEC 18). Each list holds steps ({"step": ID, "component": ID,
  // "inputs": {output ID: step ID or null}}, or a component's ID), kept with every connection and in
  // the order the steps run. Changes only while idle; a change that doesn't fit is refused whole.
  /// The frame-set and eye steps: {"frameset": [...], "eye": [...]}.
  [[nodiscard]] Json pipeline_config() const;
  /// All four lists: {"frameset", "eye", "calibration", "analysis"}.
  [[nodiscard]] Json step_lists() const;
  /// Sets any of the four lists. A step whose component isn't here is refused, unless it's already in
  /// the profile as a missing step, or `keep_missing` (a profile loading): then it's kept, not
  /// run, and tracking doesn't start until it's removed or replaced.
  void set_steps(const Json& lists, bool keep_missing = false);
  /// The steps of the profile whose components aren't here, in their lists' order.
  [[nodiscard]] std::vector<MissingStep> missing_steps() const;
  /// Sets the frame-set and eye steps ({"frameset", "eye"}, either).
  void set_pipeline(const Json& lists);
  /// Adds a step of a component to the list of its kind, its inputs connected by the rule; its ID.
  std::string add_step(const std::string& component);
  /// Removes a step: the inputs it fed connect to another step that produces them, if any.
  void remove_step(const std::string& step);
  /// Connects a step's input (an output ID) to the step it comes from, or none (null).
  void connect_step(const std::string& step, const std::string& input, const Json& from);
  /// Changes a step's component, in its place; returns its ID (the new component's, if free).
  std::string replace_step(const std::string& step, const std::string& component);
  /// Turns a plugin on or off on this computer (PLUGINS-SPEC 21.3): only while not tracking, and
  /// not off while the profile uses it. Returns it as plugins.list lists it.
  Json set_plugin(const std::string& name, bool on);
  /// What of a plugin the profile uses: its steps' IDs, and "the source (type)".
  [[nodiscard]] std::vector<std::string> plugin_uses(const std::string& plugin) const;
  /// pipeline.list: the stages there are, the steps, their order and each input's connection
  /// with the steps that could feed it.
  [[nodiscard]] Json pipeline_list() const;
  /// pipeline.timing: how long each step takes, the mean over the last `seconds` (SPEC 17.3): the live path's frame-set steps, the
  /// slower eye's steps, the calibration's, and the rest, which add up to the process time; and the steps off the live path.
  /// `{"tracking": false}` until tracking has started.
  [[nodiscard]] Json step_timing(double seconds) const;
  /// Where each eye is: the source's mapping, or the eyes.* settings (spec 8).
  [[nodiscard]] std::array<EyeRegion, kEyeCount> eye_mapping() const;
  /// Every view (PLUGINS-SPEC 19.4): each eye as each camera sees it (rig.camera<N>.sees), its region
  /// from the eye's settings, the source's, or half of a camera that sees both eyes; the left
  /// eye's first. eye_mapping() is each eye's first.
  [[nodiscard]] std::vector<EyeRegion> views() const;
  /// The one eye a camera sees as the rig says (rig.camera<N>.sees), not the source's own default: 0 left, 1 right, -1 both or none.
  /// The caller holds the source lock, as for views().
  [[nodiscard]] int eye_seen_by(int camera) const;
  /// The source's cameras as their frames come: the sensors' sizes turned by each camera's rotation (CameraRig::rotation).
  [[nodiscard]] std::vector<CameraInfo> camera_infos() const;
  /// How each camera is mounted as its frames are corrected now (CameraRig::rotation, then mirror's flip left to right):
  /// what the grab threads apply and the views and sizes follow. They change with the settings while idle; while tracking,
  /// in the rebuild that corrects the live path's data with them (remount_camera).
  [[nodiscard]] int camera_rotation(int camera) const;
  [[nodiscard]] bool camera_mirror(int camera) const;
  /// The analysis steps (run on live samples), as set_steps keeps them.
  [[nodiscard]] Json analysis_config() const;
  void set_analysis(const Json& steps);  ///< Only while idle.

  /// What a recording keeps (the profile's record list, PLUGINS-SPEC 3.8): output IDs, or
  /// prefixes ending in "*". Default ["*"]: everything. Applies from the next recording.
  [[nodiscard]] std::vector<std::string> record_outputs() const;
  void set_record_outputs(std::vector<std::string> outputs);
  /// The outputs the steps in use produce (from their declarations), for the recorder: it
  /// writes columns only for those.
  [[nodiscard]] std::vector<std::string> produced_outputs() const;
  /// The columns the next recording's samples file will have: from the steps in use, the record
  /// list and the settings (PLUGINS-SPEC 3.8, 3.10). Empty while the steps don't fit together.
  [[nodiscard]] std::vector<Column> record_columns() const;
  /// What the steps in use declared, in the order they run (PLUGINS-SPEC 3.10).
  [[nodiscard]] std::vector<ComponentDeclaration> declarations() const;
  /// Why the steps in use don't fit together (the load check, PLUGINS-SPEC 5): empty if they do.
  /// Tracking can't start until they do.
  [[nodiscard]] std::vector<std::string> plugin_problems() const;

  // Calibration (PLUGINS-SPEC 8).
  /// The calibration steps, as set_steps keeps them.
  [[nodiscard]] Json calibration_config() const;
  void set_calibration(const Json& steps);  ///< Only while idle.
  /// The calibrations in use, each with its procedures (targets included), and the models.
  [[nodiscard]] Json calibration_list() const;
  /// The Cameras stage (PLUGINS-SPEC 8.14 (d)): each camera, the eye it sees and how it's known.
  [[nodiscard]] Json cameras_status() const;
  /// By the iris: the frame shown now, each camera's image with each eye's pupil and the iris found
  /// on it, round (the subject looks into the camera).
  Json cameras_iris();
  /// By the iris: {"distance_mm": d, "cameras": [{"camera": N, "iris_px": [w, …], "pupils": [[x, y], …]}]}: each camera made
  /// from the iris as it looks and the distance to the front of the eye, kept in the rig's settings
  /// on this computer, and logged.
  Json cameras_by_iris(const Json& params);
  /// With the printed dot grid: {"frames": n} of the frames shown averaged, each camera's image and
  /// the grid found on it, or what keeps it from being a view.
  Json cameras_target(const Json& params);
  /// With the printed dot grid: {"views": [{"position_mm": p, "cameras": [{"camera": N, "grid": …}]}],
  /// "ruler_x_mm", "ruler_y_mm", "eye_behind_mm", "distance_mm", "k1", "apply"}: each camera fitted to
  /// its views, and how well; with "apply", every camera in the rig's settings, the profile's
  /// (calibration board), and logged.
  Json cameras_by_target(const Json& params);
  /// Starts a procedure (while tracking or recording): its targets are shown one after another,
  /// the samples collected, and the calibration fits models at the end. On a file, one with more than one
  /// target runs on the file's fixations (PLUGINS-SPEC 8.8.3), tracking or not: `options`
  /// {"window": [first, last]}, the file's frames to find them in (default: from the frame shown, a
  /// minute's worth at most).
  void start_procedure(const std::string& component, const std::string& procedure, const Json& options = Json::object());
  /// Stops the procedure running, without fitting.
  void stop_procedure();
  /// A connection closed (the remote server's): a procedure it started with its targets shown by the program
  /// (`start_procedure` options {"shown_by": "program"}) stops without fitting, as the end event and the
  /// result say; the models stay as they were. Not once every target has been collected: the fit goes on.
  void client_gone(int client);
  /// A procedure placed by hand (PLUGINS-SPEC 8.8.1): the frame held for it, each camera's image
  /// (gray, base64) with where it sits on the sensor, the views, and what the calibration says to draw
  /// and where to start placing.
  [[nodiscard]] Json placing();
  /// How a placement shows on the held frame before it's applied (calibration.preview): what the
  /// calibration's placing gives for it, per eye what's placed and how it's turned (the eye model's:
  /// "eye", "orientation"), or why it isn't placed.
  [[nodiscard]] Json preview(const Json& placed);
  /// What the person placed on the held frame (calibration.place): the calibration fits it, and the run
  /// ends as any procedure's. A placement that doesn't fit is refused, the frame kept. On a file's
  /// fixations (PLUGINS-SPEC 8.8.3): {"targets": [[h, v] or null, …] per cluster, "version": n},
  /// each cluster's target typed in (null: discarded); the grid's fit, as live, refused (the
  /// fixations kept) when it doesn't fit.
  Json place(const Json& placed);
  /// A procedure that refines as frames come (PLUGINS-SPEC 8.8.4): how it stands, as its run says
  /// (calibration.refining), with the component and the procedure.
  [[nodiscard]] Json refining();
  /// Ends a procedure that refines with what it has found so far (calibration.finish): its fit runs
  /// and the run ends as any procedure's.
  void finish_refining();
  /// N targets on a file's fixations (PLUGINS-SPEC 8.8.3): what was found in the window, its
  /// clusters (each with the target suggested from the grid), and the window's gaze over time.
  /// `params` finds them again in what was collected: "window" [first, last] (file positions),
  /// "spread" (deg: how far a fixation's frames are from its center), "radius" (deg: fixations this
  /// close are one target).
  Json fixations(const Json& params = Json::object());
  /// The procedure running (target, phase, progress) and the last one's result (with its file).
  [[nodiscard]] Json calibration_status() const;
  /// The calibration record in effect (PLUGINS-SPEC 8.7): the models, the runs behind them and the
  /// steps they work with, as its file's text (calibration_record_text).
  [[nodiscard]] std::string calibration_record() const;
  /// Writes it to `file` (calibration.save), over what is there; the models and the runs it holds.
  Json save_calibration(const std::string& file) const;
  /// Puts a calibration record's models and runs back in effect. The log and a recording note it. Not
  /// while a procedure runs. It loads when the pipeline can use it (calibration_problems: the component that made its models is in the
  /// calibration in use and the steps give what it was fitted on) and says in `note` when other steps fed it
  /// (calibration_pipeline_differences); `pipeline` "use" sets its pipeline and calibration first (not while tracking).
  Json load_calibration(const std::string& file, const std::string& pipeline = "");
  /// What loading one would do: its models, runs and steps, why it can't be used (`problems`: none, it loads) and how the steps that
  /// fed it differ from those in use (`differences`, a note).
  [[nodiscard]] Json check_calibration(const std::string& file) const;
  /// Fits a run's frames again with its settings and `settings` ({path: value}) changed: the run in
  /// the store (`run`), or in a record (`file`; `run` when it holds several). The models in effect
  /// don't change; the fit is answered, not kept.
  Json refit_calibration(const std::string& run, const std::string& file, const Json& settings);
  /// The models in effect.
  [[nodiscard]] ModelStore& models() { return models_; }

  /// Waits until a non-looping source has ended and every frame was processed. False on timeout
  /// or if tracking stopped first.
  bool wait_until_finished(double timeout_seconds) const;

  /// The newest sample (PLUGINS-SPEC 3.10), shared: empty before the first. Holding it keeps a
  /// block of the pool, so let go of it when done.
  [[nodiscard]] SampleRef latest_sample() const;
  /// Where the run's set time starts (SPEC 9.5): each camera's raw time that is 0, and the time of day there.
  [[nodiscard]] TimeZero time_zero() const;
  /// The engine's clock against the set time (a fit of the recent sets' arrival): the one conversion for another program's clock.
  [[nodiscard]] const ClockFit& clock() const { return clock_fit_; }
  /// The fit as `status` and event notifications give it: {"offset", "rate"} (host = time + offset + rate * time), null before a set.
  [[nodiscard]] Json clock_json() const;
  /// The live traces of the last `seconds` of the set time (kept for kTraceHistorySeconds): the rows from the newest back while their times
  /// go back by at most that and don't start over (a source restarted), at most `max_points` (evenly thinned): the columns the
  /// Monitor's panels plot, and the base ones (ENGINE-SPEC 5.10).
  [[nodiscard]] Traces trace_last(double seconds, std::size_t max_points = 4000) const;
  /// The live traces whose set time is from `from` to `until` (kept for kTraceHistorySeconds), at most `max_points` (evenly
  /// thinned: a short span comes at full resolution): what a paused Monitor draws after scrolling or zooming.
  [[nodiscard]] Traces trace_between(double from, double until, std::size_t max_points = 4000) const;
  /// The live traces of the frame sets after number `since` (all: a very negative one), the same: for a client that mirrors them,
  /// asking for what's new. A `since` beyond the newest row is a run that started again: all of them.
  [[nodiscard]] Traces trace_since(double since, std::size_t max_points = 4000) const;
  /// A file playing: the traces within `before` and `after` seconds of the frame shown, by time in
  /// the file (file_window_rows), at most `max_points`; `file_now` the frame shown's time.
  [[nodiscard]] Traces trace_of_file(double before, double after, std::size_t max_points = 4000) const;
  /// The columns the traces keep now, and the lines each Monitor panel plots
  /// ({panel: [{column, label, eye}]}).
  [[nodiscard]] std::vector<std::string> trace_columns() const;
  [[nodiscard]] Json panel_lines_json() const;
  /// The panels the outputs being produced offer, and the same for the panels in use (monitor.panels).
  [[nodiscard]] Json panel_offered_json() const;
  [[nodiscard]] Json panel_info_json_in_use() const;
  /// The newest frames, for display.
  [[nodiscard]] std::vector<FrameRef> latest_frames() const;
  /// The newest published sample and the frames it was measured on, one per camera (empty where a
  /// camera had none), so an overlay drawn from the sample sits on its own frame (ENGINE-SPEC
  /// 5.8). latest_frames() can be a frame ahead: the sync thread sets them before processing.
  /// Empty before the first sample. Holding it keeps the sample and its frames out of their pools,
  /// so let go of it when done.
  [[nodiscard]] Display latest_display() const;
  /// The newest of step `step`'s debug image `id` on view `view` (PLUGINS-SPEC 10), and from now on
  /// it's looked at, so the step makes it for about a second more. Only in debug mode (debug.enabled):
  /// otherwise nullptr, and nothing is made. Local only: no command gives it.
  [[nodiscard]] std::shared_ptr<const DebugImage> debug_image(int view, const std::string& step, const std::string& id);
  [[nodiscard]] std::vector<Event> recent_events() const;
  [[nodiscard]] TrackerStats stats() const;
  [[nodiscard]] Json stats_json() const;

  /// Called on the live thread for every published sample, before anything else reads it: this
  /// is the low-latency path (shared memory, remote push channels, tests). Keep it fast,
  /// non-blocking and free of allocation: it delays the next frame. Slow work belongs on a
  /// thread of its own (as the analysis steps and the recorder do). The sample is shared
  /// (PLUGINS-SPEC 3.10): a listener can keep the reference (it then holds a block of the pool
  /// until it lets go) and read it on another thread.
  /// Returns an id for remove_sample_listener.
  int on_sample(std::function<void(const SampleRef&)> callback);
  /// The same for a listener that reads `outputs` (IDs, or prefixes ending in `*`, as a record
  /// list): it gets each sample once they're there (PLUGINS-SPEC 3.10, 23.3). Those of the live
  /// path are there when it's published (the listener is then one of the above); a step that reads
  /// ahead adds its own later, and the listener is called then, on that step's thread, in order.
  int on_sample(std::function<void(const SampleRef&)> callback, std::vector<std::string> outputs);
  void remove_sample_listener(int id);
  /// What each step that reads ahead does (PLUGINS-SPEC 23.3, 23.4): with `settings` (the values
  /// in effect when tracking starts) and live or when reprocessing (decision 3).
  struct AheadWindow {
    std::string step;
    int ahead = 0;           ///< Its place among the steps that read ahead.
    double past_ms = 0.0;    ///< How far back it reads.
    double lookahead_ms = 0.0;  ///< How far ahead.
    double delay_ms = 0.0;   ///< How late its outputs are: its lookahead plus those of what it reads.
    bool reprocessing = false;  ///< Made with its longer lookahead, used only when reprocessing.
    std::vector<std::string> outputs;
  };
  [[nodiscard]] std::vector<AheadWindow> ahead_windows(const SettingsSnapshot& settings, bool reprocessing) const;
  /// The steps that read ahead whose outputs `outputs` (IDs or prefixes, as a record list) includes:
  /// a bit each (SampleLayout::Entry::ahead); 0: all are the live path's.
  [[nodiscard]] std::uint64_t ahead_mask(const std::vector<std::string>& outputs) const;
  /// Called for every event (commands, settings edits, state changes as source "state"), on the
  /// thread that caused it. Keep it fast.
  int on_event(std::function<void(const Event&)> callback);
  void remove_event_listener(int id);
  /// Called when part of what an interface shows changes (ENGINE-SPEC 5.2), with its topics:
  /// "settings.schema", "profile" (current, unsaved changes, Adjust list, panels), "steps" (in
  /// use, their outputs), "source" (cameras, eyes), "recording" (record list, columns), "plugins.on" (a plugin turned on or off: every list of choices),
  /// "calibration" (procedures, models), "engine" (its channels and folders). On the thread that
  /// made the change, sometimes with the
  /// tracker's locks held: keep it short, and don't call back into the tracker from it.
  int on_change(std::function<void(const std::vector<std::string>& topics)> callback);
  void remove_change_listener(int id);
  /// Tells the change listeners: for what the tracker's owner changes ("engine": its channels).
  void changed(const std::vector<std::string>& topics);

 private:
  void register_commands();
  // Playback (SPEC 16): what replaces the cameras, and what it set aside of the profile.
  struct PlaybackState {
    std::string kind;  // the ID of the source that plays: kVideoSource, kRecordingSource, or a file reader's ("omlab.cameras", SPEC 16.8)
    std::string title;  // for people: "OpenIris recording", "OMLab Mobile recording"
    std::vector<std::string> files;
    std::string folder;
    bool loop = true;
    std::vector<CameraInfo> cameras;  // videos: the cameras they replace
    std::shared_ptr<const RecordedSession> session;  // a recording, or a file a reader read
    Json aside = Json::object();      // the profile's camera views and eye regions (describes_source)
    StoreContents aside_models;       // recording: the profile's models and the runs behind them
    /// Which of the rig and eye settings (describes_source) the file owns, the ones its own values replaced the profile's: all of them for a
    /// recording with steps of its own (a profile as recorded) and for a file a reader gives; only `given` for a playback that has no profile
    /// of its own (videos, a recording with no steps): there the rest is the current profile's, edited and saved with it as ever.
    bool owns_all = true;
    std::set<std::string> given;      // what the file set when it opened (the sidecar's keys, the eye regions it cleared, what the source changed)
    [[nodiscard]] bool owns(const std::string& path) const { return owns_all || given.contains(path); }
  };
  /// An OpenIris recording in place of the cameras (SPEC 16.2), its models replacing the profile's.
  void open_recording(const std::string& folder, bool as_recorded, bool loop);
  /// A file a plugin reads (SPEC 16.8): as a recording, but the profile's models stay.
  void open_read_file(const FileReaderInfo& reader, const std::string& path, bool loop);
  /// Installs a source (lifecycle held, idle). The rig is the profile's and stays as it is (PLUGINS-SPEC 8.15): rig.cameras follows the
  /// source installed (a file's, an object a test gives); a source made from the profile's count is given it back by its caller.
  void install_source(FrameSourcePtr source);
  /// The rig has `cameras` cameras (PLUGINS-SPEC 8.15), idle only, not while a file plays: the source of the profile's type is made again
  /// with that many (refused, with the reason, when the type can't), the cameras there were keep their rig and what they see, one added
  /// takes the type's default placement. settings.set and settings.load of rig.cameras come here.
  void set_camera_count(int cameras);
  /// The camera type of the profile's source (or of the file playing) and how many cameras it can have: what the Rig tab names and
  /// limits its Add camera and Remove camera by; source.describe's camera_type.
  struct CameraTypeNow {
    std::string type, title;
    int min_cameras = 1, max_cameras = 8;
  };
  [[nodiscard]] CameraTypeNow camera_type_now() const;
  /// Loads a profile's content (load_profile finds it): the steps, the source made with the profile's count, its settings.
  std::vector<std::string> load_profile_content(const Json& profile, const std::string& name, const std::filesystem::path& profile_file);
  /// Declares what camera `camera` sees (rig.camera<N>.sees, UI-SPEC 5.2), starting as `def`.
  void declare_camera_sees(int camera, const std::string& def);
  /// The declared default camera (PLUGINS-SPEC 8.15) for each camera from `from_camera` on, and what it sees (the source's own fact). A
  /// New profile (`profile.new`) and a camera added with `set_camera_count` take it.
  void give_default_cameras(const FrameSource& source, int from_camera);
  /// rig.preview: what camera `camera` would see with the rig as it is (a source that simulates eyes draws it).
  [[nodiscard]] Json rig_preview(int camera, int width) const;
  /// A camera's rig, or what the cameras share (`camera` -1), back as the profile has it, the
  /// declared default where it gives none (rig.reset).
  void reset_rig(int camera);
  /// Whether every camera of the source says how it's known (PLUGINS-SPEC 8.14 (d)): what a calibration
  /// that needs the cameras waits for.
  [[nodiscard]] bool rig_known() const;
  /// The frame shown now, copied with its cameras' images (a run's held frame, the Cameras stage's).
  HeldFrame held_frame();
  /// Ends the playback (lifecycle held, idle): the profile's models and eye regions come back, and
  /// its camera views too with `views` (the source installed is the profile's cameras).
  void restore_aside(const PlaybackState& pb, bool views);
  /// The playback's file source again: for reprocessing (no loop, recorded timing) or playback.
  [[nodiscard]] FrameSourcePtr playback_source(const PlaybackState& pb, bool reprocess) const;
  [[nodiscard]] Json describes_source_values() const;
  /// Records which rig and eye settings the file playing owns: `named` and whatever opening it changed from the profile's (a playback that has no profile of its own).
  void note_given(const std::set<std::string>& named);
  void apply_values(const Json& values);
  /// Why the processing profile can't reprocess the open recording (its calibration, SPEC 16.2).
  [[nodiscard]] std::vector<std::string> playback_problems() const;
  /// The sidecar's derived_from for a recording made while a file plays (SPEC 16.4, 16.5).
  [[nodiscard]] Json derived_from() const;
  /// On the live thread: the recording's models and events up to this position (SPEC 16.2).
  void replay_to(std::int64_t position, bool jumped);
  void set_source_spec(Json spec);
  /// The source `spec` names, with `cameras` cameras (the rig's count, PLUGINS-SPEC 8.15; 0: the type's own). Refuses a count the type
  /// can't have, with the reason; opens no device.
  [[nodiscard]] FrameSourcePtr make_source(const Json& spec, int cameras) const;
  std::string create_recorder(const std::string& name);
  void build_pipelines();
  void build_analysis();
  void build_calibrations();
  // Make the stages, calibrations or analyses of a list from its configuration (no declaring).
  void make_pipelines();
  void make_calibrations();
  void make_analysis();
  /// Declares every component in use, in the order they run, and lays out the samples from their
  /// declarations (or records why it can't). Called after any of the build_* above.
  void declare_plugins();
  struct LiveRun;  // below
  /// On the analysis thread, for each sample while a procedure runs: the frame to its run (with the
  /// cameras' images it asked for); when it has collected, its fit.
  void advance_procedure(const SampleBlock& s);
  /// On the live thread, after the eyes: this frame set's frames held for the run, when it asks.
  void hold_cameras_for_run(const FrameSet& set, const SampleInfo& info);
  /// The cameras' images held for frame `frame`, copied (analysis thread); none when not held.
  std::shared_ptr<const std::vector<HeldImage>> take_cameras_for_run(std::uint64_t frame);
  void clear_run_cameras();
  /// When `live`'s run has collected: its fit, its file, the end of the run (any thread but the live one).
  void finish_if_collected(const std::shared_ptr<LiveRun>& live);
  /// The run ends without fitting (stop_procedure, client_gone): `ended` says how ("stopped", "disconnected"), `message` is the
  /// result's. Does nothing when no run is active. With `only_client` >= 0, only a run that connection started with its targets
  /// shown by the program, and not one already fitting.
  void end_procedure(const std::string& ended, const std::string& message, int only_client = -1);
  /// What a procedure collected, taken for its fit (procedure_mutex_ held): the run stays active,
  /// fitting, until the result is stored.
  struct CollectedRun {
    Calibration* calibration = nullptr;
    std::string procedure, name;
    std::vector<TaggedSample> samples;
    CalibrationRunInfo info;
    /// Kept in the run: a frame placed by hand that is the zero (PLUGINS-SPEC 8.8.1).
    std::shared_ptr<const std::vector<HeldImage>> images;
    /// One target over a stretch of a file (SPEC 16.9): its first and last frames, for the result.
    Json window;
  };
  CollectedRun take_collected_locked(RunCollected collected);
  /// Fits what was collected, keeps the models, the run and the result (analysis thread).
  void fit_collected(CollectedRun c, std::uint64_t frame_number);
  /// A command for the procedure running (calibration.placing, .preview, .place, .fixations,
  /// .refining, .finish): its run answers; if that ends its collecting, its fit.
  Json run_command(const std::string& name, const Json& params);
  /// The file ended before its last frame reached the procedure: it ends with what came.
  void finish_file_run(std::uint64_t frame_number);
  /// A procedure run as the store keeps it, with what it was made with; none (logged) when it can't
  /// be made.
  std::optional<RunRecord> make_run(CalibrationRunInfo info, const FitResult& result, const std::vector<TaggedSample>& samples,
                                    const std::vector<HeldImage>* images = nullptr);
  void camera_loop(int camera);
  /// Live cameras that go quiet: a `cameras` log entry once one has sent nothing for 2 s, and
  /// another when it's back (SPEC 15.2). Its own thread, as the others wait on the frames.
  void watch_loop(int cameras, const std::string& hint);
  void sync_loop();
  /// The steps that read ahead (PLUGINS-SPEC 23.3), on a thread of their own, behind the live path.
  void ahead_loop();
  /// The traces' channels from steps that read ahead, filled in once a sample has their outputs,
  /// at its time (PLUGINS-SPEC 23.4: late outputs keep their times). On the lookahead thread.
  void fill_late_traces(const SampleBlock& sample);
  /// When tracking starts: who waits for the steps that read ahead (the analysis, the traces, the
  /// listeners that read their outputs). Their masks follow the layout.
  void plan_ahead_consumers();
  /// Waits until every sample published before now has reached the recording (when it waits for
  /// steps that read ahead), at most a few lookaheads; then asks for the rest to be finished with
  /// what there is (playback paused: no more samples come).
  void finish_late_recording();
  /// Frames lost since the last report, by cause, as a `frames` log entry (into the recording,
  /// to remote clients) and a warning in the log. At most once a second unless `now_anyway`
  /// (recording starting or stopping: its summary must add up).
  void report_drops(bool now_anyway);
  struct DropTotals {
    std::uint64_t camera = 0, no_free_frame = 0, recording_behind = 0, unpaired = 0, not_recorded = 0;
    // What the cameras' drivers say of their losses (FrameSource::camera_loss_counts), summed over the cameras.
    std::uint64_t camera_incomplete = 0, camera_no_buffer = 0, camera_dropped = 0, camera_overflow = 0;
    bool video_failed = false;  // the recording's camera videos can't be written
  };
  /// Reads the source (its drivers' counts, its cameras): the caller holds source_mutex_ (shared), as stats() and
  /// report_drops() do. Taking it here would take it twice on stats()' thread, which a shared_mutex doesn't allow.
  DropTotals drop_totals() const;
  std::mutex drop_report_mutex_;
  double drop_report_time_ = 0;
  DropTotals drop_reported_{};
  void live_loop(bool replay_held = false);
  void helper_loop();
  void analysis_loop();
  void process_eye(const FrameSet& set, Eye eye, const SettingsSnapshot& s, SampleBlock& sample);
  /// Hands the sample to everything that reads it; `set` is what it was measured on.
  void publish(SampleRef sample, const FrameSet& set);
  /// Chooses the trace columns again (the panels or the samples' layout changed); the channels
  /// whose column changed start over.
  void plan_traces();
  /// The history's rows from `lo` on, thinned (data_mutex_ held): what trace_last and trace_since give.
  [[nodiscard]] Traces traces_from(std::size_t lo, std::size_t max_points, std::size_t hi = static_cast<std::size_t>(-1)) const;
  void fail(const std::string& message);
  void join_threads();
  // The live side of a run (PLUGINS-SPEC 18): what the steps run on, apart from the hardware and the grab threads.
  //  hardware: the source and its acquisition (camera_loop);
  //  threads:  sync, live, helper, lookahead and analysis (the grab threads stay);
  //  data:     the steps, the sample layout and pool, the queues after the ingest queue, the window of the past.
  // A change to the data while tracking (the steps, a camera's rotation) pauses the threads, makes the data again and
  // starts them: the cameras keep grabbing into the ingest queue, which holds what comes meanwhile.
  /// How many frame sets the live path's mailbox holds: the newest and the older ones within engine.live_lag.
  [[nodiscard]] std::size_t live_depth(const SettingsSnapshot& snap, const std::vector<CameraInfo>& cams) const;
  /// Makes the data (everything after the ingest queue) and what the live threads need, from the steps as they are.
  void make_live_side(const SettingsSnapshot& snap, const std::vector<CameraInfo>& cams);
  /// `with_sync`: the sync thread too (a start; a rebuild leaves it running). `replay_held`: the live thread begins with the
  /// frame sets held while the live side was made again, in order, then takes what sync delivers.
  void start_live_threads(bool with_sync = true, bool replay_held = false);
  /// Stops the live threads as a stop does (what is queued is processed first). The sync thread goes on: the frame sets it
  /// makes meanwhile are held, not dropped, and the next live thread begins with them (nothing is missing from the samples;
  /// they come later by the time the rebuild takes).
  void pause_live_side();
  void join_live_side();
  /// pause_live_side(), `change`, then the data again and the threads. If `change` throws, they run again on what
  /// they had, as `change` left it. Not while recording or calibrating; the caller holds lifecycle_mutex_.
  void with_live_side_paused(const std::function<void()>& change);
  /// The mounting of camera `camera` changed to `degrees` and `mirror` (remount_camera's reactions to a change a person made:
  /// the eyes' regions move with the image, the models of the camera's geometry are forgotten).
  void remount_camera(int camera, int degrees, bool mirror, bool by_person);
  /// What a camera sees (`path`, rig.camera<N>.sees) changed: while tracking, the views, the pipelines of their eyes and the layout are made again.
  void remake_views(const std::string& path);
  void sync_mounting();  ///< camera_rotation()'s and camera_mirror()'s from the settings, for every camera declared.
  void forget_models(const std::string& id, const std::string& why);  ///< "" for all of them.
  std::array<std::atomic<int>, kMaxCameras> rotation_{};
  std::array<std::atomic<bool>, kMaxCameras> mirror_{};
  std::atomic<std::uint64_t> sync_sequence_{0};  ///< The next frame set's sequence: continues across a pause.
  std::atomic<bool> pausing_{false};
  std::mutex held_mutex_;           ///< Guards held_, holding_'s changes, and where sync puts a set (held, or the live path's).
  std::vector<FrameSet> held_;      ///< The frame sets sync made while the live side was made again.
  std::atomic<bool> holding_{false};
  std::atomic<bool> views_changed_{false};  ///< The steps changed: sync takes sync_views_ again.
  std::vector<EyeRegion> sync_views_;       ///< The run's views as the steps made them, for sync (guarded by held_mutex_).             ///< The live threads are stopping to be made again, not for the run's end.
  std::vector<std::unique_ptr<SamplePool>> retired_sample_pools_;  ///< Replaced while some samples were held elsewhere.
  /// Sizes the window of the past when tracking starts (PLUGINS-SPEC 23.3): each eye step's window
  /// (its ms, or its setting's), handed to the pipelines, and the samples to keep for the longest
  /// at the cameras' rate. 0 when no step reads the past.
  std::size_t past_capacity(const SettingsSnapshot& settings, const std::vector<CameraInfo>& cams);

  // Serializes start, stop, recording and source changes: commands may come from any thread.
  // Recursive: processing.run changes the source and starts within one command.
  mutable std::recursive_mutex lifecycle_mutex_;
  Settings settings_;
  StateMachine states_;
  CommandRegistry commands_{states_};
  FrameSourcePtr source_;
  mutable std::shared_mutex source_mutex_;  // use_source() replaces source_ while stats() may read it
  // Pools replaced by start() while some of their frames were still held (e.g. by the UI): kept
  // until every frame is back, so a FrameRef never outlives its memory.
  std::vector<std::unique_ptr<FramePool>> retired_pools_;
  Json source_spec_ = Json{{"type", kDefaultSource}};  // how the source was chosen, for profiles
  Json pipeline_config_ = Json{{"frameset", Json::array()}, {"eye", {"oi.pupil_approx.blob", "oi.glints.blob", "oi.pupil.centroid"}}};
  // Each list's steps, parallel to what runs them (frameset_stages_, pipelines_, calibrations_,
  // analysis_): set by make_*, put in run order by declare_plugins.
  std::vector<StepSpec> frameset_steps_, eye_steps_, calibration_steps_, analysis_steps_;
  // The steps whose components aren't here (set by make_*), and the settings the profile gives them:
  // kept as they are, for saving, and applied if their component comes. Under profile_mutex_.
  std::vector<MissingStep> missing_steps_;
  Json missing_values_ = Json::object();
  void set_missing(std::initializer_list<StepGroup> groups, std::vector<MissingStep> found);
  // The source's own outputs (PLUGINS-SPEC 9.1): the step "source", producer 0, when the source
  // declares any. Set by declare_plugins; the live path asks the source to write them.
  StepSpec source_step_;
  std::atomic<bool> source_writes_{false};
  bool made_pipelines_ = false, made_calibrations_ = false, made_analysis_ = false;
  Json analysis_config_ = Json::array();  // default_analysis(), once the plugins are loaded
  std::vector<AnalysisPtr> analysis_;  // run on the analysis thread, never the live thread
  std::vector<AnalysisEvent> analysis_events_;  // reused: no allocation per sample
  Json calibration_config_ = Json::array({"oi.gaze.eye_model"});
  std::vector<std::string> record_outputs_{"*"};  // guarded by profile_mutex_
  // apply() on the live thread, fit() on the analysis thread; replaced only while idle.
  std::vector<CalibrationPtr> calibrations_;
  std::vector<bool> calibration_reads_cameras_;  // each needs the cameras known (PLUGINS-SPEC 8.14 (d))
  ModelStore models_;
  // The procedure running (calibration_run.hpp): its run and what it asks of the core (RunCore, which
  // the run holds by reference: destroyed after it). Shared with the thread feeding it frames.
  class RunCore;
  struct LiveRun {
    std::shared_ptr<RunCore> core;
    std::unique_ptr<CalibrationRun> run;  // destroyed first
    ~LiveRun();
  };
  struct ActiveRun {
    bool active = false;
    std::string component, procedure, name;
    bool fitting = false;  // collected: the calibration is fitting; still active until the result is stored
    bool plays_file = false;  // it plays a stretch of the file, or all of it
    bool by_program = false;  // a program shows its targets (calibration.start {"shown_by": "program"})
    int client = 0;           // the connection that started it (Caller::client), 0 in this process
    std::shared_ptr<LiveRun> live;
    std::vector<Model> models_before;  // in effect when it started: the run records them
  };
  mutable std::mutex procedure_mutex_;
  // A calibration's apply keeps what it decoded of the models (it isn't reentrant): the live loop and
  // a result's points (fit_collected) take turns, a frame at a time.
  std::mutex apply_mutex_;
  std::condition_variable run_ended_;  // a run fitted or stopped: a command waiting on its fit goes on
  ActiveRun run_;
  Json last_result_;  // the last procedure's outcome
  Json last_points_;  // its frames as its fit puts them, at each target (calibration.points)
  // The procedure running's points in each eye's image on every frame since it started
  // (Calibration::signal_points, calibration.signal): the whole run, for people to watch it. Kept
  // until the next one starts. Filled on the analysis thread.
  struct RunSignal {
    std::uint64_t run = 0;  // which run: a new number each
    const Calibration* calibration = nullptr;  // replaced only while idle, and no run then
    SettingsSnapshotPtr settings;
    std::vector<std::string> names;
    std::vector<double> t;                                  // the set time, each frame
    std::array<std::vector<double>, kEyeCount> xy;          // names.size() * 2 numbers a frame, each eye
  };
  mutable std::mutex run_signal_mutex_;
  RunSignal run_signal_;
  [[nodiscard]] Json run_signal(const Json& params) const;
  std::atomic<bool> procedure_active_{false};
  // The cameras' images a run asks for (RunControl::cameras_every): the live thread holds a frame
  // set's frames here (no copy) about every that many seconds (negative: none), and the analysis thread
  // copies them for the run with that frame and lets them go. A few at most: none held when full.
  std::atomic<double> run_cameras_every_{-1.0};
  double run_cameras_last_ = kNaN;  // live thread: when it last held a set
  struct HeldSet {
    std::uint64_t frame = 0;
    int count = 0;
    std::array<FrameRef, kMaxCameras> frames;
  };
  std::mutex run_cameras_mutex_;
  std::array<HeldSet, 4> run_cameras_;  // under run_cameras_mutex_; count 0: free
  std::string current_profile_;
  bool video_only_ = false;  // the profile in use says it can only play files; guarded by profile_mutex_
  std::string current_description_;  // the one in use: loaded with the profile, edited live, saved with it
  std::vector<std::string> monitor_panels_;
  bool monitor_panels_chosen_ = false;  ///< A profile or a client has set them; until then they follow what the steps produce.
  Json monitor_axes_ = Json::object();  // {panel: {span, center}}: those not listed fit their data
  Json profile_settings_ = Json::object();
  Json profile_baseline_;  // profile_content() when the profile was loaded or saved
  mutable std::mutex profile_mutex_;
  std::optional<PlaybackState> playback_;  // guarded by profile_mutex_; changed only while idle
  std::atomic<bool> reprocessing_{false};     // processing.run: from start to end, no scrolling
  std::atomic<bool> calibrating_{false};     // a calibration run is active (run_.active, readable without its lock): the state gate
  std::atomic<bool> teaching_{false};         // ... for a calibration taught by the reference: nothing recorded
  // A model was fitted on the file while it played (one target on a paused frame, the reference
  // tracker): the models in effect hold for every frame, and a recording's own stop being replayed
  // (SPEC 16.9). Cleared when another file opens or it closes.
  std::atomic<bool> calibrated_on_file_{false};
  std::atomic<bool> recorded_timing_{false};  // frames carry the recorded times: no latency
  // Replay (live thread; set by start() before the threads run).
  std::shared_ptr<const RecordedSession> replay_;
  std::size_t replay_next_event_ = 0;
  bool replay_started_ = false;
  Pacing pacing_ = Pacing::RealTime;
  std::unique_ptr<FramePool> pool_;
  mutable std::mutex pool_mutex_;  // guards replacing pool_ against stats() on other threads
  std::vector<std::unique_ptr<Pipeline>> pipelines_;  // one per view (PLUGINS-SPEC 19.5); at least one, to declare
  std::vector<EyeRegion> run_views_;                  // the views: fixed while tracking, set by make_pipelines
  std::atomic<int> views_given_{0};                   // the frame-set steps' views on a face camera: 1 each eye, 2 both eyes
  std::vector<FrameSetStagePtr> frameset_stages_;  // run on the live thread, before the eyes
  // The steps' declarations and the samples' layout (PLUGINS-SPEC 3.10); guarded by
  // profile_mutex_, replaced only while idle.
  std::vector<ComponentDeclaration> declarations_;
  // The eye steps' debug images (PLUGINS-SPEC 10): made again with the steps' declarations; the
  // interface reads it under debug_mutex_.
  std::shared_ptr<DebugImages> debug_images_;
  mutable std::mutex debug_mutex_;
  // Each eye step's window of the past, in the order they run: ms, or the setting that says
  // (ComponentDeclaration::past_ms, past_setting).
  std::vector<std::pair<double, std::string>> eye_step_past_;
  // The same for each frame-set step, and their windows in seconds while tracking (set at the start,
  // read by the live thread).
  std::vector<std::pair<double, std::string>> frameset_step_past_;
  std::vector<double> frameset_windows_;
  // How many of the eye steps are the live path's: those after them read ahead (PLUGINS-SPEC 23.3).
  std::size_t live_eye_steps_ = 0;
  SampleLayoutPtr layout_;
  std::vector<std::string> plugin_problems_;
  std::atomic<bool> color_wanted_{false};  // a step of the profile uses color (SPEC 8.1)

  // Threads and queues.
  std::vector<std::thread> camera_threads_;
  std::thread sync_thread_;
  std::thread live_thread_;
  std::thread helper_thread_;
  std::thread analysis_thread_;
  std::unique_ptr<SamplePool> sample_pool_;  // before the queues that hold its samples
  // The window of the past (PLUGINS-SPEC 23.3): the last samples, for the eye steps that read
  // over time. After the pool, whose samples it holds; written by the live thread between frames.
  PastSamples past_;
  double past_period_ = 0.0;  // s: the nominal frame period, for samples without times
  std::unique_ptr<BoundedQueue<FrameRef>> ingest_;
  std::unique_ptr<Mailbox<FrameSet>> live_mailbox_;      // real time: the newest sets within engine.live_lag
  std::unique_ptr<BoundedQueue<FrameSet>> live_queue_;   // offline
  std::unique_ptr<BoundedQueue<SampleRef>> analysis_queue_;  // live → analysis: the same samples, shared
  // The steps that read ahead (PLUGINS-SPEC 23.3): the live path hands them each sample it
  // publishes (an empty reference: finish what waits now); they run on their own thread.
  Lookaheads ahead_;
  // How long each step takes (step_timing.hpp): made with the live side; each thread writes its own lane (the live thread's, the
  // read-ahead steps', the analysis's), anyone reads. The plan says where each part of the live loop's record goes: the ring and
  // columns are the threads', set while they are stopped.
  std::shared_ptr<StepTimings> timings_;  // replaced by make_live_side; guarded by timings_mutex_
  mutable std::mutex timings_mutex_;
  struct TimingPlan {
    static constexpr std::size_t kNone = static_cast<std::size_t>(-1);
    TimingRing* live = nullptr;
    std::size_t process = 0, eyes = 1, other = 2;
    std::size_t source = kNone;
    std::size_t frame_set = 0;     ///< The first frame-set step's column.
    std::size_t calibration = 0;   ///< The first calibration's.
    std::size_t eye = 0;           ///< Eye step i of view v: eye + v * eye_per_view + i.
    std::size_t eye_per_view = 0;
    std::vector<double> record;
    TimingRing* analysis = nullptr;  ///< A column per analysis step, then the calibration procedure's per-sample work.
    std::vector<double> analysis_record;
  } timing_;
  /// Makes the rings for this run, from the steps as they are, and gives each step that reads ahead its own.
  void make_timings(std::vector<AheadStep>& ahead_steps);
  std::unique_ptr<BoundedQueue<SampleRef>> ahead_queue_;
  std::thread ahead_thread_;
  std::atomic<bool> ahead_running_{false};  // this run has steps that read ahead
  std::atomic<std::uint64_t> ahead_pushed_{0};  // samples handed to them in this run
  // The analysis waits for the steps that read ahead whose outputs it reads: fed by them, not by
  // the live path.
  std::atomic<bool> analysis_late_{false};
  int analysis_consumer_ = 0, trace_consumer_ = 0;  // their places among the lookaheads' consumers
  std::atomic<bool> source_ended_{false};  // the live path processed every frame of a finite source
  std::atomic<bool> running_{false};
  std::atomic<bool> finished_{false};
  std::atomic<int> cameras_active_{0};
  bool fine_timer_ = false;

 public:
  /// What each engine thread is doing right now (diagnostics: shown by status and test watchdogs,
  /// so a hang names the stuck thread and step).
  enum class Phase : int { Idle, Acquire, Grab, PushIngest, KeepInStep, PoolWait, PopIngest, PushLive, PopLive,
                           Process, WaitHelper, Publish, WaitJob, Exited };
  static const char* phase_name(Phase p);

 private:
  // Threads: camera 0..3, sync, live, helper, analysis.
  static constexpr int kPhaseSlots = kMaxCameras + 4;
  std::array<std::atomic<int>, kPhaseSlots> phases_{};
  [[nodiscard]] ThreadPriority realtime_priority(ThreadPriority p) const {
    return pacing_ == Pacing::RealTime ? p : ThreadPriority::Normal;
  }
  void set_phase(int slot, Phase p) { phases_[static_cast<std::size_t>(slot)].store(static_cast<int>(p), std::memory_order_relaxed); }

  // Helper thread for the second eye.
  std::unique_ptr<Signal> helper_job_;
  std::unique_ptr<Signal> helper_done_;
  double spin_seconds_ = 0.002;
  std::atomic<bool> helper_quit_{false};
  const FrameSet* helper_set_ = nullptr;
  const SettingsSnapshot* helper_settings_ = nullptr;
  SampleBlock* helper_block_ = nullptr;  // the right eye writes its own slots of the same sample

  // Counters.
  std::array<std::atomic<std::uint64_t>, kMaxCameras> grabbed_{};
  std::array<std::atomic<std::uint64_t>, kMaxCameras> gaps_{};
  std::array<std::atomic<double>, kMaxCameras> last_frame_at_{};  // now() at each camera's last frame
  // Each camera thread's longest time away from its camera (from one grab() returning to the next call) since report_drops took
  // it, in seconds: a thread away longer than the driver's buffer lasts loses frames.
  std::array<std::atomic<double>, kMaxCameras> camera_held_max_s_{};
  std::thread watch_thread_;  // watch_loop, while tracking live cameras
  std::mutex watch_mutex_;
  std::condition_variable watch_cv_;
  bool watch_quit_ = false;
  std::atomic<std::uint64_t> pool_exhausted_{0};
  std::array<std::atomic<std::uint64_t>, kMaxCameras> lost_no_free_frame_{};
  std::atomic<std::uint64_t> lost_recording_behind_{0};
  std::atomic<std::uint64_t> framesets_{0};
  std::atomic<std::uint64_t> unpaired_{0};
  // A camera that waits for a free frame falls behind the others while its own buffer (Spinnaker's 200) holds what it takes:
  // the others' frames then go without partners. Those are the wait's losses, not a trigger's: when the last wait was (now()),
  // whether the recording held the pool then, and the unpaired frames put down to it (of unpaired_; of those, the recording's).
  std::atomic<double> last_pool_wait_{-1e9};
  std::atomic<bool> last_pool_wait_recording_{false};
  // Each camera's latest frame: its number and its own clock, together (camera_loop writes them, stats() reads them).
  struct CameraClockMark {
    std::uint64_t number = 0;
    double hw_time = 0;
    bool any = false;
  };
  mutable std::mutex camera_marks_mutex_;
  std::array<CameraClockMark, kMaxCameras> camera_marks_{};
  // The counts stats() saw over the last second or so, to give frameset_rate, camera_rate and camera_arrival_rate from.
  struct RateSample {
    double time = 0;
    std::uint64_t framesets = 0;
    std::array<std::uint64_t, kMaxCameras> grabbed{};
    std::array<CameraClockMark, kMaxCameras> marks{};
  };
  mutable std::mutex rate_mutex_;
  mutable std::deque<RateSample> rate_samples_;
  std::atomic<std::uint64_t> unpaired_no_free_frame_{0};
  std::atomic<std::uint64_t> unpaired_recording_behind_{0};
  std::atomic<std::uint64_t> live_processed_{0};
  std::atomic<std::uint64_t> live_skipped_{0};
  std::atomic<std::uint64_t> analysis_dropped_{0};
  std::atomic<std::uint64_t> ahead_dropped_{0};
  std::atomic<std::uint64_t> last_sequence_{0};     // the newest sample's frame set number: what a message's `frame` is
  std::atomic<double> newest_time_{std::numeric_limits<double>::quiet_NaN()};  // the newest sample's time (set time)
  std::atomic<std::uint64_t> seeks_{0};  // seeks and steps that jump: the live path notices
  std::uint64_t seeks_at_start_ = 0;     // seeks_ when tracking started (set before the threads)

  // Published data.
  mutable std::mutex data_mutex_;
  TimeZero time_zero_;  // the run's: set by the sync thread at the first set; guarded by data_mutex_
  ClockFit clock_fit_;  // the engine's clock against the set time: fed by the sync thread at each set
  // Each camera's clock mapped onto the engine's (D560): live cameras with clocks of their own. Fed by the sync thread; their
  // lines are read for the recording's sidecar (time_zero()).
  std::array<CameraClockMap, kMaxCameras> clock_maps_;
  std::atomic<bool> clocks_mapped_{false};  // this run's cameras' clocks are mapped
  // Fixed rings, allocated once: publishing never allocates.
  // The traces (ENGINE-SPEC 5.10): fixed rows of kTraceChannels numbers, allocated once; the plan
  // says which column each channel holds, and where the live path finds it in a sample.
  static constexpr int kTraceChannels = 32;
  struct TraceRow {
    double time = kNaN;          // its set's time (SampleInfo::time)
    std::uint64_t number = 0;    // its frame set's number
    double file_t = kNaN;        // a file playing: its frame's time in the file
    std::int64_t position = -1;  // and its place: a frame processed again replaces its row
    std::array<float, kTraceChannels> v{};
  };
  std::atomic<bool> file_clock_{false};  // a file plays (a seekable source): rows carry its time
  struct TracePlan;
  // Live, about 10 s (trimmed by time); a file, kTraceFileSpanSeconds of it either side of the
  // frame shown (trimmed by time in the file). At most 100 000 rows (15 MB): 80 s at 1250 Hz.
  Ring<TraceRow> history_{100000};
  std::shared_ptr<TracePlan> trace_plan_;  // guarded by trace_plan_mutex_; replaced, never changed
  mutable std::mutex trace_plan_mutex_;
  Ring<double> latencies_{10000};     // the last 10 000 samples
  Ring<double> process_times_{10000};
  std::vector<FrameRef> latest_frames_;
  // The frames of latest_ (a fixed array: publishing never allocates).
  std::array<FrameRef, kMaxCameras> published_frames_{};
  int published_frames_count_ = 0;
  std::deque<Event> events_;
  // Listeners are called with listeners_mutex_ held shared; removing one takes it exclusively, so
  // after remove_*_listener returns, that listener is never called again (its owner can go away).
  mutable std::shared_mutex listeners_mutex_;
  std::map<int, std::function<void(const SampleRef&)>> callbacks_;
  // Listeners that read outputs of steps that read ahead (on_sample with outputs): called by those
  // steps' thread once a sample has them. Their places among its consumers follow the layout.
  struct LateListener {
    std::function<void(const SampleRef&)> callback;
    std::vector<std::string> outputs;
    int consumer = 0;  // 0: on callbacks_ (published), or a consumer of ahead_
  };
  std::map<int, LateListener> late_listeners_;  // guarded by listeners_mutex_
  SampleRef latest_;  // guarded by data_mutex_
  std::map<int, std::function<void(const Event&)>> event_callbacks_;
  std::map<int, std::function<void(const std::vector<std::string>&)>> change_callbacks_;
  int next_listener_id_ = 1;

  // Recording.
  mutable std::mutex recorder_mutex_;
  std::shared_ptr<Recorder> recorder_;
  double recording_started_ = kNaN;  // now() when recorder_ was made; guarded by recorder_mutex_
  // The recording waits for steps that read ahead (it records their outputs): they hand it each
  // sample, not the live path. Guarded by recorder_mutex_.
  int recorder_consumer_ = 0;

  // The recording's drive (recording_check, and once a second while recording from the sync thread).
  void check_disk_while_recording();
  /// The disk is nearly full: the recording stops while its files can still close whole. Its
  /// recorder closes on a thread of its own (the sync thread doesn't wait for the queue to empty);
  /// nothing happens if another thread is already starting or stopping.
  void stop_recording_for_disk(double free_bytes);
  void remember_compression(const Recorder& recorder);
  std::atomic<double> disk_free_{kNaN};
  std::atomic<double> disk_rate_{kNaN};
  double disk_last_bytes_ = 0;    // sync thread only
  double disk_last_time_ = kNaN;  // sync thread only
  std::atomic<double> last_compression_{0.0};  // raw / stored of the last .oivid recording
  std::mutex closers_mutex_;
  std::vector<std::thread> closers_;  // recorders closing after an automatic stop; joined at the end
  std::mutex check_mutex_;
  Json check_cache_;
  double check_time_ = -1;
  std::string usb_folder_, usb_name_;  // the last folder's USB drive, guarded by check_mutex_
  std::mutex speed_mutex_;
  std::string speed_folder_;  // the folder the write speed was measured in
  double speed_ = kNaN;       // its bytes per second
  bool speed_running_ = false;
  std::thread speed_thread_;
  // A procedure that refines as frames come: its two threads, and what tells them to end.

};

}  // namespace oi
