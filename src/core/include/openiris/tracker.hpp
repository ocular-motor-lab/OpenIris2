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
#include <mutex>
#include <shared_mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "openiris/analysis.hpp"
#include "openiris/calibration.hpp"
#include "openiris/calibration_file.hpp"
#include "openiris/fixations.hpp"
#include "openiris/commands.hpp"
#include "openiris/frame.hpp"
#include "openiris/lookahead.hpp"
#include "openiris/output_store.hpp"
#include "openiris/pipeline.hpp"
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
  /// Of the camera gaps, per camera, frames lost because no pool frame was free when the camera
  /// had one; the rest the camera itself (or its cable, driver) lost.
  std::vector<std::uint64_t> lost_no_free_frame;
  /// Of those, frames lost while the recording's queue held most of the pool: recording fell behind.
  std::uint64_t lost_recording_behind = 0;
  std::uint64_t pool_exhausted = 0;        ///< Times a camera waited for a free frame (200 µs each), not frames.
  std::uint64_t framesets = 0;
  std::uint64_t unpaired = 0;              ///< Frames dropped for want of a partner: another camera had none of that number.
  std::uint64_t live_processed = 0;
  std::uint64_t live_skipped = 0;          ///< Replaced before the live path got to them.
  std::uint64_t analysis_dropped = 0;      ///< Samples the analysis steps missed (their queue was full).
  /// Samples the steps that read ahead missed (their queue was full): those samples never got their
  /// outputs, nor reached the consumers waiting for them (PLUGINS-SPEC 23.3).
  std::uint64_t ahead_dropped = 0;
  double frameset_rate = 0.0;              ///< Hz, last second.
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
  /// What plays in place of the cameras (SPEC 16): "videos" or "recording"; empty for the cameras.
  std::string playback;
  std::string playback_name;  ///< The recording's session, or the videos' file names.
  std::string playback_title;  ///< What kind of recording plays, for people ("OMLab Mobile recording").
  bool reprocessing = false;  ///< From start to end into a new session: no scrolling.
  bool teaching = false;      ///< From start to end for a calibration taught by the reference (OMLAB-SPEC 5.1).
  bool playback_calibrated = false;  ///< A model was fitted on the file playing: it holds for every frame (SPEC 16.9).
  std::string error;
};

/// What a camera can see (UI-SPEC 5.2, setting cameras.<N>.sees): "left eye", "right eye",
/// "both eyes", "face", "scene", "retina", "nothing", and any view a plugin registers (at startup,
/// before sources are created).
std::vector<std::string> camera_views();
void register_camera_view(const std::string& name);
/// What a source's camera sees by default: as the source maps the eyes, else its frame role.
std::string camera_view_of(const FrameSource& source, int camera);
/// An image the source's cameras give (PLUGINS-SPEC 3.2), and which cameras give it, for people.
struct CameraImage {
  std::string id;    ///< "image", "frame/face", "color"
  std::string note;  ///< "Camera 0: left eye; Camera 1: right eye"
};
/// The images a source's cameras give, as each camera sees now (`settings`' cameras.<N>.sees, else
/// as the source maps it): `image` from a camera on an eye, `frame/<what it sees>` from one that
/// sees more (a face, a scene), `color` beside them from one that gives it. Each ID once.
std::vector<CameraImage> camera_images(const FrameSource& source, const SettingsSnapshot& settings);

/// The newest published sample and the frames it was measured on, one per camera (empty where a
/// camera had none), so an overlay drawn from the sample sits on its own frame (ENGINE-SPEC 5.8).
struct Display {
  SampleRef sample;
  std::vector<FrameRef> frames;
};

/// Live traces (ENGINE-SPEC 5.10): arrival times, and a column of numbers per name, named like the
/// samples file's columns ("left_pupil_center_x"), NaN where nothing was measured.
struct Traces {
  std::vector<double> t;  ///< Arrival times (the engine's clock), increasing.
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
  std::vector<std::vector<float>> columns;  ///< One per name, as long as t.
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
/// window (the PI, 2026-11-17: "4x that before and after"). Live, the last 10 s.
inline constexpr double kTraceFileSpanSeconds = 40.0;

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

  /// Replaces the frame source (only while idle). Declares its settings. A file playing in place of
  /// the cameras (open_videos, open_file) closes: this chooses the profile's cameras.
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
  /// What plays in place of the cameras: null, or {"kind": "videos", "recording" or a file reader's
  /// name ("omlab"), "files" or "folder", "session" and "title", "reprocessing"}.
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
  /// Any event, as made (a component's, with its type, fields and when it happened); `time` is set
  /// to now if it's NaN, `happened` to `time`.
  void add_event(Event e);

  // Profiles (spec 13.1).
  [[nodiscard]] std::vector<ProfileInfo> profiles() const;
  /// Loads a profile by name (built-in or user): source, pipeline, settings. Only while idle.
  /// Returns the settings that couldn't be applied (unknown paths, invalid values).
  std::vector<std::string> load_profile(const std::string& name);
  /// Saves the current source, pipeline and settings as a user profile.
  std::string save_profile(const std::string& name, const std::string& description = {});
  /// Deletes a user profile (built-in ones can't be).
  void delete_profile(const std::string& name);
  /// Renames a user profile (and its file).
  void rename_profile(const std::string& name, const std::string& new_name);
  [[nodiscard]] std::string current_profile() const;
  /// What changed since the profile was loaded or saved (empty: nothing): "pipeline", "source",
  /// "analysis", "calibration", "record", "monitor", "adjust", or a setting's path. The session's
  /// name and participant aren't counted (they change every recording).
  [[nodiscard]] std::vector<std::string> unsaved_changes() const;

 private:
  /// What a profile holds, as it is now (no name or description).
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
  /// The source's rig numbers, {path: value}: its cameras' and what they share, or the defaults
  /// where it says nothing.
  [[nodiscard]] Json source_rig_values() const;

  /// Moves a camera's hardware ROI so the eye is in its middle (command camera.center_roi).
  Json center_roi(int camera);
  /// What a camera sees when the settings don't say otherwise: as the source maps the eyes.
  [[nodiscard]] std::string default_camera_view(int camera) const;
  /// What the source produces, like a component's contract (PLUGINS-SPEC 2): from its cameras and
  /// what each sees (cameras.N.sees). A camera that sees an eye gives "image" (the eye's image); one
  /// that sees the face, the scene or anything else gives "frame/<view>" (the whole frame); every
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
  /// Where each eye is: the source's mapping, or the eyes.* settings (spec 8).
  [[nodiscard]] std::array<EyeRegion, kEyeCount> eye_mapping() const;
  /// Every view (PLUGINS-SPEC 19.4): each eye as each camera sees it (cameras.N.sees), its region
  /// from the eye's settings, the source's, or half of a camera that sees both eyes; the left
  /// eye's first. eye_mapping() is each eye's first.
  [[nodiscard]] std::vector<EyeRegion> views() const;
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
  /// Starts a procedure (while tracking or recording): its targets are shown one after another,
  /// the samples collected, and the calibration fits models at the end. On a file, one with more than one
  /// target runs on the file's fixations (PLUGINS-SPEC 8.8.3), tracking or not: `options`
  /// {"window": [first, last]}, the file's frames to find them in (default: from the frame shown, a
  /// minute's worth at most).
  void start_procedure(const std::string& component, const std::string& procedure, const Json& options = Json::object());
  /// Stops the procedure running, without fitting.
  void stop_procedure();
  /// A procedure placed by hand (PLUGINS-SPEC 8.8.1): the frame held for it, each camera's image
  /// (gray, base64) with where it sits on the sensor, the views, and what the calibration says to draw
  /// and where to start placing.
  [[nodiscard]] Json placing() const;
  /// How a placement shows on the held frame before it's applied (calibration.preview): what the
  /// calibration's placing gives for it, per eye what's placed and how it's turned (the eye model's:
  /// "eye", "orientation"), or why it isn't placed.
  [[nodiscard]] Json preview(const Json& placed) const;
  /// What the person placed on the held frame (calibration.place): the calibration fits it, and the run
  /// ends as any procedure's. A placement that doesn't fit is refused, the frame kept. On a file's
  /// fixations (PLUGINS-SPEC 8.8.3): {"targets": [[h, v] or null, …] per cluster, "version": n},
  /// each cluster's target typed in (null: discarded); the grid's fit, as live, refused (the
  /// fixations kept) when it doesn't fit.
  Json place(const Json& placed);
  /// A procedure that refines as frames come (PLUGINS-SPEC 8.8.4): how it stands, as its refiner
  /// says (calibration.refining), with the component and the procedure.
  [[nodiscard]] Json refining() const;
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
  /// Calibration files (PLUGINS-SPEC 8.7): every procedure run writes one, in
  /// <recording.folder>/calibrations (and in the session folder while recording).
  /// The calibration in effect: {"pipeline", "calibration", "models"} (every model in the store),
  /// as a recording's sidecar keeps it to replay the session.
  [[nodiscard]] Json calibration_in_effect() const;
  /// Puts a calibration file's models back in effect (a run's, the only kind: PLUGINS-SPEC 8.7). The
  /// log and a recording note it. Not while a procedure runs. One made with other steps
  /// (calibration_pipeline_differences) needs `pipeline`:
  /// "use" sets its pipeline and calibration first (not while tracking), "keep" loads it with the
  /// steps in use.
  Json load_calibration(const std::string& file, const std::string& pipeline = "");
  /// What loading one would do: its calibration and procedure, models and steps, and how they differ from
  /// the steps in use (none: it loads as it is).
  [[nodiscard]] Json check_calibration(const std::string& file) const;
  /// Fits a file's frames again with its settings and `settings` ({path: value}) changed, and writes
  /// the result to a new file naming the first. The models in effect don't change (load it for that).
  Json refit_calibration(const std::string& file, const Json& settings);
  /// The newest calibration files in the data folder: file, name, time, bytes.
  [[nodiscard]] Json calibration_files(int limit) const;
  /// The models in effect.
  [[nodiscard]] ModelStore& models() { return models_; }

  /// Waits until a non-looping source has ended and every frame was processed. False on timeout
  /// or if tracking stopped first.
  bool wait_until_finished(double timeout_seconds) const;

  /// The newest sample (PLUGINS-SPEC 3.10), shared: empty before the first. Holding it keeps a
  /// block of the pool, so let go of it when done.
  [[nodiscard]] SampleRef latest_sample() const;
  /// The live traces with arrival time after `since` (kept for about 10 s), at most `max_points`
  /// (evenly thinned): the columns the Monitor's panels plot, and the base ones (ENGINE-SPEC 5.10).
  [[nodiscard]] Traces trace_since(double since, std::size_t max_points = 4000) const;
  /// A file playing: the traces within `before` and `after` seconds of the frame shown, by time in
  /// the file (file_window_rows), at most `max_points`; `file_now` the frame shown's time.
  [[nodiscard]] Traces trace_of_file(double before, double after, std::size_t max_points = 4000) const;
  /// The columns the traces keep now, and the lines each Monitor panel plots
  /// ({panel: [{column, label, eye}]}).
  [[nodiscard]] std::vector<std::string> trace_columns() const;
  [[nodiscard]] Json panel_lines_json() const;
  /// The newest frames, for display.
  [[nodiscard]] std::vector<FrameRef> latest_frames() const;
  /// The newest published sample and the frames it was measured on, one per camera (empty where a
  /// camera had none), so an overlay drawn from the sample sits on its own frame (ENGINE-SPEC
  /// 5.8). latest_frames() can be a frame ahead: the sync thread sets them before processing.
  /// Empty before the first sample. Holding it keeps the sample and its frames out of their pools,
  /// so let go of it when done.
  [[nodiscard]] Display latest_display() const;
  /// The newest of step `step`'s debug image `id` on view `view` (PLUGINS-SPEC 10), and from now on
  /// it's looked at, so the step makes it for about a second more. Only in debug mode (debug.mode):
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
  /// source.<name> for each source plugins give, not added yet (at start, and when one is turned on).
  void add_source_commands();
  // Playback (SPEC 16): what replaces the cameras, and what it set aside of the profile.
  struct PlaybackState {
    std::string kind;  // "videos", "recording", or a file reader's name (SPEC 16.8)
    std::string title;  // for people: "OpenIris recording", "OMLab Mobile recording"
    std::vector<std::string> files;
    std::string folder;
    bool loop = true;
    std::vector<CameraInfo> cameras;  // videos: the cameras they replace
    std::shared_ptr<const RecordedSession> session;  // a recording, or a file a reader read
    Json aside = Json::object();      // the profile's camera views and eye regions (describes_source)
    std::vector<Model> aside_models;  // recording: the profile's models
  };
  /// An OpenIris recording in place of the cameras (SPEC 16.2), its models replacing the profile's.
  void open_recording(const std::string& folder, bool as_recorded, bool loop);
  /// A file a plugin reads (SPEC 16.8): as a recording, but the profile's models stay.
  void open_read_file(const FileReaderInfo& reader, const std::string& path, bool loop);
  /// Installs a source (lifecycle held, idle). With `keep_camera_views`, what each camera sees
  /// stays as set (videos standing in for the cameras); otherwise it starts as the source says.
  void install_source(FrameSourcePtr source, bool keep_camera_views);
  /// What each camera sees (cameras.<N>.sees, UI-SPEC 5.2): declared for every camera the source
  /// has now (a rig may add cameras), and following what the source says unless someone chose
  /// otherwise. `reset`: everything as the source says.
  void sync_camera_views(bool reset);
  /// Each camera's rig (PLUGINS-SPEC 8.9): what's kept for it on this computer, else what the
  /// source knows, else the defaults. `reset`: every camera (a source chosen, a profile loaded);
  /// else only those named differently now (a serial found, another rendered setup).
  void sync_rig(const FrameSource& source, bool reset);
  /// Where the rig comes from: "typed in" (any of it kept on this computer), "the source's", or
  /// "defaults".
  [[nodiscard]] std::string rig_origin() const;
  /// rig.preview: what camera `camera` would see with the rig as it is (a source that simulates eyes draws it).
  [[nodiscard]] Json rig_preview(int camera, int width) const;
  /// Forgets what's kept for a camera's rig, or for what the cameras share (`camera` -1): the
  /// source's again, or the defaults (rig.reset).
  void reset_rig(int camera);
  /// Keeps the rig of these cameras (by their source's names), and what they share, edited by a person.
  void save_rig_edits(const std::vector<int>& cameras, bool shared);
  /// The cameras' model (oi/model/camera, PLUGINS-SPEC 8.14) made again from the rig's settings: the
  /// source's step's output, given to the model store.
  void update_camera_model();
  /// Ends the playback (lifecycle held, idle): the profile's models and eye regions come back, and
  /// its camera views too with `views` (the source installed is the profile's cameras).
  void restore_aside(const PlaybackState& pb, bool views);
  /// The playback's file source again: for reprocessing (no loop, recorded timing) or playback.
  [[nodiscard]] FrameSourcePtr playback_source(const PlaybackState& pb, bool reprocess) const;
  [[nodiscard]] Json describes_source_values() const;
  void apply_values(const Json& values);
  /// Why the processing profile can't reprocess the open recording (its calibration, SPEC 16.2).
  [[nodiscard]] std::vector<std::string> playback_problems() const;
  /// The sidecar's derived_from for a recording made while a file plays (SPEC 16.4, 16.5).
  [[nodiscard]] Json derived_from() const;
  /// On the live thread: the recording's models and events up to this position (SPEC 16.2).
  void replay_to(std::int64_t position, bool jumped);
  /// The subject's iris width takes the width the models in effect were made with, per eye, where
  /// one was (PLUGINS-SPEC 8.13): the width shown is always theirs. After models change.
  void follow_iris_locks();
  void set_source_spec(Json spec);
  /// Sets the webcam settings from a source spec or command ("index", "width", "height", "fps").
  void apply_webcam_params(const Json& p);
  [[nodiscard]] FrameSourcePtr make_source(const Json& spec) const;
  std::string create_recorder(const std::string& name);
  /// Copies into a recording's calibrations/ the runs behind the models in effect as it starts (each
  /// model's file, the runs those came from, and the images kept beside them): the session holds the
  /// models it was calibrated with and the frames they were fitted on (PLUGINS-SPEC 8.7). Runs made
  /// during it are written there as they end.
  void keep_calibration_runs(const std::filesystem::path& session);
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
  /// On the analysis thread, for each sample while a procedure runs: moves through its targets
  /// and collects; at the end, fits.
  void advance_procedure(const SampleBlock& s);
  /// The images a procedure's component reads (PLUGINS-SPEC 3.2): from now on, each frame's are
  /// handed to the procedure (begin), until it has collected (end).
  void begin_run_images(const std::string& component);
  void end_run_images();
  /// On the live thread, after the eyes: this frame's images that the procedure reads, by reference.
  void hand_images_to_procedure(const SampleBlock& s);
  /// What a procedure collected, taken for its fit (procedure_mutex_ held): the run stays active,
  /// fitting, until the result is stored.
  struct CollectedRun {
    Calibration* calibration = nullptr;
    std::string procedure, name;
    std::vector<TaggedSample> samples;
    CalibrationRunInfo info;
    /// Kept beside the file: a frame placed by hand that is the zero (PLUGINS-SPEC 8.8.1).
    std::shared_ptr<const std::vector<HeldImage>> images;
    /// One target over a stretch of a file (SPEC 16.9): its first and last frames, for the result.
    Json window;
  };
  CollectedRun take_collected_locked();
  /// Fits what was collected, keeps the models and the result, saves its file (analysis thread).
  void fit_collected(CollectedRun c, std::uint64_t frame_number);
  /// Calibrating on the reference tracker (OMLAB-SPEC 5.1): the file open, from its first frame to
  /// its last, as fast as possible, nothing recorded; the procedure collects every frame.
  void teach(const std::string& component, const ProcedureInfo& info);
  /// A procedure placed by hand (PLUGINS-SPEC 8.8.1): holds the frame shown, with its images, until
  /// calibration.place or stop.
  void hold_for_placing(const std::string& component, const ProcedureInfo& info);
  /// A procedure that refines as frames come (PLUGINS-SPEC 8.8.4): its refiner takes the frames as
  /// they come on one thread (refine_intake) and refines on another (refine_work) until it's done,
  /// finished (calibration.finish) or stopped.
  void start_refining(const std::string& component, const ProcedureInfo& info, Calibration& calibration);
  void refine_intake(std::shared_ptr<Refiner> refiner);
  void refine_work(std::shared_ptr<Refiner> refiner);
  /// The refining threads joined (after they were told to stop, or ended).
  void join_refining();
  /// A stretch of a file run through, from first to last, as fast as possible, nothing recorded: N
  /// targets on the subject's fixations (`fixations`, PLUGINS-SPEC 8.8.3: then the fixations found are
  /// held, tracking or not, until the targets are typed in, calibration.place, or it's stopped), or
  /// one target over it (SPEC 16.9: each frame the subject looking at it, then fitted).
  void run_through(const std::string& component, const ProcedureInfo& info, const Json& window, bool fixations);
  /// Finds the fixations in what was collected from `from` to `to` (file positions), with `settings`
  /// (procedure_mutex_ held): the run's found_.
  void find_fixations_locked(std::int64_t from, std::int64_t to, const FixationSettings& settings);
  /// fixations(), under the procedure's lock; `again`: found again.
  Json fixations_locked(const Json& params, bool& again);
  /// What the person typed in for the fixations found (calibration.place {targets}): the grid's fit.
  Json place_on_fixations(const Json& placed);
  /// The window's frames are in and the fixations found (analysis thread): the window's run ends.
  void fixations_found(std::uint64_t frame_number);
  /// The gaze `component`'s step gives on a sample (its oi/gaze/conjugate_angles), NaN without, at the
  /// sample's time in the file.
  [[nodiscard]] GazePoint calibration_gaze(const SampleBlock& s, const std::string& component) const;
  /// Each collected frame's rough gaze (procedure_mutex_ held): the calibration's, when it gives it on
  /// most frames; else each eye's pupil through an average eye (PLUGINS-SPEC 8.8).
  void rough_gaze_locked();
  /// The file ended before its last frame reached the procedure: fit what was collected (the
  /// reference tracker), or find the fixations in it.
  void finish_file_run(std::uint64_t frame_number);
  /// Writes a procedure run's file (and its copy in the session folder); its path, or "" (logged).
  std::string save_calibration_run(CalibrationRunInfo info, const FitResult& result,
                                   const std::vector<TaggedSample>& samples, const std::vector<HeldImage>* images = nullptr);
  void camera_loop(int camera);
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
  /// Frames lost since the last report, by cause, as a frames_dropped event (into the recording,
  /// to remote clients) and a warning in the log. At most once a second unless `now_anyway`
  /// (recording starting or stopping: its summary must add up).
  void report_drops(bool now_anyway);
  struct DropTotals {
    std::uint64_t camera = 0, no_free_frame = 0, recording_behind = 0, unpaired = 0, not_recorded = 0;
    bool video_failed = false;  // the recording's camera videos can't be written
  };
  DropTotals drop_totals() const;
  std::mutex drop_report_mutex_;
  double drop_report_time_ = 0;
  DropTotals drop_reported_{};
  void live_loop();
  void helper_loop();
  void analysis_loop();
  void process_eye(const FrameSet& set, Eye eye, const SettingsSnapshot& s, SampleBlock& sample);
  /// Hands the sample to everything that reads it; `set` is what it was measured on.
  void publish(SampleRef sample, const FrameSet& set);
  /// Chooses the trace columns again (the panels or the samples' layout changed); the channels
  /// whose column changed start over.
  void plan_traces();
  void fail(const std::string& message);
  void join_threads();
  /// Sizes the window of the past when tracking starts (PLUGINS-SPEC 23.3): each eye step's window
  /// (its ms, or its setting's), handed to the pipelines, and the samples to keep for the longest
  /// at the cameras' rate. 0 when no step reads the past.
  std::size_t past_capacity(const SettingsSnapshot& settings, const std::vector<CameraInfo>& cams);

  // Serializes start, stop, recording and source changes: commands may come from any thread.
  // Recursive: processing.run changes the source and starts within one command.
  std::recursive_mutex lifecycle_mutex_;
  Settings settings_;
  StateMachine states_;
  CommandRegistry commands_{states_};
  FrameSourcePtr source_;
  mutable std::shared_mutex source_mutex_;  // use_source() replaces source_ while stats() may read it
  // Pools replaced by start() while some of their frames were still held (e.g. by the UI): kept
  // until every frame is back, so a FrameRef never outlives its memory.
  std::vector<std::unique_ptr<FramePool>> retired_pools_;
  Json source_spec_ = Json{{"type", "synthetic"}};  // how the source was chosen, for profiles
  Json pipeline_config_ = Json{{"frameset", Json::array()}, {"eye", {"pupil.centroid.approx", "glints.blob", "pupil.centroid"}}};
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
  Json calibration_config_ = Json::array({"gaze.eye_model"});
  std::vector<std::string> record_outputs_{"*"};  // guarded by profile_mutex_
  // apply() on the live thread, fit() on the analysis thread; replaced only while idle.
  std::vector<CalibrationPtr> calibrations_;
  ModelStore models_;
  struct ProcedureRun {
    bool active = false;
    std::string component, procedure, name;
    std::vector<Target> targets;
    double settle = 0, collect = 0;
    /// How its targets are shown to the eyes (PLUGINS-SPEC 20.4): calibration.eyes when it started;
    /// and each target's eyes, beside `targets` (monocular: each place twice, left then right).
    std::string eyes = "binocular";
    std::vector<TargetEyes> target_eyes;
    int target = 0;
    bool collecting = false;
    bool fitting = false;  // collected: the calibration is fitting; still active until the result is stored
    double phase_start = kNaN;  // the sample time the current phase began (NaN: not begun)
    double latest = kNaN;       // the latest sample's time
    // Taught by the reference (OMLAB-SPEC 5.1): no targets, the file's frames from first to last.
    bool teaching = false;
    std::int64_t total = 0, stride = 1, position = -1;
    // One target on a file (SPEC 16.9): no target shown; the next frame is the one where the
    // subject looks at the center.
    bool next_frame = false;
    // Placed by hand (PLUGINS-SPEC 8.8.1): the frame shown at the start, held with its images until
    // calibration.place (or stop); nothing happens per frame meanwhile.
    bool by_hand = false;
    std::shared_ptr<const SampleBlock> held;
    std::shared_ptr<const std::vector<HeldImage>> held_images;
    // N targets on a file's fixations (PLUGINS-SPEC 8.8.3): the file's frames first to last (with
    // total, stride and position above), each collected one's rough gaze beside it in samples; then
    // what was found, held until the targets are typed in. Its targets are the grid's: suggestions.
    bool fixations = false;
    // One target over a stretch of a file (SPEC 16.9): the same frames, each tagged with the target
    // and kept with its images, fitted when the stretch ends.
    bool stretch = false;
    std::int64_t first = 0, last = 0;
    std::vector<GazePoint> gaze;
    std::string gaze_from;  // "calibration" (its gaze) or "pupil" (through an average eye)
    bool found = false;
    struct Found {
      std::int64_t from = 0, to = 0;   // the window they were found in (file positions)
      std::size_t begin = 0, end = 0;  // its collected frames: samples[begin, end)
      FixationSettings settings;
      double spread = kNaN;             // the spread used (fixation_spread())
      std::vector<Fixation> fixations;  // their points counted from begin
      std::vector<FixationCluster> clusters;
      TargetMatch match;
      int version = 0;                  // what calibration.place answers to
    } fixes;
    std::vector<TaggedSample> samples;
    std::vector<Model> models_before;  // in effect when it started: the file records them
    // Refined as frames come (PLUGINS-SPEC 8.8.4): how it stands, as its refiner last said.
    bool refining = false;
    Json progress;
  };
  mutable std::mutex procedure_mutex_;
  ProcedureRun run_;
  int fixation_finds_ = 0;  // under procedure_mutex_: each finding of fixations its own version
  Json last_result_;  // the last procedure's outcome
  std::atomic<bool> procedure_active_{false};
  // The images the running procedure's component reads (PLUGINS-SPEC 3.2), handed over by the live
  // thread with each frame, held (not copied) until the analysis thread sees whether the procedure
  // collected that frame: then kept with it, or let go.
  struct FrameImage {
    std::uint64_t frame = 0;
    TaggedImage image;
  };
  std::mutex run_images_mutex_;
  std::vector<const OutputDef*> run_image_defs_;  // under run_images_mutex_
  std::vector<FrameImage> run_images_;            // under run_images_mutex_
  std::atomic<bool> run_reads_images_{false};
  std::string current_profile_;
  std::vector<std::string> monitor_panels_{"horizontal", "vertical"};
  Json monitor_axes_ = Json::object();  // {panel: {span, center}}: those not listed fit their data
  Json profile_settings_ = Json::object();
  Json profile_baseline_;  // profile_content() when the profile was loaded or saved
  mutable std::mutex profile_mutex_;
  std::optional<PlaybackState> playback_;  // guarded by profile_mutex_; changed only while idle
  std::atomic<bool> reprocessing_{false};     // processing.run: from start to end, no scrolling
  std::atomic<bool> teaching_{false};         // ... for a calibration taught by the reference: nothing recorded
  // A model was fitted on the file while it played (one target on a paused frame, the reference
  // tracker): the models in effect hold for every frame, and a recording's own stop being replayed
  // (SPEC 16.9). Cleared when another file opens or it closes.
  std::atomic<bool> calibrated_on_file_{false};
  std::atomic<bool> recorded_timing_{false};  // frames carry the recorded times: no latency
  // Replay (live thread; set by start() before the threads run).
  std::shared_ptr<const RecordedSession> replay_;
  std::size_t replay_next_event_ = 0;
  std::size_t replay_models_applied_ = 0;
  bool replay_started_ = false;
  Pacing pacing_ = Pacing::RealTime;
  std::unique_ptr<FramePool> pool_;
  mutable std::mutex pool_mutex_;  // guards replacing pool_ against stats() on other threads
  std::vector<std::unique_ptr<Pipeline>> pipelines_;  // one per view (PLUGINS-SPEC 19.5); at least one, to declare
  std::vector<EyeRegion> run_views_;                  // the views: fixed while tracking, set by make_pipelines
  std::atomic<int> views_given_{0};                   // the frame-set steps' views on a face camera: 1 each eye, 2 both eyes
  std::vector<std::string> rig_keys_;     // each camera's name when its rig was last set (camera_key)
  std::string rig_shared_key_;            // the rig's name when what its cameras share was last set
  // Where each camera's rig came from, for calibration.list (rig_origin()); read from any thread.
  enum class RigOrigin : std::uint8_t { Defaults, Source, Kept };
  mutable std::mutex rig_mutex_;
  std::vector<RigOrigin> rig_origins_;
  bool rig_shared_kept_ = false;
  std::vector<bool> rig_from_source_;     // each camera's rig is the source's or the defaults, not kept
  std::vector<std::string> camera_view_defaults_;     // what the source said each camera sees, when last set from it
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
  std::unique_ptr<Mailbox<FrameSet>> live_mailbox_;      // real time
  std::unique_ptr<BoundedQueue<FrameSet>> live_queue_;   // offline
  std::unique_ptr<BoundedQueue<SampleRef>> analysis_queue_;  // live → analysis: the same samples, shared
  // The steps that read ahead (PLUGINS-SPEC 23.3): the live path hands them each sample it
  // publishes (an empty reference: finish what waits now); they run on their own thread.
  Lookaheads ahead_;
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
  std::atomic<std::uint64_t> pool_exhausted_{0};
  std::array<std::atomic<std::uint64_t>, kMaxCameras> lost_no_free_frame_{};
  std::atomic<std::uint64_t> lost_recording_behind_{0};
  std::atomic<std::uint64_t> framesets_{0};
  std::atomic<std::uint64_t> unpaired_{0};
  std::atomic<std::uint64_t> live_processed_{0};
  std::atomic<std::uint64_t> live_skipped_{0};
  std::atomic<std::uint64_t> analysis_dropped_{0};
  std::atomic<std::uint64_t> ahead_dropped_{0};
  std::atomic<std::uint64_t> last_frame_number_{0};
  std::atomic<std::uint64_t> seeks_{0};  // seeks and steps that jump: the live path notices
  std::uint64_t seeks_at_start_ = 0;     // seeks_ when tracking started (set before the threads)

  // Published data.
  mutable std::mutex data_mutex_;
  // Fixed rings, allocated once: publishing never allocates.
  // The traces (ENGINE-SPEC 5.10): fixed rows of kTraceChannels numbers, allocated once; the plan
  // says which column each channel holds, and where the live path finds it in a sample.
  static constexpr int kTraceChannels = 32;
  struct TraceRow {
    double t = kNaN;  // arrival time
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
  std::thread refine_intake_thread_, refine_work_thread_;
  std::atomic<bool> refine_stop_{false};    // stopped: nothing fitted
  std::atomic<bool> refine_finish_{false};  // finished: fitted with what it has
};

}  // namespace oi
