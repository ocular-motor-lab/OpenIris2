#include "openiris/head_angles.hpp"
#include "openiris/monitor.hpp"
#include "openiris/sample_codec.hpp"
#include "openiris/component_catalog.hpp"
#include "openiris/tracker.hpp"
#include "openiris/log.hpp"
#include "openiris/app_folders.hpp"
#include "openiris/plugin_loader.hpp"
#include "openiris/rig.hpp"
#include "openiris/version.hpp"
#include "openiris/steps.hpp"

#include <algorithm>
#include <cstdio>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <sstream>

#include "openiris/clock.hpp"
#include "openiris/eye_model.hpp"
#include "openiris/simulated_subject.hpp"
#include "openiris/synthetic.hpp"
#include "openiris/pupil.hpp"
#include "openiris/video_source.hpp"

namespace oi {

namespace fs = std::filesystem;

namespace {

constexpr double kHistorySeconds = 10.0;
// What a recording writes besides the camera videos (samples, events, frame lists, shapes): a
// generous bound, bytes per second.
constexpr double kRecordingDataRate = 200e3;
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

  settings_.declare_double("engine.pool_seconds", 1.0, 0.1, 10.0, "s",
                           "Frames kept in memory, in seconds of all cameras: absorbs disk hiccups while recording.",
                           false);
  // Debug mode (PLUGINS-SPEC 10): the steps' debug images, drawn only while it's on and someone on
  // this computer looks at one. This computer's, not a profile's.
  {
    ParamDesc debug;
    debug.path = std::string(kDebugMode);
    debug.label = "Debug mode";
    debug.type = ParamType::Bool;
    debug.default_value = false;
    debug.help = "Shows the Debug tab: pictures the steps make of their own workings (the iris as torsion reads it), each "
                 "made only while it's open there. Only on this computer: never recorded or sent.";
    settings_.declare(std::move(debug));
  }
  settings_.declare_double("engine.live_spin", 2.0, 0.0, 20.0, "ms",
                           "How long the live threads spin before sleeping while waiting for a frame. Spinning keeps a core busy "
                           "but avoids wake-up delays of up to milliseconds (0 saves power).",
                           false);
  // Which camera shows each eye comes from what each camera sees (cameras.<N>.sees, declared with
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
  // The subject's iris width (PLUGINS-SPEC 8.13): the core's, whatever the profile.
  declare_subject(settings_);
  // Where calibration targets are shown (the display model, PLUGINS-SPEC 8.2): the interface's
  // target window, or a remote client that shows them itself.
  {
    ParamDesc monitor;  // a screen's number names it: typed (UI-SPEC 13.3)
    monitor.path = "calibration.display.monitor";
    monitor.type = ParamType::Int;
    monitor.default_value = std::int64_t{0};
    monitor.min = 0;
    monitor.max = 16;
    monitor.help = "Screen for the targets: 0 picks a second screen if there is one; 1, 2… a given screen.";
    monitor.typed = true;
    monitor.named = {{std::int64_t{0}, "A second screen if there is one"}};
    settings_.declare(std::move(monitor));
  }
  (void)declare_display_distance(settings_);
  settings_.declare_double("calibration.display.width", 0, 0, 5000, "mm",
                           "The screen's visible width (0: as the screen reports it).");
  // Which eyes see a procedure's targets (PLUGINS-SPEC 20.4): one choice for the whole run.
  {
    ParamDesc eyes;
    eyes.path = "calibration.eyes";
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
  settings_.declare_bool("recording.raw_video", true, "Record the raw frames of every camera.");
  settings_.declare_choice("recording.video_format", "oivid", {"oivid", "mkv", "mp4"},
                           "The camera videos' format. oivid: lossless and fastest, OpenIris's own. mkv: FFV1, lossless "
                           "and standard (Python, VLC). mp4: H.264, lossy, opens everywhere (MATLAB, QuickTime). mkv and "
                           "mp4 need ffmpeg and must keep up with the cameras; openiris2-convert converts afterwards.");
  settings_.declare_bool("recording.shapes", true,
                         "Record the recorded outputs' shapes (contours, outlines, embeddings) in "
                         "their own file.");
  settings_.declare_int("recording.compression_level", 1, -7, 19, "",
                        "zstd level for .oivid raw frames: 1 is the fastest that compresses well; below 0 faster still, "
                        "for noisy images at high rates, with bigger files.");
  settings_.declare_int("recording.keep_free_mb", 1000, 0, 100000000, "MB",
                        "A recording stops by itself when its disk has less free than this (or than ten seconds of "
                        "recording), so its files close whole instead of being cut off by a full disk.");

  settings_.set_static_gate([this] {
    const State s = states_.state();
    return s == State::Idle || s == State::Error;
  });
  settings_.set_event_sink([this](const std::string& m) { add_event("settings", m); });
  // What a settings change changes for an interface (ENGINE-SPEC 5.2): declarations; the profile's
  // unsaved changes; the source's cameras and eyes; the recording's columns.
  settings_.on_change([this](const SettingsChange& c) {
    std::vector<std::string> topics;
    auto add = [&](const char* t) {
      if (std::find(topics.begin(), topics.end(), t) == topics.end()) topics.emplace_back(t);
    };
    if (c.schema) add("settings.schema");
    // The rig a person edited is kept for those cameras on this computer (PLUGINS-SPEC 8.9).
    if (c.origin == ChangeOrigin::Ui || c.origin == ChangeOrigin::Remote) {
      std::vector<int> cameras;
      bool shared = false;
      for (const auto& [path, value] : c.values) {
        constexpr std::string_view kCam = "rig.camera";
        if (path == kRigLights || path == kRigLightsFixedTo) shared = true;
        if (path.rfind(kCam, 0) != 0) continue;
        const int cam = std::atoi(path.c_str() + kCam.size());
        if (std::find(cameras.begin(), cameras.end(), cam) == cameras.end()) cameras.push_back(cam);
      }
      if (!cameras.empty() || shared) save_rig_edits(cameras, shared);
    }
    // The cameras' model is made from the rig's settings (PLUGINS-SPEC 8.14): again when they change.
    bool rig = c.schema;
    for (const auto& [path, value] : c.values) rig = rig || path.rfind("rig.", 0) == 0;
    if (rig) update_camera_model();
    for (const auto& [path, value] : c.values) {
      // Debug mode off: no debug image is made from the next frame (PLUGINS-SPEC 10).
      if (path == kDebugMode && std::holds_alternative<bool>(value) && !std::get<bool>(value)) {
        std::lock_guard lock(debug_mutex_);
        if (debug_images_) debug_images_->forget();
      }
      if (path == "recording.folder" && std::holds_alternative<std::string>(value)) warn_if_synced(std::get<std::string>(value));
      add("profile");
      if (path.rfind("cameras.", 0) == 0 || path.rfind("eyes.", 0) == 0 || path.rfind("source.", 0) == 0 ||
          path.rfind("rig.", 0) == 0) {
        add("source");
      }
      if (path.rfind("recording.", 0) == 0) add("recording");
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
  use_source(std::make_unique<SyntheticEyeSource>());
  register_commands();
  profile_baseline_ = profile_content();
}

Tracker::~Tracker() {
  refine_stop_ = true;
  join_refining();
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
    if (s.name == name) return true;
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

/// Where a step's settings are: "pipeline.<id>.", "calibration.<id>.", "analysis.<id>.".
std::string step_prefix(StepGroup g, const std::string& id) {
  const char* list = g == StepGroup::Calibration ? "calibration." : g == StepGroup::Analysis ? "analysis." : "pipeline.";
  return list + id + ".";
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
  if (s != State::Idle && s != State::Error) throw CommandError("stop tracking before changing the pipeline");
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
  try {
    if (pipeline) make_pipelines();
    if (calibration) make_calibrations();
    if (analysis) make_analysis();
    declare_plugins();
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
    if (!p->causal()) throw CommandError("\"" + p->name() + "\" needs future samples: it can only run offline");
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
  // and the cameras' model, every source's, which the core makes from the rig's settings
  // (PLUGINS-SPEC 8.14, update_camera_model()).
  bool source_writes = false;
  auto declare_source = [&](int k) -> std::optional<ComponentDeclaration> {
    if (!source_) return std::nullopt;
    Declarations d(settings_, "source." + source_->name() + ".", kSourceStep, k);
    source_->declare(d);
    source_writes = !d.declaration().provides.empty();
    // The cameras' images (PLUGINS-SPEC 3.2), as each camera sees: what eye and frame-set steps read.
    for (const auto& image : camera_images(*source_, *settings_.snapshot())) {
      if (const OutputDef* def = OutputCatalog::instance().find(image.id)) d.provide(*def, image.note);
    }
    (void)d.provide<out::ModelCamera>(
        "Each camera: its lens, its pose from the point between the eyes, whether it sees through a mirror, what "
        "it's fixed to, and the lights; typed in (Settings, Rig) or the source's.");
    return d.take();
  };
  bool with_source = false;
  {
    int k = 0;
    if (auto decl = declare_source(k)) {
      source_step_ = {kSourceStep, source_->name(), Json::object()};
      first.push_back(std::move(*decl));
      refs.push_back({StepGroup::Source, 0});
      with_source = true;
      ++k;
    }
    for (std::size_t i = 0; i < frameset_stages_.size(); ++i) {
      Declarations d(settings_, "pipeline." + frameset_steps_[i].id + ".", frameset_steps_[i].id, k++);
      frameset_stages_[i]->declare(d);
      first.push_back(d.take());
      refs.push_back({StepGroup::FrameSet, static_cast<int>(i)});
    }
    if (!pipelines_.empty()) {
      const auto model = pipelines_[0]->stages();
      for (std::size_t i = 0; i < model.size(); ++i) {
        Declarations d(settings_, "pipeline." + eye_steps_[i].id + ".", eye_steps_[i].id, k++);
        model[i]->declare(d);
        first.push_back(d.take());
        refs.push_back({StepGroup::Eye, static_cast<int>(i)});
      }
    }
    for (std::size_t i = 0; i < calibrations_.size(); ++i) {
      Declarations d(settings_, "calibration." + calibration_steps_[i].id + ".", calibration_steps_[i].id, k++);
      calibrations_[i]->declare(d);
      first.push_back(d.take());
      refs.push_back({StepGroup::Calibration, static_cast<int>(i)});
    }
    for (std::size_t i = 0; i < analysis_.size(); ++i) {
      Declarations d(settings_, "analysis." + analysis_steps_[i].id + ".", analysis_steps_[i].id, k++, true);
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
    Declarations d(settings_, "pipeline." + frameset_steps_[i].id + ".", frameset_steps_[i].id, k++);
    frameset_stages_[i]->declare(d);
    frameset_past.emplace_back(d.declaration().past_ms, d.declaration().past_setting);
    decls.push_back(d.take());
  }
  // One instance per view, one declaration: the instances share their producer index.
  const auto model = pipelines_.empty() ? std::vector<Stage*>{} : pipelines_[0]->stages();
  std::vector<std::vector<DebugImageDef>> eye_debug;  // each eye step's debug images, in the order they run
  auto declare_eye_steps = [&](std::size_t from, std::size_t to) {
    for (std::size_t i = from; i < to && i < model.size(); ++i) {
      const std::string prefix = "pipeline." + eye_steps_[i].id + ".";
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
  for (std::size_t i = 0; i < calibrations_.size(); ++i) {
    Declarations d(settings_, "calibration." + calibration_steps_[i].id + ".", calibration_steps_[i].id, k++);
    calibrations_[i]->declare(d);
    decls.push_back(d.take());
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
    Declarations d(settings_, "analysis." + analysis_steps_[i].id + ".", analysis_steps_[i].id, k++, true);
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
        problems.push_back(d.step + " reads ahead, so it runs after its frame's images are gone: it can't use the " +
                           in.def->id);
      }
    }
  }
  // Color (SPEC 8.1): the source keeps it only when a step reads it. One that needs it, on cameras
  // that give only luminance, is a step whose input nothing provides (the layout says so).
  bool color = false;
  for (const auto& d : decls) {
    for (const auto& in : d.inputs) color = color || in.def->id == "color";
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
  plan_traces();  // the samples' layout changed: where each trace column is
}

// ---- Traces (ENGINE-SPEC 5.10) ----

// Which column each channel of the traces holds, and where the live path finds it.
struct Tracker::TracePlan {
  std::vector<std::string> names;  // channel k's column
  SampleLayoutPtr layout;          // the layout `table` was made for
  std::optional<SampleTable> table;
  std::vector<int> source;  // channel k: a column of `table`, or -1 - i for the head's angle i, or kNone
  bool head = false;        // some channel is a head angle
  mutable std::vector<double> scratch;  // the table's numbers: the live thread's alone
  // The channels whose column a step that reads ahead makes (PLUGINS-SPEC 23.3): filled in later,
  // by that step's thread (fill_late_traces), with numbers of its own.
  std::vector<int> late;
  mutable std::vector<double> late_scratch;
  static constexpr int kNone = -100;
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
  std::vector<std::string> outputs = {"oi/pupil/center", "oi/pupil/size", "oi/gaze/angles", "oi/gaze/conjugate_angles"};
  for (const auto& panel : panels) {
    const PanelKind* kind = find_panel_kind(panel);
    const std::string output = kind ? kind->output : panel;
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
    if (const int h = head_angle_index(name); h >= 0) {
      src = -1 - h;
      plan->head = true;
    } else if (plan->table) {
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
    for (const auto& o : d.provides) views = views || o.def->id == "views";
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

std::vector<EyeRegion> Tracker::views() const {
  const auto snap = settings_.snapshot();
  auto num = [&](const std::string& path) {
    const int i = settings_.index_of(path);
    return i < 0 ? 0 : static_cast<int>(std::get<std::int64_t>(snap->value(i)));
  };
  const auto cams = source_->cameras();
  const auto from_source = source_->views();
  // What a camera sends: its hardware ROI (source.<name>.camera<N>.roi.*, UI-SPEC 5.2), kept
  // within the sensor; the whole sensor without one. The ROI is the camera's, fixed for consistent
  // videos and frame rate; the eye regions are where the eye steps look within it.
  auto sends = [&](int c) {
    const auto& cam = cams[static_cast<std::size_t>(c)];
    const Rect sensor{0, 0, cam.width, cam.height};
    const std::string p = "source." + source_->name() + ".camera" + std::to_string(c) + ".roi.";
    const Rect roi{num(p + "x"), num(p + "y"), num(p + "width"), num(p + "height")};
    if (roi.width <= 0 || roi.height <= 0 || sensor.width <= 0 || sensor.height <= 0) return sensor;
    const int w = std::min(roi.width, sensor.width), h = std::min(roi.height, sensor.height);
    return Rect{std::clamp(roi.x, 0, sensor.width - w), std::clamp(roi.y, 0, sensor.height - h), w, h};
  };
  // Every camera that sees an eye gives it a view (PLUGINS-SPEC 19.4); a camera that sees both
  // eyes, or the face, gives both a view, in two regions (or as a frame-set stage finds them).
  std::vector<EyeRegion> eyes[kEyeCount];
  std::vector<EyeRegion> together;  // views of both eyes at once, after the eyes'
  const int given = views_given_.load();
  for (int c = 0; c < static_cast<int>(cams.size()); ++c) {
    const int i = settings_.index_of("cameras." + std::to_string(c) + ".sees");
    const std::string sees = i < 0 ? default_camera_view(c) : std::get<std::string>(snap->value(i));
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
        const int x0 = std::max(set.x, sent.x), y0 = std::max(set.y, sent.y);
        const int x1 = std::min(set.x + set.width, sent.x + sent.width);
        const int y1 = std::min(set.y + set.height, sent.y + sent.height);
        set = x1 > x0 && y1 > y0 ? Rect{x0, y0, x1 - x0, y1 - y0} : Rect{};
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
        r.region = src->region;  // the source's (a recording's regions, a rendered rig's halves)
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

std::string Tracker::default_camera_view(int camera) const { return camera_view_of(*source_, camera); }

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
  Json out = {{"id", source_ ? source_->name() : std::string()}, {"outputs", Json::array()}, {"cameras", Json::array()}};
  if (!source_) return out;
  const auto snap = settings_.snapshot();
  const auto cams = source_->cameras();
  for (int c = 0; c < static_cast<int>(cams.size()); ++c) {
    std::string view = camera_view_of(*source_, c);
    const int i = settings_.index_of("cameras." + std::to_string(c) + ".sees");
    if (i >= 0) {
      if (const auto* v = std::get_if<std::string>(&snap->value(i))) view = *v;
    }
    const CameraInfo& cam = cams[static_cast<std::size_t>(c)];
    // What an interface needs to draw it (ENGINE-SPEC 5.7): its sensor's size, its rate, its role.
    out["cameras"].push_back({{"name", cam.name},
                              {"sees", view},
                              {"role", to_string(cam.role)},
                              {"width", cam.width},
                              {"height", cam.height},
                              {"frame_rate", cam.frame_rate},
                              {"color", cam.color}});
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
    if (const int i = settings.index_of("cameras." + std::to_string(c) + ".sees"); i >= 0) {
      if (const auto* v = std::get_if<std::string>(&settings.value(i))) view = *v;
    }
    if (view == "nothing") continue;
    const CameraInfo& cam = cams[static_cast<std::size_t>(c)];
    if (view.find("eye") != std::string::npos) add("image", cam.name + ": " + view);
    else add("frame/" + view, cam.name);
    if (cam.color) add("color", cam.name);
  }
  return out;
}

std::string camera_view_of(const FrameSource& source, int camera) {
  const auto cams0 = source.cameras();
  if (camera < static_cast<int>(cams0.size()) && cams0[static_cast<std::size_t>(camera)].role == FrameRole::Face) return "face";
  bool left = false, right = false;
  for (const auto& v : source.views()) {
    if (v.camera != camera) continue;
    left = left || v.eye == Eye::Left;
    right = right || v.eye == Eye::Right;
  }
  if (left && right) return "both eyes";
  if (left) return "left eye";
  if (right) return "right eye";
  const auto cams = source.cameras();
  if (camera < static_cast<int>(cams.size())) {
    if (cams[static_cast<std::size_t>(camera)].role == FrameRole::Scene) return "scene";
    if (cams[static_cast<std::size_t>(camera)].role == FrameRole::Retina) return "retina";
  }
  return "nothing";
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
/// A window a step declared (PLUGINS-SPEC 23.3, 23.7 decision 4): its ms, or one of its own
/// settings' (a number in ms), as `settings` has it. 0 when neither says a positive length.
double window_ms(double ms, const std::string& setting, const SettingsSnapshot& settings) {
  double w = ms;
  if (!setting.empty()) {
    w = 0.0;
    if (const int i = settings.index_of(setting); i >= 0) {
      const Value& v = settings.value(i);
      if (std::holds_alternative<double>(v)) w = std::get<double>(v);
      if (std::holds_alternative<std::int64_t>(v)) w = static_cast<double>(std::get<std::int64_t>(v));
    }
  }
  return std::isfinite(w) && w > 0 ? w : 0.0;
}
}  // namespace

Json Tracker::pipeline_list() const {
  Json available = Json::array();
  for (const auto& s : FrameSetStageRegistry::instance().all()) {
    available.push_back({{"name", s.name}, {"description", s.description}, {"scope", "frameset"}});
  }
  for (const auto& s : StageRegistry::instance().all()) {
    available.push_back({{"name", s.name}, {"description", s.description}, {"scope", "eye"}});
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
  const auto snap = settings_.snapshot();
  bool on_file = false;
  {
    std::lock_guard lock(profile_mutex_);
    on_file = playback_.has_value();
  }
  const auto produced = produced_outputs();
  Json calibrations = Json::array();
  // Which eyes the next run's targets are for (PLUGINS-SPEC 20.4): calibration.eyes.
  const std::string eyes = std::get<std::string>(snap->value(settings_.index_of("calibration.eyes")));
  for (const auto& c : calibrations_) {
    Json procs = Json::array();
    for (const auto& p : c->procedures(*snap)) {
      Json targets = Json::array();
      for (const auto& t : p.targets) targets.push_back({t.h, t.v});
      Json proc = {{"id", p.id},
                   {"name", p.name},
                   {"description", p.description},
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
      if (p.by_hand) proc["by_hand"] = true;  // no targets: placed on a frame (PLUGINS-SPEC 8.8.1)
      if (p.refines) proc["refines"] = true;  // no targets: refined as the frames come (PLUGINS-SPEC 8.8.4)
      procs.push_back(std::move(proc));
    }
    calibrations.push_back({{"name", c->name()}, {"procedures", procs}});
  }
  Json models = Json::array();
  for (const auto& m : models_.all()) models.push_back(m->to_json());
  // What the core gives that steps read like models, not fitted: the cameras' model (PLUGINS-SPEC
  // 8.14), with where the rig came from and its values (an interface draws the eye model through it).
  Json given = Json::array();
  for (const auto& m : models_.given()) given.push_back(m->to_json());
  // The subject's iris width, per eye, and what holds it: a model in effect made with it (PLUGINS-SPEC 8.13).
  Json iris = Json::object();
  const auto locks = iris_locks(models_);
  for (int e = 0; e < kEyeCount; ++e) {
    const IrisLock& l = locks[static_cast<std::size_t>(e)];
    Json eye = {{"mm", l.locked() ? l.mm : subject_iris_mm(*snap, e)}};
    if (l.locked()) eye["locked"] = {{"model", l.model}, {"reason", iris_lock_reason(l)}};
    iris[e == 0 ? "left" : "right"] = std::move(eye);
  }
  return {{"calibrations", calibrations}, {"models", models}, {"given", given}, {"subject", {{"iris_mm", iris}}}, {"eyes", eyes}};
}

void Tracker::start_procedure(const std::string& component, const std::string& procedure, const Json& options) {
  const State st = states_.state();
  bool on_file = false;
  {
    std::lock_guard lock(profile_mutex_);
    on_file = playback_.has_value();
  }
  Calibration* found = nullptr;
  for (const auto& c : calibrations_) {
    if (c->name() == component) found = c.get();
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
  if (!info->reference.empty()) {
    teach(component, *info);  // runs the file itself: tracking or not
    return;
  }
  if (!info->needs_model.empty() && !models_.get(info->needs_model)) throw CommandError(info->needs);
  if (on_file && info->targets.size() > 1 && !info->by_hand && !info->refines) {
    // A recorded subject looked at targets whose timing the file doesn't have: the targets are
    // typed in on the subject's fixations (PLUGINS-SPEC 8.8.3). Runs the file itself: tracking or not.
    run_through(component, *info, options.value("window", Json()), true);
    return;
  }
  if (on_file && !info->by_hand && !info->refines && options.contains("window")) {
    // One target over a stretch of the file: the subject looks at it throughout (SPEC 16.9).
    if (info->targets.empty()) info->targets.push_back({0.0, 0.0});
    run_through(component, *info, options["window"], false);
    return;
  }
  if (st != State::Tracking && st != State::Recording) throw CommandError("start tracking before calibrating");
  if (info->by_hand) {
    hold_for_placing(component, *info);
    return;
  }
  if (info->refines) {
    start_refining(component, *info, *found);
    return;
  }
  if (info->targets.empty()) info->targets.push_back({0.0, 0.0});
  // Which eyes see its targets (PLUGINS-SPEC 20.4), one choice for the whole run: binocular, both;
  // left or right, that eye; monocular, each target twice in a row, to the left eye then the right
  // (the PI, 2026-11-20: what slips or drifts over the run falls on both eyes alike).
  const std::string eyes = std::get<std::string>(snap->value(settings_.index_of("calibration.eyes")));
  if (on_file && eyes == "monocular") {
    throw CommandError("on a video or recording one frame is taken: choose binocular, or one eye only");
  }
  std::vector<Target> targets;
  std::vector<TargetEyes> seen;
  for (const Target& t : info->targets) {
    targets.push_back(t);
    seen.push_back(eyes == "monocular" ? TargetEyes::Left : target_eyes(eyes));
    if (eyes != "monocular") continue;
    targets.push_back(t);
    seen.push_back(TargetEyes::Right);
  }
  info->targets = std::move(targets);
  {
    std::lock_guard lock(procedure_mutex_);
    if (run_.active) throw CommandError("a calibration is already running: stop it first");
    run_ = ProcedureRun{};
    run_.active = true;
    run_.component = component;
    run_.procedure = info->id;
    run_.name = info->name;
    run_.targets = info->targets;
    run_.settle = info->settle_seconds;
    run_.collect = info->collect_seconds;
    run_.eyes = eyes;
    run_.target_eyes = std::move(seen);
    run_.next_frame = on_file;  // no target shown: the next frame is the one
    for (const auto& m : models_.all()) run_.models_before.push_back(*m);
    // About one sample per frame for every target: allocated here, not while collecting.
    run_.samples.reserve(static_cast<std::size_t>(std::min(200000.0, 1200.0 * info->collect_seconds *
                                                                         static_cast<double>(info->targets.size()))));
    last_result_ = Json();
  }
  begin_run_images(component);
  procedure_active_ = true;
  const std::string monocular = eyes == "binocular"   ? ""
                                : eyes == "monocular" ? ", monocular, both eyes"
                                                      : ", monocular, " + eyes + " eye only";
  add_event("calibration", "started: " + component + " " + info->name + " (" + std::to_string(info->targets.size()) +
                               (info->targets.size() == 1 ? " target" : " targets") + monocular + ")");
  changed({"calibration"});
}

void Tracker::hold_for_placing(const std::string& component, const ProcedureInfo& info) {
  // The frame shown now: the latest sample and the frames it was measured on, which publish()
  // keeps together. Copied here, off the live thread; the frames go back to their pool at once.
  SampleRef latest;
  std::array<FrameRef, kMaxCameras> frames{};
  int count = 0;
  // Just started: the first frame, if it comes soon.
  const double give_up = now() + 2.0;
  while (true) {
    {
      std::lock_guard lock(data_mutex_);
      latest = latest_;
      count = published_frames_count_;
      for (int c = 0; c < count; ++c) frames[static_cast<std::size_t>(c)] = published_frames_[static_cast<std::size_t>(c)];
    }
    if (latest || now() > give_up) break;
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  if (!latest) throw CommandError("no frame yet: wait for the cameras");
  auto held = std::shared_ptr<const SampleBlock>(SampleBlock::copy_of(*latest));
  latest = SampleRef();
  auto images = std::make_shared<std::vector<HeldImage>>(held_images_of(frames, count));
  frames = {};
  const std::uint64_t frame_number = held->info.frame_number;
  {
    std::lock_guard lock(procedure_mutex_);
    if (run_.active) throw CommandError("a calibration is already running: stop it first");
    run_ = ProcedureRun{};
    run_.active = true;
    run_.component = component;
    run_.procedure = info.id;
    run_.name = info.name;
    run_.by_hand = true;
    run_.held = std::move(held);
    run_.held_images = std::move(images);
    for (const auto& m : models_.all()) run_.models_before.push_back(*m);
    last_result_ = Json();
  }
  // Nothing to do per frame until it's placed: procedure_active_ stays off.
  add_event("calibration", "started: " + component + " " + info.name + " (placed by hand on frame " +
                               std::to_string(frame_number) + ")", frame_number);
  changed({"calibration"});
}

void Tracker::start_refining(const std::string& component, const ProcedureInfo& info, Calibration& calibration) {
  join_refining();  // the last run's threads, ended
  std::shared_ptr<Refiner> refiner;
  try {
    refiner = calibration.refiner(info.id, Models(&models_), settings_.snapshot());
  } catch (const std::exception& e) {
    throw CommandError(e.what());
  }
  if (!refiner) throw CommandError("\"" + component + "\" can't refine \"" + info.id + "\"");
  {
    std::lock_guard lock(procedure_mutex_);
    if (run_.active) throw CommandError("a calibration is already running: stop it first");
    run_ = ProcedureRun{};
    run_.active = true;
    run_.component = component;
    run_.procedure = info.id;
    run_.name = info.name;
    run_.refining = true;
    run_.progress = {{"phase", "collecting"}, {"progress", 0.0}, {"message", "waiting for frames"}};
    for (const auto& m : models_.all()) run_.models_before.push_back(*m);
    last_result_ = Json();
  }
  refine_stop_ = false;
  refine_finish_ = false;
  refine_intake_thread_ = std::thread([this, refiner] { refine_intake(refiner); });
  refine_work_thread_ = std::thread([this, refiner] { refine_work(refiner); });
  add_event("calibration", "started: " + component + " " + info.name + " (refined as the frames come)");
  changed({"calibration"});
}

void Tracker::refine_intake(std::shared_ptr<Refiner> refiner) {
  // Each new frame, as hold_for_placing takes one: the latest sample and the frames it was measured
  // on, copied here, off the live thread. About 25 a second at most: the refiner keeps those that add.
  std::uint64_t last = std::numeric_limits<std::uint64_t>::max();
  while (!refine_stop_.load()) {
    SampleRef latest;
    std::array<FrameRef, kMaxCameras> frames{};
    int count = 0;
    {
      std::lock_guard lock(data_mutex_);
      latest = latest_;
      count = published_frames_count_;
      for (int c = 0; c < count; ++c) frames[static_cast<std::size_t>(c)] = published_frames_[static_cast<std::size_t>(c)];
    }
    if (latest && latest->info.frame_number != last) {
      last = latest->info.frame_number;
      auto sample = std::shared_ptr<const SampleBlock>(SampleBlock::copy_of(*latest));
      latest = SampleRef();
      std::vector<HeldImage> images = held_images_of(frames, count);
      frames = {};
      refiner->take(std::move(sample), std::move(images));
    }
    latest = SampleRef();
    frames = {};
    std::this_thread::sleep_for(std::chrono::milliseconds(40));
  }
}

void Tracker::refine_work(std::shared_ptr<Refiner> refiner) {
  while (!refine_stop_.load()) {
    const double started = now();
    Json p;
    try {
      p = refiner->refine();
    } catch (const std::exception& e) {
      p = {{"done", false}, {"failed", true}, {"message", std::string("it failed: ") + e.what()}};
    }
    {
      std::lock_guard lock(procedure_mutex_);
      if (!run_.active || !run_.refining) return;
      run_.progress = p;
      if (p.value("failed", false)) {
        last_result_ = {{"ok", false}, {"component", run_.component}, {"procedure", run_.procedure}, {"message", p.value("message", "")}};
        run_ = ProcedureRun{};
      }
    }
    if (p.value("failed", false)) {
      refine_stop_ = true;
      add_event("calibration", "failed: " + p.value("message", std::string()));
      changed({"calibration"});
      return;
    }
    if (p.value("done", false) || refine_finish_.load()) break;
    if (now() - started < 0.05) std::this_thread::sleep_for(std::chrono::milliseconds(50));  // waiting for frames
  }
  if (refine_stop_.load()) return;
  refine_stop_ = true;  // the intake ends: what it found goes to the fit
  TaggedSample found = refiner->result();
  const std::uint64_t frame_number = found.sample ? found.sample->info.frame_number : 0;
  std::optional<CollectedRun> c;
  {
    std::lock_guard lock(procedure_mutex_);
    if (!run_.active || !run_.refining) return;
    c = take_collected_locked();
  }
  c->samples.push_back(std::move(found));
  fit_collected(std::move(*c), frame_number);
}

void Tracker::join_refining() {
  if (refine_intake_thread_.joinable()) refine_intake_thread_.join();
  if (refine_work_thread_.joinable()) refine_work_thread_.join();
}

Json Tracker::refining() const {
  std::lock_guard lock(procedure_mutex_);
  if (!run_.active || !run_.refining) throw CommandError("no procedure is refining: start one first");
  Json j = run_.progress.is_object() ? run_.progress : Json::object();
  j["component"] = run_.component;
  j["procedure"] = run_.procedure;
  j["name"] = run_.name;
  return j;
}

void Tracker::finish_refining() {
  {
    std::lock_guard lock(procedure_mutex_);
    if (!run_.active || !run_.refining) throw CommandError("no procedure is refining: start one first");
  }
  refine_finish_ = true;
}

Json Tracker::placing() const {
  std::shared_ptr<const SampleBlock> held;
  std::shared_ptr<const std::vector<HeldImage>> images;
  std::string component, procedure;
  {
    std::lock_guard lock(procedure_mutex_);
    if (!run_.active || !run_.by_hand) throw CommandError("no calibration is being placed by hand: start one first");
    held = run_.held;
    images = run_.held_images;
    component = run_.component;
    procedure = run_.procedure;
  }
  const Calibration* found = nullptr;
  for (const auto& c : calibrations_) {
    if (c->name() == component) found = c.get();
  }
  if (!found) throw CommandError("the calibration \"" + component + "\" is gone");
  // placing() only reads the models: the store is the tracker's, not changed here.
  const Models models(const_cast<ModelStore*>(&models_));
  Json what = found->placing(procedure, TaggedSample{0, Target{}, held, Json()}, models, *settings_.snapshot());
  Json imgs = Json::array();
  for (const auto& im : *images) {
    std::string pixels;
    append_base64(pixels, im.gray.data(), im.gray.size());
    imgs.push_back({{"camera", im.camera},
                    {"roi", {im.roi.x, im.roi.y, im.roi.width, im.roi.height}},
                    {"width", im.width},
                    {"height", im.height},
                    {"pixels", std::move(pixels)}});
  }
  Json views = Json::array();
  const SampleLayout& layout = held->layout();
  for (int v = 0; v < layout.view_count(); ++v) {
    const ViewInfo& vi = held->info.views[static_cast<std::size_t>(v)];
    views.push_back({{"eye", to_string(layout.view_eye(v))},
                     {"camera", vi.camera},
                     {"tracked", vi.tracked},
                     {"region", {vi.region.x, vi.region.y, vi.region.width, vi.region.height}}});
  }
  return {{"component", component}, {"procedure", procedure}, {"frame", held->info.frame_number},
          {"images", std::move(imgs)}, {"views", std::move(views)}, {"placing", std::move(what)}};
}

Json Tracker::preview(const Json& placed) const {
  if (!placed.is_object()) throw CommandError("placed: as calibration.place takes it");
  std::shared_ptr<const SampleBlock> held;
  std::string component, procedure;
  {
    std::lock_guard lock(procedure_mutex_);
    if (!run_.active || !run_.by_hand) throw CommandError("no calibration is being placed by hand: start one first");
    held = run_.held;
    component = run_.component;
    procedure = run_.procedure;
  }
  const Calibration* found = nullptr;
  for (const auto& c : calibrations_) {
    if (c->name() == component) found = c.get();
  }
  if (!found) throw CommandError("the calibration \"" + component + "\" is gone");
  const Models models(const_cast<ModelStore*>(&models_));  // read only, as placing()
  return found->placing(procedure, TaggedSample{0, Target{}, held, placed}, models, *settings_.snapshot());
}

Json Tracker::place(const Json& placed) {
  bool on_fixations = false;
  {
    std::lock_guard lock(procedure_mutex_);
    on_fixations = run_.active && run_.fixations;
  }
  if (on_fixations) return place_on_fixations(placed);
  if (!placed.is_object()) {
    throw CommandError("placed: {\"left\": {\"center\": [x, y], \"mm_per_px\": s, \"pupil_distance_mm\": d, "
                       "\"kappa_deg\": [h, v]}, \"right\": {...}, \"zero\": false}");
  }
  std::shared_ptr<const SampleBlock> held;
  Calibration* calibration = nullptr;
  std::string procedure;
  {
    std::lock_guard lock(procedure_mutex_);
    if (!run_.active || !run_.by_hand || run_.fitting) throw CommandError("no calibration is being placed by hand");
    held = run_.held;
    procedure = run_.procedure;
    for (const auto& c : calibrations_) {
      if (c->name() == run_.component) calibration = c.get();
    }
  }
  if (!calibration) throw CommandError("the calibration is gone");
  // A placement that doesn't fit is refused, and the frame kept, so it can be corrected.
  const FitResult dry = calibration->fit(procedure, {TaggedSample{0, Target{}, held, placed}}, Models(&models_), *settings_.snapshot());
  if (!dry.ok) throw CommandError(dry.message);
  std::optional<CollectedRun> collected;
  std::uint64_t frame_number = 0;
  {
    std::lock_guard lock(procedure_mutex_);
    if (!run_.active || !run_.by_hand || run_.fitting) throw CommandError("the placing was stopped");
    run_.samples = {TaggedSample{0, Target{}, run_.held, placed}};
    frame_number = run_.held->info.frame_number;
    std::shared_ptr<const std::vector<HeldImage>> images = run_.held_images;
    collected = take_collected_locked();
    // The zero's frame is kept with its images: the zero can be looked at again without the video.
    if (placed.value("zero", false)) collected->images = std::move(images);
  }
  fit_collected(std::move(*collected), frame_number);
  return calibration_status();
}

void Tracker::teach(const std::string& component, const ProcedureInfo& info) {
  std::optional<PlaybackState> pb;
  {
    std::lock_guard lock(profile_mutex_);
    pb = playback_;
  }
  if (!pb) throw CommandError("\"" + info.name + "\": " + learns_from_needs(info.reference));
  const auto produced = produced_outputs();
  if (std::find(produced.begin(), produced.end(), info.reference) == produced.end()) {
    throw CommandError("\"" + info.name + "\": " + learns_from_needs(info.reference));
  }
  if (states_.state() == State::Recording) throw CommandError("stop recording first: this runs through the whole file");
  if (reprocessing_) throw CommandError("the file is being processed from start to end already");
  std::int64_t total = 0;
  {
    std::shared_lock lock(source_mutex_);
    total = source_ ? source_->frame_count() : 0;
  }
  if (total <= 0) throw CommandError("the file has no frames");
  // The whole file again, from its first frame, as fast as possible, nothing recorded; the file
  // plays again when tracking stops (stop(), as after reprocessing).
  stop();
  {
    std::lock_guard lifecycle(lifecycle_mutex_);
    install_source(playback_source(*pb, true), true);
    reprocessing_ = true;
    teaching_ = true;
    recorded_timing_ = true;  // the file's own times, as reprocessing: no live latency to measure
  }
  // Every frame of a file up to this long, every stride-th of a longer one (the copies are kept
  // until the fit).
  constexpr std::int64_t kMostFrames = 12000;
  {
    std::lock_guard lock(procedure_mutex_);
    run_ = ProcedureRun{};
    run_.active = true;
    run_.component = component;
    run_.procedure = info.id;
    run_.name = info.name;
    run_.teaching = true;
    run_.total = total;
    run_.stride = std::max<std::int64_t>(1, (total + kMostFrames - 1) / kMostFrames);
    for (const auto& m : models_.all()) run_.models_before.push_back(*m);
    run_.samples.reserve(static_cast<std::size_t>(total / run_.stride + 1));
    last_result_ = Json();
  }
  procedure_active_ = true;
  try {
    start(Pacing::AsFastAsPossible);
  } catch (...) {
    stop_procedure();
    reprocessing_ = false;
    teaching_ = false;
    recorded_timing_ = false;
    std::lock_guard lifecycle(lifecycle_mutex_);
    if (states_.state() == State::Error) states_.transition(State::Idle);
    install_source(playback_source(*pb, false), true);
    throw;
  }
  add_event("calibration", "started: " + component + " " + info.name + " (the whole file, " + std::to_string(total) + " frames)");
  changed({"calibration"});
}

namespace {

/// N targets on a file's fixations (PLUGINS-SPEC 8.8.3): a minute of the file at most, every frame
/// of it up to this many (every stride-th beyond: the copies are kept until the fit).
constexpr double kFixationSeconds = 60.0;
constexpr std::int64_t kFixationFrames = 12000;
/// One target over a stretch of a file (SPEC 16.9): a look at one target, ten seconds of the file at
/// most, every frame up to this many (each kept with the images its component reads, until the fit).
constexpr double kStretchSeconds = 10.0;
constexpr std::int64_t kStretchFrames = 500;

}  // namespace

void Tracker::run_through(const std::string& component, const ProcedureInfo& info, const Json& window, bool fixations) {
  std::optional<PlaybackState> pb;
  {
    std::lock_guard lock(profile_mutex_);
    pb = playback_;
  }
  if (!pb) throw CommandError("\"" + info.name + "\" on a stretch of a file runs on a video or recording");
  if (states_.state() == State::Recording) throw CommandError("stop recording first: this runs through a stretch of the file");
  if (reprocessing_) throw CommandError("the file is being processed from start to end already");
  {
    std::lock_guard lock(procedure_mutex_);
    if (run_.active) throw CommandError("a calibration is already running: stop it first");
  }
  if (fixations) {
    // The fixations are found in the calibration's own gaze, from its model in effect or its default.
    std::string step;
    for (std::size_t i = 0; i < calibrations_.size() && i < calibration_steps_.size(); ++i) {
      if (calibrations_[i] && calibrations_[i]->name() == component) step = calibration_steps_[i].id;
    }
    bool gives_gaze = false;
    for (const auto& d : declarations()) {
      if (d.step != step) continue;
      for (const auto& o : d.provides) gives_gaze = gives_gaze || o.def->id == out::GazeConjugateAngles::kId;
    }
    if (!gives_gaze) throw CommandError(component + " gives no gaze in degrees to find the subject's fixations in");
  }
  const double most_seconds = fixations ? kFixationSeconds : kStretchSeconds;
  const std::int64_t most_frames = fixations ? kFixationFrames : kStretchFrames;
  std::int64_t total = 0, position = 0;
  double rate = 0;
  {
    std::shared_lock lock(source_mutex_);
    if (source_) {
      total = source_->frame_count();
      position = source_->position();
      for (const auto& c : source_->cameras()) rate = std::max(rate, c.frame_rate);
    }
  }
  if (total <= 0) throw CommandError("the file has no frames");
  // From the frame shown, or the frames asked for; a minute's worth at most (all of them when the
  // rate isn't known: the minute is then counted in the file's time as it runs).
  std::int64_t first = std::clamp<std::int64_t>(position, 0, total - 1), last = total - 1;
  if (window.is_array() && window.size() == 2 && window[0].is_number() && window[1].is_number()) {
    first = std::clamp<std::int64_t>(window[0].get<std::int64_t>(), 0, total - 1);
    last = std::clamp<std::int64_t>(window[1].get<std::int64_t>(), first, total - 1);
  } else if (!window.is_null() || !fixations) {
    throw CommandError("window: [first, last], the file's frames to run through");
  }
  if (rate > 0) last = std::min(last, first + static_cast<std::int64_t>(std::llround(most_seconds * rate)) - 1);
  // Those frames again, as fast as possible, nothing recorded; the file plays again when tracking
  // stops (stop(), as after reprocessing). What was found on fixations waits for the targets; one
  // target is fitted at once.
  stop();
  {
    std::lock_guard lifecycle(lifecycle_mutex_);
    install_source(playback_source(*pb, true), true);
    source_->seek(first);
    finished_ = false;  // started again where the window starts, not from the file's beginning
    reprocessing_ = true;
    teaching_ = true;
    recorded_timing_ = true;  // the file's own times, as reprocessing: no live latency to measure
  }
  {
    std::lock_guard lock(procedure_mutex_);
    run_ = ProcedureRun{};
    run_.active = true;
    run_.component = component;
    run_.procedure = info.id;
    run_.name = info.name;
    // On fixations, the grid's: what the clusters are matched to, as suggestions; else the one target.
    run_.targets = info.targets;
    run_.settle = info.settle_seconds;
    run_.collect = info.collect_seconds;
    run_.fixations = fixations;
    run_.stretch = !fixations;
    run_.first = first;
    run_.last = last;
    run_.total = last - first + 1;
    run_.stride = std::max<std::int64_t>(1, (run_.total + most_frames - 1) / most_frames);
    run_.position = first - 1;
    for (const auto& m : models_.all()) run_.models_before.push_back(*m);
    const auto most = static_cast<std::size_t>(std::min(run_.total / run_.stride + 1, most_frames + 1));
    run_.samples.reserve(most);
    run_.gaze.reserve(fixations ? most : 0);
    last_result_ = Json();
  }
  // One target: its component's images with each frame (a torsion reference reads the iris's pattern).
  if (!fixations) begin_run_images(component);
  procedure_active_ = true;
  try {
    start(Pacing::AsFastAsPossible);
  } catch (...) {
    stop_procedure();
    reprocessing_ = false;
    teaching_ = false;
    recorded_timing_ = false;
    std::lock_guard lifecycle(lifecycle_mutex_);
    if (states_.state() == State::Error) states_.transition(State::Idle);
    install_source(playback_source(*pb, false), true);
    throw;
  }
  add_event("calibration", "started: " + component + " " + info.name + (fixations ? " (on the subject's fixations, frames " : " (frames ") +
                               std::to_string(first) + " to " + std::to_string(last) + ")");
  changed({"calibration"});
}

GazePoint Tracker::calibration_gaze(const SampleBlock& s, const std::string& component) const {
  // The samples' own time (a camera's clock; the host's without one), as the procedures' targets.
  GazePoint p;
  p.t = sample_time(s.info);
  // Its step's gaze: several calibrations may give it (PLUGINS-SPEC 18.6).
  std::string step;
  for (std::size_t i = 0; i < calibrations_.size() && i < calibration_steps_.size(); ++i) {
    if (calibrations_[i] && calibrations_[i]->name() == component) step = calibration_steps_[i].id;
  }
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

void Tracker::rough_gaze_locked() {
  // The calibration's own gaze, from its model in effect.
  std::vector<GazePoint> own;
  own.reserve(run_.samples.size());
  std::size_t with = 0;
  for (const auto& t : run_.samples) {
    own.push_back(calibration_gaze(*t.sample, run_.component));
    with += std::isfinite(own.back().h) ? 1 : 0;
  }
  // Each eye's pupil through an average eye (PLUGINS-SPEC 8.8), the degrees per pixel the rig's
  // camera gives, about where the pupil is most of the window (its median): rough, without a zero,
  // enough to find fixations and tell them apart. For when the calibration gives no gaze yet
  // (nothing placed the eye model; a regression before its first target), or not all along (a
  // recording's model fitted within the window).
  Rig rig;
  for (const auto& m : models_.given()) {
    if (m->id == out::ModelCamera::kId) rig = rig_from_values(m->values);
  }
  std::array<std::array<double, 4>, kEyeCount> map{};
  std::array<bool, kEyeCount> mapped{};
  std::array<std::vector<double>, kEyeCount> xs, ys;
  for (int e = 0; e < kEyeCount; ++e) {
    for (const auto& t : run_.samples) {
      const auto c = t.sample->read<out::PupilCenter>(static_cast<Eye>(e));
      const ViewInfo* vi = t.sample->view_info(static_cast<Eye>(e));
      const bool good = c.good() && vi && vi->tracked;
      xs[static_cast<std::size_t>(e)].push_back(good ? c->center.x : kNaN);
      ys[static_cast<std::size_t>(e)].push_back(good ? c->center.y : kNaN);
      EyeView view;
      if (!mapped[static_cast<std::size_t>(e)] && good && eye_view_of(*t.sample, rig, e, view)) {
        mapped[static_cast<std::size_t>(e)] =
            average_eye_map(view.camera_place, EyeShape{}.pupil_distance_mm, view.mm_per_px, map[static_cast<std::size_t>(e)]);
      }
    }
  }
  std::array<double, kEyeCount> mx{}, my{};
  for (int e = 0; e < kEyeCount; ++e) {
    std::vector<double> x, y;
    for (std::size_t i = 0; i < xs[static_cast<std::size_t>(e)].size(); ++i) {
      if (!std::isfinite(xs[static_cast<std::size_t>(e)][i])) continue;
      x.push_back(xs[static_cast<std::size_t>(e)][i]);
      y.push_back(ys[static_cast<std::size_t>(e)][i]);
    }
    if (x.size() < 3) {
      mapped[static_cast<std::size_t>(e)] = false;
      continue;
    }
    std::nth_element(x.begin(), x.begin() + static_cast<std::ptrdiff_t>(x.size() / 2), x.end());
    std::nth_element(y.begin(), y.begin() + static_cast<std::ptrdiff_t>(y.size() / 2), y.end());
    mx[static_cast<std::size_t>(e)] = x[x.size() / 2];
    my[static_cast<std::size_t>(e)] = y[y.size() / 2];
  }
  std::vector<GazePoint> pupil = own;
  std::size_t pupil_with = 0;
  for (std::size_t i = 0; i < run_.samples.size(); ++i) {
    double h = 0, v = 0;
    int n = 0;
    for (int e = 0; e < kEyeCount; ++e) {
      const auto k = static_cast<std::size_t>(e);
      if (!mapped[k] || !std::isfinite(xs[k][i])) continue;
      const double dx = xs[k][i] - mx[k], dy = ys[k][i] - my[k];
      h += map[k][0] * dx + map[k][1] * dy;
      v += map[k][2] * dx + map[k][3] * dy;
      ++n;
    }
    pupil[i].h = n > 0 ? h / n : kNaN;
    pupil[i].v = n > 0 ? v / n : kNaN;
    pupil_with += n > 0 ? 1 : 0;
  }
  // The calibration's when it's there wherever the pupil is (blinks aside), and mapped degrees are
  // better than an average eye's; else the pupil's.
  const bool own_all_along = with > 0 && 10 * with >= 9 * pupil_with;
  run_.gaze = own_all_along || pupil_with == 0 ? std::move(own) : std::move(pupil);
  run_.gaze_from = own_all_along || pupil_with == 0 ? "calibration" : "pupil";
}

void Tracker::find_fixations_locked(std::int64_t from, std::int64_t to, const FixationSettings& settings) {
  ProcedureRun::Found f;
  f.from = from;
  f.to = to;
  f.settings = settings;
  f.version = ++fixation_finds_;  // never the same twice, run after run: what calibration.place answers to
  // The collected frames from `from` to `to`: they're in the file's order.
  f.begin = run_.samples.size();
  f.end = run_.samples.size();
  for (std::size_t i = 0; i < run_.samples.size(); ++i) {
    const std::int64_t pos = run_.samples[i].sample->info.source_position;
    if (pos >= from && f.begin == run_.samples.size()) f.begin = i;
    if (pos <= to) f.end = i + 1;
  }
  if (f.begin > f.end) f.begin = f.end;
  const std::vector<GazePoint> points(run_.gaze.begin() + static_cast<std::ptrdiff_t>(f.begin),
                                      run_.gaze.begin() + static_cast<std::ptrdiff_t>(f.end));
  f.spread = fixation_spread(points, settings);
  f.fixations = find_fixations(points, settings);
  f.clusters = cluster_fixations(f.fixations, settings);
  f.match = match_targets(f.clusters, run_.targets);
  run_.fixes = std::move(f);
}

Json Tracker::fixations(const Json& params) {
  bool again = false;
  Json out = fixations_locked(params, again);
  if (again) changed({"calibration"});  // found again: what each cluster is changed
  return out;
}

Json Tracker::fixations_locked(const Json& params, bool& again) {
  std::lock_guard lock(procedure_mutex_);
  if (!run_.active || !run_.fixations) throw CommandError("no calibration on the subject's fixations is running: start one first");
  if (!run_.found) throw CommandError("still collecting the window's frames");
  if (run_.fitting) throw CommandError("fitting the targets typed in");
  if (!params.is_object()) throw CommandError("{\"window\": [first, last], \"spread\": deg, \"radius\": deg}");
  // Found again, in what was collected, when asked.
  ProcedureRun::Found& f = run_.fixes;
  std::int64_t from = f.from, to = f.to;
  FixationSettings settings = f.settings;
  const std::int64_t collected_from = run_.samples.empty() ? run_.first : run_.samples.front().sample->info.source_position;
  const std::int64_t collected_to = run_.samples.empty() ? run_.first : run_.samples.back().sample->info.source_position;
  if (params.contains("window")) {
    const Json& w = params["window"];
    if (!w.is_array() || w.size() != 2 || !w[0].is_number() || !w[1].is_number()) {
      throw CommandError("window: [first, last], the file's frames");
    }
    from = w[0].get<std::int64_t>();
    to = w[1].get<std::int64_t>();
    if (from > to) std::swap(from, to);
    if (from < run_.first || to > std::max(run_.last, collected_to)) {
      throw CommandError("frames " + std::to_string(from) + " to " + std::to_string(to) + " weren't collected (" +
                         std::to_string(collected_from) + " to " + std::to_string(collected_to) +
                         " were): run it again with that window");
    }
    again = true;
  }
  if (params.contains("spread")) {
    settings.spread_deg = std::clamp(params["spread"].get<double>(), 0.2, 5.0);
    again = true;
  }
  if (params.contains("radius")) {
    settings.radius_deg = std::clamp(params["radius"].get<double>(), 0.3, 15.0);
    again = true;
  }
  if (again) {
    // Matched to the grid as it is now (its amplitude may have changed since).
    const auto snapshot = settings_.snapshot();
    for (const auto& c : calibrations_) {
      if (!c || c->name() != run_.component) continue;
      for (const auto& p : c->procedures(*snapshot)) {
        if (p.id == run_.procedure) run_.targets = p.targets;
      }
    }
    find_fixations_locked(from, to, settings);
  }
  // For people and the app: the window, each cluster (where the rough gaze was, how long, its
  // suggested target), and the gaze over time (at most about 3000 points) with each frame's cluster.
  const double t0 = f.begin < f.end ? run_.gaze[f.begin].t : kNaN;
  auto rel = [&](double t) { return std::isfinite(t) && std::isfinite(t0) ? Json(t - t0) : Json(); };
  auto num = [](double x) { return std::isfinite(x) ? Json(x) : Json(); };
  std::vector<int> of(f.end - f.begin, -1);
  Json clusters = Json::array();
  for (std::size_t k = 0; k < f.clusters.size(); ++k) {
    const FixationCluster& c = f.clusters[k];
    Json spans = Json::array();
    std::size_t frames = 0;
    for (std::size_t i : c.fixations) {
      const Fixation& x = f.fixations[i];
      spans.push_back({rel(x.start), rel(x.end)});
      frames += x.last - x.first + 1;
      for (std::size_t q = x.first; q <= x.last && q < of.size(); ++q) of[q] = static_cast<int>(k);
    }
    const auto& t = f.match.targets[k];
    clusters.push_back({{"h", num(c.h)},
                        {"v", num(c.v)},
                        {"seconds", c.seconds},
                        {"start", rel(c.start)},
                        {"frames", frames},
                        {"keep", c.keep},
                        {"target", t ? Json::array({t->h, t->v}) : Json()},
                        {"fixations", std::move(spans)}});
  }
  const std::size_t n = f.end - f.begin;
  const std::size_t step = std::max<std::size_t>(1, (n + 2999) / 3000);
  Json tt = Json::array(), th = Json::array(), tv = Json::array(), tc = Json::array();
  std::size_t with_gaze = 0;
  for (std::size_t i = 0; i < n; ++i) {
    const GazePoint& g = run_.gaze[f.begin + i];
    with_gaze += std::isfinite(g.h) && std::isfinite(g.v) ? 1 : 0;
    if (i % step != 0) continue;
    tt.push_back(rel(g.t));
    th.push_back(num(g.h));
    tv.push_back(num(g.v));
    tc.push_back(of[i]);
  }
  Json targets = Json::array();
  for (const auto& t : run_.targets) targets.push_back({t.h, t.v});
  const double seconds = n > 1 ? run_.gaze[f.end - 1].t - t0 : 0.0;
  return {{"component", run_.component},
          {"procedure", run_.procedure},
          {"name", run_.name},
          {"version", f.version},
          {"window", {f.from, f.to}},
          {"collected", {collected_from, collected_to}},
          {"asked", {run_.first, run_.last}},
          {"seconds", num(seconds)},
          {"frames", n},
          {"gaze_frames", with_gaze},
          {"gaze_from", run_.gaze_from},
          {"stride", run_.stride},
          {"spread", num(f.spread)},
          {"settings", {{"spread", f.settings.spread_deg}, {"radius", f.settings.radius_deg},
                        {"min_seconds", f.settings.min_seconds}, {"short_seconds", f.settings.short_seconds}}},
          {"fixations", f.fixations.size()},
          {"clusters", std::move(clusters)},
          {"targets", std::move(targets)},
          {"scale", num(f.match.scale)},
          {"trace", {{"t", std::move(tt)}, {"h", std::move(th)}, {"v", std::move(tv)}, {"cluster", std::move(tc)}}}};
}

Json Tracker::place_on_fixations(const Json& placed) {
  if (!placed.is_object() || !placed.contains("targets") || !placed["targets"].is_array()) {
    throw CommandError("{\"targets\": [[h, v] or null, …] one per cluster, in calibration.fixations' order, "
                       "\"version\": n}");
  }
  const Json& typed = placed["targets"];
  Calibration* calibration = nullptr;
  std::vector<TaggedSample> tagged;
  std::vector<Target> targets;
  Json record;
  std::string procedure;
  {
    std::lock_guard lock(procedure_mutex_);
    if (!run_.active || !run_.fixations || run_.fitting) throw CommandError("no calibration on fixations is waiting for its targets");
    if (!run_.found) throw CommandError("still collecting the window's frames");
    const ProcedureRun::Found& f = run_.fixes;
    if (placed.contains("version") && placed["version"].get<int>() != f.version) {
      throw CommandError("the fixations were found again since: ask calibration.fixations, and type the targets for those");
    }
    if (typed.size() != f.clusters.size()) {
      throw CommandError(std::to_string(f.clusters.size()) + " clusters, " + std::to_string(typed.size()) + " targets given");
    }
    for (const auto& c : calibrations_) {
      if (c->name() == run_.component) calibration = c.get();
    }
    procedure = run_.procedure;
    // Each kept cluster a target, in its order; its frames, those of its fixations.
    Json clusters = Json::array();
    for (std::size_t k = 0; k < f.clusters.size(); ++k) {
      const FixationCluster& c = f.clusters[k];
      const Json& t = typed[k];
      Json entry = {{"found", {c.h, c.v}}, {"seconds", c.seconds}, {"target", nullptr}};
      if (t.is_array() && t.size() == 2 && t[0].is_number() && t[1].is_number()) {
        const Target at{t[0].get<double>(), t[1].get<double>()};
        const int index = static_cast<int>(targets.size());
        targets.push_back(at);
        entry["target"] = index;
        for (std::size_t i : c.fixations) {
          const Fixation& x = f.fixations[i];
          for (std::size_t q = f.begin + x.first; q <= f.begin + x.last && q < f.end; ++q) {
            tagged.push_back({index, at, run_.samples[q].sample, Json()});
          }
        }
      } else if (!t.is_null()) {
        throw CommandError("each target: [h, v] in degrees, or null for a cluster discarded");
      }
      clusters.push_back(std::move(entry));
    }
    record = {{"window", {f.from, f.to}},
              {"gaze_from", run_.gaze_from},
              {"spread_deg", f.spread},
              {"radius_deg", f.settings.radius_deg},
              {"min_seconds", f.settings.min_seconds},
              {"clusters", std::move(clusters)}};
  }
  if (!calibration) throw CommandError("the calibration is gone");
  if (targets.empty()) throw CommandError("no target typed in: every cluster is discarded");
  // Targets that don't fit are refused, and the fixations kept, so they can be corrected.
  const auto snapshot = settings_.snapshot();
  {
    std::vector<TaggedSample> dry = tagged;
    place_eye_targets(dry, *snapshot, models_.get(out::ModelHead::kId).get());
    const FitResult r = calibration->fit(procedure, dry, Models(&models_), *snapshot);
    if (!r.ok) throw CommandError(r.message);
  }
  std::optional<CollectedRun> collected;
  std::uint64_t frame_number = 0;
  {
    std::lock_guard lock(procedure_mutex_);
    if (!run_.active || !run_.fixations || run_.fitting) throw CommandError("the calibration on fixations was stopped");
    frame_number = tagged.empty() ? 0 : tagged.back().sample->info.frame_number;
    run_.samples = std::move(tagged);
    run_.targets = targets;
    collected = take_collected_locked();
    collected->info.fixations = std::move(record);
  }
  fit_collected(std::move(*collected), frame_number);
  return calibration_status();
}

void Tracker::stop_procedure() {
  bool was = false, refining = false;
  {
    std::lock_guard lock(procedure_mutex_);
    was = run_.active;
    if (was) {
      refining = run_.refining;
      last_result_ = {{"ok", false}, {"component", run_.component}, {"procedure", run_.procedure}, {"message", "stopped"}};
      run_ = ProcedureRun{};
    }
  }
  if (refining) {
    refine_stop_ = true;
    join_refining();
  }
  procedure_active_ = false;
  end_run_images();
  if (!was) return;
  {
    std::shared_lock lock(source_mutex_);
    if (source_ && source_->subject()) source_->subject()->look_away();
    if (source_) source_->show_target(false, 0, 0, kFarAway, TargetEyes::Both);
  }
  add_event("calibration", "stopped");
  changed({"calibration"});
}

Json Tracker::calibration_status() const {
  std::lock_guard lock(procedure_mutex_);
  Json j = {{"active", run_.active}, {"result", last_result_}};
  if (!run_.active) return j;
  if (run_.refining) {
    // No targets: refined as the frames come (PLUGINS-SPEC 8.8.4); how it stands, as its refiner says.
    j["component"] = run_.component;
    j["procedure"] = run_.procedure;
    j["name"] = run_.name;
    j["refines"] = true;
    j["target"] = 0;
    j["targets"] = 0;
    const Json p = run_.progress.is_object() ? run_.progress : Json::object();
    j["phase"] = run_.fitting ? "fitting" : p.value("phase", "collecting");
    j["progress"] = run_.fitting ? 1.0 : p.value("progress", 0.0);
    j["message"] = p.value("message", "");
    return j;
  }
  j["eyes"] = run_.eyes;  // how its targets are shown to the eyes (PLUGINS-SPEC 20.4)
  if (run_.by_hand) {
    // No targets: the frame held, waiting for what's placed on it (PLUGINS-SPEC 8.8.1).
    j["component"] = run_.component;
    j["procedure"] = run_.procedure;
    j["name"] = run_.name;
    j["by_hand"] = true;
    j["frame"] = run_.held ? run_.held->info.frame_number : 0;
    j["target"] = 0;
    j["targets"] = 0;
    j["phase"] = run_.fitting ? "fitting" : "placing";
    j["progress"] = run_.fitting ? 1.0 : 0.0;
    return j;
  }
  if (run_.fixations || run_.stretch) {
    // Through a stretch of a file: on the subject's fixations (PLUGINS-SPEC 8.8.3), then waiting for
    // the targets typed in; or one target over it (SPEC 16.9). How far through the window.
    j["component"] = run_.component;
    j["procedure"] = run_.procedure;
    j["name"] = run_.name;
    j[run_.fixations ? "fixations" : "stretch"] = true;
    j["window"] = {run_.first, run_.last};
    j["target"] = 0;
    j["targets"] = run_.found ? static_cast<int>(run_.fixes.clusters.size()) : 0;
    j["phase"] = run_.fitting ? "fitting" : run_.found ? "typing" : "collecting";
    j["progress"] = run_.fitting || run_.found ? 1.0
                    : run_.total <= 0 ? 0.0
                                      : std::clamp(static_cast<double>(run_.position - run_.first + 1) / static_cast<double>(run_.total), 0.0, 1.0);
    if (run_.found) j["version"] = run_.fixes.version;
    return j;
  }
  if (run_.teaching) {
    // No targets: how far through the file (OMLAB-SPEC 5.1).
    j["component"] = run_.component;
    j["procedure"] = run_.procedure;
    j["name"] = run_.name;
    j["target"] = 0;
    j["targets"] = 0;
    j["phase"] = run_.fitting ? "fitting" : "collecting";
    j["progress"] = run_.fitting || run_.total <= 0 ? (run_.fitting ? 1.0 : 0.0)
                                                    : std::clamp(static_cast<double>(run_.position + 1) / static_cast<double>(run_.total), 0.0, 1.0);
    return j;
  }
  const int n = static_cast<int>(run_.targets.size());
  const int k = std::min(run_.target, n - 1);
  const double elapsed = std::isnan(run_.phase_start) ? 0.0 : std::max(0.0, run_.latest - run_.phase_start);
  const double per = run_.settle + run_.collect;
  const double within = run_.collecting ? run_.settle + std::min(elapsed, run_.collect) : std::min(elapsed, run_.settle);
  j["component"] = run_.component;
  j["procedure"] = run_.procedure;
  j["name"] = run_.name;
  j["target"] = k;
  j["targets"] = n;
  j["at"] = {run_.targets[static_cast<std::size_t>(k)].h, run_.targets[static_cast<std::size_t>(k)].v};
  // The eyes that see this target: both, left or right (PLUGINS-SPEC 20.4).
  j["seen_by"] =
      to_string(static_cast<std::size_t>(k) < run_.target_eyes.size() ? run_.target_eyes[static_cast<std::size_t>(k)]
                                                                      : TargetEyes::Both);
  j["phase"] = run_.fitting ? "fitting" : std::isnan(run_.phase_start) ? "waiting" : run_.collecting ? "collecting" : "settling";
  j["progress"] = run_.fitting ? 1.0 : per > 0 ? std::clamp((k + within / per) / n, 0.0, 1.0) : 0.0;
  return j;
}

void Tracker::begin_run_images(const std::string& component) {
  std::string step;
  for (std::size_t i = 0; i < calibrations_.size() && i < calibration_steps_.size(); ++i) {
    if (calibrations_[i] && calibrations_[i]->name() == component) step = calibration_steps_[i].id;
  }
  std::vector<const OutputDef*> defs;
  for (const auto& d : declarations()) {
    if (d.step != step) continue;
    for (const auto& in : d.inputs) {
      if (in.def->kind == OutputKind::Image) defs.push_back(in.def);
    }
  }
  std::lock_guard lock(run_images_mutex_);
  run_image_defs_ = std::move(defs);
  run_images_.clear();
  run_images_.reserve(256);  // what the analysis thread lags behind by: allocated here, not per frame
  run_reads_images_.store(!run_image_defs_.empty(), std::memory_order_relaxed);
}

void Tracker::end_run_images() {
  run_reads_images_.store(false, std::memory_order_relaxed);
  std::lock_guard lock(run_images_mutex_);
  run_image_defs_.clear();
  run_images_.clear();  // let go: back to the views' pools
}

void Tracker::hand_images_to_procedure(const SampleBlock& s) {
  std::lock_guard lock(run_images_mutex_);
  for (const OutputDef* def : run_image_defs_) {
    for (std::size_t v = 0; v < pipelines_.size() && v < s.info.views.size(); ++v) {
      if (!s.info.views[v].tracked) continue;  // not processed this frame: its images are older
      if (auto image = pipelines_[v]->images().get(def)) {
        run_images_.push_back({s.info.frame_number, {static_cast<int>(v), def, std::move(image)}});
      }
    }
  }
}

void Tracker::advance_procedure(const SampleBlock& s) {
  // This frame's images the procedure reads, handed over by the live thread; any of earlier frames
  // left (not collected) let go.
  std::vector<TaggedImage> images;
  if (run_reads_images_.load(std::memory_order_relaxed)) {
    std::lock_guard lock(run_images_mutex_);
    std::erase_if(run_images_, [&](FrameImage& f) {
      if (f.frame > s.info.frame_number) return false;
      if (f.frame == s.info.frame_number) images.push_back(std::move(f.image));
      return true;
    });
  }
  // Changes to show, and what to fit, decided under the lock; done after it (events and fitting
  // must not hold it: the UI reads the status every frame).
  int show = -1;
  Target at;
  TargetEyes eyes = TargetEyes::Both;
  bool collecting = false;  // settling ended: collecting for this target
  bool found = false;       // on a file's fixations: the window's frames are in, the fixations found
  Json window;              // one target over a stretch of a file: its frames are in
  std::optional<CollectedRun> collected;
  {
    std::lock_guard lock(procedure_mutex_);
    if (!run_.active || run_.fitting || run_.found) return;
    // The targets' timing in the samples' own time (a camera's clock; the host's without one): the
    // subject's, whatever the pace the frames are processed at.
    const double t = sample_time(s.info);
    run_.latest = t;
    const int n = static_cast<int>(run_.targets.size());
    if (run_.teaching) {
      // Taught by the reference (OMLAB-SPEC 5.1): every frame of the file (every stride-th of a long
      // one), until its last.
      const std::int64_t pos = s.info.source_position;
      if (pos >= 0 && pos % run_.stride == 0 && run_.samples.size() < run_.samples.capacity()) {
        run_.samples.push_back({static_cast<int>(pos), Target{}, SampleBlock::copy_of(s)});
      }
      run_.position = pos;
      if (pos + 1 >= run_.total) collected = take_collected_locked();
    } else if (run_.fixations || run_.stretch) {
      // A stretch of a file: its frames (every stride-th of a long one), until its last or its time
      // is up. On fixations (PLUGINS-SPEC 8.8.3), then found in them; one target (SPEC 16.9), each
      // frame tagged with it and kept with its images, then fitted.
      const std::int64_t pos = s.info.source_position;
      if (pos >= run_.first && pos <= run_.last && pos > run_.position && (pos - run_.first) % run_.stride == 0 &&
          run_.samples.size() < run_.samples.capacity()) {
        if (run_.fixations) {
          run_.samples.push_back({0, Target{}, SampleBlock::copy_of(s), Json()});
        } else {
          run_.samples.push_back({0, run_.targets.front(), SampleBlock::copy_of(s), Json()});
          run_.samples.back().images = std::move(images);
        }
      }
      if (pos > run_.position) run_.position = pos;
      const double most = run_.fixations ? kFixationSeconds : kStretchSeconds;
      const bool timed_out = run_.samples.size() > 1 &&
                             sample_time(run_.samples.back().sample->info) - sample_time(run_.samples.front().sample->info) >= most;
      const bool full = run_.samples.size() >= run_.samples.capacity();
      if (pos >= run_.last || timed_out || full) {
        if (run_.fixations) {
          rough_gaze_locked();
          find_fixations_locked(run_.first, run_.samples.empty() ? run_.first : run_.samples.back().sample->info.source_position,
                                FixationSettings{});
          run_.found = true;
          found = true;
        } else {
          window = {run_.first, run_.last};
          collected = take_collected_locked();
        }
      }
    } else if (run_.next_frame) {
      // One target on a file (SPEC 16.9): this frame, the next processed, is the subject looking at
      // the center. The fits take at least 3 frames, against noise live: the one chosen counts
      // three times, so the fit is that frame's.
      std::shared_ptr<const SampleBlock> frame = SampleBlock::copy_of(s);
      for (int k = 0; k < 3; ++k) run_.samples.push_back({0, run_.targets.front(), frame});
      for (int k = 0; k < 3; ++k) run_.samples[run_.samples.size() - 1 - static_cast<std::size_t>(k)].images = images;
      collected = take_collected_locked();
    } else if (std::isnan(run_.phase_start)) {
      run_.phase_start = t;
      show = 0;
    } else if (!run_.collecting) {
      if (t - run_.phase_start >= run_.settle) {
        run_.collecting = true;
        run_.phase_start = t;
        collecting = true;
      }
    } else if (t - run_.phase_start < run_.collect) {
      if (run_.samples.size() < run_.samples.capacity()) {
        run_.samples.push_back({run_.target, run_.targets[static_cast<std::size_t>(run_.target)], SampleBlock::copy_of(s)});
        run_.samples.back().images = std::move(images);
      }
    } else if (++run_.target < n) {
      run_.collecting = false;
      run_.phase_start = t;
      show = run_.target;
    } else {
      collected = take_collected_locked();
    }
    if (show >= 0) {
      at = run_.targets[static_cast<std::size_t>(show)];
      // Shown to its eyes (PLUGINS-SPEC 20.4): a headset draws it for those only.
      if (static_cast<std::size_t>(show) < run_.target_eyes.size())
        eyes = run_.target_eyes[static_cast<std::size_t>(show)];
    }
  }
  if (collecting) changed({"calibration"});
  if (found) {
    fixations_found(s.info.frame_number);
    return;
  }
  if (show >= 0) {
    double since = kNaN;  // when the target shows in the frames' time, if the source knows it
    {
      std::shared_lock lock(source_mutex_);
      if (source_ && source_->subject()) since = source_->subject()->look_at(at, target_distance(*settings_.snapshot()));
      if (source_) source_->show_target(true, at.h, at.v, target_distance(*settings_.snapshot()), eyes);
    }
    if (std::isfinite(since)) {
      // A simulated subject sees it from the source's newest frame, ahead of this sample: the settle
      // counts from there, not from the samples still on their way.
      std::lock_guard lock(procedure_mutex_);
      if (run_.active && run_.target == show && !run_.collecting) run_.phase_start = std::max(run_.phase_start, since);
    }
    char buf[96];
    std::snprintf(buf, sizeof buf, "target %d at (%.1f, %.1f) deg%s", show + 1, at.h, at.v,
                  eyes == TargetEyes::Left ? " (left eye)" : eyes == TargetEyes::Right ? " (right eye)" : "");
    add_event("calibration", buf, s.info.frame_number);
    changed({"calibration"});
    return;
  }
  if (collected && !window.is_null()) {
    // Over a stretch of a file: the run through it ends here (tracking says finished).
    {
      std::shared_lock lock(source_mutex_);
      if (source_) source_->stop();
    }
    collected->window = std::move(window);
  }
  if (collected) fit_collected(std::move(*collected), s.info.frame_number);
}

Tracker::CollectedRun Tracker::take_collected_locked() {
  CollectedRun c;
  for (const auto& cal : calibrations_) {
    if (cal->name() == run_.component) c.calibration = cal.get();
  }
  c.procedure = run_.procedure;
  c.name = run_.component + " " + run_.name;
  c.samples = std::move(run_.samples);
  // Each frame's target, seen by its eyes (PLUGINS-SPEC 20.4); none said (taught, placed by hand): both.
  for (auto& t : c.samples) {
    const auto k = static_cast<std::size_t>(t.target);
    t.seen_by = t.target >= 0 && k < run_.target_eyes.size() ? run_.target_eyes[k] : TargetEyes::Both;
  }
  c.info.component = run_.component;
  c.info.procedure = run_.procedure;
  c.info.name = run_.name;
  c.info.targets = run_.targets;
  c.info.settle_seconds = run_.settle;
  c.info.collect_seconds = run_.collect;
  c.info.eyes = run_.eyes;
  c.info.target_eyes = run_.target_eyes;
  c.info.models_before = std::move(run_.models_before);
  // Still active while fitting: the result and "not active" are published together.
  run_.fitting = true;
  return c;
}

void Tracker::finish_file_run(std::uint64_t frame_number) {
  std::optional<CollectedRun> collected;
  {
    std::lock_guard lock(procedure_mutex_);
    if (!run_.active || run_.fitting) return;
    if (run_.fixations && !run_.found) {
      // The file ended inside the window: the fixations in what came.
      rough_gaze_locked();
      find_fixations_locked(run_.first, run_.samples.empty() ? run_.first : run_.samples.back().sample->info.source_position,
                            FixationSettings{});
      run_.found = true;
    } else if (run_.teaching || run_.stretch) {
      const bool stretch = run_.stretch;
      const Json window = {run_.first, run_.last};
      collected = take_collected_locked();
      if (stretch) collected->window = window;
    } else {
      return;
    }
  }
  if (collected) {
    fit_collected(std::move(*collected), frame_number);
  } else {
    fixations_found(frame_number);
  }
}

void Tracker::fixations_found(std::uint64_t frame_number) {
  procedure_active_ = false;
  std::string what;
  {
    std::lock_guard lock(procedure_mutex_);
    const auto& f = run_.fixes;
    std::size_t gaze = 0;
    for (std::size_t i = f.begin; i < f.end; ++i) gaze += std::isfinite(run_.gaze[i].h) ? 1 : 0;
    what = std::to_string(f.fixations.size()) + " fixations in " + std::to_string(f.clusters.size()) + " clusters, frames " +
           std::to_string(f.from) + " to " + std::to_string(f.to) + " (" + std::to_string(gaze) + " of " +
           std::to_string(f.end - f.begin) + " collected with gaze)";
  }
  // The window's run ends here: the source stops (tracking says finished), and the file plays again
  // once tracking stops; what was found waits for the targets.
  {
    std::shared_lock lock(source_mutex_);
    if (source_) source_->stop();
  }
  add_event("calibration", "fixations found: " + what, frame_number);
  changed({"calibration"});
}

void Tracker::fit_collected(CollectedRun c, std::uint64_t frame_number) {
  procedure_active_ = false;
  end_run_images();
  {
    std::shared_lock lock(source_mutex_);
    if (source_ && source_->subject()) source_->subject()->look_away();
    if (source_) source_->show_target(false, 0, 0, kFarAway, TargetEyes::Both);
  }
  FitResult r;
  std::vector<Json> fitted;  // logged as events: a recording knows every model it used (SPEC 16.2)
  const auto snapshot = settings_.snapshot();
  // Each eye's own direction to each target, from the head model in effect (PLUGINS-SPEC 8.12, 8.14).
  place_eye_targets(c.samples, *snapshot, models_.get(out::ModelHead::kId).get());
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
    r = c.calibration->fit(c.procedure, c.samples, Models(&models_), *snapshot);
    own_models_only(c.calibration, r);
  } else {
    r.message = "the component is gone";
  }
  // The calibrations that take part in it (PLUGINS-SPEC 8.1): their fits on the same frames join the run.
  if (c.calibration && r.ok) {
    for (const auto& other : calibrations_) {
      if (!other || other.get() == c.calibration || !other->joins(c.calibration->name(), c.procedure)) continue;
      FitResult joined = other->fit(c.procedure, c.samples, Models(&models_), *snapshot);
      own_models_only(other.get(), joined);
      if (!joined.ok) continue;
      for (auto& m : joined.models) r.models.push_back(std::move(m));
      if (!joined.message.empty()) r.message += "; " + joined.message;
    }
  }
  // Targets one eye saw (PLUGINS-SPEC 20.4): the other eye's part of each model as the fit read it.
  const std::string eyes = c.info.eyes;
  keep_unseen_eye(r, seen_by(c.samples), models_);
  const double t = now();
  const std::string wall = wall_time_now();
  for (auto& m : r.models) {
    m.fitted_at = t;
    m.wall_time = wall;
    if (m.by.find(':') == std::string::npos) m.by += ": " + c.procedure;
    if (!c.info.fixations.is_null()) m.by += ", on fixations";  // the targets typed in (PLUGINS-SPEC 8.8.3)
  }
  // Its file, fitted or not (PLUGINS-SPEC 8.7). A model updated from one loaded from a file (a
  // drift check) names that file.
  for (const auto& m : r.models) {
    for (const auto& b : c.info.models_before) {
      if (b.id == m.id && !b.file.empty()) c.info.from = b.file;
    }
  }
  // The frames collected (one chosen on a file counts several times in the fit).
  std::size_t count = 0;
  for (std::size_t i = 0; i < c.samples.size(); ++i) {
    count += i == 0 || c.samples[i].sample != c.samples[i - 1].sample ? 1 : 0;
  }
  const std::string file = save_calibration_run(std::move(c.info), r, c.samples, c.images.get());
  {
    // The models, the result and the end of the procedure, all at once: whoever reads the status
    // sees either "active" or the result. Stopped while fitting: the fit is dropped.
    std::lock_guard lock(procedure_mutex_);
    if (!run_.active || !run_.fitting) return;
    for (auto& m : r.models) {
      m.file = file;
      fitted.push_back(m.to_json());
      models_.set(std::move(m));
    }
    for (const auto& id : r.cleared) models_.clear(id);
    last_result_ = {{"ok", r.ok}, {"component", c.calibration ? c.calibration->name() : ""}, {"procedure", c.procedure},
                    {"message", r.message}, {"time", wall}, {"samples", count}, {"eyes", eyes},
                    {"file", file.empty() ? Json() : Json(file)}};
    if (!c.window.is_null()) last_result_["window"] = c.window;  // over a stretch of a file
    run_ = ProcedureRun{};
  }
  follow_iris_locks();
  bool on_file = false;
  {
    std::lock_guard lock(profile_mutex_);
    on_file = playback_.has_value();
  }
  if (on_file && !fitted.empty() && !calibrated_on_file_.exchange(true)) {
    add_event("calibration", "calibrated on the file: these models hold for every frame (a recording's own step aside)",
              frame_number);
  }
  add_event("calibration", (r.ok ? "done: " : "failed: ") + c.name + ": " + r.message, frame_number);
  for (auto& m : fitted) {
    Event e;
    e.frame_number = frame_number;
    e.source = "calibration";
    e.type = "model";
    e.message = "model fitted: " + m.value("id", "") + " (" + m.value("by", "") + ")";
    e.data = {{"id", m.value("id", "")}, {"model", std::move(m)}};
    add_event(std::move(e));
  }
  // As models.reset says it, so a replay follows (SPEC 16.2).
  for (const auto& id : r.cleared) {
    Event e;
    e.frame_number = frame_number;
    e.source = "calibration";
    e.type = "model";
    e.message = "model reset: " + id + " (" + c.name + ")";
    e.data = {{"id", id}, {"model", nullptr}};
    add_event(std::move(e));
  }
  changed({"calibration"});
}

std::string Tracker::save_calibration_run(CalibrationRunInfo info, const FitResult& result,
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
    const std::string prefix = "calibration." + info.component + ".";
    const Json all = settings_.to_json();  // kept: items() refers to it
    for (const auto& [path, value] : all.items()) {
      // Its own, the display's, the rig it used (PLUGINS-SPEC 8.9) and the subject's iris width (8.13).
      if (path.rfind(prefix, 0) == 0 || path.rfind("calibration.display.", 0) == 0 || path.rfind("rig.", 0) == 0 ||
          path.rfind("subject.", 0) == 0) {
        info.settings[path] = value;
      }
    }
    info.pipeline = pipeline_config();
    info.calibration = calibration_config();
    const auto snap = settings_.snapshot();
    auto text = [&](const char* path) { return std::get<std::string>(snap->value(settings_.index_of(path))); };
    info.participant = text("recording.participant");
    {
      std::lock_guard lock(recorder_mutex_);
      if (recorder_) info.recording = recorder_->folder().string();
    }
    const fs::path folder = fs::path(text("recording.folder")) / "calibrations";
    const std::string name = calibration_file_name(info.participant, info.component, info.procedure);
    // Images kept with it are named after it: <file>_camera<N>.png, beside it (PLUGINS-SPEC 8.8.1).
    const std::string stem = free_calibration_path(folder, name).stem().string();
    if (images) {
      for (const auto& im : *images) {
        info.images.push_back({{"file", stem + "_camera" + std::to_string(im.camera) + ".png"},
                               {"camera", im.camera},
                               {"roi", {im.roi.x, im.roi.y, im.roi.width, im.roi.height}}});
      }
    }
    const Json content = calibration_file_json(info, result, samples, inputs);
    const fs::path path = write_calibration_file(content, folder, name);
    auto write_images = [&](const fs::path& into) {
      if (!images) return;
      for (std::size_t k = 0; k < images->size(); ++k) {
        const HeldImage& im = (*images)[k];
        const fs::path file = into / info.images[k]["file"].get<std::string>();
        if (!fs::exists(file)) write_gray_png(file, im.width, im.height, im.gray.data());
      }
    };
    write_images(path.parent_path());
    // In a recording, a copy in its session folder: the session holds what it was calibrated with.
    if (!info.recording.empty()) {
      write_calibration_file(content, fs::path(info.recording) / "calibrations", path.filename().string());
      write_images(fs::path(info.recording) / "calibrations");
    }
    add_event("calibration", "saved: " + path.string());
    return path.string();
  } catch (const std::exception& e) {
    add_event("calibration", std::string("couldn't save the calibration: ") + e.what());
    return {};
  }
}

Json Tracker::calibration_in_effect() const {
  Json models = Json::array();
  for (const auto& m : models_.all()) models.push_back(m->to_json());
  return {{"pipeline", pipeline_config()}, {"calibration", calibration_config()}, {"models", models}};
}

namespace {

/// A calibration file to load or check: a run's (PLUGINS-SPEC 8.7, the only kind).
Json read_calibration(const std::string& file) {
  try {
    return read_calibration_file(file);
  } catch (const std::exception& e) {
    throw CommandError(e.what());
  }
}

}  // namespace

Json Tracker::check_calibration(const std::string& file) const {
  const Json content = read_calibration(file);
  Json ids = Json::array();
  for (const auto& m : content.value("models", Json::array())) ids.push_back(m.value("id", ""));
  Json differences = Json::array();
  for (auto& d : calibration_pipeline_differences(content, pipeline_config(), calibration_config())) differences.push_back(d);
  return {{"file", file},
          {"component", content.value("component", "")},
          {"procedure", content.value("procedure", "")},
          {"name", content.value("name", "")},
          {"time", content.value("time", "")},
          {"models", ids},
          {"pipeline", content["pipeline"]},
          {"calibration", content["calibration"]},
          {"differences", differences}};
}

Json Tracker::load_calibration(const std::string& file, const std::string& pipeline) {
  {
    std::lock_guard lock(procedure_mutex_);
    if (run_.active) throw CommandError("a calibration is running: stop it first");
  }
  if (!pipeline.empty() && pipeline != "use" && pipeline != "keep") {
    throw CommandError("pipeline is \"use\" (its steps) or \"keep\" (the steps in use), not \"" + pipeline + "\"");
  }
  const Json content = read_calibration(file);
  const std::string component = content.value("component", "");
  const Json models = content.value("models", Json::array());
  if (models.empty()) throw CommandError("this calibration fitted nothing (" + content.value("message", "") + "): nothing to load");
  // Made with other steps: the person chooses (PLUGINS-SPEC 8.7).
  const auto differences = calibration_pipeline_differences(content, pipeline_config(), calibration_config());
  std::string why;
  for (const auto& d : differences) why += (why.empty() ? "" : "; ") + d;
  if (!differences.empty() && pipeline.empty()) {
    throw CommandError("this calibration was made with other steps: " + why +
                       ". Load it with \"pipeline\": \"use\" to change to its steps, or \"keep\" to keep these");
  }
  if (!differences.empty() && pipeline == "use") {
    set_steps({{"frameset", content["pipeline"].value("frameset", Json::array())},
               {"eye", content["pipeline"].value("eye", Json::array())},
               {"calibration", content["calibration"]}});
  }
  Json loaded = Json::array();
  for (const auto& mj : models) {
    Model m = Model::from_json(mj);
    m.source = "loaded";
    m.file = file;
    loaded.push_back(m.to_json());
    Event e;
    e.source = "calibration";
    e.type = "model";
    e.message = "model loaded: " + m.id + " (" + file + ")";
    e.data = {{"id", m.id}, {"model", m.to_json()}, {"file", file}};
    models_.set(std::move(m));
    add_event(std::move(e));
  }
  // Its width comes back with it, locked (PLUGINS-SPEC 8.13): a model still in effect made with another
  // width for an eye is forgotten, so every model in effect has one ruler.
  {
    std::set<std::string> from_file;
    for (const auto& mj : models) from_file.insert(mj.value("id", ""));
    std::array<double, kEyeCount> width{kNaN, kNaN};
    for (const auto& id : from_file) {
      if (const auto m = models_.get(id)) {
        for (int e = 0; e < kEyeCount; ++e) {
          if (const double mm = model_iris_mm(*m, e); mm > 0) width[static_cast<std::size_t>(e)] = mm;
        }
      }
    }
    for (const auto& m : models_.all()) {
      if (from_file.count(m->id)) continue;
      for (int e = 0; e < kEyeCount; ++e) {
        const double mm = model_iris_mm(*m, e), w = width[static_cast<std::size_t>(e)];
        if (!(mm > 0) || !(w > 0) || std::abs(mm - w) < 1e-9) continue;
        models_.clear(m->id);
        Event ev;
        ev.source = "calibration";
        ev.type = "model";
        ev.message = "model reset: " + m->id + " (made with another iris width than " + fs::path(file).filename().string() + ")";
        ev.data = {{"id", m->id}, {"model", nullptr}};
        add_event(std::move(ev));
        break;
      }
    }
  }
  follow_iris_locks();
  add_event("calibration", "loaded: " + file + " (" + component + " " + content.value("name", "") + ", " + content.value("time", "") + ")" +
                               (differences.empty() ? "" : pipeline == "use" ? "; its steps now in use" : "; other steps: " + why));
  changed({"calibration"});
  Json out = {{"file", file}, {"component", component}, {"procedure", content.value("procedure", "")}, {"models", loaded}};
  if (!differences.empty() && pipeline == "keep") out["warning"] = "made with other steps: " + why;
  if (!differences.empty() && pipeline == "use") out["pipeline"] = pipeline_config();
  return out;
}

Json Tracker::refit_calibration(const std::string& file, const Json& settings) {
  Json content;
  Refit refit;
  try {
    content = read_calibration_file(file);
    refit = oi::refit_calibration(content, settings);
  } catch (const std::exception& e) {
    throw CommandError(e.what());
  }
  const double t = now();
  const std::string wall = wall_time_now();
  for (auto& m : refit.result.models) {
    m.fitted_at = t;
    m.wall_time = wall;
    if (m.by.find(':') == std::string::npos) m.by += ": " + refit.run.procedure;
    if (!refit.run.fixations.is_null()) m.by += ", on fixations";  // the targets typed in (PLUGINS-SPEC 8.8.3)
    m.by += " (refit)";
  }
  refit.run.from = file;
  const Json out_content = calibration_file_json(refit.run, refit.result, refit.samples, refit.inputs);
  fs::path path;
  try {
    const auto snap = settings_.snapshot();
    const std::string folder = std::get<std::string>(snap->value(settings_.index_of("recording.folder")));
    path = write_calibration_file(out_content, fs::path(folder) / "calibrations",
                                  calibration_file_name(refit.run.participant, refit.run.component, refit.run.procedure));
  } catch (const std::exception& e) {
    throw CommandError(std::string("couldn't save the refit: ") + e.what());
  }
  Json models = Json::array();
  for (auto& m : refit.result.models) {
    m.file = path.string();
    models.push_back(m.to_json());
  }
  add_event("calibration", std::string(refit.result.ok ? "refit: " : "refit failed: ") + file + " -> " + path.string() +
                               ": " + refit.result.message);
  return {{"ok", refit.result.ok}, {"message", refit.result.message}, {"file", path.string()}, {"from", file},
          {"samples", refit.samples.size()}, {"eyes", refit.run.eyes}, {"models", models}};
}

Json Tracker::calibration_files(int limit) const {
  const auto snap = settings_.snapshot();
  const fs::path folder =
      fs::path(std::get<std::string>(snap->value(settings_.index_of("recording.folder")))) / "calibrations";
  struct Found {
    fs::path path;
    fs::file_time_type time;
    std::uintmax_t bytes;
  };
  std::vector<Found> found;
  std::error_code ec;
  for (const auto& e : fs::directory_iterator(folder, ec)) {
    if (!e.is_regular_file(ec) || e.path().extension() != ".json" || !is_calibration_file(e.path())) continue;
    found.push_back({e.path(), e.last_write_time(ec), e.file_size(ec)});
  }
  std::sort(found.begin(), found.end(), [](const Found& a, const Found& b) { return a.time > b.time; });
  Json out = Json::array();
  for (const auto& f : found) {
    if (limit > 0 && static_cast<int>(out.size()) >= limit) break;
    const auto sys = std::chrono::time_point_cast<std::chrono::system_clock::duration>(
        f.time - fs::file_time_type::clock::now() + std::chrono::system_clock::now());
    const std::time_t tt = std::chrono::system_clock::to_time_t(sys);
    std::tm tm{};
#if defined(_WIN32)
    localtime_s(&tm, &tt);
#else
    localtime_r(&tt, &tm);
#endif
    std::ostringstream when;
    when << std::put_time(&tm, "%Y-%m-%d %H:%M");
    out.push_back({{"file", f.path.string()}, {"name", f.path.stem().string()}, {"time", when.str()}, {"bytes", f.bytes}});
  }
  return out;
}

void Tracker::use_source(FrameSourcePtr source) {
  std::lock_guard lifecycle(lifecycle_mutex_);
  const State s = states_.state();
  if (s != State::Idle && s != State::Error) throw CommandError("stop tracking before changing the source");
  if (!source) throw CommandError("no source");
  // Choosing a source chooses the profile's cameras: a file playing in their place closes.
  std::optional<PlaybackState> pb;
  {
    std::lock_guard lock(profile_mutex_);
    pb.swap(playback_);
  }
  install_source(std::move(source), false);
  if (pb) restore_aside(*pb, false);
}

void Tracker::sync_rig(const FrameSource& source, bool reset) {
  const int n = static_cast<int>(source.cameras().size());
  if (rig_keys_.size() < static_cast<std::size_t>(n)) {
    rig_keys_.resize(static_cast<std::size_t>(n));
    rig_from_source_.resize(static_cast<std::size_t>(n), true);
  }
  {
    std::lock_guard lock(rig_mutex_);
    rig_origins_.resize(static_cast<std::size_t>(n), RigOrigin::Defaults);
  }
  // What the cameras share: the lights, where the eyes are.
  declare_rig_shared(settings_);
  if (const std::string key = source.rig_key(); !key.empty() && (reset || key != rig_shared_key_)) {
    RigShared shared;
    const bool kept = saved_rig_shared(key, shared);
    if (!kept) shared = source.rig_shared().value_or(RigShared{});
    set_rig_shared(settings_, shared, ChangeOrigin::Code);
    rig_shared_key_ = key;
    std::lock_guard lock(rig_mutex_);
    rig_shared_kept_ = kept;
  }
  for (int c = 0; c < n; ++c) {
    declare_camera_rig(settings_, c);
    const std::string key = source.camera_key(c);
    if (key.empty()) continue;  // a file in place of the cameras: their rig, or its own (a recording)
    auto& was = rig_keys_[static_cast<std::size_t>(c)];
    if (!reset && was == key) continue;
    CameraRig rig;
    bool from_source = false;
    RigOrigin origin = RigOrigin::Kept;
    if (saved_camera_rig(key, rig)) {
      set_camera_rig(settings_, c, rig, ChangeOrigin::Code);
    } else if (!reset && !was.empty() && !rig_from_source_[static_cast<std::size_t>(c)]) {
      // What a person set, under the camera's old name (its serial just found): kept under the new.
      rig = camera_rig(*settings_.snapshot(), c);
      save_camera_rig(key, &rig);
    } else {
      const auto given = source.camera_rig(c);
      rig = given.value_or(default_camera_rig(source.eye_seen_by(c)));
      set_camera_rig(settings_, c, rig, ChangeOrigin::Code);
      from_source = true;
      origin = given ? RigOrigin::Source : RigOrigin::Defaults;
    }
    was = key;
    rig_from_source_[static_cast<std::size_t>(c)] = from_source;
    std::lock_guard lock(rig_mutex_);
    rig_origins_[static_cast<std::size_t>(c)] = origin;
  }
  update_camera_model();
}

void Tracker::update_camera_model() { models_.give(camera_model(*settings_.snapshot(), rig_origin())); }

void Tracker::save_rig_edits(const std::vector<int>& cameras, bool shared) {
  const auto snap = settings_.snapshot();
  std::shared_lock lock(source_mutex_);
  if (!source_) return;
  if (shared) {
    const RigShared values = rig_shared(*snap);
    save_rig_shared(source_->rig_key(), &values);
    std::lock_guard rl(rig_mutex_);
    rig_shared_kept_ = true;
  }
  const int n = static_cast<int>(source_->cameras().size());
  for (int c : cameras) {
    if (c < 0 || c >= n) continue;
    const std::string key = source_->camera_key(c);
    if (key.empty()) continue;  // a file playing: its rig isn't this computer's
    const CameraRig rig = camera_rig(*snap, c);
    save_camera_rig(key, &rig);
    if (static_cast<std::size_t>(c) < rig_from_source_.size()) rig_from_source_[static_cast<std::size_t>(c)] = false;
    std::lock_guard rl(rig_mutex_);
    if (static_cast<std::size_t>(c) < rig_origins_.size()) rig_origins_[static_cast<std::size_t>(c)] = RigOrigin::Kept;
  }
}

std::string Tracker::rig_origin() const {
  std::lock_guard lock(rig_mutex_);
  bool kept = rig_shared_kept_, source = false;
  for (const auto o : rig_origins_) {
    kept = kept || o == RigOrigin::Kept;
    source = source || o == RigOrigin::Source;
  }
  return kept ? "typed in" : source ? "the source's" : "defaults";
}

Json Tracker::rig_preview(int camera, int width) const {
  const auto snap = settings_.snapshot();
  RigPreviewRequest q;
  int sensor_w = 640, sensor_h = 480;
  {
    std::shared_lock lock(source_mutex_);
    if (!source_) throw CommandError("no source");
    const auto cams = source_->cameras();
    if (camera < 0 || camera >= static_cast<int>(cams.size())) throw CommandError("no camera " + std::to_string(camera));
    if (cams[static_cast<std::size_t>(camera)].width > 0) sensor_w = cams[static_cast<std::size_t>(camera)].width;
    if (cams[static_cast<std::size_t>(camera)].height > 0) sensor_h = cams[static_cast<std::size_t>(camera)].height;
  }
  std::string sees;
  if (const int i = snap->index_of("cameras." + std::to_string(camera) + ".sees"); i >= 0) {
    if (const auto* t = std::get_if<std::string>(&snap->value(i))) sees = *t;
  }
  q.left = sees == "left eye" || sees == "both eyes";
  q.right = sees == "right eye" || sees == "both eyes";
  if (!q.left && !q.right) throw CommandError("camera " + std::to_string(camera) + " sees " + (sees.empty() ? "nothing" : sees) + ": no eye to draw");
  q.camera = camera_rig(*snap, camera);
  q.shared = rig_shared(*snap);
  if (const int i = snap->index_of("calibration.display.distance"); i >= 0) {
    if (const auto* d = std::get_if<double>(&snap->value(i))) q.display_distance = *d;
  }
  // The sensor, scaled to the width asked for: each image pixel is that many sensor pixels.
  const double scale = std::clamp(width, 32, 1024) / static_cast<double>(sensor_w);
  q.width = std::max(16, static_cast<int>(std::lround(sensor_w * scale)));
  q.height = std::max(16, static_cast<int>(std::lround(sensor_h * scale)));
  q.camera.pixel_size /= scale;
  for (const auto& info : SourceRegistry::instance().all()) {
    if (!info.preview) continue;
    const RigPreviewImage image = info.preview(q);
    if (image.width <= 0 || image.pixels.empty()) continue;
    std::string pixels;
    append_base64(pixels, image.pixels.data(), image.pixels.size());
    return {{"width", image.width}, {"height", image.height}, {"pixels", std::move(pixels)},
            {"by", info.title.empty() ? info.name : info.title}};
  }
  throw CommandError("nothing draws previews: turn on a plugin that simulates eyes (Settings, Plugins)");
}

void Tracker::reset_rig(int camera) {
  std::shared_lock lock(source_mutex_);
  if (!source_) throw CommandError("no source");
  if (camera < 0) {
    // What the cameras share.
    const std::string key = source_->rig_key();
    if (key.empty()) throw CommandError("a file is playing: its rig is its own");
    save_rig_shared(key, nullptr);
    rig_shared_key_.clear();
    sync_rig(*source_, false);
    return;
  }
  if (camera >= static_cast<int>(source_->cameras().size())) throw CommandError("no camera " + std::to_string(camera));
  const std::string key = source_->camera_key(camera);
  if (key.empty()) throw CommandError("a file is playing: its rig is its own");
  save_camera_rig(key, nullptr);
  if (static_cast<std::size_t>(camera) < rig_keys_.size()) {
    rig_keys_[static_cast<std::size_t>(camera)].clear();
    rig_from_source_[static_cast<std::size_t>(camera)] = true;
  }
  sync_rig(*source_, false);
}

void Tracker::sync_camera_views(bool reset) {
  std::shared_lock lock(source_mutex_);
  if (!source_) return;
  sync_rig(*source_, reset);
  const auto snap = settings_.snapshot();
  const int n = static_cast<int>(source_->cameras().size());
  camera_view_defaults_.resize(std::max<std::size_t>(camera_view_defaults_.size(), static_cast<std::size_t>(n)));
  for (int c = 0; c < n; ++c) {
    const std::string path = "cameras." + std::to_string(c) + ".sees";
    const std::string def = camera_view_of(*source_, c);
    std::string& followed = camera_view_defaults_[static_cast<std::size_t>(c)];
    const int i = settings_.index_of(path);
    if (i < 0) {
      settings_.declare_choice(path, def, camera_views(),
                               "What this camera sees. Eyes are tracked; other views (scene, retina…) are recorded, and "
                               "plugins can add views of their own.");
      settings_.set(path, def, ChangeOrigin::Code);
    } else {
      const auto* now = std::get_if<std::string>(&snap->value(i));
      // Unless someone chose otherwise: what the source says now (a rig changed its cameras).
      if (reset || (now && *now == followed && *now != def)) settings_.set(path, def, ChangeOrigin::Code);
    }
    followed = def;
  }
}

void Tracker::install_source(FrameSourcePtr source, bool keep_camera_views) {
  source->declare_settings(settings_);
  {
    // What each camera sees (UI-SPEC 5.2): starts as the new source says, unless videos stand in
    // for the cameras (SPEC 16.1): they see what the cameras saw.
    const auto cams = source->cameras();
    camera_view_defaults_.assign(cams.size(), std::string());
    for (int c = 0; c < static_cast<int>(cams.size()); ++c) {
      const std::string path = "cameras." + std::to_string(c) + ".sees";
      const std::string def = camera_view_of(*source, c);
      settings_.declare_choice(path, def, camera_views(),
                               "What this camera sees. Eyes are tracked; other views (scene, retina…) are recorded, and "
                               "plugins can add views of their own.");
      if (!keep_camera_views) settings_.set(path, def, ChangeOrigin::Code);
      camera_view_defaults_[static_cast<std::size_t>(c)] = def;
    }
  }
  sync_rig(*source, true);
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

void Tracker::apply_values(const Json& values) {
  // A path no longer declared (a camera the source doesn't have) is left out.
  for (const auto& [path, value] : values.items()) (void)settings_.set_json(path, value, ChangeOrigin::Code);
}

void Tracker::restore_aside(const PlaybackState& pb, bool views) {
  if (pb.kind == "recording") {
    models_.clear_all();
    for (const auto& m : pb.aside_models) models_.set(m);
    follow_iris_locks();
  }
  // The eye regions as the profile had them (all of them: a recording may have set any).
  const auto snap = settings_.snapshot();
  for (int i = 0; i < snap->size(); ++i) {
    const ParamDesc& d = snap->desc(i);
    if (d.path.rfind("eyes.", 0) == 0) (void)settings_.set_json(d.path, Settings::value_to_json(d.default_value), ChangeOrigin::Code);
  }
  for (const auto& [path, value] : pb.aside.items()) {
    if (views || path.rfind("eyes.", 0) == 0) (void)settings_.set_json(path, value, ChangeOrigin::Code);
  }
  replay_.reset();
  reprocessing_ = false;
  recorded_timing_ = false;
  changed({"source", "calibration", "profile"});
}

FrameSourcePtr Tracker::playback_source(const PlaybackState& pb, bool reprocess) const {
  const bool loop = reprocess ? false : pb.loop;
  if (pb.kind == "videos") return make_video_source(pb.files, loop, pb.cameras);
  if (pb.kind == "recording") return make_recording_source(pb.folder, loop, reprocess);
  const auto reader = FileReaderRegistry::instance().find(pb.kind);
  if (!reader) throw CommandError("the plugin that reads " + pb.title + "s is off: turn it on in Settings, Plugins");
  return reader->open(pb.folder, loop, reprocess);
}

void Tracker::open_videos(const std::vector<std::string>& files, bool loop) {
  std::lock_guard lifecycle(lifecycle_mutex_);
  const State st = states_.state();
  if (st != State::Idle && st != State::Error) throw CommandError("stop tracking before opening videos");
  // They replace the profile's cameras: a file already open gives them back first.
  close_playback();
  const auto cams = source_->cameras();
  if (files.size() != cams.size()) {
    // Name the cameras, so the user knows which video goes where (SPEC 16.1).
    const auto snap = settings_.snapshot();
    std::string list;
    for (std::size_t c = 0; c < cams.size(); ++c) {
      const int i = settings_.index_of("cameras." + std::to_string(c) + ".sees");
      const std::string sees = i < 0 ? default_camera_view(static_cast<int>(c)) : std::get<std::string>(snap->value(i));
      list += (c ? ", camera " : "camera ") + std::to_string(c) + " sees " + (sees == "nothing" ? "nothing" : "the " + sees);
    }
    const std::string n = std::to_string(cams.size());
    throw CommandError("this setup has " + n + (cams.size() == 1 ? " camera (" : " cameras (") + list + "): choose " + n +
                       (cams.size() == 1 ? " video" : " videos, one per camera, in that order"));
  }
  calibrated_on_file_ = false;
  PlaybackState pb;
  pb.kind = "videos";
  pb.files = files;
  pb.loop = loop;
  pb.cameras = cams;
  pb.aside = describes_source_values();
  FrameSourcePtr source = playback_source(pb, false);  // throws if a file can't be read
  {
    std::lock_guard lock(profile_mutex_);
    playback_ = std::move(pb);
  }
  install_source(std::move(source), true);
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
  pb.kind = "recording";
  pb.title = "OpenIris recording";
  pb.folder = folder;
  pb.loop = loop;
  pb.session = session;
  FrameSourcePtr source = playback_source(pb, false);
  close_playback();
  pb.aside = describes_source_values();
  for (const auto& m : models_.all()) pb.aside_models.push_back(*m);
  {
    std::lock_guard lock(profile_mutex_);
    playback_ = pb;
  }
  install_source(std::move(source), false);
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
    apply_values(values);
  }
  // The recording's models, as they were when it started; the live path follows their changes.
  models_.clear_all();
  for (const auto& m : session->initial_models) models_.set(m);
  follow_iris_locks();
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
  pb.kind = reader.name;
  pb.title = reader.title;
  pb.folder = path;
  pb.loop = loop;
  pb.session = std::make_shared<const RecordedSession>(std::move(read));
  FrameSourcePtr source;
  try {
    source = reader.open(path, loop, false);
  } catch (const std::exception& e) {
    throw CommandError(e.what());
  }
  close_playback();
  pb.aside = describes_source_values();
  {
    std::lock_guard lock(profile_mutex_);
    playback_ = pb;
  }
  install_source(std::move(source), false);
  // What its cameras saw is the file's (install_source); the profile's eye regions are set aside.
  {
    const auto snap = settings_.snapshot();
    for (int i = 0; i < snap->size(); ++i) {
      const ParamDesc& d = snap->desc(i);
      if (d.path.rfind("eyes.", 0) == 0) (void)settings_.set_json(d.path, Settings::value_to_json(d.default_value), ChangeOrigin::Code);
    }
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
  {
    std::lock_guard lock(profile_mutex_);
    spec = source_spec_;
  }
  FrameSourcePtr cameras = make_source(spec);  // the profile's: opened only when tracking starts
  std::optional<PlaybackState> pb;
  {
    std::lock_guard lock(profile_mutex_);
    pb.swap(playback_);
  }
  install_source(std::move(cameras), false);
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
  if (playback_->kind == "videos") {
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
  if (p.contains("path") && !(open && open->kind != "videos" && fs::path(open->folder) == fs::path(p["path"].get<std::string>()))) {
    open_file(p["path"].get<std::string>(), false);
  } else if (p.contains("files") && !(open && open->kind == "videos" && open->files == p["files"].get<std::vector<std::string>>())) {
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
  install_source(playback_source(pb, true), true);
  // No raw video (the recorder leaves it out while reprocessing), and no setting changes for it:
  // the samples carry the settings' version from before the first frame.
  reprocessing_ = true;
  recorded_timing_ = pb.kind != "videos";  // a recording's, or a file's own frame numbers and times
  try {
    start(Pacing::AsFastAsPossible, p.value("name", std::string("reprocessed")));
  } catch (...) {
    reprocessing_ = false;
    recorded_timing_ = false;
    if (states_.state() == State::Error) states_.transition(State::Idle);
    install_source(playback_source(pb, false), true);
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
  if (session->sidecar.contains("calibration") && session->sidecar["calibration"].is_array()) {
    for (const auto& s : steps_of(session->sidecar["calibration"], StepGroup::Calibration)) recorded.insert(s.component);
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
  if (pb->kind == "videos") {
    j["files"] = pb->files;
    return j;
  }
  if (pb->kind != "recording") {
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
  if (!ids.empty() && side.contains("pipeline") && side["pipeline"] != pipeline) {
    j["recorded_pipeline"] = side["pipeline"];
    j["note"] = "the calibration models were fitted on measures from other stages (recorded_pipeline): calibrated data may be biased";
  }
  return j;
}

void Tracker::follow_iris_locks() {
  const auto locks = iris_locks(models_);
  for (int e = 0; e < kEyeCount; ++e) {
    const IrisLock& l = locks[static_cast<std::size_t>(e)];
    if (l.locked()) (void)settings_.set(std::string(kSubjectIrisMm) + (e == 0 ? ".left" : ".right"), l.mm, ChangeOrigin::Code);
  }
}

void Tracker::replay_to(std::int64_t position, bool jumped) {
  const RecordedSession& s = *replay_;
  auto apply = [&](const ModelChange& c) {
    if (c.model) models_.set(*c.model);
    else if (c.id.empty()) models_.clear_all();
    else models_.clear(c.id);
  };
  // Models: each change applies from the frame after the one it was fitted on. A file a plugin
  // reads has none: the profile's stay (SPEC 16.8).
  const bool replay_models = s.replays_models && !calibrated_on_file_.load();
  if (replay_models && jumped) {
    models_.clear_all();
    for (const auto& m : s.initial_models) models_.set(m);
    std::size_t k = 0;
    for (; k < s.model_changes.size() && s.model_changes[k].position < position; ++k) apply(s.model_changes[k]);
    replay_models_applied_ = k;
  } else if (replay_models) {
    while (replay_models_applied_ < s.model_changes.size() && s.model_changes[replay_models_applied_].position < position) {
      const auto& c = s.model_changes[replay_models_applied_++];
      apply(c);
      add_event(c.event);  // a new session records the models it used, as the original did
    }
  }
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

void Tracker::start(Pacing pacing, const std::string& record_name) {
  std::lock_guard lifecycle(lifecycle_mutex_);
  if (!states_.transition(State::Starting)) {
    throw CommandError(std::string("can't start tracking while ") + to_string(states_.state()));
  }
  try {
    pacing_ = pacing;
    // The cameras the source has now (a rig's settings may have changed them), and what each sees.
    sync_camera_views(false);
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
    // A recording replays its models and events from where it starts (SPEC 16.2): the models
    // in effect are its first ones until the live path reaches its position.
    {
      std::lock_guard lock(profile_mutex_);
      replay_ = playback_ ? playback_->session : nullptr;
    }
    replay_next_event_ = 0;
    replay_models_applied_ = 0;
    replay_started_ = false;
    if (replay_ && replay_->replays_models && !calibrated_on_file_.load()) {
      models_.clear_all();
      for (const auto& m : replay_->initial_models) models_.set(m);
    }
    // Color only when a step uses it (SPEC 8.1): said before the camera opens.
    const bool color = color_wanted_.load(std::memory_order_relaxed);
    source_->set_color(color);
    // Take the hardware now, not when the source was chosen (a webcam opens here).
    source_->open();
    const auto cams = source_->cameras();
    if (cams.empty()) throw std::runtime_error("the source has no cameras");
    if (static_cast<int>(cams.size()) > kMaxCameras) throw std::runtime_error("too many cameras");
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

    // Pool: enough frames for engine.pool_seconds of all cameras, within 1 GB; frames with room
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
    const double seconds = std::get<double>(snap->value(settings_.index_of("engine.pool_seconds")));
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
    {
      std::lock_guard lock(drop_report_mutex_);
      drop_reported_ = {};
      drop_report_time_ = now();
    }

    for (auto& p : phases_) p.store(static_cast<int>(Phase::Idle));
    {
      std::lock_guard lock(pool_mutex_);  // stats_json() reads the queue sizes from other threads
      ingest_ = std::make_unique<BoundedQueue<FrameRef>>(count);
      live_mailbox_ = std::make_unique<Mailbox<FrameSet>>();
      live_queue_ = std::make_unique<BoundedQueue<FrameSet>>(8);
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
      const std::size_t past = past_capacity(*snap, cams);
      // The steps that read ahead (23.3): each one's windows and delay, live or reprocessing
      // (decision 3); the samples they keep, for the longest past and delay, at the cameras' rate.
      constexpr std::size_t kAheadQueue = 1024;
      std::vector<AheadStep> ahead_steps;
      double longest = 0.0;
      for (const auto& w : ahead_windows(*snap, reprocessing_.load())) {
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
      const bool ahead = !ahead_steps.empty();
      const std::size_t kept =
          ahead ? static_cast<std::size_t>(std::ceil(std::min(longest, 60.0) / past_period_ * 1.25)) + 8 : 0;
      // Room for every sample the analysis and the recorder can be holding, those in flight, those
      // the window of the past keeps, and those waiting for the steps that read ahead.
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
    // A file that played to its end starts again from the beginning (SPEC 16.4).
    if (finished_.load() && source_->capabilities().seekable) source_->seek(0);
    source_ended_ = false;
    seeks_at_start_ = seeks_.load(std::memory_order_relaxed);
    file_clock_ = source_->capabilities().seekable;
    helper_quit_ = false;
    finished_ = false;
    cameras_active_ = static_cast<int>(cams.size());
    helper_job_ = std::make_unique<Signal>();
    helper_done_ = std::make_unique<Signal>();
    // Spinning only buys latency in real time; offline it would just take cores from processing.
    // With fewer than 6 cores, the spinning threads (live, helper) would compete with the cameras,
    // recording and UI for too few cores: don't spin there.
    const unsigned cores = std::thread::hardware_concurrency();
    spin_seconds_ = pacing == Pacing::RealTime && (cores == 0 || cores >= 6)
                        ? std::get<double>(snap->value(settings_.index_of("engine.live_spin"))) / 1000.0
                        : 0.0;
    running_ = true;

    // Recording from the very first frame (offline processing): create the recorder before any
    // frame flows.
    std::string record_folder;
    if (!record_name.empty()) record_folder = create_recorder(record_name);
    request_fine_timer();
    fine_timer_ = true;
    source_->start(pacing);
    analysis_thread_ = std::thread([this] { analysis_loop(); });
    if (ahead_running_) ahead_thread_ = std::thread([this] { ahead_loop(); });
    helper_thread_ = std::thread([this] { helper_loop(); });
    live_thread_ = std::thread([this] { live_loop(); });
    sync_thread_ = std::thread([this] { sync_loop(); });
    for (int c = 0; c < static_cast<int>(cams.size()); ++c) {
      camera_threads_.emplace_back([this, c] { camera_loop(c); });
    }
    states_.transition(State::Tracking);
    add_event("core", "tracking started (" + source_->name() + ")");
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
      settings_.set_logging(false);
    }
    states_.transition(State::Stopping);
    states_.transition(State::Idle);
    throw CommandError(std::string("can't start tracking: ") + e.what());
  }
}

void Tracker::join_threads() {
  running_ = false;
  if (source_) source_->stop();
  if (ingest_) ingest_->close();
  for (auto& t : camera_threads_) {
    if (t.joinable()) t.join();
  }
  camera_threads_.clear();
  if (sync_thread_.joinable()) sync_thread_.join();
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
  if (ingest_) ingest_->clear();
  if (live_queue_) live_queue_->clear();
  if (fine_timer_) {
    release_fine_timer();
    fine_timer_ = false;
  }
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
    keep_run = run_.active && ((run_.fixations && run_.found) || run_.refining);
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
        install_source(playback_source(*pb, false), true);
      } catch (const std::exception& e) {
        log_warning("playback", std::string("the file can't be played again: ") + e.what());
      }
    }
  }
}

std::string Tracker::start_recording(const std::string& name_arg) {
  std::lock_guard lifecycle(lifecycle_mutex_);
  if (states_.state() != State::Tracking) throw CommandError("start tracking before recording");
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
  cfg.video_format = parse_video_format(text("recording.video_format")).value_or(VideoFormat::Oivid);
  cfg.shapes = flag("recording.shapes");
  cfg.outputs = record_outputs();
  {
    std::lock_guard lock(profile_mutex_);
    cfg.layout = layout_;
    for (const auto& d : declarations_) {
      for (const auto& o : d.provides) cfg.view_corners = cfg.view_corners || o.def->id == "views";
    }
  }
  // Offline, the recorder may be slower than processing: wait for it rather than lose rows.
  cfg.wait_for_room = pacing_ == Pacing::AsFastAsPossible;
  cfg.compression_level = static_cast<int>(std::get<std::int64_t>(snap->value(settings_.index_of("recording.compression_level"))));
  cfg.queue_frames = pool_ ? pool_->capacity() : 4000;
  cfg.eyes = eye_mapping();
  cfg.views = run_views_;

  // The calibration in effect (pipeline, calibration, models), for replaying the session; the runs
  // behind the models, frames and all, are copied into it below.
  Json extra = calibration_in_effect();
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
  keep_calibration_runs(cfg.folder);  // after: what can't be kept is in its events
  settings_.set_logging(true);
  return cfg.folder.string();
}

void Tracker::keep_calibration_runs(const fs::path& session) {
  // Each model's run, and the runs it came from (a drift check's `from`: the grid it moved).
  std::vector<fs::path> todo;
  for (const auto& m : models_.all()) {
    if (!m->file.empty()) todo.emplace_back(m->file);
  }
  std::set<fs::path> done;
  const fs::path into = session / "calibrations";
  while (!todo.empty() && done.size() < 64) {
    const fs::path file = todo.back();
    todo.pop_back();
    if (!done.insert(file).second) continue;
    std::error_code ec;
    if (!fs::is_regular_file(file, ec)) {
      add_event("calibration", "the run behind a model in effect isn't there to keep with the recording: " + file.string());
      continue;
    }
    Json content;
    try {
      content = read_calibration_file(file);
    } catch (const std::exception& e) {
      add_event("calibration", std::string("not kept with the recording: ") + e.what());
      continue;
    }
    fs::create_directories(into, ec);
    // Its images beside it too (a placement by hand's zero, PLUGINS-SPEC 8.8.1).
    std::vector<std::string> names{file.filename().string()};
    for (const auto& im : content.value("images", Json::array())) names.push_back(im.value("file", ""));
    for (const auto& name : names) {
      if (name.empty() || fs::exists(into / name, ec)) continue;  // made during it, or kept already
      fs::copy_file(file.parent_path() / name, into / name, ec);
      if (ec) add_event("calibration", "couldn't keep " + name + " with the recording: " + ec.message());
    }
    if (const Json from = content.value("from", Json()); from.is_string()) todo.emplace_back(from.get<std::string>());
  }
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
  settings_.set_logging(false);
  if (states_.state() == State::Recording) states_.transition(State::Tracking);
  recorder->close();  // flushes the queues; the threads above no longer push to it
  remember_compression(*recorder);
}

void Tracker::remember_compression(const Recorder& recorder) {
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
  const double keep = 1e6 * static_cast<double>(std::get<std::int64_t>(snap->value(settings_.index_of("recording.keep_free_mb"))));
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
  log_error("recording", text);
  Event e;
  e.source = "core";
  e.type = "disk_full";
  e.message = text;
  e.data = {{"free_bytes", free_bytes}, {"folder", rec->folder().string()}};
  add_event(std::move(e));  // into the recording too: it's still attached
  int consumer = 0;
  {
    std::lock_guard lock(recorder_mutex_);
    recorder_.reset();
    consumer = std::exchange(recorder_consumer_, 0);
  }
  settings_.set_logging(false);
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
  const double keep = 1e6 * static_cast<double>(std::get<std::int64_t>(snap->value(settings_.index_of("recording.keep_free_mb"))));
  const bool recording = states_.state() == State::Recording;

  // Bytes per second: measured while recording; else the cameras' pixels per second over how much
  // the format shrinks them (.oivid: as the last recording did, else a cautious 3x).
  double raw = 0;
  {
    std::shared_lock source_lock(source_mutex_);
    if (source_) {
      for (const auto& c : source_->cameras()) raw += static_cast<double>(c.width) * c.height * std::max(0.0, c.frame_rate);
    }
  }
  const double shrink = format == "mp4" ? 20.0 : format == "mkv" ? 2.0 : last_compression_.load() > 1.0 ? last_compression_.load() : 3.0;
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

void Tracker::add_event(const std::string& source, const std::string& message) {
  // Into the program's log too (not analysis events: the overload below; they're data).
  log(message.rfind("error", 0) == 0 ? LogLevel::Error : LogLevel::Info, source, message);
  add_event(source, message, last_frame_number_.load());
}

void Tracker::add_event(const std::string& source, const std::string& message, std::uint64_t frame_number) {
  Event e;
  e.frame_number = frame_number;
  e.source = source;
  e.message = message;
  add_event(std::move(e));
}

void Tracker::add_event(Event e) {
  if (std::isnan(e.time)) e.time = now();
  if (std::isnan(e.happened)) e.happened = e.time;
  std::shared_ptr<Recorder> rec;
  {
    std::lock_guard lock(recorder_mutex_);
    rec = recorder_;
  }
  if (rec) rec->push(e);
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
  d.unpaired = unpaired_.load();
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
  return d;
}

void Tracker::report_drops(bool now_anyway) {
  std::lock_guard lock(drop_report_mutex_);
  const double t = now();
  if (!now_anyway && t - drop_report_time_ < 1.0) return;
  const DropTotals d = drop_totals();
  // A new recorder counts its own drops from zero.
  if (d.not_recorded < drop_reported_.not_recorded) drop_reported_.not_recorded = 0;
  auto since = [](std::uint64_t now_total, std::uint64_t then) { return now_total > then ? now_total - then : 0; };
  const DropTotals delta{since(d.camera, drop_reported_.camera), since(d.no_free_frame, drop_reported_.no_free_frame),
                         since(d.recording_behind, drop_reported_.recording_behind), since(d.unpaired, drop_reported_.unpaired),
                         since(d.not_recorded, drop_reported_.not_recorded)};
  drop_reported_ = d;
  drop_report_time_ = t;
  if (delta.camera + delta.no_free_frame + delta.recording_behind + delta.unpaired + delta.not_recorded == 0) return;

  Event e;
  e.time = t;
  e.frame_number = last_frame_number_.load();
  e.source = "core";
  e.type = "frames_dropped";
  e.data = Json::object();
  std::string text;
  auto part = [&](const char* key, std::uint64_t n, const char* words) {
    if (n == 0) return;
    e.data[key] = n;
    text += (text.empty() ? "" : ", ") + std::to_string(n) + " " + words;
  };
  part("camera", delta.camera, "lost by the cameras");
  part("recording_behind", delta.recording_behind, "lost because recording fell behind (no free frame)");
  part("no_free_frame", delta.no_free_frame, "lost for want of a free frame");
  part("unpaired", delta.unpaired, "without a partner");
  part("not_recorded", delta.not_recorded,
       d.video_failed ? "frame sets tracked but not recorded (the camera videos can't be written: the log says why)"
                      : "frame sets tracked but not recorded");
  if (d.video_failed) e.data["video_failed"] = true;
  e.message = "frames dropped: " + text;
  log(LogLevel::Warning, "core", e.message);
  add_event(std::move(e));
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
  // Since the last frame this camera got: it waited for a free pool frame, and whether the
  // recording's queue then held most of the pool. Frames the camera delivered meanwhile were lost
  // for want of memory, not by the camera.
  bool waited_for_frame = false;
  bool recording_held_pool = false;
  const int cameras = static_cast<int>(source_->cameras().size());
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
        if (!waited_for_frame) {
          waited_for_frame = true;
          std::shared_ptr<Recorder> rec;
          {
            std::lock_guard lock(recorder_mutex_);
            rec = recorder_;
          }
          // Each queued set holds one frame per camera.
          recording_held_pool = rec && rec->queue_depth() * static_cast<std::size_t>(cameras) * 2 >= pool_->in_use();
        }
        std::this_thread::sleep_for(std::chrono::microseconds(200));
        if (pacing_ == Pacing::RealTime) {
          // Let the source advance past the frame we couldn't take.
        }
        continue;
      }
      set_phase(camera, Phase::Grab);
      if (!source_->grab(camera, *f.writable())) {
        // The source ended (a file without looping), or we're stopping. When the last camera
        // ends on its own, close the ingest queue: sync and the live path then finish
        // everything in flight and report the run finished.
        if (running_ && cameras_active_.fetch_sub(1) == 1) ingest_->close();
        return;
      }
      const auto n = f->info().frame_number;
      if (have_last && n > last_number + 1) {
        const std::uint64_t missing = n - last_number - 1;
        gaps_[static_cast<std::size_t>(camera)].fetch_add(missing);
        if (waited_for_frame) {
          lost_no_free_frame_[static_cast<std::size_t>(camera)].fetch_add(missing);
          if (recording_held_pool) lost_recording_behind_.fetch_add(missing);
        }
      }
      waited_for_frame = recording_held_pool = false;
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

void Tracker::sync_loop() {
  configure_current_thread("oi-sync", realtime_priority(ThreadPriority::High));
  constexpr int kSlot = kMaxCameras;
  struct Exit {
    Tracker* t;
    ~Exit() { t->set_phase(kMaxCameras, Phase::Exited); }
  } exit_marker{this};
  set_phase(kSlot, Phase::PopIngest);
  const int n = static_cast<int>(source_->cameras().size());
  // The eye regions can change while tracking (dragged in the UI): re-read them when the
  // settings change. Checking the version is cheap. The views themselves (which eye, which
  // camera) are the run's: their regions follow the settings, not their number.
  std::vector<EyeRegion> mapping = run_views_;
  std::uint32_t face_cameras = 0;  // which cameras see the face, for face steps
  auto refresh_regions = [&] {
    const auto fresh = views();
    const auto snap = settings_.snapshot();
    face_cameras = 0;
    for (int c = 0; c < n && c < 32; ++c) {
      const int i = settings_.index_of("cameras." + std::to_string(c) + ".sees");
      const std::string sees = i < 0 ? default_camera_view(c) : std::get<std::string>(snap->value(i));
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
  std::uint64_t sequence = 0;
  double rate_t0 = now();
  double next_drop_check = rate_t0 + 1.0;
  try {
    while (auto item = ingest_->pop()) {
      FrameRef f = std::move(*item);
      const int cam = f->info().camera;
      if (cam < 0 || cam >= n) continue;
      pending[static_cast<std::size_t>(cam)].push_back(std::move(f));

      // Emit every complete set: all cameras' oldest frames share a frame number.
      while (true) {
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
          while (!q.empty() && q.front()->info().frame_number < target) {
            q.pop_front();  // its partner was dropped by the other camera
            unpaired_.fetch_add(1, std::memory_order_relaxed);
          }
          if (q.empty() || q.front()->info().frame_number != target) aligned = false;
        }
        if (!aligned) continue;

        if (const std::uint64_t v = settings_.snapshot()->version(); v != mapping_version) {
          mapping_version = v;
          refresh_regions();
        }
        FrameSet set;
        set.sequence = sequence++;
        set.camera_count = n;
        set.set_views(mapping);
        set.face_cameras = face_cameras;
        for (int c = 0; c < n; ++c) {
          auto& q = pending[static_cast<std::size_t>(c)];
          set.frames[static_cast<std::size_t>(c)] = std::move(q.front());
          q.pop_front();
        }
        framesets_.fetch_add(1, std::memory_order_relaxed);
        last_frame_number_.store(set.frame_number(), std::memory_order_relaxed);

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
        // Live path: newest set (real time) or every set (offline).
        if (pacing_ == Pacing::RealTime) {
          if (live_mailbox_->put(std::move(set))) live_skipped_.fetch_add(1, std::memory_order_relaxed);
        } else {
          set_phase(kSlot, Phase::PushLive);
          if (!live_queue_->push(std::move(set))) return;
          set_phase(kSlot, Phase::PopIngest);
        }
      }
      // A stalled camera mustn't make the others pile up.
      for (int c = 0; c < n; ++c) {
        auto& q = pending[static_cast<std::size_t>(c)];
        while (q.size() > 64) {
          q.pop_front();
          unpaired_.fetch_add(1, std::memory_order_relaxed);
        }
      }
      (void)rate_t0;
      // Losses, at most once a second; checked here because sync sees every frame.
      if (const double t = now(); t >= next_drop_check) {
        next_drop_check = t + 1.0;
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
      context.now = sample_time(sample.info);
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

void Tracker::live_loop() {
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
  try {
    while (true) {
      set_phase(kSlot, Phase::PopLive);
      std::optional<FrameSet> set = pacing_ == Pacing::RealTime ? live_mailbox_->take(spin_seconds_) : live_queue_->pop();
      if (!set) break;
      set_phase(kSlot, Phase::Process);
      // The frame's sample (PLUGINS-SPEC 3.10): from the pool, empty. The pool has room for every
      // sample the analysis queue can hold, so it never runs out.
      SampleRef ref = sample_pool_->acquire();
      if (!ref) throw std::runtime_error("no free sample (the sample pool is too small)");
      SampleBlock& b = *ref.writable();
      b.info.times.arrival = set->arrival_time();
      b.info.times.process_start = now();
      const auto settings = settings_.snapshot();
      b.info.settings_version = settings->version();
      b.info.sequence = set->sequence;
      b.info.frame_number = set->frame_number();
      if (set->camera_count > 0 && set->frames[0]) {
        b.info.hw_timestamp = set->frames[0]->info().hw_timestamp;
        b.info.source_position = set->frames[0]->info().source_position;
      }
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
      if (source_writes_.load(std::memory_order_relaxed)) source_->write(*set, b);
      for (std::size_t i = 0; i < frameset_stages_.size(); ++i) {
        FrameSetContext context{.set = *set, .settings = *settings, .sample = b, .models = Models(&models_)};
        if (i < frameset_windows_.size() && frameset_windows_[i] > 0 && past_.capacity() > 0) {
          context.past = Past(&past_, frameset_windows_[i], sample_time(b.info), past_period_);
        }
        frameset_stages_[i]->process(context);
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
      // The images a procedure reads, handed to it with this frame (PLUGINS-SPEC 3.2).
      if (run_reads_images_.load(std::memory_order_relaxed)) hand_images_to_procedure(b);
      // Calibrated data from the models in effect (PLUGINS-SPEC 8).
      const Models models(&models_);
      for (auto& c : calibrations_) c->apply(b, models, *settings);
      b.info.times.process_end = now();
      // It joins the window of the past, for the next frames' steps (between frames: no step reads
      // it now).
      if (past_.capacity() > 0) past_.push(ref);
      live_processed_.fetch_add(1, std::memory_order_relaxed);
      set_phase(kSlot, Phase::Publish);
      publish(std::move(ref), *set);
    }
    // The analysis thread says "finished" once it has seen every sample too: after the steps that
    // read ahead, when there are some (they close its queue once they've finished theirs).
    source_ended_ = running_.load();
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
  // A component's events, as they are: type, fields, and when they happened (PLUGINS-SPEC 3.9).
  // Reprocessing a recording, everything is on the recording's clock (SPEC 16.5): an event was
  // decided when the sample it was found on arrived, not now.
  double decided = kNaN;
  auto emit = [&](const Analysis& a) {
    for (auto& ae : analysis_events_) {
      Event e;
      e.time = decided;
      e.happened = ae.time;
      e.frame_number = ae.frame_number;
      e.source = a.name();
      e.type = ae.type;
      e.message = ae.type;
      e.data = std::move(ae.data);
      add_event(std::move(e));
    }
    analysis_events_.clear();
  };
  std::uint64_t last_frame = 0;
  double last_arrival = kNaN;
  try {
    while (true) {
      set_phase(kSlot, Phase::WaitJob);
      std::optional<SampleRef> s = analysis_queue_->pop();
      if (!s) break;
      set_phase(kSlot, Phase::Process);
      const SampleBlock& b = **s;
      const auto settings = settings_.snapshot();
      if (procedure_active_.load(std::memory_order_relaxed)) advance_procedure(b);
      const bool recorded_clock = recorded_timing_.load(std::memory_order_relaxed);
      for (auto& a : analysis_) {
        analysis_events_.clear();
        if (b.info.discontinuity) {
          // The samples jumped (a seek, a loop): end what was going on, and start afresh.
          decided = recorded_clock ? last_arrival : kNaN;
          a->close_spans(recorded_clock ? last_arrival : now(), last_frame, analysis_events_);
          emit(*a);
          a->reset();
        }
        decided = recorded_clock ? b.info.times.arrival : kNaN;
        a->process(b, *settings, analysis_events_);
        emit(*a);
      }
      last_frame = b.info.frame_number;
      last_arrival = b.info.times.arrival;
    }
    // Tracking stops: every start gets its end.
    const bool recorded_clock = recorded_timing_.load(std::memory_order_relaxed);
    decided = recorded_clock ? last_arrival : kNaN;
    for (auto& a : analysis_) {
      analysis_events_.clear();
      a->close_spans(recorded_clock ? last_arrival : now(), last_frame, analysis_events_);
      emit(*a);
    }
    if (source_ended_ && running_) {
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
  row.t = block->info.times.arrival;
  if (file_clock_.load(std::memory_order_relaxed) && block->info.source_position >= 0) {
    row.file_t = block->info.hw_timestamp;  // the frame's time in the file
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
      double head[3] = {NAN, NAN, NAN};
      if (plan->head) {
        if (const auto h = block->read<out::HeadOrientation>(); h.good()) {
          ypr_from_head_euler(h->euler, head[0], head[1], head[2]);  // as people read them (SPEC 9.3)
        }
      }
      for (std::size_t k = 0; k < plan->source.size(); ++k) {
        const int src = plan->source[k];
        if (src >= 0 && same_layout) row.v[k] = static_cast<float>(plan->scratch[static_cast<std::size_t>(src)]);
        else if (src < 0 && src > TracePlan::kNone) row.v[k] = static_cast<float>(head[-1 - src]);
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
    while (!history_.empty() && history_.front().t < row.t - kHistorySeconds) history_.pop_front();
  }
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
    out.t.push_back(r.t);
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

SampleRef Tracker::latest_sample() const {
  std::lock_guard lock(data_mutex_);
  return latest_;
}

Traces Tracker::trace_since(double since, std::size_t max_points) const {
  Traces out;
  out.names = trace_columns();
  const std::size_t channels = std::min<std::size_t>(out.names.size(), kTraceChannels);
  out.names.resize(channels);
  out.columns.resize(channels);
  std::lock_guard lock(data_mutex_);
  // Find the first row after `since`, then copy evenly thinned rows: short work under the lock.
  std::size_t lo = 0;
  std::size_t hi = history_.size();
  while (lo < hi) {  // first row with t > since
    const std::size_t mid = lo + (hi - lo) / 2;
    if (history_[mid].t <= since) lo = mid + 1;
    else hi = mid;
  }
  const std::size_t n = history_.size() - lo;
  const std::size_t stride = max_points > 0 ? std::max<std::size_t>(1, n / max_points) : 1;
  out.stride = stride;
  out.t.reserve(n / stride + 1);
  out.file_t.reserve(n / stride + 1);
  out.position.reserve(n / stride + 1);
  for (auto& c : out.columns) c.reserve(n / stride + 1);
  for (std::size_t i = lo; i < history_.size(); i += stride) {
    const TraceRow& r = history_[i];
    out.t.push_back(r.t);
    out.file_t.push_back(r.file_t);
    out.position.push_back(r.position);
    for (std::size_t k = 0; k < channels; ++k) out.columns[k].push_back(r.v[k]);
  }
  return out;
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
  const double t = b.info.times.arrival;
  // Its row, stamped with the sample's time (PLUGINS-SPEC 23.4): near the newest, a delay back.
  std::lock_guard lock(data_mutex_);
  for (std::size_t r = history_.size(); r-- > 0;) {
    TraceRow& row = history_[r];
    if (row.t < t) break;
    if (row.t != t) continue;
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
  st.source = source_ ? source_->name() : "";
  st.playback = std::move(playback_kind);
  st.playback_name = std::move(playback_name);
  st.playback_title = std::move(playback_title);
  st.reprocessing = reprocessing_.load();
  st.teaching = teaching_.load();
  st.playback_calibrated = calibrated_on_file_.load();
  const int n = source_ ? static_cast<int>(source_->cameras().size()) : 0;
  for (int c = 0; c < n; ++c) {
    st.grabbed.push_back(grabbed_[static_cast<std::size_t>(c)].load());
    st.camera_gaps.push_back(gaps_[static_cast<std::size_t>(c)].load());
    st.lost_no_free_frame.push_back(lost_no_free_frame_[static_cast<std::size_t>(c)].load());
  }
  st.lost_recording_behind = lost_recording_behind_.load();
  st.finished = finished_.load();
  st.pool_exhausted = pool_exhausted_.load();
  st.framesets = framesets_.load();
  st.unpaired = unpaired_.load();
  st.live_processed = live_processed_.load();
  st.live_skipped = live_skipped_.load();
  st.analysis_dropped = analysis_dropped_.load();
  st.ahead_dropped = ahead_dropped_.load();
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
      const double t_end = history_.back().t;
      std::size_t k = 0;
      while (k < history_.size() && history_[history_.size() - 1 - k].t > t_end - 1.0) ++k;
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
  if (!source_ || source_->cameras().empty()) return st;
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
      const double keep = 1e6 * static_cast<double>(std::get<std::int64_t>(snap->value(settings_.index_of("recording.keep_free_mb"))));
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
  s.lost_no_free_frame = j.value("lost_no_free_frame", std::vector<std::uint64_t>{});
  s.lost_recording_behind = j.value("lost_recording_behind", std::uint64_t{0});
  s.pool_exhausted = j.value("pool_exhausted", std::uint64_t{0});
  s.framesets = j.value("framesets", std::uint64_t{0});
  s.unpaired = j.value("unpaired", std::uint64_t{0});
  s.live_processed = j.value("live_processed", std::uint64_t{0});
  s.live_skipped = j.value("live_skipped", std::uint64_t{0});
  s.analysis_dropped = j.value("analysis_dropped", std::uint64_t{0});
  s.ahead_dropped = j.value("ahead_dropped", std::uint64_t{0});
  s.live_rate = j.value("live_rate_hz", 0.0);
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
         const int n = source_ ? static_cast<int>(source_->cameras().size()) : 0;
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
      {"lost_no_free_frame", s.lost_no_free_frame},
      {"lost_recording_behind", s.lost_recording_behind},
      {"pool_exhausted", s.pool_exhausted},
      {"framesets", s.framesets},
      {"unpaired", s.unpaired},
      {"live_processed", s.live_processed},
      {"live_skipped", s.live_skipped},
      {"analysis_dropped", s.analysis_dropped},
      {"ahead_dropped", s.ahead_dropped},
      {"live_rate_hz", s.live_rate},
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

FrameSourcePtr Tracker::make_source(const Json& spec) const {
  const std::string type = spec.value("type", "synthetic");
  if (type == "synthetic") return std::make_unique<SyntheticEyeSource>();
  if (type == "video") return make_video_source(spec.at("files").get<std::vector<std::string>>(), spec.value("loop", true));
  if (type == "samples") {
    // Without files: the sample videos, wherever they are.
    auto files = spec.contains("files") ? spec.at("files").get<std::vector<std::string>>() : find_sample_videos();
    if (files.empty()) {
      throw CommandError("sample videos not found: set OPENIRIS_SAMPLE_VIDEOS to the OpenIris sample-videos folder");
    }
    return make_sample_loop_source(files, spec.value("frame_rate", 0.0));
  }
  if (type == "recording") return make_recording_source(spec.at("folder").get<std::string>(), spec.value("loop", true));
  if (type == "webcam") {
    return make_webcam_source(0);  // which camera, and its size: the source's settings
  }
  // A plugin's (PLUGINS-SPEC 17): Spinnaker cameras, for example.
  if (const auto component = SourceRegistry::instance().find(type)) return component->create(spec);
  throw CommandError("unknown source type \"" + type + "\"" + not_loaded_hint(type));
}

void Tracker::add_source_commands() {
  // The sources plugins add (PLUGINS-SPEC 17): source.<name> chooses one, <name>.list lists its
  // devices (spinnaker.list). A plugin turned off leaves its commands, refusing (its source is gone).
  const StateSet idle{State::Idle, State::Error};
  for (const auto& info : SourceRegistry::instance().all()) {
    const std::string type = info.name;
    if (commands_.available("source." + type)) continue;
    commands_.add({"source." + type, info.description, idle, [this, type](const Json&) {
                     const Json spec = {{"type", type}};
                     use_source(make_source(spec));
                     set_source_spec(spec);
                     return Json{{"source", type}};
                   }});
    if (info.list) {
      commands_.add({type + ".list", "The devices of the source \"" + type + "\" connected now.", StateSet::all(),
                     [type](const Json&) {
                       const auto i = SourceRegistry::instance().find(type);
                       return i && i->list ? i->list() : Json::object();
                     }});
    }
  }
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
    if (on) add_source_commands();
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

void Tracker::apply_webcam_params(const Json& p) {
  // The source.webcam command's parameters, as the webcam's settings.
  static const std::pair<const char*, const char*> kParams[] = {
      {"index", "source.webcam.camera"}, {"width", "source.webcam.width"}, {"height", "source.webcam.height"},
      {"fps", "source.webcam.fps"}};
  for (const auto& [key, path] : kParams) {
    if (!p.contains(key)) continue;
    const std::string err = settings_.set_json(path, p[key], ChangeOrigin::Code);
    if (!err.empty()) throw CommandError(err);
  }
}

void Tracker::set_source_spec(Json spec) {
  std::lock_guard lock(profile_mutex_);
  source_spec_ = std::move(spec);
}

namespace {
// Machine settings: where things are on this computer. Profiles neither set nor reset them.
// The rig belongs to the cameras, kept for each on this computer (PLUGINS-SPEC 8.9).
bool is_machine_setting(const std::string& path) {
  return path == "recording.folder" || path == "profiles.folder" || path == kDebugMode || path.rfind("rig.", 0) == 0;
}
}  // namespace

std::vector<ProfileInfo> Tracker::profiles() const {
  std::vector<ProfileInfo> out;
  {
    // While a recording is open, its own stages and settings are a profile too (SPEC 16.2).
    std::lock_guard lock(profile_mutex_);
    if (playback_ && playback_->kind == "recording" && playback_->session) {
      // Listed even when it needs a plugin that's off: reprocessing as recorded says which.
      out.push_back({kAsRecordedProfile, "The steps and settings \"" + playback_->session->name + "\" was recorded with.",
                     true, {}, plugins_off_for(as_recorded_profile(*playback_->session, source_spec_))});
    }
  }
  // A built-in profile that needs a plugin that's off isn't listed (PLUGINS-SPEC 21.4).
  for (const auto& p : built_in_profiles()) {
    if (!plugins_off_for(p).empty()) continue;
    const std::string name = p["name"];
    out.push_back({name, p.value("description", ""), true, {}, {}, ProfileRegistry::instance().plugin_of(name)});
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
      user.push_back({j["name"], j.value("description", ""), false, entry.path(), plugins_off_for(j)});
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
    if (name == kAsRecordedProfile && playing && playing->kind == "recording" && playing->session) {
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
  if (auto problems = validate_profile(profile); !problems.empty()) throw CommandError("invalid profile: " + problems[0]);

  // Build what can fail first, so a bad profile leaves the current setup untouched.
  const Json spec = profile.value("source", Json{{"type", "synthetic"}});
  FrameSourcePtr source = make_source(spec);
  if (playing && playing->kind == "videos" && source->cameras().size() != playing->files.size()) {
    throw CommandError("close the videos first: " + std::to_string(playing->files.size()) + " videos replace the cameras, and \"" +
                       name + "\" has " + std::to_string(source->cameras().size()) + " cameras");
  }
  // Its steps (PLUGINS-SPEC 18): the pipeline's two lists, the calibration and the analysis.
  const Json pipeline = profile.value("pipeline", Json{{"eye", {"pupil.centroid.approx", "glints.blob", "pupil.centroid"}}});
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
  if (playing && playing->kind == "recording") {
    std::lock_guard lock(profile_mutex_);
    if (playback_) playback_->aside_models.clear();
  } else {
    models_.clear_all();
  }
  // The camera views and eye regions of the file playing stay (SPEC 16.1, 16.2).
  const Json playing_values = playing ? describes_source_values() : Json();
  // Layers (spec 13.2): defaults, then the profile.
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
  // What each camera sees, and an eye's other views' own settings (".left_2"…), exist once the
  // profile's settings have made the cameras and the views: each is loaded after them.
  auto sees = [](const std::string& path) {
    return path.rfind("cameras.", 0) == 0 && path.size() > 5 && path.compare(path.size() - 5, 5, ".sees") == 0;
  };
  Json first = Json::object(), cameras_see = Json::object(), views_own = Json::object();
  for (const auto& [path, v] : values.items()) {
    (sees(path) ? cameras_see : Settings::is_other_view_path(path) ? views_own : first)[path] = v;
  }
  auto problems = settings_.load_json(first, ChangeOrigin::Profile);
  {
    // What each camera sees starts as the source says (with the profile's settings: a rig may have
    // more cameras), unless the profile says otherwise (the reset above gave every camera the first
    // source's default).
    sync_camera_views(true);
    for (auto& problem : settings_.load_json(cameras_see, ChangeOrigin::Profile)) problems.push_back(std::move(problem));
  }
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
  follow_iris_locks();  // a recording's models stay while it plays, and their width with them (PLUGINS-SPEC 8.13)
  {
    std::lock_guard lock(profile_mutex_);
    current_profile_ = name;
    profile_settings_ = values;
    monitor_panels_ = {"horizontal", "vertical"};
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
  if (profile.contains("calibration_files") && !(playing && playing->kind == "recording")) {
    fs::path base;
    if (!profile_file.empty()) {
      base = profile_file.parent_path();
    } else if (spec.value("type", "") == "samples") {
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
        const Json r = load_calibration(file.string(), "keep");
        if (r.contains("warning")) problems.push_back("its calibration " + r.value("warning", ""));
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
  const Json content = profile_content();
  Json profile = {{"openiris2_profile", 1}, {"name", name}, {"description", description}};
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

std::string Tracker::current_profile() const {
  std::lock_guard lock(profile_mutex_);
  return current_profile_;
}

Json Tracker::profile_content() const {
  Json values = settings_.to_json();
  for (auto it = values.begin(); it != values.end();) {
    if (is_machine_setting(it.key())) it = values.erase(it);
    else ++it;
  }
  std::lock_guard lock(profile_mutex_);
  if (playback_) {
    // A file plays: the profile's camera views and eye regions are those set aside, not the file's.
    for (auto it = values.begin(); it != values.end();) {
      if (describes_source(it.key()) && !playback_->aside.contains(it.key())) it = values.erase(it);
      else ++it;
    }
    for (const auto& [path, value] : playback_->aside.items()) {
      if (!is_machine_setting(path)) values[path] = value;  // the rig is the cameras', not the profile's
    }
  }
  values.update(missing_values_);  // a missing step's, as the profile had them
  return {{"source", source_spec_},
          {"pipeline", pipeline_config_},
          {"analysis", analysis_config_},
          {"calibration", calibration_config_},
          {"record", {{"outputs", record_outputs_}}},
          {"settings", values},
          {"monitor", monitor_axes_.empty() ? Json{{"panels", monitor_panels_}}
                                            : Json{{"panels", monitor_panels_}, {"axes", monitor_axes_}}}};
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

Json Tracker::center_roi(int camera) {
  std::shared_lock source_lock(source_mutex_);
  if (!source_) throw CommandError("no source");
  const auto cams = source_->cameras();
  if (camera < 0 || camera >= static_cast<int>(cams.size())) throw CommandError("no camera " + std::to_string(camera));
  const std::string prefix = "source." + source_->name() + ".camera" + std::to_string(camera) + ".roi.";
  if (settings_.index_of(prefix + "x") < 0) throw CommandError("this camera's ROI can't move");
  const auto snap = settings_.snapshot();
  auto num = [&](const std::string& path) {
    const int i = settings_.index_of(path);
    if (i < 0) return 0.0;
    const Value& v = snap->value(i);
    return v.index() == 1 ? static_cast<double>(std::get<std::int64_t>(v)) : std::get<double>(v);
  };
  // The eye this camera shows (the first, if it shows both).
  Eye eye = Eye::Left;
  const auto mapping = eye_mapping();
  for (Eye e : kEyes) {
    if (mapping[static_cast<std::size_t>(index(e))].camera == camera) {
      eye = e;
      break;
    }
  }
  const std::string suffix = eye == Eye::Left ? ".left" : ".right";

  // Where the eye is, in sensor coordinates: from a full-sensor frame if the source can take one
  // (found with the pupil's quick first pass and this eye's own parameters), else the last sample.
  double cx = kNaN;
  double cy = kNaN;
  std::string how;
  {
    FramePool pool(1, cams[static_cast<std::size_t>(camera)].width, cams[static_cast<std::size_t>(camera)].height);
    FrameRef f = pool.acquire();
    if (f && source_->grab_full_frame(camera, *f.writable())) {
      PupilParams pp;
      pp.threshold = num("pipeline.pupil.threshold" + suffix);
      pp.min_radius = num("pipeline.pupil.min_radius" + suffix);
      pp.blur = static_cast<int>(num("pipeline.pupil.blur" + suffix));
      if (pp.min_radius <= 0) pp = PupilParams{};  // no pupil step: its defaults
      const EyeImage image{f.get(), eye, f->info().roi, {}};
      const PupilMeasure m = approximate_pupil(image, pp);
      if (m.good()) {
        cx = m.cx;
        cy = m.cy;
        how = "full-sensor frame";
      }
    }
  }
  if (std::isnan(cx)) {
    const SampleRef s = latest_sample();
    if (const auto c = s ? s->read<out::PupilCenter>(eye) : Output<out::PupilCenter>{}; c.good()) {
      cx = c->center.x;
      cy = c->center.y;
      how = "last sample";
    }
  }
  if (std::isnan(cx)) throw CommandError("can't find the eye: no pupil found on camera " + std::to_string(camera));

  const int sw = cams[static_cast<std::size_t>(camera)].width;
  const int sh = cams[static_cast<std::size_t>(camera)].height;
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
  return Json{{"x", x}, {"y", y}, {"width", w}, {"height", h}, {"from", how}};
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

Json Tracker::source_rig_values() const {
  std::shared_lock lock(source_mutex_);
  Json out = Json::object();
  if (!source_) return out;
  out.update(rig_shared_values(source_->rig_shared().value_or(RigShared{})));
  const int n = static_cast<int>(source_->cameras().size());
  for (int c = 0; c < n; ++c) {
    out.update(camera_rig_values(c, source_->camera_rig(c).value_or(default_camera_rig(source_->eye_seen_by(c)))));
  }
  return out;
}

Json Tracker::profile_value(const std::string& path) const {
  if (path.rfind("rig.", 0) == 0) {
    // The rig's numbers are this computer's, not the profile's: they go back to the source's.
    const Json rig = source_rig_values();
    const auto it = rig.find(path);
    return it == rig.end() ? Json() : *it;
  }
  std::lock_guard lock(profile_mutex_);
  if (profile_settings_.contains(path)) return profile_settings_[path];
  for (const char* suffix : {".left", ".right"}) {
    const std::string s = suffix;
    if (path.size() > s.size() && path.compare(path.size() - s.size(), s.size(), s) == 0) {
      const std::string base = path.substr(0, path.size() - s.size());
      if (profile_settings_.contains(base)) return profile_settings_[base];
    }
  }
  return nullptr;
}

Json Tracker::profile_values() const {
  Json out = source_rig_values();
  std::lock_guard lock(profile_mutex_);
  out.update(profile_settings_);
  return out;
}

Json Tracker::pipeline_config() const {
  std::lock_guard lock(profile_mutex_);
  return pipeline_config_;
}

void Tracker::register_commands() {
  const StateSet idle{State::Idle, State::Error};
  const StateSet running{State::Tracking, State::Recording};

  commands_.add({"source.synthetic", "Use synthetic eyes (known ground truth).", idle, [this](const Json&) {
                   const Json spec = {{"type", "synthetic"}};
                   use_source(make_source(spec));
                   set_source_spec(spec);
                   return Json{{"source", "synthetic"}};
                 }});
  // Playback (SPEC 16): files in place of the cameras. Local only (set_local_only below).
  auto open_videos_command = [this](const Json& p) {
    if (!p.contains("files") || !p["files"].is_array()) throw CommandError("give the videos: {\"files\": [one per camera]}");
    open_videos(p["files"].get<std::vector<std::string>>(), p.value("loop", true));
    return Json{{"source", "video"}, {"playback", playback()}};
  };
  commands_.add({"playback.videos",
                 "Videos replace the cameras, one per camera, in camera order: {\"files\": [...]}, \"loop\" (default "
                 "true). The profile's camera views, eye regions and models stay; playback.close brings the cameras back.",
                 idle, open_videos_command});
  auto open_file_command = [this](const Json& p) {
    open_file(p.at("path").get<std::string>(), p.value("as_recorded", false), p.value("loop", true));
    return Json{{"source", "recording"}, {"playback", playback()}};
  };
  commands_.add({"playback.open",
                 "A recording replaces the cameras: {\"path\": an OpenIris session's folder, or a file a plugin reads "
                 "(an OMLab Mobile recording's folder)}, \"as_recorded\" (OpenIris recordings: also load their own "
                 "stages and settings, the profile \"As recorded\"), \"loop\" (default true). Its camera views, eye "
                 "regions, events, its source's outputs and (OpenIris recordings) its models are used; playback.close "
                 "brings the profile's back.",
                 idle, open_file_command});
  commands_.add({"playback.close", "Back to the profile's cameras, camera views, eye regions and models.", idle,
                 [this](const Json&) {
                   close_playback();
                   return Json::object();
                 }});
  commands_.add({"source.samples",
                 "Use the sample videos as live cameras, looping: {\"files\": [left, right]} (optional, found "
                 "automatically), {\"frame_rate\": Hz} (optional, 0 = the files' rate).",
                 idle, [this](const Json& p) {
                   Json spec = {{"type", "samples"}, {"frame_rate", p.value("frame_rate", 0.0)}};
                   if (p.contains("files")) spec["files"] = p.at("files");
                   use_source(make_source(spec));
                   set_source_spec(spec);
                   return Json{{"source", "samples"}};
                 }});
  commands_.add({"source.describe",
                 "What the source produces, from its cameras and what each sees: {\"id\", \"outputs\", \"cameras\" "
                 "(name, sees, role, sensor width and height, frame rate), \"capabilities\", \"views\" (every view: its "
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
                   return out;
                 }});
  commands_.add({"source.webcam",
                 "Use a webcam. Which camera and its size are the settings source.webcam.camera, width, height "
                 "and fps; {\"index\", \"width\", \"height\", \"fps\"} (optional) set them too.",
                 idle, [this](const Json& p) {
                   const Json spec = {{"type", "webcam"}};
                   use_source(make_source(spec));
                   set_source_spec(spec);
                   apply_webcam_params(p);
                   return Json{{"source", "webcam"}};
                 }});
  add_source_commands();
  commands_.add({"components.describe",
                 "Every component of the core and of the plugins that are on (PLUGINS-SPEC 18.1): what it reads "
                 "and produces, its descriptions and settings, and the plugin that gives it (`plugin`: \"core\" or "
                 "a plugin's name); {\"id\": component} for one. `kinds`: what each kind of component is. The "
                 "plugins themselves, on or off: plugins.list.",
                 StateSet::all(), [this](const Json& p) {
                   return Json{{"components", describe_components(p.value("id", ""))}, {"kinds", component_kinds()}};
                 }});
  commands_.add({"rig.reset",
                 "Forget what's kept on this computer for the rig (PLUGINS-SPEC 8.9): {\"camera\": N} for a camera's, "
                 "{} for what the cameras share (the lights, the eyes' distance). It's the source's again (the "
                 "rendered eyes', the synthetic eyes'), or the defaults.",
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
                 "Turn a plugin on or off on this computer, at once (PLUGINS-SPEC 21.3): {\"name\": \"dpi\", \"on\": "
                 "true}. Off takes all it gives out of every list; not while tracking, nor one the profile uses. "
                 "Returns the plugin, as plugins.list lists it.",
                 idle, [this](const Json& p) { return set_plugin(p.at("name").get<std::string>(), p.at("on").get<bool>()); }});
  commands_.add({"analysis.list", "The analysis components available, and the ones running.", StateSet::all(), [this](const Json&) {
                   Json available = Json::array();
                   for (const auto& a : AnalysisRegistry::instance().all()) {
                     available.push_back({{"name", a.name}, {"description", a.description}});
                   }
                   return Json{{"available", available}, {"running", analysis_config()}};
                 }});
  commands_.add({"analysis.set", "Choose the analysis steps: {\"steps\": [IDs]}.", idle, [this](const Json& p) {
                   set_analysis(p.at("steps"));
                   return Json{{"running", analysis_config()}};
                 }});
  commands_.add({"calibration.list",
                 "The calibrations in use (`calibrations`, each with its procedures and their targets; `in_use`, "
                 "the steps as calibration.set takes them), the models, and eyes: how the next run's targets are shown "
                 "to the eyes (calibration.eyes: binocular, monocular, left or right, PLUGINS-SPEC 20.4).",
                 StateSet::all(), [this](const Json&) {
                   Json list = calibration_list();
                   list["in_use"] = calibration_config();
                   return list;
                 }});
  commands_.add({"calibration.set", "Choose the calibration steps: {\"steps\": [IDs]}.", idle, [this](const Json& p) {
                   set_calibration(p.at("steps"));
                   return Json{{"in_use", calibration_config()}};
                 }});
  commands_.add({"calibration.start",
                 "Start a procedure: {\"component\": \"gaze.eye_model\", \"procedure\": \"grid\"}. Its targets are shown one "
                 "after another (events \"calibration target k at (h, v) deg\"), to the eyes calibration.eyes says when "
                 "it starts (PLUGINS-SPEC 20.4: binocular; monocular, each target to the left eye then the right; or "
                 "one eye only, keeping the other's model); at the end the component fits its models. One "
                 "taught by a reference tracker (\"reference\" in calibration.list) runs the file open from start to "
                 "end instead, tracking or not (OMLAB-SPEC 5.1). On a file, one with more targets runs on the subject's "
                 "fixations (PLUGINS-SPEC 8.8.3): {\"window\": [first, last]} the file's frames (default: from the "
                 "frame shown, a minute's worth), run through as fast as possible; then calibration.fixations and "
                 "calibration.place {targets}. One target on a file takes the next frame, or with {\"window\": "
                 "[first, last]} those frames (ten seconds at most), the subject looking at it throughout (SPEC 16.9).",
                 StateSet{State::Idle, State::Tracking, State::Recording}, [this](const Json& p) {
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
                 "\"mm_per_px\": s, \"pupil_distance_mm\": d, \"kappa_deg\": [h, v]}, \"right\": {...}, "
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
                 "The procedure running (target, phase, progress; eyes: its mode, calibration.eyes; seen_by: the eyes "
                 "that see the target shown) and the last result.",
                 StateSet::all(), [this](const Json&) { return calibration_status(); }});
  commands_.add({"calibration.load",
                 "Put a calibration's models back in effect: {\"file\": path}, a calibration file or a recording (its "
                 "folder or sidecar: the models in effect at its end). One made with other steps (calibration.check) "
                 "also needs {\"pipeline\": \"use\"} to change to its steps first (not while tracking), or \"keep\" "
                 "to keep the steps in use.",
                 StateSet::all(), [this](const Json& p) {
                   return load_calibration(p.at("file").get<std::string>(), p.value("pipeline", ""));
                 }});
  commands_.add({"calibration.check",
                 "What loading a calibration would do: {\"file\": path}, a calibration file or a recording. Its kind "
                 "(run, saved, recording), models, and steps, and how they differ from the steps in use (differences).",
                 StateSet::all(), [this](const Json& p) { return check_calibration(p.at("file").get<std::string>()); }});
  commands_.add({"calibration.refit",
                 "Fit a calibration file's frames again, with settings changed: {\"file\": path, \"settings\": "
                 "{path: value}}. Writes a new file; the models in effect don't change.",
                 StateSet::all(), [this](const Json& p) {
                   return refit_calibration(p.at("file").get<std::string>(), p.value("settings", Json::object()));
                 }});
  commands_.add({"calibration.files", "The newest calibration files: {\"limit\": n} (default 20).", StateSet::all(),
                 [this](const Json& p) { return Json{{"files", calibration_files(p.value("limit", 20))}}; }});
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
  commands_.add({"models.reset", "Forget a model: {\"id\": \"oi/model/gaze_pupil\"}, or all of them without an id.",
                 StateSet::all(), [this](const Json& p) {
                   if (p.contains("id")) models_.clear(p["id"].get<std::string>());
                   else models_.clear_all();
                   // As an event a replay follows (type "model", SPEC 16.2).
                   Event e;
                   e.source = "calibration";
                   e.type = "model";
                   e.frame_number = last_frame_number_.load();
                   e.message = p.contains("id") ? "model reset: " + p["id"].get<std::string>() : "models reset";
                   e.data = p.contains("id") ? Json{{"id", p["id"]}, {"model", nullptr}} : Json{{"all", true}};
                   add_event(std::move(e));
                   changed({"calibration"});
                   return calibration_list()["models"];
                 }});
  commands_.add({"pipeline.list",
                 "The steps (PLUGINS-SPEC 18): `available`, every stage there is (scope frameset or eye); `in_use`, "
                 "the frame-set and eye steps; `order`, every step in the order they run; `steps`, each step's component, "
                 "list and inputs: where each comes from, whether it's required, and the steps that could feed it.",
                 StateSet::all(), [this](const Json&) { return pipeline_list(); }});
  commands_.add({"pipeline.set",
                 "Set the steps: {\"frameset\": [steps], \"eye\": [steps]} (either), each step {\"step\": ID, "
                 "\"component\": ID, \"inputs\": {output: step}} or a component's ID.",
                 idle, [this](const Json& p) {
                   set_pipeline(p);
                   return Json{{"in_use", pipeline_config()}};
                 }});
  commands_.add({"pipeline.add",
                 "Add a step: {\"component\": ID}, in the list of its kind, its inputs connected to the first steps that "
                 "produce them. Returns its ID (the component's, or with -2… for a second one).",
                 idle, [this](const Json& p) { return Json{{"step", add_step(p.at("component").get<std::string>())}}; }});
  commands_.add({"pipeline.remove", "Remove a step: {\"step\": ID}. The inputs it fed connect to another step, if one produces them.",
                 idle, [this](const Json& p) {
                   remove_step(p.at("step").get<std::string>());
                   return Json{{"in_use", pipeline_config()}};
                 }});
  commands_.add({"pipeline.connect",
                 "Connect a step's input: {\"step\": ID, \"input\": output ID, \"from\": the step it comes from, or "
                 "null for none}.",
                 idle, [this](const Json& p) {
                   connect_step(p.at("step").get<std::string>(), p.at("input").get<std::string>(), p.value("from", Json()));
                   return pipeline_list();
                 }});
  commands_.add({"pipeline.replace",
                 "Change a step's component, in its place: {\"step\": ID, \"component\": ID}. The steps reading what the "
                 "new component also produces keep reading it. Returns the step's ID.",
                 idle, [this](const Json& p) {
                   return Json{{"step", replace_step(p.at("step").get<std::string>(), p.at("component").get<std::string>())}};
                 }});
  commands_.add({"profile.list",
                 "Built-in and user profiles: {name, description, built_in, needs: the plugins it uses that are "
                 "off, [{name, title}], plugin: the one that brings it, absent for the core's and the user's}. A "
                 "built-in profile that needs one isn't listed.",
                 StateSet::all(), [this](const Json&) {
                   Json out = Json::array();
                   for (const auto& p : profiles()) {
                     // What it needs that's off, by name and title (PLUGINS-SPEC 21.4).
                     Json needs = Json::array();
                     for (const auto& n : p.needs) needs.push_back({{"name", n}, {"title", plugin_title(n)}});
                     Json entry = {{"name", p.name}, {"description", p.description}, {"built_in", p.built_in},
                                   {"needs", std::move(needs)}};
                     if (!p.plugin.empty()) entry["plugin"] = p.plugin;
                     out.push_back(std::move(entry));
                   }
                   return out;
                 }});
  commands_.add({"profile.load", "Load a profile: {\"name\": ...}. Settings it doesn't set return to their defaults.",
                 idle, [this](const Json& p) { return Json{{"problems", load_profile(p.at("name").get<std::string>())}}; }});
  commands_.add({"profile.save", "Save the current setup as a user profile: {\"name\": ..., \"description\": ...}.",
                 StateSet::all(), [this](const Json& p) {
                   return Json{{"file", save_profile(p.at("name").get<std::string>(), p.value("description", std::string()))}};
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
                 "Move a camera's hardware ROI so the eye is in its middle: {\"camera\": N}. Uses a full-sensor "
                 "frame if the source can take one, else the last tracked pupil.",
                 StateSet::all(), [this](const Json& p) { return center_roi(p.value("camera", 0)); }});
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
  commands_.add({"event.add", "Add an event to the log: {\"message\": text}.", StateSet::all(), [this](const Json& p) {
                   add_event(p.value("source", std::string("remote")), p.at("message").get<std::string>());
                   return Json::object();
                 }});
  // Settings changed by a command count as the caller's: an interface's (remote.hello) or a
  // script's (ENGINE-SPEC 5.3, 5.5).
  commands_.add({"settings.set",
                 "Change a setting: {\"path\": ..., \"value\": ...}; or several as one change (a group's parts): "
                 "{\"values\": {path: value, ...}}, all applied or none.",
                 StateSet::all(), [this](const Json& p) {
                   // The subject's iris width doesn't change while a model in effect was made with it
                   // (PLUGINS-SPEC 8.13, decision 2): clearing the calibration, or resetting that model, unlocks it.
                   auto check_iris = [this](const std::string& path, const Json& value) {
                     if (path.rfind(kSubjectIrisMm, 0) != 0) return;
                     const auto locks = iris_locks(models_);
                     for (int e = 0; e < kEyeCount; ++e) {
                       const IrisLock& l = locks[static_cast<std::size_t>(e)];
                       if (!l.locked() || (path != kSubjectIrisMm && path != std::string(kSubjectIrisMm) + (e == 0 ? ".left" : ".right"))) continue;
                       if (!(value.is_number() && std::abs(value.get<double>() - l.mm) < 1e-9)) throw CommandError(iris_lock_reason(l));
                     }
                   };
                   std::string err;
                   if (p.contains("values")) {
                     const Json& values = p.at("values");
                     if (!values.is_object()) throw CommandError("values must be an object of paths and values");
                     for (const auto& [path, v] : values.items()) check_iris(path, v);
                     std::vector<std::pair<std::string, Value>> list;
                     for (const auto& [path, v] : values.items()) {
                       if (v.is_boolean()) list.emplace_back(path, v.get<bool>());
                       else if (v.is_number_integer()) list.emplace_back(path, v.get<std::int64_t>());
                       else if (v.is_number()) list.emplace_back(path, v.get<double>());
                       else if (v.is_string()) list.emplace_back(path, v.get<std::string>());
                       else throw CommandError(path + ": unsupported value");
                     }
                     err = settings_.set(list, CommandRegistry::caller().origin);
                   } else {
                     check_iris(p.at("path").get<std::string>(), p.at("value"));
                     err = settings_.set_json(p.at("path").get<std::string>(), p.at("value"), CommandRegistry::caller().origin);
                   }
                   if (!err.empty()) throw CommandError(err);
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
                   out << Json{{"openiris2_settings", 1}, {"values", settings_.to_json()}}.dump(2) << '\n';
                   return Json::object();
                 }});
  commands_.add({"settings.load", "Load settings from a JSON file: {\"file\": path}.", StateSet::all(),
                 [this](const Json& p) {
                   std::ifstream in(p.at("file").get<std::string>());
                   if (!in) throw CommandError("can't read the file");
                   Json j = Json::parse(in);
                   auto problems = settings_.load_json(j.contains("values") ? j["values"] : j, ChangeOrigin::Profile);
                   follow_iris_locks();  // a width locked by a model in effect stays (PLUGINS-SPEC 8.13)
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
  commands_.add({"status", "Engine statistics.", StateSet::all(), [this](const Json&) { return stats_json(); }, true});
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
                 "sets: what reset goes back to)}.",
                 StateSet::all(), [this](const Json&) {
                   const std::string current = current_profile();
                   bool built_in = current == kAsRecordedProfile;  // read-only, like the built-in ones
                   for (const auto& p : built_in_profiles()) built_in = built_in || p.value("name", "") == current;
                   return Json{{"current", current},
                               {"built_in", built_in},
                               {"unsaved", unsaved_changes()},
                               {"adjust", adjust_parameters()},
                               {"monitor_panels", monitor_panels()},
                               {"values", profile_values()}};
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
                   return Json{{"panels", monitor_panels()}, {"axes", monitor_axes()}, {"kinds", panel_kinds_json()},
                               {"lines", panel_lines_json()}};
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
                 "The traces kept (live, about 10 s; a file, 40 s of it either side of the frame shown), in the order "
                 "they arrived: {\"since\": engine time (default: all), "
                 "\"max_points\": thinned evenly (default 4000), \"columns\": [names] (default: all kept)}. Returns "
                 "{\"t\": [...], \"file_t\": [...], \"position\": [...], \"columns\": {name: [...]}}, null where nothing was "
                 "measured; file_t and position: while a file plays, each row's time and frame in it (null and -1 live).",
                 StateSet::all(), [this](const Json& p) {
                   const double since = p.value("since", -1e300);
                   const auto max_points = static_cast<std::size_t>(std::max(1, p.value("max_points", 4000)));
                   const Traces tr = trace_since(since, max_points);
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
                   return Json{{"t", tr.t}, {"file_t", std::move(file_t)}, {"position", tr.position}, {"columns", std::move(columns)}};
                 }});
  commands_.add({"events.recent",
                 "The recent events (the last 500), as event notifications give them: {\"since\": engine time} for "
                 "the ones after it.",
                 StateSet::all(), [this](const Json& p) {
                   const double since = p.value("since", -1e300);
                   Json out = Json::array();
                   for (const auto& e : recent_events()) {
                     if (e.time > since) out.push_back(event_json(e));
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
  commands_.set_queries({"pipeline.list", "analysis.list", "calibration.list", "calibration.status", "calibration.files",
                         "calibration.check",
                         "calibration.placing", "calibration.preview", "calibration.refining", "calibration.fixations", "models.list",
                         "profile.list", "recording.outputs", "source.describe", "components.describe", "plugins.list",
                         "settings.describe", "profile.status", "monitor.panels", "outputs.describe",
                         "outputs.produced", "recording.columns", "samples.layout"});
  // Playback and reprocessing run only on the engine's computer (SPEC 16.6, ENGINE-SPEC 7.3).
  commands_.set_local_only({"playback.videos", "playback.open", "playback.close", "playback.pause",
                            "playback.play", "playback.seek", "playback.step", "processing.run"});
}

}  // namespace oi
