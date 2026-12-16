#include "openiris/eye_region.hpp"
#include "openiris/calibration_background.hpp"
#include "openiris/calibration_estimate.hpp"
#include "openiris/euler.hpp"
#include "openiris/glint_pattern.hpp"
#include "openiris/inspect.hpp"
#include "openiris/monitor.hpp"
#include "openiris/sample_codec.hpp"
#include "openiris/component_catalog.hpp"
#include "openiris/tracker.hpp"
#include "openiris/cameras.hpp"
#include "openiris/log.hpp"
#include "openiris/app_folders.hpp"
#include "openiris/plugin_loader.hpp"
#include "openiris/eye_population.hpp"
#include "openiris/rig.hpp"
#include "openiris/version.hpp"
#include "openiris/steps.hpp"
#include "openiris/model_files.hpp"

#include <algorithm>
#include <deque>
#include <cstdio>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iterator>
#include <limits>
#include <cctype>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <sstream>

#include "openiris/clock.hpp"
#include "openiris/eye_model.hpp"
#include "openiris/eye_places.hpp"
#include "openiris/simulated_subject.hpp"
#include "openiris/synthetic.hpp"
#include "openiris/pupil.hpp"
#include "openiris/video_source.hpp"

namespace oi {

namespace fs = std::filesystem;

namespace {

/// Why a calibration that needs the cameras waits (PLUGINS-SPEC 8.14 (d)).
constexpr const char* kCamerasNotCalibrated = "The cameras aren't calibrated: calibrate them first (Settings, Rig).";

// What a recording writes besides the camera videos (samples, events, frame lists): a
// generous bound, bytes per second.
constexpr double kRecordingDataRate = 200e3;
// `openiris2_settings` of the file settings.save writes and settings.load reads (docs/interfaces.md).
constexpr int kSettingsFileVersion = 1;
// What `MB` is in a setting's units: 1,048,576 bytes (the PI, #62; docs/interfaces.md).
constexpr double kBytesPerMB = 1048576.0;
// Kept free while recording, besides recording.keep_free_mb: this long at the rate written (the disk
// is checked every second, and the queue holds about a second of frames).
constexpr double kDiskReserveSeconds = 10.0;
constexpr std::size_t kEventMemory = 500;

// Once per folder and program: a recordings folder a cloud service syncs (large raw videos get
// uploaded, and may be removed from the disk until opened again).
// Likewise one on a USB drive (it shares the cameras' bus and stalls now and then: frames lost).
void warn_if_synced(const std::string& folder) {
  static std::mutex mutex;
  static std::set<std::string> warned;
  const std::string service = cloud_sync_of(folder);
  const std::string usb = usb_drive_of(folder);
  if (service.empty() && usb.empty()) return;
  {
    std::lock_guard lock(mutex);
    if (!warned.insert(folder).second) return;
  }
  if (!service.empty()) {
    log_warning("recording", "the recordings folder " + folder + " is synced by " + service +
                                 ": large recordings get uploaded, and may be removed from this computer until opened. "
                                 "Choose one it doesn't sync (recording.folder), such as " +
                                 recommended_data_folder().string());
  }
  if (!usb.empty()) {
    log_warning("recording", "the recordings folder " + folder + " is on a USB drive (" + usb +
                                 "): with USB cameras at high frame rates, writing to it can fall behind and frames "
                                 "are lost. Record onto an internal drive (recording.folder) for those.");
  }
}

std::string timestamp_for_folder() {
  const auto t = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
  std::tm tm{};
#if defined(_WIN32)
  localtime_s(&tm, &t);
#else
  localtime_r(&t, &tm);
#endif
  std::ostringstream s;
  s << std::put_time(&tm, "%Y%m%d-%H%M%S");
  return s.str();
}

double percentile(std::vector<double>& v, double p) {
  if (v.empty()) return kNaN;
  const auto k = static_cast<std::size_t>(std::min<double>(static_cast<double>(v.size() - 1), p * static_cast<double>(v.size() - 1) + 0.5));
  std::nth_element(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(k), v.end());
  return v[k];
}

/// What a procedure that learns from every frame of a file needs, for people: a file playing whose
/// frames, or the profile's steps, give that output (named as its definition names it).
std::string learns_from_needs(const std::string& output) {
  const OutputDef* def = OutputCatalog::instance().find(output);
  const std::string what = def ? def->name + " (" + output + ")" : output;
  return "Needs a video or recording playing in place of the cameras, whose frames or this profile's steps give " + what +
         " with each frame.";
}

/// Offline, how many frames a camera may run ahead of the slowest (SPEC 7.2): enough to keep the
/// cameras busy, at most 16. The frames the faster cameras hold, waiting in sync for the slowest
/// camera's partners, must never fill the pool: the slowest would find no free frame, and every
/// camera would wait for ever (six cameras 16 frames ahead hold 80, more than a 64-frame pool).
/// They hold at most half of it; the other half is for the slowest camera and the frame sets on
/// their way through the live path, the display and the recording.
std::uint64_t offline_lead(std::size_t pool, int cameras) {
  if (cameras < 2) return 16;
  return std::clamp<std::uint64_t>(pool / (2 * static_cast<std::size_t>(cameras - 1)), 1, 16);
}

}  // namespace

const char* Tracker::phase_name(Phase p) {
  switch (p) {
    case Phase::Idle: return "idle";
    case Phase::Acquire: return "acquiring a frame";
    case Phase::Grab: return "grabbing";
    case Phase::PushIngest: return "pushing to sync";
    case Phase::KeepInStep: return "waiting for the other camera";
    case Phase::PoolWait: return "pool exhausted";
    case Phase::PopIngest: return "waiting for frames";
    case Phase::PushLive: return "pushing to live";
    case Phase::PopLive: return "waiting for a frame set";
    case Phase::Process: return "processing";
    case Phase::WaitHelper: return "waiting for the helper";
    case Phase::Publish: return "publishing";
    case Phase::WaitJob: return "waiting for a job";
    case Phase::Exited: return "exited";
  }
  return "?";
}

Tracker::Tracker() {
  load_plugins();  // the core's stages and calibrations, then the plugins (PLUGINS-SPEC 17)
  analysis_config_ = default_analysis();  // what's on runs by default (PLUGINS-SPEC 21.2)

  settings_.declare_double("engine.buffer_seconds", 1.0, 0.1, 10.0, "s",
                           "Frames kept in memory, in seconds of all cameras: absorbs disk hiccups while recording.",
                           Live::Idle);
  // Debug mode (PLUGINS-SPEC 10): the steps' debug images, drawn only while it's on and someone on
  // this computer looks at one. This computer's, not a profile's.
  {
    ParamDesc debug;
    debug.path = std::string(kDebugMode);
    debug.label = "Show the Debug tab";
    debug.type = ParamType::Bool;
    debug.default_value = false;
    debug.help = "Shows the Debug tab: pictures the steps make of their own workings (the iris as torsion reads it), each "
                 "made only while it's open there. Only on this computer: never recorded or sent.";
    settings_.declare(std::move(debug));
  }
  settings_.declare_double("engine.live_spin", 2.0, 0.0, 20.0, "ms",
                           "How long the live threads spin before sleeping while waiting for a frame. Spinning keeps a core busy "
                           "but avoids wake-up delays of up to milliseconds (0 saves power).",
                           Live::Idle);
  settings_.declare_double("engine.live_lag", 0.2, 0.0, 0.25, "s",
                           "How far behind the cameras the live path may fall before it skips frames. A hiccup shorter than this "
                           "costs late samples (the latency shows it), not missing ones; 0: only the newest frame, the least delay "
                           "(gaze-contingent work). Offline processing never skips.",
                           Live::Idle);
  // Which camera shows each eye comes from what each camera sees (rig.camera<N>.sees, declared with
  // the source). Here: where each eye is in its camera's image. Dynamic: the regions are dragged in
  // the Cameras view while tracking (UI-SPEC 5.2).
  for (const char* eye : {"left", "right"}) {
    const std::string p = std::string("eyes.") + eye + ".";
    settings_.declare_int(p + "x", 0, 0, 100000, "px",
                          "Region of the eye: left edge (full-sensor coordinates). All 0: as the source says, or half "
                          "the image when one camera sees both eyes.");
    settings_.declare_int(p + "y", 0, 0, 100000, "px", "Region of the eye: top edge.");
    settings_.declare_int(p + "width", 0, 0, 100000, "px", "Region width (0: the whole frame).");
    settings_.declare_int(p + "height", 0, 0, 100000, "px", "Region height (0: the whole frame).");
    // One rectangle on the camera that sees this eye (UI-SPEC 13.3).
    GroupDesc region;
    region.path = std::string("eyes.") + eye;
    region.kind = GroupKind::Rectangle;
    region.label = std::string(eye == std::string("left") ? "Left" : "Right") + " eye region";
    region.help = "Where the eye is in its camera's image, in full-sensor coordinates. All 0: as the source says, or "
                  "half the image when one camera sees both eyes.";
    region.parts = {{"x", p + "x"}, {"y", p + "y"}, {"width", p + "width"}, {"height", p + "height"}};
    region.eye_camera = eye == std::string("left") ? 0 : 1;
    region.named = {{std::int64_t{0}, "Automatic"}};
    settings_.declare_group(std::move(region));
  }
  settings_.declare_folder("recording.folder", default_data_folder().string(), "Where sessions are saved.");
  settings_.declare_folder("profiles.folder", (default_data_folder() / "profiles").string(),
                           "Where user profiles are saved.");
  settings_.declare_text("recording.session_name", "", "Name of the next session (a date and time is added); empty: \"session\".");
  settings_.declare_text("recording.participant", "",
                         "Who is recorded (an ID such as P012). Starts the recording's folder name, and is saved with it.");
  // The rig's count and every camera's settings (all kMaxCameras), and what the cameras share, the lights and the screen the
  // targets are shown on (PLUGINS-SPEC 8.2, 8.14, 8.15): the rig's, whatever the source.
  declare_rig_cameras(settings_);
  // What each camera sees (UI-SPEC 5.2), the rig's too: the left eye, the right, then nothing, unless the profile says otherwise.
  for (int c = 0; c < kMaxCameras; ++c) declare_camera_sees(c, c == 0 ? "left eye" : c == 1 ? "right eye" : "nothing");
  // The subject's kind of eye (PLUGINS-SPEC 8.5.4): the fit's priors and where it starts.
  declare_subject(settings_);
  // Which eyes see a procedure's targets (PLUGINS-SPEC 20.4): one choice for the whole run.
  {
    ParamDesc eyes;
    eyes.path = "calibration.target_eyes";
    eyes.label = "Eyes that see the targets";
    eyes.type = ParamType::Choice;
    eyes.default_value = std::string("binocular");
    eyes.choices = {"binocular", "monocular", "left", "right"};
    eyes.named = {{std::string("binocular"), "Binocular"},
                  {std::string("monocular"), "Monocular, both eyes"},
                  {std::string("left"), "Monocular, left eye only"},
                  {std::string("right"), "Monocular, right eye only"}};
    eyes.help = "Which eyes see the calibration targets (PLUGINS-SPEC 20.4), the other covered (an occluder, a "
                "headset, a haploscope). Binocular: both see every target. Monocular, both eyes: each target twice in "
                "a row, to the left eye, then the right. One eye only: that eye's model is fitted, the other's kept. A "
                "fit of one eye uses only the targets it saw; the covered eye is still measured and recorded.";
    settings_.declare(std::move(eyes));
  }
  // The first target stays longer (the PI, 2026-11-23: "the first target is too quick"): the
  // subject is still finding it.
  settings_.declare_double("calibration.first_settle", 1.0, 0, 10, "s",
                           "More time to settle on a procedure's first target, before collecting: the subject is still "
                           "finding it. Added to the procedure's own settle.");
  CalibrationBackground::declare(settings_);  // the luminance behind the targets, and its option to vary
  settings_.declare_bool("recording.raw_video", true, "Record the raw frames of every camera.");
  settings_.declare_choice("recording.video_format", "avi", {"avi", "oivid", "mkv", "mp4"},
                           "The camera videos' format. avi: lossless and uncompressed, opens in video players, MATLAB, "
                           "Fiji and Python; no extra work for the computer, but 2 to 7 times the disk space of oivid. "
                           "oivid: OpenIris's own, lossless and compressed, for cameras faster than the disk can take "
                           "uncompressed; not promised to stay as it is, so convert it afterwards for keeping. mkv: FFV1, "
                           "lossless and standard (Python, VLC). mp4: H.264, lossy, opens everywhere (MATLAB, QuickTime). "
                           "mkv and mp4 need ffmpeg and must keep up with the cameras; openiris2-convert converts afterwards.");
  settings_.declare_int("recording.compression_level", 1, -7, 19, "",
                        "zstd level for .oivid raw frames: 1 is the fastest that compresses well; below 0 faster still, "
                        "for noisy images at high rates, with bigger files.");
  settings_.declare_int("recording.keep_free_mb", 1000, 0, 100000000, "MB",
                        "A recording stops by itself when its disk has less free than this (or than ten seconds of "
                        "recording), so its files close whole instead of being cut off by a full disk. MB is 1,048,576 bytes.");
  // The settings promised (#62, docs/interfaces.md): their names, types, units and choices only grow.
  for (const char* path : {"recording.folder", "recording.session_name", "recording.participant", "recording.keep_free_mb",
                           "profiles.folder", "recording.raw_video"}) {
    settings_.mark(path, Mark::Stable);
  }

  settings_.set_state_gate([this] {
    switch (states_.state()) {
      case State::Idle:
      case State::Error: return Live::Idle;
      case State::Recording: return Live::Recording;
      // A calibration running holds what the steps run on as a recording does (with_live_side_paused refuses it): a setting that would
      // change it is refused when it is set, not found out after it was.
      default: return calibrating_.load(std::memory_order_acquire) ? Live::Recording : Live::Tracking;
    }
  });
  settings_.set_event_sink([this](const std::string& m) { add_event("settings", m); });
  // A camera's measured number a person types (its pose, its lens) types the camera in, as one change,
  // unless the same change says how it's known (PLUGINS-SPEC 8.14 (d)).
  settings_.set_brings([this](const std::vector<std::pair<std::string, Value>>& changed) {
    std::vector<std::pair<std::string, Value>> out;
    for (const auto& [path, v] : changed) {
      // A camera's device number a person changes clears its serial, which wins when it is not empty (D538).
      if (const std::string serial = serial_path_of_device(path); !serial.empty() && settings_.index_of(serial) >= 0) {
        const bool said = std::any_of(changed.begin(), changed.end(), [&](const auto& pv) { return pv.first == serial; });
        if (!said) out.emplace_back(serial, std::string());
      }
      int c = -1;
      if (!camera_measure_path(path, c)) continue;
      const std::string known = camera_rig_prefix(c) + "calibration";
      const bool said = std::any_of(changed.begin(), changed.end(), [&](const auto& pv) { return pv.first == known; }) ||
                        std::any_of(out.begin(), out.end(), [&](const auto& pv) { return pv.first == known; });
      if (!said) out.emplace_back(known, std::string(to_string(CameraKnown::Typed)));
    }
    return out;
  });
  // What a settings change changes for an interface (ENGINE-SPEC 5.2): declarations; the profile's
  // unsaved changes; the source's cameras and eyes; the recording's columns.
  settings_.on_change([this](const SettingsChange& c) {
    std::vector<std::string> topics;
    auto add = [&](const char* t) {
      if (std::find(topics.begin(), topics.end(), t) == topics.end()) topics.emplace_back(t);
    };
    if (c.schema) add("settings.schema");
    // The rig is the profile's (PLUGINS-SPEC 8.9): edited, it's an unsaved change like any other.
    for (const auto& [path, value] : c.values) {
      // Debug mode off: no debug image is made from the next frame (PLUGINS-SPEC 10).
      if (path == kDebugMode && std::holds_alternative<bool>(value) && !std::get<bool>(value)) {
        std::lock_guard lock(debug_mutex_);
        if (debug_images_) debug_images_->forget();
      }
      if (path == "recording.folder" && std::holds_alternative<std::string>(value)) warn_if_synced(std::get<std::string>(value));
      add("profile");
      if (path.rfind("eyes.", 0) == 0 || path.rfind("source.", 0) == 0 || path.rfind("rig.", 0) == 0) {
        add("source");
      }
      if (path.rfind("recording.", 0) == 0) add("recording");
      // A camera's mounting (CameraRig::rotation) is what its frames are turned by, its mirror what they are then flipped by, both in
      // one pass: the live side follows (remount_camera).
      if (is_camera_rig_path(path)) {
        const int camera = std::atoi(path.c_str() + 10);
        const bool by_person = c.origin == ChangeOrigin::Ui || c.origin == ChangeOrigin::Remote;
        if (path == camera_rig_prefix(camera) + "rotation" && std::holds_alternative<std::string>(value)) {
          remount_camera(camera, std::atoi(std::get<std::string>(value).c_str()), camera_mirror(camera), by_person);
        } else if (path == camera_rig_prefix(camera) + "mirror" && std::holds_alternative<bool>(value)) {
          remount_camera(camera, camera_rotation(camera), std::get<bool>(value), by_person);
        }
      }
      // What a person has a camera see changes the views, and each view's eye: what is declared from them (the columns, the eyes' settings) and,
      // while tracking, the live side are made again at once (remake_views). A profile loading or a source installing rebuilds it all itself.
      if (is_camera_rig_path(path) && path.size() > 5 && path.compare(path.size() - 5, 5, ".sees") == 0 &&
          (c.origin == ChangeOrigin::Ui || c.origin == ChangeOrigin::Remote)) {
        try {
          remake_views(path);
        } catch (const CommandError& e) {
          // Refused before this where it can be (the state gate); what is left (tracking has finished) is said, never thrown out of a settings change.
          add_event("core", "the views were not made again after " + path + " changed: " + e.what());
        }
      }
      // The lights change while tracking: what was fitted on the glints is forgotten when a person changes them (its pupil-to-glint
      // vector was made with the other lights); a fit on the pupil alone doesn't depend on them.
      if ((path == kRigLights || is_light_rig_path(path) || path == kRigLightsFixedTo) && (c.origin == ChangeOrigin::Ui || c.origin == ChangeOrigin::Remote)) {
        if (const auto eye = models_.get(out::EyeModel::kId); eye) {
          bool glints = false;
          for (const char* key : {"left", "right"}) {
            glints = glints || (eye->values.contains(key) && eye->values[key].value("input", std::string()) == "pupil-glint");
          }
          if (glints) forget_models(out::EyeModel::kId, "the lights changed");
        }
      }
      if (path == "recording.folder" || path == "profiles.folder") add("engine");
      // Procedures' targets; the rig's, the cameras' model calibration.list gives (an interface draws the eye
      // model through it).
      if (path.rfind("calibration.", 0) == 0 || path.rfind("rig.", 0) == 0) add("calibration");
    }
    if (!topics.empty()) changed(topics);
  });
  commands_.set_logger([this](const std::string& name, const Json& params) {
    if (name.rfind("settings.", 0) == 0 || name == "status" || name.rfind("playback.", 0) == 0 || name.rfind("log.", 0) == 0 ||
        name.rfind("traces.", 0) == 0 || name.rfind("events.", 0) == 0) {
      return;  // settings log their own changes; the rest only read
    }
    add_event("command", params.empty() ? name : name + " " + params.dump());
  });

  states_.on_change([this](State, State to) { add_event("state", to_string(to)); });

  warn_if_synced(default_data_folder().string());

  // Every list made before they're declared together: their connections cross lists.
  make_pipelines();
  make_analysis();
  make_calibrations();
  declare_plugins();
  use_source(make_source({{"type", kDefaultSource}}, 0));
  register_commands();
  profile_baseline_ = profile_content();
}

Tracker::~Tracker() {
  stop_procedure();  // a run that outlasts tracking ends too
  stop();
  // A recording stopped for want of space finishes closing; a write test finishes.
  {
    std::lock_guard lock(closers_mutex_);
    for (auto& t : closers_) {
      if (t.joinable()) t.join();
    }
    closers_.clear();
  }
  if (speed_thread_.joinable()) speed_thread_.join();
  {
    std::lock_guard lock(data_mutex_);
    latest_frames_.clear();
    latest_.reset();
    published_frames_ = {};
    published_frames_count_ = 0;
    history_.clear();
  }
}

namespace {
// For an error about `id`, which nothing that's on provides: the plugin that gives it, if off; or
// which plugins didn't load, and why.
std::string not_loaded_hint(const std::string& id) { return plugins_not_loaded_note(id); }

template <class List>
bool registered(const List& list, const std::string& name) {
  for (const auto& s : list) {
    if (s.id == name) return true;
  }
  return false;
}

/// Which list a component's steps go in, by its kind; nullopt if no component has that ID.
std::optional<StepGroup> group_of_component(const std::string& component) {
  if (registered(FrameSetStageRegistry::instance().all(), component)) return StepGroup::FrameSet;
  if (registered(StageRegistry::instance().all(), component)) return StepGroup::Eye;
  if (registered(CalibrationRegistry::instance().all(), component)) return StepGroup::Calibration;
  if (registered(AnalysisRegistry::instance().all(), component)) return StepGroup::Analysis;
  return std::nullopt;
}

const char* group_noun(StepGroup g) {
  switch (g) {
    case StepGroup::Source: return "a source";
    case StepGroup::FrameSet: return "a whole-frame stage";
    case StepGroup::Eye: return "an eye stage";
    case StepGroup::Calibration: return "a calibration";
    case StepGroup::Analysis: return "an analysis";
  }
  return "a component";
}

/// Where a step's settings are (PLUGINS-SPEC 25.4): its list's area, then its ID without the core's `oi`.
std::string step_prefix(StepGroup g, const std::string& id) {
  return settings_address(g == StepGroup::Calibration ? CalibrationInfo::kArea : g == StepGroup::Analysis ? AnalysisInfo::kArea : StageInfo::kArea, id);
}

/// A profile's or a command's list of steps, checked: each a component of the list's kind; a
/// calibration or an analysis at most once (they're named by their component's ID). With
/// `missing`, a step whose component isn't here goes there instead of being refused (not returned).
std::vector<StepSpec> parse_steps(const Json& list, StepGroup g, std::vector<MissingStep>* missing = nullptr) {
  std::vector<StepSpec> steps;
  try {
    steps = steps_from_json(list, to_string(g));
  } catch (const std::invalid_argument& e) {
    throw CommandError(e.what());
  }
  std::set<std::string> once;
  std::vector<StepSpec> here;
  for (std::size_t i = 0; i < steps.size(); ++i) {
    const StepSpec& s = steps[i];
    const auto kind = group_of_component(s.component);
    if (!kind && missing) {
      missing->push_back({g, s, i, "Its component, " + s.component + ", isn't available" + not_loaded_hint(s.component) + "."});
      continue;
    }
    if (!kind) throw CommandError("no component \"" + s.component + "\" for the " + to_string(g) + " list" + not_loaded_hint(s.component));
    if (*kind != g) {
      throw CommandError(s.component + " is " + group_noun(*kind) + ": it goes in the " + to_string(*kind) + " list, not " +
                         to_string(g));
    }
    if ((g == StepGroup::Calibration || g == StepGroup::Analysis) && !once.insert(s.component).second) {
      throw CommandError(s.component + " is in the " + std::string(to_string(g)) + " list twice: " + group_noun(g) +
                         " is used once");
    }
    here.push_back(s);
  }
  return here;
}

/// The steps of a list (a profile's, normalized), as they are now.
std::vector<StepSpec> steps_of(const Json& list, StepGroup g) {
  try {
    return steps_from_json(list, to_string(g));
  } catch (const std::invalid_argument&) {
    return {};
  }
}
}  // namespace

Json Tracker::step_lists() const {
  std::lock_guard lock(profile_mutex_);
  return {{"frameset", pipeline_config_.value("frameset", Json::array())},
          {"eye", pipeline_config_.value("eye", Json::array())},
          {"calibration", calibration_config_},
          {"analysis", analysis_config_}};
}

void Tracker::set_steps(const Json& lists, bool keep_missing) {
  std::lock_guard lifecycle(lifecycle_mutex_);
  const State s = states_.state();
  // While tracking, the live side is made again with the new steps (with_live_side_paused); recording and a
  // calibration keep what they run on.
  const bool live = s == State::Tracking;
  if (s != State::Idle && s != State::Error && !live) throw CommandError("stop recording or the calibration before changing the pipeline");
  if (!lists.is_object()) throw CommandError("the steps are {\"frameset\": [...], \"eye\": [...], \"calibration\": [...], \"analysis\": [...]}");
  // Checked first, all of them: nothing changes if one is wrong.
  std::vector<MissingStep> missing;
  for (const auto& [key, list] : lists.items()) {
    if (key == "frameset") parse_steps(list, StepGroup::FrameSet, &missing);
    else if (key == "eye") parse_steps(list, StepGroup::Eye, &missing);
    else if (key == "calibration") parse_steps(list, StepGroup::Calibration, &missing);
    else if (key == "analysis") parse_steps(list, StepGroup::Analysis, &missing);
    else throw CommandError("\"" + key + "\" isn't a list of steps: frameset, eye, calibration or analysis (PLUGINS-SPEC 18)");
  }
  // A step whose component isn't here: kept while loading a profile, or when the profile has it
  // already (its other steps changing); a new one is a mistake, refused.
  if (!keep_missing) {
    const auto had = missing_steps();
    for (const auto& m : missing) {
      const bool kept = std::any_of(had.begin(), had.end(), [&](const MissingStep& h) {
        return h.group == m.group && h.spec.id == m.spec.id && h.spec.component == m.spec.component;
      });
      if (!kept) {
        throw CommandError("no component \"" + m.spec.component + "\" for the " + to_string(m.group) + " list" +
                           not_loaded_hint(m.spec.component));
      }
    }
  }
  Json old_pipeline, old_calibration, old_analysis;
  {
    std::lock_guard lock(profile_mutex_);
    old_pipeline = pipeline_config_;
    old_calibration = calibration_config_;
    old_analysis = analysis_config_;
    if (lists.contains("frameset")) pipeline_config_["frameset"] = lists["frameset"];
    if (lists.contains("eye")) pipeline_config_["eye"] = lists["eye"];
    if (lists.contains("calibration")) calibration_config_ = lists["calibration"];
    if (lists.contains("analysis")) analysis_config_ = lists["analysis"];
  }
  const bool pipeline = lists.contains("frameset") || lists.contains("eye");
  const bool calibration = lists.contains("calibration");
  const bool analysis = lists.contains("analysis");
  const bool was_color = color_wanted_.load(std::memory_order_relaxed);
  auto edit = [&] {
  try {
    if (pipeline) make_pipelines();
    if (calibration) make_calibrations();
    if (analysis) make_analysis();
    declare_plugins();
    if (live) {
      // What can't run, or needs the cameras to send color they weren't asked for, doesn't replace what runs now.
      if (const auto problems = plugin_problems(); !problems.empty()) {
        std::string message = "the steps don't fit together:";
        for (const auto& p : problems) message += " " + p + ";";
        message.pop_back();
        throw CommandError(message);
      }
      if (color_wanted_.load(std::memory_order_relaxed) != was_color) {
        throw CommandError("a step that uses color (or none now) changes what the cameras send: stop tracking first");
      }
    }
  } catch (...) {
    {
      std::lock_guard lock(profile_mutex_);
      pipeline_config_ = old_pipeline;
      calibration_config_ = old_calibration;
      analysis_config_ = old_analysis;
    }
    if (pipeline) make_pipelines();
    if (calibration) make_calibrations();
    if (analysis) make_analysis();
    declare_plugins();
    throw;
  }
  };
  if (live) with_live_side_paused(edit);
  else edit();
  add_event("core", "pipeline: " + step_lists().dump());
  changed(calibration ? std::vector<std::string>{"steps", "profile", "calibration"} : std::vector<std::string>{"steps", "profile"});
}

void Tracker::set_pipeline(const Json& lists) {
  if (!lists.is_object()) throw CommandError("the pipeline is {\"frameset\": [steps], \"eye\": [steps]}");
  for (const auto& [key, list] : lists.items()) {
    if (key != "frameset" && key != "eye") {
      throw CommandError("the pipeline has two lists of steps, frameset and eye, not \"" + key +
                         "\" (PLUGINS-SPEC 18)");
    }
  }
  set_steps(lists);
}

std::string Tracker::add_step(const std::string& component) {
  const auto group = group_of_component(component);
  if (!group) throw CommandError("no component \"" + component + "\"" + not_loaded_hint(component));
  Json lists = step_lists();
  std::vector<std::string> taken;
  for (const auto& [key, list] : lists.items()) {
    for (const auto& s : steps_of(list, StepGroup::Eye)) taken.push_back(s.id);
  }
  const std::string key = to_string(*group);
  StepSpec step;
  step.component = component;
  step.id = new_step_id(component, taken);
  lists[key].push_back(step_json(step));
  set_steps({{key, lists[key]}});
  return step.id;
}

namespace {
/// Every list with the inputs that come from `step` taken out, so they connect by the rule again.
void forget_connections_from(Json& lists, const std::string& step, const std::set<std::string>& outputs_kept = {}) {
  for (auto& [key, list] : lists.items()) {
    for (auto& s : list) {
      if (!s.is_object() || !s.contains("inputs") || !s["inputs"].is_object()) continue;
      Json& inputs = s["inputs"];
      for (auto it = inputs.begin(); it != inputs.end();) {
        if (it->is_string() && it->get<std::string>() == step && !outputs_kept.count(it.key())) it = inputs.erase(it);
        else ++it;
      }
    }
  }
}
/// Where a step is: its list's key and its place, or an empty key.
std::pair<std::string, std::size_t> find_step(const Json& lists, const std::string& step) {
  for (const auto& [key, list] : lists.items()) {
    for (std::size_t i = 0; i < list.size(); ++i) {
      const Json& s = list[i];
      const std::string id = s.is_string() ? s.get<std::string>() : s.value("step", s.value("component", std::string()));
      if (id == step) return {key, i};
    }
  }
  return {std::string(), 0};
}
}  // namespace

void Tracker::remove_step(const std::string& step) {
  Json lists = step_lists();
  const auto [key, at] = find_step(lists, step);
  if (key.empty()) throw CommandError("no step \"" + step + "\" in the profile");
  lists[key].erase(lists[key].begin() + static_cast<std::ptrdiff_t>(at));
  forget_connections_from(lists, step);
  set_steps(lists);
}

void Tracker::connect_step(const std::string& step, const std::string& input, const Json& from) {
  Json lists = step_lists();
  const auto [key, at] = find_step(lists, step);
  if (key.empty()) throw CommandError("no step \"" + step + "\" in the profile");
  // What it reads, and what the step it's connected to produces, as declared now.
  bool reads = false, produces = from.is_null();
  for (const auto& d : declarations()) {
    if (d.step == step) {
      for (const auto& in : d.inputs) reads = reads || in.def->id == input;
    }
    if (from.is_string() && d.step == from.get<std::string>()) {
      for (const auto& o : d.provides) produces = produces || o.def->id == input;
    }
  }
  if (!reads) throw CommandError(step + " has no input " + input);
  if (!from.is_null() && !from.is_string()) throw CommandError("connect from a step's ID, or null for none");
  if (!produces) throw CommandError(from.get<std::string>() + " doesn't produce " + input);
  Json& s = lists[key][at];
  if (s.is_string()) s = Json{{"step", s.get<std::string>()}};
  s["inputs"][input] = from;
  const Json before = step_lists();
  set_steps(lists);
  // A connection that makes a loop, or reads a step that runs after it: not kept.
  for (const auto& p : plugin_problems()) {
    if (p.find(step + " reads " + input) == 0 || p.find("loop") != std::string::npos) {
      set_steps(before);
      throw CommandError(p);
    }
  }
}

std::string Tracker::replace_step(const std::string& step, const std::string& component) {
  const auto group = group_of_component(component);
  if (!group) throw CommandError("no component \"" + component + "\"" + not_loaded_hint(component));
  Json lists = step_lists();
  const auto [key, at] = find_step(lists, step);
  if (key.empty()) throw CommandError("no step \"" + step + "\" in the profile");
  if (key != to_string(*group)) {
    throw CommandError(component + " is " + group_noun(*group) + ": it can't take the place of " + step + ", in the " + key + " list");
  }
  // Its new ID: the new component's, unless another step has it.
  std::vector<std::string> taken;
  for (const auto& [k, list] : lists.items()) {
    for (const auto& s : steps_of(list, StepGroup::Eye)) {
      if (s.id != step) taken.push_back(s.id);
    }
  }
  const std::string id = new_step_id(component, taken);
  // What the new component produces: the steps reading those keep reading this step (PLUGINS-SPEC 18.3).
  std::set<std::string> kept;
  const Json described = describe_components(component);
  if (described.is_array() && !described.empty()) {
    for (const auto& o : described[0].value("outputs", Json::array())) kept.insert(o.value("id", std::string()));
  }
  forget_connections_from(lists, step, kept);
  for (auto& [k, list] : lists.items()) {
    for (auto& s : list) {
      if (!s.is_object() || !s.contains("inputs")) continue;
      for (auto& [in, from] : s["inputs"].items()) {
        if (from.is_string() && from.get<std::string>() == step) from = id;
      }
    }
  }
  Json& s = lists[key][at];
  Json inputs = s.is_object() ? s.value("inputs", Json::object()) : Json::object();
  StepSpec next;
  next.id = id;
  next.component = component;
  next.inputs = inputs;  // those the new component doesn't read are dropped when it's declared
  s = step_json(next);
  set_steps(lists);
  return id;
}

void Tracker::make_pipelines() {
  Json config;
  {
    std::lock_guard lock(profile_mutex_);
    config = pipeline_config_;
  }
  std::vector<MissingStep> missing;
  const auto frameset = parse_steps(config.value("frameset", Json::array()), StepGroup::FrameSet, &missing);
  const auto eye = parse_steps(config.value("eye", Json::array()), StepGroup::Eye, &missing);
  std::vector<FrameSetStagePtr> set_stages;
  int given = 0;
  for (const auto& s : frameset) {
    auto stage = FrameSetStageRegistry::instance().create(s.component);
    if (!stage) throw CommandError("unknown frame-set stage \"" + s.component + "\"" + not_loaded_hint(s.component));
    // The views it gives on a face camera (PLUGINS-SPEC 19.4): they're known before it's declared.
    if (stage->views_given() == ViewsGiven::EachEye) given |= 1;
    if (stage->views_given() == ViewsGiven::BothEyes) given |= 2;
    set_stages.push_back(std::move(stage));
  }
  views_given_ = given;
  // One pipeline per view of an eye: each has its own instances of the eye steps (PLUGINS-SPEC
  // 19.5). A view of both eyes together has none: no eye step runs on it. With no views of an eye
  // one is still made, to declare them.
  std::vector<EyeRegion> views;
  {
    std::shared_lock lock(source_mutex_);
    if (source_) views = this->views();
  }
  std::size_t eye_views = 0;
  for (const auto& v : views) eye_views += v.both ? 0 : 1;
  std::vector<std::unique_ptr<Pipeline>> pipelines;
  for (std::size_t v = 0; v < std::max<std::size_t>(eye_views, 1); ++v) {
    auto p = std::make_unique<Pipeline>(v < eye_views ? views[v].eye : Eye::Left);
    for (const auto& s : eye) {
      auto stage = StageRegistry::instance().create(s.component);
      if (!stage) throw CommandError("unknown eye stage \"" + s.component + "\"" + not_loaded_hint(s.component));
      p->add(std::move(stage));
    }
    pipelines.push_back(std::move(p));
  }
  frameset_stages_ = std::move(set_stages);
  frameset_steps_ = frameset;
  pipelines_ = std::move(pipelines);
  run_views_ = std::move(views);
  eye_steps_ = eye;
  made_pipelines_ = true;
  set_missing({StepGroup::FrameSet, StepGroup::Eye}, std::move(missing));
}

void Tracker::set_missing(std::initializer_list<StepGroup> groups, std::vector<MissingStep> found) {
  std::lock_guard lock(profile_mutex_);
  std::erase_if(missing_steps_, [&](const MissingStep& m) { return std::find(groups.begin(), groups.end(), m.group) != groups.end(); });
  for (auto& m : found) missing_steps_.push_back(std::move(m));
  // In the lists' order: frame-set, eye, calibration, analysis.
  std::stable_sort(missing_steps_.begin(), missing_steps_.end(),
                   [](const MissingStep& a, const MissingStep& b) { return a.group < b.group; });
}

std::vector<MissingStep> Tracker::missing_steps() const {
  std::lock_guard lock(profile_mutex_);
  return missing_steps_;
}

void Tracker::make_calibrations() {
  Json config;
  {
    std::lock_guard lock(profile_mutex_);
    config = calibration_config_;
  }
  std::vector<MissingStep> missing;
  const auto steps = parse_steps(config, StepGroup::Calibration, &missing);
  std::vector<CalibrationPtr> made;
  for (const auto& s : steps) {
    auto p = CalibrationRegistry::instance().create(s.component);
    if (!p) throw CommandError("unknown calibration \"" + s.component + "\"" + not_loaded_hint(s.component));
    made.push_back(std::move(p));
  }
  calibrations_ = std::move(made);
  calibration_steps_ = steps;
  made_calibrations_ = true;
  set_missing({StepGroup::Calibration}, std::move(missing));
}

void Tracker::make_analysis() {
  Json config;
  {
    std::lock_guard lock(profile_mutex_);
    config = analysis_config_;
  }
  std::vector<MissingStep> missing;
  const auto steps = parse_steps(config, StepGroup::Analysis, &missing);
  std::vector<AnalysisPtr> made;
  for (const auto& s : steps) {
    auto p = AnalysisRegistry::instance().create(s.component);
    if (!p) throw CommandError("unknown analysis \"" + s.component + "\"" + not_loaded_hint(s.component));
    if (!p->causal()) throw CommandError("\"" + p->id() + "\" needs future samples: it can only run offline");
    made.push_back(std::move(p));
  }
  analysis_ = std::move(made);
  analysis_steps_ = steps;
  made_analysis_ = true;
  set_missing({StepGroup::Analysis}, std::move(missing));
}

void Tracker::build_pipelines() {
  make_pipelines();
  declare_plugins();
}

namespace {
template <class T>
void permute(std::vector<T>& v, const std::vector<int>& order) {
  std::vector<T> next;
  next.reserve(v.size());
  for (int i : order) next.push_back(std::move(v.at(static_cast<std::size_t>(i))));
  v = std::move(next);
}
}  // namespace

namespace {

/// Each camera's gray image of a frame set, copied (calibration.placing, a refining procedure's
/// frames): where it sits on the sensor and its pixels.
std::vector<HeldImage> held_images_of(const std::array<FrameRef, kMaxCameras>& frames, int count) {
  std::vector<HeldImage> images;
  for (int c = 0; c < count; ++c) {
    const Frame* f = frames[static_cast<std::size_t>(c)].get();
    if (!f || f->width() <= 0 || f->height() <= 0) continue;
    HeldImage im;
    im.camera = c;
    im.roi = f->info().roi;
    im.width = f->width();
    im.height = f->height();
    im.gray.resize(static_cast<std::size_t>(im.width) * static_cast<std::size_t>(im.height));
    for (int y = 0; y < im.height; ++y) {
      std::copy_n(f->row(y), im.width, im.gray.begin() + static_cast<std::ptrdiff_t>(y) * im.width);
    }
    images.push_back(std::move(im));
  }
  return images;
}

}  // namespace

void Tracker::declare_plugins() {
  // 1. What each step reads and produces, in the profile's order (PLUGINS-SPEC 18).
  struct Ref {
    StepGroup group;
    int index;  // in its list
  };
  std::vector<Ref> refs;
  std::vector<ComponentDeclaration> first;
  // The source's outputs come first (PLUGINS-SPEC 9.1): producer 0. Its own, when it gives any,
  // and the cameras' images.
  bool source_writes = false;
  auto declare_source = [&](int k) -> std::optional<ComponentDeclaration> {
    if (!source_) return std::nullopt;
    Declarations d(settings_, source_->settings_prefix(), kSourceStep, k);
    source_->declare(d);
    source_writes = !d.declaration().provides.empty();
    // The cameras' images (PLUGINS-SPEC 3.2), as each camera sees: what eye and frame-set steps read.
    for (const auto& image : camera_images(*source_, *settings_.snapshot())) {
      if (const OutputDef* def = OutputCatalog::instance().find(image.id)) d.provide(*def, image.note);
    }
    return d.take();
  };
  bool with_source = false;
  {
    int k = 0;
    if (auto decl = declare_source(k)) {
      source_step_ = {kSourceStep, source_->id(), Json::object()};
      first.push_back(std::move(*decl));
      refs.push_back({StepGroup::Source, 0});
      with_source = true;
      ++k;
    }
    for (std::size_t i = 0; i < frameset_stages_.size(); ++i) {
      Declarations d(settings_, step_prefix(StepGroup::FrameSet, frameset_steps_[i].id), frameset_steps_[i].id, k++);
      frameset_stages_[i]->declare(d);
      first.push_back(d.take());
      refs.push_back({StepGroup::FrameSet, static_cast<int>(i)});
    }
    if (!pipelines_.empty()) {
      const auto model = pipelines_[0]->stages();
      for (std::size_t i = 0; i < model.size(); ++i) {
        Declarations d(settings_, step_prefix(StepGroup::Eye, eye_steps_[i].id), eye_steps_[i].id, k++);
        model[i]->declare(d);
        first.push_back(d.take());
        refs.push_back({StepGroup::Eye, static_cast<int>(i)});
      }
    }
    for (std::size_t i = 0; i < calibrations_.size(); ++i) {
      Declarations d(settings_, step_prefix(StepGroup::Calibration, calibration_steps_[i].id), calibration_steps_[i].id, k++);
      calibrations_[i]->declare(d);
      first.push_back(d.take());
      refs.push_back({StepGroup::Calibration, static_cast<int>(i)});
    }
    for (std::size_t i = 0; i < analysis_.size(); ++i) {
      Declarations d(settings_, step_prefix(StepGroup::Analysis, analysis_steps_[i].id), analysis_steps_[i].id, k++, true);
      analysis_[i]->declare(d);
      first.push_back(d.take());
      refs.push_back({StepGroup::Analysis, static_cast<int>(i)});
    }
  }
  std::vector<StepNode> nodes;
  for (std::size_t n = 0; n < refs.size(); ++n) {
    const Ref& r = refs[n];
    const StepSpec* spec = r.group == StepGroup::Source        ? &source_step_
                           : r.group == StepGroup::FrameSet    ? &frameset_steps_[static_cast<std::size_t>(r.index)]
                           : r.group == StepGroup::Eye         ? &eye_steps_[static_cast<std::size_t>(r.index)]
                           : r.group == StepGroup::Calibration ? &calibration_steps_[static_cast<std::size_t>(r.index)]
                                                               : &analysis_steps_[static_cast<std::size_t>(r.index)];
    nodes.push_back({spec, r.group, &first[n]});
  }

  // 2. The connections, and the order they give. A connection to a step whose component isn't here
  // stays in the profile as it was (meanwhile the input connects by the rule, or to nothing).
  const auto missing = missing_steps();
  std::vector<Json> to_missing(refs.size(), Json::object());
  for (std::size_t n = 0; n < refs.size(); ++n) {
    const Json& inputs = nodes[n].spec->inputs;
    if (!inputs.is_object()) continue;
    for (const auto& [in, from] : inputs.items()) {
      if (!from.is_string()) continue;
      const bool to_one = std::any_of(missing.begin(), missing.end(), [&](const MissingStep& m) { return m.spec.id == from.get<std::string>(); });
      if (to_one) to_missing[n][in] = from;
    }
  }
  const StepPlan plan = plan_steps(nodes);
  for (std::size_t n = 0; n < refs.size(); ++n) {
    Json inputs = plan.inputs[n];
    inputs.update(to_missing[n]);
    const_cast<StepSpec*>(nodes[n].spec)->inputs = std::move(inputs);
  }

  // 3. Each list in the order its steps run.
  std::vector<int> run_position(refs.size(), -1);
  {
    std::vector<int> fs, eye, cal, an;
    for (std::size_t p = 0; p < plan.order.size(); ++p) {
      const int n = plan.order[p];
      run_position[static_cast<std::size_t>(n)] = static_cast<int>(p);
      const Ref& r = refs[static_cast<std::size_t>(n)];
      if (r.group == StepGroup::Source) continue;  // in no list
      (r.group == StepGroup::FrameSet ? fs : r.group == StepGroup::Eye ? eye : r.group == StepGroup::Calibration ? cal : an)
          .push_back(r.index);
    }
    permute(frameset_stages_, fs);
    permute(frameset_steps_, fs);
    for (auto& p : pipelines_) {
      if (p) p->reorder(eye);
    }
    permute(eye_steps_, eye);
    // The eye steps that read ahead come after those of the live path (PLUGINS-SPEC 23.3): they run
    // after the calibrations, beside the live path.
    live_eye_steps_ = 0;
    for (std::size_t p = 0; p < plan.order.size(); ++p) {
      const auto n = static_cast<std::size_t>(plan.order[p]);
      if (refs[n].group == StepGroup::Eye && !first[n].reads_ahead) ++live_eye_steps_;
    }
    for (auto& p : pipelines_) {
      if (p) p->set_ahead_from(live_eye_steps_);
    }
    permute(calibrations_, cal);
    permute(calibration_steps_, cal);
    permute(analysis_, an);
    permute(analysis_steps_, an);
  }

  // 4. Declared again in that order, each producer at its place (its handles say where it is).
  std::vector<ComponentDeclaration> decls;
  std::vector<std::pair<double, std::string>> eye_past;  // each eye step's window of the past
  std::vector<std::pair<double, std::string>> frameset_past;  // each frame-set step's
  int k = 0;
  if (with_source) {
    if (auto decl = declare_source(k)) decls.push_back(std::move(*decl));
    ++k;
  }
  for (std::size_t i = 0; i < frameset_stages_.size(); ++i) {
    Declarations d(settings_, step_prefix(StepGroup::FrameSet, frameset_steps_[i].id), frameset_steps_[i].id, k++);
    frameset_stages_[i]->declare(d);
    frameset_past.emplace_back(d.declaration().past_ms, d.declaration().past_setting);
    decls.push_back(d.take());
  }
  // One instance per view, one declaration: the instances share their producer index.
  const auto model = pipelines_.empty() ? std::vector<Stage*>{} : pipelines_[0]->stages();
  std::vector<std::vector<DebugImageDef>> eye_debug;  // each eye step's debug images, in the order they run
  auto declare_eye_steps = [&](std::size_t from, std::size_t to) {
    for (std::size_t i = from; i < to && i < model.size(); ++i) {
      const std::string prefix = step_prefix(StepGroup::Eye, eye_steps_[i].id);
      Declarations d(settings_, prefix, eye_steps_[i].id, k);
      model[i]->declare(d);
      eye_past.emplace_back(d.declaration().past_ms, d.declaration().past_setting);
      eye_debug.push_back(d.declaration().debug_images);
      decls.push_back(d.take());
      for (std::size_t v = 1; v < pipelines_.size(); ++v) {
        const auto others = pipelines_[v]->stages();
        if (i < others.size()) {
          // An eye's other views have subject settings of their own (PLUGINS-SPEC 19.4).
          int rank = 0;
          for (std::size_t u = 0; u < v && v < run_views_.size(); ++u) rank += run_views_[u].eye == run_views_[v].eye ? 1 : 0;
          const Settings::ViewScope scope(v < run_views_.size() ? index(run_views_[v].eye) : -1, rank);
          Declarations other(settings_, prefix, eye_steps_[i].id, k);
          others[i]->declare(other);
        }
      }
      ++k;
    }
  };
  declare_eye_steps(0, live_eye_steps_);
  calibration_reads_cameras_.assign(calibrations_.size(), false);
  for (std::size_t i = 0; i < calibrations_.size(); ++i) {
    Declarations d(settings_, step_prefix(StepGroup::Calibration, calibration_steps_[i].id), calibration_steps_[i].id, k++);
    calibrations_[i]->declare(d);
    decls.push_back(d.take());
    // Whether it needs the cameras to be known (PLUGINS-SPEC 8.14 (d)): then it waits for them.
    calibration_reads_cameras_[i] = decls.back().needs_known_rig;
  }
  // Those that read ahead run after the calibrations (they may read gaze), beside the live path.
  declare_eye_steps(live_eye_steps_, model.size());
  // The live eye steps' debug images (PLUGINS-SPEC 10): a slot for each on each view. Those that
  // read ahead have none (they run off the live path, on samples).
  {
    auto board = std::make_shared<DebugImages>(&oi::now);
    for (std::size_t v = 0; v < pipelines_.size(); ++v) {
      std::vector<std::vector<int>> slots(std::min(live_eye_steps_, eye_debug.size()));
      for (std::size_t i = 0; i < slots.size(); ++i) {
        for (const auto& def : eye_debug[i]) slots[i].push_back(board->add(static_cast<int>(v), eye_steps_[i].id, def));
      }
      pipelines_[v]->set_debug(board, std::move(slots));
    }
    std::lock_guard lock(debug_mutex_);
    debug_images_ = std::move(board);
  }
  for (std::size_t i = 0; i < analysis_.size(); ++i) {
    Declarations d(settings_, step_prefix(StepGroup::Analysis, analysis_steps_[i].id), analysis_steps_[i].id, k++, true);
    analysis_[i]->declare(d);
    decls.push_back(d.take());
  }
  // What each input is connected to, by producer place.
  SampleLayout::Connections connections(decls.size());
  for (std::size_t n = 0; n < refs.size(); ++n) {
    const int p = run_position[n];
    if (p < 0) continue;
    for (int from : plan.from[n]) {
      connections[static_cast<std::size_t>(p)].push_back(from >= 0                    ? run_position[static_cast<std::size_t>(from)]
                                                         : from == StepPlan::kRefused ? SampleLayout::kRefused
                                                                                      : SampleLayout::kUnconnected);
    }
  }

  SampleLayoutPtr layout;
  // A step whose component isn't here first: the profile can't run until it's removed or replaced.
  std::vector<std::string> problems;
  for (const auto& m : missing) {
    problems.push_back((m.spec.id == m.spec.component ? m.spec.id : m.spec.id + " (" + m.spec.component + ")") +
                       " isn't available" + not_loaded_hint(m.spec.component) + ": remove it, or replace it with another component");
  }
  problems.insert(problems.end(), plan.problems.begin(), plan.problems.end());
  // Steps that read ahead (PLUGINS-SPEC 23.3): eye steps, for now, that work on the samples; the
  // frames are gone by the time they run.
  for (std::size_t n = 0; n < refs.size(); ++n) {
    const ComponentDeclaration& d = first[n];
    if (!d.reads_ahead) continue;
    if (refs[n].group != StepGroup::Eye) {
      problems.push_back(d.step + " reads ahead, which only eye steps can, for now");
      continue;
    }
    for (const auto& in : d.inputs) {
      if (in.def->kind == OutputKind::Image || in.def->kind == OutputKind::Region) {
        problems.push_back(d.step + " reads ahead, so it runs after its frame's images are gone: it can't use " +
                           in.def->id);
      }
    }
  }
  // Color (SPEC 8.1): the source keeps it only when a step reads it. One that needs it, on cameras
  // that give only luminance, is a step whose input nothing provides (the layout says so).
  bool color = false;
  for (const auto& d : decls) {
    for (const auto& in : d.inputs) color = color || in.def == &out::ImageColor::def();
  }
  color_wanted_.store(color, std::memory_order_relaxed);
  try {
    std::vector<Eye> view_eyes;
    for (const auto& v : run_views_) {
      if (!v.both) view_eyes.push_back(v.eye);  // a view of both eyes has no eye outputs
    }
    layout = SampleLayout::build(decls, std::move(view_eyes), connections);
  } catch (const LayoutError& e) {
    for (const auto& p : e.problems()) problems.push_back(p);
  }
  if (!problems.empty()) layout.reset();
  source_writes_.store(source_writes, std::memory_order_relaxed);
  {
    std::lock_guard lock(profile_mutex_);
    declarations_ = std::move(decls);
    eye_step_past_ = std::move(eye_past);
    frameset_step_past_ = std::move(frameset_past);
    layout_ = std::move(layout);
    plugin_problems_ = problems;
    // The profile with every connection and in the order the steps run (PLUGINS-SPEC 18.4):
    // the lists made from it (not yet, while the tracker is being built).
    // The steps whose components aren't here, back in their places.
    auto with_missing = [&](Json list, StepGroup g) {
      for (const auto& m : missing_steps_) {
        if (m.group != g) continue;
        const std::size_t at = std::min(m.at, list.size());
        list.insert(list.begin() + static_cast<std::ptrdiff_t>(at), step_json(m.spec));
      }
      return list;
    };
    if (made_pipelines_) {
      pipeline_config_ = {{"frameset", with_missing(steps_json(frameset_steps_), StepGroup::FrameSet)},
                          {"eye", with_missing(steps_json(eye_steps_), StepGroup::Eye)}};
    }
    if (made_calibrations_) calibration_config_ = with_missing(steps_json(calibration_steps_), StepGroup::Calibration);
    if (made_analysis_) analysis_config_ = with_missing(steps_json(analysis_steps_), StepGroup::Analysis);
  }
  // The settings kept for a step whose component wasn't here: applied once it is (turned on), and
  // dropped with the step when it's removed.
  {
    Json arrived = Json::object();
    {
      std::lock_guard lock(profile_mutex_);
      for (auto it = missing_values_.begin(); it != missing_values_.end();) {
        const bool still = std::any_of(missing_steps_.begin(), missing_steps_.end(), [&](const MissingStep& m) {
          return it.key().rfind(step_prefix(m.group, m.spec.id), 0) == 0;
        });
        if (still) {
          ++it;
          continue;
        }
        arrived[it.key()] = *it;
        it = missing_values_.erase(it);
      }
    }
    if (!arrived.empty()) settings_.load_json(arrived, ChangeOrigin::Profile);  // a removed step's: declared by none
  }
  for (const auto& p : problems) add_event("core", "the steps don't fit together: " + p);
  // Panels nothing has chosen yet (no profile loaded, none set) follow what the steps produce (D589).
  if (!monitor_panels_chosen_) {
    auto panels = default_panels(produced_outputs());
    std::lock_guard lock(profile_mutex_);
    monitor_panels_ = std::move(panels);
  }
  plan_traces();  // the samples' layout changed: where each trace column is
}

// ---- Traces (ENGINE-SPEC 5.10) ----

// Which column each channel of the traces holds, and where the live path finds it.
struct Tracker::TracePlan {
  std::vector<std::string> names;  // channel k's column
  SampleLayoutPtr layout;          // the layout `table` was made for
  std::optional<SampleTable> table;
  std::vector<int> source;  // channel k: a column of `table`, or kNone
  mutable std::vector<double> scratch;  // the table's numbers: the live thread's alone
  // The channels whose column a step that reads ahead makes (PLUGINS-SPEC 23.3): filled in later,
  // by that step's thread (fill_late_traces), with numbers of its own.
  std::vector<int> late;
  mutable std::vector<double> late_scratch;
  static constexpr int kNone = -1;
};

void Tracker::plan_traces() {
  // The columns: the base ones, then what the panels plot besides, up to the channels there are.
  SampleLayoutPtr layout;
  std::vector<std::string> panels;
  {
    std::lock_guard lock(profile_mutex_);
    layout = layout_;
    panels = monitor_panels_;
  }
  const Json settings = settings_.to_json();
  auto plan = std::make_shared<TracePlan>();
  plan->layout = layout;
  plan->names = base_trace_columns();
  // The outputs the base columns come from (base_trace_columns), then the panels'.
  std::vector<std::string> outputs = {"oi/pupil/center", "oi/pupil/size", "oi/eye/angles", "oi/gaze/conjugate_angles", "oi/head/angles"};
  for (const auto& panel : panels) {
    const std::string output = parse_panel(panel).output;
    if (std::find(outputs.begin(), outputs.end(), output) == outputs.end()) outputs.push_back(output);
    for (const auto& c : panel_columns(panel, layout.get(), settings)) {
      if (static_cast<int>(plan->names.size()) >= kTraceChannels) break;
      if (std::find(plan->names.begin(), plan->names.end(), c) == plan->names.end()) plan->names.push_back(c);
    }
  }
  if (layout) {
    plan->table.emplace(*layout, outputs, settings);
    plan->scratch.resize(plan->table->columns().size());
  }
  for (const auto& name : plan->names) {
    int src = TracePlan::kNone;
    if (plan->table) {
      const auto& cols = plan->table->columns();
      for (std::size_t i = 0; i < cols.size(); ++i) {
        if (cols[i].name == name) src = static_cast<int>(i);
      }
    }
    if (src >= 0 && plan->table->columns()[static_cast<std::size_t>(src)].ahead >= 0) {
      plan->late.push_back(static_cast<int>(plan->source.size()));
    }
    plan->source.push_back(src);
  }
  if (!plan->late.empty() && plan->table) plan->late_scratch.resize(plan->table->columns().size());
  std::shared_ptr<TracePlan> old;
  {
    std::lock_guard lock(trace_plan_mutex_);
    old = trace_plan_;
    trace_plan_ = plan;
  }
  // Channels that now hold another column start over.
  std::lock_guard lock(data_mutex_);
  for (int k = 0; k < kTraceChannels; ++k) {
    const std::size_t i = static_cast<std::size_t>(k);
    const std::string before = old && i < old->names.size() ? old->names[i] : std::string();
    const std::string after = i < plan->names.size() ? plan->names[i] : std::string();
    if (before == after) continue;
    for (std::size_t r = 0; r < history_.size(); ++r) history_[r].v[i] = NAN;
  }
}

std::vector<std::string> Tracker::trace_columns() const {
  std::lock_guard lock(trace_plan_mutex_);
  return trace_plan_ ? trace_plan_->names : std::vector<std::string>{};
}

Json Tracker::panel_offered_json() const {
  SampleLayoutPtr layout;
  {
    std::lock_guard lock(profile_mutex_);
    layout = layout_;
  }
  const Json settings = settings_.to_json();
  Json out = Json::array();
  for (const auto& p : panels_offered(produced_outputs(), layout.get(), settings)) {
    Json one = panel_info_json(p);
    one["lines"] = oi::panel_lines_json(panel_lines(p.id, layout.get(), settings));  // so a client can add it without asking again
    out.push_back(std::move(one));
  }
  return out;
}

Json Tracker::panel_info_json_in_use() const {
  Json out = Json::object();
  for (const auto& p : monitor_panels()) {
    if (const auto info = panel_info(p)) out[p] = panel_info_json(*info);
  }
  return out;
}

Json Tracker::panel_lines_json() const {
  SampleLayoutPtr layout;
  std::vector<std::string> panels;
  {
    std::lock_guard lock(profile_mutex_);
    layout = layout_;
    panels = monitor_panels_;
  }
  const Json settings = settings_.to_json();
  Json out = Json::object();
  for (const auto& p : panels) out[p] = oi::panel_lines_json(panel_lines(p, layout.get(), settings));
  return out;
}

std::vector<Column> Tracker::record_columns() const {
  const auto list = record_outputs();
  const Json settings = settings_.to_json();
  std::lock_guard lock(profile_mutex_);
  if (!layout_) return {};
  bool views = false;
  for (const auto& d : declarations_) {
    for (const auto& o : d.provides) views = views || o.def == &out::EyesRegions::def();
  }
  return SampleTable(*layout_, list, settings, views).columns();
}

std::vector<ComponentDeclaration> Tracker::declarations() const {
  std::lock_guard lock(profile_mutex_);
  return declarations_;
}

std::vector<std::string> Tracker::plugin_problems() const {
  std::vector<std::string> out;
  {
    std::lock_guard lock(profile_mutex_);
    out = plugin_problems_;
  }
  for (auto& p : playback_problems()) out.push_back(std::move(p));
  return out;
}

void Tracker::build_analysis() {
  make_analysis();
  declare_plugins();
}

int Tracker::camera_rotation(int camera) const {
  return camera >= 0 && camera < kMaxCameras ? rotation_[static_cast<std::size_t>(camera)].load(std::memory_order_relaxed) : 0;
}

bool Tracker::camera_mirror(int camera) const {
  return camera >= 0 && camera < kMaxCameras && mirror_[static_cast<std::size_t>(camera)].load(std::memory_order_relaxed);
}

void Tracker::forget_models(const std::string& id, const std::string& why) {
  if (!id.empty()) models_.clear(id);
  else models_.clear_all();
  // On a file playing, as a fit on it: the models are the person's from now on, and the
  // recording's no longer come back as it plays or jumps (SPEC 16.9; the PI, 2026-11-23:
  // "i reset the eye model … after scrolling it came back again").
  bool on_file = false;
  {
    std::lock_guard lock(profile_mutex_);
    on_file = playback_.has_value();
  }
  if (on_file && !calibrated_on_file_.exchange(true)) {
    add_event("calibration", "models set on the file: they hold for every frame (a recording's own set aside)");
  }
  Event e;
  e.source = "model";
  e.frame_number = timeline_frame();
  e.message = (!id.empty() ? "model reset: " + id : std::string("models reset")) + (why.empty() ? "" : ": " + why);
  e.data = !id.empty() ? Json{{"id", id}, {"model", nullptr}} : Json{{"all", true}};
  add_event(std::move(e));
  changed({"calibration"});
}

void Tracker::remount_camera(int camera, int degrees, bool mirror, bool by_person) {
  const int was = camera_rotation(camera);
  const bool was_mirror = camera_mirror(camera);
  if (camera < 0 || camera >= kMaxCameras || (degrees == was && mirror == was_mirror)) return;
  auto apply = [&] {
    rotation_[static_cast<std::size_t>(camera)].store(degrees, std::memory_order_relaxed);
    mirror_[static_cast<std::size_t>(camera)].store(mirror, std::memory_order_relaxed);
    if (!by_person) return;
    // A person remounted the camera or changed its mirror: its image's axes are new. The eyes' regions move with the image (the first
    // view of each eye this camera shows, as views() reads them); what was fitted to the old axes is forgotten, never carried over (the
    // PI, 2026-11-25: nobody remounts a camera and expects the calibration to hold).
    int raw_w = 0, raw_h = 0;
    {
      std::shared_lock lock(source_mutex_);
      if (source_) {
        const auto cams = source_->cameras();
        if (camera < static_cast<int>(cams.size())) {
          raw_w = cams[static_cast<std::size_t>(camera)].width;
          raw_h = cams[static_cast<std::size_t>(camera)].height;
        }
      }
    }
    if (raw_w > 0 && raw_h > 0) {
      const auto mapping = eye_mapping();
      for (Eye e : kEyes) {
        if (mapping[static_cast<std::size_t>(index(e))].camera != camera) continue;
        const std::string p = std::string("eyes.") + to_string(e) + ".";
        const auto snap = settings_.snapshot();
        auto num = [&](const char* k) {
          const int i = snap->index_of(p + k);
          return i < 0 ? 0 : static_cast<int>(std::get<std::int64_t>(snap->value(i)));
        };
        const Rect region{num("x"), num("y"), num("width"), num("height")};
        if (region.empty()) continue;
        const Rect moved = corrected_rect(uncorrected_rect(region, raw_w, raw_h, was, was_mirror), raw_w, raw_h, degrees, mirror);
        (void)settings_.set({{p + "x", std::int64_t{moved.x}}, {p + "y", std::int64_t{moved.y}},
                             {p + "width", std::int64_t{moved.width}}, {p + "height", std::int64_t{moved.height}}},
                            ChangeOrigin::Code);
      }
    }
    forget_models("", "camera " + std::to_string(camera) + " is mounted " + std::to_string(degrees) + "°" + (mirror ? ", flipped" : "") + " now");
  };
  std::lock_guard lifecycle(lifecycle_mutex_);
  if (states_.state() == State::Tracking) {
    with_live_side_paused(apply);
  } else {
    apply();
  }
}

void Tracker::remake_views(const std::string& path) {
  std::lock_guard lifecycle(lifecycle_mutex_);
  const State st = states_.state();
  auto apply = [&] {
    // The views, the eye of each (one pipeline per view of an eye) and the layout the samples and the recording's columns are read by.
    make_pipelines();
    declare_plugins();
    for (const auto& p : plugin_problems()) add_event("core", "the steps don't fit the views after " + path + " changed: " + p);
  };
  if (st == State::Tracking) {
    with_live_side_paused([&] {
      apply();
      // What was fitted to what the camera showed of an eye is forgotten, as when a camera is remounted: it shows another eye now, or the same from elsewhere.
      forget_models("", path + " changed");
    });
  } else if (st == State::Idle || st == State::Error) {
    apply();
  }
}

void Tracker::sync_mounting() {
  const auto snap = settings_.snapshot();
  for (int c = 0; c < kMaxCameras; ++c) {
    if (snap->index_of(camera_rig_prefix(c) + "rotation") < 0) break;
    const CameraRig rig = oi::camera_rig(*snap, c);
    rotation_[static_cast<std::size_t>(c)].store(rig.rotation, std::memory_order_relaxed);
    mirror_[static_cast<std::size_t>(c)].store(rig.mirror, std::memory_order_relaxed);
  }
}

std::vector<CameraInfo> Tracker::camera_infos() const {
  std::vector<CameraInfo> out = source_->cameras();
  for (std::size_t c = 0; c < out.size(); ++c) rotated_size(out[c].width, out[c].height, camera_rotation(static_cast<int>(c)));
  return out;
}

std::vector<EyeRegion> Tracker::views() const {
  const auto snap = settings_.snapshot();
  auto num = [&](const std::string& path) {
    const int i = settings_.index_of(path);
    return i < 0 ? 0 : static_cast<int>(std::get<std::int64_t>(snap->value(i)));
  };
  const auto cams = source_->cameras();
  const auto from_source = source_->views();
  // What a camera sends: its hardware ROI (<the source's address>camera<N>.roi.*, UI-SPEC 5.2), kept
  // within the sensor; the whole sensor without one. The ROI is the camera's, fixed for consistent
  // videos and frame rate; the eye regions are where the eye steps look within it.
  auto sends = [&](int c) {
    const auto& cam = cams[static_cast<std::size_t>(c)];
    const Rect sensor{0, 0, cam.width, cam.height};
    const std::string p = camera_setting_path(source_->id(), c, "roi.");
    const Rect roi{num(p + "x"), num(p + "y"), num(p + "width"), num(p + "height")};
    // In the sensor's own axes; the frames come turned and flipped (CameraRig::rotation, mirror), so the rectangle does too.
    const int turn = camera_rotation(c);
    int tw = cam.width, th = cam.height;
    rotated_size(tw, th, turn);
    if (roi.width <= 0 || roi.height <= 0 || sensor.width <= 0 || sensor.height <= 0) return Rect{0, 0, tw, th};
    const int w = std::min(roi.width, sensor.width), h = std::min(roi.height, sensor.height);
    return corrected_rect(Rect{std::clamp(roi.x, 0, sensor.width - w), std::clamp(roi.y, 0, sensor.height - h), w, h},
                          cam.width, cam.height, turn, camera_mirror(c));
  };
  // Every camera that sees an eye gives it a view (PLUGINS-SPEC 19.4); a camera that sees both
  // eyes, or the face, gives both a view, in two regions (or as a frame-set stage finds them).
  std::vector<EyeRegion> eyes[kEyeCount];
  std::vector<EyeRegion> together;  // views of both eyes at once, after the eyes'
  const int given = views_given_.load();
  for (int c = 0; c < static_cast<int>(cams.size()); ++c) {
    const int i = settings_.index_of(camera_sees_path(c));
    const std::string sees = std::get<std::string>(snap->value(i));
    // A camera that sees the face gives the views its frame-set steps give (PLUGINS-SPEC 19.4):
    // each eye's (eye regions), one of both eyes together (a strip), or none.
    const bool face = sees == "face";
    if (face && (given & 2)) {
      EyeRegion r;
      r.camera = c;
      r.both = true;
      together.push_back(r);
    }
    if (face && !(given & 1)) continue;
    const bool both = sees == "both eyes" || face;
    const std::string source_sees = camera_view_of(*source_, c);
    for (Eye e : kEyes) {
      if (!(both || sees == std::string(to_string(e)) + " eye")) continue;
      EyeRegion r;
      r.camera = c;
      r.eye = e;
      // Where in the image: the eye's region set (its first view only; within what the camera
      // sends, one wholly outside it is ignored), else the source's when it sees the camera as
      // the settings do, else half of what the camera sends when it shows both eyes (it faces
      // the subject: the subject's right eye is on the left), else all of it.
      auto& list = eyes[static_cast<std::size_t>(index(e))];
      Rect set;
      if (list.empty()) {
        const std::string p = std::string("eyes.") + to_string(e) + ".";
        set = Rect{num(p + "x"), num(p + "y"), num(p + "width"), num(p + "height")};
      }
      const Rect sent = sends(c);
      if (set.width > 0 && set.height > 0 && sent.width > 0 && sent.height > 0) {
        set = intersection(set, sent);
      }
      const EyeRegion* src = nullptr;
      for (const auto& v : from_source) {
        if (v.eye == e && v.camera == c) src = &v;
      }
      if (set.width > 0 && set.height > 0) {
        r.region = set;
      } else if (face) {
        r.region = {};  // the whole image, until a frame-set stage finds the eye
      } else if (src && source_sees == sees) {
        r.region = src->region;  // the source's (a recording's regions, a rendered rig's halves), in its sensor's axes
        if (!r.region.empty()) {
          r.region = corrected_rect(r.region, cams[static_cast<std::size_t>(c)].width, cams[static_cast<std::size_t>(c)].height,
                                    camera_rotation(c), camera_mirror(c));
        }
        r.corners = src->corners;
      } else if (both) {
        const int half = sent.width / 2;
        r.region = e == Eye::Left ? Rect{sent.x + half, sent.y, sent.width - half, sent.height}
                                  : Rect{sent.x, sent.y, half, sent.height};
      }
      list.push_back(r);
    }
  }
  std::vector<EyeRegion> out;
  for (const auto& list : {eyes[0], eyes[1], together}) {
    for (const auto& r : list) {
      if (static_cast<int>(out.size()) < kMaxViews) out.push_back(r);
    }
  }
  return out;
}

std::array<EyeRegion, kEyeCount> Tracker::eye_mapping() const {
  std::array<EyeRegion, kEyeCount> m{};
  for (const auto& v : views()) {
    if (v.both) continue;
    auto& r = m[static_cast<std::size_t>(index(v.eye))];
    if (r.camera < 0) r = v;
  }
  return m;
}

int Tracker::eye_seen_by(int camera) const {
  int eye = -1, seen = 0;
  for (const EyeRegion& r : views()) {
    if (r.camera != camera || r.both) continue;
    if (seen == 0 || index(r.eye) != eye) ++seen;
    eye = index(r.eye);
  }
  return seen == 1 ? eye : -1;
}

namespace {

/// A camera's report as source.describe gives it: a value the camera can't say is null.
Json camera_report_json(const CameraReport& r) {
  auto number = [](double v) { return std::isfinite(v) ? Json(v) : Json(nullptr); };
  Json out = {{"device", r.device},
              {"sensor", {{"width", r.sensor_width}, {"height", r.sensor_height}}},
              {"exposure_ms", number(r.exposure_ms)},
              {"gain_db", number(r.gain_db)}};
  if (!r.serial.empty()) out["serial"] = r.serial;
  if (!r.roi.empty()) out["roi"] = {{"x", r.roi.x}, {"y", r.roi.y}, {"width", r.roi.width}, {"height", r.roi.height}};
  if (!r.note.empty()) out["note"] = r.note;
  return out;
}

}  // namespace

Json Tracker::source_contract() const {
  // What the source's step gives (PLUGINS-SPEC 9.1): its own outputs and the cameras' model, as
  // declared. Read first, so the profile's lock is never taken under the source's.
  std::vector<std::pair<std::string, std::string>> own;
  for (const auto& d : declarations()) {
    if (d.step != kSourceStep) continue;
    for (const auto& o : d.provides) {
      if (o.def->kind == OutputKind::Image) continue;  // the cameras' images: below, as they see now
      own.emplace_back(o.def->id, o.note.empty() ? o.def->name : o.note);
    }
  }
  std::shared_lock lock(source_mutex_);
  Json out = {{"id", source_ ? source_->id() : std::string()}, {"outputs", Json::array()}, {"cameras", Json::array()}};
  if (!source_) return out;
  const auto snap = settings_.snapshot();
  const auto cams = camera_infos();
  for (int c = 0; c < static_cast<int>(cams.size()); ++c) {
    std::string view = camera_view_of(*source_, c);
    const int i = settings_.index_of(camera_sees_path(c));
    if (i >= 0) {
      if (const auto* v = std::get_if<std::string>(&snap->value(i))) view = *v;
    }
    const CameraInfo& cam = cams[static_cast<std::size_t>(c)];
    // What an interface needs to draw it (ENGINE-SPEC 5.7): its sensor's size, its rate, its role.
    Json entry = {{"name", cam.name},
                  {"sees", view},
                  {"role", to_string(cam.role)},
                  {"width", cam.width},
                  {"height", cam.height},
                  {"frame_rate", cam.frame_rate},
                  {"color", cam.color},
                  {"clock", to_string(cam.clock)}};
    // What the camera says it applied of what was asked (PLUGINS-SPEC 8.15); a camera that can't say has none.
    if (const auto report = source_->report(c)) entry["report"] = camera_report_json(*report);
    out["cameras"].push_back(std::move(entry));
  }
  // The cameras' images as each camera sees now (a camera's view changed while idle shows at once;
  // the step declares them again when tracking starts), then the rest.
  for (const auto& image : camera_images(*source_, *snap)) out["outputs"].push_back({{"id", image.id}, {"note", image.note}});
  for (const auto& [id, note] : own) out["outputs"].push_back({{"id", id}, {"note", note}});
  const Capabilities caps = source_->capabilities();
  out["capabilities"] = {{"seekable", caps.seekable},
                         {"movable_roi", caps.movable_roi},
                         {"exposure_control", caps.exposure_control},
                         {"hardware_timestamps", caps.hardware_timestamps}};
  return out;
}

std::vector<CameraImage> camera_images(const FrameSource& source, const SettingsSnapshot& settings) {
  std::vector<CameraImage> out;
  auto add = [&](const std::string& id, const std::string& note) {
    for (auto& o : out) {
      if (o.id == id) {
        o.note += "; " + note;
        return;
      }
    }
    out.push_back({id, note});
  };
  const auto cams = source.cameras();
  for (int c = 0; c < static_cast<int>(cams.size()); ++c) {
    std::string view = camera_view_of(source, c);
    if (const int i = settings.index_of(camera_sees_path(c)); i >= 0) {
      if (const auto* v = std::get_if<std::string>(&settings.value(i))) view = *v;
    }
    if (view == "nothing") continue;
    const CameraInfo& cam = cams[static_cast<std::size_t>(c)];
    if (view.find("eye") != std::string::npos) add(out::ImageEye::kId, cam.name + ": " + view);
    else add("oi/image/" + view, cam.name);  // the whole frame, named by what the camera sees: oi/image/face
    if (cam.color) add(out::ImageColor::kId, cam.name);
  }
  return out;
}

namespace {
std::mutex& views_mutex() {
  static std::mutex m;
  return m;
}
std::vector<std::string>& views_list() {
  static std::vector<std::string> v{"left eye", "right eye", "both eyes", "face", "scene", "retina", "nothing"};
  return v;
}
}  // namespace

std::vector<std::string> camera_views() {
  std::lock_guard lock(views_mutex());
  return views_list();
}

void register_camera_view(const std::string& name) {
  std::lock_guard lock(views_mutex());
  auto& v = views_list();
  if (std::find(v.begin(), v.end(), name) == v.end()) v.insert(v.end() - 1, name);  // before "nothing"
}

Json Tracker::analysis_config() const {
  std::lock_guard lock(profile_mutex_);
  return analysis_config_;
}

void Tracker::set_analysis(const Json& steps) { set_steps({{"analysis", steps}}); }

void Tracker::build_calibrations() {
  make_calibrations();
  declare_plugins();
}

std::vector<std::string> Tracker::record_outputs() const {
  std::lock_guard lock(profile_mutex_);
  return record_outputs_;
}

void Tracker::set_record_outputs(std::vector<std::string> outputs) {
  {
    std::lock_guard lock(profile_mutex_);
    record_outputs_ = std::move(outputs);
  }
  add_event("core", "record list: " + Json(record_outputs()).dump());
  changed({"recording", "profile"});
}

std::vector<std::string> Tracker::produced_outputs() const {
  std::lock_guard lock(profile_mutex_);
  std::vector<std::string> out;
  auto add = [&](const std::string& id) {
    if (std::find(out.begin(), out.end(), id) == out.end()) out.push_back(id);
  };
  for (const auto& d : declarations_) {
    for (const auto& o : d.provides) {
      if (o.def->kind != OutputKind::Model) add(o.def->id);  // a model is kept once (PLUGINS-SPEC 3.3)
    }
  }
  return out;
}

namespace {
/// A window a step declared (PLUGINS-SPEC 23.3, 23.7 decision 4), in ms: the ms it gave, or one of its own
/// settings' (a number in seconds, like every window setting), as `settings` has it. 0 when neither says a
/// positive length.
double window_ms(double ms, const std::string& setting, const SettingsSnapshot& settings) {
  double w = ms;
  if (!setting.empty()) {
    w = 0.0;
    if (const int i = settings.index_of(setting); i >= 0) {
      const Value& v = settings.value(i);
      if (std::holds_alternative<double>(v)) w = std::get<double>(v) * 1000.0;
      if (std::holds_alternative<std::int64_t>(v)) w = static_cast<double>(std::get<std::int64_t>(v)) * 1000.0;
    }
  }
  return std::isfinite(w) && w > 0 ? w : 0.0;
}
}  // namespace

Json Tracker::pipeline_list() const {
  Json available = Json::array();
  for (const auto& s : FrameSetStageRegistry::instance().all()) {
    available.push_back({{"name", s.id}, {"description", s.description}, {"scope", "frameset"}});
  }
  for (const auto& s : StageRegistry::instance().all()) {
    available.push_back({{"name", s.id}, {"description", s.description}, {"scope", "eye"}});
  }
  const Json lists = step_lists();
  const std::vector<ComponentDeclaration> decls = declarations();
  struct Info {
    int list = 0;  // 0 frameset, 1 eye, 2 calibration, 3 analysis: the order they run in
    std::string key, component;
    Json inputs;
    int rank = 0;  // where it runs (run_rank): an eye step that reads ahead after the calibrations
  };
  std::map<std::string, Info> info;
  int rank = 0;
  for (const char* key : {"frameset", "eye", "calibration", "analysis"}) {
    for (const auto& s : steps_of(lists.value(key, Json::array()), StepGroup::Eye)) info[s.id] = {rank, key, s.component, s.inputs};
    ++rank;
  }
  // The source's own outputs (PLUGINS-SPEC 9.1): the step "source", before every list.
  for (const auto& d : decls) {
    if (d.step == kSourceStep) info[kSourceStep] = {-1, "source", source_step_.component, Json::object()};
  }
  for (const auto& d : decls) {
    if (const auto it = info.find(d.step); it != info.end()) {
      static constexpr StepGroup kGroups[] = {StepGroup::FrameSet, StepGroup::Eye, StepGroup::Calibration, StepGroup::Analysis};
      it->second.rank = it->second.list < 0 ? run_rank(StepGroup::Source, false)
                                            : run_rank(kGroups[it->second.list], d.reads_ahead);
    }
  }
  // Each step that reads ahead (PLUGINS-SPEC 23.3): its windows and how late its outputs are, with
  // the settings as they are now (live; a recording's sidecar says what reprocessing used).
  std::map<std::string, AheadWindow> windows;
  for (auto& w : ahead_windows(*settings_.snapshot(), false)) windows[w.step] = std::move(w);
  // Whether step a reads step b, directly or not: b then can't feed a step a feeds (a loop).
  auto reads = [&](const std::string& a, const std::string& b) {
    std::vector<std::string> todo{a};
    std::set<std::string> seen;
    while (!todo.empty()) {
      const std::string s = todo.back();
      todo.pop_back();
      if (!seen.insert(s).second) continue;
      const auto it = info.find(s);
      if (it == info.end() || !it->second.inputs.is_object()) continue;
      for (const auto& [in, from] : it->second.inputs.items()) {
        if (!from.is_string()) continue;
        if (from.get<std::string>() == b) return true;
        todo.push_back(from.get<std::string>());
      }
    }
    return false;
  };
  Json order = Json::array();
  Json steps = Json::object();
  for (const auto& d : decls) {
    order.push_back(d.step);
    const auto me = info.find(d.step);
    if (me == info.end()) continue;
    Json inputs = Json::object();
    for (const auto& in : d.inputs) {
      Json candidates = Json::array();
      for (const auto& other : decls) {
        const auto them = info.find(other.step);
        if (other.step == d.step || them == info.end() || them->second.rank > me->second.rank) continue;
        bool provides = false;
        for (const auto& o : other.provides) provides = provides || o.def->id == in.def->id;
        if (!provides) continue;
        if (them->second.rank == me->second.rank && reads(other.step, d.step)) continue;
        candidates.push_back(other.step);
      }
      Json from = nullptr;
      if (me->second.inputs.is_object() && me->second.inputs.contains(in.def->id)) from = me->second.inputs[in.def->id];
      inputs[in.def->id] = {{"name", in.def->name}, {"from", from}, {"required", in.required}, {"candidates", candidates}};
    }
    steps[d.step] = {{"component", me->second.component}, {"list", me->second.key}, {"inputs", inputs}};
    if (const auto w = windows.find(d.step); w != windows.end()) {
      Json ahead = {{"past_ms", w->second.past_ms}, {"lookahead_ms", w->second.lookahead_ms}, {"delay_ms", w->second.delay_ms}};
      const double longer = window_ms(d.ahead_reprocessing_ms, d.ahead_reprocessing_setting, *settings_.snapshot());
      if (longer > w->second.lookahead_ms) ahead["reprocessing_lookahead_ms"] = longer;
      steps[d.step]["reads_ahead"] = std::move(ahead);
    }
  }
  // The steps whose components aren't here: in their lists, not run (PLUGINS-SPEC 21.4).
  Json missing = Json::array();
  for (const auto& m : missing_steps()) {
    missing.push_back({{"step", m.spec.id}, {"component", m.spec.component}, {"list", to_string(m.group)}, {"why", m.why}});
  }
  return {{"available", available},
          {"in_use", pipeline_config()},
          {"calibration", lists["calibration"]},
          {"analysis", lists["analysis"]},
          {"order", order},
          {"steps", steps},
          {"missing", missing}};
}

Json Tracker::calibration_config() const {
  std::lock_guard lock(profile_mutex_);
  return calibration_config_;
}

void Tracker::set_calibration(const Json& steps) { set_steps({{"calibration", steps}}); }

Json Tracker::calibration_list() const {
  // Not while the steps are being made again (loading a profile, set_steps): calibrations_, their
  // settings and the snapshot are replaced there, and the interface asks as it draws, at startup too.
  std::lock_guard lifecycle(lifecycle_mutex_);
  const auto snap = settings_.snapshot();
  bool on_file = false;
  {
    std::lock_guard lock(profile_mutex_);
    on_file = playback_.has_value();
  }
  const auto produced = produced_outputs();
  const bool cameras_known = rig_known();
  Json calibrations = Json::array();
  // Which eyes the next run's targets are for (PLUGINS-SPEC 20.4): calibration.target_eyes.
  const std::string eyes = std::get<std::string>(snap->value(settings_.index_of("calibration.target_eyes")));
  for (std::size_t ci = 0; ci < calibrations_.size(); ++ci) {
    const auto& c = calibrations_[ci];
    // Waiting for the cameras (PLUGINS-SPEC 8.14 (d)): every procedure of one that needs them.
    const bool waits = !cameras_known && ci < calibration_reads_cameras_.size() && calibration_reads_cameras_[ci];
    Json procs = Json::array();
    for (const auto& p : c->procedures(*snap)) {
      Json targets = Json::array();
      for (const auto& t : p.targets) targets.push_back({t.h, t.v});
      // One target calibrates until its model is in effect, then it corrects the drift (UI-SPEC 12).
      const bool calibrates = !p.until_model.model.empty() && models_.get(p.until_model.model) == nullptr;
      Json proc = {{"id", p.id},
                   {"name", calibrates ? p.until_model.name : p.name},
                   {"description", calibrates ? p.until_model.description : p.description},
                   {"targets", targets},
                   {"settle", p.settle_seconds},
                   {"collect", p.collect_seconds},
                   {"ready", p.needs_model.empty() || models_.get(p.needs_model) != nullptr}};
      if (!p.needs_model.empty()) {
        proc["needs_model"] = p.needs_model;
        proc["needs"] = p.needs;
      }
      if (!p.reference.empty()) {
        // Learned from every frame of a file (another tracker's gaze, OMLAB-SPEC 5.1, or a measure):
        // on a file whose frames, or the profile's steps, give that output.
        proc["reference"] = p.reference;
        const bool given = std::find(produced.begin(), produced.end(), p.reference) != produced.end();
        proc["ready"] = on_file && given;
        if (!on_file || !given) proc["needs"] = learns_from_needs(p.reference);
      }
      if (!p.amplitude_setting.empty()) proc["amplitude_setting"] = p.amplitude_setting;
      if (!p.count_setting.empty()) proc["count_setting"] = p.count_setting;
      if (!p.aspect_setting.empty()) proc["aspect_setting"] = p.aspect_setting;
      if (!p.repeats_setting.empty()) {
        proc["repeats_setting"] = p.repeats_setting;
        proc["repeats"] = p.repeats;
      }
      if (!p.option.setting.empty()) {
        // The procedure's switch: on regardless while its model is missing (forced).
        const bool forced = !p.option.on_without_model.empty() && models_.get(p.option.on_without_model) == nullptr;
        const int at = snap->index_of(p.option.setting);
        const bool set = at >= 0 && std::holds_alternative<bool>(snap->value(at)) && std::get<bool>(snap->value(at));
        proc["option"] = {{"setting", p.option.setting},
                          {"label", p.option.label},
                          {"on", forced || set},
                          {"forced", forced},
                          {"model", p.option.on_without_model}};
      }
      if (p.by_hand) proc["by_hand"] = true;  // no targets: placed on a frame (PLUGINS-SPEC 8.8.1)
      if (p.refines) proc["refines"] = true;  // no targets: refined as the frames come (PLUGINS-SPEC 8.8.4)
      if (waits) {
        proc["ready"] = false;
        proc["needs"] = kCamerasNotCalibrated;
      }
      procs.push_back(std::move(proc));
    }
    calibrations.push_back({{"name", c->id()}, {"procedures", procs}});
  }
  Json models = Json::array();
  for (const auto& m : models_.all()) models.push_back(m->to_json());
  // What the core gives that steps read like models, not fitted: the cameras' model (PLUGINS-SPEC
  // 8.14), with where the rig came from and its values (an interface draws the eye model through it).
  // Whether the source draws the targets (a headset): then only the screen's distance applies.
  bool drawn = false;
  {
    std::shared_lock lock(source_mutex_);
    drawn = source_ && source_->draws_targets();
  }
  return {{"calibrations", calibrations},
          {"models", models},
          {"rig", {{"known", cameras_known}}},
          {"cameras", cameras_status()},
          {"eyes", eyes},
          {"drawn_by_source", drawn},
          // The file playing gives its own targets (`oi/target`): a grid then runs on those, and asks for none (SPEC 16.9).
          {"file_gives_targets", on_file && std::find(produced.begin(), produced.end(), out::Target::kId) != produced.end()}};
}

HeldFrame Tracker::held_frame() {
  // The frame shown now: the latest sample and the frames it was measured on, which publish()
  // keeps together. Copied here, off the live thread; the frames go back to their pool at once.
  SampleRef sample;
  std::array<FrameRef, kMaxCameras> frames{};
  int count = 0;
  const double give_up = now() + 2.0;  // just started: the first frame, if it comes soon
  while (true) {
    {
      std::lock_guard lock(data_mutex_);
      sample = latest_;
      count = published_frames_count_;
      for (int c = 0; c < count; ++c) frames[static_cast<std::size_t>(c)] = published_frames_[static_cast<std::size_t>(c)];
    }
    if (sample || now() > give_up) break;
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  if (!sample) throw CommandError("no frame yet: wait for the cameras");
  HeldFrame held;
  held.sample = std::shared_ptr<const SampleBlock>(SampleBlock::copy_of(*sample));
  held.cameras = std::make_shared<const std::vector<HeldImage>>(held_images_of(frames, count));
  return held;
}

// ---- The Cameras stage (PLUGINS-SPEC 8.14 (d)) ----

Json Tracker::cameras_status() const {
  const auto snap = settings_.snapshot();
  const auto n = snap->rig().cameras.size();
  std::shared_lock lock(source_mutex_);
  Json out = Json::array();
  for (std::size_t c = 0; c < n; ++c) {
    const CameraRig rig = camera_rig(*snap, static_cast<int>(c));
    const int eye = source_ ? eye_seen_by(static_cast<int>(c)) : -1;
    out.push_back({{"camera", c},
                   {"eye", eye == 0 ? "left" : eye == 1 ? "right" : "both"},
                   {"calibration", to_string(rig.calibration)},
                   {"focal_px", rig.focal_px}});
  }
  return out;
}

Json Tracker::cameras_iris() {
  const HeldFrame held = held_frame();
  const SampleBlock& s = *held.sample;
  const SampleLayout& layout = s.layout();
  const auto snap = settings_.snapshot();
  Json cameras = Json::array();
  for (const auto& im : *held.cameras) {
    // The distance to the front of the eye the rig says: the one the focal length is made for.
    const CameraRig rig = camera_rig(*snap, im.camera);
    int eye_seen = -1;
    {
      std::shared_lock lock(source_mutex_);
      if (source_) eye_seen = eye_seen_by(im.camera);
    }
    const double side = eye_seen == 0 ? -0.5 : eye_seen == 1 ? 0.5 : 0.0;  // the left eye to -y
    const EyePopulation kind = population_of(*snap);  // the subject's kind of eye: where its eyes are and how far its apex is
    const double distance =
        norm(Vec3{.x = rig.x, .y = rig.y - side * kind.eye_distance_mm(), .z = rig.z}) - kind.shape().apex_mm();
    Json eyes = Json::array();
    for (int v = 0; v < layout.view_count(); ++v) {
      if (s.info.views[static_cast<std::size_t>(v)].camera != im.camera) continue;
      Json e = {{"eye", to_string(layout.view_eye(v))}};
      const auto pc = s.read<out::PupilCenter>(v);
      const auto el = s.read<out::PupilEllipse>(v);
      if (pc.good() && el.good() && el->ellipse.major > 0) {
        e["pupil"] = {pc->center.x, pc->center.y};
        std::vector<IrisMask> glints;
        if (const auto g = s.read<out::Glints>(v); g.good()) {
          for (std::int32_t k = 0; k < g->glints.count; ++k) {
            const auto& it = g->glints.items[static_cast<std::size_t>(k)];
            if (std::isnan(it.position.x) || std::isnan(it.position.y)) continue;
            const double r = glint_radius(it.size) + 2;  // the torsion step's halo
            glints.push_back({.x = it.position.x, .y = it.position.y, .r2 = r * r});
          }
        }
        if (LimbusFound f; iris_on(im, {pc->center.x, pc->center.y}, el->ellipse.major / 2, glints, f)) {
          e["iris_px"] = f.width_px;
          Json pts = Json::array();
          for (const Point& q : f.points) pts.push_back({q.x, q.y});
          e["points"] = std::move(pts);
        }
      }
      eyes.push_back(std::move(e));
    }
    std::string pixels;
    append_base64(pixels, im.gray.data(), im.gray.size());
    cameras.push_back({{"camera", im.camera},
                       {"roi", {im.roi.x, im.roi.y, im.roi.width, im.roi.height}},
                       {"width", im.width},
                       {"height", im.height},
                       {"pixels", std::move(pixels)},
                       {"eyes", std::move(eyes)},
                       {"distance_mm", distance}});
  }
  return {{"frame", s.info.frame_number}, {"cameras", std::move(cameras)}};
}

Json Tracker::cameras_by_iris(const Json& p) {
  if (!p.contains("cameras") || !p["cameras"].is_array() || p["cameras"].empty()) {
    throw CommandError("cameras: [{\"camera\": N, \"iris_px\": [w, …]}, …], each camera's irises as they look");
  }
  const auto snap = settings_.snapshot();
  std::string said;
  {
    std::shared_lock lock(source_mutex_);
    if (!source_) throw CommandError("no cameras");
    const auto infos = camera_infos();
    for (const auto& one : p["cameras"]) {
      const int c = one.value("camera", -1);
      if (c < 0 || c >= static_cast<int>(infos.size())) throw CommandError("no camera " + std::to_string(c));
      std::vector<double> widths;
      const Json w = one.value("iris_px", Json());
      for (const auto& x : w.is_array() ? w : Json::array({w})) {
        if (x.is_number() && x.get<double>() > 0) widths.push_back(x.get<double>());
      }
      if (widths.empty()) throw CommandError("camera " + std::to_string(c) + ": no iris marked");
      double sum = 0;
      for (const double x : widths) sum += x;
      const double iris_px = sum / static_cast<double>(widths.size());  // a camera that sees both eyes: their mean
      const int eye = eye_seen_by(c);
      const double iris_mm = population_of(*snap).iris_mm();  // assumed: nobody knows their own (PLUGINS-SPEC 8.13): the subject's kind of eye's
      // The camera where the rig has it: only its focal length (the PI, 2026-11-23).
      CameraRig rig;
      double distance = kNaN;
      const auto& info = infos[static_cast<std::size_t>(c)];
      if (!camera_by_iris(camera_rig(*snap, c), eye, info.width, info.height, iris_px, iris_mm, rig, &distance)) {
        throw CommandError("camera " + std::to_string(c) + ": its frame's size isn't known yet");
      }
      set_camera_rig(settings_, c, rig, ChangeOrigin::Code);
      char buf[200];
      std::snprintf(buf, sizeof buf, "%scamera %d: the iris %.1f px at %.1f mm (the rig's), %.1f mm assumed → focal length %.0f px",
                    said.empty() ? "" : "; ", c, iris_px, distance, iris_mm, rig.focal_px);
      said += buf;
    }
  }
  add_event("cameras", "Cameras calibrated by the iris: " + said);
  return {{"cameras", cameras_status()}, {"message", said}};
}

Json Tracker::cameras_target(const Json& p) {
  const int want = std::clamp(p.value("frames", 1), 1, 500);
  // The frames shown, one after another, each camera's image summed: the noise averages out (the old
  // OpenIris averaged 20). A camera's window moved: from there again. No new frame within a second
  // (a paused file): the frames so far.
  HeldFrame h = held_frame();
  std::uint64_t last = h.sample->info.frame_number;
  std::vector<HeldImage> images = *h.cameras;
  std::vector<std::vector<std::uint32_t>> sums;
  auto restart = [&] {
    sums.clear();
    for (const HeldImage& im : images) sums.emplace_back(im.gray.begin(), im.gray.end());
  };
  restart();
  int frames = 1;
  double give_up = now() + 1.0;
  auto newest = [this] {  // the frame shown now, without copying it
    std::lock_guard lock(data_mutex_);
    return latest_ ? latest_->info.frame_number : std::uint64_t{0};
  };
  while (frames < want && now() < give_up) {
    if (newest() == last) {
      std::this_thread::sleep_for(std::chrono::milliseconds(2));
      continue;
    }
    h = held_frame();
    if (h.sample->info.frame_number == last) continue;
    last = h.sample->info.frame_number;
    give_up = now() + 1.0;
    const std::vector<HeldImage>& next = *h.cameras;
    bool same = next.size() == images.size();
    for (std::size_t i = 0; same && i < next.size(); ++i) {
      same = next[i].camera == images[i].camera && next[i].roi == images[i].roi && next[i].gray.size() == images[i].gray.size();
    }
    if (!same) {
      images = next;
      restart();
      frames = 1;
      continue;
    }
    for (std::size_t i = 0; i < next.size(); ++i) {
      for (std::size_t k = 0; k < next[i].gray.size(); ++k) sums[i][k] += next[i].gray[k];
    }
    ++frames;
  }
  const auto snap = settings_.snapshot();
  Json cameras = Json::array();
  for (std::size_t i = 0; i < images.size(); ++i) {
    HeldImage& im = images[i];
    for (std::size_t k = 0; k < im.gray.size(); ++k) {
      im.gray[k] = static_cast<std::uint8_t>((sums[i][k] + static_cast<std::uint32_t>(frames / 2)) / static_cast<std::uint32_t>(frames));
    }
    const CameraRig rig = camera_rig(*snap, im.camera);
    int eye = -1;
    {
      std::shared_lock lock(source_mutex_);
      if (source_) eye = eye_seen_by(im.camera);
    }
    // The camera from the eye's center as the rig says now, to start the distance from.
    const Vec3 eye_center = eye >= 0 ? usual_eye_places(population_of(*snap).eye_distance_mm())[static_cast<std::size_t>(eye)] : Vec3{.x = 0.0, .y = 0.0, .z = 0.0};
    Json c = {{"camera", im.camera},
              {"eye", eye == 0 ? "left" : eye == 1 ? "right" : "both"},
              {"to_eye_mm", norm(Vec3{.x = rig.x, .y = rig.y, .z = rig.z} - eye_center)},
              {"roi", {im.roi.x, im.roi.y, im.roi.width, im.roi.height}},
              {"width", im.width},
              {"height", im.height}};
    DotGridFound g;
    if (find_dot_grid(im.gray.data(), im.width, im.height, im.width, im.roi.x, im.roi.y, g)) {
      c["grid"] = to_json(g);
      c["problem"] = target_problem(g, eye);
    } else {
      c["problem"] = "no grid in view: more light, better focus, or grid B (bigger dots)";
    }
    std::string pixels;
    append_base64(pixels, im.gray.data(), im.gray.size());
    c["pixels"] = std::move(pixels);
    cameras.push_back(std::move(c));
  }
  return {{"frame", last}, {"frames", frames}, {"cameras", std::move(cameras)}};
}

Json Tracker::cameras_by_target(const Json& p) {
  TargetOptions o;
  o.ruler_x_mm = p.value("ruler_x_mm", kTargetRulerMm);
  o.ruler_y_mm = p.value("ruler_y_mm", kTargetRulerMm);
  o.eye_behind_mm = p.value("eye_behind_mm", o.eye_behind_mm);
  o.distance_mm = p.value("distance_mm", o.distance_mm);
  o.k1 = p.value("k1", true);
  const bool apply = p.value("apply", false);
  if (!p.contains("views") || !p["views"].is_array() || p["views"].empty()) {
    throw CommandError("views: [{\"position_mm\": p, \"cameras\": [{\"camera\": N, \"frames\": n, \"grid\": the grid "
                       "cameras.target found}, …]}, …]");
  }
  std::map<int, std::vector<TargetView>> by_camera;
  for (const auto& v : p["views"]) {
    const double position = v.value("position_mm", kNaN);
    if (!std::isfinite(position)) throw CommandError("each view needs its position_mm");
    for (const auto& c : v.value("cameras", Json::array())) {
      TargetView tv;
      tv.position_mm = position;
      tv.frames = c.value("frames", 1);
      if (!from_json(c.value("grid", Json()), tv.grid)) throw CommandError("a view's grid isn't one cameras.target gives");
      by_camera[c.value("camera", -1)].push_back(std::move(tv));
    }
  }
  const auto snap = settings_.snapshot();
  Json results = Json::array();
  std::vector<std::pair<int, CameraRig>> fitted;
  std::string said, failed;
  {
    std::shared_lock lock(source_mutex_);
    if (!source_) throw CommandError("no cameras");
    const auto infos = camera_infos();
    for (const auto& [c, views] : by_camera) {
      if (c < 0 || c >= static_cast<int>(infos.size())) throw CommandError("no camera " + std::to_string(c));
      const int eye = eye_seen_by(c);
      const auto& info = infos[static_cast<std::size_t>(c)];
      TargetFit fit;
      std::string why;
      Json r = {{"camera", c}, {"eye", eye == 0 ? "left" : eye == 1 ? "right" : "both"}, {"views", views.size()}};
      if (!camera_by_target(camera_rig(*snap, c), eye, info.width, info.height, views, o, fit, why)) {
        r["error"] = why;
        failed += (failed.empty() ? "" : "; ") + ("camera " + std::to_string(c) + ": " + why);
        results.push_back(std::move(r));
        continue;
      }
      double lo = views[0].position_mm, hi = lo;
      for (const TargetView& v : views) lo = std::min(lo, v.position_mm), hi = std::max(hi, v.position_mm);
      r.update({{"grid", printed_grids()[static_cast<std::size_t>(fit.grid)].name},
                {"grid_eye", eye_key(fit.eye)},
                {"dots", fit.dots},
                {"distance_measured", fit.distance_measured},
                {"rms_px", fit.rms_px},
                {"view_rms_px", fit.view_rms_px},
                {"rms_um", 1000 * fit.rms_px / fit.px_per_mm},
                {"px_per_mm", fit.px_per_mm},
                {"focal_px", fit.rig.focal_px},
                {"focal_spread_px", fit.focal_spread_px},
                {"k1", fit.rig.k1},
                {"k1_spread", fit.k1_spread},
                {"distance_mm", fit.distance_mm},
                {"distance_spread_mm", fit.distance_spread_mm},
                {"azimuth_deg", fit.azimuth_deg},
                {"azimuth_spread_deg", fit.azimuth_spread_deg},
                {"elevation_deg", fit.elevation_deg},
                {"elevation_spread_deg", fit.elevation_spread_deg},
                {"head_up_deg", fit.head_up_deg},
                {"roll_spread_deg", fit.roll_spread_deg},
                {"rig", to_json(fit.rig)}});
      results.push_back(std::move(r));
      fitted.emplace_back(c, fit.rig);
      char buf[320];
      std::snprintf(buf, sizeof buf,
                    "%scamera %d: grid %s, %zu views from %.2f to %.2f mm, error %.3f px; focal length %.0f px, %.1f mm from "
                    "the eye's center%s",
                    said.empty() ? "" : "; ", c, printed_grids()[static_cast<std::size_t>(fit.grid)].name, views.size(), lo, hi,
                    fit.rms_px, fit.rig.focal_px, fit.distance_mm,
                    fit.distance_measured ? "" : " (one position: the distance assumed)");
      said += buf;
    }
  }
  if (apply) {
    // All or nothing: a camera that can't be calibrated stops the others too.
    if (!failed.empty()) throw CommandError(failed);
    for (const auto& [c, rig] : fitted) {
      set_camera_rig(settings_, c, rig, ChangeOrigin::Code);
    }
    add_event("cameras", "Cameras calibrated with the printed dot grid: " + said);
  }
  return {{"results", std::move(results)}, {"cameras", cameras_status()}, {"message", said}};
}

// ---- The procedure running (calibration_run.hpp, PLUGINS-SPEC 8.4) ----

/// What a run asks of the core, and what it reads from it: the tracker's, for the run's calibration.
class Tracker::RunCore : public RunControl {
 public:
  RunCore(Tracker& t, std::string component) : t_(t), component_(std::move(component)) {}

  double show_target(bool visible, const Target& at, TargetEyes eyes) override {
    std::shared_lock lock(t_.source_mutex_);
    if (!t_.source_) return kNaN;
    // A display the source draws (a headset): to the eyes that see it (PLUGINS-SPEC 20.4); not when a program shows the
    // targets (shown_by), whose display is its own: only a simulated subject, which has no display, still looks at them.
    const double distance = target_distance(*t_.settings_.snapshot());
    if (!by_program) t_.source_->show_target(visible, at.h, at.v, distance, eyes);
    SimulatedSubject* subject = t_.source_->subject();
    if (subject == nullptr) return kNaN;  // a real subject sees the target now
    if (!visible) {
      subject->look_away();
      return kNaN;
    }
    return subject->look_at(at, distance);
  }
  void show_background(double level) override {
    std::shared_lock lock(t_.source_mutex_);
    if (t_.source_) t_.source_->show_background(level);
  }
  bool target_shown() override {
    if (by_program) return true;  // its display is the program's: the engine counts from when it announced the target
    std::shared_lock lock(t_.source_mutex_);
    return !t_.source_ || t_.source_->target_shown();
  }
  void play_file(std::int64_t first, std::int64_t last) override {
    if (!on_file()) throw CommandError("it runs on a video or recording");
    plays = true;
    first_frame = first;
    last_frame = last;
  }
  void cameras_every(double seconds) override {
    t_.run_cameras_every_ = seconds;
    if (seconds < 0) t_.clear_run_cameras();
  }
  HeldFrame latest() override { return t_.held_frame(); }
  void event(const std::string& text, std::uint64_t frame_number, Json data, double time) override {
    Event e;
    e.frame_number = frame_number;
    e.source = "calibration";
    e.message = text;
    e.data = std::move(data);
    e.time = time;
    t_.add_event(std::move(e));
  }
  void changed() override { t_.changed({"calibration"}); }
  [[nodiscard]] SettingsSnapshotPtr settings() const override { return t_.settings_.snapshot(); }
  [[nodiscard]] Models models() const override { return Models(&t_.models_); }
  [[nodiscard]] std::shared_ptr<const Model> model(const std::string& id) const override { return t_.models_.get(id); }
  [[nodiscard]] std::shared_ptr<const Rig> rig() const override { return t_.settings_.snapshot()->rig_ptr(); }
  [[nodiscard]] bool on_file() const override {
    std::lock_guard lock(t_.profile_mutex_);
    return t_.playback_.has_value();
  }
  [[nodiscard]] std::int64_t file_frames() const override {
    std::shared_lock lock(t_.source_mutex_);
    return t_.source_ ? t_.source_->frame_count() : 0;
  }
  [[nodiscard]] std::int64_t file_position() const override {
    std::shared_lock lock(t_.source_mutex_);
    return t_.source_ ? t_.source_->position() : 0;
  }
  [[nodiscard]] double file_rate() const override {
    std::shared_lock lock(t_.source_mutex_);
    double rate = 0;
    if (t_.source_) {
      for (const auto& c : t_.camera_infos()) rate = std::max(rate, c.frame_rate);
    }
    return rate;
  }
  [[nodiscard]] std::uint64_t file_frame_set(std::int64_t position) const override {
    std::shared_lock lock(t_.source_mutex_);
    return t_.source_ ? t_.source_->frame_set_at(position) : static_cast<std::uint64_t>(std::max<std::int64_t>(position, 0));
  }
  void stop_file() override {
    std::shared_lock lock(t_.source_mutex_);
    if (t_.source_) t_.source_->stop();
  }
  [[nodiscard]] bool produced(const std::string& output) const override {
    const auto produced = t_.produced_outputs();
    return std::find(produced.begin(), produced.end(), output) != produced.end();
  }
  [[nodiscard]] bool step_gives(const std::string& output) const override {
    const std::string step = step_of();
    for (const auto& d : t_.declarations()) {
      if (d.step != step) continue;
      for (const auto& o : d.provides) {
        if (o.def->id == output) return true;
      }
    }
    return false;
  }
  [[nodiscard]] GazePoint step_gaze(const SampleBlock& s) const override {
    // The samples' own time (a camera's clock; the host's without one), as the procedures' targets;
    // its step's gaze (several calibrations may give it, PLUGINS-SPEC 18.6).
    GazePoint p;
    p.t = s.info.time;
    const std::string step = step_of();
    const SampleLayout& layout = s.layout();
    const int index = out::GazeConjugateAngles::def().index;
    for (const auto& e : layout.entries()) {
      if (e.def->index != index || e.producer < 0 || layout.producers()[static_cast<std::size_t>(e.producer)] != step) continue;
      const auto g = s.at<out::GazeConjugateAngles>(&e);
      if (g.good()) {
        p.h = g->h;
        p.v = g->v;
      }
      break;
    }
    return p;
  }

  bool by_program = false;  // calibration.start {"shown_by": "program"}: a program shows the targets, not the source's display
  bool plays = false;  // play_file asked: the frames below, played once the run is in place
  std::int64_t first_frame = 0, last_frame = 0;

 private:
  [[nodiscard]] std::string step_of() const {
    for (std::size_t i = 0; i < t_.calibrations_.size() && i < t_.calibration_steps_.size(); ++i) {
      if (t_.calibrations_[i] && t_.calibrations_[i]->id() == component_) return t_.calibration_steps_[i].id;
    }
    return {};
  }
  Tracker& t_;
  std::string component_;
};

Tracker::LiveRun::~LiveRun() { run.reset(); }  // the run first: it holds its core by reference

void Tracker::start_procedure(const std::string& component, const std::string& procedure, const Json& options) {
  const State st = states_.state();
  Calibration* found = nullptr;
  for (const auto& c : calibrations_) {
    if (c->id() == component) found = c.get();
  }
  if (!found) throw CommandError("the calibration \"" + component + "\" isn't in use");
  const auto snap = settings_.snapshot();
  std::optional<ProcedureInfo> info;
  for (auto& p : found->procedures(*snap)) {
    if (p.id == procedure || procedure.empty()) {
      info = p;
      break;
    }
  }
  if (!info) throw CommandError("\"" + component + "\" has no procedure \"" + procedure + "\"");
  if (!info->needs_model.empty() && !models_.get(info->needs_model)) throw CommandError(info->needs);
  // Who shows the targets: an interface's window (the default), or the program that starts the run, which draws each one where
  // the events say and whose end stops the run (PLUGINS-SPEC 8.3).
  const Json shown = options.is_object() ? options.value("shown_by", Json("interface")) : Json("interface");
  if (!shown.is_string() || (shown != "interface" && shown != "program")) throw CommandError("shown_by is \"interface\" or \"program\"");
  const bool by_program = shown == "program";
  // A targets file is read on the engine's computer, where the file plays: not named from another (playback is local only, SPEC 16.6).
  if (options.is_object() && options.contains("targets_file") && CommandRegistry::caller().client != 0) {
    throw CommandError("targets_file is read on the engine's computer only (playback and reprocessing are local only)");
  }
  for (std::size_t i = 0; i < calibrations_.size() && i < calibration_reads_cameras_.size(); ++i) {
    if (calibrations_[i].get() == found && calibration_reads_cameras_[i] && !rig_known()) {
      throw CommandError(kCamerasNotCalibrated);
    }
  }
  {
    std::lock_guard lock(procedure_mutex_);
    if (run_.active) throw CommandError("a calibration is already running: stop it first");
  }
  auto core = std::make_shared<RunCore>(*this, component);
  const bool tracking = st == State::Tracking;
  if (!core->on_file() && !tracking) throw CommandError("start tracking before calibrating");
  if (by_program) {
    if (core->on_file()) throw CommandError("a video or recording shows no targets: shown_by \"program\" is for cameras");
    if (info->targets.empty()) throw CommandError("\"" + info->id + "\" shows no targets for a program to draw");
    core->by_program = true;
  }
  auto drop_cameras = [&] {
    run_cameras_every_ = -1.0;
    clear_run_cameras();
  };
  std::unique_ptr<CalibrationRun> run;
  try {
    run = found->run(*info, options, *core);
  } catch (const CommandError&) {
    drop_cameras();
    throw;
  } catch (const std::exception& e) {
    drop_cameras();
    throw CommandError(e.what());
  }
  if (!run) {
    drop_cameras();
    throw CommandError("\"" + component + "\" gave no run for \"" + info->id + "\"");
  }
  std::optional<PlaybackState> pb;
  if (core->plays) {
    {
      std::lock_guard lock(profile_mutex_);
      pb = playback_;
    }
    if (!pb || reprocessing_) {
      drop_cameras();
      throw CommandError(!pb ? "it runs on a video or recording" : "the file is being processed from start to end already");
    }
    // Those frames again, as fast as possible, nothing recorded; the file plays again when tracking
    // stops (stop(), as after reprocessing).
    stop();
    std::lock_guard lifecycle(lifecycle_mutex_);
    install_source(playback_source(*pb, true));
    source_->seek(core->first_frame);
    finished_ = false;  // started again where the window starts, not from the file's beginning
    reprocessing_ = true;
    teaching_ = true;
    recorded_timing_ = true;  // the file's own times, as reprocessing: no live latency to measure
  } else if (!tracking) {
    drop_cameras();
    throw CommandError("start tracking before calibrating");
  }
  auto live = std::make_shared<LiveRun>();
  live->core = core;
  live->run = std::move(run);
  {
    std::lock_guard lock(procedure_mutex_);
    run_ = ActiveRun{};
    run_.active = true;
    calibrating_.store(true, std::memory_order_release);
    run_.component = component;
    run_.procedure = info->id;
    run_.name = info->name;
    run_.plays_file = core->plays;
    run_.by_program = by_program;
    run_.client = CommandRegistry::caller().client;
    run_.live = live;
    for (const auto& m : models_.all()) run_.models_before.push_back(*m);
    last_result_ = Json();
    last_points_ = Json();
  }
  SampleLayoutPtr pipeline_layout;  // what the calibration's inputs are connected to: the points it fits on follow
  {
    std::lock_guard lock(profile_mutex_);
    pipeline_layout = layout_;
  }
  {
    std::lock_guard lock(run_signal_mutex_);
    const std::uint64_t number = run_signal_.run + 1;
    run_signal_ = RunSignal{};
    run_signal_.run = number;
    run_signal_.calibration = found;
    run_signal_.settings = settings_.snapshot();
    if (pipeline_layout) run_signal_.names = found->signal_points(*run_signal_.settings, *pipeline_layout);
  }
  procedure_active_ = true;
  if (core->plays) {
    try {
      start(Pacing::AsFastAsPossible);
    } catch (...) {
      stop_procedure();
      reprocessing_ = false;
      teaching_ = false;
      recorded_timing_ = false;
      std::lock_guard lifecycle(lifecycle_mutex_);
      if (states_.state() == State::Error) states_.transition(State::Idle);
      install_source(playback_source(*pb, false));
      throw;
    }
  }
  add_event("calibration", "started: " + component + " " + info->name);
  changed({"calibration"});
}

Json Tracker::run_command(const std::string& name, const Json& params) {
  std::shared_ptr<LiveRun> live;
  {
    std::lock_guard lock(procedure_mutex_);
    if (!run_.active || !run_.live) throw CommandError("no procedure is running: start one first");
    if (run_.fitting) throw CommandError("fitting what was collected");
    live = run_.live;
  }
  Json out = live->run->command(name, params);
  finish_if_collected(live);
  // Collected by this command, but taken on the analysis thread meanwhile: its fit, as though this
  // command had made it (calibration.place answers with the result).
  std::unique_lock lock(procedure_mutex_);
  run_ended_.wait(lock, [&] { return !(run_.fitting && run_.live == live); });
  return out;
}

Json Tracker::placing() { return run_command("placing", Json::object()); }
Json Tracker::preview(const Json& placed) { return run_command("preview", placed); }
Json Tracker::place(const Json& placed) {
  (void)run_command("place", placed);
  return calibration_status();
}
Json Tracker::fixations(const Json& params) { return run_command("fixations", params); }
Json Tracker::refining() { return run_command("refining", Json::object()); }
void Tracker::finish_refining() { (void)run_command("finish", Json::object()); }

void Tracker::stop_procedure() { end_procedure("stopped", "stopped"); }

void Tracker::client_gone(int client) {
  if (client != 0) end_procedure("disconnected", "the program showing the targets disconnected", client);
}

void Tracker::end_procedure(const std::string& ended, const std::string& message, int only_client) {
  bool was = false;
  std::shared_ptr<LiveRun> live;
  std::string component, procedure;
  {
    std::lock_guard lock(procedure_mutex_);
    was = run_.active && (only_client < 0 || (run_.by_program && run_.client == only_client && !run_.fitting));
    if (was) {
      component = run_.component;
      procedure = run_.procedure;
      last_result_ = {{"ok", false}, {"component", component}, {"procedure", procedure}, {"message", message}};
      last_points_ = Json();
      live = std::move(run_.live);
      run_ = ActiveRun{};
      calibrating_.store(false, std::memory_order_release);
    }
  }
  run_ended_.notify_all();
  procedure_active_ = false;
  run_cameras_every_ = -1.0;
  clear_run_cameras();
  live.reset();  // the run ends, its threads with it (the thread feeding it may hold it a moment longer)
  if (!was) return;
  {
    std::shared_lock lock(source_mutex_);
    if (source_ && source_->subject()) source_->subject()->look_away();
    if (source_) source_->show_target(false, 0, 0, kFarAway, TargetEyes::Both);
  }
  // The end of the run, once: a program that showed its targets learns it here (PLUGINS-SPEC 8.3).
  Event e;
  e.frame_number = timeline_frame();
  e.source = "calibration";
  e.message = ended == "stopped" ? "stopped" : "stopped: " + message;
  e.data = {{"event", "end"}, {"ended", ended}, {"ok", false}, {"component", component}, {"procedure", procedure}, {"message", message},
            {"models", Json::array()}};
  add_event(std::move(e));
  changed({"calibration"});
}

Json Tracker::calibration_status() const {
  std::shared_ptr<LiveRun> live;
  Json j;
  bool by_program = false;
  {
    std::lock_guard lock(procedure_mutex_);
    j = {{"active", run_.active}, {"result", last_result_}};
    // The last result's models no longer in effect (a profile's calibration loaded, a clear, another
    // run): it says what replaced them, rather than standing beside them.
    if (last_result_.is_object() && last_result_.value("run", Json()).is_string()) {
      const std::string run = last_result_["run"].get<std::string>();
      for (const auto& id : last_result_.value("models", Json::array())) {
        const auto m = models_.get(id.get<std::string>());
        if (m && m->run == run) continue;
        j["result"]["replaced"] = {{"model", id}, {"by", m ? (m->run.empty() ? Json(m->by) : Json(m->run)) : Json()}};
        break;
      }
    }
    if (!run_.active) return j;
    by_program = run_.by_program;
    j["component"] = run_.component;
    j["procedure"] = run_.procedure;
    j["name"] = run_.name;
    if (run_.fitting) {
      j["phase"] = "fitting";
      j["progress"] = 1.0;
    }
    live = run_.live;
  }
  // Who shows the targets: an interface's window (the app's, the web client's), the source's display (a headset,
  // FrameSource::draws_targets), or the program that started the run (calibration.start {"shown_by": "program"}): only the first draws
  // a window of its own.
  {
    std::shared_lock lock(source_mutex_);
    j["shown_by"] = by_program ? "program" : (source_ && source_->draws_targets()) ? "source" : "interface";
  }
  // How the run stands, as it says (the phase and progress are the fit's while fitting).
  if (live) {
    const Json status = live->run->status();
    for (const auto& [key, value] : status.items()) {
      if (!j.contains(key)) j[key] = value;
    }
  }
  return j;
}

void Tracker::hold_cameras_for_run(const FrameSet& set, const SampleInfo& info) {
  const double every = run_cameras_every_.load(std::memory_order_relaxed);
  if (every < 0) return;
  const double t = info.time;
  if (every > 0 && std::isfinite(run_cameras_last_) && t >= run_cameras_last_ && t - run_cameras_last_ < every) return;
  std::lock_guard lock(run_cameras_mutex_);
  for (auto& h : run_cameras_) {
    if (h.count != 0) continue;
    h.frame = info.frame_number;
    h.count = set.camera_count;
    for (int c = 0; c < set.camera_count; ++c) h.frames[static_cast<std::size_t>(c)] = set.frames[static_cast<std::size_t>(c)];
    run_cameras_last_ = t;
    return;
  }
  // All held still (the run's thread behind): this frame's go without.
}

std::shared_ptr<const std::vector<HeldImage>> Tracker::take_cameras_for_run(std::uint64_t frame) {
  std::array<FrameRef, kMaxCameras> frames{};
  int count = 0;
  {
    std::lock_guard lock(run_cameras_mutex_);
    for (auto& h : run_cameras_) {
      if (h.count == 0 || h.frame > frame) continue;
      if (h.frame == frame) {
        frames = h.frames;
        count = h.count;
      }
      h.frames = {};  // taken, or older than the frame the run is at: let go
      h.count = 0;
    }
  }
  if (count == 0) return nullptr;
  return std::make_shared<const std::vector<HeldImage>>(held_images_of(frames, count));
}

void Tracker::clear_run_cameras() {
  std::lock_guard lock(run_cameras_mutex_);
  for (auto& h : run_cameras_) {
    h.frames = {};
    h.count = 0;
  }
}

void Tracker::advance_procedure(const SampleBlock& s) {
  std::shared_ptr<LiveRun> live;
  {
    std::lock_guard lock(procedure_mutex_);
    if (!run_.active || run_.fitting) return;
    live = run_.live;
  }
  if (!live) return;
  RunFrame f;
  f.sample = &s;
  if (run_cameras_every_.load(std::memory_order_relaxed) >= 0) f.cameras = take_cameras_for_run(s.info.frame_number);
  live->run->frame(f);
  {
    // Its points in each eye's image, every frame (calibration.signal).
    std::lock_guard lock(run_signal_mutex_);
    if (run_signal_.calibration && run_signal_.settings) {
      const std::size_t n = run_signal_.names.size() * 2;
      std::vector<double> xy;
      run_signal_.t.push_back(s.info.time);
      for (int e = 0; e < kEyeCount; ++e) {
        run_signal_.calibration->read_signal_points(s, e, *run_signal_.settings, xy);
        xy.resize(n, kNaN);
        auto& to = run_signal_.xy[static_cast<std::size_t>(e)];
        to.insert(to.end(), xy.begin(), xy.end());
      }
    }
  }
  finish_if_collected(live);
}

Json Tracker::run_signal(const Json& params) const {
  std::lock_guard lock(run_signal_mutex_);
  const std::size_t count = run_signal_.t.size();
  // From frame `from` of run `run`; from the start when that's another run.
  std::size_t from = 0;
  if (params.value("run", std::uint64_t{0}) == run_signal_.run) from = std::min<std::size_t>(params.value("from", std::size_t{0}), count);
  const std::size_t to = std::min(count, from + 50000);
  const std::size_t n = run_signal_.names.size() * 2;
  Json out = {{"run", run_signal_.run}, {"names", run_signal_.names}, {"from", from}, {"count", count}};
  Json t = Json::array();
  for (std::size_t i = from; i < to; ++i) t.push_back(run_signal_.t[i]);
  out["t"] = std::move(t);
  static const char* const kKey[] = {"left", "right"};
  for (int e = 0; e < kEyeCount; ++e) {
    const auto& xy = run_signal_.xy[static_cast<std::size_t>(e)];
    Json rows = Json::array();
    for (std::size_t i = from; i < to; ++i) {
      Json row = Json::array();
      for (std::size_t k = 0; k < n; ++k) {
        const double v = xy[i * n + k];
        row.push_back(std::isfinite(v) ? Json(v) : Json());
      }
      rows.push_back(std::move(row));
    }
    out[kKey[e]] = std::move(rows);
  }
  return out;
}

void Tracker::finish_if_collected(const std::shared_ptr<LiveRun>& live) {
  std::optional<RunCollected> got = live->run->collected();
  if (!got) return;
  const std::uint64_t frame_number = got->frame_number;
  CollectedRun c;
  {
    std::lock_guard lock(procedure_mutex_);
    if (!run_.active || run_.live != live || run_.fitting) return;
    c = take_collected_locked(std::move(*got));
  }
  if (!c.window.is_null()) {
    // Over a stretch of a file: the run through it ends here (tracking says finished).
    std::shared_lock lock(source_mutex_);
    if (source_) source_->stop();
  }
  fit_collected(std::move(c), frame_number);
}

Tracker::CollectedRun Tracker::take_collected_locked(RunCollected collected) {
  CollectedRun c;
  for (const auto& cal : calibrations_) {
    if (cal->id() == run_.component) c.calibration = cal.get();
  }
  c.procedure = run_.procedure;
  c.name = run_.component + " " + run_.name;
  c.samples = std::move(collected.samples);
  c.info.component = run_.component;
  c.info.procedure = run_.procedure;
  c.info.name = run_.name;
  c.info.targets = std::move(collected.targets);
  c.info.settle_seconds = collected.settle_seconds;
  c.info.collect_seconds = collected.collect_seconds;
  c.info.eyes = std::move(collected.eyes);
  c.info.target_eyes = std::move(collected.target_eyes);
  c.info.target_pass = std::move(collected.target_pass);
  c.info.models_before = std::move(run_.models_before);
  c.info.fixations = std::move(collected.fixations);
  c.info.targets_file = std::move(collected.targets_file);
  c.info.background = std::move(collected.background);
  c.images = std::move(collected.images);
  c.window = std::move(collected.window);
  // Still active while fitting: the result and "not active" are published together.
  run_.fitting = true;
  return c;
}

void Tracker::finish_file_run(std::uint64_t) {
  std::shared_ptr<LiveRun> live;
  {
    std::lock_guard lock(procedure_mutex_);
    if (!run_.active || run_.fitting) return;
    live = run_.live;
  }
  if (!live) return;
  live->run->ended();
  finish_if_collected(live);
}

namespace {

/// The pupil sizes a run covered, per eye, in mm at the pupil (the rig's pixel size at the eye where it expects it): from the frames collected, the 5th and
/// 95th percentiles and the extremes (a blink's half-closed pupil is in the extremes only), and `range_mm` their difference. What the pupil-size term of
/// the gaze can be told from the eye's offset by (PLUGINS-SPEC 8.5.3): a run whose pupil did not move cannot tell them apart.
Json pupil_sizes_covered(const std::vector<TaggedSample>& samples, const SettingsSnapshot& settings) {
  Json out = Json::object();
  const auto rig = settings.rig_ptr();
  for (int e = 0; e < kEyeCount; ++e) {
    std::vector<double> mm;
    for (const auto& s : samples) {
      if (!s.sample) continue;
      const int view = s.sample->layout().view_of(static_cast<Eye>(e));
      if (view < 0) continue;
      const auto size = s.sample->read<out::PupilSize>(view);
      if (!size.good() || !(size->area > 0)) continue;
      const int camera = s.sample->info.views[static_cast<std::size_t>(view)].camera;
      const double per_px = rig ? eye_view(rig->camera(camera), e).mm_per_px : kNaN;
      if (std::isfinite(per_px) && per_px > 0) mm.push_back(equivalent_diameter(size->area) * per_px);
    }
    if (mm.size() < 10) continue;
    std::sort(mm.begin(), mm.end());
    auto at = [&](double q) { return mm[static_cast<std::size_t>(q * static_cast<double>(mm.size() - 1))]; };
    out[eye_key(e)] = {{"n", mm.size()}, {"min_mm", mm.front()}, {"p5_mm", at(0.05)}, {"p95_mm", at(0.95)}, {"max_mm", mm.back()},
                                      {"range_mm", at(0.95) - at(0.05)}};
  }
  return out;
}

}  // namespace

void Tracker::fit_collected(CollectedRun c, std::uint64_t frame_number) {
  procedure_active_ = false;
  run_cameras_every_ = -1.0;
  clear_run_cameras();
  {
    std::shared_lock lock(source_mutex_);
    if (source_ && source_->subject()) source_->subject()->look_away();
    if (source_) source_->show_target(false, 0, 0, kFarAway, TargetEyes::Both);
  }
  FitResult r;
  std::vector<Json> fitted;  // logged as events: a recording knows every model it used (SPEC 16.2)
  const auto snapshot = settings_.snapshot();
  // Each eye's own direction to each target, from the head model in effect (PLUGINS-SPEC 8.12, 8.14).
  place_eye_targets(c.samples, *snapshot, models_.get(out::HeadModel::kId).get());
  // The luminance behind the targets and the pupil sizes the run covered, kept with it; a background that varied without moving the pupil is said.
  std::string background_warning;
  if (!c.info.background.is_null()) {
    Json pupil = pupil_sizes_covered(c.samples, *snapshot);
    if (c.info.background.value("variation", "off") != "off") {
      for (const char* eye : {"left", "right"}) {
        if (pupil.contains(eye) && pupil[eye].value("range_mm", 0.0) < kMinPupilRangeMm) {
          char buf[200];
          std::snprintf(buf, sizeof buf, "%s eye's pupil covered only %.2f mm while the background varied (under %.0f mm): its size's effect on gaze cannot be told from the eye's offset",
                        eye, pupil[eye].value("range_mm", 0.0), kMinPupilRangeMm);
          background_warning += (background_warning.empty() ? "" : "; ") + std::string(buf);
        }
      }
      if (!background_warning.empty()) c.info.background["warning"] = background_warning;
    }
    c.info.background["pupil"] = std::move(pupil);
  }
  // A fit gives only the models its step fits (PLUGINS-SPEC 3.3: one step fits each model): any
  // other is dropped, and said.
  const std::vector<ComponentDeclaration> declared = declarations();
  auto own_models_only = [&](const Calibration* calibration, FitResult& fit) {
    std::string step;
    for (std::size_t i = 0; i < calibrations_.size() && i < calibration_steps_.size(); ++i) {
      if (calibrations_[i].get() == calibration) step = calibration_steps_[i].id;
    }
    std::vector<std::string> own;
    for (const auto& d : declared) {
      if (d.step != step) continue;
      for (const auto& o : d.provides) {
        if (o.def->kind == OutputKind::Model) own.push_back(o.def->id);
      }
    }
    std::erase_if(fit.models, [&](const Model& m) {
      if (std::find(own.begin(), own.end(), m.id) != own.end()) return false;
      fit.message += (fit.message.empty() ? "" : "; ") + step + " gave " + m.id + ", which it doesn't fit: dropped";
      return true;
    });
  };
  if (c.calibration) {
    // A fit that throws (odd data) is a fit that failed: the run ends with its message, never left fitting.
    try {
      r = c.calibration->fit(c.procedure, c.samples, Models(&models_), *snapshot);
    } catch (const std::exception& e) {
      r = FitResult{};
      r.ok = false;
      r.message = std::string("the fit failed: ") + e.what();
    }
    own_models_only(c.calibration, r);
  } else {
    r.message = "the component is gone";
  }
  // The calibrations that take part in it (PLUGINS-SPEC 8.1): their fits on the same frames join the run.
  if (c.calibration && r.ok) {
    for (const auto& other : calibrations_) {
      if (!other || other.get() == c.calibration || !other->joins(c.calibration->id(), c.procedure)) continue;
      FitResult joined;
      try {
        joined = other->fit(c.procedure, c.samples, Models(&models_), *snapshot);
      } catch (const std::exception& e) {
        log_warning("calibration", "a joined fit failed: " + std::string(e.what()));
        continue;
      }
      own_models_only(other.get(), joined);
      if (!joined.ok) continue;
      for (auto& m : joined.models) r.models.push_back(std::move(m));
      if (!joined.message.empty()) r.message += "; " + joined.message;
    }
  }
  if (!background_warning.empty()) {
    r.message += (r.message.empty() ? "" : "; ") + background_warning;
    add_event("calibration", "background luminance: " + background_warning);
  }
  // Targets one eye saw (PLUGINS-SPEC 20.4): the other eye's part of each model as the fit read it.
  const std::string eyes = c.info.eyes;
  keep_unseen_eye(r, seen_by(c.samples), models_);
  // The error on frames it was not fitted on (PLUGINS-SPEC 8.8.6): the calibration refitted without a target, or a pass, and scored on
  // it. The first model is the calibration's own (the eye model before the head model): its quality carries it, and the one target that
  // corrects it, having none of its own to give, carries the estimate of the model it corrects (the grid's) forward.
  ErrorEstimate estimate;
  if (c.calibration && r.ok) {
    try {
      estimate = estimate_error(*c.calibration, c.procedure, c.samples, models_, *snapshot, &apply_mutex_);
    } catch (const std::exception& e) {
      estimate.why = std::string("the estimate failed: ") + e.what();
    }
  } else {
    estimate.why = c.calibration ? "not fitted" : "the component is gone";
  }
  if (!r.models.empty()) attach_estimate(r.models, estimate, models_.get(r.models.front().id).get());
  const double t = now();
  const std::string wall = wall_time_now();
  for (auto& m : r.models) {
    m.fitted_at = t;
    m.wall_time = wall;
    if (m.by.find(':') == std::string::npos) m.by += ": " + c.procedure;
    m.by += targets_known_by(c.info.fixations, c.info.targets_file);  // the targets known on a file (PLUGINS-SPEC 8.8.3)
  }
  // Whose targets, without the rows: the result says it (the run, moved below, keeps the rows).
  const Json targets_of = c.info.targets_file.is_object() && c.info.targets_file.contains("rows")
                              ? Json{{"name", c.info.targets_file.value("name", "")}}
                              : c.info.targets_file;
  // The run is kept with its models (PLUGINS-SPEC 8.7). A correction (a procedure that calibrates until its
  // model is in effect and then corrects it: one target) names the calibration run it corrects, never the
  // correction before it (PLUGINS-SPEC 8.11); a calibration names none, it is a new one.
  bool corrects = false;
  if (c.calibration) {
    for (const auto& p : c.calibration->procedures(*snapshot)) {
      if (p.id != c.procedure || p.until_model.model.empty()) continue;
      for (const auto& b : c.info.models_before) corrects = corrects || b.id == p.until_model.model;
    }
  }
  if (corrects) {
    for (const auto& m : r.models) {
      for (const auto& b : c.info.models_before) {
        if (b.id != m.id || b.run.empty()) continue;
        const RunPtr before = models_.run(b.run);
        const std::string base = before ? before->from() : std::string();
        c.info.from = base.empty() ? b.run : base;
      }
    }
  }
  // The frames collected (one chosen on a file counts several times in the fit).
  std::size_t count = 0;
  for (std::size_t i = 0; i < c.samples.size(); ++i) {
    count += i == 0 || c.samples[i].sample != c.samples[i - 1].sample ? 1 : 0;
  }
  // Where the models fitted put the gaze of each frame collected at each target, per eye (and both
  // eyes', when the calibration gives that): the gaze field's points (UI-SPEC 12, calibration.points),
  // from the frames and the fit alone. Every frame, once (one chosen on a file counts once here). And
  // each frame's pupil in its image, fitted or not: what a run that didn't fit still shows.
  Json result_targets = Json::array();
  if (c.calibration) {
    ModelStore fitted_store;
    for (const auto& m : r.models) fitted_store.set(m);
    std::vector<double> signal_xy;
    std::map<int, std::vector<const TaggedSample*>> by_target;
    for (std::size_t i = 0; i < c.samples.size(); ++i) {
      const auto& t = c.samples[i];
      if (t.target >= 0 && t.sample && (i == 0 || t.sample != c.samples[i - 1].sample)) by_target[t.target].push_back(&t);
    }
    if (by_target.size() > 1) {
      for (const auto& [target, frames] : by_target) {
        Json one = {{"at", {frames.front()->at.h, frames.front()->at.v}}, {"seen_by", to_string(frames.front()->seen_by)}};
        Json points[3] = {Json::array(), Json::array(), Json::array()};
        Json pupils[2] = {Json::array(), Json::array()};
        Json signal[2] = {Json::array(), Json::array()};
        for (const TaggedSample* frame : frames) {
          for (int e = 0; e < kEyeCount; ++e) {
            c.calibration->read_signal_points(*frame->sample, e, *snapshot, signal_xy);
            if (std::none_of(signal_xy.begin(), signal_xy.end(), [](double v) { return std::isfinite(v); })) continue;
            Json row = Json::array();
            for (const double v : signal_xy) row.push_back(std::isfinite(v) ? Json(v) : Json());
            signal[e].push_back(std::move(row));
          }
          for (const Eye eye : kEyes) {
            const auto p = frame->sample->read<out::PupilCenter>(eye);
            const ViewInfo* vi = frame->sample->view_info(eye);
            if (p.good() && vi && vi->tracked) pupils[index(eye)].push_back({p->center.x, p->center.y});
          }
          if (!r.ok) continue;
          auto b = SampleBlock::copy_of(*frame->sample);
          {
            std::lock_guard lock(apply_mutex_);  // the live loop's turn between frames
            c.calibration->apply(*b, Models(&fitted_store), *snapshot);
          }
          for (const Eye eye : kEyes) {
            if (b->layout().view_of(eye) < 0) continue;
            if (const auto g = b->read<out::EyeAngles>(eye); g.good()) points[index(eye)].push_back({g->h, g->v});
          }
          if (const auto g = b->read<out::GazeConjugateAngles>(); g.good()) points[2].push_back({g->h, g->v});
        }
        static const char* const kKey[] = {"left", "right", "both"};
        for (int e = 0; e < 3; ++e) {
          if (!points[e].empty()) one[kKey[e]] = std::move(points[e]);
        }
        Json pupil = Json::object();  // px, the image's: as the cameras saw the eyes at this target
        for (int e = 0; e < 2; ++e) {
          if (!pupils[e].empty()) pupil[kKey[e]] = std::move(pupils[e]);
        }
        if (!pupil.empty()) one["pupil"] = std::move(pupil);
        Json own = Json::object();  // what it fits on (signal_points), [x, y, x, y...] a frame
        for (int e = 0; e < 2; ++e) {
          if (!signal[e].empty()) own[kKey[e]] = std::move(signal[e]);
        }
        if (!own.empty()) one["signal"] = std::move(own);
        result_targets.push_back(std::move(one));
      }
    }
  }
  // A fit that gave no models has no run worth keeping: what it says is in its message.
  std::optional<RunRecord> kept;
  if (!r.models.empty()) kept = make_run(std::move(c.info), r, c.samples, c.images.get());
  std::shared_ptr<LiveRun> ended;
  Json end_models = Json::array();  // the models it made (their IDs), for the end event
  {
    // The models, the result and the end of the procedure, all at once: whoever reads the status
    // sees either "active" or the result. Stopped while fitting: the fit is dropped.
    std::lock_guard lock(procedure_mutex_);
    if (!run_.active || !run_.fitting) return;
    Json made = Json::array();  // the models it made, to say when they're replaced
    StoreContents fitted_now;
    if (kept) {
      kept->id = models_.unused_run_id(kept->id);
      fitted_now.runs.push_back(std::make_shared<const RunRecord>(*kept));
    }
    for (auto& m : r.models) {
      if (kept) m.run = kept->id;
      made.push_back(m.id);
      fitted.push_back(m.to_json());
      fitted_now.models.push_back(std::move(m));
    }
    models_.add(fitted_now);
    end_models = made;
    for (const auto& id : r.cleared) models_.clear(id);
    last_result_ = {{"ok", r.ok}, {"component", c.calibration ? c.calibration->id() : ""}, {"procedure", c.procedure},
                    {"message", r.message}, {"time", wall}, {"samples", count}, {"eyes", eyes},
                    {"run", kept ? Json(kept->id) : Json()}, {"models", made}, {"estimate", estimate.to_json()}};
    last_points_ = {{"time", wall}, {"targets", std::move(result_targets)}};
    if (c.calibration && !c.samples.empty() && c.samples.front().sample) {
      last_points_["signal_points"] = c.calibration->signal_points(*snapshot, c.samples.front().sample->layout());
    }
    if (!c.window.is_null()) last_result_["window"] = c.window;  // over a stretch of a file
    if (targets_of.is_object()) last_result_["targets_file"] = targets_of;  // on the targets a file gave
    ended = std::move(run_.live);  // let go after the lock: the run's threads end with it
    run_ = ActiveRun{};
    calibrating_.store(false, std::memory_order_release);
  }
  run_ended_.notify_all();
  ended.reset();
  bool on_file = false;
  {
    std::lock_guard lock(profile_mutex_);
    on_file = playback_.has_value();
  }
  if (on_file && !fitted.empty() && !calibrated_on_file_.exchange(true)) {
    add_event("calibration", "calibrated on the file: these models hold for every frame (a recording's own step aside)",
              frame_number);
  }
  {
    // The end of the run, once: a program that showed its targets learns it here (PLUGINS-SPEC 8.3).
    Event e;
    e.frame_number = frame_number;
    e.source = "calibration";
    e.message = (r.ok ? "done: " : "failed: ") + c.name + ": " + r.message;
    e.data = {{"event", "end"},
              {"ended", r.ok ? "done" : "failed"},
              {"ok", r.ok},
              {"component", c.calibration ? c.calibration->id() : ""},
              {"procedure", c.procedure},
              {"message", r.message},
              {"models", end_models},
              {"estimate", estimate.to_json()}};
    add_event(std::move(e));
  }
  for (auto& m : fitted) {
    Event e;
    e.frame_number = frame_number;
    e.source = "model";
    e.message = "model fitted: " + m.value("id", "") + " (" + m.value("by", "") + ")";
    e.data = {{"id", m.value("id", "")}, {"model", std::move(m)}};
    add_event(std::move(e));
  }
  // As models.reset says it, so a replay follows (SPEC 16.2).
  for (const auto& id : r.cleared) {
    Event e;
    e.frame_number = frame_number;
    e.source = "model";
    e.message = "model reset: " + id + " (" + c.name + ")";
    e.data = {{"id", id}, {"model", nullptr}};
    add_event(std::move(e));
  }
  changed({"calibration"});
}

std::optional<RunRecord> Tracker::make_run(CalibrationRunInfo info, const FitResult& result,
                                           const std::vector<TaggedSample>& samples, const std::vector<HeldImage>* images) {
  try {
    std::vector<const OutputDef*> inputs;
    {
      std::lock_guard lock(profile_mutex_);
      for (const auto& d : declarations_) {
        if (d.step != info.component) continue;
        for (const auto& in : d.inputs) inputs.push_back(in.def);
      }
    }
    const std::string prefix = step_prefix(StepGroup::Calibration, info.component);
    const Json all = settings_.to_json();  // kept: items() refers to it
    for (const auto& [path, value] : all.items()) {
      // Its own, the display's, the rig it used (PLUGINS-SPEC 8.9) and the subject's iris width (8.13).
      if (path.rfind(prefix, 0) == 0 || path.rfind("rig.", 0) == 0 ||
          path.rfind("subject.", 0) == 0) {
        info.settings[path] = value;
      }
    }
    const auto snap = settings_.snapshot();
    info.participant = std::get<std::string>(snap->value(settings_.index_of("recording.participant")));
    return make_run_record(info, result, samples, inputs, images);
  } catch (const std::exception& e) {
    add_event("calibration", std::string("couldn't keep the run: ") + e.what());
    return std::nullopt;
  }
}

std::string Tracker::calibration_record() const {
  return calibration_record_text(pipeline_config(), calibration_config(), models_.contents());
}

namespace {

/// A calibration record to load or check (PLUGINS-SPEC 8.7).
Json read_calibration(const std::string& file) {
  try {
    return read_calibration_record(file);
  } catch (const std::exception& e) {
    throw CommandError(e.what());
  }
}

}  // namespace

Json Tracker::save_calibration(const std::string& file) const {
  const StoreContents contents = models_.contents();
  if (contents.models.empty()) throw CommandError("nothing is calibrated: no model is in effect to save");
  try {
    write_calibration_record(file, calibration_record_text(pipeline_config(), calibration_config(), contents));
  } catch (const std::exception& e) {
    throw CommandError(e.what());
  }
  Json models = Json::array(), runs = Json::array();
  for (const auto& m : contents.models) models.push_back(m.id);
  for (const auto& r : contents.runs) runs.push_back(r->id);
  return {{"file", file}, {"models", models}, {"runs", runs}};
}

Json Tracker::check_calibration(const std::string& file) const {
  const Json record = read_calibration(file);
  Json ids = Json::array(), runs = Json::array();
  for (const auto& m : record.value("models", Json::array())) ids.push_back(m.value("id", ""));
  for (const auto& r : record.value("runs", Json::array())) {
    runs.push_back({{"id", r.value("id", "")},
                    {"component", r.value("component", "")},
                    {"procedure", r.value("procedure", "")},
                    {"name", r.value("name", "")},
                    {"time", r.value("time", "")}});
  }
  // Why its models can't be used here (the component that made them, or an input it was fitted on); and, as a note, how the
  // steps that fed it differ from these (PLUGINS-SPEC 8.7, D540).
  Json problems = Json::array(), differences = Json::array();
  for (auto& d : calibration_problems(record, pipeline_config(), calibration_config())) problems.push_back(d);
  for (auto& d : calibration_pipeline_differences(record, pipeline_config())) differences.push_back(d);
  return {{"file", file},
          {"time", record.value("time", "")},
          {"models", ids},
          {"runs", runs},
          {"pipeline", record["pipeline"]},
          {"calibration", record["calibration"]},
          {"problems", problems},
          {"differences", differences}};
}

Json Tracker::load_calibration(const std::string& file, const std::string& pipeline) {
  {
    std::lock_guard lock(procedure_mutex_);
    if (run_.active) throw CommandError("a calibration is running: stop it first");
  }
  if (!pipeline.empty() && pipeline != "use") {
    throw CommandError("pipeline is \"use\" (change to its steps first), or left out (the steps in use), not \"" + pipeline + "\"");
  }
  const Json record = read_calibration(file);
  StoreContents contents = contents_of_record(record);
  if (contents.models.empty()) throw CommandError("this record holds no models: nothing to load");
  // A run is its id's: another with the same id in effect is a different run (ids hold the time).
  for (const auto& r : contents.runs) {
    const RunPtr have = models_.run(r->id);
    if (have && (have->frames != r->frames || have->head != r->head)) {
      throw CommandError("a different run called " + r->id + " is in effect: clear the calibration first");
    }
  }
  // Can the pipeline use it (PLUGINS-SPEC 8.7, D540): its calibration's component is here, and what it was fitted on is given. With
  // "use", the record's own steps are the ones asked. Other steps that give the same outputs are a note.
  const bool use = pipeline == "use";
  const Json their_pipeline = record.value("pipeline", Json::object());
  const auto problems = use ? calibration_problems(record, their_pipeline, record["calibration"])
                            : calibration_problems(record, pipeline_config(), calibration_config());
  if (!problems.empty()) {
    std::string why;
    for (const auto& d : problems) why += (why.empty() ? "" : "; ") + d;
    throw CommandError("this calibration can't be used by the steps in use: " + why +
                       (use ? "" : ". Load it with \"pipeline\": \"use\" to change to its steps"));
  }
  const auto differences = use ? std::vector<std::string>{} : calibration_pipeline_differences(record, pipeline_config());
  std::string why;
  for (const auto& d : differences) why += (why.empty() ? "" : "; ") + d;
  if (use) {
    set_steps({{"frameset", record["pipeline"].value("frameset", Json::array())},
               {"eye", record["pipeline"].value("eye", Json::array())},
               {"calibration", record["calibration"]}});
  }
  Json loaded = Json::array();
  std::vector<Event> events;
  for (auto& m : contents.models) {
    m.source = "loaded";
    loaded.push_back(m.to_json());
    Event e;
    e.source = "model";
    e.message = "model loaded: " + m.id + " (" + file + ")";
    e.data = {{"id", m.id}, {"model", m.to_json()}, {"file", file}};
    events.push_back(std::move(e));
  }
  models_.add(contents);
  // On a file playing, as a fit or a reset on it: the models are the person's from now on, and the recording's own are not put back as it
  // plays, jumps or is reprocessed (SPEC 16.9, D459): a calibration made on one file is loaded to calibrate the others.
  bool on_file = false;
  {
    std::lock_guard lock(profile_mutex_);
    on_file = playback_.has_value();
  }
  if (on_file && !calibrated_on_file_.exchange(true)) {
    add_event("calibration", "calibration loaded on the file: its models hold for every frame (a recording's own set aside)");
  }
  for (auto& e : events) add_event(std::move(e));
  add_event("calibration", "loaded: " + file + " (" + std::to_string(contents.models.size()) + " models, " +
                               std::to_string(contents.runs.size()) + " runs, " + record.value("time", "") + ")" +
                               (use ? "; its steps now in use" : differences.empty() ? "" : "; fitted with other steps: " + why));
  changed({"calibration"});
  Json out = {{"file", file}, {"models", loaded}};
  if (!differences.empty()) out["note"] = "fitted with other steps: " + why;
  if (use) out["pipeline"] = pipeline_config();
  return out;
}

Json Tracker::refit_calibration(const std::string& run_id, const std::string& file, const Json& settings) {
  RunPtr run;
  if (file.empty()) {
    if (run_id.empty()) throw CommandError("name the run to fit again (\"run\"), or a record (\"file\")");
    run = models_.run(run_id);
    if (!run) throw CommandError("no run called " + run_id + " is in effect (the runs behind the models in effect are kept)");
  } else {
    const StoreContents contents = contents_of_record(read_calibration(file));
    std::string names;
    for (const auto& r : contents.runs) {
      names += (names.empty() ? "" : ", ") + r->id;
      if ((run_id.empty() && contents.runs.size() == 1) || r->id == run_id) run = r;
    }
    if (!run) {
      throw CommandError(run_id.empty() ? "the record holds several runs: name one (\"run\": " + (names.empty() ? "none" : names) + ")"
                                        : "the record has no run called " + run_id + " (" + names + ")");
    }
  }
  Refit refit;
  try {
    refit = oi::refit_calibration(*run, settings);
  } catch (const std::exception& e) {
    throw CommandError(e.what());
  }
  const double t = now();
  const std::string wall = wall_time_now();
  Json models = Json::array();
  for (auto& m : refit.result.models) {
    m.fitted_at = t;
    m.wall_time = wall;
    if (m.by.find(':') == std::string::npos) m.by += ": " + refit.procedure;
    m.by += refit.targets_by;  // the targets known on a file (PLUGINS-SPEC 8.8.3)
    m.by += " (refit)";
    models.push_back(m.to_json());
  }
  add_event("calibration", std::string(refit.result.ok ? "refit: " : "refit failed: ") + run->id + ": " + refit.result.message);
  return {{"ok", refit.result.ok}, {"message", refit.result.message}, {"run", run->id}, {"samples", refit.samples},
          {"eyes", refit.eyes}, {"models", models}, {"estimate", refit.estimate.to_json()}};
}

void Tracker::use_source(FrameSourcePtr source) {
  std::lock_guard lifecycle(lifecycle_mutex_);
  const State s = states_.state();
  if (s != State::Idle && s != State::Error) throw CommandError("stop tracking before changing the source");
  if (!source) throw CommandError("no source");
  // Its ID and where its settings are (PLUGINS-SPEC 25.7), before anything changes: one made by hand may have been told none.
  try {
    check_source_settings(*source);
  } catch (const NameRefused& e) {
    throw CommandError(e.what());
  }
  // Choosing a source chooses the profile's cameras: a file playing in their place closes.
  std::optional<PlaybackState> pb;
  {
    std::lock_guard lock(profile_mutex_);
    pb.swap(playback_);
  }
  install_source(std::move(source));
  if (pb) restore_aside(*pb, false);
}

void Tracker::give_default_cameras(const FrameSource& source, int from_camera) {
  // The one declared default (PLUGINS-SPEC 8.15): a camera 50 mm in front of its eye, through a mirror, not calibrated. What it sees is the source's own
  // fact. Not a person's change: typing a camera's numbers types it in (set_brings), and a default is not typed.
  const int n = static_cast<int>(source.cameras().size());
  for (int c = from_camera; c < n; ++c) {
    set_camera_rig(settings_, c, default_camera_rig(source.eye_seen_by(c)), ChangeOrigin::Code);
    settings_.set(camera_sees_path(c), camera_view_of(source, c), ChangeOrigin::Code);
  }
}

bool Tracker::rig_known() const {
  // The Cameras stage's gate (PLUGINS-SPEC 8.14 (d)): every camera of the source says how it's known;
  // else nothing that needs the cameras runs.
  const auto snap = settings_.snapshot();
  return snap->rig().known(static_cast<int>(snap->rig().cameras.size()));
}

Json Tracker::rig_preview(int camera, int width) const {
  const auto snap = settings_.snapshot();
  RigPreviewRequest q;
  int sensor_w = 640, sensor_h = 480;
  {
    std::shared_lock lock(source_mutex_);
    if (!source_) throw CommandError("no source");
    const auto cams = camera_infos();
    if (camera < 0 || camera >= static_cast<int>(cams.size())) throw CommandError("no camera " + std::to_string(camera));
    if (cams[static_cast<std::size_t>(camera)].width > 0) sensor_w = cams[static_cast<std::size_t>(camera)].width;
    if (cams[static_cast<std::size_t>(camera)].height > 0) sensor_h = cams[static_cast<std::size_t>(camera)].height;
  }
  std::string sees;
  if (const int i = snap->index_of(camera_sees_path(camera)); i >= 0) {
    if (const auto* t = std::get_if<std::string>(&snap->value(i))) sees = *t;
  }
  q.left = sees == "left eye" || sees == "both eyes";
  q.right = sees == "right eye" || sees == "both eyes";
  if (!q.left && !q.right) throw CommandError("camera " + std::to_string(camera) + " sees " + (sees.empty() ? "nothing" : sees) + ": no eye to draw");
  q.camera = camera_rig(*snap, camera);
  q.shared = rig_shared(*snap);
  q.display_distance = target_distance(*snap);
  if (const int i = snap->index_of(kSubjectPopulation); i >= 0) {
    if (const auto* t = std::get_if<std::string>(&snap->value(i))) q.population_name = *t;
  }
  q.population = population_of(*snap);
  // The sensor, scaled to the width asked for: each image pixel is that many sensor pixels.
  const double scale = std::clamp(width, 32, 1024) / static_cast<double>(sensor_w);
  q.width = std::max(16, static_cast<int>(std::lround(sensor_w * scale)));
  q.height = std::max(16, static_cast<int>(std::lround(sensor_h * scale)));
  q.camera.focal_px *= scale;
  for (const auto& info : SourceRegistry::instance().all()) {
    if (!info.preview) continue;
    const RigPreviewImage image = info.preview(q);
    if (image.width <= 0 || image.pixels.empty()) continue;
    std::string pixels;
    append_base64(pixels, image.pixels.data(), image.pixels.size());
    return {{"width", image.width}, {"height", image.height}, {"pixels", std::move(pixels)},
            {"by", info.title.empty() ? info.id : info.title}};
  }
  throw CommandError("nothing draws previews: turn on a plugin that simulates eyes (Settings, Plugins)");
}

void Tracker::reset_rig(int camera) {
  {
    std::lock_guard lock(profile_mutex_);
    if (playback_) throw CommandError("a file is playing: its rig is its own");
  }
  if (camera >= static_cast<int>(settings_.snapshot()->rig().cameras.size())) throw CommandError("no camera " + std::to_string(camera));
  // As the profile has it, the declared default where it gives none (profile_value): a camera's own, or what the cameras share.
  const std::string prefix = camera < 0 ? std::string() : camera_rig_prefix(camera);
  const auto snap = settings_.snapshot();
  Json values = Json::object();
  for (int i = 0; i < snap->size(); ++i) {
    const std::string& path = snap->desc(i).path;
    if (camera < 0 ? !rig_shared_path(path) : path.rfind(prefix, 0) != 0) continue;
    Json v = profile_value(path);
    values[path] = v.is_null() ? Settings::value_to_json(snap->desc(i).default_value) : std::move(v);
  }
  (void)settings_.load_json(values, ChangeOrigin::Code);  // the cameras' model follows (on_change)
}

namespace {
/// A command's values as settings take them: {path: value}, each a bool, a whole number, a number or a text.
std::vector<std::pair<std::string, Value>> setting_values(const Json& values) {
  if (!values.is_object()) throw CommandError("values must be an object of paths and values");
  std::vector<std::pair<std::string, Value>> list;
  for (const auto& [path, v] : values.items()) {
    if (v.is_boolean()) list.emplace_back(path, v.get<bool>());
    else if (v.is_number_integer()) list.emplace_back(path, v.get<std::int64_t>());
    else if (v.is_number()) list.emplace_back(path, v.get<double>());
    else if (v.is_string()) list.emplace_back(path, v.get<std::string>());
    else throw CommandError(path + ": unsupported value");
  }
  return list;
}
}  // namespace

void Tracker::set_camera_count(int cameras) {
  std::lock_guard lifecycle(lifecycle_mutex_);
  if (const State s = states_.state(); s != State::Idle && s != State::Error) {
    throw CommandError("stop tracking before changing the rig's cameras");
  }
  Json spec;
  {
    std::lock_guard lock(profile_mutex_);
    if (playback_) throw CommandError("a file is playing: its cameras are the file's");
    spec = source_spec_;
  }
  const auto was = static_cast<int>(settings_.snapshot()->rig().cameras.size());
  if (cameras == was && static_cast<int>(camera_infos().size()) == cameras) return;
  // The source is made first, with the count a value: a type that can't have it refuses, and nothing has changed.
  FrameSourcePtr source = make_source(spec, cameras);
  install_source(std::move(source));  // what each camera sees and the rig stay as they are
  const ChangeOrigin origin = CommandRegistry::caller().origin;
  (void)settings_.set(kRigCameras, static_cast<std::int64_t>(cameras), origin);
  // A camera added is the last, and takes the declared default.
  std::shared_lock lock(source_mutex_);
  give_default_cameras(*source_, was);
}

Tracker::CameraTypeNow Tracker::camera_type_now() const {
  CameraTypeNow out;
  Json spec;
  {
    std::lock_guard lock(profile_mutex_);
    spec = source_spec_;
    if (playback_ && playback_->kind != kVideoSource) {  // a recording, or a file a reader reads: its cameras are the file's
      out.type = playback_->kind;
      out.title = playback_->title;
      out.min_cameras = out.max_cameras = static_cast<int>(settings_.snapshot()->rig().cameras.size());
      return out;
    }
  }
  const auto info = SourceRegistry::instance().find(spec.value("type", kDefaultSource));
  if (!info) return out;
  out.type = info->id;
  out.title = info->title.empty() ? info->id : info->title;
  out.min_cameras = info->min_cameras;
  out.max_cameras = info->max_cameras;
  std::lock_guard lock(profile_mutex_);
  if (playback_) out.min_cameras = out.max_cameras = static_cast<int>(settings_.snapshot()->rig().cameras.size());  // videos stand in for them
  return out;
}

void Tracker::declare_camera_sees(int camera, const std::string& def) {
  settings_.declare_choice(camera_sees_path(camera), def, camera_views(),
                           "What this camera sees. Eyes are tracked; other views (scene, retina…) are recorded, and "
                           "plugins can add views of their own.", Live::Tracking);
}

void Tracker::install_source(FrameSourcePtr source) {
  declare_source_settings(settings_, *source);
  // The rig's count follows the source installed (PLUGINS-SPEC 8.15): a file's, an object a test gives. A source made for the profile's
  // count was given it, and its caller sets the rig's back. The rest of the rig is the profile's: installing a source leaves it as it is.
  (void)settings_.set(kRigCameras, static_cast<std::int64_t>(source->cameras().size()), ChangeOrigin::Code);
  {
    std::lock_guard lock(data_mutex_);
    latest_frames_.clear();
    latest_.reset();
    published_frames_ = {};
    published_frames_count_ = 0;
    history_.clear();
  }
  {
    std::unique_lock lock(source_mutex_);
    source_ = std::move(source);
  }
  // The views follow the source's cameras: the steps get one instance per view again.
  make_pipelines();
  declare_plugins();
  changed({"source", "steps", "profile"});
}

// ---- Playback and reprocessing (SPEC 16) ----

Json Tracker::describes_source_values() const {
  const auto snap = settings_.snapshot();
  Json out = Json::object();
  for (int i = 0; i < snap->size(); ++i) {
    const ParamDesc& d = snap->desc(i);
    if (describes_source(d.path)) out[d.path] = Settings::value_to_json(snap->value(i));
  }
  return out;
}

void Tracker::note_given(const std::set<std::string>& named) {
  const Json now = describes_source_values();
  std::lock_guard lock(profile_mutex_);
  if (!playback_) return;
  playback_->given = named;
  for (const auto& [path, value] : now.items()) {
    if (!playback_->aside.contains(path) || playback_->aside[path] != value) playback_->given.insert(path);  // what opening it changed
  }
}

void Tracker::apply_values(const Json& values) {
  // A path no longer declared (a camera the source doesn't have) is left out.
  for (const auto& [path, value] : values.items()) (void)settings_.set_json(path, value, ChangeOrigin::Code);
}

void Tracker::restore_aside(const PlaybackState& pb, bool views) {
  if (pb.kind == kRecordingSource) {
    models_.replace(pb.aside_models);
  }
  // The eye regions as the profile had them (all the file owns: a recording may have set any). What the file didn't own is the profile's, as it is now.
  const auto snap = settings_.snapshot();
  for (int i = 0; i < snap->size(); ++i) {
    const ParamDesc& d = snap->desc(i);
    if (d.path.rfind("eyes.", 0) == 0 && pb.owns(d.path)) (void)settings_.set_json(d.path, Settings::value_to_json(d.default_value), ChangeOrigin::Code);
  }
  for (const auto& [path, value] : pb.aside.items()) {
    if (pb.owns(path) && (views || path.rfind("eyes.", 0) == 0)) (void)settings_.set_json(path, value, ChangeOrigin::Code);
  }
  replay_.reset();
  reprocessing_ = false;
  recorded_timing_ = false;
  changed({"source", "calibration", "profile"});
}

FrameSourcePtr Tracker::playback_source(const PlaybackState& pb, bool reprocess) const {
  // What plays is named by its source's ID (pb.kind), which each is told (PLUGINS-SPEC 25.6): the core's two, and a file
  // reader's own for the source it opens.
  const bool loop = reprocess ? false : pb.loop;
  FrameSourcePtr source;
  if (pb.kind == kVideoSource) {
    source = make_video_source(pb.files, loop, pb.cameras);
    SourceRegistry::instance().tell(*source, pb.kind);
  } else if (pb.kind == kRecordingSource) {
    source = make_recording_source(pb.folder, loop, reprocess);
    SourceRegistry::instance().tell(*source, pb.kind);
  } else {
    const auto reader = FileReaderRegistry::instance().find(pb.kind);
    if (!reader) throw CommandError("the plugin that reads " + pb.title + "s is off: turn it on in Settings, Plugins");
    source = reader->open(pb.folder, loop, reprocess);
    FileReaderRegistry::instance().tell(*source, reader->id);
  }
  check_source_settings(*source);  // refused here, where a file that can't be read is, before the setup changes
  return source;
}

void Tracker::open_videos(const std::vector<std::string>& files, bool loop) {
  std::lock_guard lifecycle(lifecycle_mutex_);
  const State st = states_.state();
  if (st != State::Idle && st != State::Error) throw CommandError("stop tracking before opening videos");
  // They replace the profile's cameras: a file already open gives them back first.
  close_playback();
  const auto cams = camera_infos();
  if (files.size() != cams.size()) {
    // Name the cameras, so the user knows which video goes where (SPEC 16.1).
    const auto snap = settings_.snapshot();
    std::string list;
    for (std::size_t c = 0; c < cams.size(); ++c) {
      const int i = settings_.index_of(camera_sees_path(c));
      const std::string sees = std::get<std::string>(snap->value(i));
      list += (c ? ", camera " : "camera ") + std::to_string(c) + " sees " + (sees == "nothing" ? "nothing" : "the " + sees);
    }
    const std::string n = std::to_string(cams.size());
    throw CommandError("this setup has " + n + (cams.size() == 1 ? " camera (" : " cameras (") + list + "): choose " + n +
                       (cams.size() == 1 ? " video" : " videos, one per camera, in that order"));
  }
  calibrated_on_file_ = false;
  PlaybackState pb;
  pb.kind = kVideoSource;
  pb.files = files;
  pb.loop = loop;
  pb.cameras = cams;
  pb.owns_all = false;  // videos have no profile of their own: the rig stays the profile's, and so do the changes made to it
  pb.aside = describes_source_values();
  FrameSourcePtr source = playback_source(pb, false);  // throws if a file can't be read
  {
    std::lock_guard lock(profile_mutex_);
    playback_ = std::move(pb);
  }
  install_source(std::move(source));
  note_given({});
  std::string names;
  for (const auto& f : files) names += (names.empty() ? "" : ", ") + fs::path(f).filename().string();
  add_event("core", "videos replace the cameras: " + names);
}

void Tracker::open_recording(const std::string& folder, bool as_recorded, bool loop) {
  std::lock_guard lifecycle(lifecycle_mutex_);
  const State st = states_.state();
  if (st != State::Idle && st != State::Error) throw CommandError("stop tracking before opening a recording");
  // Read what can fail first: a bad folder leaves everything as it was.
  auto session = std::make_shared<const RecordedSession>(read_recorded_session(folder));
  calibrated_on_file_ = false;
  PlaybackState pb;
  pb.kind = kRecordingSource;
  pb.title = "OpenIris recording";
  pb.folder = folder;
  pb.loop = loop;
  pb.session = session;
  pb.owns_all = !session->pipeline.empty();  // with no steps of its own (a conversion of other software's files) it has no profile: the current one runs, and keeps the changes
  FrameSourcePtr source = playback_source(pb, false);
  close_playback();
  pb.aside = describes_source_values();
  pb.aside_models = models_.contents();
  {
    std::lock_guard lock(profile_mutex_);
    playback_ = pb;
  }
  install_source(std::move(source));
  // What each camera saw and the eye regions, as recorded (SPEC 16.2).
  {
    const auto snap = settings_.snapshot();
    for (int i = 0; i < snap->size(); ++i) {
      const ParamDesc& d = snap->desc(i);
      if (d.path.rfind("eyes.", 0) == 0) (void)settings_.set_json(d.path, Settings::value_to_json(d.default_value), ChangeOrigin::Code);
    }
    const Json& recorded = session->sidecar.contains("settings") ? session->sidecar["settings"] : Json::object();
    Json values = Json::object();
    if (recorded.is_object()) {
      for (const auto& [path, value] : recorded.items()) {
        if (describes_source(path)) values[path] = value;
      }
    }
    // The recorded frames were corrected as they were recorded (CameraRig::rotation, mirror): played back, they turn and flip no further.
    for (auto& [path, value] : values.items()) {
      if (path.rfind("rig.camera", 0) != 0) continue;
      if (path.size() > 9 && path.compare(path.size() - 9, 9, ".rotation") == 0) value = "0";
      if (path.size() > 7 && path.compare(path.size() - 7, 7, ".mirror") == 0) value = false;
    }
    apply_values(values);
    std::set<std::string> named;
    for (const auto& [path, value] : values.items()) named.insert(path);
    note_given(named);
  }
  // The recording's models, as they were when it started; the live path follows their changes.
  models_.replace(session->initial);
  add_event("core", "recording opened: " + folder);
  changed({"source", "calibration", "profile"});
  if (as_recorded) load_profile(kAsRecordedProfile);
}

void Tracker::open_file(const std::string& path, bool as_recorded, bool loop) {
  if (is_recorded_session(path)) {
    open_recording(path, as_recorded, loop);
    return;
  }
  std::error_code ec;
  if (!fs::exists(path, ec)) throw CommandError("no file or folder " + path);
  const auto reader = FileReaderRegistry::instance().reader_for(path);
  if (!reader) {
    std::string kinds = "OpenIris recordings";
    for (const auto& r : FileReaderRegistry::instance().all()) kinds += ", " + r.title + "s";
    throw CommandError(path + " isn't a recording OpenIris can play (it plays " + kinds + "; videos open one per camera)");
  }
  if (as_recorded) {
    throw CommandError("an " + reader->title + " has no steps and settings of its own: open it with this profile's steps");
  }
  open_read_file(*reader, path, loop);
}

void Tracker::open_read_file(const FileReaderInfo& reader, const std::string& path, bool loop) {
  std::lock_guard lifecycle(lifecycle_mutex_);
  const State st = states_.state();
  if (st != State::Idle && st != State::Error) throw CommandError("stop tracking before opening a recording");
  // Read what can fail first: a bad file leaves everything as it was.
  RecordedSession read;
  try {
    read = reader.read(path);
  } catch (const std::exception& e) {
    throw CommandError(e.what());
  }
  read.replays_models = false;  // the profile's models stay in effect (SPEC 16.8)
  calibrated_on_file_ = false;
  PlaybackState pb;
  pb.kind = reader.id;
  pb.title = reader.title;
  pb.folder = path;
  pb.loop = loop;
  pb.session = std::make_shared<const RecordedSession>(std::move(read));
  FrameSourcePtr source;
  try {
    source = playback_source(pb, false);
  } catch (const CommandError&) {
    throw;
  } catch (const std::exception& e) {
    throw CommandError(e.what());
  }
  close_playback();
  pb.aside = describes_source_values();
  {
    std::lock_guard lock(profile_mutex_);
    playback_ = pb;
  }
  install_source(std::move(source));
  // The profile's eye regions are set aside, and the file's rig, which its reader gives in the session's settings, as a recording's
  // sidecar does, takes the rig's place: the cameras it has, what each sees.
  {
    const auto snap = settings_.snapshot();
    for (int i = 0; i < snap->size(); ++i) {
      const ParamDesc& d = snap->desc(i);
      if (d.path.rfind("eyes.", 0) == 0) (void)settings_.set_json(d.path, Settings::value_to_json(d.default_value), ChangeOrigin::Code);
    }
    const Json& given = pb.session->sidecar.contains("settings") ? pb.session->sidecar["settings"] : Json::object();
    Json values = Json::object();
    if (given.is_object()) {
      for (const auto& [path, value] : given.items()) {
        if (describes_source(path)) values[path] = value;
      }
    }
    apply_values(values);
  }
  add_event("core", reader.title + " opened: " + path);
  changed({"source", "calibration", "profile"});
}

void Tracker::close_playback() {
  std::lock_guard lifecycle(lifecycle_mutex_);
  {
    std::lock_guard lock(profile_mutex_);
    if (!playback_) return;
  }
  const State st = states_.state();
  if (st != State::Idle && st != State::Error) throw CommandError("stop tracking before closing the file");
  stop_procedure();  // fixations found on the file waiting for their targets (PLUGINS-SPEC 8.8.3) go with it
  Json spec;
  int count = 0;  // the profile's, set aside when the file opened (describes_source); 0: it gave none, the type's own
  {
    std::lock_guard lock(profile_mutex_);
    spec = source_spec_;
    if (playback_ && playback_->aside.contains(kRigCameras)) count = playback_->aside[kRigCameras].get<int>();
  }
  FrameSourcePtr cameras = make_source(spec, count);  // the profile's: opened only when tracking starts
  std::optional<PlaybackState> pb;
  {
    std::lock_guard lock(profile_mutex_);
    pb.swap(playback_);
  }
  install_source(std::move(cameras));
  restore_aside(*pb, true);
  calibrated_on_file_ = false;
  add_event("core", "back to the cameras");
}

Json Tracker::playback() const {
  std::lock_guard lock(profile_mutex_);
  if (!playback_) return nullptr;
  Json j = {{"kind", playback_->kind},
            {"reprocessing", reprocessing_.load()},
            {"teaching", teaching_.load()},
            {"calibrated_on_file", calibrated_on_file_.load()}};
  if (playback_->kind == kVideoSource) {
    j["files"] = playback_->files;
  } else {
    j["folder"] = playback_->folder;
    j["session"] = playback_->session ? playback_->session->name : std::string();
    j["title"] = playback_->title;
  }
  return j;
}

std::string Tracker::reprocess(const Json& p) {
  std::lock_guard lifecycle(lifecycle_mutex_);
  if (states_.state() == State::Error) states_.transition(State::Idle);
  if (states_.state() == State::Recording) throw CommandError("stop recording before reprocessing");
  if (states_.state() == State::Tracking) {
    // From the playback bar (SPEC 16.9): the file playing, from its first frame, with the settings
    // and the calibration in effect now.
    {
      std::lock_guard lock(profile_mutex_);
      if (!playback_) throw CommandError("stop tracking before reprocessing");
    }
    if (reprocessing_) throw CommandError("the file is being processed from start to end already");
    stop();
  }
  if (states_.state() != State::Idle) throw CommandError("stop tracking before reprocessing");
  if (p.contains("profile")) load_profile(p.at("profile").get<std::string>());
  std::optional<PlaybackState> open;
  {
    std::lock_guard lock(profile_mutex_);
    open = playback_;
  }
  if (p.contains("path") && !(open && open->kind != kVideoSource && fs::path(open->folder) == fs::path(p["path"].get<std::string>()))) {
    open_file(p["path"].get<std::string>(), false);
  } else if (p.contains("files") && !(open && open->kind == kVideoSource && open->files == p["files"].get<std::vector<std::string>>())) {
    open_videos(p["files"].get<std::vector<std::string>>());
  } else if (!open && !p.contains("path") && !p.contains("files")) {
    throw CommandError("nothing to reprocess: give a recording (its path) or videos");
  }
  if (p.value("as_recorded", false)) load_profile(kAsRecordedProfile);
  PlaybackState pb;
  {
    std::lock_guard lock(profile_mutex_);
    pb = *playback_;
  }
  // From start to end, no loop; a recording keeps its recorded frame numbers and times.
  install_source(playback_source(pb, true));
  // No raw video (the recorder leaves it out while reprocessing), and no setting changes for it:
  // the samples carry the settings' version from before the first frame.
  reprocessing_ = true;
  recorded_timing_ = pb.kind != kVideoSource;  // a recording's, or a file's own frame numbers and times
  try {
    start(Pacing::AsFastAsPossible, p.value("name", std::string("reprocessed")));
  } catch (...) {
    reprocessing_ = false;
    recorded_timing_ = false;
    if (states_.state() == State::Error) states_.transition(State::Idle);
    install_source(playback_source(pb, false));
    throw;
  }
  std::lock_guard lock(recorder_mutex_);
  return recorder_ ? recorder_->folder().string() : std::string();
}

std::vector<std::string> Tracker::playback_problems() const {
  std::shared_ptr<const RecordedSession> session;
  Json calibration;
  std::map<std::string, std::vector<std::string>> provides;  // calibrations in use → their outputs
  {
    std::lock_guard lock(profile_mutex_);
    if (!playback_ || !playback_->session) return {};
    session = playback_->session;
    calibration = calibration_config_;
    for (const auto& d : declarations_) {
      for (const auto& o : d.provides) provides[d.step].push_back(o.def->id);
    }
  }
  // The calibration the recording made, and its calibrations (those that fitted models).
  std::set<std::string> recorded;
  if (session->calibration.is_array()) {
    for (const auto& s : steps_of(session->calibration, StepGroup::Calibration)) recorded.insert(s.component);
  }
  const auto fitters = session->model_fitters();
  std::vector<std::string> problems;
  if (!calibration.is_array()) return problems;
  for (const auto& step : steps_of(calibration, StepGroup::Calibration)) {
    const std::string component = step.component;
    if (recorded.count(component) || std::find(fitters.begin(), fitters.end(), component) != fitters.end()) continue;
    const auto& mine = provides[step.id];
    for (const auto& fitter : fitters) {
      // What the recording's calibration makes, from this build's catalog.
      const Json described = describe_components(fitter);
      if (!described.is_array() || described.empty()) continue;
      std::string shared;
      for (const auto& o : described[0].value("outputs", Json::array())) {
        const std::string id = o.value("id", "");
        if (std::find(mine.begin(), mine.end(), id) != mine.end()) shared = shared.empty() ? id : shared;
      }
      if (shared.empty()) continue;
      std::string models;
      for (const auto& id : session->model_ids()) models += (models.empty() ? "" : ", ") + id;
      problems.push_back(component + " makes " + shared + ", which this recording's calibration made (" + models + ", by " +
                         fitter + "): use " + fitter + ", or take " + component + " out to reprocess without it");
    }
  }
  return problems;
}

Json Tracker::derived_from() const {
  std::optional<PlaybackState> pb;
  Json pipeline;
  std::vector<std::string> record;
  {
    std::lock_guard lock(profile_mutex_);
    pb = playback_;
    pipeline = pipeline_config_;
    record = record_outputs_;
  }
  if (!pb) return nullptr;
  Json j = {{"kind", pb->kind}, {"reprocessing", reprocessing_.load()}, {"profile", current_profile()}};
  if (calibrated_on_file_.load()) {
    j["calibration"] = "fitted on this file while it played: the models in effect when it started, for every frame";
  }
  if (pb->kind == kVideoSource) {
    j["files"] = pb->files;
    return j;
  }
  if (pb->kind != kRecordingSource) {
    // A file a plugin reads (SPEC 16.8): what it was, and where.
    j["path"] = pb->folder;
    j["session"] = pb->session->name;
    j["title"] = pb->title;
    return j;
  }
  const Json& side = pb->session->sidecar;
  j["folder"] = pb->folder;
  j["session"] = pb->session->name;
  if (side.contains("software")) j["recorded_by"] = side["software"].value("build", "");
  j["recorded"] = side.value("started", "");
  j["recorded_profile"] = side.value("profile", "");
  // What differs from the recording (SPEC 16.2): its outputs not made now, and new ones.
  std::set<std::string> before, now;
  if (side.contains("columns")) {
    for (const auto& c : side["columns"]) {
      if (c.contains("output")) before.insert(c["output"].get<std::string>());
    }
  }
  for (const auto& o : produced_outputs()) {
    if (record_list_has(record, o)) now.insert(o);
  }
  Json lost = Json::array(), added = Json::array();
  for (const auto& o : before) {
    if (!now.count(o)) lost.push_back(o);
  }
  for (const auto& o : now) {
    if (!before.count(o)) added.push_back(o);
  }
  j["outputs_not_reproduced"] = lost;
  j["outputs_new"] = added;
  const auto ids = pb->session->model_ids();
  j["models_from_recording"] = ids;
  if (!ids.empty() && pb->session->pipeline != pipeline) {
    j["recorded_pipeline"] = pb->session->pipeline;
    j["note"] = "the calibration models were fitted on measures from other stages (recorded_pipeline): calibrated data may be biased";
  }
  return j;
}

void Tracker::replay_to(std::int64_t position, bool jumped) {
  const RecordedSession& s = *replay_;
  // Events at their frames: once each as the file plays on; after a jump, from where it landed.
  if (jumped) {
    replay_next_event_ = static_cast<std::size_t>(
        std::lower_bound(s.events.begin(), s.events.end(), position,
                         [](const ReplayedEvent& e, std::int64_t p) { return e.position < p; }) -
        s.events.begin());
  }
  while (replay_next_event_ < s.events.size() && s.events[replay_next_event_].position <= position) {
    add_event(s.events[replay_next_event_++].event);
  }
}

void Tracker::fail(const std::string& message) {
  states_.fail(message);
  add_event("core", "error: " + message);
  running_ = false;
  if (source_) source_->stop();
  if (ingest_) ingest_->close();
  if (live_mailbox_) live_mailbox_->close();
  if (live_queue_) live_queue_->close();
  if (analysis_queue_) analysis_queue_->close();
}

std::size_t Tracker::live_depth(const SettingsSnapshot& snap, const std::vector<CameraInfo>& cams) const {
  // The newest frame set, and the older ones that fit in engine.live_lag at the cameras' rate: the oldest waits (depth - 1)
  // periods. Their frames stay out of the pool while they wait: at most a quarter of it, so the cameras never run out.
  double rate = 0;
  for (const auto& c : cams) rate = std::max(rate, c.frame_rate);
  const double lag = std::get<double>(snap.value(settings_.index_of("engine.live_lag")));
  std::size_t depth = 1 + static_cast<std::size_t>(std::floor(lag * rate + 1e-9));
  if (pool_ && !cams.empty()) depth = std::min(depth, std::max<std::size_t>(1, pool_->capacity() / (4 * cams.size())));
  return depth;
}

void Tracker::make_live_side(const SettingsSnapshot& snap, const std::vector<CameraInfo>& cams) {
  {
    std::lock_guard lock(data_mutex_);  // samples of the old data (their layout is the old one's)
    latest_.reset();
    history_.clear();
  }
  {
    std::lock_guard lock(pool_mutex_);  // stats_json() reads the queue sizes from other threads
    {
      std::lock_guard held(held_mutex_);  // sync puts a set under it: it never sees one half replaced
      live_mailbox_ = std::make_unique<Mailbox<FrameSet>>(live_depth(snap, cams));
      live_queue_ = std::make_unique<BoundedQueue<FrameSet>>(8);
    }
    // Samples for the analysis steps and calibration procedures: 1 s at 1000 Hz. The queue holds
    // the live path's samples themselves (shared): the pool has room for a full queue and the
    // ones in flight, allocated here, once. The old queue goes first: its samples are the old pool's.
    constexpr std::size_t kAnalysisQueue = 1024;
    analysis_queue_.reset();
    SampleLayoutPtr layout;
    {
      std::lock_guard profile(profile_mutex_);
      layout = layout_;
    }
    // The window of the past (PLUGINS-SPEC 23.3): the longest any eye step declared, at the
    // cameras' rate, kept in a ring sized here. Its samples are the old pool's: let go first.
    past_.clear();
    ahead_.clear();
    ahead_queue_.reset();
    const std::size_t past = past_capacity(snap, cams);
    // The steps that read ahead (23.3): each one's windows and delay, live or reprocessing
    // (decision 3); the samples they keep, for the longest past and delay, at the cameras' rate.
    constexpr std::size_t kAheadQueue = 1024;
    std::vector<AheadStep> ahead_steps;
    double longest = 0.0;
    for (const auto& w : ahead_windows(snap, reprocessing_.load())) {
      AheadStep a;
      a.step = w.step;
      a.ahead = w.ahead;
      a.past = w.past_ms / 1000.0;
      a.lookahead = w.lookahead_ms / 1000.0;
      a.delay = w.delay_ms / 1000.0;
      // Its instance in each view's pipeline: the eye steps after the live path's, in order.
      const std::size_t at = live_eye_steps_ + static_cast<std::size_t>(w.ahead);
      for (auto& p : pipelines_) a.views.push_back(p ? p->stage(at) : nullptr);
      longest = std::max(longest, a.past + a.delay);
      ahead_steps.push_back(std::move(a));
    }
    make_timings(ahead_steps);
    const bool ahead = !ahead_steps.empty();
    const std::size_t kept =
        ahead ? static_cast<std::size_t>(std::ceil(std::min(longest, 60.0) / past_period_ * 1.25)) + 8 : 0;
    // Room for every sample the analysis and the recorder can be holding, those in flight, those
    // the window of the past keeps, and those waiting for the steps that read ahead.
    // Replaced while some of its samples are held elsewhere (a listener, a client): kept until they're back.
    std::erase_if(retired_sample_pools_, [](const auto& p) { return p->available() == p->capacity(); });
    if (sample_pool_ && sample_pool_->available() < sample_pool_->capacity()) retired_sample_pools_.push_back(std::move(sample_pool_));
    sample_pool_ = std::make_unique<SamplePool>(
        layout, kAnalysisQueue + kRecorderDataQueue + 64 + past + (ahead ? kAheadQueue + kept : 0));
    past_.reserve(past);
    analysis_queue_ = std::make_unique<BoundedQueue<SampleRef>>(kAnalysisQueue);  // calibrations collect here too
    ahead_.configure(std::move(ahead_steps), kept, past_period_);
    if (ahead) ahead_queue_ = std::make_unique<BoundedQueue<SampleRef>>(kAheadQueue);
    ahead_running_ = ahead;
    ahead_pushed_ = 0;
  }
  plan_ahead_consumers();
  helper_quit_ = false;
  helper_job_ = std::make_unique<Signal>();
  helper_done_ = std::make_unique<Signal>();
  // Spinning only buys latency in real time; offline it would just take cores from processing.
  // With fewer than 6 cores, the spinning threads (live, helper) would compete with the cameras,
  // recording and UI for too few cores: don't spin there.
  const unsigned cores = std::thread::hardware_concurrency();
  spin_seconds_ = pacing_ == Pacing::RealTime && (cores == 0 || cores >= 6)
                      ? std::get<double>(snap.value(settings_.index_of("engine.live_spin"))) / 1000.0
                      : 0.0;
}

void Tracker::make_timings(std::vector<AheadStep>& ahead_steps) {
  // The last 10 s of the live path at the cameras' rate (a quarter more, for cameras a little faster than they report): what
  // pipeline.timing averages. The rings are allocated here, once; nothing is while tracking.
  const std::size_t capacity = std::clamp<std::size_t>(static_cast<std::size_t>(std::ceil(kStepTimingSeconds / past_period_ * 1.25)), 2000, 150000);
  auto timings = std::make_shared<StepTimings>(past_period_);
  TimingPlan plan;
  std::vector<TimedColumn> columns = {{"process", "", -1, ""}, {"eyes", "", -1, ""}, {"other", "", -1, ""}};
  if (source_writes_.load(std::memory_order_relaxed)) {
    plan.source = columns.size();
    columns.push_back({"source", source_step_.id, -1, ""});
  }
  plan.frame_set = columns.size();
  for (std::size_t i = 0; i < frameset_stages_.size(); ++i) {
    columns.push_back({"frame_set", i < frameset_steps_.size() ? frameset_steps_[i].id : frameset_stages_[i]->id(), -1, ""});
  }
  plan.calibration = columns.size();
  for (std::size_t i = 0; i < calibrations_.size(); ++i) {
    columns.push_back({"calibration", i < calibration_steps_.size() ? calibration_steps_[i].id : calibrations_[i]->id(), -1, ""});
  }
  plan.eye = columns.size();
  plan.eye_per_view = std::min(live_eye_steps_, eye_steps_.size());
  for (std::size_t v = 0; v < pipelines_.size(); ++v) {
    const std::string eye = pipelines_[v] ? eye_key(index(pipelines_[v]->eye())) : "";
    for (std::size_t i = 0; i < plan.eye_per_view; ++i) columns.push_back({"eye", eye_steps_[i].id, static_cast<int>(v), eye});
  }
  plan.live = &timings->add("live", std::move(columns), capacity).ring;
  plan.record.assign(plan.live->width(), kNaN);
  // The steps that read ahead: a column per view, in a ring of their own thread's.
  for (auto& a : ahead_steps) {
    std::vector<TimedColumn> cols;
    for (std::size_t v = 0; v < a.views.size(); ++v) {
      cols.push_back({"read_ahead", a.step, static_cast<int>(v), pipelines_[v] ? eye_key(index(pipelines_[v]->eye())) : ""});
    }
    a.timing = &timings->add("read_ahead", std::move(cols), capacity).ring;
  }
  // The analysis steps and the calibration procedure's work on each sample: the analysis thread's.
  {
    std::vector<TimedColumn> cols;
    for (std::size_t i = 0; i < analysis_.size(); ++i) {
      cols.push_back({"analysis", i < analysis_steps_.size() ? analysis_steps_[i].id : analysis_[i]->id(), -1, ""});
    }
    cols.push_back({"procedure", "", -1, ""});
    plan.analysis = &timings->add("analysis", std::move(cols), capacity).ring;
    plan.analysis_record.assign(plan.analysis->width(), kNaN);
  }
  timing_ = std::move(plan);
  std::lock_guard lock(timings_mutex_);
  timings_ = std::move(timings);
}

Json Tracker::step_timing(double seconds) const {
  std::shared_ptr<StepTimings> timings;
  {
    std::lock_guard lock(timings_mutex_);
    timings = timings_;
  }
  if (!timings) return {{"tracking", false}};
  Json out = timings->window(seconds);
  out["tracking"] = states_.state() == State::Tracking || states_.state() == State::Recording || states_.state() == State::Calibrating;
  return out;
}

void Tracker::start(Pacing pacing, const std::string& record_name) {
  std::lock_guard lifecycle(lifecycle_mutex_);
  // A video-only profile has no live camera: only a file plays (PLUGINS-SPEC 22.5, D617). Refused before anything opens.
  if (const std::string why = start_refused(); !why.empty()) throw CommandError(why);
  sync_mounting();  // how the cameras are mounted, before anything reads the frames' sizes
  if (!states_.transition(State::Starting)) {
    throw CommandError(std::string("can't start tracking while ") + to_string(states_.state()));
  }
  try {
    pacing_ = pacing;
    // Fresh stage state for this run; the steps declared and the samples laid out. A profile
    // whose steps don't fit together doesn't start (PLUGINS-SPEC 5), before any hardware opens.
    build_pipelines();
    for (auto& stage : frameset_stages_) stage->reset();
    for (auto& p : pipelines_) {
      if (p) p->reset_all();
    }
    if (const auto problems = plugin_problems(); !problems.empty()) {
      std::string message = missing_steps().empty() ? "the profile's steps don't fit together:" : "the profile can't run:";
      for (const auto& p : problems) message += " " + p + ";";
      message.pop_back();
      throw std::runtime_error(message);
    }
    // A recording replays its events from where it starts (SPEC 16.2), with the models it started
    // with: they are its models for every frame.
    {
      std::lock_guard lock(profile_mutex_);
      replay_ = playback_ ? playback_->session : nullptr;
    }
    replay_next_event_ = 0;
    replay_started_ = false;
    if (replay_ && replay_->replays_models && !calibrated_on_file_.load()) {
      models_.replace(replay_->initial);
    }
    // Color only when a step uses it (SPEC 8.1): said before the camera opens.
    const bool color = color_wanted_.load(std::memory_order_relaxed);
    source_->set_color(color);
    // Take the hardware now, not when the source was chosen (a webcam opens here).
    source_->open();
    const auto cams = camera_infos();
    if (cams.empty()) throw std::runtime_error("the source has no cameras");
    if (static_cast<int>(cams.size()) > kMaxCameras) throw std::runtime_error("too many cameras");
    {
      // The rig says how many cameras there are, and the source was made with that many (PLUGINS-SPEC 8.15); a file's are its own.
      bool file = false;
      {
        std::lock_guard lock(profile_mutex_);
        file = playback_.has_value();
      }
      const auto rig_cameras = static_cast<int>(settings_.snapshot()->rig().cameras.size());
      if (!file && rig_cameras != static_cast<int>(cams.size())) {
        throw std::runtime_error("the rig has " + std::to_string(rig_cameras) + (rig_cameras == 1 ? " camera" : " cameras") + " and the source " +
                                 std::to_string(cams.size()) + ": set the rig's cameras (rig.cameras) again");
      }
    }
    // Every camera is part of one synchronized group (spec 7.3): the sync thread waits for a frame
    // from each, so they must run at the same rate. Otherwise most frames of the faster cameras
    // would be thrown away as unmatched: refuse instead. (Rates a camera doesn't report, 0, aren't
    // checked; 1% covers rounding in what drivers report.)
    for (std::size_t c = 1; c < cams.size(); ++c) {
      const double a = cams[0].frame_rate;
      const double b = cams[c].frame_rate;
      if (a > 0 && b > 0 && std::abs(a - b) > 0.01 * std::max(a, b)) {
        char msg[256];
        std::snprintf(msg, sizeof msg, "all cameras must run at the same frame rate: %s runs at %.4g Hz, %s at %.4g Hz",
                      cams[0].name.c_str(), a, cams[c].name.c_str(), b);
        throw std::runtime_error(msg);
      }
    }

    // Pool: enough frames for engine.buffer_seconds of all cameras, within 1 GB; frames with room
    // for color only when a step uses it and a camera gives it.
    int max_w = 1;
    int max_h = 1;
    double rate = 0;
    bool cameras_give_color = false;
    for (const auto& c : cams) {
      max_w = std::max(max_w, c.width);
      max_h = std::max(max_h, c.height);
      rate += c.frame_rate;
      cameras_give_color = cameras_give_color || c.color;
    }
    const PixelFormat format = color && cameras_give_color ? PixelFormat::Yuv420 : PixelFormat::Gray8;
    const auto snap = settings_.snapshot();
    const double seconds = std::get<double>(snap->value(settings_.index_of("engine.buffer_seconds")));
    const std::size_t bytes = frame_bytes(max_w, max_h, format);
    std::size_t count = std::max<std::size_t>(64, static_cast<std::size_t>(rate * seconds));
    count = std::min<std::size_t>(count, std::max<std::size_t>(64, (std::size_t{1} << 30) / bytes));
    {
      std::lock_guard lock(data_mutex_);
      latest_frames_.clear();
      latest_.reset();
      published_frames_ = {};
      published_frames_count_ = 0;
      history_.clear();
      time_zero_ = TimeZero();
      clock_fit_.reset();
      newest_time_.store(kNaN, std::memory_order_relaxed);
      last_sequence_.store(0, std::memory_order_relaxed);
      latencies_.clear();
      process_times_.clear();
    }
    {
      std::lock_guard lock(pool_mutex_);
      // Frames of the old pool may still be held elsewhere (the UI draws the latest frames):
      // retire it until they're all back instead of freeing their memory under them.
      std::erase_if(retired_pools_, [](const auto& p) { return p->in_use() == 0; });
      if (pool_ && pool_->in_use() > 0) retired_pools_.push_back(std::move(pool_));
      pool_ = std::make_unique<FramePool>(count, max_w, max_h, format);
    }

    for (auto& a : analysis_) a->reset();
    for (auto& g : grabbed_) g = 0;
    for (auto& g : gaps_) g = 0;
    for (auto& g : lost_no_free_frame_) g = 0;
    pool_exhausted_ = lost_recording_behind_ = framesets_ = unpaired_ = live_processed_ = live_skipped_ = analysis_dropped_ = 0;
    ahead_dropped_ = 0;
    unpaired_no_free_frame_ = unpaired_recording_behind_ = 0;
    last_pool_wait_ = -1e9;
    last_pool_wait_recording_ = false;
    {
      std::lock_guard lock(drop_report_mutex_);
      drop_reported_ = {};
      drop_report_time_ = now();
    }

    for (auto& p : phases_) p.store(static_cast<int>(Phase::Idle));
    {
      std::lock_guard lock(pool_mutex_);  // stats_json() reads the queue sizes from other threads
      ingest_ = std::make_unique<BoundedQueue<FrameRef>>(count);
    }
    sync_sequence_ = 0;
    make_live_side(*snap, cams);
    // A file that played to its end starts again from the beginning (SPEC 16.4).
    if (finished_.load() && source_->capabilities().seekable) source_->seek(0);
    source_ended_ = false;
    seeks_at_start_ = seeks_.load(std::memory_order_relaxed);
    file_clock_ = source_->capabilities().seekable;
    finished_ = false;
    cameras_active_ = static_cast<int>(cams.size());
    running_ = true;

    // Recording from the very first frame (offline processing): create the recorder before any
    // frame flows.
    std::string record_folder;
    if (!record_name.empty()) record_folder = create_recorder(record_name);
    request_fine_timer();
    fine_timer_ = true;
    source_->start(pacing);
    start_live_threads();
    const double started = now();
    for (auto& t : last_frame_at_) t.store(started, std::memory_order_relaxed);
    {
      std::lock_guard lock(camera_marks_mutex_);
      camera_marks_ = {};
    }
    for (int c = 0; c < static_cast<int>(cams.size()); ++c) {
      camera_threads_.emplace_back([this, c] { camera_loop(c); });
    }
    if (!source_->capabilities().seekable) {  // live cameras: a file pauses, and that's no fault
      {
        std::lock_guard lock(watch_mutex_);
        watch_quit_ = false;
      }
      watch_thread_ = std::thread([this, n = static_cast<int>(cams.size()), hint = source_->when_no_frames()] { watch_loop(n, hint); });
    }
    states_.transition(State::Tracking);
    add_event("core", "tracking started (" + source_->id() + ")");
    if (!record_folder.empty()) {
      states_.transition(State::Recording);
      add_event("core", "recording started: " + record_folder);
    }
  } catch (const std::exception& e) {
    fail(e.what());
    join_threads();
    source_->close();
    {
      std::shared_ptr<Recorder> rec;
      {
        std::lock_guard lock(recorder_mutex_);
        rec.swap(recorder_);
      }
      if (rec) rec->close();
    }
    states_.transition(State::Stopping);
    states_.transition(State::Idle);
    throw CommandError(std::string("can't start tracking: ") + e.what());
  }
}

void Tracker::join_threads() {
  {
    std::lock_guard lock(watch_mutex_);
    watch_quit_ = true;
  }
  watch_cv_.notify_all();
  if (watch_thread_.joinable()) watch_thread_.join();
  running_ = false;
  if (source_) source_->stop();
  if (ingest_) ingest_->close();
  for (auto& t : camera_threads_) {
    if (t.joinable()) t.join();
  }
  camera_threads_.clear();
  if (sync_thread_.joinable()) sync_thread_.join();
  join_live_side();
  if (ingest_) ingest_->clear();
  if (live_queue_) live_queue_->clear();
  if (fine_timer_) {
    release_fine_timer();
    fine_timer_ = false;
  }
}


void Tracker::join_live_side() {
  if (live_mailbox_) live_mailbox_->close();
  if (live_queue_) live_queue_->close();
  if (live_thread_.joinable()) live_thread_.join();
  helper_quit_ = true;
  if (helper_job_) helper_job_->increment();
  if (helper_thread_.joinable()) helper_thread_.join();
  // The steps that read ahead finish what's queued, the windows cut short, and hand it on.
  if (ahead_queue_) ahead_queue_->close();
  if (ahead_thread_.joinable()) ahead_thread_.join();
  if (analysis_queue_) analysis_queue_->close();  // the analysis thread finishes what's queued
  if (analysis_thread_.joinable()) analysis_thread_.join();
}

void Tracker::pause_live_side() {
  pausing_ = true;  // so the ends of the live and analysis threads aren't the run's (source_ended_)
  {
    // From here sync holds the sets it makes. The ones the mailbox still has are older than all of those: they go first.
    std::lock_guard lock(held_mutex_);
    holding_.store(true, std::memory_order_release);
    if (live_mailbox_) {
      std::vector<FrameSet> pending;
      while (auto set = live_mailbox_->try_take()) pending.push_back(std::move(*set));
      held_.insert(held_.begin(), std::make_move_iterator(pending.begin()), std::make_move_iterator(pending.end()));
    }
  }
  join_live_side();  // the live thread processes what's queued, then ends
  past_.clear();     // the window of the past's samples go back to the pool
  ahead_.clear();    // and those the steps that read ahead kept
  pausing_ = false;
}

void Tracker::start_live_threads(bool with_sync, bool replay_held) {
  for (int slot = with_sync ? kMaxCameras : kMaxCameras + 1; slot <= kMaxCameras + 3; ++slot) {
    phases_[static_cast<std::size_t>(slot)].store(static_cast<int>(Phase::Idle));
  }
  analysis_thread_ = std::thread([this] { analysis_loop(); });
  if (ahead_running_) ahead_thread_ = std::thread([this] { ahead_loop(); });
  helper_thread_ = std::thread([this] { helper_loop(); });
  live_thread_ = std::thread([this, replay_held] { live_loop(replay_held); });
  if (with_sync) sync_thread_ = std::thread([this] { sync_loop(); });
}

void Tracker::with_live_side_paused(const std::function<void()>& change) {
  const State s = states_.state();
  if (s != State::Tracking) throw CommandError("this changes what the steps run on: stop recording or the calibration first");
  {
    std::lock_guard lock(procedure_mutex_);
    if (run_.active) throw CommandError("this changes what the steps run on: let the calibration finish, or stop it, first");
  }
  if (finished_.load()) throw CommandError("tracking has finished: stop it before changing what the steps run on");
  pause_live_side();
  std::exception_ptr failure;
  try {
    change();
  } catch (...) {
    failure = std::current_exception();
  }
  // The data again, from the steps as they are now (a failed change left them as they were), and the threads.
  const auto snap = settings_.snapshot();
  const auto cams = camera_infos();
  for (auto& stage : frameset_stages_) stage->reset();
  for (auto& p : pipelines_) {
    if (p) p->reset_all();
  }
  make_live_side(*snap, cams);
  source_ended_ = false;
  {
    std::lock_guard held(held_mutex_);
    sync_views_ = run_views_;
  }
  views_changed_.store(true, std::memory_order_release);  // the steps may have made other views
  start_live_threads(/*with_sync=*/false, /*replay_held=*/true);
  if (failure) std::rethrow_exception(failure);
}

std::size_t Tracker::past_capacity(const SettingsSnapshot& settings, const std::vector<CameraInfo>& cams) {
  std::vector<std::pair<double, std::string>> declared, frameset;
  std::size_t live = 0;
  {
    std::lock_guard lock(profile_mutex_);
    declared = eye_step_past_;
    frameset = frameset_step_past_;
    live = live_eye_steps_;
  }
  // Each eye step's window, in seconds. The live path keeps the past only for its own steps: those
  // that read ahead read theirs from the lookahead's samples (lookahead.hpp).
  std::vector<double> windows;
  double longest = 0.0;
  for (std::size_t i = 0; i < declared.size(); ++i) {
    const double w = window_ms(declared[i].first, declared[i].second, settings) / 1000.0;
    windows.push_back(w);
    if (i < live) longest = std::max(longest, w);
  }
  for (auto& p : pipelines_) {
    if (p) p->set_windows(windows);
  }
  // The frame-set steps' windows: they run on the live path, before the eyes.
  frameset_windows_.clear();
  for (const auto& [ms, setting] : frameset) {
    frameset_windows_.push_back(window_ms(ms, setting, settings) / 1000.0);
    longest = std::max(longest, frameset_windows_.back());
  }
  double rate = 0.0;
  for (const auto& c : cams) rate = std::max(rate, c.frame_rate);
  if (!(rate > 0)) rate = 1000.0;  // a camera that doesn't say: as if at 1000 Hz
  past_period_ = 1.0 / rate;
  if (longest <= 0) return 0;
  // A quarter more than the rate says, for cameras a little faster than they report; within 60 s.
  return static_cast<std::size_t>(std::ceil(std::min(longest, 60.0) * rate * 1.25)) + 4;
}

std::vector<Tracker::AheadWindow> Tracker::ahead_windows(const SettingsSnapshot& settings, bool reprocessing) const {
  std::vector<ComponentDeclaration> decls;
  SampleLayoutPtr layout;
  {
    std::lock_guard lock(profile_mutex_);
    decls = declarations_;
    layout = layout_;
  }
  std::vector<AheadWindow> out;
  if (!layout) return out;
  const auto& ahead = layout->ahead_of_producer();
  std::vector<double> delay(static_cast<std::size_t>(std::max(layout->ahead_count(), 0)), 0.0);
  for (std::size_t p = 0; p < decls.size() && p < ahead.size(); ++p) {
    const int a = ahead[p];
    if (a < 0) continue;
    const ComponentDeclaration& d = decls[p];
    AheadWindow w;
    w.step = d.step;
    w.ahead = a;
    w.past_ms = window_ms(d.past_ms, d.past_setting, settings);
    w.lookahead_ms = window_ms(d.ahead_ms, d.ahead_setting, settings);
    if (reprocessing) {
      // The longer lookahead it declared for reprocessing (23.7, decision 3), when longer.
      const double longer = window_ms(d.ahead_reprocessing_ms, d.ahead_reprocessing_setting, settings);
      if (longer > w.lookahead_ms) {
        w.lookahead_ms = longer;
        w.reprocessing = true;
      }
    }
    // A delay goes along connections (23.4): its own lookahead, after the latest of what it reads.
    double before = 0.0;
    for (std::size_t i = 0; i < d.inputs.size(); ++i) {
      const SampleLayout::Entry* e = layout->input_entry(static_cast<int>(p), static_cast<int>(i));
      if (e && e->ahead >= 0 && e->ahead < a) before = std::max(before, delay[static_cast<std::size_t>(e->ahead)]);
    }
    w.delay_ms = before + w.lookahead_ms;
    delay[static_cast<std::size_t>(a)] = w.delay_ms;
    for (const auto& o : d.provides) w.outputs.push_back(o.def->id);
    out.push_back(std::move(w));
  }
  return out;
}

std::uint64_t Tracker::ahead_mask(const std::vector<std::string>& outputs) const {
  SampleLayoutPtr layout;
  {
    std::lock_guard lock(profile_mutex_);
    layout = layout_;
  }
  std::uint64_t mask = 0;
  if (!layout) return mask;
  for (const auto& e : layout->entries()) {
    if (e.ahead >= 0 && record_list_has(outputs, e.def->id)) mask |= std::uint64_t{1} << static_cast<unsigned>(e.ahead);
  }
  return mask;
}

void Tracker::stop() {
  std::lock_guard lifecycle(lifecycle_mutex_);
  const State s = states_.state();
  if (s == State::Idle) return;
  // Fixations found on a file wait for their targets, tracking or not (PLUGINS-SPEC 8.8.3): the
  // window's run stopping is how they come back to the file.
  bool keep_run = false;
  {
    std::lock_guard lock(procedure_mutex_);
    keep_run = run_.active && run_.live && run_.live->run->outlasts_tracking();
  }
  if (!keep_run) stop_procedure();
  if (s == State::Recording) stop_recording();
  states_.transition(State::Stopping);
  join_threads();
  past_.clear();     // the window of the past's samples go back to the pool
  ahead_.clear();    // and those the steps that read ahead kept
  source_->close();  // give the hardware back
  states_.transition(State::Idle);
  add_event("core", "tracking stopped");
  if (reprocessing_.exchange(false)) {
    // Reprocessing done: the file plays again as playback, scrollable (SPEC 16.4).
    recorded_timing_ = false;
    teaching_ = false;
    std::optional<PlaybackState> pb;
    {
      std::lock_guard lock(profile_mutex_);
      pb = playback_;
    }
    if (pb) {
      try {
        install_source(playback_source(*pb, false));
      } catch (const std::exception& e) {
        log_warning("playback", std::string("the file can't be played again: ") + e.what());
      }
    }
  }
}

std::string Tracker::start_recording(const std::string& name_arg) {
  std::lock_guard lifecycle(lifecycle_mutex_);
  if (states_.state() != State::Tracking) throw CommandError("start tracking before recording");
  if (procedure_active_) throw CommandError("a calibration is running: let it finish, or stop it, before recording");
  const std::string folder = create_recorder(name_arg);
  states_.transition(State::Recording);
  add_event("core", "recording started: " + folder);
  return folder;
}

std::string Tracker::create_recorder(const std::string& name_arg) {
  const auto snap = settings_.snapshot();
  auto text = [&](const char* path) { return std::get<std::string>(snap->value(settings_.index_of(path))); };
  auto flag = [&](const char* path) { return std::get<bool>(snap->value(settings_.index_of(path))); };
  RecorderConfig cfg;
  cfg.name = name_arg.empty() ? text("recording.session_name") : name_arg;
  if (cfg.name.empty()) cfg.name = "session";
  // Never reuse a folder: two recordings started within the same second would otherwise share one
  // and the second would overwrite the first's files.
  // participant_session_time, leaving out what's empty (UI-SPEC 7).
  const std::string participant = text("recording.participant");
  const fs::path base =
      fs::path(text("recording.folder")) / ((participant.empty() ? "" : participant + "_") + cfg.name + "_" + timestamp_for_folder());
  cfg.folder = base;
  for (int n = 2; fs::exists(cfg.folder); ++n) cfg.folder = fs::path(base.string() + "-" + std::to_string(n));
  // A reprocessed session has no raw video: it's the original's (SPEC 16.5).
  cfg.raw_video = flag("recording.raw_video") && !reprocessing_;
  cfg.video_format = parse_video_format(text("recording.video_format")).value_or(VideoFormat::Avi);
  cfg.outputs = record_outputs();
  {
    std::lock_guard lock(profile_mutex_);
    cfg.layout = layout_;
    for (const auto& d : declarations_) {
      for (const auto& o : d.provides) cfg.view_corners = cfg.view_corners || o.def == &out::EyesRegions::def();
    }
  }
  // Offline, the recorder may be slower than processing: wait for it rather than lose rows.
  cfg.wait_for_room = pacing_ == Pacing::AsFastAsPossible;
  cfg.compression_level = static_cast<int>(std::get<std::int64_t>(snap->value(settings_.index_of("recording.compression_level"))));
  cfg.queue_frames = pool_ ? pool_->capacity() : 4000;
  cfg.eyes = eye_mapping();
  cfg.views = run_views_;

  // The calibration in effect (the models, the runs behind them, the steps), kept as the session's
  // one calibration record: nothing changes it while recording (PLUGINS-SPEC 8.7). The sidecar
  // names it with its hash.
  const std::string record = calibration_record();
  const std::string record_file = cfg.name + "_calibration.json";
  try {
    write_calibration_record(cfg.folder / record_file, record);
  } catch (const std::exception& e) {
    throw std::runtime_error(std::string("can't keep the calibration with the recording: ") + e.what());
  }
  Json extra = {{"calibration_record", {{"file", record_file}, {"sha256", sha256_hex(record.data(), record.size())}}}};
  extra["pacing"] = pacing_ == Pacing::RealTime ? "real_time" : "as_fast_as_possible";
  extra["profile"] = current_profile();
  extra["analysis"] = analysis_config();
  // Made while a file plays: what it came from (SPEC 16.4, 16.5).
  if (Json from = derived_from(); !from.is_null()) extra["derived_from"] = std::move(from);
  // The steps that read ahead (PLUGINS-SPEC 23.3, 23.7 decision 3): the window each output was
  // made with, and how late it is, live or reprocessing.
  {
    Json lookaheads = Json::array();
    for (const auto& w : ahead_windows(*snap, reprocessing_.load())) {
      lookaheads.push_back({{"step", w.step},
                            {"outputs", w.outputs},
                            {"past_ms", w.past_ms},
                            {"lookahead_ms", w.lookahead_ms},
                            {"delay_ms", w.delay_ms},
                            {"window", w.reprocessing ? "reprocessing" : "live"}});
    }
    if (!lookaheads.empty()) extra["lookaheads"] = std::move(lookaheads);
  }
  cfg.time_zero = [this] { return time_zero(); };
  {
    // How long each step took over the recording: the rings' totals now, and again when it stops (the steps do not change while it runs).
    std::shared_ptr<StepTimings> timings;
    {
      std::lock_guard lock(timings_mutex_);
      timings = timings_;
    }
    if (timings) cfg.step_timing = [timings, start = timings->marks()] { return timings->since(start); };
  }
  auto recorder = std::make_shared<Recorder>(cfg, *source_, settings_.to_json(), extra);
  report_drops(true);  // losses until now aren't the recording's
  // It records outputs of steps that read ahead: it gets each sample once they're there, from
  // their thread; otherwise from the live path, as it's published.
  const std::uint64_t mask = ahead_running_.load() ? ahead_mask(cfg.outputs) & ahead_.all() : 0;
  const int consumer = mask != 0 ? ahead_.add(mask, [recorder](const SampleRef& s) { recorder->push(s); }) : 0;
  {
    std::lock_guard lock(recorder_mutex_);
    recorder_ = recorder;
    recorder_consumer_ = consumer;
    recording_started_ = now();
  }
  return cfg.folder.string();
}

void Tracker::stop_recording() {
  std::lock_guard lifecycle(lifecycle_mutex_);
  std::shared_ptr<Recorder> recorder;
  {
    std::lock_guard lock(recorder_mutex_);
    recorder = recorder_;
  }
  if (!recorder) return;
  // The samples still waiting for steps that read ahead reach it first (PLUGINS-SPEC 23.3).
  finish_late_recording();
  report_drops(true);  // the last second's losses, into the recording and its summary
  add_event("core", "recording stopped");
  int consumer = 0;
  {
    std::lock_guard lock(recorder_mutex_);
    recorder_.reset();
    consumer = std::exchange(recorder_consumer_, 0);
  }
  if (consumer != 0) ahead_.remove(consumer);
  if (states_.state() == State::Recording) states_.transition(State::Tracking);
  recorder->close();  // flushes the queues; the threads above no longer push to it
  remember_compression(*recorder);
}

void Tracker::remember_compression(const Recorder& recorder) {
  if (recorder.video_format() != VideoFormat::Oivid) return;  // how much zstd shrinks the frames
  const RecorderStats st = recorder.stats();
  if (st.raw_bytes > 0 && st.stored_bytes > 0) {
    last_compression_.store(static_cast<double>(st.raw_bytes) / static_cast<double>(st.stored_bytes));
  }
}

void Tracker::check_disk_while_recording() {
  std::shared_ptr<Recorder> rec;
  {
    std::lock_guard lock(recorder_mutex_);
    rec = recorder_;
  }
  if (!rec) {
    disk_free_.store(kNaN);
    disk_rate_.store(kNaN);
    disk_last_time_ = kNaN;
    return;
  }
  // Written per second: the camera videos (the samples, events and frame lists add little).
  const double t = now();
  const double bytes = static_cast<double>(rec->stats().stored_bytes);
  if (!std::isnan(disk_last_time_) && t > disk_last_time_ && bytes >= disk_last_bytes_) {
    const double rate = (bytes - disk_last_bytes_) / (t - disk_last_time_) + kRecordingDataRate;
    const double before = disk_rate_.load();
    disk_rate_.store(std::isnan(before) ? rate : 0.7 * before + 0.3 * rate);
  }
  disk_last_bytes_ = bytes;
  disk_last_time_ = t;
  const double free = disk_free_bytes(rec->folder());
  disk_free_.store(free < 0 ? kNaN : free);
  if (free < 0) return;
  const auto snap = settings_.snapshot();
  const double keep = kBytesPerMB * static_cast<double>(std::get<std::int64_t>(snap->value(settings_.index_of("recording.keep_free_mb"))));
  const double rate = disk_rate_.load();
  if (free < std::max(keep, std::isnan(rate) ? 0.0 : kDiskReserveSeconds * rate)) stop_recording_for_disk(free);
}

void Tracker::stop_recording_for_disk(double free_bytes) {
  // Not if a command is starting or stopping meanwhile: stop() waits for this thread while it holds
  // the lock. The next second tries again.
  std::unique_lock lifecycle(lifecycle_mutex_, std::try_to_lock);
  if (!lifecycle.owns_lock()) return;
  std::shared_ptr<Recorder> rec;
  {
    std::lock_guard lock(recorder_mutex_);
    rec = recorder_;
  }
  if (!rec) return;
  report_drops(true);
  char text[400];
  std::snprintf(text, sizeof text,
                "recording stopped: the disk is nearly full (%.1f GB free in %s). Its files are closed and whole; "
                "free some space or record elsewhere (recording.folder) to go on.",
                free_bytes / 1e9, rec->folder().parent_path().string().c_str());
  Event e;
  e.source = "disk";
  e.frame_number = timeline_frame();
  e.message = text;
  e.data = {{"free_bytes", free_bytes}, {"folder", rec->folder().string()}};
  add_event(std::move(e), LogLevel::Error);  // into the recording too: it's still attached
  int consumer = 0;
  {
    std::lock_guard lock(recorder_mutex_);
    recorder_.reset();
    consumer = std::exchange(recorder_consumer_, 0);
  }
  if (states_.state() == State::Recording) states_.transition(State::Tracking);
  disk_free_.store(kNaN);
  disk_rate_.store(kNaN);
  disk_last_time_ = kNaN;
  // What's queued is written while tracking goes on.
  std::lock_guard lock(closers_mutex_);
  closers_.emplace_back([this, rec, consumer] {
    configure_current_thread("oi-record-close", ThreadPriority::Normal);
    if (consumer != 0) ahead_.remove(consumer);  // the steps that read ahead stop handing it samples
    rec->close();
    remember_compression(*rec);
  });
}

Json Tracker::recording_check() {
  const double t = now();
  {
    std::lock_guard lock(check_mutex_);
    if (check_time_ >= 0 && t - check_time_ < 1.0) return check_cache_;
  }
  const auto snap = settings_.snapshot();
  auto text = [&](const char* path) { return std::get<std::string>(snap->value(settings_.index_of(path))); };
  const std::string folder = text("recording.folder");
  const std::string format = text("recording.video_format");
  const bool raw_video = std::get<bool>(snap->value(settings_.index_of("recording.raw_video")));
  const double keep = kBytesPerMB * static_cast<double>(std::get<std::int64_t>(snap->value(settings_.index_of("recording.keep_free_mb"))));
  const bool recording = states_.state() == State::Recording;

  // Bytes per second: measured while recording; else the cameras' pixels per second over how much
  // the format shrinks them (.oivid: as the last recording did, else a cautious 3x).
  double raw = 0;
  {
    std::shared_lock source_lock(source_mutex_);
    if (source_) {
      for (const auto& c : camera_infos()) raw += static_cast<double>(c.width) * c.height * std::max(0.0, c.frame_rate);
    }
  }
  const double shrink = format == "mp4"   ? 20.0
                        : format == "mkv" ? 2.0
                        : format == "avi" ? 1.0
                        : last_compression_.load() > 1.0 ? last_compression_.load()
                                                         : 3.0;
  double rate = (raw_video ? raw / shrink : 0.0) + kRecordingDataRate;
  bool measured = false;
  if (recording && disk_rate_.load() > 0) {
    rate = disk_rate_.load();
    measured = true;
  }
  const double free = disk_free_bytes(folder);
  const double seconds_left = free < 0 ? kNaN : std::max(0.0, free - keep) / rate;

  std::string usb;
  {
    std::lock_guard lock(check_mutex_);
    if (usb_folder_ != folder) {
      usb_folder_ = folder;
      usb_name_ = usb_drive_of(folder);
    }
    usb = usb_name_;
  }
  const std::string synced = cloud_sync_of(folder);

  // The drive's write speed: measured once per folder, in the background, never while recording.
  double speed = kNaN;
  bool measuring = false;
  {
    std::lock_guard lock(speed_mutex_);
    if (speed_folder_ == folder) {
      speed = speed_;
    } else if (speed_running_) {
      measuring = true;
    } else if (!recording) {
      if (speed_thread_.joinable()) speed_thread_.join();  // done: speed_running_ is false
      speed_running_ = true;
      measuring = true;
      speed_thread_ = std::thread([this, folder] {
        configure_current_thread("oi-disk-test", ThreadPriority::Normal);
        const double s = measure_write_speed(folder);
        std::lock_guard lock(speed_mutex_);
        speed_folder_ = folder;
        speed_ = s > 0 ? s : kNaN;
        speed_running_ = false;
      });
    }
  }

  // For people: what may go wrong, worst first.
  Json problems = Json::array();
  int level = 0;  // 0 ok, 1 warn, 2 bad
  auto problem = [&](int l, const std::string& message) {
    problems.push_back({{"level", l == 2 ? "bad" : "warn"}, {"text", message}});
    level = std::max(level, l);
  };
  const std::string drive = fs::path(folder).root_name().string().empty() ? folder : fs::path(folder).root_name().string();
  char buf[400];
  if (!std::isnan(seconds_left) && seconds_left < 15 * 60) {
    std::snprintf(buf, sizeof buf, "Only about %.0f min of recording fit on %s (%.1f GB free).", std::floor(seconds_left / 60),
                  drive.c_str(), free / 1e9);
    problem(seconds_left < 3 * 60 ? 2 : 1, buf);
  }
  if (!std::isnan(speed) && raw_video && rate > kRecordingDataRate) {
    if (speed < 1.5 * rate) {
      std::snprintf(buf, sizeof buf, "%s writes only %.0f MB/s; recording needs about %.0f MB/s: frames will be lost.",
                    drive.c_str(), speed / 1e6, rate / 1e6);
      problem(2, buf);
    } else if (speed < 3 * rate) {
      std::snprintf(buf, sizeof buf, "%s writes %.0f MB/s, not much more than the %.0f MB/s recording needs: it may fall behind.",
                    drive.c_str(), speed / 1e6, rate / 1e6);
      problem(1, buf);
    }
  }
  if (!usb.empty()) {
    problem(1, "The recordings folder is on a USB drive (" + usb +
                   "): with USB cameras at high frame rates, writing to it can fall behind and frames are lost.");
  }
  if (!synced.empty()) {
    problem(1, synced + " syncs the recordings folder: large recordings get uploaded, and may be removed from this computer.");
  }

  auto number = [](double v) { return std::isnan(v) ? Json(nullptr) : Json(v); };
  Json out = {{"folder", folder},
              {"free_bytes", free < 0 ? Json(nullptr) : Json(free)},
              {"bytes_per_second", rate},
              {"rate_measured", measured},
              {"seconds_left", number(seconds_left)},
              {"keep_free_bytes", keep},
              {"write_bytes_per_second", number(speed)},
              {"measuring_write_speed", measuring},
              {"usb_drive", usb},
              {"synced_by", synced},
              {"level", level == 2 ? "bad" : level == 1 ? "warn" : "ok"},
              {"problems", problems}};
  std::lock_guard lock(check_mutex_);
  check_cache_ = out;
  check_time_ = t;
  return out;
}

std::uint64_t Tracker::timeline_frame() const {
  const State s = states_.state();
  return s == State::Tracking || s == State::Recording ? last_sequence_.load() : 0;
}

void Tracker::add_event(const std::string& source, const std::string& message) {
  add_event(source, message, timeline_frame());
}

void Tracker::add_event(const std::string& source, const std::string& message, std::uint64_t frame_number) {
  Event e;
  e.frame_number = frame_number;
  e.source = source;
  e.message = message;
  add_event(std::move(e));
}

void Tracker::add_event(Event e, LogLevel level) {
  if (std::isnan(e.host_time)) e.host_time = now();
  // An event with no moment of its own on the data's timeline (a command, a mark from another program, the engine's own) is at the
  // newest sample's time: the one rule, for whoever made it.
  if (std::isnan(e.time)) e.time = newest_time_.load(std::memory_order_relaxed);
  std::shared_ptr<Recorder> rec;
  {
    std::lock_guard lock(recorder_mutex_);
    rec = recorder_;
  }
  if (e.type.empty()) {
    // The log has every entry (and the recording's own copy of the log).
    log_event(e, level);
    if (rec) rec->count_losses(e);
  } else if (rec) {
    rec->push_event(e);  // what the pipeline found: the events file, not the log
  }
  {
    std::lock_guard lock(data_mutex_);
    events_.push_back(e);
    while (events_.size() > kEventMemory) events_.pop_front();
  }
  std::shared_lock lock(listeners_mutex_);
  for (const auto& [id, cb] : event_callbacks_) cb(e);
}

Tracker::DropTotals Tracker::drop_totals() const {
  DropTotals d;
  for (int c = 0; c < kMaxCameras; ++c) {
    const std::uint64_t gaps = gaps_[static_cast<std::size_t>(c)].load();
    const std::uint64_t no_frame = std::min(gaps, lost_no_free_frame_[static_cast<std::size_t>(c)].load());
    d.camera += gaps - no_frame;
    d.no_free_frame += no_frame;
  }
  d.recording_behind = std::min(d.no_free_frame, lost_recording_behind_.load());
  d.no_free_frame -= d.recording_behind;  // the causes don't overlap
  // Frames that lost their partners while a camera waited for a free frame: the wait's (see unpaired_no_free_frame_).
  const std::uint64_t unpaired = unpaired_.load();
  const std::uint64_t waited = std::min(unpaired, unpaired_no_free_frame_.load());
  const std::uint64_t behind = std::min(waited, unpaired_recording_behind_.load());
  d.unpaired = unpaired - waited;
  d.recording_behind += behind;
  d.no_free_frame += waited - behind;
  std::shared_ptr<Recorder> rec;
  {
    std::lock_guard lock(recorder_mutex_);
    rec = recorder_;
  }
  if (rec) {
    const RecorderStats st = rec->stats();
    d.not_recorded = st.framesets_dropped;
    d.video_failed = st.video_failed;
  }
  // Why the cameras' own losses happened, where their drivers can say (FrameSource::camera_loss_counts).
  if (source_) {
    const int n = static_cast<int>(camera_infos().size());
    for (int c = 0; c < n; ++c) {
      if (const auto why = source_->camera_loss_counts(c)) {
        d.camera_incomplete += why->incomplete;
        d.camera_no_buffer += why->no_buffer;
        d.camera_dropped += why->dropped;
        d.camera_overflow += why->overflow;
      }
    }
  }
  return d;
}

void Tracker::report_drops(bool now_anyway) {
  std::lock_guard lock(drop_report_mutex_);
  const double t = now();
  if (!now_anyway && t - drop_report_time_ < 1.0) return;
  // The totals and the camera count read the source: under its lock (use_source() may replace it), released before the event.
  DropTotals d;
  int n_cameras = 0;
  {
    std::shared_lock source_lock(source_mutex_);
    d = drop_totals();
    n_cameras = source_ ? static_cast<int>(camera_infos().size()) : 0;
  }
  // A new recorder counts its own drops from zero.
  if (d.not_recorded < drop_reported_.not_recorded) drop_reported_.not_recorded = 0;
  auto since = [](std::uint64_t now_total, std::uint64_t then) { return now_total > then ? now_total - then : 0; };
  DropTotals delta;
  delta.camera = since(d.camera, drop_reported_.camera);
  delta.no_free_frame = since(d.no_free_frame, drop_reported_.no_free_frame);
  delta.recording_behind = since(d.recording_behind, drop_reported_.recording_behind);
  delta.unpaired = since(d.unpaired, drop_reported_.unpaired);
  delta.not_recorded = since(d.not_recorded, drop_reported_.not_recorded);
  delta.camera_incomplete = since(d.camera_incomplete, drop_reported_.camera_incomplete);
  delta.camera_no_buffer = since(d.camera_no_buffer, drop_reported_.camera_no_buffer);
  delta.camera_dropped = since(d.camera_dropped, drop_reported_.camera_dropped);
  delta.camera_overflow = since(d.camera_overflow, drop_reported_.camera_overflow);
  drop_reported_ = d;
  drop_report_time_ = t;
  // The camera threads' longest time away from their cameras since the last report (between a grab and the next).
  std::vector<double> held_ms;
  double held_max_ms = 0;
  for (int c = 0; c < n_cameras && c < kMaxCameras; ++c) {
    held_ms.push_back(camera_held_max_s_[static_cast<std::size_t>(c)].exchange(0.0, std::memory_order_relaxed) * 1e3);
    held_max_ms = std::max(held_max_ms, held_ms.back());
  }
  if (delta.camera + delta.no_free_frame + delta.recording_behind + delta.unpaired + delta.not_recorded == 0) return;

  Event e;
  e.host_time = t;
  e.frame_number = timeline_frame();
  e.source = "frames";
  e.data = Json::object();
  std::string text;
  auto part = [&](const char* key, std::uint64_t n, const char* words) {
    if (n == 0) return;
    e.data[key] = n;
    text += (text.empty() ? "" : ", ") + std::to_string(n) + " " + words;
  };
  part("camera", delta.camera, "lost by the cameras");
  if (delta.camera > 0) {
    // What their drivers say of it, and how long the engine's camera threads were away from them: a driver with no free
    // buffer while a thread was away long is the engine reading too slowly; incomplete frames, the link.
    std::string why;
    auto because = [&](const char* key, std::uint64_t n, const char* words) {
      if (n == 0) return;
      e.data[key] = n;
      why += (why.empty() ? "" : ", ") + std::to_string(n) + " " + words;
    };
    because("camera_overflow", delta.camera_overflow, "never sent by the cameras (their own queue overflowed: the USB link too slow)");
    because("camera_incomplete", delta.camera_incomplete, "arrived incomplete (the USB link)");
    because("camera_no_buffer", delta.camera_no_buffer, "no free driver buffer or never arrived whole");
    because("camera_dropped", delta.camera_dropped, "dropped by the driver before the engine read them");
    e.data["camera_thread_away_ms"] = held_ms;
    char away[96];
    std::snprintf(away, sizeof away, "%sthe camera threads away from the cameras at most %.1f ms", why.empty() ? "" : "; ", held_max_ms);
    why += away;
    text += " (" + why + ")";
  }
  part("recording_behind", delta.recording_behind, "lost because recording fell behind (no free frame)");
  part("no_free_frame", delta.no_free_frame, "lost for want of a free frame");
  part("unpaired", delta.unpaired, "without a partner");
  part("not_recorded", delta.not_recorded,
       d.video_failed ? "frame sets tracked but not recorded (the camera videos can't be written: the log says why)"
                      : "frame sets tracked but not recorded");
  if (d.video_failed) e.data["video_failed"] = true;
  e.message = "frames dropped: " + text;
  add_event(std::move(e), LogLevel::Warning);
}

void Tracker::camera_loop(int camera) {
  // Raised priorities only in real time: offline, nothing paces the cameras and they work flat out,
  // which at raised priority could crowd out every other thread (Windows runs priorities strictly).
  configure_current_thread("oi-camera-" + std::to_string(camera), realtime_priority(ThreadPriority::Highest));
  struct Exit {
    Tracker* t;
    int slot;
    ~Exit() { t->set_phase(slot, Phase::Exited); }
  } exit_marker{this, camera};
  std::uint64_t last_number = 0;
  bool have_last = false;
  // Whether this camera waited for a free pool frame lately, and whether the recording's queue then
  // held most of the pool. Frames the camera delivered meanwhile were lost for want of memory, not
  // by the camera. The source buffers frames of its own (Spinnaker 200), so the gap in the frame
  // numbers shows only once those are taken: a gap within kWaitReach frames of a wait is the wait's.
  constexpr std::uint64_t kWaitReach = 1024;
  std::uint64_t since_wait = ~std::uint64_t{0};  // frames grabbed since the last wait
  bool waiting = false;
  bool recording_held_pool = false;
  double grab_returned = -1;  // now() when grab() last returned a frame
  const int cameras = static_cast<int>(camera_infos().size());
  // How this camera is mounted (CameraRig::rotation, mirror): its frames are turned and flipped before anything sees them. Read for
  // every frame: it changes in a rebuild of the live side (remount_camera), and the frame says which it was corrected by.
  const CameraInfo raw = source_->cameras().at(static_cast<std::size_t>(camera));
  const std::uint64_t lead = offline_lead(pool_->capacity(), cameras);
  try {
    while (running_) {
      // Offline, nothing paces the cameras: keep each within a few frames of the slowest, or one
      // can starve the others of pool frames (offline_lead() says how many).
      if (pacing_ == Pacing::AsFastAsPossible && cameras > 1) {
        set_phase(camera, Phase::KeepInStep);
        while (running_) {
          std::uint64_t slowest = ~0ull;
          for (int c = 0; c < cameras; ++c) slowest = std::min(slowest, grabbed_[static_cast<std::size_t>(c)].load());
          if (grabbed_[static_cast<std::size_t>(camera)].load() < slowest + lead) break;
          std::this_thread::sleep_for(std::chrono::microseconds(50));
        }
      }
      set_phase(camera, Phase::Acquire);
      FrameRef f = pool_->acquire();
      if (!f) {
        set_phase(camera, Phase::PoolWait);
        // No free frame: in real time the camera's frame is lost (counted); offline we wait.
        pool_exhausted_.fetch_add(1, std::memory_order_relaxed);
        if (!waiting) {
          waiting = true;
          const std::uint64_t since_wait_before = since_wait;
          since_wait = 0;
          std::shared_ptr<Recorder> rec;
          {
            std::lock_guard lock(recorder_mutex_);
            rec = recorder_;
          }
          // Each queued set holds one frame per camera.
          const bool held = rec && rec->queue_depth() * static_cast<std::size_t>(cameras) * 2 >= pool_->in_use();
          recording_held_pool = held || (recording_held_pool && since_wait_before < kWaitReach);
        }
        last_pool_wait_recording_.store(recording_held_pool, std::memory_order_relaxed);
        last_pool_wait_.store(now(), std::memory_order_relaxed);
        std::this_thread::sleep_for(std::chrono::microseconds(200));
        if (pacing_ == Pacing::RealTime) {
          // Let the source advance past the frame we couldn't take.
        }
        continue;
      }
      set_phase(camera, Phase::Grab);
      if (grab_returned >= 0) {
        // How long this thread was away from its camera since the last frame: what it did with that frame, and any wait.
        const double away = now() - grab_returned;
        auto& held = camera_held_max_s_[static_cast<std::size_t>(camera)];
        double seen = held.load(std::memory_order_relaxed);
        while (away > seen && !held.compare_exchange_weak(seen, away, std::memory_order_relaxed)) {
        }
      }
      const bool grabbed = source_->grab(camera, *f.writable());
      grab_returned = now();
      if (!grabbed) {
        // The source ended (a file without looping), or we're stopping. When the last camera
        // ends on its own, close the ingest queue: sync and the live path then finish
        // everything in flight and report the run finished.
        if (running_ && cameras_active_.fetch_sub(1) == 1) ingest_->close();
        return;
      }
      f.writable()->correct(camera_rotation(camera), camera_mirror(camera), raw.width, raw.height);
      last_frame_at_[static_cast<std::size_t>(camera)].store(now(), std::memory_order_relaxed);
      {
        std::lock_guard lock(camera_marks_mutex_);
        camera_marks_[static_cast<std::size_t>(camera)] = {f->info().frame_number, f->info().hw_timestamp, true};
      }
      const auto n = f->info().frame_number;
      if (have_last && n > last_number + 1) {
        const std::uint64_t missing = n - last_number - 1;
        gaps_[static_cast<std::size_t>(camera)].fetch_add(missing);
        if (waiting || since_wait < kWaitReach) {
          lost_no_free_frame_[static_cast<std::size_t>(camera)].fetch_add(missing);
          if (recording_held_pool) lost_recording_behind_.fetch_add(missing);
        }
      }
      waiting = false;
      if (since_wait < kWaitReach) ++since_wait;
      if (have_last && n <= last_number) have_last = false;  // seek or loop: numbering restarts
      last_number = n;
      have_last = true;
      grabbed_[static_cast<std::size_t>(camera)].fetch_add(1, std::memory_order_relaxed);
      set_phase(camera, Phase::PushIngest);
      if (!ingest_->push(std::move(f))) break;
    }
  } catch (const std::exception& e) {
    fail(std::string("camera ") + std::to_string(camera) + ": " + e.what());
  }
}

void Tracker::watch_loop(int cameras, const std::string& hint) {
  configure_current_thread("oi-watch", ThreadPriority::Normal);
  constexpr double kQuiet = 2.0;  // s without a frame before it's said
  std::array<double, kMaxCameras> since{};  // when the quiet that was said began; 0: none said
  auto event = [&](int camera, double seconds, const std::string& message, LogLevel level) {
    Event e;
    e.host_time = now();
    e.frame_number = timeline_frame();
    e.source = "cameras";
    e.data = {{"camera", camera}, {"seconds", seconds}};
    e.message = message;
    add_event(std::move(e), level);
  };
  std::unique_lock lock(watch_mutex_);
  while (!watch_cv_.wait_for(lock, std::chrono::milliseconds(250), [&] { return watch_quit_; })) {
    const double t = now();
    for (int c = 0; c < cameras; ++c) {
      const auto i = static_cast<std::size_t>(c);
      const double last = last_frame_at_[i].load(std::memory_order_relaxed);
      char text[96];
      if (since[i] == 0 && t - last >= kQuiet) {
        since[i] = last;
        std::snprintf(text, sizeof text, "camera %d: no frames for %.0f s, unplugged or stopped", c, t - last);
        event(c, t - last, text + (hint.empty() ? "" : " (" + hint + ")"), LogLevel::Warning);
      } else if (since[i] != 0 && last > since[i]) {
        std::snprintf(text, sizeof text, "camera %d: frames again, after %.1f s without", c, last - since[i]);
        event(c, last - since[i], text, LogLevel::Info);
        since[i] = 0;
      }
    }
  }
}

void Tracker::sync_loop() {
  configure_current_thread("oi-sync", realtime_priority(ThreadPriority::High));
  constexpr int kSlot = kMaxCameras;
  struct Exit {
    Tracker* t;
    ~Exit() { t->set_phase(kMaxCameras, Phase::Exited); }
  } exit_marker{this};
  set_phase(kSlot, Phase::PopIngest);
  const int n = static_cast<int>(camera_infos().size());
  // The eye regions can change while tracking (dragged in the UI): re-read them when the
  // settings change. Checking the version is cheap. The views themselves (which eye, which
  // camera) are the run's: their regions follow the settings, not their number.
  std::vector<EyeRegion> mapping = run_views_;
  const std::vector<CameraInfo> infos = camera_infos();
  // The set's time (SPEC 9.5): the mean of the cameras' own times, each from its zero (the source's first set). The cameras' epochs
  // cancel, so no camera's clock is more right than another's. The frames of a set must have been taken within a camera period of
  // each other (the engine pairs them by frame number: the source has to deliver them so); it says when they weren't, allowing for
  // the cameras' clocks drifting apart slowly (clock_lag), and corrects nothing.
  TimeZero zero;
  bool have_zero = false;
  double period = 0;  // the longest camera period
  for (const auto& c : infos) {
    if (c.frame_rate > 0) period = std::max(period, 1.0 / c.frame_rate);
  }
  std::uint64_t spread_sets = 0;  // sets in this second whose frames were more than a period apart, and how far at worst
  double spread_worst = 0;
  // Each camera's clock against the first camera's: its time less the first camera's, followed over about kDriftSeconds.
  // The cameras' clocks run at rates of their own (a few parts per million apart: 7 ppm on two Blackfly S, 9 ms in 20 minutes), so
  // frames taken together drift apart on them steadily; a frame is out of step when it is more than a period from where its
  // camera's clock has drifted to, not from the first camera's time. Following lags a steady drift by its rate times kDriftSeconds:
  // a second allows drift up to a period per second (1000 ppm at 1 kHz), far beyond real clocks', and a frame a period off is still
  // seen at once. A set that is out of step doesn't move the estimate, so a camera that stays out (a follower a trigger behind) is
  // said every second. NaN: not seen yet.
  constexpr double kDriftSeconds = 1.0;
  std::array<double, kMaxCameras> clock_lag{};
  clock_lag.fill(std::numeric_limits<double>::quiet_NaN());
  // D560. Live cameras with clocks of their own have them mapped onto the engine's (CameraClockMap), so the set time runs at the
  // computer's pace with the cameras' precision; a frame's `time` is the engine's clock until its set takes off the run's zero. A
  // simulation, a file and a webcam keep their own times (they have no physical clock to map, or are on the engine's already), as
  // does a recording played again (its frames carry their recorded times). Cameras on their own triggers are paired by time.
  bool by_number = true;
  bool map_clocks = false;
  {
    std::shared_lock source_lock(source_mutex_);
    const bool live = source_ && !source_->capabilities().seekable && pacing_ == Pacing::RealTime;
    bool own_clocks = n > 0;
    for (const auto& c : infos) own_clocks = own_clocks && (c.clock == CameraClock::Hardware || c.clock == CameraClock::Varjo || c.clock == CameraClock::Capture);
    map_clocks = live && own_clocks;
    by_number = n < 2 || !source_ || source_->cameras_triggered_together();
  }
  for (auto& m : clock_maps_) m.reset();
  clocks_mapped_.store(map_clocks, std::memory_order_relaxed);
  double zero_host = std::numeric_limits<double>::quiet_NaN();  // the engine's clock at set time 0, when the clocks are mapped
  std::array<std::uint64_t, kMaxCameras> latch_seen{};          // the newest clock latch each camera's map has
  std::array<double, kMaxCameras> latch_asked{};                // when the source was last asked for it
  const double half_period = period / 2;
  // Where a frame is on the run's timeline, to pair it by time: its mapped time, the time its source gave, or its own.
  auto pairing_time = [](const FrameRef& f) {
    const FrameInfo& i = f->info();
    return std::isfinite(i.time) ? i.time : i.hw_timestamp;
  };
  // A frame's time from set time 0 (FrameInfo::time): mapped less the run's zero, as its source gave it, or its own less its zero.
  auto frame_time = [&](const FrameRef& f, std::size_t k) {
    const FrameInfo& i = f->info();
    if (map_clocks) return i.time - zero_host;
    if (std::isfinite(i.time)) return i.time;
    return i.hw_timestamp - zero.camera[k];
  };
  std::uint32_t face_cameras = 0;  // which cameras see the face, for face steps
  auto refresh_regions = [&] {
    const auto fresh = views();
    const auto snap = settings_.snapshot();
    face_cameras = 0;
    for (int c = 0; c < n && c < 32; ++c) {
      const int i = settings_.index_of(camera_sees_path(c));
      const std::string sees = std::get<std::string>(snap->value(i));
      if (sees == "face") face_cameras |= 1u << c;
    }
    for (auto& v : mapping) {
      for (const auto& f : fresh) {
        if (f.eye == v.eye && f.camera == v.camera && f.both == v.both) {
          v.region = f.region;
          v.corners = f.corners;
          break;
        }
      }
    }
  };
  refresh_regions();
  std::uint64_t mapping_version = settings_.snapshot()->version();
  // Frames waiting for their partners, at most 64 per camera (trimmed below): fixed rings, so
  // sync never allocates.
  std::array<Ring<FrameRef>, kMaxCameras> pending{Ring<FrameRef>(65), Ring<FrameRef>(65), Ring<FrameRef>(65), Ring<FrameRef>(65),
                                                  Ring<FrameRef>(65), Ring<FrameRef>(65), Ring<FrameRef>(65), Ring<FrameRef>(65)};
  double rate_t0 = now();
  double next_drop_check = rate_t0 + 1.0;
  // A frame without its partner. Soon after a camera waited for a free frame, that wait lost the partner: the waiting camera fell
  // behind while its own buffer held its frames, and the others' went unpaired (counted as the wait's, as well as unpaired_).
  // The source's buffer can hold seconds of frames at low rates, so "soon" is generous.
  constexpr double kPoolWaitReach = 2.0;
  auto lose_unpaired = [&] {
    unpaired_.fetch_add(1, std::memory_order_relaxed);
    if (now() - last_pool_wait_.load(std::memory_order_relaxed) < kPoolWaitReach) {
      unpaired_no_free_frame_.fetch_add(1, std::memory_order_relaxed);
      if (last_pool_wait_recording_.load(std::memory_order_relaxed)) unpaired_recording_behind_.fetch_add(1, std::memory_order_relaxed);
    }
  };
  // The oldest frame of a camera's queue goes into no set: counted, and given to the recording on its own, with its time, so the
  // videos keep every frame (D560). Before the run's first set it has no time yet, and no recording has begun.
  auto drop_lone = [&](Ring<FrameRef>& q) {
    FrameRef f = std::move(q.front());
    q.pop_front();
    lose_unpaired();
    if (!have_zero || !f) return;
    const int c = f->info().camera;
    f.writable()->mutable_info().time = frame_time(f, static_cast<std::size_t>(c));
    std::shared_ptr<Recorder> rec;
    {
      std::lock_guard lock(recorder_mutex_);
      rec = recorder_;
    }
    if (rec) rec->push_lone(f, n);
  };
  try {
    while (auto item = ingest_->pop()) {
      FrameRef f = std::move(*item);
      const int cam = f->info().camera;
      if (cam < 0 || cam >= n) continue;
      // A frame corrected by what the camera's mounting was before a remount_camera() isn't for the data this thread
      // serves any more.
      if (f->info().rotation != camera_rotation(cam) || f->info().mirrored != camera_mirror(cam)) {
        unpaired_.fetch_add(1, std::memory_order_relaxed);
        continue;
      }
      if (map_clocks) {
        // Its camera's clock onto the engine's: by the frame's arrival, and by the camera's newest clock latch (a few times a
        // second, from the source's own copy of it).
        const auto k = static_cast<std::size_t>(cam);
        FrameInfo& info = f.writable()->mutable_info();
        CameraClockMap& m = clock_maps_[k];
        m.add_arrival(info.hw_timestamp, info.host_timestamp);
        if (const double t = now(); t - latch_asked[k] >= 0.2) {
          latch_asked[k] = t;
          std::optional<FrameSource::ClockLatch> latch;
          {
            std::shared_lock source_lock(source_mutex_);
            if (source_) latch = source_->clock_latch(cam);
          }
          if (latch && latch->count != latch_seen[k]) {
            latch_seen[k] = latch->count;
            m.add_latch(latch->camera_time, latch->host_before, latch->host_after);
          }
        }
        info.time = m.map(info.hw_timestamp);
      }
      pending[static_cast<std::size_t>(cam)].push_back(std::move(f));

      // Emit every complete set: all cameras' oldest frames share a frame number, or (cameras on their own triggers) each of the
      // first camera's frames with each other camera's nearest in time.
      while (true) {
        if (!by_number) {
          bool wait = false;
          for (int c = 0; c < n && !wait; ++c) wait = pending[static_cast<std::size_t>(c)].empty();
          if (wait) break;
          const double first = pairing_time(pending[0].front());
          bool first_alone = false;
          for (int c = 1; c < n; ++c) {
            auto& q = pending[static_cast<std::size_t>(c)];
            // Too early for this frame of the first camera, so for any later one too.
            while (!q.empty() && pairing_time(q.front()) < first - half_period) drop_lone(q);
            // Of two within reach, the nearer.
            while (q.size() > 1 && std::abs(pairing_time(q[1]) - first) < std::abs(pairing_time(q.front()) - first)) drop_lone(q);
            if (q.empty()) {
              wait = true;
              break;
            }
            if (pairing_time(q.front()) > first + half_period) {
              first_alone = true;  // this camera has no frame for it, and later ones are later still
              break;
            }
          }
          if (wait) break;
          if (first_alone) {
            drop_lone(pending[0]);
            continue;
          }
        }
        if (by_number) {
          bool all = true;
          std::uint64_t target = 0;
          for (int c = 0; c < n; ++c) {
            auto& q = pending[static_cast<std::size_t>(c)];
            if (q.empty()) {
              all = false;
              break;
            }
            target = std::max(target, q.front()->info().frame_number);
          }
          if (!all) break;
          bool aligned = true;
          for (int c = 0; c < n; ++c) {
            auto& q = pending[static_cast<std::size_t>(c)];
            while (!q.empty() && q.front()->info().frame_number < target) drop_lone(q);  // its partner was dropped by the other camera
            if (q.empty() || q.front()->info().frame_number != target) aligned = false;
          }
          if (!aligned) continue;
        }

        if (views_changed_.exchange(false, std::memory_order_acquire)) {  // the steps changed: the run's views again
          {
            std::lock_guard held(held_mutex_);
            mapping = sync_views_;
          }
          refresh_regions();
        } else if (const std::uint64_t v = settings_.snapshot()->version(); v != mapping_version) {
          mapping_version = v;
          refresh_regions();
        }
        FrameSet set;
        set.sequence = sync_sequence_.fetch_add(1, std::memory_order_relaxed);
        set.camera_count = n;
        set.set_views(mapping);
        set.face_cameras = face_cameras;
        for (int c = 0; c < n; ++c) {
          auto& q = pending[static_cast<std::size_t>(c)];
          set.frames[static_cast<std::size_t>(c)] = std::move(q.front());
          q.pop_front();
        }
        if (!have_zero) {  // the source's first set: its cameras' times are 0
          have_zero = true;
          for (int c = 0; c < n; ++c) {
            const auto k = static_cast<std::size_t>(c);
            zero.camera[k] = camera_time_zero(infos[k].clock, infos[k].clock_zero, set.frames[k]->info().hw_timestamp);
          }
          if (map_clocks) {
            // Set time 0 is this set's moment on the engine's clock (the mean of its frames' mapped times), and the conversion for
            // other programs is that offset, exactly: the set time runs at the engine's pace.
            double sum = 0;
            int given = 0;
            for (int c = 0; c < n; ++c) {
              const double t = set.frames[static_cast<std::size_t>(c)]->info().time;
              if (!std::isfinite(t)) continue;
              sum += t;
              ++given;
            }
            zero_host = given > 0 ? sum / given : std::numeric_limits<double>::quiet_NaN();
            zero.host = zero_host;
            if (std::isfinite(zero_host)) clock_fit_.fix(zero_host);
          }
          std::lock_guard lock(data_mutex_);
          time_zero_ = zero;
        }
        {
          double sum = 0;
          int given = 0;
          for (int c = 0; c < n; ++c) {
            const auto k = static_cast<std::size_t>(c);
            const double t = frame_time(set.frames[k], k);
            set.frames[k].writable()->mutable_info().time = t;  // what the recording writes in `_frames.tsv`
            if (!std::isfinite(t)) continue;
            sum += t;
            ++given;
          }
          set.time = given > 0 ? sum / given : std::numeric_limits<double>::quiet_NaN();
          clock_fit_.add(set.time, set.arrival_time());  // the engine's clock against the set time (the one conversion for other programs)
          // In step: each camera's frame within a period of where its clock has drifted to against the first camera's (clock_lag).
          // Cameras on triggers of their own are expected not to be.
          const double first = n > 1 ? set.frames[0]->info().hw_timestamp - zero.camera[0] : std::numeric_limits<double>::quiet_NaN();
          if (by_number && given > 1 && period > 0 && std::isfinite(first)) {
            const double follow = std::min(1.0, period / kDriftSeconds);
            double out = 0;
            for (int c = 1; c < n; ++c) {
              const auto k = static_cast<std::size_t>(c);
              const double lag = set.frames[k]->info().hw_timestamp - zero.camera[k] - first;
              if (!std::isfinite(lag)) continue;
              if (!std::isfinite(clock_lag[k])) clock_lag[k] = lag;
              const double off = std::abs(lag - clock_lag[k]);
              if (off > period) {
                out = std::max(out, off);
              } else {
                clock_lag[k] += follow * (lag - clock_lag[k]);
              }
            }
            if (out > 0) {
              ++spread_sets;
              spread_worst = std::max(spread_worst, out);
            }
          }
        }
        framesets_.fetch_add(1, std::memory_order_relaxed);

        // Recording path: every set.
        {
          std::shared_ptr<Recorder> rec;
          {
            std::lock_guard lock(recorder_mutex_);
            rec = recorder_;
          }
          if (rec) rec->push(set);
        }
        // For display.
        {
          std::lock_guard lock(data_mutex_);
          latest_frames_.assign(set.frames.begin(), set.frames.begin() + n);
        }
        // Live path: the newest sets, as many as engine.live_lag allows (real time), or every set (offline); while the live
        // side is made again, held for the next live thread (a rebuild never starts a push that waits for a thread that has
        // stopped: it sets holding_ here first).
        {
          constexpr std::size_t kMaxHeld = 512;  // real time keeps the newest this many: a rebuild is milliseconds
          std::lock_guard held(held_mutex_);
          if (holding_.load(std::memory_order_relaxed)) {
            held_.push_back(std::move(set));
            if (pacing_ == Pacing::RealTime && held_.size() > kMaxHeld) {
              held_.erase(held_.begin());
              live_skipped_.fetch_add(1, std::memory_order_relaxed);
            }
            continue;
          }
          if (pacing_ == Pacing::RealTime) {
            if (live_mailbox_->put(std::move(set))) live_skipped_.fetch_add(1, std::memory_order_relaxed);
          } else {
            set_phase(kSlot, Phase::PushLive);
            if (!live_queue_->push(std::move(set))) return;
            set_phase(kSlot, Phase::PopIngest);
          }
        }
      }
      // A stalled camera mustn't make the others pile up.
      for (int c = 0; c < n; ++c) {
        auto& q = pending[static_cast<std::size_t>(c)];
        while (q.size() > 64) drop_lone(q);
      }
      (void)rate_t0;
      // Losses, at most once a second; checked here because sync sees every frame.
      if (const double t = now(); t >= next_drop_check) {
        next_drop_check = t + 1.0;
        if (spread_sets > 0) {
          char text[320];
          std::snprintf(text, sizeof text,
                        "%llu frame sets had a frame more than a camera period (%.1f ms) from its partners, up to %.1f ms, beyond the "
                        "cameras' clocks' slow drift: the cameras are not in step (a set's time is the mean of its cameras', not corrected)",
                        static_cast<unsigned long long>(spread_sets), period * 1000, spread_worst * 1000);
          Event e;
          e.host_time = t;
          e.frame_number = timeline_frame();
          e.source = "cameras";
          e.data = {{"sets", spread_sets}, {"worst_s", spread_worst}, {"period_s", period}};
          e.message = text;
          add_event(std::move(e), LogLevel::Warning);
          spread_sets = 0;
          spread_worst = 0;
        }
        report_drops(false);
        check_disk_while_recording();  // and stops the recording before the disk is full
      }
    }
    // Ingest closed: either stopping, or the source ended. Let the live path drain and finish.
    if (running_) {
      if (pacing_ == Pacing::RealTime) {
        // The mailbox holds at most the newest set; close after it's taken.
        while (running_ && live_processed_.load() + live_skipped_.load() < framesets_.load()) {
          std::this_thread::sleep_for(std::chrono::microseconds(200));
        }
        live_mailbox_->close();
      } else {
        live_queue_->close();
      }
    }
  } catch (const std::exception& e) {
    fail(std::string("sync: ") + e.what());
  }
}

void Tracker::process_eye(const FrameSet& set, Eye eye, const SettingsSnapshot& s, SampleBlock& sample) {
  // Each of the eye's views in turn, each with its own instances of the steps (PLUGINS-SPEC 19.5).
  const int views = std::min({set.view_count, sample.layout().view_count(), static_cast<int>(pipelines_.size())});
  for (int view = 0; view < views; ++view) {
    const EyeRegion& reg = set.views[static_cast<std::size_t>(view)];
    if (reg.both || reg.eye != eye || !reg.tracked() || reg.camera >= set.camera_count) continue;
    const FrameRef& f = set.frame(reg.camera);
    if (!f) continue;
    ViewInfo& info = sample.info.views[static_cast<std::size_t>(view)];
    info.tracked = true;
    info.camera = reg.camera;
    info.frame_number = f->info().frame_number;
    info.hw_timestamp = f->info().hw_timestamp;
    info.region = reg.region.empty() ? f->info().roi : reg.region;
    info.corners = reg.corners;
    EyeImage image{f.get(), eye, reg.region, reg.corners};
    ViewContext context{image, view, s, sample, info, Models(&models_)};
    if (past_.capacity() > 0) {
      context.past_samples = &past_;
      context.now = sample.info.time;
      context.period = past_period_;
    }
    pipelines_[static_cast<std::size_t>(view)]->process(context);
  }
}

void Tracker::helper_loop() {
  configure_current_thread("oi-live-helper", realtime_priority(ThreadPriority::Highest));
  constexpr int kSlot = kMaxCameras + 2;
  struct Exit {
    Tracker* t;
    ~Exit() { t->set_phase(kMaxCameras + 2, Phase::Exited); }
  } exit_marker{this};
  std::uint64_t seen = 0;
  while (true) {
    set_phase(kSlot, Phase::WaitJob);
    helper_job_->wait_at_least(seen + 1, spin_seconds_);
    set_phase(kSlot, Phase::Process);
    seen = helper_job_->value();
    if (helper_quit_) return;
    try {
      process_eye(*helper_set_, Eye::Right, *helper_settings_, *helper_block_);
    } catch (const std::exception& e) {
      fail(std::string("right eye pipeline: ") + e.what());
    }
    helper_done_->set(seen);
  }
}

void Tracker::live_loop(bool replay_held) {
  configure_current_thread("oi-live", realtime_priority(ThreadPriority::Highest));
  constexpr int kSlot = kMaxCameras + 1;
  struct Exit {
    Tracker* t;
    ~Exit() { t->set_phase(kMaxCameras + 1, Phase::Exited); }
  } exit_marker{this};
  // To notice jumps in the samples: seeks (counted from when tracking started, before this thread
  // did: a seek right after starting counts), and positions or frame numbers going back.
  std::uint64_t seen_seeks = seeks_at_start_;
  bool have_last = false;
  std::int64_t last_position = -1;
  std::uint64_t last_frame = 0;
  // The frame sets sync held while the live side was made again come first, in order (replay_held); once there are none,
  // sync delivers to the mailbox or queue again.
  std::deque<FrameSet> backlog;
  bool replaying = replay_held;
  try {
    while (true) {
      set_phase(kSlot, Phase::PopLive);
      std::optional<FrameSet> set;
      if (replaying) {
        if (pausing_.load(std::memory_order_acquire)) {
          // The live side is being made again once more while this thread still replays what sync held. Sync goes
          // on holding sets until a replay finds none left, which offline (cameras as fast as they can) it may never,
          // if they come faster than these steps take them: so the pause would never end. What is left is the next
          // live thread's, in front of what sync holds now (it is older), and nothing is missed or reordered.
          std::lock_guard lock(held_mutex_);
          held_.insert(held_.begin(), std::make_move_iterator(backlog.begin()), std::make_move_iterator(backlog.end()));
          backlog.clear();
          break;
        }
        if (backlog.empty()) {
          std::lock_guard lock(held_mutex_);
          for (auto& h : held_) backlog.push_back(std::move(h));
          held_.clear();
          if (backlog.empty()) {
            holding_.store(false, std::memory_order_release);
            replaying = false;
          }
        }
        if (!backlog.empty()) {
          set = std::move(backlog.front());
          backlog.pop_front();
        }
      }
      if (!set && !replaying) set = pacing_ == Pacing::RealTime ? live_mailbox_->take(spin_seconds_) : live_queue_->pop();
      if (!set) break;
      // Frames corrected by a mounting the camera doesn't have now (it changed in the rebuild) aren't for these steps.
      bool turned_as_now = true;
      for (int c = 0; c < set->camera_count && turned_as_now; ++c) {
        const FrameRef& f = set->frames[static_cast<std::size_t>(c)];
        turned_as_now = !f || (f->info().rotation == camera_rotation(c) && f->info().mirrored == camera_mirror(c));
      }
      if (!turned_as_now) {
        live_skipped_.fetch_add(1, std::memory_order_relaxed);
        continue;
      }
      set_phase(kSlot, Phase::Process);
      // The frame's sample (PLUGINS-SPEC 3.10): from the pool, empty. The pool has room for every
      // sample the analysis queue can hold, so it never runs out.
      SampleRef ref = sample_pool_->acquire();
      if (!ref) throw std::runtime_error("no free sample (the sample pool is too small)");
      SampleBlock& b = *ref.writable();
      b.info.times.arrival = set->arrival_time();
      b.info.times.process_start = now();
      const auto settings = settings_.snapshot();
      b.info.sequence = set->sequence;
      b.info.frame_number = set->frame_number();
      b.info.time = set->time;
      if (set->camera_count > 0 && set->frames[0]) b.info.source_position = set->frames[0]->info().source_position;
      // A jump (a seek, a file looping, a camera numbering its frames again; not frames the live
      // path skipped): the steps that keep state forget it (PLUGINS-SPEC 6.1), and the sample
      // says so, for the analysis steps.
      const std::uint64_t seeks = seeks_.load(std::memory_order_relaxed);
      const bool backwards = b.info.source_position >= 0 ? b.info.source_position < last_position
                                                          : b.info.frame_number < last_frame;
      if (seeks != seen_seeks || (have_last && backwards)) {
        seen_seeks = seeks;
        b.info.discontinuity = true;
        past_.clear();  // the window of the past starts again (PLUGINS-SPEC 23.4)
        for (auto& stage : frameset_stages_) stage->reset();
        for (auto& p : pipelines_) {
          if (p) p->reset();
        }
      }
      have_last = true;
      last_position = b.info.source_position;
      last_frame = b.info.frame_number;
      // A recording's models and events, at their frames (SPEC 16.2).
      if (replay_ && b.info.source_position >= 0) {
        replay_to(b.info.source_position, b.info.discontinuity || !replay_started_);
        replay_started_ = true;
      }

      // What the source gave with these frames (PLUGINS-SPEC 9.1: a headset's head pose), then the
      // frame-set stages (face detection): they may move the eyes and measure some things.
      // How long each part takes goes into this frame's record (step_timing.hpp), the slots of what did not run staying NaN.
      double* const record = timing_.record.data();
      std::fill(timing_.record.begin(), timing_.record.end(), kNaN);
      if (source_writes_.load(std::memory_order_relaxed)) {
        const double began = now();
        source_->write(*set, b);
        if (timing_.source != TimingPlan::kNone) record[timing_.source] = now() - began;
      }
      for (std::size_t i = 0; i < frameset_stages_.size(); ++i) {
        FrameSetContext context{.set = *set, .settings = *settings, .sample = b, .models = Models(&models_)};
        if (i < frameset_windows_.size() && frameset_windows_[i] > 0 && past_.capacity() > 0) {
          context.past = Past(&past_, frameset_windows_[i], b.info.time, past_period_);
        }
        const double began = now();
        frameset_stages_[i]->process(context);
        record[timing_.frame_set + i] = now() - began;
      }
      // A view of both eyes together: where its steps found it, for the interface and the file.
      for (int v = 0; v < set->view_count; ++v) {
        const EyeRegion& reg = set->views[static_cast<std::size_t>(v)];
        if (!reg.both || !reg.tracked() || reg.camera >= set->camera_count || !set->frame(reg.camera)) continue;
        const Frame& f = *set->frame(reg.camera);
        ViewInfo& info = b.info.views[static_cast<std::size_t>(v)];
        info.tracked = !reg.region.empty() || reg.corners.set;
        info.camera = reg.camera;
        info.frame_number = f.info().frame_number;
        info.hw_timestamp = f.info().hw_timestamp;
        info.region = reg.region;
        info.corners = reg.corners;
      }

      const bool both = set->eye(Eye::Left).tracked() && set->eye(Eye::Right).tracked();
      if (both) {
        // Right eye on the helper thread, left eye here, in parallel: each writes its own view's
        // slots of the same sample. The frame set and the sample are this loop's: the helper uses
        // them until it says it's done, so a left eye's step that throws waits for it too.
        helper_set_ = &*set;
        helper_settings_ = settings.get();
        helper_block_ = &b;
        const std::uint64_t job = helper_job_->increment();
        try {
          process_eye(*set, Eye::Left, *settings, b);
        } catch (...) {
          helper_done_->wait_at_least(job, spin_seconds_);
          throw;
        }
        set_phase(kSlot, Phase::WaitHelper);
        helper_done_->wait_at_least(job, spin_seconds_);
      } else {
        process_eye(*set, Eye::Left, *settings, b);
        process_eye(*set, Eye::Right, *settings, b);
      }
      // What each eye step took, on each view (the Pipelines' own clocks: the right eye's on the helper thread, done by now). The eyes
      // run at the same time, so the frame waited for the slower one: its steps' sum is the eyes' part.
      {
        double eye_total[kEyeCount] = {0.0, 0.0};
        for (std::size_t v = 0; v < pipelines_.size(); ++v) {
          Pipeline* p = pipelines_[v].get();
          if (!p) continue;
          const auto& seconds = p->step_seconds();
          for (std::size_t i = 0; i < seconds.size() && i < timing_.eye_per_view; ++i) {
            record[timing_.eye + v * timing_.eye_per_view + i] = seconds[i];
            if (std::isfinite(seconds[i])) eye_total[index(p->eye())] += seconds[i];
          }
          p->clear_step_seconds();
        }
        record[timing_.eyes] = std::max(eye_total[0], eye_total[1]);
      }
      // The cameras' images a calibration's run asks for, held for it with this frame.
      if (run_cameras_every_.load(std::memory_order_relaxed) >= 0) hold_cameras_for_run(*set, b.info);
      // Calibrated data from the models in effect (PLUGINS-SPEC 8).
      const Models models(&models_);
      {
        std::lock_guard lock(apply_mutex_);  // a result's points apply them too (fit_collected)
        for (std::size_t i = 0; i < calibrations_.size(); ++i) {
          const double began = now();
          calibrations_[i]->apply(b, models, *settings);
          record[timing_.calibration + i] = now() - began;
        }
      }
      b.info.times.process_end = now();
      // The frame set's time, and what is left of it once the parts that were timed are taken out: the loop's own work, and the right
      // eye's thread being woken and waited for.
      const double process_started = b.info.times.process_start;
      {
        const double process = b.info.times.process_end - process_started;
        double parts = record[timing_.eyes];
        for (std::size_t c = timing_.source != TimingPlan::kNone ? timing_.source : timing_.frame_set; c < timing_.eye; ++c) {
          if (std::isfinite(record[c])) parts += record[c];
        }
        record[timing_.process] = process;
        record[timing_.other] = process - parts;
      }
      // It joins the window of the past, for the next frames' steps (between frames: no step reads
      // it now).
      if (past_.capacity() > 0) past_.push(ref);
      live_processed_.fetch_add(1, std::memory_order_relaxed);
      set_phase(kSlot, Phase::Publish);
      publish(std::move(ref), *set);
      timing_.live->push(process_started, record);  // after the sample is out: it does not add to its latency
    }
    // The analysis thread says "finished" once it has seen every sample too: after the steps that
    // read ahead, when there are some (they close its queue once they've finished theirs).
    source_ended_ = running_.load() && !pausing_.load();
    if (ahead_running_) {
      ahead_queue_->close();
    } else {
      analysis_queue_->close();
    }
  } catch (const std::exception& e) {
    fail(std::string("live: ") + e.what());
  }
}

void Tracker::ahead_loop() {
  // The steps that read ahead (PLUGINS-SPEC 23.3), never on the live thread: each processes the
  // sample its delay behind the newest, adds its outputs, and the consumers waiting for them get it.
  configure_current_thread("oi-ahead", realtime_priority(ThreadPriority::High));
  try {
    while (true) {
      std::optional<SampleRef> s = ahead_queue_->pop();
      if (!s) break;
      const auto settings = settings_.snapshot();
      if (!*s) {
        ahead_.flush(*settings, &models_);  // asked to finish what waits (a recording stopping)
      } else {
        ahead_.push(*s, *settings, &models_);
      }
    }
    // The end (of the source, or of tracking): what still waits has no more future.
    const auto settings = settings_.snapshot();
    ahead_.flush(*settings, &models_);
  } catch (const std::exception& e) {
    fail(std::string("lookahead: ") + e.what());
  }
  analysis_queue_->close();  // the analysis has had every sample, those handed on from here too
}

void Tracker::analysis_loop() {
  // Analysis steps (spec 12.5) run here, never on the live thread: a slow one only makes
  // this queue longer (and, in real time, drops samples, counted), never delays a frame.
  configure_current_thread("oi-analysis", realtime_priority(ThreadPriority::High));
  constexpr int kSlot = kMaxCameras + 3;
  struct Exit {
    Tracker* t;
    ~Exit() { t->set_phase(kMaxCameras + 3, Phase::Exited); }
  } exit_marker{this};
  // A component's events, as they are: type, fields, and when they happened (PLUGINS-SPEC 3.9), in the set time. `decided` is the
  // engine's clock when it was (host_time, for the log and other programs): reprocessing a recording it is the recording's, the
  // arrival of the sample it was found on, not now.
  double decided = kNaN;
  auto emit = [&](const Analysis& a) {
    for (auto& ae : analysis_events_) {
      Event e;
      e.host_time = decided;
      e.time = ae.time;
      e.frame_number = ae.frame_number;
      e.source = a.id();
      e.type = ae.type;
      e.message = ae.type;
      e.data = std::move(ae.data);
      add_event(std::move(e));
    }
    analysis_events_.clear();
  };
  std::uint64_t last_frame = 0, last_sequence = 0;
  double last_arrival = kNaN, last_time = kNaN;
  try {
    while (true) {
      set_phase(kSlot, Phase::WaitJob);
      std::optional<SampleRef> s = analysis_queue_->pop();
      if (!s) break;
      set_phase(kSlot, Phase::Process);
      const SampleBlock& b = **s;
      const auto settings = settings_.snapshot();
      double* const record = timing_.analysis_record.data();
      std::fill(timing_.analysis_record.begin(), timing_.analysis_record.end(), kNaN);
      if (procedure_active_.load(std::memory_order_relaxed)) {
        const double began = now();
        advance_procedure(b);
        record[analysis_.size()] = now() - began;
      }
      const bool recorded_clock = recorded_timing_.load(std::memory_order_relaxed);
      for (std::size_t k = 0; k < analysis_.size(); ++k) {
        auto& a = analysis_[k];
        analysis_events_.clear();
        if (b.info.discontinuity) {
          // The samples jumped (a seek, a loop): end what was going on, and start afresh.
          decided = recorded_clock ? last_arrival : kNaN;
          a->close_spans(last_time, last_sequence, analysis_events_);
          emit(*a);
          a->reset();
        }
        decided = recorded_clock ? b.info.times.arrival : kNaN;
        const double began = now();
        a->process(b, *settings, analysis_events_);
        record[k] = now() - began;
        emit(*a);
      }
      timing_.analysis->push(now(), record);
      last_frame = b.info.frame_number;
      last_sequence = b.info.sequence;
      last_time = b.info.time;
      last_arrival = b.info.times.arrival;
    }
    // Tracking stops: every start gets its end.
    const bool recorded_clock = recorded_timing_.load(std::memory_order_relaxed);
    decided = recorded_clock ? last_arrival : kNaN;
    for (auto& a : analysis_) {
      analysis_events_.clear();
      a->close_spans(last_time, last_sequence, analysis_events_);
      emit(*a);
    }
    if (source_ended_ && running_ && !pausing_) {
      finish_file_run(last_frame);  // a run through the file whose last frame didn't come: what came
      finished_ = true;
      add_event("core", "source ended: all frames processed");
    }
  } catch (const std::exception& e) {
    fail(std::string("analysis: ") + e.what());
  }
}


void Tracker::publish(SampleRef block, const FrameSet& set) {
  const StageTimes& times = block->info.times;
  block.writable()->info.times.published = now();
  // Live listeners first: the low-latency consumers (shared memory, push channels, tests).
  {
    std::shared_lock lock(listeners_mutex_);
    for (const auto& [id, cb] : callbacks_) cb(block);
  }
  // Its row of the traces, from the plan (no allocation: the plan's table and scratch exist).
  TraceRow row;
  row.number = block->info.sequence;
  row.time = block->info.time;  // the set's time (a file's: its own): the time a plot draws by
  // What an event with no moment of its own is dated at and found on: the newest sample's time and frame set.
  newest_time_.store(row.time, std::memory_order_relaxed);
  last_sequence_.store(row.number, std::memory_order_relaxed);
  if (file_clock_.load(std::memory_order_relaxed) && block->info.source_position >= 0) {
    row.file_t = block->info.time;  // the frame's time in the file
    row.position = block->info.source_position;
  }
  row.v.fill(NAN);
  {
    std::shared_ptr<TracePlan> plan;
    {
      std::lock_guard lock(trace_plan_mutex_);
      plan = trace_plan_;
    }
    if (plan) {
      const bool same_layout = plan->table && plan->layout == block->layout_ptr();
      if (same_layout) plan->table->numbers(*block, plan->scratch.data());
      for (std::size_t k = 0; k < plan->source.size(); ++k) {
        const int src = plan->source[k];
        if (src >= 0 && same_layout) row.v[k] = static_cast<float>(plan->scratch[static_cast<std::size_t>(src)]);
      }
    }
  }
  std::shared_ptr<Recorder> rec;
  {
    std::lock_guard lock(recorder_mutex_);
    if (recorder_consumer_ == 0) rec = recorder_;  // otherwise the steps that read ahead hand it on
  }
  if (rec) rec->push(block);  // the same sample, shared (unless it waits for steps that read ahead)
  const double latency = times.latency();
  const double process_time = times.process_end - times.process_start;
  {
    std::lock_guard lock(data_mutex_);
    latest_ = block;
    // Its frames with it, for display (copying references: no allocation).
    published_frames_count_ = set.camera_count;
    for (int c = 0; c < kMaxCameras; ++c) {
      published_frames_[static_cast<std::size_t>(c)] = c < set.camera_count ? set.frames[static_cast<std::size_t>(c)] : FrameRef();
    }
  }
  // Analysis steps get it on their own thread. In real time the live thread never waits for
  // them (a full queue drops the sample, counted); offline it waits, so they see every sample.
  // When they read outputs of steps that read ahead, those steps hand it on instead.
  if (!analysis_late_.load(std::memory_order_relaxed) &&
      (!analysis_.empty() || procedure_active_.load(std::memory_order_relaxed))) {
    SampleRef shared = block;
    const bool queued =
        pacing_ == Pacing::RealTime ? analysis_queue_->try_push(std::move(shared)) : analysis_queue_->push(std::move(shared));
    if (!queued) analysis_dropped_.fetch_add(1, std::memory_order_relaxed);
  }
  // The steps that read ahead, on their own thread: never waited for in real time (a full queue
  // drops the sample, counted: it gets no outputs from them, nor reaches what waits for them).
  if (ahead_running_.load(std::memory_order_relaxed)) {
    const bool queued = pacing_ == Pacing::RealTime ? ahead_queue_->try_push(std::move(block)) : ahead_queue_->push(std::move(block));
    if (queued) {
      ahead_pushed_.fetch_add(1, std::memory_order_relaxed);
    } else {
      ahead_dropped_.fetch_add(1, std::memory_order_relaxed);
    }
  }

  std::lock_guard lock(data_mutex_);
  // Reprocessing a recording: the frames carry the recorded times, so there's no latency to measure.
  if (!recorded_timing_.load(std::memory_order_relaxed)) latencies_.push_back(latency);
  process_times_.push_back(process_time);
  // The same frame processed again (a file paused): its row takes the new numbers (a setting
  // changed), in its place; the traces don't fill with copies of it, nor lose the rest.
  if (row.position >= 0 && !history_.empty() && history_.back().position == row.position) {
    history_[history_.size() - 1].v = row.v;
    return;
  }
  history_.push_back(row);
  if (row.position >= 0) {
    // A file: what's near the frame shown in it stays, whenever it was processed (scrolling back
    // over it shows it at once); live rows from before go.
    while (!history_.empty() && !(std::abs(history_.front().file_t - row.file_t) <= kTraceFileSpanSeconds)) {
      history_.pop_front();
    }
  } else {
    // Live, kTraceHistorySeconds of the set time (none to go by: only the ring's size trims).
    while (!history_.empty() && history_.front().time < row.time - kTraceHistorySeconds) history_.pop_front();
  }
}

std::size_t first_row_of_last(const std::function<double(std::size_t)>& time, std::size_t count, double seconds) {
  std::size_t lo = count;
  while (lo > 0) {
    const double f = time(lo - 1);
    if (!(time(count - 1) - f <= seconds) || (lo < count && !(f <= time(lo)))) break;
    --lo;
  }
  return lo;
}

std::pair<std::size_t, std::size_t> rows_between(const std::function<double(std::size_t)>& time, std::size_t count, double from,
                                                 double until) {
  const std::size_t run = first_row_of_last(time, count, std::numeric_limits<double>::infinity());
  std::size_t a = run, b = count;
  while (a < b) {  // the first row at or after `from`
    const std::size_t mid = a + (b - a) / 2;
    if (time(mid) < from) a = mid + 1;
    else b = mid;
  }
  const std::size_t lo = a;
  b = count;
  while (a < b) {  // past the last row at or before `until`
    const std::size_t mid = a + (b - a) / 2;
    if (time(mid) <= until) a = mid + 1;
    else b = mid;
  }
  return {lo, a};
}

std::vector<std::size_t> file_window_rows(const std::function<double(std::size_t)>& file_t, std::size_t count,
                                          double before, double after, double& now) {
  now = kNaN;
  std::vector<std::size_t> out;
  if (count == 0 || !std::isfinite(file_t(count - 1))) return out;
  now = file_t(count - 1);
  for (std::size_t i = 0; i < count; ++i) {
    const double f = file_t(i);
    if (std::isfinite(f) && f >= now - before - 1e-9 && f <= now + after + 1e-9) out.push_back(i);
  }
  // By time in the file; of a frame processed more than once (played again), the newest.
  std::stable_sort(out.begin(), out.end(), [&](std::size_t a, std::size_t b) { return file_t(a) < file_t(b); });
  std::vector<std::size_t> kept;
  for (std::size_t i : out) {
    if (!kept.empty() && std::abs(file_t(kept.back()) - file_t(i)) < 1e-9) {
      kept.back() = std::max(kept.back(), i);
      continue;
    }
    kept.push_back(i);
  }
  return kept;
}

Traces Tracker::trace_of_file(double before, double after, std::size_t max_points) const {
  Traces out;
  out.names = trace_columns();
  const std::size_t channels = std::min<std::size_t>(out.names.size(), kTraceChannels);
  out.names.resize(channels);
  out.columns.resize(channels);
  std::lock_guard lock(data_mutex_);
  const auto rows = file_window_rows([&](std::size_t i) { return history_[i].file_t; }, history_.size(), before, after,
                                     out.file_now);
  const std::size_t stride = max_points > 0 ? std::max<std::size_t>(1, rows.size() / max_points) : 1;
  out.stride = stride;
  for (std::size_t k = 0; k < rows.size(); k += stride) {
    const TraceRow& r = history_[rows[k]];
    out.time.push_back(r.time);
    out.frame_number.push_back(r.number);
    out.file_t.push_back(r.file_t);
    out.position.push_back(r.position);
    for (std::size_t c = 0; c < channels; ++c) out.columns[c].push_back(r.v[c]);
  }
  return out;
}

bool Tracker::wait_until_finished(double timeout_seconds) const {
  const double end = now() + timeout_seconds;
  while (now() < end) {
    if (finished_.load()) return true;
    const State s = states_.state();
    if (s == State::Idle || s == State::Error) return false;
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
  return finished_.load();
}

TimeZero Tracker::time_zero() const {
  TimeZero z;
  {
    std::lock_guard lock(data_mutex_);
    z = time_zero_;
  }
  // A recording played again has its own time 0, with the time of day it had: the arrival times of its sets are the recorded
  // session's, not this program's. Else the time of day at set time 0 is the engine's clock there, by the fit.
  {
    std::lock_guard lock(profile_mutex_);
    if (playback_ && playback_->kind == kRecordingSource && playback_->session) {
      const Json& side = playback_->session->sidecar;
      if (side.contains("time_zero") && side["time_zero"].is_string()) z.wall = side["time_zero"].get<std::string>();
    }
  }
  // With the cameras' clocks mapped onto the engine's (D560), set time 0 is a moment of the engine's clock, exactly.
  if (z.wall.empty() && std::isfinite(z.host)) z.wall = wall_clock_text(z.host);
  if (z.wall.empty() && clock_fit_.line().known) z.wall = wall_clock_text(clock_fit_.host_of(0.0));
  if (clocks_mapped_.load(std::memory_order_relaxed)) {
    for (std::size_t k = 0; k < z.map.size(); ++k) {
      const CameraClockMap::Line l = clock_maps_[k].line();
      z.map[k] = {l.method, l.hw, l.host, l.rate};
    }
  }
  return z;
}

Json Tracker::clock_json() const {
  const ClockFit::Line l = clock_fit_.line();
  return l.known ? Json{{"offset", l.offset}, {"rate", l.rate}} : Json(nullptr);
}

SampleRef Tracker::latest_sample() const {
  std::lock_guard lock(data_mutex_);
  return latest_;
}

// The rows of the history from `lo` on, evenly thinned to at most `max_points` (data_mutex_ held).
Traces Tracker::traces_from(std::size_t lo, std::size_t max_points, std::size_t hi) const {
  Traces out;
  out.names = trace_columns();
  const std::size_t channels = std::min<std::size_t>(out.names.size(), kTraceChannels);
  out.names.resize(channels);
  out.columns.resize(channels);
  hi = std::min(hi, history_.size());
  lo = std::min(lo, hi);
  const std::size_t n = hi - lo;
  const std::size_t stride = max_points > 0 ? std::max<std::size_t>(1, n / max_points) : 1;
  out.stride = stride;
  out.frame_number.reserve(n / stride + 1);
  out.time.reserve(n / stride + 1);
  out.file_t.reserve(n / stride + 1);
  out.position.reserve(n / stride + 1);
  for (auto& c : out.columns) c.reserve(n / stride + 1);
  for (std::size_t i = lo; i < hi; i += stride) {
    const TraceRow& r = history_[i];
    out.time.push_back(r.time);
    out.frame_number.push_back(r.number);
    out.file_t.push_back(r.file_t);
    out.position.push_back(r.position);
    for (std::size_t k = 0; k < channels; ++k) out.columns[k].push_back(r.v[k]);
  }
  return out;
}

Traces Tracker::trace_last(double seconds, std::size_t max_points) const {
  std::lock_guard lock(data_mutex_);
  return traces_from(first_row_of_last([&](std::size_t i) { return history_[i].time; }, history_.size(), seconds), max_points);
}

Traces Tracker::trace_between(double from, double until, std::size_t max_points) const {
  std::lock_guard lock(data_mutex_);
  const auto [lo, hi] = rows_between([&](std::size_t i) { return history_[i].time; }, history_.size(), from, until);
  return traces_from(lo, max_points, hi);
}

Traces Tracker::trace_since(double since, std::size_t max_points) const {
  std::lock_guard lock(data_mutex_);
  // A `since` beyond the newest row is a run that started again (set numbers count from its start): all the rows. Else find the first
  // row after it, then copy evenly thinned rows: short work under the lock.
  if (!history_.empty() && since > static_cast<double>(history_.back().number)) since = -1e300;
  std::size_t lo = 0;
  std::size_t hi = history_.size();
  while (lo < hi) {  // first row with number > since
    const std::size_t mid = lo + (hi - lo) / 2;
    if (static_cast<double>(history_[mid].number) <= since) lo = mid + 1;
    else hi = mid;
  }
  return traces_from(lo, max_points);
}

std::vector<FrameRef> Tracker::latest_frames() const {
  std::lock_guard lock(data_mutex_);
  return latest_frames_;
}

std::shared_ptr<const DebugImage> Tracker::debug_image(int view, const std::string& step, const std::string& id) {
  const auto snap = settings_.snapshot();
  const int at = settings_.index_of(std::string(kDebugMode));
  if (at < 0 || !std::get<bool>(snap->value(at))) return nullptr;  // debug mode is off: nothing is made
  std::shared_ptr<DebugImages> board;
  {
    std::lock_guard lock(debug_mutex_);
    board = debug_images_;
  }
  return board ? board->look(view, step, id) : nullptr;
}

Display Tracker::latest_display() const {
  std::lock_guard lock(data_mutex_);
  Display d;
  d.sample = latest_;
  if (latest_) d.frames.assign(published_frames_.begin(), published_frames_.begin() + published_frames_count_);
  return d;
}

std::vector<Event> Tracker::recent_events() const {
  std::lock_guard lock(data_mutex_);
  return {events_.begin(), events_.end()};
}

int Tracker::on_sample(std::function<void(const SampleRef&)> callback) {
  std::unique_lock lock(listeners_mutex_);
  const int id = next_listener_id_++;
  callbacks_[id] = std::move(callback);
  return id;
}

int Tracker::on_sample(std::function<void(const SampleRef&)> callback, std::vector<std::string> outputs) {
  // While tracking, its place at once: the layout of this run says which steps it waits for.
  const std::uint64_t mask = ahead_running_.load() ? ahead_mask(outputs) & ahead_.all() : 0;
  std::unique_lock lock(listeners_mutex_);
  const int id = next_listener_id_++;
  LateListener l{std::move(callback), std::move(outputs), 0};
  if (mask != 0) {
    l.consumer = ahead_.add(mask, l.callback);
  } else {
    callbacks_[id] = l.callback;
  }
  late_listeners_[id] = std::move(l);
  return id;
}

void Tracker::remove_sample_listener(int id) {
  std::unique_lock lock(listeners_mutex_);  // waits for calls in progress
  callbacks_.erase(id);
  if (const auto it = late_listeners_.find(id); it != late_listeners_.end()) {
    if (it->second.consumer != 0) ahead_.remove(it->second.consumer);  // waits for a call in progress
    late_listeners_.erase(it);
  }
}

void Tracker::plan_ahead_consumers() {
  // Tracking starts (no thread runs yet): the consumers that wait for steps that read ahead, by the
  // outputs they read (PLUGINS-SPEC 3.10, 23.3). The others get each sample when it's published.
  const bool ahead = ahead_running_.load();
  const std::uint64_t all = ahead_.all();
  if (analysis_consumer_ != 0) ahead_.remove(analysis_consumer_);
  if (trace_consumer_ != 0) ahead_.remove(trace_consumer_);
  analysis_consumer_ = trace_consumer_ = 0;
  analysis_late_ = false;
  if (ahead) {
    // The analysis steps: the steps whose outputs any of them reads.
    std::uint64_t mask = 0;
    {
      std::lock_guard lock(profile_mutex_);
      if (layout_) {
        for (std::size_t p = 0; p < declarations_.size(); ++p) {
          if (!declarations_[p].analysis) continue;
          for (std::size_t i = 0; i < declarations_[p].inputs.size(); ++i) {
            const SampleLayout::Entry* e = layout_->input_entry(static_cast<int>(p), static_cast<int>(i));
            if (e && e->ahead >= 0) mask |= std::uint64_t{1} << static_cast<unsigned>(e->ahead);
          }
        }
      }
    }
    mask &= all;
    if (mask != 0) {
      analysis_late_ = true;
      analysis_consumer_ = ahead_.add(mask, [this](const SampleRef& s) {
        if (analysis_.empty() && !procedure_active_.load(std::memory_order_relaxed)) return;
        SampleRef shared = s;
        const bool queued = pacing_ == Pacing::RealTime ? analysis_queue_->try_push(std::move(shared))
                                                        : analysis_queue_->push(std::move(shared));
        if (!queued) analysis_dropped_.fetch_add(1, std::memory_order_relaxed);
      });
    }
    // The traces (the Monitor's plots): their channels from steps that read ahead, filled in late.
    trace_consumer_ = ahead_.add(all, [this](const SampleRef& s) { fill_late_traces(*s); });
  }
  // The listeners that said what they read.
  std::vector<std::pair<int, std::vector<std::string>>> listeners;
  {
    std::shared_lock lock(listeners_mutex_);
    for (const auto& [id, l] : late_listeners_) listeners.emplace_back(id, l.outputs);
  }
  std::vector<std::pair<int, std::uint64_t>> masks;
  for (const auto& [id, outputs] : listeners) masks.emplace_back(id, ahead ? ahead_mask(outputs) & all : 0);
  std::unique_lock lock(listeners_mutex_);
  for (const auto& [id, mask] : masks) {
    const auto it = late_listeners_.find(id);
    if (it == late_listeners_.end()) continue;
    LateListener& l = it->second;
    if (l.consumer != 0) ahead_.remove(l.consumer);
    l.consumer = 0;
    callbacks_.erase(id);
    if (mask != 0) {
      l.consumer = ahead_.add(mask, l.callback);
    } else {
      callbacks_[id] = l.callback;
    }
  }
}

void Tracker::fill_late_traces(const SampleBlock& b) {
  std::shared_ptr<TracePlan> plan;
  {
    std::lock_guard lock(trace_plan_mutex_);
    plan = trace_plan_;
  }
  if (!plan || !plan->table || plan->layout != b.layout_ptr() || plan->late.empty()) return;
  plan->late_scratch.resize(plan->table->columns().size());  // sized once: no allocation after
  plan->table->numbers(b, plan->late_scratch.data());
  const std::uint64_t n = b.info.sequence;
  // Its row, by its frame set (PLUGINS-SPEC 23.4): near the newest, a delay back.
  std::lock_guard lock(data_mutex_);
  for (std::size_t r = history_.size(); r-- > 0;) {
    TraceRow& row = history_[r];
    if (row.number < n) break;
    if (row.number != n) continue;
    for (const int k : plan->late) {
      const int src = plan->source[static_cast<std::size_t>(k)];
      row.v[static_cast<std::size_t>(k)] = static_cast<float>(plan->late_scratch[static_cast<std::size_t>(src)]);
    }
    break;
  }
}

void Tracker::finish_late_recording() {
  int consumer = 0;
  {
    std::lock_guard lock(recorder_mutex_);
    consumer = recorder_consumer_;
  }
  if (consumer == 0 || !ahead_running_.load()) return;
  // Every sample handed to the steps that read ahead before now reaches the recording: those
  // steps get there as the next frames come, a delay later.
  const std::uint64_t wanted = ahead_pushed_.load();
  double longest = 0.0;
  for (const auto& st : ahead_.steps()) longest = std::max(longest, st.delay);
  auto wait = [&](double seconds) {
    const double end = now() + seconds;
    while (ahead_.delivered() < wanted && now() < end) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    return ahead_.delivered() >= wanted;
  };
  if (wait(2 * longest + 0.25)) return;
  // No more frames come (playback paused): finish them with what there is, the windows cut short.
  if (ahead_queue_ && ahead_queue_->push(SampleRef{})) wait(2.0);
}

int Tracker::on_event(std::function<void(const Event&)> callback) {
  std::unique_lock lock(listeners_mutex_);
  const int id = next_listener_id_++;
  event_callbacks_[id] = std::move(callback);
  return id;
}

void Tracker::remove_event_listener(int id) {
  std::unique_lock lock(listeners_mutex_);  // waits for calls in progress
  event_callbacks_.erase(id);
}

int Tracker::on_change(std::function<void(const std::vector<std::string>&)> callback) {
  std::unique_lock lock(listeners_mutex_);
  const int id = next_listener_id_++;
  change_callbacks_[id] = std::move(callback);
  return id;
}

void Tracker::remove_change_listener(int id) {
  std::unique_lock lock(listeners_mutex_);  // waits for calls in progress
  change_callbacks_.erase(id);
}

void Tracker::changed(const std::vector<std::string>& topics) {
  std::shared_lock lock(listeners_mutex_);
  for (const auto& [id, cb] : change_callbacks_) cb(topics);
}

TrackerStats Tracker::stats() const {
  // What plays in place of the cameras (before the source's lock: never both at once).
  std::string playback_kind, playback_name, playback_title;
  {
    std::lock_guard lock(profile_mutex_);
    if (playback_) {
      playback_kind = playback_->kind;
      playback_title = playback_->title;
      if (playback_->session) {
        playback_name = playback_->session->name;
      } else {
        for (const auto& f : playback_->files) playback_name += (playback_name.empty() ? "" : ", ") + fs::path(f).filename().string();
      }
    }
  }
  std::shared_lock source_lock(source_mutex_);
  TrackerStats st;
  st.state = states_.state();
  st.error = st.state == State::Error ? states_.last_error() : std::string();
  st.source = source_ ? source_->id() : "";
  st.playback = std::move(playback_kind);
  st.playback_name = std::move(playback_name);
  st.playback_title = std::move(playback_title);
  st.reprocessing = reprocessing_.load();
  st.teaching = teaching_.load();
  st.playback_calibrated = calibrated_on_file_.load();
  const int n = source_ ? static_cast<int>(camera_infos().size()) : 0;
  const bool live = n > 0 && running_.load() && !source_->capabilities().seekable;  // as watch_loop
  const double t_now = now();
  if (live) st.no_frames_hint = source_->when_no_frames();
  for (int c = 0; c < n; ++c) {
    st.grabbed.push_back(grabbed_[static_cast<std::size_t>(c)].load());
    st.camera_gaps.push_back(gaps_[static_cast<std::size_t>(c)].load());
    st.no_frames_s.push_back(live ? std::max(0.0, t_now - last_frame_at_[static_cast<std::size_t>(c)].load()) : 0.0);
    st.lost_no_free_frame.push_back(lost_no_free_frame_[static_cast<std::size_t>(c)].load());
  }
  st.lost_recording_behind = lost_recording_behind_.load();
  {
    const DropTotals d = drop_totals();
    st.frames_lost = {d.camera, d.recording_behind, d.no_free_frame, d.unpaired, d.camera_incomplete, d.camera_no_buffer, d.camera_dropped, d.camera_overflow};
  }
  st.finished = finished_.load();
  st.pool_exhausted = pool_exhausted_.load();
  st.framesets = framesets_.load();
  st.unpaired = unpaired_.load();
  st.live_processed = live_processed_.load();
  st.live_skipped = live_skipped_.load();
  st.analysis_dropped = analysis_dropped_.load();
  st.ahead_dropped = ahead_dropped_.load();
  // The rates: the counts now against those of about a second ago (the samples kept from earlier calls). Counts that went back
  // are a new run's: forget the old ones.
  st.camera_rate.assign(static_cast<std::size_t>(n), 0.0);
  st.camera_arrival_rate.assign(static_cast<std::size_t>(n), 0.0);
  {
    RateSample cur;
    cur.time = t_now;
    cur.framesets = st.framesets;
    for (int c = 0; c < n; ++c) cur.grabbed[static_cast<std::size_t>(c)] = st.grabbed[static_cast<std::size_t>(c)];
    {
      std::lock_guard marks(camera_marks_mutex_);
      cur.marks = camera_marks_;
    }
    std::lock_guard lock(rate_mutex_);
    auto& q = rate_samples_;
    bool went_back = !running_.load() || (!q.empty() && cur.framesets < q.back().framesets);
    for (int c = 0; c < n && !q.empty(); ++c) went_back = went_back || cur.grabbed[static_cast<std::size_t>(c)] < q.back().grabbed[static_cast<std::size_t>(c)];
    if (went_back) q.clear();
    if (running_.load()) q.push_back(cur);
    while (q.size() > 2 && q[1].time <= t_now - 1.0) q.pop_front();
    while (q.size() > 4096) q.pop_front();  // called very often: a second's worth is plenty
    if (q.size() >= 2 && t_now - q.front().time >= 0.25) {
      const double dt = t_now - q.front().time;
      st.frameset_rate = static_cast<double>(cur.framesets - q.front().framesets) / dt;
      for (int c = 0; c < n; ++c) {
        const auto i = static_cast<std::size_t>(c);
        st.camera_arrival_rate[i] = static_cast<double>(cur.grabbed[i] - q.front().grabbed[i]) / dt;
        // The camera's own rate: frames it numbered over the time its own clock says passed. Gaps count (a lost frame was
        // still taken); a restarted numbering or a clock that didn't move falls back on the arrivals.
        const CameraClockMark& a = q.front().marks[i];
        const CameraClockMark& b = cur.marks[i];
        const double hw_dt = b.hw_time - a.hw_time;
        st.camera_rate[i] = a.any && b.any && b.number > a.number && hw_dt > 0
                                ? static_cast<double>(b.number - a.number) / hw_dt
                                : st.camera_arrival_rate[i];
      }
    }
  }
  {
    std::lock_guard lock(pool_mutex_);
    if (pool_) {
      st.pool_in_use = pool_->in_use();
      st.pool_capacity = pool_->capacity();
      st.pool_format = pool_->format();
    }
  }
  if (source_ && source_->capabilities().seekable) {
    st.seekable = true;
    st.paused = source_->paused();
    st.position = source_->position();
    st.frame_count = source_->frame_count();
  }
  std::vector<double> lat;
  std::vector<double> pt;
  {
    std::lock_guard lock(data_mutex_);  // copy only; compute after releasing it
    lat.resize(latencies_.size());
    for (std::size_t i = 0; i < lat.size(); ++i) lat[i] = latencies_[i];
    pt.resize(process_times_.size());
    for (std::size_t i = 0; i < pt.size(); ++i) pt[i] = process_times_[i];
    if (!history_.empty()) {
      const double t_end = history_.back().time;
      std::size_t k = 0;
      while (k < history_.size() && history_[history_.size() - 1 - k].time > t_end - 1.0) ++k;
      st.live_rate = static_cast<double>(k);
    }
  }
  st.latency.count = lat.size();
  if (!lat.empty()) {
    st.latency.max = *std::max_element(lat.begin(), lat.end());
    st.latency.median = percentile(lat, 0.5);
    st.latency.p99 = percentile(lat, 0.99);
    st.latency.p999 = percentile(lat, 0.999);
  }
  st.process_time_median = percentile(pt, 0.5);
  if (!source_ || camera_infos().empty()) return st;
  {
    std::lock_guard lock(recorder_mutex_);
    if (recorder_) {
      st.recording = true;
      st.recording_folder = recorder_->folder().string();
      st.recording_started = recording_started_;
      st.recorder = recorder_->stats();
    }
  }
  if (st.recording) {
    st.disk_free_bytes = disk_free_.load();
    st.recording_bytes_per_second = disk_rate_.load();
    if (!std::isnan(st.disk_free_bytes) && st.recording_bytes_per_second > 0) {
      const auto snap = settings_.snapshot();
      const double keep = kBytesPerMB * static_cast<double>(std::get<std::int64_t>(snap->value(settings_.index_of("recording.keep_free_mb"))));
      const double limit = std::max(keep, kDiskReserveSeconds * st.recording_bytes_per_second);
      st.disk_seconds_left = std::max(0.0, st.disk_free_bytes - limit) / st.recording_bytes_per_second;
    }
  }
  return st;
}

State state_from_string(const std::string& name) {
  for (int i = 0; i < kStateCount; ++i) {
    if (name == to_string(static_cast<State>(i))) return static_cast<State>(i);
  }
  return State::Idle;
}

TrackerStats stats_from_json(const Json& j) {
  auto num = [&](const Json& o, const char* key) {
    const auto it = o.find(key);
    return it != o.end() && it->is_number() ? it->get<double>() : kNaN;
  };
  TrackerStats s;
  if (!j.is_object()) return s;
  s.state = state_from_string(j.value("state", std::string("idle")));
  s.finished = j.value("finished", false);
  s.error = j.value("error", std::string());
  s.source = j.value("source", std::string());
  s.grabbed = j.value("grabbed", std::vector<std::uint64_t>{});
  s.camera_gaps = j.value("camera_gaps", std::vector<std::uint64_t>{});
  s.no_frames_s = j.value("no_frames_s", std::vector<double>{});
  s.no_frames_hint = j.value("no_frames_hint", std::string());
  s.lost_no_free_frame = j.value("lost_no_free_frame", std::vector<std::uint64_t>{});
  s.lost_recording_behind = j.value("lost_recording_behind", std::uint64_t{0});
  s.pool_exhausted = j.value("pool_exhausted", std::uint64_t{0});
  s.framesets = j.value("framesets", std::uint64_t{0});
  s.unpaired = j.value("unpaired", std::uint64_t{0});
  if (const auto it = j.find("frames_lost"); it != j.end() && it->is_object()) {
    s.frames_lost.camera = it->value("camera", std::uint64_t{0});
    s.frames_lost.recording_behind = it->value("recording_behind", std::uint64_t{0});
    s.frames_lost.no_free_frame = it->value("no_free_frame", std::uint64_t{0});
    s.frames_lost.unpaired = it->value("unpaired", std::uint64_t{0});
    s.frames_lost.camera_incomplete = it->value("camera_incomplete", std::uint64_t{0});
    s.frames_lost.camera_no_buffer = it->value("camera_no_buffer", std::uint64_t{0});
    s.frames_lost.camera_dropped = it->value("camera_dropped", std::uint64_t{0});
    s.frames_lost.camera_overflow = it->value("camera_overflow", std::uint64_t{0});
  }
  s.live_processed = j.value("live_processed", std::uint64_t{0});
  s.live_skipped = j.value("live_skipped", std::uint64_t{0});
  s.analysis_dropped = j.value("analysis_dropped", std::uint64_t{0});
  s.ahead_dropped = j.value("ahead_dropped", std::uint64_t{0});
  s.live_rate = j.value("live_rate_hz", 0.0);
  s.frameset_rate = j.value("frameset_rate_hz", 0.0);
  s.camera_rate = j.value("camera_rate_hz", std::vector<double>{});
  s.camera_arrival_rate = j.value("camera_arrival_rate_hz", std::vector<double>{});
  if (const auto l = j.find("latency_ms"); l != j.end() && l->is_object()) {
    s.latency.median = num(*l, "median") / 1000;
    s.latency.p99 = num(*l, "p99") / 1000;
    s.latency.p999 = num(*l, "p999") / 1000;
    s.latency.max = num(*l, "max") / 1000;
    s.latency.count = l->value("count", std::size_t{0});
  }
  s.process_time_median = num(j, "process_ms_median") / 1000;
  if (const auto p = j.find("pool"); p != j.end() && p->is_object()) {
    s.pool_in_use = p->value("in_use", std::size_t{0});
    s.pool_capacity = p->value("capacity", std::size_t{0});
    s.pool_format = p->value("format", std::string()) == to_string(PixelFormat::Yuv420) ? PixelFormat::Yuv420 : PixelFormat::Gray8;
  }
  s.recording = j.value("recording", false);
  s.recording_folder = j.value("recording_folder", std::string());
  s.recording_started = num(j, "recording_started");
  if (const auto r = j.find("recorder"); r != j.end() && r->is_object()) {
    s.recorder.framesets_queued = r->value("queued", std::uint64_t{0});
    s.recorder.framesets_written = r->value("written", std::uint64_t{0});
    s.recorder.framesets_dropped = r->value("dropped", std::uint64_t{0});
    s.recorder.samples_written = r->value("samples", std::uint64_t{0});
    s.recorder.events_written = r->value("events", std::uint64_t{0});
    s.recorder.data_dropped = r->value("data_dropped", std::uint64_t{0});
    s.recorder.raw_bytes = r->value("raw_bytes", std::uint64_t{0});
    s.recorder.stored_bytes = r->value("stored_bytes", std::uint64_t{0});
    s.recorder.queue_depth = r->value("queue_depth", std::size_t{0});
    s.recorder.queue_peak = r->value("queue_peak", std::size_t{0});
    s.recorder.queue_capacity = r->value("queue_capacity", std::size_t{0});
    s.recorder.video_failed = r->value("video_failed", false);
  }
  if (const auto d = j.find("disk"); d != j.end() && d->is_object()) {
    s.disk_free_bytes = num(*d, "free_bytes");
    s.recording_bytes_per_second = num(*d, "bytes_per_second");
    s.disk_seconds_left = num(*d, "seconds_left");
  }
  s.seekable = j.value("seekable", false);
  s.paused = j.value("paused", false);
  s.position = j.value("position", std::int64_t{0});
  s.frame_count = j.value("frame_count", std::int64_t{0});
  if (const auto pb = j.find("playback"); pb != j.end() && pb->is_object()) {
    s.playback = pb->value("kind", std::string());
    s.playback_title = pb->value("title", std::string());
    s.reprocessing = pb->value("reprocessing", false);
    s.teaching = pb->value("teaching", false);
    s.playback_calibrated = pb->value("calibrated_on_file", false);
    if (pb->contains("session")) {
      s.playback_name = pb->value("session", std::string());
    } else if (pb->contains("files") && (*pb)["files"].is_array()) {
      for (const auto& f : (*pb)["files"]) {
        if (f.is_string()) s.playback_name += (s.playback_name.empty() ? "" : ", ") + fs::path(f.get<std::string>()).filename().string();
      }
    }
  }
  return s;
}

Json Tracker::stats_json() const {
  const TrackerStats s = stats();
  return {
      {"state", to_string(s.state)},
      {"finished", s.finished},
      {"threads",
       [&] {
         Json t = Json::object();
         const int n = source_ ? static_cast<int>(camera_infos().size()) : 0;
         for (int c = 0; c < n; ++c) t["camera" + std::to_string(c)] = phase_name(static_cast<Phase>(phases_[static_cast<std::size_t>(c)].load()));
         t["sync"] = phase_name(static_cast<Phase>(phases_[kMaxCameras].load()));
         t["live"] = phase_name(static_cast<Phase>(phases_[kMaxCameras + 1].load()));
         t["helper"] = phase_name(static_cast<Phase>(phases_[kMaxCameras + 2].load()));
         t["analysis"] = phase_name(static_cast<Phase>(phases_[kMaxCameras + 3].load()));
         std::lock_guard lock(pool_mutex_);  // start() replaces the queues
         t["ingest_queue"] = ingest_ ? ingest_->size() : 0;
         t["live_queue"] = live_queue_ ? live_queue_->size() : 0;
         t["analysis_queue"] = analysis_queue_ ? analysis_queue_->size() : 0;
         return t;
       }()},
      {"error", s.error},
      {"source", s.source},
      {"grabbed", s.grabbed},
      {"camera_gaps", s.camera_gaps},
      {"no_frames_s", s.no_frames_s},
      {"no_frames_hint", s.no_frames_hint},
      {"lost_no_free_frame", s.lost_no_free_frame},
      {"lost_recording_behind", s.lost_recording_behind},
      {"pool_exhausted", s.pool_exhausted},
      {"framesets", s.framesets},
      {"unpaired", s.unpaired},
      {"frames_lost",
       {{"camera", s.frames_lost.camera},
        {"recording_behind", s.frames_lost.recording_behind},
        {"no_free_frame", s.frames_lost.no_free_frame},
        {"unpaired", s.frames_lost.unpaired},
        {"camera_incomplete", s.frames_lost.camera_incomplete},
        {"camera_no_buffer", s.frames_lost.camera_no_buffer},
        {"camera_dropped", s.frames_lost.camera_dropped},
        {"camera_overflow", s.frames_lost.camera_overflow}}},
      {"live_processed", s.live_processed},
      {"live_skipped", s.live_skipped},
      {"analysis_dropped", s.analysis_dropped},
      {"ahead_dropped", s.ahead_dropped},
      {"live_rate_hz", s.live_rate},
      {"frameset_rate_hz", s.frameset_rate},
      {"camera_rate_hz", s.camera_rate},
      {"camera_arrival_rate_hz", s.camera_arrival_rate},
      {"latency_ms",
       {{"median", s.latency.median * 1000},
        {"p99", s.latency.p99 * 1000},
        {"p999", s.latency.p999 * 1000},
        {"max", s.latency.max * 1000},
        {"count", s.latency.count}}},
      {"process_ms_median", s.process_time_median * 1000},
      {"pool", {{"in_use", s.pool_in_use}, {"capacity", s.pool_capacity}, {"format", to_string(s.pool_format)}}},
      {"recording", s.recording},
      {"recording_folder", s.recording_folder},
      // When the recording started, on the engine's clock (`now`): an interface that connects
      // during a recording shows how long it has run (ENGINE-SPEC 7.2).
      {"recording_started", std::isnan(s.recording_started) ? Json(nullptr) : Json(s.recording_started)},
      {"recorder",
       {{"queued", s.recorder.framesets_queued},
        {"written", s.recorder.framesets_written},
        {"dropped", s.recorder.framesets_dropped},
        {"samples", s.recorder.samples_written},
        {"events", s.recorder.events_written},
        {"data_dropped", s.recorder.data_dropped},
        {"raw_bytes", s.recorder.raw_bytes},
        {"stored_bytes", s.recorder.stored_bytes},
        {"queue_depth", s.recorder.queue_depth},
        {"queue_peak", s.recorder.queue_peak},
        {"queue_capacity", s.recorder.queue_capacity},
        {"video_failed", s.recorder.video_failed}}},
      // While recording: the recording's drive (null otherwise).
      {"disk",
       {{"free_bytes", std::isnan(s.disk_free_bytes) ? Json(nullptr) : Json(s.disk_free_bytes)},
        {"bytes_per_second", std::isnan(s.recording_bytes_per_second) ? Json(nullptr) : Json(s.recording_bytes_per_second)},
        {"seconds_left", std::isnan(s.disk_seconds_left) ? Json(nullptr) : Json(s.disk_seconds_left)}}},
      // Playback of files and recordings (the playback bar): position and frame_count in frames.
      {"seekable", s.seekable},
      {"paused", s.paused},
      {"position", s.position},
      {"frame_count", s.frame_count},
      // What plays in place of the cameras (SPEC 16): null, or its kind, files or folder, and
      // whether it's being reprocessed.
      {"playback", playback()},
      // The engine's clock, seconds (spec 17.1): what every time here and in samples and events is on.
      {"now", now()},
  };
}

namespace {
/// What a source object holds that its type does not (SourceInfo::object_keys), its `type` apart: one line for each such
/// key, saying what the object holds. A profile that has one loads and says so (docs/interfaces.md, rule 1: a reader
/// ignores what it does not know); source.set, where a person or a script just wrote it, refuses it.
std::vector<std::string> unknown_source_keys(const SourceInfo& info, const Json& spec) {
  std::vector<std::string> lines;
  if (!spec.is_object()) return lines;
  std::string holds;
  for (const auto& k : info.object_keys) holds += (holds.empty() ? "" : ", ") + ("\"" + k + "\"");
  for (const auto& [key, value] : spec.items()) {
    if (key == "type" || std::find(info.object_keys.begin(), info.object_keys.end(), key) != info.object_keys.end()) continue;
    lines.push_back((info.title.empty() ? info.id : info.title) + " (" + info.id + ") takes no \"" + key + "\": its source object holds its type" +
                    (holds.empty() ? " alone" : " and " + holds) + ", and what else it has are its settings (settings.set, under " +
                    settings_address(SourceInfo::kArea, info.id) + ")");
  }
  return lines;
}
}  // namespace

FrameSourcePtr Tracker::make_source(const Json& spec, int cameras) const {
  const std::string type = spec.value("type", kDefaultSource);
  const auto info = SourceRegistry::instance().find(type);  // the core's, or a plugin's that is on (PLUGINS-SPEC 17)
  if (!info) {
    if (const auto reader = FileReaderRegistry::instance().find(type)) {
      throw CommandError(reader->title + " (" + type + ") is a file a plugin reads: open one with playback.open");
    }
    throw CommandError("unknown source type \"" + type + "\"" + not_loaded_hint(type));
  }
  const std::string named = (info->title.empty() ? info->id : info->title) + " (" + type + ")";
  if (!info->create) throw CommandError(named + " is made by its own tool, not from a profile");
  // The rig's count must be one the type can have (PLUGINS-SPEC 8.15), before a profile changes anything.
  if (cameras != 0 && (cameras < info->min_cameras || cameras > info->max_cameras)) {
    const std::string title = info->title.empty() ? info->id : info->title;
    const std::string limit = info->min_cameras == info->max_cameras ? "exactly " + std::to_string(info->max_cameras)
                              : cameras > info->max_cameras         ? "at most " + std::to_string(info->max_cameras)
                                                                    : "at least " + std::to_string(info->min_cameras);
    throw CommandError(title + " has " + limit + (info->max_cameras == 1 ? " camera" : " cameras") + ", not " + std::to_string(cameras) +
                       ": the rig's cameras (rig.cameras) are the profile's");
  }
  FrameSourcePtr source = SourceRegistry::instance().create(type, spec, cameras);  // told its ID
  // Where its settings are (PLUGINS-SPEC 25.7), while nothing has changed yet: a profile that names it leaves the setup as it was.
  try {
    check_source_settings(*source);
  } catch (const NameRefused& e) {
    throw CommandError(e.what());
  }
  return source;
}

std::vector<std::string> Tracker::plugin_uses(const std::string& plugin) const {
  std::vector<std::string> out;
  if (plugin.empty() || plugin == "core") return out;
  std::string type;
  {
    std::lock_guard lock(profile_mutex_);
    type = source_spec_.value("type", "");
  }
  if (!type.empty() && plugin_giving(type) == plugin) out.push_back("the source (" + type + ")");
  const Json lists = step_lists();
  for (const auto& [key, list] : lists.items()) {
    for (const auto& step : steps_of(list, StepGroup::Eye)) {
      if (plugin_giving(step.component) == plugin) out.push_back(step.id);
    }
  }
  return out;
}

Json Tracker::set_plugin(const std::string& name, bool on) {
  {
    std::lock_guard lifecycle(lifecycle_mutex_);
    const State s = states_.state();
    if (s != State::Idle && s != State::Error) throw CommandError("stop tracking before turning a plugin on or off");
    if (!on) {
      if (const auto uses = plugin_uses(name); !uses.empty()) {
        std::string list;
        for (const auto& u : uses) list += (list.empty() ? "" : ", ") + u;
        throw CommandError(plugin_title(name) + " can't be turned off: the profile uses it (" + list + ")");
      }
    }
    try {
      set_plugin_on(name, on);
    } catch (const std::invalid_argument& e) {
      throw CommandError(e.what());
    }
  }
  add_event("core", "plugin " + name + (on ? " on" : " off"));
  // A step of the profile that was waiting for it runs now, with the settings the profile gave it.
  if (on && !missing_steps().empty()) set_steps(step_lists());
  changed({"plugins.on"});
  for (auto& m : plugin_modules_json()) {
    if (m.value("name", "") == name) {
      m["in_use"] = plugin_uses(name);
      return m;
    }
  }
  return Json::object();
}

void Tracker::set_source_spec(Json spec) {
  std::lock_guard lock(profile_mutex_);
  source_spec_ = std::move(spec);
}

namespace {
// Machine settings: where things are on this computer. Profiles neither set nor reset them. The rig
// is the profile's (PLUGINS-SPEC 8.9, 8.15): it resets with the rest.
bool is_machine_setting(const std::string& path) {
  return path == "recording.folder" || path == "profiles.folder" || path == kDebugMode;
}

}  // namespace

std::vector<ProfileInfo> Tracker::profiles() const {
  std::vector<ProfileInfo> out;
  {
    // While a recording is open, its own stages and settings are a profile too (SPEC 16.2).
    std::lock_guard lock(profile_mutex_);
    if (playback_ && playback_->kind == kRecordingSource && playback_->session) {
      // Listed even when it needs a plugin that's off: reprocessing as recorded says which.
      out.push_back({kAsRecordedProfile, "The steps and settings \"" + playback_->session->name + "\" was recorded with.",
                     true, {}, plugins_off_for(as_recorded_profile(*playback_->session, source_spec_))});
    }
  }
  // A built-in profile that uses a plugin that's off is listed with what it needs, as a user's is (PLUGINS-SPEC 21.4, D584).
  // The profiles of an off plugin are not here at all: its module isn't loaded, or they were taken out with it.
  for (const auto& p : built_in_profiles()) {
    const std::string name = p["name"];
    out.push_back({name, p.value("description", ""), true, {}, plugins_off_for(p), ProfileRegistry::instance().plugin_of(name),
                   p.value("video_only", false)});
  }
  const auto snap = settings_.snapshot();
  const fs::path folder = std::get<std::string>(snap->value(settings_.index_of("profiles.folder")));
  std::error_code ec;
  if (fs::is_directory(folder, ec)) {
    std::vector<ProfileInfo> user;
    for (const auto& entry : fs::directory_iterator(folder, ec)) {
      if (entry.path().extension() != ".json") continue;
      std::ifstream in(entry.path());
      const Json j = Json::parse(in, nullptr, false);
      if (!j.is_object() || !validate_profile(j).empty()) continue;
      user.push_back({j["name"], j.value("description", ""), false, entry.path(), plugins_off_for(j), {}, j.value("video_only", false)});
    }
    std::sort(user.begin(), user.end(), [](const auto& a, const auto& b) { return a.name < b.name; });
    out.insert(out.end(), user.begin(), user.end());
  }
  return out;
}

std::vector<std::string> Tracker::load_profile(const std::string& name) {
  std::lock_guard lifecycle(lifecycle_mutex_);
  const State s = states_.state();
  if (s != State::Idle && s != State::Error) throw CommandError("stop tracking before loading a profile");
  Json profile;
  // While a file plays, the profile's source is kept for when it closes (SPEC 16).
  std::optional<PlaybackState> playing;
  {
    std::lock_guard lock(profile_mutex_);
    playing = playback_;
    if (name == kAsRecordedProfile && playing && playing->kind == kRecordingSource && playing->session) {
      profile = as_recorded_profile(*playing->session, source_spec_);
    }
  }
  for (const auto& p : built_in_profiles()) {
    if (p["name"] == name) profile = p;
  }
  fs::path profile_file;  // a user's profile's file; none for a built-in one
  if (profile.is_null()) {
    for (const auto& info : profiles()) {
      if (!info.built_in && info.name == name) {
        std::ifstream in(info.file);
        profile = Json::parse(in, nullptr, false);
        profile_file = info.file;
      }
    }
  }
  if (profile.is_null()) throw CommandError("no profile named \"" + name + "\"");
  return load_profile_content(profile, name, profile_file);
}

std::vector<std::string> Tracker::load_profile_content(const Json& profile, const std::string& name, const fs::path& profile_file) {
  std::lock_guard lifecycle(lifecycle_mutex_);
  std::optional<PlaybackState> playing;  // while a file plays, the profile's source is kept for when it closes (SPEC 16)
  {
    std::lock_guard lock(profile_mutex_);
    playing = playback_;
  }
  if (auto problems = validate_profile(profile); !problems.empty()) throw CommandError("invalid profile: " + problems[0]);

  // Build what can fail first, so a bad profile leaves the current setup untouched.
  const Json spec = profile.value("source", Json{{"type", kDefaultSource}});
  // How many cameras: the profile's rig.cameras, else its type's own, never what the settings say now (PLUGINS-SPEC 8.15).
  int count = 0;
  if (const Json given = profile.value("settings", Json::object()); given.is_object() && given.contains(kRigCameras)) {
    const Json& n = given[kRigCameras];
    if (!n.is_number_integer() || n.get<int>() < 1 || n.get<int>() > kMaxCameras) {
      throw CommandError("profile \"" + name + "\": rig.cameras is a whole number of cameras, 1 to " + std::to_string(kMaxCameras));
    }
    count = n.get<int>();
  }
  FrameSourcePtr source = make_source(spec, count);
  if (playing && playing->kind == kVideoSource && source->cameras().size() != playing->files.size()) {
    throw CommandError("close the videos first: " + std::to_string(playing->files.size()) + " videos replace the cameras, and \"" +
                       name + "\" has " + std::to_string(source->cameras().size()) + " cameras");
  }
  // Its steps (PLUGINS-SPEC 18): the pipeline's two lists, the calibration and the analysis.
  const Json pipeline = profile.value("pipeline", Json{{"eye", {"oi.pupil_approx.blob", "oi.glints.blob", "oi.pupil.centroid"}}});
  if (!pipeline.is_object()) throw CommandError("profile \"" + name + "\": its pipeline is {\"frameset\": [steps], \"eye\": [steps]}");
  for (const auto& [key, list] : pipeline.items()) {
    if (key != "frameset" && key != "eye") {
      throw CommandError("profile \"" + name + "\": its pipeline names a slot (\"" + key +
                         "\"); steps are listed now: {\"eye\": [...]} (PLUGINS-SPEC 18)");
    }
  }
  Json steps = {{"frameset", pipeline.value("frameset", Json::array())}, {"eye", pipeline.value("eye", Json::array())}};
  if (profile.contains("calibration")) steps["calibration"] = profile["calibration"];
  // A profile that names no analysis runs the default: the analysis that says it runs by default, of the plugins that are on.
  steps["analysis"] = profile.contains("analysis") ? profile["analysis"] : default_analysis();
  // A step whose component isn't here loads, kept in its place, and the profile doesn't start until
  // it's removed or replaced (the PI, 2026-11-17: open it, to change it).
  {
    std::lock_guard lock(profile_mutex_);
    missing_values_ = Json::object();
  }
  set_steps(steps, true);
  if (!playing) use_source(std::move(source));  // else the file keeps playing; its cameras come back on close
  set_source_spec(spec);
  {
    // What a recording keeps; everything when the profile doesn't say.
    std::vector<std::string> outputs{"*"};
    if (profile.contains("record") && profile["record"].contains("outputs") && profile["record"]["outputs"].is_array()) {
      outputs.clear();
      for (const auto& o : profile["record"]["outputs"]) {
        if (o.is_string()) outputs.push_back(o.get<std::string>());
      }
    }
    std::lock_guard lock(profile_mutex_);
    record_outputs_ = outputs;
  }
  // Models belong to the subject and the setup: a new profile starts uncalibrated. A recording
  // keeps its own models while it plays; the profile's set aside are what's cleared.
  if (playing && playing->kind == kRecordingSource) {
    std::lock_guard lock(profile_mutex_);
    if (playback_) playback_->aside_models = {};
  } else {
    models_.clear_all();
  }
  // The camera views and eye regions of the file playing stay (SPEC 16.1, 16.2).
  Json playing_values = Json::object();  // what the file owns of them: the rest is the profile's, and is the new one's
  if (playing) {
    const Json now = describes_source_values();  // held: items() of a temporary would dangle in the loop
    for (const auto& [path, value] : now.items()) {
      if (playing->owns(path)) playing_values[path] = value;
    }
  }
  // Layers (spec 13.2): the declared defaults, then the profile (the rig is the profile's too: PLUGINS-SPEC 8.15).
  settings_.reset_to_defaults(is_machine_setting);
  Json values = profile.value("settings", Json::object());
  for (auto it = values.begin(); it != values.end();) {
    if (is_machine_setting(it.key())) it = values.erase(it);
    else ++it;
  }
  // The settings of steps whose components aren't here: nothing declares them, so they're kept as the
  // profile has them, saved with it, and applied if the component comes.
  {
    const auto missing = missing_steps();
    Json kept = Json::object();
    for (auto it = values.begin(); it != values.end();) {
      const bool theirs = std::any_of(missing.begin(), missing.end(), [&](const MissingStep& m) {
        return it.key().rfind(step_prefix(m.group, m.spec.id), 0) == 0;
      });
      if (theirs) {
        kept[it.key()] = *it;
        it = values.erase(it);
      } else {
        ++it;
      }
    }
    std::lock_guard lock(profile_mutex_);
    missing_values_ = std::move(kept);
  }
  // An eye's other views' own settings (".left_2"…) exist once the profile's settings have made the cameras and the views: each
  // is loaded after them. The rig's cameras, and what each sees, are declared for every camera: they load with the rest.
  Json first = Json::object(), views_own = Json::object();
  for (const auto& [path, v] : values.items()) {
    if (Settings::is_other_view_path(path)) views_own[path] = v;
    else first[path] = v;
  }
  auto problems = settings_.load_json(first, ChangeOrigin::Profile);
  // A key of its source object that the source's type does not hold: the profile loads, the key is kept as it was given
  // and does nothing, and the profile says so (docs/interfaces.md, rule 1).
  if (const auto info = SourceRegistry::instance().find(spec.value("type", kDefaultSource))) {
    for (const auto& line : unknown_source_keys(*info, spec)) problems.push_back("its source: " + line + "; ignored");
  }
  // A profile that gives no count has its type's own: what the source it made has (a file playing brings its own, set above).
  if (!playing && !values.contains(kRigCameras)) {
    (void)settings_.set(kRigCameras, static_cast<std::int64_t>(camera_infos().size()), ChangeOrigin::Code);
  }
  sync_mounting();
  if (playing) {
    // The profile's own camera views and eye regions wait for the file to close. As recorded is
    // processing only: the cameras' set aside stay as they were.
    Json aside = Json::object();
    for (const auto& [path, value] : values.items()) {
      if (describes_source(path)) aside[path] = value;
    }
    apply_values(playing_values);
    std::lock_guard lock(profile_mutex_);
    if (playback_ && name != kAsRecordedProfile) playback_->aside = std::move(aside);
  }
  // The steps again, now that the profile's settings are in: the views follow them (a rig's
  // cameras, what each sees), each view with its own steps, and the samples laid out for them.
  build_pipelines();
  for (auto& problem : settings_.load_json(views_own, ChangeOrigin::Profile)) problems.push_back(std::move(problem));
  const std::vector<std::string> panels_default = default_panels(produced_outputs());  // chosen once, from what the steps produce (D589)
  {
    std::lock_guard lock(profile_mutex_);
    current_profile_ = name;
    current_description_ = profile.value("description", std::string());
    video_only_ = profile.value("video_only", false);  // the profile's own: loading another leaves it (D617)
    profile_settings_ = values;
    monitor_panels_ = panels_default;
    monitor_panels_chosen_ = true;
    if (profile.contains("monitor") && profile["monitor"].contains("panels")) {
      monitor_panels_ = profile["monitor"]["panels"].get<std::vector<std::string>>();
    }
    monitor_axes_ = profile.contains("monitor") ? profile["monitor"].value("axes", Json::object()) : Json::object();
  }
  {
    Json content = profile_content();
    std::lock_guard lock(profile_mutex_);
    profile_baseline_ = std::move(content);
  }
  plan_traces();  // its panels
  add_event("core", "profile loaded: " + name);
  // Its calibration (PLUGINS-SPEC 8.7), once the models are cleared and its steps are in: its
  // files in order (an eye model before a torsion reference read through it). A relative path is
  // next to the profile's file, or for a built-in profile next to its source's video files.
  // Missing or made with other steps: the profile loads, and says so.
  if (profile.contains("calibration_files") && !(playing && playing->kind == kRecordingSource)) {
    fs::path base;
    if (!profile_file.empty()) {
      base = profile_file.parent_path();
    } else if (spec.value("type", "") == "oi.cameras.samples") {
      const auto videos = find_sample_videos();
      if (!videos.empty()) base = fs::path(videos.front()).parent_path();
    } else if (spec.contains("files") && spec["files"].is_array() && !spec["files"].empty()) {
      base = fs::path(spec["files"][0].get<std::string>()).parent_path();
    }
    for (const auto& name : profile["calibration_files"]) {
      fs::path file = name.get<std::string>();
      if (file.is_relative()) file = base / file;
      std::error_code ec;
      if (!fs::is_regular_file(file, ec)) {
        problems.push_back("its calibration file isn't there: " + file.string());
        continue;
      }
      try {
        (void)load_calibration(file.string());  // other steps that fed it are noted in the log, not a problem
      } catch (const CommandError& e) {
        problems.push_back(std::string("its calibration didn't load: ") + e.what());
      }
    }
  }
  changed({"profile", "steps", "source", "recording", "calibration"});
  return problems;
}

std::string Tracker::save_profile(const std::string& name, const std::string& description) {
  for (const auto& p : built_in_profiles()) {
    if (p["name"] == name) throw CommandError("\"" + name + "\" is a built-in profile: choose another name");
  }
  if (name == kAsRecordedProfile) throw CommandError("\"" + name + "\" is a recording's own profile: choose another name");
  const std::string file_name = profile_file_name(name);
  if (file_name.empty()) throw CommandError("a profile name can't be empty or contain / \\ or :");
  const auto snap = settings_.snapshot();
  const fs::path folder = std::get<std::string>(snap->value(settings_.index_of("profiles.folder")));
  fs::create_directories(folder);
  if (!description.empty()) describe_profile(description);  // given with the save: it is the profile's
  const Json content = profile_content();
  Json profile = {{"openiris2_profile", kProfileVersion}, {"name", name}};
  for (const auto& [key, value] : content.items()) profile[key] = value;
  {
    std::lock_guard lock(profile_mutex_);
    current_profile_ = name;
    profile_settings_ = content["settings"];
    profile_baseline_ = content;
  }
  const fs::path file = folder / file_name;
  std::ofstream out(file);
  if (!out) throw CommandError("can't write " + file.string());
  out << profile.dump(2) << '\n';
  add_event("core", "profile saved: " + name);
  changed({"profile"});
  return file.string();
}

Json Tracker::export_profile() const {
  const std::string name = current_profile();
  Json profile = {{"openiris2_profile", kProfileVersion}, {"name", name.empty() ? "Exported profile" : name}};
  const Json content = profile_content();
  for (const auto& [key, value] : content.items()) profile[key] = value;
  return profile;
}

Json Tracker::read_profile(const std::string& name) const {
  if (name == current_profile()) return export_profile();
  {
    std::lock_guard lock(profile_mutex_);
    if (name == kAsRecordedProfile && playback_ && playback_->kind == kRecordingSource && playback_->session) {
      return as_recorded_profile(*playback_->session, source_spec_);
    }
  }
  for (const auto& p : built_in_profiles()) {
    if (p["name"] == name) return p;
  }
  for (const auto& info : profiles()) {
    if (info.built_in || info.name != name) continue;
    std::ifstream in(info.file);
    Json j = Json::parse(in, nullptr, false);
    if (j.is_object()) return j;
  }
  throw CommandError("no profile named \"" + name + "\"");
}

std::string Tracker::import_profile(Json profile, const std::string& name, bool replace) {
  if (auto problems = validate_profile(profile); !problems.empty()) throw CommandError("invalid profile: " + problems[0]);
  if (!name.empty()) profile["name"] = name;
  const std::string kept = profile["name"];
  for (const auto& p : built_in_profiles()) {
    if (p["name"] == kept) throw CommandError("\"" + kept + "\" is a built-in profile: choose another name");
  }
  if (kept == kAsRecordedProfile) throw CommandError("\"" + kept + "\" is a recording's own profile: choose another name");
  const std::string file_name = profile_file_name(kept);
  if (file_name.empty()) throw CommandError("a profile name can't be empty or contain / \\ or :");
  const auto snap = settings_.snapshot();
  const fs::path folder = std::get<std::string>(snap->value(settings_.index_of("profiles.folder")));
  const fs::path file = folder / file_name;
  std::error_code ec;
  if (fs::exists(file, ec) && !replace) throw CommandError("a profile named \"" + kept + "\" already exists");
  fs::create_directories(folder);
  {
    std::ofstream out(file);
    if (!out) throw CommandError("can't write " + file.string());
    out << profile.dump(2) << '\n';
  }
  add_event("core", "profile imported: " + kept);
  changed({"profile"});
  return file.string();
}

std::string Tracker::new_profile(const std::string& name, const std::string& type) {
  std::lock_guard lifecycle(lifecycle_mutex_);
  if (const State s = states_.state(); s != State::Idle && s != State::Error) throw CommandError("stop tracking before making a new profile");
  {
    std::lock_guard lock(profile_mutex_);
    if (playback_) throw CommandError("close the file first: a new profile starts from cameras");
  }
  const auto info = SourceRegistry::instance().find(type);
  if (!info || !info->create || info->files) throw CommandError("no camera type \"" + type + "\"" + (info ? "" : not_loaded_hint(type)));
  for (const auto& p : built_in_profiles()) {
    if (p["name"] == name) throw CommandError("\"" + name + "\" is a built-in profile: choose another name");
  }
  if (name == kAsRecordedProfile) throw CommandError("\"" + name + "\" is a recording's own profile: choose another name");
  if (profile_file_name(name).empty()) throw CommandError("a profile name can't be empty or contain / \\ or :");
  for (const auto& p : profiles()) {
    if (!p.built_in && p.name == name) throw CommandError("a profile named \"" + name + "\" already exists");
  }
  // From scratch (UI-SPEC 4): the camera type, no steps, every setting its default, and the declared default camera for each of the type's.
  // Nothing of the setup in use is carried over.
  const Json empty = {{"openiris2_profile", kProfileVersion}, {"name", name}, {"description", ""}, {"source", {{"type", type}}},
                      {"pipeline", {{"frameset", Json::array()}, {"eye", Json::array()}}},
                      {"calibration", Json::array()}, {"analysis", Json::array()}};
  (void)load_profile_content(empty, name, {});
  {
    std::shared_lock lock(source_mutex_);
    give_default_cameras(*source_, 0);
  }
  return save_profile(name, "");
}

void Tracker::delete_profile(const std::string& name) {
  for (const auto& p : built_in_profiles()) {
    if (p["name"] == name) throw CommandError("\"" + name + "\" is a built-in profile: it can't be deleted");
  }
  for (const auto& info : profiles()) {
    if (info.built_in || info.name != name) continue;
    std::error_code ec;
    fs::remove(info.file, ec);
    if (ec) throw CommandError("can't delete " + info.file.string() + ": " + ec.message());
    {
      std::lock_guard lock(profile_mutex_);
      if (current_profile_ == name) current_profile_.clear();
    }
    add_event("core", "profile deleted: " + name);
    changed({"profile"});
    return;
  }
  throw CommandError("no profile named \"" + name + "\"");
}

void Tracker::rename_profile(const std::string& name, const std::string& new_name) {
  for (const auto& p : built_in_profiles()) {
    if (p["name"] == name) throw CommandError("\"" + name + "\" is a built-in profile: save a copy under a new name instead");
    if (p["name"] == new_name) throw CommandError("\"" + new_name + "\" is a built-in profile: choose another name");
  }
  const std::string file_name = profile_file_name(new_name);
  if (file_name.empty()) throw CommandError("a profile name can't be empty or contain / \\ or :");
  for (const auto& info : profiles()) {
    if (!info.built_in && info.name == new_name) throw CommandError("a profile named \"" + new_name + "\" already exists");
  }
  for (const auto& info : profiles()) {
    if (info.built_in || info.name != name) continue;
    std::ifstream in(info.file);
    Json profile = Json::parse(in, nullptr, false);
    in.close();
    if (profile.is_discarded()) throw CommandError("can't read " + info.file.string());
    profile["name"] = new_name;
    const fs::path file = info.file.parent_path() / file_name;
    {
      std::ofstream out(file);
      if (!out) throw CommandError("can't write " + file.string());
      out << profile.dump(2) << '\n';
    }
    std::error_code ec;
    fs::remove(info.file, ec);
    {
      std::lock_guard lock(profile_mutex_);
      if (current_profile_ == name) current_profile_ = new_name;
    }
    add_event("core", "profile renamed: " + name + " to " + new_name);
    changed({"profile"});
    return;
  }
  throw CommandError("no profile named \"" + name + "\"");
}

void Tracker::describe_profile(const std::string& description) {
  {
    std::lock_guard lock(profile_mutex_);
    current_description_ = description;
  }
  changed({"profile"});
}

std::string Tracker::current_description() const {
  std::lock_guard lock(profile_mutex_);
  return current_description_;
}

std::string Tracker::current_profile() const {
  std::lock_guard lock(profile_mutex_);
  return current_profile_;
}

bool Tracker::video_only() const {
  std::lock_guard lock(profile_mutex_);
  return video_only_;
}

std::string Tracker::start_refused() const {
  std::lock_guard lock(profile_mutex_);
  if (video_only_ && !playback_) return std::string(kVideoOnlyReason);  // with a file open, Play, Process and Start work
  return {};
}

Json Tracker::profile_content() const {
  Json values = settings_.to_json();
  for (auto it = values.begin(); it != values.end();) {
    if (is_machine_setting(it.key())) it = values.erase(it);
    else ++it;
  }
  // A profile holds nothing of a camera or a light the rig doesn't have: the settings declare every slot (kMaxCameras cameras, kMaxLights lights),
  // and saving all of them said nothing. Every other value is kept, the defaults too: a default can change, and the profile keeps what it was.
  {
    const auto count_of = [&](const char* path, std::int64_t fallback) {
      const auto it = values.find(path);
      return it != values.end() && it->is_number() ? it->get<std::int64_t>() : fallback;
    };
    const std::int64_t cameras = count_of(kRigCameras, 2), lights = count_of(kRigLights, 0);
    const auto slot_of = [](const std::string& key, const std::string& prefix) -> std::int64_t {  // "rig.camera3.x" -> 3; -1: not one
      if (key.rfind(prefix, 0) != 0) return -1;
      std::size_t end = prefix.size();
      while (end < key.size() && std::isdigit(static_cast<unsigned char>(key[end]))) ++end;
      return end == prefix.size() || end >= key.size() || key[end] != '.' ? -1 : std::stoll(key.substr(prefix.size(), end - prefix.size()));
    };
    for (auto it = values.begin(); it != values.end();) {
      const std::int64_t camera = slot_of(it.key(), "rig.camera"), light = slot_of(it.key(), "rig.light");
      if ((camera >= cameras && camera >= 0) || light > lights) it = values.erase(it);
      else ++it;
    }
  }
  std::lock_guard lock(profile_mutex_);
  if (playback_) {
    // A file plays: the profile's camera views and eye regions are those set aside, not the file's (what the file owns; the rest is the profile's, as it is now).
    for (auto it = values.begin(); it != values.end();) {
      if (describes_source(it.key()) && playback_->owns(it.key()) && !playback_->aside.contains(it.key())) it = values.erase(it);
      else ++it;
    }
    for (const auto& [path, value] : playback_->aside.items()) {
      if (!is_machine_setting(path) && playback_->owns(path)) values[path] = value;  // the profile's, the rig with them
    }
  }
  values.update(missing_values_);  // a missing step's, as the profile had them
  Json content = {{"description", current_description_},
                  {"source", source_spec_},
                  {"pipeline", pipeline_config_},
                  {"analysis", analysis_config_},
                  {"calibration", calibration_config_},
                  {"record", {{"outputs", record_outputs_}}},
                  {"settings", values},
                  {"monitor", monitor_axes_.empty() ? Json{{"panels", monitor_panels_}}
                                                    : Json{{"panels", monitor_panels_}, {"axes", monitor_axes_}}}};
  if (video_only_) content["video_only"] = true;  // saved and exported with the profile: a copy is video-only too (D617)
  return content;
}

std::vector<std::string> Tracker::unsaved_changes() const {
  const Json now = profile_content();
  Json base;
  {
    std::lock_guard lock(profile_mutex_);
    base = profile_baseline_;
  }
  std::vector<std::string> out;
  if (!base.is_object()) return out;
  for (const auto& [key, value] : now.items()) {
    if (key != "settings" && value != base.value(key, Json())) out.push_back(key);
  }
  // Settings: against the value then, or the default for one declared since (a new stage's).
  std::map<std::string, Json> defaults;
  for (const auto& d : settings_.descriptors()) defaults[d.path] = Settings::value_to_json(d.default_value);
  const Json& was = base["settings"];
  for (const auto& [path, value] : now["settings"].items()) {
    // The subject's, not the setup's (PLUGINS-SPEC 8.13: the iris width as the participant).
    if (path == "recording.session_name" || path == "recording.participant" || path.rfind("subject.", 0) == 0) continue;
    const Json before = was.contains(path) ? was[path] : (defaults.count(path) ? defaults[path] : Json());
    if (value != before) out.push_back(path);
  }
  return out;
}

Json Tracker::center_rois() {
  int count = 0;
  {
    std::shared_lock source_lock(source_mutex_);
    if (!source_) throw CommandError("no source");
    count = static_cast<int>(source_->cameras().size());
  }
  Json out = Json::array();
  for (int c = 0; c < count; ++c) {
    Json one = {{"camera", c}};
    bool shows_eye = false;
    for (const auto& v : views()) shows_eye = shows_eye || (v.camera == c && !v.both);
    bool moves = false;
    {
      std::shared_lock source_lock(source_mutex_);
      moves = source_ && settings_.index_of(camera_setting_path(source_->id(), c, "roi.x")) >= 0;
    }
    if (!shows_eye) {
      one["skipped"] = "it shows no single eye";
    } else if (!moves) {
      one["skipped"] = "its ROI can't move";
    } else {
      try {
        one.update(center_roi(c));
      } catch (const CommandError& e) {
        one["error"] = e.what();  // the others are centered all the same
      }
    }
    out.push_back(std::move(one));
  }
  return Json{{"cameras", std::move(out)}};
}

Json Tracker::center_roi(int camera) {
  std::shared_lock source_lock(source_mutex_);
  if (!source_) throw CommandError("no source");
  const auto cams = source_->cameras();  // the sensor's own axes: the ROI is the camera's
  if (camera < 0 || camera >= static_cast<int>(cams.size())) throw CommandError("no camera " + std::to_string(camera));
  if (camera_rotation(camera) != 0) throw CommandError("Center eye isn't available on a camera whose images are rotated: set its ROI by hand");
  const std::string prefix = camera_setting_path(source_->id(), camera, "roi.");
  if (settings_.index_of(prefix + "x") < 0) throw CommandError("this camera's ROI can't move");
  const auto snap = settings_.snapshot();
  auto num = [&](const std::string& path) {
    const int i = settings_.index_of(path);
    if (i < 0) return 0.0;
    const Value& v = snap->value(i);
    return v.index() == 1 ? static_cast<double>(std::get<std::int64_t>(v)) : std::get<double>(v);
  };
  // The eye this camera shows alone (its first view's); a camera that shows none can't be centered.
  Eye eye = Eye::Left;
  bool shows_eye = false;
  for (const auto& v : views()) {
    if (v.camera == camera && !v.both) {
      eye = v.eye;
      shows_eye = true;
      break;
    }
  }
  if (!shows_eye) throw CommandError("camera " + std::to_string(camera) + " shows no single eye");
  const std::string suffix = eye == Eye::Left ? ".left" : ".right";

  // Where the eye is, in the sensor's axes. Found with find_pupil, which takes its level from the picture and never reads the pupil's
  // threshold (the camera's gain, exposure or light moved it) and its sizes from the picture's width, not the rig's scale or the eye
  // model's iris (the first time a system is used it has neither yet: this comes first): in the frame the camera streams now, if the eye
  // is in it, with no gap in the stream; else in a full-sensor frame, if the source can take one; else it is where the last tracked sample
  // had the pupil.
  PupilParams pp;
  pp.blur = static_cast<int>(num("pipeline.pupil.blur" + suffix));  // the smoothing the pupil step reads the picture with
  const int sw = cams[static_cast<std::size_t>(camera)].width;
  const int sh = cams[static_cast<std::size_t>(camera)].height;
  double cx = kNaN;
  double cy = kNaN;
  double level = kNaN;
  std::string how;
  std::vector<std::string> not_found;  // each way tried that found nothing, and why
  // `frame` is as the camera sent it, or as the pipeline sees it (`flipped`: behind a mirror, the sensor's columns the other way).
  auto look = [&](const Frame& frame, bool flipped, const std::string& name) {
    const PupilFound found = find_pupil(EyeImage{&frame, eye, frame.info().roi, {}}, pp);
    if (!found.measure.good()) {
      not_found.push_back(name + ": " + found.why);
      return false;
    }
    if (found.at_edge && name == "ROI frame") {  // some of it may be outside the ROI: the whole sensor says
      not_found.push_back(name + ": the pupil reaches the edge of the ROI");
      return false;
    }
    cx = flipped ? sw - 1 - found.measure.cx : found.measure.cx;
    cy = found.measure.cy;
    level = found.level;
    how = name;
    return true;
  };
  {
    const auto streamed = latest_frames();
    const auto c = static_cast<std::size_t>(camera);
    if (c < streamed.size() && streamed[c]) look(*streamed[c], camera_mirror(camera), "ROI frame");
  }
  if (std::isnan(cx)) {
    FramePool pool(1, sw, sh);
    FrameRef f = pool.acquire();
    try {
      if (f && source_->grab_full_frame(camera, *f.writable())) look(*f, false, "full-sensor frame");
      else not_found.push_back("full-sensor frame: the source can't take one");
    } catch (const std::exception& e) {  // it tried and failed: its own reason
      not_found.push_back(std::string("full-sensor frame: ") + e.what());
    }
  }
  if (std::isnan(cx)) {
    const SampleRef s = latest_sample();
    if (const auto c = s ? s->read<out::PupilCenter>(eye) : Output<out::PupilCenter>{}; c.good()) {
      cx = camera_mirror(camera) ? sw - 1 - c->center.x : c->center.x;  // the sample's image is flipped
      cy = c->center.y;
      how = "last sample";
    } else {
      not_found.push_back("last sample: no pupil tracked");
    }
  }
  if (std::isnan(cx)) {
    std::string why;
    for (const auto& one : not_found) why += (why.empty() ? "" : "; ") + one;
    throw CommandError("can't find the eye (" + why + ")");
  }

  int w = static_cast<int>(num(prefix + "width"));
  int h = static_cast<int>(num(prefix + "height"));
  if (w <= 0 || w > sw) w = sw;
  if (h <= 0 || h > sh) h = sh;
  const int x = std::clamp(static_cast<int>(std::lround(cx - w / 2.0)), 0, sw - w);
  const int y = std::clamp(static_cast<int>(std::lround(cy - h / 2.0)), 0, sh - h);
  source_lock.unlock();
  for (const auto& [k, v] : {std::pair<const char*, int>{"x", x}, {"y", y}, {"width", w}, {"height", h}}) {
    if (auto err = settings_.set(prefix + k, static_cast<std::int64_t>(v), ChangeOrigin::Code); !err.empty()) throw CommandError(err);
  }
  Json out = {{"x", x}, {"y", y}, {"width", w}, {"height", h}, {"from", how}};
  if (!std::isnan(level)) out["level"] = level;  // the gray level the eye was found at (the picture's own, not the pupil step's threshold)
  if (!not_found.empty()) out["missed"] = not_found;  // the places looked in before that one, and why each gave nothing
  return out;
}

namespace {

/// The eye's `n`th view that a camera shows (PLUGINS-SPEC 19.4: its first, or an other one's), or none.
std::optional<EyeRegion> nth_view_of(const std::vector<EyeRegion>& views, Eye eye, int n) {
  int seen = 0;
  for (const auto& v : views) {
    if (!v.both && v.eye == eye && v.tracked() && seen++ == n) return v;
  }
  return std::nullopt;
}

}  // namespace

Json Tracker::reset_glint_thresholds() {
  // A glint saturates the sensor, or nearly, so the threshold's declared default takes the glints and nothing else of the picture (the PI,
  // 2026-12-02): no search and no number of its own here, nothing in the picture is read, a threshold someone moved goes back to its default.
  Json out = Json::array();
  for (const auto& d : settings_.descriptors()) {
    if (d.auto_command != "glints.reset_threshold" || d.eye < 0) continue;
    Json one = {{"setting", d.path}, {"label", d.label}, {"eye", d.eye == 1 ? "right" : "left"}, {"view", d.view}};
    if (auto err = settings_.set(d.path, d.default_value, ChangeOrigin::Code); !err.empty()) {
      one["error"] = err;
    } else if (const double* level = std::get_if<double>(&d.default_value)) {
      one["value"] = *level;
    }
    out.push_back(std::move(one));
  }
  return Json{{"settings", std::move(out)}};
}

Json Tracker::measure_pupil_thresholds() {
  Json out = Json::array();
  const auto shown = views();
  for (const auto& d : settings_.descriptors()) {
    if (d.auto_command != "pupil.measure_threshold" || d.eye < 0) continue;
    const Eye eye = d.eye == 1 ? Eye::Right : Eye::Left;
    Json one = {{"setting", d.path}, {"label", d.label}, {"eye", eye == Eye::Left ? "left" : "right"}, {"view", d.view}};
    if (!nth_view_of(shown, eye, d.view)) {
      one["skipped"] = "no camera shows it";
    } else {
      try {
        one.update(measure_pupil_threshold(d.path));
      } catch (const CommandError& e) {
        one["error"] = e.what();  // the others are measured all the same
      }
    }
    out.push_back(std::move(one));
  }
  return Json{{"settings", std::move(out)}};
}

Json Tracker::measure_pupil_threshold(const std::string& setting) {
  const int index = settings_.index_of(setting);
  if (index < 0) throw CommandError("no setting " + setting);
  const ParamDesc d = settings_.descriptors()[static_cast<std::size_t>(index)];
  if (d.auto_command != "pupil.measure_threshold" || d.eye < 0) throw CommandError(setting + " is not a pupil threshold of one eye");
  const Eye eye = d.eye == 1 ? Eye::Right : Eye::Left;
  // The eye's view this setting is for, and the picture its camera gives now, as the pipeline sees it: the view's region is in that
  // picture's axes.
  const auto view = nth_view_of(views(), eye, d.view);
  if (!view) throw CommandError("no camera shows the " + std::string(eye == Eye::Left ? "left" : "right") + " eye");
  const EyeRegion& where = *view;
  const auto streamed = latest_frames();
  const auto c = static_cast<std::size_t>(where.camera);
  if (c >= streamed.size() || !streamed[c]) throw CommandError("no picture from its camera yet: start tracking");
  const Frame& frame = *streamed[c];
  // The pupil step's own smoothing, this eye's view: the level is the one of the picture as that step reads it.
  PupilParams pp;
  {
    const auto snap = settings_.snapshot();
    const int blur = settings_.index_of("pipeline.pupil.blur" + d.path.substr(d.base.size()));
    if (blur >= 0) {
      const Value& v = snap->value(blur);
      pp.blur = v.index() == 1 ? static_cast<int>(std::get<std::int64_t>(v)) : static_cast<int>(std::get<double>(v));
    }
  }
  const PupilFound found = find_pupil(EyeImage{&frame, eye, where.region.empty() ? frame.info().roi : where.region, {}}, pp);
  if (!found.measure.good()) throw CommandError("can't find the pupil (" + found.why + ")");
  if (auto err = settings_.set(setting, found.level, ChangeOrigin::Code); !err.empty()) throw CommandError(err);
  return Json{{"setting", setting}, {"value", found.level}, {"level_low", found.level_low}, {"level_high", found.level_high}, {"at_edge", found.at_edge}};
}

// The subject parameters (UI-SPEC 5.3, 8.2): the settings that declare a preview, something to
// draw on the eye while they change. Profiles don't choose them.
std::vector<std::string> Tracker::adjust_parameters() const {
  std::vector<std::string> out;
  for (const auto& d : settings_.descriptors()) {
    const std::string path = d.base.empty() ? d.path : d.base;
    if (d.preview.empty() || std::find(out.begin(), out.end(), path) != out.end()) continue;
    out.push_back(path);
  }
  // By what they are about, not by which step declared them: the settings of one family together ("pipeline.pupil", "pipeline.glints"), the families and the
  // settings in each in the order they were first declared.
  auto family = [](const std::string& path) {
    const std::size_t first = path.find('.');
    const std::size_t second = first == std::string::npos ? first : path.find('.', first + 1);
    return path.substr(0, second);
  };
  std::vector<std::string> families;
  for (const auto& path : out) {
    if (std::find(families.begin(), families.end(), family(path)) == families.end()) families.push_back(family(path));
  }
  std::stable_sort(out.begin(), out.end(), [&](const std::string& a, const std::string& b) {
    return std::find(families.begin(), families.end(), family(a)) < std::find(families.begin(), families.end(), family(b));
  });
  return out;
}

std::vector<std::string> Tracker::monitor_panels() const {
  std::lock_guard lock(profile_mutex_);
  return monitor_panels_;
}

void Tracker::set_monitor_panels(std::vector<std::string> panels) {
  {
    std::lock_guard lock(profile_mutex_);
    monitor_panels_ = std::move(panels);
    monitor_panels_chosen_ = true;
    // A panel removed takes its axis with it.
    for (auto it = monitor_axes_.begin(); it != monitor_axes_.end();) {
      if (std::find(monitor_panels_.begin(), monitor_panels_.end(), it.key()) == monitor_panels_.end()) {
        it = monitor_axes_.erase(it);
      } else {
        ++it;
      }
    }
  }
  plan_traces();  // what the panels plot is traced from now on
  changed({"profile"});
}

Json Tracker::monitor_axes() const {
  std::lock_guard lock(profile_mutex_);
  return monitor_axes_;
}

void Tracker::set_monitor_axes(Json axes) {
  if (const std::string why = monitor_axes_problem(axes); !why.empty()) throw CommandError(why);
  {
    std::lock_guard lock(profile_mutex_);
    monitor_axes_ = std::move(axes);
  }
  changed({"profile"});
}

Json Tracker::profile_value(const std::string& path) const {
  {
    std::lock_guard lock(profile_mutex_);
    if (profile_settings_.contains(path)) return profile_settings_[path];
    for (const char* suffix : {".left", ".right"}) {
      const std::string s = suffix;
      if (path.size() > s.size() && path.compare(path.size() - s.size(), s.size(), s) == 0) {
        const std::string base = path.substr(0, path.size() - s.size());
        if (profile_settings_.contains(base)) return profile_settings_[base];
      }
    }
  }
  return nullptr;
}

Json Tracker::profile_values() const {
  std::lock_guard lock(profile_mutex_);
  return profile_settings_;
}

Json Tracker::pipeline_config() const {
  std::lock_guard lock(profile_mutex_);
  return pipeline_config_;
}

void Tracker::register_commands() {
  const StateSet idle{State::Idle, State::Error};
  // The steps can change while tracking (the live side is made again, with_live_side_paused); set_steps says why not
  // while recording or calibrating.
  const StateSet steps_change{State::Idle, State::Error, State::Tracking, State::Recording, State::Calibrating};
  const StateSet running{State::Tracking, State::Recording};
  // What a recording's data is made with (a model, the cameras) doesn't change while it records
  // (PLUGINS-SPEC 8.7, decision 2).
  const StateSet not_recording{State::Idle, State::Starting, State::Tracking, State::Calibrating, State::Stopping, State::Error};

  commands_.add({"source.set",
                 "Chooses the source, the profile's cameras: {\"type\": a source's ID (\"oi.cameras.webcam\", "
                 "\"spinnaker.cameras\"; components.describe lists them, kind \"source\"), and what else a profile's "
                 "source object holds for that type (the sample videos: \"files\", \"frame_rate\")}. Its settings are "
                 "under source.<its ID without oi>. and are set with settings.set. A source that plays a person's files "
                 "is opened with playback.videos or playback.open, and one a tool makes is not chosen here.",
                 idle, [this](const Json& p) {
                   if (!p.is_object() || !p.contains("type") || !p["type"].is_string()) {
                     throw CommandError("give the source: {\"type\": its ID, as components.describe lists the sources}");
                   }
                   const std::string type = p["type"].get<std::string>();
                   const auto info = SourceRegistry::instance().find(type);
                   if (info && info->files) {
                     throw CommandError((info->title.empty() ? type : info->title) + " (" + type +
                                        ") plays files: open them with playback.videos or playback.open");
                   }
                   // A key its source object does not hold is refused here, where it was just written (a profile that has
                   // one loads, with a warning).
                   if (info) {
                     if (const auto unknown = unknown_source_keys(*info, p); !unknown.empty()) throw CommandError(unknown.front());
                   }
                   use_source(make_source(p, 0));
                   set_source_spec(p);
                   return Json{{"source", type}};
                 }});
  commands_.add({"source.devices",
                 "The devices of a source connected now: {\"type\": a source's ID}. {\"devices\": [{\"title\", \"detail\", "
                 "and the type's own fields}]}, with what else the type says (whether its SDK is there). A source that "
                 "lists none says so (components.describe: \"devices\" false).",
                 StateSet::all(), [](const Json& p) {
                   if (!p.is_object() || !p.contains("type") || !p["type"].is_string()) {
                     throw CommandError("give the source: {\"type\": its ID, as components.describe lists the sources}");
                   }
                   const std::string type = p["type"].get<std::string>();
                   const auto info = SourceRegistry::instance().find(type);
                   if (!info) throw CommandError("unknown source type \"" + type + "\"" + not_loaded_hint(type));
                   if (!info->devices) throw CommandError((info->title.empty() ? type : info->title) + " (" + type + ") lists no devices");
                   return info->devices();
                 }});
  // Playback (SPEC 16): files in place of the cameras. Local only (set_local_only below).
  auto open_videos_command = [this](const Json& p) {
    if (!p.contains("files") || !p["files"].is_array()) throw CommandError("give the videos: {\"files\": [one per camera]}");
    open_videos(p["files"].get<std::vector<std::string>>(), p.value("loop", true));
    return Json{{"source", stats().source}, {"playback", playback()}};
  };
  commands_.add({"playback.videos",
                 "Videos replace the cameras, one per camera, in camera order: {\"files\": [...]}, \"loop\" (default "
                 "true). The profile's camera views, eye regions and models stay; playback.close brings the cameras back.",
                 idle, open_videos_command});
  auto open_file_command = [this](const Json& p) {
    open_file(p.at("path").get<std::string>(), p.value("as_recorded", false), p.value("loop", true));
    return Json{{"source", stats().source}, {"playback", playback()}};
  };
  commands_.add({"playback.open",
                 "A recording replaces the cameras: {\"path\": an OpenIris session's folder, or a file a plugin reads "
                 "(an OMLab Mobile recording's folder)}, \"as_recorded\" (OpenIris recordings: also load their own "
                 "stages and settings, the profile \"As recorded\"), \"loop\" (default true). Its camera views, eye "
                 "regions, events, its source's outputs and (OpenIris recordings) its models are used; playback.close "
                 "brings the profile's back.",
                 idle, open_file_command});
  commands_.add({"playback.inspect",
                 "What a file holds, before it plays: {\"path\": what playback.open takes} or {\"files\": what playback.videos takes}, "
                 "\"thumbnail_width\" (192). For a recording: its kind and title, `recording` (name, profile, started, finished, "
                 "software, cameras, frames, calibrated, models, steps, what files it has, marks), `thumbnails` (a frame per camera, "
                 "gray, base64) and `problem` (why it can't play). For videos: each one's camera, frames, duration and thumbnail.",
                 StateSet::all(), [](const Json& p) {
                   if (!p.is_object() || !(p.contains("path") || p.contains("files"))) {
                     throw CommandError("give {\"path\": a recording} or {\"files\": [videos]}");
                   }
                   return inspect_playback(p, p.value("thumbnail_width", 192));
                 }});
  commands_.add({"playback.close", "Back to the profile's cameras, camera views, eye regions and models.", idle,
                 [this](const Json&) {
                   close_playback();
                   return Json::object();
                 }});
  commands_.add({"source.describe",
                 "What the source produces, from its cameras and what each sees: {\"id\", \"camera_type\" (the profile's: "
                 "\"type\", \"title\", and how many cameras it can have, \"min_cameras\" and \"max_cameras\"), \"outputs\", \"cameras\" "
                 "(name, sees, role, sensor width and height, frame rate, and the camera's own `report` when it gives "
                 "one: device, serial, sensor, roi, exposure_ms and gain_db as it applied them, null where it can't "
                 "say, and a note where they differ from what was asked), \"capabilities\", \"views\" (every view: its "
                 "eye, camera and region, corners when a stage gives them; the left eye's first, each eye's in camera "
                 "order), \"eyes\" (each eye's first view; camera -1 when no camera sees it)}.",
                 StateSet::all(), [this](const Json&) {
                   Json out = source_contract();
                   auto view_json = [](Eye e, const EyeRegion& r) {
                     Json j = {{"eye", r.both ? "both" : to_string(e)},
                               {"camera", r.camera},
                               {"region", {{"x", r.region.x}, {"y", r.region.y}, {"width", r.region.width}, {"height", r.region.height}}}};
                     if (r.corners.set) j["corners"] = r.corners.xy;
                     return j;
                   };
                   Json eyes = Json::array(), views = Json::array();
                   if (source()) {
                     std::vector<EyeRegion> list;
                     {
                       std::shared_lock lock(source_mutex_);
                       if (source_) list = this->views();
                     }
                     for (const auto& r : list) views.push_back(view_json(r.eye, r));
                     for (Eye e : kEyes) {
                       EyeRegion first;
                       for (const auto& r : list) {
                         if (r.eye == e && !r.both && first.camera < 0) first = r;
                       }
                       eyes.push_back(view_json(e, first));
                     }
                   }
                   out["views"] = std::move(views);
                   out["eyes"] = std::move(eyes);
                   out["playback"] = playback();  // what plays in place of the cameras (SPEC 16)
                   // The camera type (PLUGINS-SPEC 8.15): what the Rig tab names, and how many cameras it can have.
                   const CameraTypeNow type = camera_type_now();
                   out["camera_type"] = {{"type", type.type}, {"title", type.title}, {"min_cameras", type.min_cameras},
                                         {"max_cameras", type.max_cameras}};
                   return out;
                 }});
  commands_.add({"components.describe",
                 "Every component of the core and of the plugins that are on (PLUGINS-SPEC 18.1): its family and "
                 "its method (its ID is <who>.<family>.<method>, PLUGINS-SPEC 25.2), what it reads and produces, the "
                 "families of what it gives (`gives_families`), its descriptions and settings, and the plugin that "
                 "gives it (`plugin`: \"core\" or a plugin's name); {\"id\": component} for one. `kinds`: what each "
                 "kind of component is. `families`: every family declared, what it does, what declared it and the "
                 "settings its members share. The plugins themselves, on or off: plugins.list.",
                 StateSet::all(), [this](const Json& p) {
                   return Json{{"components", describe_components(p.value("id", ""))},
                               {"kinds", component_kinds()},
                               {"families", describe_families()}};
                 }});
  commands_.add({"cameras.iris",
                 "Calibrating the cameras by the iris (PLUGINS-SPEC 8.14 (d)): the frame shown now, each camera's image "
                 "(gray, base64, with its roi on the sensor) and for each eye it sees its pupil's center and the iris "
                 "found, round (iris_px, the edge's points): the subject looks into the camera.",
                 StateSet::all(), [this](const Json&) { return cameras_iris(); }});
  commands_.add({"cameras.by_iris",
                 "Calibrates cameras by the iris (PLUGINS-SPEC 8.14 (d)): {\"cameras\": [{\"camera\": N, \"iris_px\": "
                 "[w, …] each eye's iris as it looks]}}. Each camera's focal length, the eye where the rig puts it; "
                 "where the cameras are and where they point stay the rig's. In the rig's settings (the profile's: "
                 "saved with it), and logged. Not while recording.",
                 not_recording, [this](const Json& p) { return cameras_by_iris(p); }});
  commands_.add({"cameras.target",
                 "Calibrating the cameras with the printed dot grid (PLUGINS-SPEC 8.14 (d)): {\"frames\": n} of the frames "
                 "shown averaged (1 by default), each camera's image (gray, base64, with its roi on the sensor), the grid "
                 "found on it (its dots, numbered as printed: which grid, whose) and what keeps it from being a view "
                 "(\"problem\", empty when nothing does).",
                 StateSet::all(), [this](const Json& p) { return cameras_target(p); }});
  commands_.add({"cameras.by_target",
                 "Calibrates cameras with the printed dot grid (PLUGINS-SPEC 8.14 (d)): {\"views\": [{\"position_mm\": the "
                 "page forward along the head's axis, \"cameras\": [{\"camera\": N, \"frames\": n, \"grid\": as "
                 "cameras.target found it}]}], \"ruler_x_mm\", \"ruler_y_mm\": what the print's 150 mm rulers measure, "
                 "\"eye_behind_mm\": the eye's center behind the page (10), \"distance_mm\": the camera to the page, "
                 "assumed with every view at one position, \"k1\": the distortion fitted (true)}. Each camera's lens and "
                 "pose and how well they fit (\"results\"); with \"apply\": true, every camera in the rig's settings (the profile's: "
                 "saved with it), calibration board, and logged (none if one can't be fitted). Not while recording.",
                 not_recording, [this](const Json& p) { return cameras_by_target(p); }});
  commands_.add({"rig.reset",
                 "Put the rig back as the profile has it (PLUGINS-SPEC 8.9): {\"camera\": N} for a camera's, {} for "
                 "what the cameras share (the lights, the eyes' distance). Where the profile gives none, the source's "
                 "(the rendered eyes', the synthetic eyes'), or the defaults.",
                 idle, [this](const Json& p) {
                   reset_rig(p.contains("camera") ? p["camera"].get<int>() : -1);
                   return Json::object();
                 }});
  commands_.add({"rig.preview",
                 "What a camera would see with the rig as it is, of a typical subject's eyes looking at the display's "
                 "center: {\"camera\": N, \"width\": px (320)} → {\"width\", \"height\", \"pixels\" (base64, 8-bit "
                 "gray), \"by\"}. Drawn by a source that simulates eyes; none on: an error.",
                 StateSet::all(), [this](const Json& p) {
                   return rig_preview(p.at("camera").get<int>(), p.value("width", 320));
                 }});
  commands_.add({"plugins.list",
                 "The plugins found, on or off (PLUGINS-SPEC 21): each with its name, title, description, status, "
                 "on, shipped, components (the IDs of what it gives), and in_use (what of it the profile uses).",
                 StateSet::all(), [this](const Json&) {
                   Json modules = plugin_modules_json();
                   for (auto& m : modules) m["in_use"] = plugin_uses(m.value("name", ""));
                   return modules;
                 }});
  commands_.add({"plugins.set",
                 "Turn a plugin on or off on this computer, at once (PLUGINS-SPEC 21.3): {\"name\": \"varjo\", \"on\": "
                 "true}. Off takes all it gives out of every list; not while tracking, nor one the profile uses. "
                 "Returns the plugin, as plugins.list lists it.",
                 idle, [this](const Json& p) { return set_plugin(p.at("name").get<std::string>(), p.at("on").get<bool>()); }});
  commands_.add({"analysis.list", "The analysis components available, and the ones running.", StateSet::all(), [this](const Json&) {
                   Json available = Json::array();
                   for (const auto& a : AnalysisRegistry::instance().all()) {
                     available.push_back({{"name", a.id}, {"description", a.description}});
                   }
                   return Json{{"available", available}, {"running", analysis_config()}};
                 }});
  commands_.add({"analysis.set", "Choose the analysis steps: {\"steps\": [IDs]}.", steps_change, [this](const Json& p) {
                   set_analysis(p.at("steps"));
                   return Json{{"running", analysis_config()}};
                 }});
  commands_.add({"calibration.list",
                 "The calibrations in use (`calibrations`, each with its procedures and their targets; `in_use`, "
                 "the steps as calibration.set takes them), the models, and eyes: how the next run's targets are shown "
                 "to the eyes (calibration.target_eyes: binocular, monocular, left or right, PLUGINS-SPEC 20.4); "
                 "drawn_by_source: the source draws the targets (a headset), on a plane at the screen's distance.",
                 StateSet::all(), [this](const Json&) {
                   Json list = calibration_list();
                   list["in_use"] = calibration_config();
                   return list;
                 }});
  commands_.add({"calibration.set", "Choose the calibration steps: {\"steps\": [IDs]}.", steps_change, [this](const Json& p) {
                   set_calibration(p.at("steps"));
                   return Json{{"in_use", calibration_config()}};
                 }});
  commands_.add({"calibration.start",
                 "Start a procedure: {\"component\": \"oi.gaze.eye_model\", \"procedure\": \"grid\"}. Its targets are shown one "
                 "after another (events \"calibration target k at (h, v) deg\"), to the eyes calibration.target_eyes says when "
                 "it starts (PLUGINS-SPEC 20.4: binocular; monocular, each target to the left eye then the right; or "
                 "one eye only, keeping the other's model); at the end the component fits its models. One "
                 "taught by a reference tracker (\"reference\" in calibration.list) runs the file open from start to "
                 "end instead, tracking or not (OMLAB-SPEC 5.1). On a file, one with more targets runs on the targets the file "
                 "gives: {\"targets_file\": path} a targets file (tab-separated frame_number, h, v; where the target was, "
                 "frame by frame, docs/file-formats.md), read on the engine's computer only, or the file's own oi/target when "
                 "it has one; the whole file runs through as fast as possible, each target collected from its first frame plus "
                 "the settle time to the last, and the grid fits as live (PLUGINS-SPEC 8.8.3). With neither, it runs on the "
                 "subject's fixations: {\"window\": [first, last]} the file's frames (default: from the "
                 "frame shown, a minute's worth), run through as fast as possible; then calibration.fixations and "
                 "calibration.place {targets}. One target on a file takes the next frame, or with {\"window\": "
                 "[first, last]} those frames (ten seconds at most), the subject looking at it throughout (SPEC 16.9). "
                 "{\"shown_by\": \"program\"}: the program that sends it draws the targets, no window or headset display of the "
                 "engine's does; it follows the events of source \"calibration\" whose data.event is \"target\" (target, targets, "
                 "at [h, v] degrees, seen_by) and \"end\" (ended, ok, message, models), and the run stops without fitting if its "
                 "connection closes before every target is collected (PLUGINS-SPEC 8.3). Not while recording.",
                 not_recording, [this](const Json& p) {
                   start_procedure(p.at("component").get<std::string>(), p.value("procedure", std::string()), p);
                   return calibration_status();
                 }});
  commands_.add({"calibration.stop", "Stop the procedure running, without fitting.", StateSet::all(), [this](const Json&) {
                   stop_procedure();
                   return calibration_status();
                 }});
  commands_.add({"calibration.placing",
                 "A procedure placed by hand (PLUGINS-SPEC 8.8.1): the frame held for it, each camera's image (gray, "
                 "base64, with its roi on the sensor), the views, and what its component says to draw and where to start "
                 "(placing).",
                 StateSet::all(), [this](const Json&) { return placing(); }});
  commands_.add({"calibration.preview",
                 "How a placement by hand shows on the held frame, before it's applied: {\"placed\": as calibration.place "
                 "takes it, an eye's \"pupil\": [x, y] in place of the frame's (following the video)}; per eye what's placed and how it's "
                 "turned, to draw as the overlay does (the eye model: \"eye\", its values, and \"orientation\", w, x, y, z), "
                 "or why it isn't placed.",
                 StateSet::all(), [this](const Json& p) { return preview(p.value("placed", Json())); }});
  commands_.add({"calibration.place",
                 "What was placed by hand on the frame held: {\"placed\": {\"left\": {\"center\": [x, y], "
                 "\"mm_per_px\": s, \"pupil_distance_mm\": d, \"alpha_deg\": [h, v]}, \"right\": {...}, "
                 "\"zero\": false}}; zero: the subject looks at the zero position on that frame. Its component fits it "
                 "and the run ends; a placement that doesn't fit is refused and the frame kept. On a file's fixations "
                 "(PLUGINS-SPEC 8.8.3): {\"placed\": {\"targets\": [[h, v] or null, …], \"version\": n}}, each "
                 "cluster's target in degrees (null: discarded), fitted as the grid is.",
                 StateSet::all(), [this](const Json& p) { return place(p.value("placed", Json())); }});
  commands_.add({"calibration.refining",
                 "A procedure that refines as frames come (PLUGINS-SPEC 8.8.4): how it stands, as its component says "
                 "(\"done\", \"phase\", \"progress\", \"message\", and what it gives to draw), with the component and the "
                 "procedure.",
                 StateSet::all(), [this](const Json&) { return refining(); }});
  commands_.add({"calibration.finish",
                 "Ends a procedure that refines as frames come with what it has found so far: its component fits it and "
                 "the run ends as any procedure's.",
                 StateSet::all(), [this](const Json&) {
                   finish_refining();
                   return Json::object();
                 }});
  commands_.add({"calibration.fixations",
                 "N targets on a file's fixations (PLUGINS-SPEC 8.8.3): what was found in the window, each cluster "
                 "(where the rough gaze was, how long, the target suggested from the grid), and the gaze over time. "
                 "{\"window\": [first, last]} (within what was collected), {\"spread\": deg} (how far a fixation's "
                 "frames are from its center), {\"radius\": deg} (fixations this close are one target) find them again.",
                 StateSet::all(), [this](const Json& p) { return fixations(p.is_object() ? p : Json::object()); }});
  commands_.add({"calibration.status",
                 "The procedure running (target, phase, progress; eyes: its mode, calibration.target_eyes; seen_by: the eyes "
                 "that see the target shown; shown_by: who shows the targets, interface, source or program; on the targets a file "
                 "gives, places: [h, v] of each, and place: the index of the one in force on the frame processed, -1 for none) and "
                 "the last result.",
                 StateSet::all(), [this](const Json&) { return calibration_status(); }});
  commands_.add({"calibration.points",
                 "The last result's frames as its fit puts them (UI-SPEC 12): {\"time\"} the result's, and at each "
                 "target ({\"at\": [h, v]}, \"seen_by\") every frame's gaze, each eye's (\"left\", \"right\") and both "
                 "eyes' (\"both\") when the calibration gives that, Fick angles [h, v] in degrees (none when it didn't "
                 "fit); and \"pupil\": each eye's pupil center on every frame, [x, y] in its image's pixels, fitted "
                 "or not. Empty after a run without targets, stopped, or while one runs.",
                 StateSet::all(), [this](const Json&) {
                   std::lock_guard lock(procedure_mutex_);
                   return last_points_.is_object() ? last_points_ : Json{{"targets", Json::array()}};
                 }});
  commands_.add({"calibration.save",
                 "Writes the calibration in effect to a calibration record: {\"file\": path}, over what is there. The "
                 "record holds the models in effect, the runs behind them (each with the frames it was fitted on) and "
                 "the steps they work with.",
                 StateSet::all(), [this](const Json& p) { return save_calibration(p.at("file").get<std::string>()); }});
  commands_.add({"calibration.signal",
                 "What the procedure running fits on, on every frame since it started (UI-SPEC 12): \"names\", the "
                 "points in each eye's image it gives (Calibration::signal_points: \"pupil\"; with glints \"pupil − "
                 "glint\", \"pupil\", \"glint\"; with P4 \"P4 − P1\", \"P1\", \"P4\"), and per frame its time (\"t\", "
                 "the engine's clock) and each eye's (\"left\", \"right\") [x, y, x, y...] in pixels, null where not "
                 "seen. {\"run\": n, \"from\": i}: only frames from i of run n (the \"run\" and \"count\" it gave), "
                 "so it can be followed; another run's from its start. The last run's stays until the next starts.",
                 StateSet::all(), [this](const Json& p) { return run_signal(p.is_object() ? p : Json::object()); }});
  commands_.add({"calibration.load",
                 "Put a calibration record's models and runs back in effect: {\"file\": path}. It loads when the calibration in use "
                 "has the component that made its models and the steps give what it was fitted on (calibration.check) "
                 "(otherwise it says what is missing), with a note when other steps fed it; {\"pipeline\": \"use\"} changes to its steps first (not while "
                 "tracking). On a recording playing, its models hold for every frame, as a fit on it does (SPEC 16.9): load the "
                 "calibration made on one file to reprocess the others. Not while recording.",
                 not_recording, [this](const Json& p) {
                   return load_calibration(p.at("file").get<std::string>(), p.value("pipeline", ""));
                 }});
  commands_.add({"calibration.check",
                 "What loading a calibration record would do: {\"file\": path}. Its models, runs and steps; why it can't be used "
                 "here (problems); and how the steps that fed it differ from those in use (differences, a note).",
                 StateSet::all(), [this](const Json& p) { return check_calibration(p.at("file").get<std::string>()); }});
  commands_.add({"calibration.refit",
                 "Fit a run's frames again, with settings changed: {\"run\": id, \"settings\": {path: value}}, a run "
                 "behind the models in effect, or {\"file\": path} (and \"run\" when it holds several) for one in a "
                 "calibration record. Answers the fit; the models in effect don't change.",
                 StateSet::all(), [this](const Json& p) {
                   return refit_calibration(p.value("run", ""), p.value("file", ""), p.value("settings", Json::object()));
                 }});
  commands_.add({"recording.outputs",
                 "What recordings keep: {\"outputs\": [IDs or prefixes with *]} sets it (from the next recording); "
                 "without it, returns it.",
                 StateSet::all(), [this](const Json& p) {
                   if (p.contains("outputs")) {
                     if (!p["outputs"].is_array()) throw CommandError("outputs must be a list of output IDs");
                     std::vector<std::string> list;
                     for (const auto& o : p["outputs"]) {
                       if (!o.is_string()) throw CommandError("outputs must be a list of output IDs");
                       list.push_back(o.get<std::string>());
                     }
                     set_record_outputs(std::move(list));
                   }
                   return Json{{"outputs", record_outputs()}};
                 }});
  commands_.add({"models.list", "The models in effect.", StateSet::all(),
                 [this](const Json&) { return calibration_list()["models"]; }});
  commands_.add({"models.reset",
                 "Forget a model: {\"id\": \"oi/gaze/regression_model\"}, or all of them without an id. Not while recording.",
                 not_recording, [this](const Json& p) {
                   forget_models(p.contains("id") ? p["id"].get<std::string>() : std::string(), "");
                   return calibration_list()["models"];
                 }});
  commands_.add({"pipeline.list",
                 "The steps (PLUGINS-SPEC 18): `available`, every stage there is (scope frameset or eye); `in_use`, "
                 "the frame-set and eye steps; `order`, every step in the order they run; `steps`, each step's component, "
                 "list and inputs: where each comes from, whether it's required, and the steps that could feed it.",
                 StateSet::all(), [this](const Json&) { return pipeline_list(); }});
  commands_.add({"pipeline.timing",
                 "How long each step takes (SPEC 17.3): {\"seconds\": 10} (the window, up to what the rings keep; 10 by default). `live`: the "
                 "frame set's `process_ms` and the `parts` that add up to it (the source, each frame-set step, `eyes`, each calibration, "
                 "`other`), each with its mean in ms when it ran, the fraction of frames it ran on and its `share` of the frame period "
                 "(`period_ms`); `eye_steps`: each eye step per view, inside `eyes` (the slower eye's: the eyes run at the same time). "
                 "`off_path`: the steps that read ahead and the analysis steps, each on its own thread. `tracking` false before it starts.",
                 StateSet::all(), [this](const Json& p) {
                   const double seconds = p.is_object() && p.contains("seconds") ? p["seconds"].get<double>() : kStepTimingSeconds;
                   if (!(seconds > 0)) throw CommandError("pipeline.timing: seconds must be above 0");
                   return step_timing(seconds);
                 }});
  commands_.add({"pipeline.set",
                 "Set the steps: {\"frameset\": [steps], \"eye\": [steps]} (either), each step {\"step\": ID, "
                 "\"component\": ID, \"inputs\": {output: step}} or a component's ID.",
                 steps_change, [this](const Json& p) {
                   set_pipeline(p);
                   return Json{{"in_use", pipeline_config()}};
                 }});
  commands_.add({"pipeline.add",
                 "Add a step: {\"component\": ID}, in the list of its kind, its inputs connected to the first steps that "
                 "produce them. Returns its ID (the component's, or with -2… for a second one).",
                 steps_change, [this](const Json& p) { return Json{{"step", add_step(p.at("component").get<std::string>())}}; }});
  commands_.add({"pipeline.remove", "Remove a step: {\"step\": ID}. The inputs it fed connect to another step, if one produces them.",
                 steps_change, [this](const Json& p) {
                   remove_step(p.at("step").get<std::string>());
                   return Json{{"in_use", pipeline_config()}};
                 }});
  commands_.add({"pipeline.connect",
                 "Connect a step's input: {\"step\": ID, \"input\": output ID, \"from\": the step it comes from, or "
                 "null for none}.",
                 steps_change, [this](const Json& p) {
                   connect_step(p.at("step").get<std::string>(), p.at("input").get<std::string>(), p.value("from", Json()));
                   return pipeline_list();
                 }});
  commands_.add({"pipeline.replace",
                 "Change a step's component, in its place: {\"step\": ID, \"component\": ID}. The steps reading what the "
                 "new component also produces keep reading it. Returns the step's ID.",
                 steps_change, [this](const Json& p) {
                   return Json{{"step", replace_step(p.at("step").get<std::string>(), p.at("component").get<std::string>())}};
                 }});
  commands_.add({"profile.list",
                 "Built-in and user profiles: {name, description, built_in, needs: the plugins it uses that are "
                 "off, [{name, title}], plugin: the one that brings it, absent for the core's and the user's, video_only: true when "
                 "it can only play files, absent otherwise}.",
                 StateSet::all(), [this](const Json&) {
                   Json out = Json::array();
                   for (const auto& p : profiles()) {
                     // What it needs that's off, by name and title (PLUGINS-SPEC 21.4).
                     Json needs = Json::array();
                     for (const auto& n : p.needs) needs.push_back({{"name", n}, {"title", plugin_title(n)}});
                     Json entry = {{"name", p.name}, {"description", p.description}, {"built_in", p.built_in},
                                   {"needs", std::move(needs)}};
                     if (!p.plugin.empty()) entry["plugin"] = p.plugin;
                     if (p.video_only) entry["video_only"] = true;
                     out.push_back(std::move(entry));
                   }
                   return out;
                 }});
  commands_.add({"profile.load", "Load a profile: {\"name\": ...}. Settings it doesn't set return to their defaults.",
                 idle, [this](const Json& p) { return Json{{"problems", load_profile(p.at("name").get<std::string>())}}; }});
  commands_.add({"profile.new",
                 "Make a new profile from scratch and load it: {\"name\": ..., \"type\": a camera type, as engine.describe's "
                 "camera_types list them}. It has the camera type, the rig that type gives when it is chosen, no steps, and "
                 "every other setting at its default; nothing of the setup in use. Saved at once, as yours.",
                 idle, [this](const Json& p) {
                   return Json{{"file", new_profile(p.at("name").get<std::string>(), p.at("type").get<std::string>())}};
                 }});
  commands_.add({"profile.describe",
                 "Set the description of the profile in use: {\"description\": text, may be empty}. An unsaved change, like any other "
                 "(profile.save keeps it); a built-in profile's description is kept by the copy that is saved.",
                 StateSet::all(), [this](const Json& p) {
                   describe_profile(p.at("description").get<std::string>());
                   return Json::object();
                 }});
  commands_.add({"profile.save",
                 "Save the current setup as a user profile: {\"name\": ..., \"description\": optional, sets it; absent, the one in use "
                 "is kept}.",
                 StateSet::all(), [this](const Json& p) {
                   return Json{{"file", save_profile(p.at("name").get<std::string>(), p.value("description", std::string()))}};
                 }});
  commands_.add({"profile.export",
                 "The setup in use as a profile file's content, unsaved changes included: {\"profile\": {...}}. Writes nothing; "
                 "a client saves it to a file.",
                 StateSet::all(), [this](const Json&) { return Json{{"profile", export_profile()}}; }});
  commands_.add({"profile.read",
                 "A profile's content as its file holds it, without loading it: {\"name\": ...} gives {\"profile\": {...}}. The one in "
                 "use is as profile.export gives it; another is the built-in one's, the recording's own, or the user's file.",
                 StateSet::all(), [this](const Json& p) { return Json{{"profile", read_profile(p.at("name").get<std::string>())}}; }});
  commands_.add({"profile.import",
                 "Add a profile read from a file to yours: {\"profile\": its content, \"name\": the name to keep it under (optional), "
                 "\"replace\": true to overwrite one of yours of that name}. Refused when its version is not read, its name is a "
                 "built-in one, or it exists and replace isn't set. Does not load it: profile.load does.",
                 StateSet::all(), [this](const Json& p) {
                   const std::string file = import_profile(p.at("profile"), p.value("name", std::string()), p.value("replace", false));
                   return Json{{"file", file}, {"name", fs::path(file).stem().string()}};
                 }});
  commands_.add({"profile.delete", "Delete a user profile: {\"name\": ...}.", StateSet::all(), [this](const Json& p) {
                   delete_profile(p.at("name").get<std::string>());
                   return Json::object();
                 }});
  commands_.add({"profile.rename", "Rename a user profile: {\"name\": ..., \"new_name\": ...}.", StateSet::all(),
                 [this](const Json& p) {
                   rename_profile(p.at("name").get<std::string>(), p.at("new_name").get<std::string>());
                   return Json::object();
                 }});
  commands_.add({"tracking.start", "Start tracking: {\"pacing\": \"real_time\" | \"as_fast_as_possible\"}.",
                 StateSet{State::Idle}, [this](const Json& p) {
                   const std::string pacing = p.value("pacing", "real_time");
                   start(pacing == "as_fast_as_possible" ? Pacing::AsFastAsPossible : Pacing::RealTime);
                   return Json::object();
                 }});
  commands_.add({"tracking.stop", "Stop tracking.",
                 StateSet{State::Starting, State::Tracking, State::Recording, State::Calibrating, State::Error},
                 [this](const Json&) {
                   stop();
                   return Json::object();
                 }});
  commands_.add({"camera.center_roi",
                 "Move a camera's hardware ROI so the eye is in its middle: {\"camera\": N}; without \"camera\", every "
                 "camera's, answering {\"cameras\": [...]} with what was done for each (a camera that shows no single eye or "
                 "whose ROI can't move is \"skipped\", one that could not be centered has an \"error\"). Finds the pupil with "
                 "find_pupil, which reads no setting and no size, in the frame the pipeline has, else in a full-sensor frame if the "
                 "source can take one, else at the last tracked pupil; each answer says which (\"from\") and the level.",
                 StateSet::all(), [this](const Json& p) { return p.contains("camera") ? center_roi(p.value("camera", 0)) : center_rois(); }});
  commands_.add({"pupil.measure_threshold",
                 "Write into a pupil threshold the gray level the pupil is found at in the picture the eye's camera gives now: "
                 "{\"setting\": \"pipeline.pupil.threshold.left\"} (the eye's and view's own); without \"setting\", every eye's "
                 "(and view's), answering {\"settings\": [...]} with what was done for each (an eye no camera shows is \"skipped\", "
                 "one with no pupil in its picture has an \"error\" and keeps its value). The level is the middle, on a logarithmic "
                 "scale, of the range of levels over which the same pupil is found (find_pupil: no size and no other setting is read). "
                 "A setting answers {\"setting\", \"value\", \"level_low\", \"level_high\", \"at_edge\"}; with no pupil in the "
                 "picture it refuses, with why, and writes nothing. Once, not dynamic: the value stays a setting.",
                 StateSet::all(), [this](const Json& p) {
                   return p.contains("setting") ? measure_pupil_threshold(p.value("setting", std::string())) : measure_pupil_thresholds();
                 }});
  commands_.add({"glints.reset_threshold",
                 "Put every eye's glint threshold (in each of its views) back to its default, where a glint, which saturates, is taken "
                 "and nothing else is: it reads no picture and searches for no glint. Answers "
                 "{\"settings\": [{\"setting\", \"label\", \"eye\", \"view\", \"value\" | \"error\"}]}.",
                 StateSet::all(), [this](const Json&) { return reset_glint_thresholds(); }});
  commands_.add({"recording.start", "Start recording: {\"name\": session name}.", StateSet{State::Tracking},
                 [this](const Json& p) { return Json{{"folder", start_recording(p.value("name", std::string()))}}; }});
  commands_.add({"recording.stop", "Stop recording.", StateSet{State::Recording}, [this](const Json&) {
                   stop_recording();
                   return Json::object();
                 }});
  commands_.add({"recording.check",
                 "Whether the next recording fits and keeps up: the drive's free space as minutes of recording, how "
                 "fast it writes, a USB or synced drive; level ok, warn or bad, with problems for people.",
                 StateSet::all(), [this](const Json&) { return recording_check(); }, true});

  auto seekable = [this]() -> FrameSource& {
    if (!source_ || !source_->capabilities().seekable) throw CommandError("the source can't seek");
    if (reprocessing_) throw CommandError("reprocessing runs from start to end without scrolling: stop it first");
    return *source_;
  };
  commands_.add({"playback.pause", "Pause playback (the current frame keeps being processed).", running,
                 [seekable](const Json&) {
                   seekable().set_paused(true);
                   return Json::object();
                 }});
  commands_.add({"playback.play", "Resume playback.", running, [seekable](const Json&) {
                   seekable().set_paused(false);
                   return Json::object();
                 }});
  // A seek or step anywhere but the next frame is a jump in the samples: the live path resets the
  // steps that keep state, and marks the sample (SampleInfo::discontinuity).
  commands_.add({"playback.seek", "Seek: {\"position\": frame}.", running, [this, seekable](const Json& p) {
                   auto& s = seekable();
                   const auto to = p.at("position").get<std::int64_t>();
                   if (to != s.position() + 1) seeks_.fetch_add(1, std::memory_order_relaxed);
                   s.seek(to);
                   return Json::object();
                 }});
  commands_.add({"playback.step", "Step: {\"frames\": n} (negative goes back).", running, [this, seekable](const Json& p) {
                   auto& s = seekable();
                   s.set_paused(true);
                   const int frames = p.value("frames", 1);
                   if (frames != 1) seeks_.fetch_add(1, std::memory_order_relaxed);
                   s.seek(s.position() + frames);
                   return Json::object();
                 }});
  commands_.add({"event.add",
                 "Add a mark to the log: {\"message\": text}, \"source\": who says it (default remote). A mark keeps the "
                 "frame it was made on, and is replayed there with the recording.",
                 StateSet::all(), [this](const Json& p) {
                   Event e;
                   e.frame_number = timeline_frame();
                   e.source = "mark";
                   e.message = p.at("message").get<std::string>();
                   e.data = {{"from", p.value("source", std::string("remote"))}};
                   add_event(std::move(e));
                   return Json::object();
                 }});
  // Settings changed by a command count as the caller's: an interface's (remote.hello) or a
  // script's (ENGINE-SPEC 5.3, 5.5).
  commands_.add({"settings.set",
                 "Change a setting: {\"path\": ..., \"value\": ...}; or several as one change (a group's parts): "
                 "{\"values\": {path: value, ...}}, all applied or none. rig.cameras, the rig's count, first makes the "
                 "source again with that many cameras (idle only; a camera type's own limit refuses with the reason).",
                 StateSet::all(), [this](const Json& p) {
                   const Json values = p.contains("values") ? p.at("values") : Json{{p.at("path").get<std::string>(), p.at("value")}};
                   auto list = setting_values(values);
                   // The rig's count makes the source again, with that many cameras (PLUGINS-SPEC 8.15): refused, with the reason,
                   // before any other value changes.
                   if (const auto n = std::find_if(list.begin(), list.end(), [](const auto& e) { return e.first == kRigCameras; }); n != list.end()) {
                     if (!std::holds_alternative<std::int64_t>(n->second)) throw CommandError("rig.cameras is a whole number of cameras");
                     const auto cameras = static_cast<int>(std::get<std::int64_t>(n->second));
                     list.erase(n);
                     if (cameras < 1 || cameras > kMaxCameras) throw CommandError("rig.cameras is 1 to " + std::to_string(kMaxCameras));
                     set_camera_count(cameras);
                   }
                   if (!list.empty()) {
                     if (const std::string err = settings_.set(list, CommandRegistry::caller().origin); !err.empty()) throw CommandError(err);
                   }
                   return Json::object();
                 }});
  commands_.add({"settings.describe",
                 "Every setting as the interface shows it: path, label, type, default, range, units, help, live, "
                 "preview, per-eye base and eye, its value and what reset goes back to (profile; null: the default).",
                 StateSet::all(), [this](const Json&) {
                   const auto snap = settings_.snapshot();
                   Json list = Json::array();
                   for (int i = 0; i < snap->size(); ++i) {
                     const ParamDesc& d = snap->desc(i);
                     Json j = describe(d);
                     j["mark"] = to_string(settings_.mark_of(d.path));
                     j["value"] = Settings::value_to_json(snap->value(i));
                     j["profile"] = profile_value(d.path);
                     list.push_back(std::move(j));
                   }
                   return Json{{"version", snap->version()},
                               {"schema", snap->schema()},
                               {"editing", settings_.editing()},
                               {"settings", std::move(list)}};
                 }});
  commands_.add({"settings.begin_edit",
                 "An interactive edit starts (a dragged slider): values set until settings.end_edit apply live, "
                 "and only the start and the final value are logged. {\"path\": ...}.",
                 StateSet::all(), [this](const Json& p) {
                   settings_.begin_edit(p.at("path").get<std::string>());
                   return Json::object();
                 }});
  commands_.add({"settings.end_edit", "The interactive edit of a setting ends: {\"path\": ...}.", StateSet::all(),
                 [this](const Json& p) {
                   settings_.end_edit(p.at("path").get<std::string>());
                   return Json::object();
                 }});
  commands_.add({"settings.reset",
                 "A setting back to the profile's value, or its default if the profile doesn't set it: "
                 "{\"path\": ...}; a per-eye setting's base path resets both eyes, a group's path all its parts, "
                 "as one change. Returns the values set.",
                 StateSet::all(), [this](const Json& p) {
                   const std::string path = p.at("path").get<std::string>();
                   const auto snap = settings_.snapshot();
                   Json values = Json::object();
                   std::vector<std::pair<std::string, Value>> list;
                   for (int i = 0; i < snap->size(); ++i) {
                     const ParamDesc& d = snap->desc(i);
                     const bool in_group = d.group && (d.group->path == path || d.group->base == path);
                     if (d.path != path && d.base != path && !in_group) continue;
                     const Json target = profile_value(d.path);
                     Value v = d.default_value;
                     if (target.is_boolean()) v = target.get<bool>();
                     else if (target.is_number_integer() && d.type == ParamType::Int) v = target.get<std::int64_t>();
                     else if (target.is_number()) v = target.get<double>();
                     else if (target.is_string()) v = target.get<std::string>();
                     list.emplace_back(d.path, v);
                     values[d.path] = Settings::value_to_json(v);
                   }
                   if (values.empty()) throw CommandError("unknown setting " + path);
                   if (const std::string err = settings_.set(list, CommandRegistry::caller().origin); !err.empty()) {
                     throw CommandError(err);
                   }
                   return Json{{"values", values}};
                 }});
  commands_.add({"settings.declare",
                 "Declare a setting of the interface's own, under ui. (as settings.describe gives them: path, type, "
                 "default, help, choices…). Profiles keep it like any other.",
                 StateSet::all(), [this](const Json& p) {
                   ParamDesc d;
                   try {
                     d = param_from_json(p);
                   } catch (const std::exception& e) {
                     throw CommandError(e.what());
                   }
                   if (d.path.rfind("ui.", 0) != 0) throw CommandError("an interface declares settings under ui. only");
                   d.base.clear();
                   d.eye = -1;
                   try {
                     settings_.declare(std::move(d));
                   } catch (const std::invalid_argument& e) {
                     throw CommandError(e.what());
                   }
                   return Json::object();
                 }});
  commands_.add({"settings.get", "Read settings: {\"path\": ...} or all.", StateSet::all(), [this](const Json& p) {
                   Json all = settings_.to_json();
                   if (p.contains("path")) return all.at(p.at("path").get<std::string>());
                   return all;
                 }});
  commands_.add({"settings.save", "Save all settings to a JSON file: {\"file\": path}.", StateSet::all(),
                 [this](const Json& p) {
                   std::ofstream out(p.at("file").get<std::string>());
                   if (!out) throw CommandError("can't write the file");
                   out << Json{{"openiris2_settings", kSettingsFileVersion}, {"values", settings_.to_json()}}.dump(2) << '\n';
                   return Json::object();
                 }});
  commands_.add({"settings.load", "Load settings from a JSON file: {\"file\": path}.", StateSet::all(),
                 [this](const Json& p) {
                   std::ifstream in(p.at("file").get<std::string>());
                   if (!in) throw CommandError("can't read the file");
                   Json j = Json::parse(in);
                   // A settings file of another version is refused; a bare map of values (a profile's `settings`) has none.
                   if (j.is_object() && j.contains("openiris2_settings") && j["openiris2_settings"] != kSettingsFileVersion) {
                     throw CommandError("\"openiris2_settings\" is " + j["openiris2_settings"].dump() + ": this build reads version " +
                                        std::to_string(kSettingsFileVersion));
                   }
                   Json values = j.contains("values") ? j["values"] : j;
                   // The rig's count first, as settings.set does: it makes the source again with that many cameras.
                   if (values.is_object() && values.contains(kRigCameras)) {
                     if (!values[kRigCameras].is_number_integer()) throw CommandError("rig.cameras is a whole number of cameras");
                     const int cameras = values[kRigCameras].get<int>();
                     values.erase(kRigCameras);
                     if (cameras < 1 || cameras > kMaxCameras) throw CommandError("rig.cameras is 1 to " + std::to_string(kMaxCameras));
                     set_camera_count(cameras);
                   }
                   auto problems = settings_.load_json(values, ChangeOrigin::Profile);
                   return Json{{"problems", problems}};
                 }});
  commands_.add({"processing.run",
                 "Reprocess from start to end, as fast as possible, every frame once, into a new session without raw "
                 "video (SPEC 16.5): {\"path\": a recording, as playback.open takes it} or {\"files\": [one video per camera]}, "
                 "or what's open; "
                 "optional \"name\" (default \"reprocessed\"), \"profile\" (loaded first), \"as_recorded\". A "
                 "recording keeps its frame numbers and times (a file a plugin reads, its own). While a file plays (not "
                 "recording): stops it and reprocesses it, with the settings and calibration in effect (SPEC 16.9). "
                 "Long: returns the folder when started; \"finished\" in status says when it's done.",
                 StateSet{State::Idle, State::Error, State::Tracking},
                 [this](const Json& p) { return Json{{"folder", reprocess(p)}}; }});
  commands_.add({"status", "Engine statistics, and `clock`: the engine's clock against the set time, {\"offset\", \"rate\"} (null before the first set): "
                 "a program that lines data up with its own clock converts the samples' and events' `time` by it: host = time + offset + rate * time (SPEC 9.5).",
                 StateSet::all(), [this](const Json&) {
                   Json j = stats_json();
                   j["clock"] = clock_json();
                   return j;
                 },
                 true});
  commands_.add({"version", "This build: {version, commit, dirty, build} (SPEC 5.1).", StateSet::all(),
                 [](const Json&) {
                   return Json{{"version", std::string(version())}, {"commit", std::string(git_commit())},
                               {"dirty", built_dirty()}, {"build", build_id()}};
                 },
                 true});
  // What an interface shows that isn't a setting (ENGINE-SPEC 5.6, 5.7).
  commands_.add({"profile.status",
                 "The profile in use: {\"current\", \"built_in\", \"unsaved\" (what changed since it was loaded or saved), "
                 "\"adjust\" (the subject parameters of the Adjust tab), \"monitor_panels\", \"values\" (the settings it "
                 "sets: what reset goes back to), \"description\" (as written now), \"video_only\" (the profile can only play "
                 "files), \"start_refused\" (why tracking.start would be refused now, empty if it would not)}.",
                 StateSet::all(), [this](const Json&) {
                   const std::string current = current_profile();
                   bool built_in = current == kAsRecordedProfile;  // read-only, like the built-in ones
                   for (const auto& p : built_in_profiles()) built_in = built_in || p.value("name", "") == current;
                   return Json{{"current", current},
                               {"built_in", built_in},
                               {"unsaved", unsaved_changes()},
                               {"adjust", adjust_parameters()},
                               {"monitor_panels", monitor_panels()},
                               {"values", profile_values()},
                               {"description", current_description()},
                               {"video_only", video_only()},
                               {"start_refused", start_refused()}};
                 }});
  commands_.add({"monitor.panels",
                 "The Monitor panels: {\"panels\": [names]} sets them for this session (saved with the profile), "
                 "{\"axes\": {panel: {\"span\": fixed range, \"center\": fixed middle}}} their y axes (a panel not "
                 "listed fits its data); without them, returns them. With the kinds of panels there are, and the lines "
                 "each panel in use plots: its trace column, its name and whose it is ({\"column\", \"label\", "
                 "\"eye\"}; a panel can also be an output's ID).",
                 StateSet::all(), [this](const Json& p) {
                   if (p.contains("panels")) {
                     if (!p["panels"].is_array()) throw CommandError("panels must be a list of panel names");
                     set_monitor_panels(p["panels"].get<std::vector<std::string>>());
                   }
                   if (p.contains("axes")) set_monitor_axes(p["axes"]);
                   return Json{{"panels", monitor_panels()}, {"axes", monitor_axes()}, {"offered", panel_offered_json()},
                               {"info", panel_info_json_in_use()}, {"lines", panel_lines_json()}};
                 }});
  commands_.add({"outputs.describe", "The output definitions of this build, as written (PLUGINS-SPEC 11.1).",
                 StateSet::all(), [](const Json&) { return Json{{"definitions", output_definitions()}}; }});
  commands_.add({"outputs.produced", "The outputs the steps in use produce.", StateSet::all(),
                 [this](const Json&) { return Json{{"outputs", produced_outputs()}}; }});
  commands_.add({"recording.columns", "The columns the next recording's samples file will have.", StateSet::all(),
                 [this](const Json&) {
                   Json names = Json::array();
                   for (const auto& c : record_columns()) names.push_back(c.name);
                   return Json{{"columns", names}};
                 }});
  commands_.add({"samples.layout",
                 "How samples are laid out (ENGINE-SPEC 5.9): {\"layout\": {views, producers, entries, generation}}, "
                 "null while the steps don't fit together. A client lays its samples out the same way to read full "
                 "samples (remote.subscribe images with sample: full).",
                 StateSet::all(), [this](const Json&) {
                   SampleLayoutPtr layout;
                   {
                     std::lock_guard lock(profile_mutex_);
                     layout = layout_;
                   }
                   return Json{{"layout", layout ? describe_layout(*layout) : Json(nullptr)}};
                 }});
  // History (ENGINE-SPEC 5.10): what an interface shows when it connects.
  commands_.add({"traces.recent",
                 "The traces kept (live, 60 s; a file, 40 s of it either side of the frame shown), in the order "
                 "they arrived: {\"seconds\": the last seconds of the set time, from the newest row back (what a plot draws), "
                 "or \"from\" and \"until\": the rows whose set time is in between (a paused plot scrolled back or zoomed: a short "
                 "span comes at full resolution), or \"since\": a frame set's number, the rows of the sets after it (to ask for what is new; default: all; "
                 "one beyond the newest is a run that started again: all), "
                 "\"max_points\": thinned evenly (default 4000), \"columns\": [names] (default: all kept)}. Returns "
                 "{\"time\": [...], \"frame_number\": [...], \"file_t\": [...], \"position\": [...], \"columns\": {name: [...]}}, null "
                 "where nothing was measured; time: each row's set time in seconds from the source's first set (the real time of the "
                 "measurement, what a plot draws by); frame_number: its frame set's number (the key for since); "
                 "file_t and position: while a file plays, each row's time and frame in it (null and -1 live).",
                 StateSet::all(), [this](const Json& p) {
                   const auto max_points = static_cast<std::size_t>(std::max(1, p.value("max_points", 4000)));
                   const Traces tr = p.contains("seconds") ? trace_last(p.value("seconds", 0.0), max_points)
                                     : p.contains("until") ? trace_between(p.value("from", -1e300), p["until"].get<double>(), max_points)
                                                           : trace_since(p.value("since", -1e300), max_points);
                   std::vector<std::string> wanted = p.value("columns", std::vector<std::string>{});
                   Json columns = Json::object();
                   for (std::size_t k = 0; k < tr.names.size(); ++k) {
                     if (!wanted.empty() && std::find(wanted.begin(), wanted.end(), tr.names[k]) == wanted.end()) continue;
                     Json values = Json::array();
                     for (float v : tr.columns[k]) values.push_back(std::isnan(v) ? Json(nullptr) : Json(v));
                     columns[tr.names[k]] = std::move(values);
                   }
                   Json file_t = Json::array();
                   for (double f : tr.file_t) file_t.push_back(std::isnan(f) ? Json(nullptr) : Json(f));
                   return Json{{"time", tr.time}, {"frame_number", tr.frame_number}, {"file_t", std::move(file_t)}, {"position", tr.position}, {"columns", std::move(columns)}};
                 }});
  commands_.add({"events.recent",
                 "The recent events (the last 500), as event notifications give them: {\"since\": engine time} for "
                 "the ones after it.",
                 StateSet::all(), [this](const Json& p) {
                   const double since = p.value("since", -1e300);
                   Json out = Json::array();
                   for (const auto& e : recent_events()) {
                     if (e.host_time > since) out.push_back(event_json(e));
                   }
                   return Json{{"events", std::move(out)}};
                 }});
  commands_.add({"log.recent", "The program's log: where it's written, and its last lines ({\"lines\": N}, default 200).",
                 StateSet::all(), [](const Json& p) {
                   const auto n = p.is_object() ? p.value("lines", 200) : 200;
                   return Json{{"path", log_path().string()}, {"lines", recent_log_lines(static_cast<std::size_t>(std::max(0, n)))}};
                 }});

  // Queries (ENGINE-SPEC 6.1): asked without parameters they change nothing, so they aren't logged
  // as events, and an interface can ask for them every frame.
  commands_.set_queries({"pipeline.list", "pipeline.timing", "analysis.list", "calibration.list", "calibration.status", "calibration.check",
                         "calibration.placing", "calibration.preview", "calibration.refining", "calibration.fixations", "models.list",
                         "profile.list", "recording.outputs", "source.describe", "components.describe", "plugins.list",
                         "settings.describe", "profile.status", "monitor.panels", "outputs.describe",
                         "outputs.produced", "recording.columns", "samples.layout", "log.recent"});
  // Playback and reprocessing run only on the engine's computer (SPEC 16.6, ENGINE-SPEC 7.3).
  commands_.set_local_only({"playback.videos", "playback.open", "playback.inspect", "playback.close", "playback.pause",
                            "playback.play", "playback.seek", "playback.step", "processing.run"});
  // The scripts' API (#81, docs/interfaces.md): what a script may rely on after 0.2. A name here
  // only gets added to, never renamed or removed (#80); every other command is the app-to-engine
  // protocol, `changing`. The list is checked against docs/interfaces/promised.txt (test_interfaces.cpp).
  commands_.set_stable({"status", "version", "tracking.start", "tracking.stop", "recording.start", "recording.stop", "event.add",
                        "settings.get", "settings.set", "profile.list", "profile.load", "profile.save", "profile.delete",
                        "profile.rename", "calibration.start", "calibration.stop", "calibration.status", "calibration.save",
                        "calibration.load",
                        // The second batch, from the inventory (#62): what a script reads or sets besides tracking.
                        "settings.describe", "settings.save", "settings.load", "settings.reset", "recording.outputs",
                        "recording.columns", "recording.check",
                        // The third batch (#62): the profile in use and the log's last lines.
                        "profile.status", "log.recent"});
}

}  // namespace oi
