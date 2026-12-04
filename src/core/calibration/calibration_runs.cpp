// The library's calibration runs (calibration_run.hpp): targets live; on a file, the next frame, a
// stretch of it, or the subject's fixations; the reference tracker over a whole file.
#include "openiris/calibration_background.hpp"
#include "openiris/calibration_run.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <variant>

#include "openiris/commands.hpp"
#include "openiris/eye_model.hpp"
#include "openiris/output_types.hpp"
#include "openiris/past.hpp"
#include "openiris/targets_file.hpp"

namespace oi {

nlohmann::json CalibrationRun::command(const std::string& name, const nlohmann::json&) {
  throw CommandError("the procedure running takes no " + name);
}

std::unique_ptr<CalibrationRun> Calibration::run(const ProcedureInfo& info, const nlohmann::json& options, RunControl& core) {
  return library_run(*this, info, options, core);
}

void Calibration::read_signal_points(const SampleBlock& s, int eye, const SettingsSnapshot&, std::vector<double>& xy) const {
  xy.assign(2, kNaN);
  const Eye e = static_cast<Eye>(eye);
  const ViewInfo* view = s.view_info(e);
  if (!view || !view->tracked) return;
  if (const auto p = s.read<out::PupilCenter>(e); p.good()) {
    xy[0] = p->center.x;
    xy[1] = p->center.y;
  }
}

namespace {

using Json = nlohmann::json;

/// Targets at the center (a target "look straight ahead"): within this many degrees.
constexpr double kCenterDeg = 0.5;
bool at_center(const Target& t) { return std::abs(t.h) < kCenterDeg && std::abs(t.v) < kCenterDeg; }
/// How often a run that keeps the cameras' images at a center target takes them (s).
constexpr double kCenterCamerasSeconds = 0.1;

/// calibration.target_eyes as the run starts (PLUGINS-SPEC 20.4): binocular, monocular (both eyes, one after
/// the other), left or right (that eye only).
std::string eyes_mode(const RunControl& core) {
  const auto snap = core.settings();
  const int i = snap ? snap->index_of("calibration.target_eyes") : -1;
  return i >= 0 ? std::get<std::string>(snap->value(i)) : std::string("binocular");
}

/// calibration.first_settle as the run starts: the first target's more time to settle (s).
double first_settle(const RunControl& core) {
  const auto snap = core.settings();
  const int i = snap ? snap->index_of("calibration.first_settle") : -1;
  return i >= 0 ? std::get<double>(snap->value(i)) : 0.0;
}

/// The luminance behind the targets as the settings say (CalibrationBackground; the default without them).
CalibrationBackground background_of(const RunControl& core) {
  const auto snap = core.settings();
  return snap ? CalibrationBackground::from(*snap) : CalibrationBackground{};
}

/// The targets as shown in `mode`, into `shown` and each one's eyes into `eyes`, and which pass of the grid each is in into `pass`:
/// the whole grid `repeats` times in the same order (the PI, 2026-12-01: each pass a complete set of the places, so a pass can be left
/// out of the fit and scored); monocular, each place twice in a row, to the left eye then the right (the PI, 2026-11-20: what slips or
/// drifts over the run falls on both eyes alike); otherwise once, to both or to the one eye. With more than one target, the center is
/// shown again last, once after the last pass and not at each pass's end (the PI, 2026-11-23: the first look at it is often late, the
/// subject still finding it): a target of its own, both looks fitted, in the last pass.
void shown_to_eyes(const std::vector<Target>& targets, int repeats, const std::string& mode, std::vector<Target>& shown,
                   std::vector<TargetEyes>& eyes, std::vector<int>& pass) {
  auto show = [&](const Target& t, int p) {
    shown.push_back(t);
    eyes.push_back(mode == "monocular" ? TargetEyes::Left : target_eyes(mode));
    pass.push_back(p);
    if (mode != "monocular") return;
    shown.push_back(t);
    eyes.push_back(TargetEyes::Right);
    pass.push_back(p);
  };
  const int passes = std::max(1, repeats);
  for (int p = 0; p < passes; ++p) {
    for (const Target& t : targets) show(t, p);
  }
  if (targets.size() < 2) return;
  if (const auto center = std::find_if(targets.begin(), targets.end(), at_center); center != targets.end()) show(*center, passes - 1);
}

/// " (left eye)", " (right eye)", or nothing for both: a target's event.
const char* eye_said(TargetEyes eyes) {
  return eyes == TargetEyes::Left ? " (left eye)" : eyes == TargetEyes::Right ? " (right eye)" : "";
}

// ---- Targets, live: each shown, the eye given time to settle, then collected ----

class TargetsRun : public CalibrationRun {
 public:
  TargetsRun(const ProcedureInfo& info, RunControl& core, bool cameras_at_center)
      : core_(core), mode_(eyes_mode(core)), background_(background_of(core)), settle_(info.settle_seconds),
        // A varying background is shown for a whole cycle at every target, so each is collected for at least one.
        collect_(std::max(info.collect_seconds, background_.dwell_seconds())), first_settle_(first_settle(core)), cameras_(cameras_at_center) {
    shown_to_eyes(info.targets.empty() ? std::vector<Target>{{0.0, 0.0}} : info.targets, info.repeats, mode_, targets_, eyes_, pass_);
    passes_ = pass_.empty() ? 1 : pass_.back() + 1;
    // About one sample per frame for every target: allocated here, not while collecting.
    samples_.reserve(static_cast<std::size_t>(std::min(200000.0, 1200.0 * collect_ * static_cast<double>(targets_.size()))));
  }

  void frame(const RunFrame& f) override {
    // The targets' timing in the samples' own time (a camera's clock; the host's without one): the
    // subject's, whatever the pace the frames are processed at.
    const double t = f.sample->info.time;
    const bool shown = core_.target_shown();  // a headset's display may still be opening
    int show = -1;
    bool began = false, ended_collecting = false;
    double push_level = kNaN;  // the luminance behind the target, told to a display when it changes
    {
      std::lock_guard lock(mutex_);
      if (done_) return;
      latest_ = t;
      const int n = static_cast<int>(targets_.size());
      if (std::isnan(phase_start_)) {
        phase_start_ = t;
        show = 0;
        target_t0_ = t;
      } else if (!collecting_) {
        if (!shown) {
          phase_start_ = t;  // not seen yet: the settle starts once it is
        } else if (t - phase_start_ >= settle_ + (target_ == 0 ? first_settle_ : 0.0)) {  // the first, longer
          collecting_ = true;
          phase_start_ = t;
          began = true;
        }
      } else if (t - phase_start_ < collect_) {
        if (samples_.size() < samples_.capacity()) {
          const auto k = static_cast<std::size_t>(target_);
          samples_.push_back({target_, targets_[k], std::shared_ptr<const SampleBlock>(SampleBlock::copy_of(*f.sample)),
                              Json(), {}, f.cameras, eyes_[k], pass_[k]});
          last_frame_ = f.sample->info.frame_number;
        }
      } else if (++target_ < n) {
        collecting_ = false;
        phase_start_ = t;
        show = target_;
        target_t0_ = t;
        ended_collecting = true;
      } else {
        done_ = true;
        ended_collecting = true;
      }
      // The luminance behind the target now, counted from when it appeared (a varying background starts its cycle again with each target).
      if (!done_ && !std::isnan(target_t0_)) {
        const double level = background_.at(t - target_t0_);
        if (!(std::abs(level - level_) < 0.004)) {
          level_ = level;
          push_level = level;
        }
      }
    }
    if (!std::isnan(push_level)) core_.show_background(push_level);
    if (began) {
      if (cameras_ && at_center(targets_[static_cast<std::size_t>(target_)])) core_.cameras_every(kCenterCamerasSeconds);
      core_.changed();
    }
    if (ended_collecting && cameras_) core_.cameras_every(-1);
    if (show < 0) return;
    const Target at = targets_[static_cast<std::size_t>(show)];
    const TargetEyes eyes = eyes_[static_cast<std::size_t>(show)];  // a headset draws it for those only
    const double since = core_.show_target(true, at, eyes);
    double started = t;  // the moment the settle counts from
    if (std::isfinite(since)) {
      // A simulated subject sees it from the source's newest frame, ahead of this sample: the settle
      // counts from there, not from the samples still on their way.
      started = std::max(started, since);
      std::lock_guard lock(mutex_);
      if (target_ == show && !collecting_) phase_start_ = std::max(phase_start_, since);
    }
    char buf[96];
    std::snprintf(buf, sizeof buf, "target %d at (%.1f, %.1f) deg%s", show + 1, at.h, at.v, eye_said(eyes));
    // What a program that shows the targets reads (PLUGINS-SPEC 8.3): as calibration.status says it, with the moment the settle counts from.
    core_.event(buf, f.sample->info.frame_number,
                {{"event", "target"},
                 {"target", show},
                 {"targets", static_cast<int>(targets_.size())},
                 {"pass", pass_[static_cast<std::size_t>(show)]},
                 {"passes", passes_},
                 {"at", {at.h, at.v}},
                 {"seen_by", to_string(eyes)}},
                started);
    core_.changed();
  }

  [[nodiscard]] Json status() const override {
    std::lock_guard lock(mutex_);
    const int n = static_cast<int>(targets_.size());
    const int k = std::min(target_, n - 1);
    const double elapsed = std::isnan(phase_start_) ? 0.0 : std::max(0.0, latest_ - phase_start_);
    const double per = settle_ + collect_;
    const double within = collecting_ ? settle_ + std::min(elapsed, collect_) : std::min(elapsed, settle_);
    return {{"target", k},
            {"targets", n},
            {"pass", pass_[static_cast<std::size_t>(k)]},  // which pass of the grid this target is in, of `passes`
            {"passes", passes_},
            {"at", {targets_[static_cast<std::size_t>(k)].h, targets_[static_cast<std::size_t>(k)].v}},
            {"eyes", mode_},  // calibration.target_eyes as it started (PLUGINS-SPEC 20.4)
            {"seen_by", to_string(eyes_[static_cast<std::size_t>(k)])},  // the eyes that see this target
            {"phase", std::isnan(phase_start_) ? "waiting" : collecting_ ? "collecting" : "settling"},
            // The luminance behind the targets now (a fraction of the display's range): the desktop's target window draws it.
            {"background", std::isnan(level_) ? background_.level : level_},
            {"progress", per > 0 ? std::clamp((k + within / per) / n, 0.0, 1.0) : 0.0}};
  }

  [[nodiscard]] std::optional<RunCollected> collected() override {
    std::lock_guard lock(mutex_);
    if (!done_ || taken_) return std::nullopt;
    taken_ = true;
    RunCollected c;
    c.samples = std::move(samples_);
    c.targets = targets_;
    c.eyes = mode_;
    c.target_eyes = eyes_;
    c.target_pass = pass_;
    c.settle_seconds = settle_;
    c.collect_seconds = collect_;
    c.frame_number = last_frame_;
    c.background = background_.to_json();
    return c;
  }

 private:
  RunControl& core_;
  const std::string mode_;           // calibration.target_eyes
  const CalibrationBackground background_;  // the luminance behind the targets, as the settings said at the start
  double level_ = kNaN;              // what a display was last told
  double target_t0_ = kNaN;          // when the target on show appeared
  std::vector<Target> targets_;      // as shown: monocular, each place twice
  std::vector<TargetEyes> eyes_;     // the eyes that see each, beside targets_
  std::vector<int> pass_;            // the pass of the grid each is in, beside targets_
  int passes_ = 1;                   // how many passes the run has
  const double settle_, collect_;
  const double first_settle_;        // calibration.first_settle: the first target's more
  const bool cameras_;
  mutable std::mutex mutex_;
  int target_ = 0;
  bool collecting_ = false, done_ = false, taken_ = false;
  double phase_start_ = kNaN, latest_ = kNaN;
  std::vector<TaggedSample> samples_;
  std::uint64_t last_frame_ = 0;
};

// ---- One target on a file: the next frame is the subject looking at it (SPEC 16.9) ----

class NextFrameRun : public CalibrationRun {
 public:
  NextFrameRun(const ProcedureInfo& info, RunControl& core, bool cameras_at_center)
      : core_(core),
        target_(info.targets.empty() ? Target{0.0, 0.0} : info.targets.front()),
        mode_(eyes_mode(core)),
        eyes_(target_eyes(mode_)),
        cameras_(cameras_at_center) {
    // One frame, one target: seen by both eyes or by one (PLUGINS-SPEC 20.4).
    if (mode_ == "monocular") throw CommandError("on a video or recording one frame is taken: choose binocular, or one eye only");
    if (cameras_) core_.cameras_every(0);
  }
  void frame(const RunFrame& f) override {
    std::lock_guard lock(mutex_);
    if (done_) return;
    // With its cameras' images when they're kept: a frame or two may come before they're handed over.
    if (cameras_ && !f.cameras && ++waited_ < 10) return;
    // The fits take at least 3 frames, against noise live: the one chosen counts three times, so the
    // fit is that frame's.
    const auto frame = std::shared_ptr<const SampleBlock>(SampleBlock::copy_of(*f.sample));
    for (int k = 0; k < 3; ++k) samples_.push_back({0, target_, frame, Json(), {}, f.cameras, eyes_});
    last_frame_ = f.sample->info.frame_number;
    done_ = true;
  }
  [[nodiscard]] Json status() const override {
    return {{"target", 0},          {"targets", 1},       {"at", {target_.h, target_.v}}, {"eyes", mode_},
            {"seen_by", to_string(eyes_)}, {"phase", "waiting"}, {"progress", 0.0}};
  }
  [[nodiscard]] std::optional<RunCollected> collected() override {
    std::lock_guard lock(mutex_);
    if (!done_ || taken_) return std::nullopt;
    taken_ = true;
    if (cameras_) core_.cameras_every(-1);
    RunCollected c;
    c.samples = std::move(samples_);
    c.targets = {target_};
    c.eyes = mode_;
    c.target_eyes = {eyes_};
    c.frame_number = last_frame_;
    return c;
  }

 private:
  RunControl& core_;
  const Target target_;
  const std::string mode_;  // calibration.target_eyes
  const TargetEyes eyes_;   // the eyes that saw it
  const bool cameras_;
  mutable std::mutex mutex_;
  bool done_ = false, taken_ = false;
  int waited_ = 0;
  std::vector<TaggedSample> samples_;
  std::uint64_t last_frame_ = 0;
};

/// A window of a file asked for: [first, last] within its frames, at most `most_seconds` of it
/// when its rate is known; from the frame shown when `window` is null and `from_shown` allows it.
void file_window(RunControl& core, const Json& window, bool from_shown, double most_seconds, std::int64_t& first,
                 std::int64_t& last) {
  const std::int64_t total = core.file_frames();
  if (total <= 0) throw CommandError("the file has no frames");
  first = std::clamp<std::int64_t>(core.file_position(), 0, total - 1);
  last = total - 1;
  if (window.is_array() && window.size() == 2 && window[0].is_number() && window[1].is_number()) {
    first = std::clamp<std::int64_t>(window[0].get<std::int64_t>(), 0, total - 1);
    last = std::clamp<std::int64_t>(window[1].get<std::int64_t>(), first, total - 1);
  } else if (!window.is_null() || !from_shown) {
    throw CommandError("window: [first, last], the file's frames to run through");
  }
  if (const double rate = core.file_rate(); rate > 0) {
    last = std::min(last, first + static_cast<std::int64_t>(std::llround(most_seconds * rate)) - 1);
  }
}

// ---- One target over a stretch of a file (SPEC 16.9): the subject looks at it throughout ----

/// A look at one target: ten seconds of the file at most, every frame up to this many.
constexpr double kStretchSeconds = 10.0;
constexpr std::int64_t kStretchFrames = 500;

class StretchRun : public CalibrationRun {
 public:
  StretchRun(const ProcedureInfo& info, const Json& window, RunControl& core, bool cameras_at_center)
      : core_(core), target_(info.targets.empty() ? Target{0.0, 0.0} : info.targets.front()), cameras_(cameras_at_center) {
    if (!core_.on_file()) throw CommandError("\"" + info.name + "\" on a stretch of a file runs on a video or recording");
    file_window(core_, window, false, kStretchSeconds, first_, last_);
    const std::int64_t total = last_ - first_ + 1;
    stride_ = std::max<std::int64_t>(1, (total + kStretchFrames - 1) / kStretchFrames);
    position_ = first_ - 1;
    samples_.reserve(static_cast<std::size_t>(std::min(total / stride_ + 1, kStretchFrames + 1)));
    core_.play_file(first_, last_);
    if (cameras_ && at_center(target_)) core_.cameras_every(kCenterCamerasSeconds);
  }
  void frame(const RunFrame& f) override {
    std::lock_guard lock(mutex_);
    if (done_) return;
    const std::int64_t pos = f.sample->info.source_position;
    if (pos >= first_ && pos <= last_ && pos > position_ && (pos - first_) % stride_ == 0 && samples_.size() < samples_.capacity()) {
      samples_.push_back({0, target_, std::shared_ptr<const SampleBlock>(SampleBlock::copy_of(*f.sample)), Json(), {}, f.cameras});
      last_frame_ = f.sample->info.frame_number;
    }
    if (pos > position_) position_ = pos;
    const bool timed_out = samples_.size() > 1 && samples_.back().sample->info.time -
                                                          samples_.front().sample->info.time >= kStretchSeconds;
    if (pos >= last_ || timed_out || samples_.size() >= samples_.capacity()) done_ = true;
  }
  void ended() override {
    std::lock_guard lock(mutex_);
    done_ = true;
  }
  [[nodiscard]] Json status() const override {
    std::lock_guard lock(mutex_);
    const double total = static_cast<double>(last_ - first_ + 1);
    return {{"stretch", true},
            {"window", {first_, last_}},
            {"target", 0},
            {"targets", 0},
            {"phase", "collecting"},
            {"progress", total <= 0 ? 0.0 : std::clamp(static_cast<double>(position_ - first_ + 1) / total, 0.0, 1.0)}};
  }
  [[nodiscard]] std::optional<RunCollected> collected() override {
    std::lock_guard lock(mutex_);
    if (!done_ || taken_) return std::nullopt;
    taken_ = true;
    if (cameras_) core_.cameras_every(-1);
    RunCollected c;
    c.samples = std::move(samples_);
    c.targets = {target_};
    c.window = {first_, last_};
    c.frame_number = last_frame_;
    return c;
  }

 private:
  RunControl& core_;
  const Target target_;
  const bool cameras_;
  mutable std::mutex mutex_;
  std::int64_t first_ = 0, last_ = 0, stride_ = 1, position_ = -1;
  bool done_ = false, taken_ = false;
  std::vector<TaggedSample> samples_;
  std::uint64_t last_frame_ = 0;
};

// ---- The reference tracker over the whole file (OMLAB-SPEC 5.1) ----

/// Every frame of a file up to this long, every stride-th of a longer one (kept until the fit).
constexpr std::int64_t kTeachFrames = 12000;

std::string learns_from_needs(const std::string& output) {
  const OutputDef* def = OutputCatalog::instance().find(output);
  const std::string what = def ? def->name + " (" + output + ")" : output;
  return "Needs a video or recording playing in place of the cameras, whose frames or this profile's steps give " + what +
         " with each frame.";
}

class TeachRun : public CalibrationRun {
 public:
  TeachRun(const ProcedureInfo& info, RunControl& core) : core_(core) {
    if (!core_.on_file() || !core_.produced(info.reference)) throw CommandError("\"" + info.name + "\": " + learns_from_needs(info.reference));
    total_ = core_.file_frames();
    if (total_ <= 0) throw CommandError("the file has no frames");
    stride_ = std::max<std::int64_t>(1, (total_ + kTeachFrames - 1) / kTeachFrames);
    samples_.reserve(static_cast<std::size_t>(total_ / stride_ + 1));
    core_.play_file(0, total_ - 1);
  }
  void frame(const RunFrame& f) override {
    std::lock_guard lock(mutex_);
    if (done_) return;
    const std::int64_t pos = f.sample->info.source_position;
    if (pos >= 0 && pos % stride_ == 0 && samples_.size() < samples_.capacity()) {
      samples_.push_back({static_cast<int>(pos), Target{}, std::shared_ptr<const SampleBlock>(SampleBlock::copy_of(*f.sample))});
      last_frame_ = f.sample->info.frame_number;
    }
    position_ = pos;
    if (pos + 1 >= total_) done_ = true;
  }
  void ended() override {
    std::lock_guard lock(mutex_);
    done_ = true;
  }
  [[nodiscard]] Json status() const override {
    std::lock_guard lock(mutex_);
    return {{"target", 0},
            {"targets", 0},
            {"phase", "collecting"},
            {"progress", total_ <= 0 ? 0.0 : std::clamp(static_cast<double>(position_ + 1) / static_cast<double>(total_), 0.0, 1.0)}};
  }
  [[nodiscard]] std::optional<RunCollected> collected() override {
    std::lock_guard lock(mutex_);
    if (!done_ || taken_) return std::nullopt;
    taken_ = true;
    RunCollected c;
    c.samples = std::move(samples_);
    c.frame_number = last_frame_;
    return c;
  }

 private:
  RunControl& core_;
  mutable std::mutex mutex_;
  std::int64_t total_ = 0, stride_ = 1, position_ = -1;
  bool done_ = false, taken_ = false;
  std::vector<TaggedSample> samples_;
  std::uint64_t last_frame_ = 0;
};

// ---- N targets on a file's fixations (PLUGINS-SPEC 8.8.3) ----

/// A minute of the file at most, every frame of it up to this many.
constexpr double kFixationSeconds = 60.0;
constexpr std::int64_t kFixationFrames = 12000;
std::atomic<int> fixation_finds{0};  // each finding its own version, run after run: what place answers to

class FixationsRun : public CalibrationRun {
 public:
  FixationsRun(Calibration& calibration, const ProcedureInfo& info, const Json& window, RunControl& core)
      : calibration_(calibration), core_(core), procedure_(info.id), name_(info.name), targets_(info.targets),
        settle_(info.settle_seconds), collect_(info.collect_seconds) {
    if (!core_.on_file()) throw CommandError("\"" + info.name + "\" on a stretch of a file runs on a video or recording");
    // The fixations are found in the calibration's own gaze, from its model in effect or its default.
    if (!core_.step_gives(out::GazeConjugateAngles::kId)) {
      throw CommandError(calibration.id() + " gives no gaze in degrees to find the subject's fixations in");
    }
    file_window(core_, window, true, kFixationSeconds, first_, last_);
    const std::int64_t total = last_ - first_ + 1;
    stride_ = std::max<std::int64_t>(1, (total + kFixationFrames - 1) / kFixationFrames);
    position_ = first_ - 1;
    samples_.reserve(static_cast<std::size_t>(std::min(total / stride_ + 1, kFixationFrames + 1)));
    core_.play_file(first_, last_);
  }

  void frame(const RunFrame& f) override {
    std::string found_what;
    {
      std::lock_guard lock(mutex_);
      if (found_ || done_) return;
      const std::int64_t pos = f.sample->info.source_position;
      if (pos >= first_ && pos <= last_ && pos > position_ && (pos - first_) % stride_ == 0 && samples_.size() < samples_.capacity()) {
        samples_.push_back({0, Target{}, std::shared_ptr<const SampleBlock>(SampleBlock::copy_of(*f.sample)), Json()});
      }
      if (pos > position_) position_ = pos;
      const bool timed_out = samples_.size() > 1 && samples_.back().sample->info.time -
                                                            samples_.front().sample->info.time >= kFixationSeconds;
      if (pos < last_ && !timed_out && samples_.size() < samples_.capacity()) return;
      found_what = find_locked();
    }
    found(found_what, f.sample->info.frame_number);
  }
  void ended() override {
    std::string found_what;
    {
      std::lock_guard lock(mutex_);
      if (found_ || done_) return;
      found_what = find_locked();
    }
    found(found_what, 0);
  }

  [[nodiscard]] Json status() const override {
    std::lock_guard lock(mutex_);
    const double total = static_cast<double>(last_ - first_ + 1);
    Json j = {{"fixations", true},
              {"window", {first_, last_}},
              {"target", 0},
              {"targets", found_ ? static_cast<int>(fixes_.clusters.size()) : 0},
              {"phase", found_ ? "typing" : "collecting"},
              {"progress", found_ ? 1.0 : total <= 0 ? 0.0 : std::clamp(static_cast<double>(position_ - first_ + 1) / total, 0.0, 1.0)}};
    if (found_) j["version"] = fixes_.version;
    return j;
  }

  [[nodiscard]] std::optional<RunCollected> collected() override {
    std::lock_guard lock(mutex_);
    if (!done_ || taken_) return std::nullopt;
    taken_ = true;
    return std::move(typed_);
  }

  [[nodiscard]] bool outlasts_tracking() const override {
    std::lock_guard lock(mutex_);
    return found_ && !done_;
  }

  Json command(const std::string& name, const Json& params) override {
    if (name == "fixations") return fixations(params);
    if (name == "place") return place(params);
    return CalibrationRun::command(name, params);
  }

 private:
  struct Found {
    std::int64_t from = 0, to = 0;   // the window they were found in (file positions)
    std::size_t begin = 0, end = 0;  // its collected frames: samples[begin, end)
    FixationSettings settings;
    double spread = kNaN;             // the spread used (fixation_spread())
    std::vector<Fixation> fixations;  // their points counted from begin
    std::vector<FixationCluster> clusters;
    TargetMatch match;
    int version = 0;
  };

  /// The window's frames are in: each one's rough gaze, then the fixations in them (mutex_ held).
  std::string find_locked() {
    rough_gaze_locked();
    find_fixations_locked(first_, samples_.empty() ? first_ : samples_.back().sample->info.source_position, FixationSettings{});
    found_ = true;
    const Found& f = fixes_;
    std::size_t gaze = 0;
    for (std::size_t i = f.begin; i < f.end; ++i) gaze += std::isfinite(gaze_[i].h) ? 1 : 0;
    return std::to_string(f.fixations.size()) + " fixations in " + std::to_string(f.clusters.size()) + " clusters, frames " +
           std::to_string(f.from) + " to " + std::to_string(f.to) + " (" + std::to_string(gaze) + " of " +
           std::to_string(f.end - f.begin) + " collected with gaze)";
  }
  /// The window's run ends here: the file stops (tracking says finished), and plays again once
  /// tracking stops; what was found waits for the targets.
  void found(const std::string& what, std::uint64_t frame_number) {
    core_.stop_file();
    core_.event("fixations found: " + what, frame_number);
    core_.changed();
  }

  /// Each collected frame's rough gaze (mutex_ held): the calibration's, when it gives it on most
  /// frames; else each eye's pupil through an average eye (PLUGINS-SPEC 8.8).
  void rough_gaze_locked() {
    std::vector<GazePoint> own;
    own.reserve(samples_.size());
    std::size_t with = 0;
    for (const auto& t : samples_) {
      own.push_back(core_.step_gaze(*t.sample));
      with += std::isfinite(own.back().h) ? 1 : 0;
    }
    // Each eye's pupil through an average eye, the degrees per pixel the rig's camera gives, about
    // where the pupil is most of the window (its median): rough, without a zero, enough to find
    // fixations and tell them apart. For when the calibration gives no gaze yet (nothing placed the
    // eye model; a regression before its first target), or not all along (a recording's model
    // fitted within the window).
    const std::shared_ptr<const Rig> rig_held = core_.rig();
    const Rig& rig = *rig_held;
    std::array<std::array<double, 4>, kEyeCount> map{};
    std::array<bool, kEyeCount> mapped{};
    std::array<std::vector<double>, kEyeCount> xs, ys;
    for (int e = 0; e < kEyeCount; ++e) {
      const auto k = static_cast<std::size_t>(e);
      for (const auto& t : samples_) {
        const auto c = t.sample->read<out::PupilCenter>(static_cast<Eye>(e));
        const ViewInfo* vi = t.sample->view_info(static_cast<Eye>(e));
        const bool good = c.good() && vi && vi->tracked;
        xs[k].push_back(good ? c->center.x : kNaN);
        ys[k].push_back(good ? c->center.y : kNaN);
        EyeView view;
        if (!mapped[k] && good && eye_view_of(*t.sample, rig, e, view)) {
          mapped[k] = average_eye_map(view.camera_place, EyeShape{}.pupil_distance_mm, view.mm_per_px, map[k]);
        }
      }
    }
    std::array<double, kEyeCount> mx{}, my{};
    for (int e = 0; e < kEyeCount; ++e) {
      const auto k = static_cast<std::size_t>(e);
      std::vector<double> x, y;
      for (std::size_t i = 0; i < xs[k].size(); ++i) {
        if (!std::isfinite(xs[k][i])) continue;
        x.push_back(xs[k][i]);
        y.push_back(ys[k][i]);
      }
      if (x.size() < 3) {
        mapped[k] = false;
        continue;
      }
      std::nth_element(x.begin(), x.begin() + static_cast<std::ptrdiff_t>(x.size() / 2), x.end());
      std::nth_element(y.begin(), y.begin() + static_cast<std::ptrdiff_t>(y.size() / 2), y.end());
      mx[k] = x[x.size() / 2];
      my[k] = y[y.size() / 2];
    }
    std::vector<GazePoint> pupil = own;
    std::size_t pupil_with = 0;
    for (std::size_t i = 0; i < samples_.size(); ++i) {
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
    gaze_ = own_all_along || pupil_with == 0 ? std::move(own) : std::move(pupil);
    gaze_from_ = own_all_along || pupil_with == 0 ? "calibration" : "pupil";
  }

  /// The fixations in what was collected from `from` to `to` (file positions), with `settings`
  /// (mutex_ held).
  void find_fixations_locked(std::int64_t from, std::int64_t to, const FixationSettings& settings) {
    Found f;
    f.from = from;
    f.to = to;
    f.settings = settings;
    f.version = ++fixation_finds;
    // The collected frames from `from` to `to`: they're in the file's order.
    f.begin = samples_.size();
    f.end = samples_.size();
    for (std::size_t i = 0; i < samples_.size(); ++i) {
      const std::int64_t pos = samples_[i].sample->info.source_position;
      if (pos >= from && f.begin == samples_.size()) f.begin = i;
      if (pos <= to) f.end = i + 1;
    }
    if (f.begin > f.end) f.begin = f.end;
    const std::vector<GazePoint> points(gaze_.begin() + static_cast<std::ptrdiff_t>(f.begin), gaze_.begin() + static_cast<std::ptrdiff_t>(f.end));
    f.spread = fixation_spread(points, settings);
    f.fixations = find_fixations(points, settings);
    f.clusters = cluster_fixations(f.fixations, settings);
    f.match = match_targets(f.clusters, targets_);
    fixes_ = std::move(f);
  }

  /// calibration.fixations: what was found, found again in what was collected when asked
  /// ("window", "spread", "radius").
  Json fixations(const Json& params) {
    bool again = false;
    Json out;
    {
      std::lock_guard lock(mutex_);
      if (!found_) throw CommandError("still collecting the window's frames");
      if (done_) throw CommandError("fitting the targets typed in");
      if (!params.is_object()) throw CommandError("{\"window\": [first, last], \"spread\": deg, \"radius\": deg}");
      const Found& f0 = fixes_;
      std::int64_t from = f0.from, to = f0.to;
      FixationSettings settings = f0.settings;
      const std::int64_t collected_from = samples_.empty() ? first_ : samples_.front().sample->info.source_position;
      const std::int64_t collected_to = samples_.empty() ? first_ : samples_.back().sample->info.source_position;
      if (params.contains("window")) {
        const Json& w = params["window"];
        if (!w.is_array() || w.size() != 2 || !w[0].is_number() || !w[1].is_number()) {
          throw CommandError("window: [first, last], the file's frames");
        }
        from = w[0].get<std::int64_t>();
        to = w[1].get<std::int64_t>();
        if (from > to) std::swap(from, to);
        if (from < first_ || to > std::max(last_, collected_to)) {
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
        for (const auto& p : calibration_.procedures(*core_.settings())) {
          if (p.id == procedure_) targets_ = p.targets;
        }
        find_fixations_locked(from, to, settings);
      }
      out = describe_locked(collected_from, collected_to);
    }
    if (again) core_.changed();  // found again: what each cluster is changed
    return out;
  }

  /// For people and the app: the window, each cluster (where the rough gaze was, how long, its
  /// suggested target), and the gaze over time (at most about 3000 points) with each frame's cluster.
  [[nodiscard]] Json describe_locked(std::int64_t collected_from, std::int64_t collected_to) const {
    const Found& f = fixes_;
    const double t0 = f.begin < f.end ? gaze_[f.begin].t : kNaN;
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
      const GazePoint& g = gaze_[f.begin + i];
      with_gaze += std::isfinite(g.h) && std::isfinite(g.v) ? 1 : 0;
      if (i % step != 0) continue;
      tt.push_back(rel(g.t));
      th.push_back(num(g.h));
      tv.push_back(num(g.v));
      tc.push_back(of[i]);
    }
    Json targets = Json::array();
    for (const auto& t : targets_) targets.push_back({t.h, t.v});
    const double seconds = n > 1 ? gaze_[f.end - 1].t - t0 : 0.0;
    return {{"component", calibration_.id()},
            {"procedure", procedure_},
            {"name", name_},
            {"version", f.version},
            {"window", {f.from, f.to}},
            {"collected", {collected_from, collected_to}},
            {"asked", {first_, last_}},
            {"seconds", num(seconds)},
            {"frames", n},
            {"gaze_frames", with_gaze},
            {"gaze_from", gaze_from_},
            {"stride", stride_},
            {"spread", num(f.spread)},
            {"settings", {{"spread", f.settings.spread_deg}, {"radius", f.settings.radius_deg},
                          {"min_seconds", f.settings.min_seconds}, {"short_seconds", f.settings.short_seconds}}},
            {"fixations", f.fixations.size()},
            {"clusters", std::move(clusters)},
            {"targets", std::move(targets)},
            {"scale", num(f.match.scale)},
            {"trace", {{"t", std::move(tt)}, {"h", std::move(th)}, {"v", std::move(tv)}, {"cluster", std::move(tc)}}}};
  }

  /// What the person typed in for the fixations found (calibration.place {targets}): the grid's fit,
  /// refused (the fixations kept) when it doesn't fit.
  Json place(const Json& placed) {
    if (!placed.is_object() || !placed.contains("targets") || !placed["targets"].is_array()) {
      throw CommandError("{\"targets\": [[h, v] or null, …] one per cluster, in calibration.fixations' order, "
                         "\"version\": n}");
    }
    const Json& typed = placed["targets"];
    std::vector<TaggedSample> tagged;
    std::vector<Target> targets;
    Json record;
    {
      std::lock_guard lock(mutex_);
      if (done_) throw CommandError("no calibration on fixations is waiting for its targets");
      if (!found_) throw CommandError("still collecting the window's frames");
      const Found& f = fixes_;
      if (placed.contains("version") && placed["version"].get<int>() != f.version) {
        throw CommandError("the fixations were found again since: ask calibration.fixations, and type the targets for those");
      }
      if (typed.size() != f.clusters.size()) {
        throw CommandError(std::to_string(f.clusters.size()) + " clusters, " + std::to_string(typed.size()) + " targets given");
      }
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
              tagged.push_back({index, at, samples_[q].sample, Json()});
            }
          }
        } else if (!t.is_null()) {
          throw CommandError("each target: [h, v] in degrees, or null for a cluster discarded");
        }
        clusters.push_back(std::move(entry));
      }
      record = {{"window", {f.from, f.to}},
                {"gaze_from", gaze_from_},
                {"spread_deg", f.spread},
                {"radius_deg", f.settings.radius_deg},
                {"min_seconds", f.settings.min_seconds},
                {"clusters", std::move(clusters)}};
    }
    if (targets.empty()) throw CommandError("no target typed in: every cluster is discarded");
    // Targets that don't fit are refused, and the fixations kept, so they can be corrected.
    const auto snapshot = core_.settings();
    const Models models = core_.models();
    {
      std::vector<TaggedSample> dry = tagged;
      place_eye_targets(dry, *snapshot, core_.model(out::HeadModel::kId).get());
      const FitResult r = calibration_.fit(procedure_, dry, models, *snapshot);
      if (!r.ok) throw CommandError(r.message);
    }
    std::lock_guard lock(mutex_);
    if (done_) throw CommandError("the calibration on fixations was stopped");
    RunCollected c;
    c.frame_number = tagged.empty() ? 0 : tagged.back().sample->info.frame_number;
    c.samples = std::move(tagged);
    c.targets = std::move(targets);
    c.settle_seconds = settle_;
    c.collect_seconds = collect_;
    c.fixations = std::move(record);
    typed_ = std::move(c);
    done_ = true;
    return Json::object();
  }

  Calibration& calibration_;
  RunControl& core_;
  const std::string procedure_, name_;
  std::vector<Target> targets_;  // the grid's: what the clusters are matched to, as suggestions
  const double settle_, collect_;
  mutable std::mutex mutex_;
  std::int64_t first_ = 0, last_ = 0, stride_ = 1, position_ = -1;
  bool found_ = false, done_ = false, taken_ = false;
  std::vector<TaggedSample> samples_;
  std::vector<GazePoint> gaze_;
  std::string gaze_from_;  // "calibration" (its gaze) or "pupil" (through an average eye)
  Found fixes_;
  std::optional<RunCollected> typed_;
};

// ---- N targets on a file that gives them: a targets file, or its own oi/target (SPEC 16.9, PLUGINS-SPEC 8.8.3) ----

/// Every frame kept up to this many; a longer file keeps every stride-th of them.
constexpr std::int64_t kTargetFrames = 12000;

/// Two targets at one place: the same position to the precision a targets file or the calibration record keeps it (calibration_estimate's
/// place_key, 1e-5 deg).
bool same_place(const Target& a, const Target& b) { return std::abs(a.h - b.h) < 1e-5 && std::abs(a.v - b.v) < 1e-5; }

/// A file whose targets are known: the whole file run through as fast as possible, each frame's target read from the targets file
/// (the rows by the frame sets' numbers, placed on the file's positions) or from the frame's own `oi/target`. A target shown from one frame to the next that has
/// another (or none) is a visit; each visit is a target of the run, in order (a place visited again is another target at the same place, in
/// the next pass, as a live grid's repeats are), and its frames are those from its first plus the settle time (the calibration's
/// setting, in the file's time) to its last. The grid's fit is the same as live: only where the targets come from changes.
class FileTargetsRun : public CalibrationRun {
 public:
  FileTargetsRun(const ProcedureInfo& info, std::optional<TargetsFile> file, RunControl& core)
      : core_(core), file_(std::move(file)), mode_(eyes_mode(core)), eyes_(target_eyes(mode_)), settle_(info.settle_seconds) {
    // Seen by both eyes or by one (PLUGINS-SPEC 20.4), as the next frame of a file is.
    if (mode_ == "monocular") throw CommandError("on a video or recording the targets are seen by both eyes or by one: choose binocular, or one eye only");
    total_ = core_.file_frames();
    if (total_ <= 0) throw CommandError("the file has no frames");
    if (file_) {
      std::vector<std::uint64_t> sets(static_cast<std::size_t>(total_));
      for (std::int64_t i = 0; i < total_; ++i) sets[static_cast<std::size_t>(i)] = core_.file_frame_set(i);
      try {
        placed_ = file_->by_position(sets);
      } catch (const std::exception& e) {
        throw CommandError(e.what());
      }
    }
    stride_ = std::max<std::int64_t>(1, (total_ + kTargetFrames - 1) / kTargetFrames);
    samples_.reserve(static_cast<std::size_t>(std::min(total_ / stride_ + 1, kTargetFrames + 1)));
    core_.play_file(0, total_ - 1);
  }

  void frame(const RunFrame& f) override {
    bool stop = false;
    {
      std::lock_guard lock(mutex_);
      if (done_) return;
      const SampleInfo& info = f.sample->info;
      const std::int64_t pos = info.source_position;
      const std::optional<Target> at = target_at(*f.sample);
      if (!at) {
        current_ = -1;
      } else {
        if (current_ < 0 || !same_place(visits_[static_cast<std::size_t>(current_)].at, *at)) {
          visits_.push_back({*at, info.time});
          current_ = static_cast<int>(visits_.size()) - 1;
        }
        Visit& v = visits_[static_cast<std::size_t>(current_)];
        // The settle counts in the file's own time: the subject's, whatever the pace the frames are processed at.
        if (std::isfinite(info.time) && std::isfinite(v.t0) && info.time - v.t0 >= settle_ && (pos < 0 || pos % stride_ == 0)) {
          samples_.push_back({current_, v.at, std::shared_ptr<const SampleBlock>(SampleBlock::copy_of(*f.sample)), Json(), {}, nullptr, eyes_});
          ++v.kept;
          last_frame_ = core_.file_frame_set(pos);
        }
      }
      position_ = pos;
      // The targets end with the last row when it shows none; else with the file.
      stop = placed_ && pos >= static_cast<std::int64_t>(placed_->rows.back().frame_number) && !placed_->rows.back().at;
      if (stop || (pos >= 0 && pos + 1 >= total_)) done_ = true;
    }
    if (stop) core_.stop_file();
  }
  void ended() override {
    std::lock_guard lock(mutex_);
    done_ = true;
  }
  [[nodiscard]] Json status() const override {
    std::lock_guard lock(mutex_);
    const auto n = static_cast<int>(visits_.size());
    // Where the file's targets are, for a display of them (the Calibrate field draws these, not the procedure's own): all of a targets
    // file's from the start, those seen so far when it is the file's own oi/target; and which one the subject is looking at now (-1: none).
    std::vector<Target> places;
    auto add_place = [&places](const Target& t) {
      if (std::none_of(places.begin(), places.end(), [&t](const Target& p) { return same_place(p, t); })) places.push_back(t);
    };
    if (file_) {
      for (const auto& row : file_->rows) {
        if (row.at) add_place(*row.at);
      }
    } else {
      for (const Visit& v : visits_) add_place(v.at);
    }
    int place = -1;
    if (current_ >= 0) {
      const Target& now = visits_[static_cast<std::size_t>(current_)].at;
      for (std::size_t i = 0; i < places.size(); ++i) {
        if (same_place(places[i], now)) place = static_cast<int>(i);
      }
    }
    Json listed = Json::array();
    for (const Target& p : places) listed.push_back(Json::array({p.h, p.v}));
    return {{"targets_file", identity()},
            {"target", std::max(0, n - 1)},
            {"targets", n},
            {"places", std::move(listed)},
            {"place", place},
            {"phase", "collecting"},
            {"progress", total_ <= 0 ? 0.0 : std::clamp(static_cast<double>(position_ + 1) / static_cast<double>(total_), 0.0, 1.0)}};
  }
  [[nodiscard]] std::optional<RunCollected> collected() override {
    std::lock_guard lock(mutex_);
    if (!done_ || taken_) return std::nullopt;
    taken_ = true;
    // The visits that kept a frame, in order; a visit all within the settle (or with no time to count it by) is not a target, and said.
    RunCollected c;
    std::vector<int> index(visits_.size(), -1);
    std::string left_out;
    for (std::size_t k = 0; k < visits_.size(); ++k) {
      const Visit& v = visits_[k];
      if (v.kept == 0) {
        char buf[64];
        std::snprintf(buf, sizeof buf, "%s(%.2f, %.2f)", left_out.empty() ? "" : ", ", v.at.h, v.at.v);
        left_out += buf;
        continue;
      }
      int visits_here = 0;  // earlier visits kept at this place: this one is the next pass
      for (std::size_t j = 0; j < k; ++j) visits_here += index[j] >= 0 && same_place(visits_[j].at, v.at) ? 1 : 0;
      index[k] = static_cast<int>(c.targets.size());
      c.targets.push_back(v.at);
      c.target_eyes.push_back(eyes_);
      c.target_pass.push_back(visits_here);
    }
    for (auto& s : samples_) {
      s.pass = c.target_pass[static_cast<std::size_t>(index[static_cast<std::size_t>(s.target)])];
      s.target = index[static_cast<std::size_t>(s.target)];
    }
    c.samples = std::move(samples_);
    c.eyes = mode_;
    c.settle_seconds = settle_;
    c.frame_number = last_frame_;
    c.targets_file = file_ ? file_->to_json() : Json{{"output", out::Target::kId}};
    std::string said = std::to_string(c.targets.size()) + " targets, " + std::to_string(c.samples.size()) + " frames";
    if (!left_out.empty()) {
      char settle[32];
      std::snprintf(settle, sizeof settle, "%g", settle_);
      said += std::string("; not targets, no frame after the settle of ") + settle + " s: " + left_out;
    }
    core_.event("targets of the file: " + said, last_frame_);
    return c;
  }

 private:
  /// One look at a target: where, and the time of the first frame it was shown on.
  struct Visit {
    Target at;
    double t0 = kNaN;
    std::size_t kept = 0;
  };

  /// What identifies the targets' source, without the rows: for the status and the result.
  [[nodiscard]] Json identity() const { return file_ ? Json{{"name", file_->name}} : Json{{"output", out::Target::kId}}; }

  /// The target on this frame, or none.
  [[nodiscard]] std::optional<Target> target_at(const SampleBlock& s) const {
    if (placed_) return s.info.source_position < 0 ? std::nullopt : placed_->at(static_cast<std::uint64_t>(s.info.source_position));
    const auto t = s.read<out::Target>();
    if (t.good() && std::isfinite(t->h) && std::isfinite(t->v)) return Target{t->h, t->v};
    return std::nullopt;
  }

  RunControl& core_;
  const std::optional<TargetsFile> file_;  // none: each frame's own oi/target
  std::optional<TargetsFile> placed_;      // its rows on the file's positions
  const std::string mode_;                  // calibration.target_eyes
  const TargetEyes eyes_;                   // the eyes that saw the targets
  const double settle_;
  mutable std::mutex mutex_;
  std::int64_t total_ = 0, stride_ = 1, position_ = -1;
  std::vector<Visit> visits_;
  int current_ = -1;  // the visit the last frame was in, -1: no target on it
  bool done_ = false, taken_ = false;
  std::vector<TaggedSample> samples_;  // each tagged with its visit's index until collected() numbers the targets
  std::uint64_t last_frame_ = 0;
};

}  // namespace

std::unique_ptr<CalibrationRun> library_run(Calibration& calibration, const ProcedureInfo& info, const Json& options, RunControl& core,
                                          bool cameras_at_center) {
  if (!info.reference.empty()) return std::make_unique<TeachRun>(info, core);
  if (core.on_file()) {
    // A grid: the targets the file gives (a targets file named in the options, or its own oi/target), else the targets of a recorded
    // subject whose timing the file doesn't have, typed in on the subject's fixations (PLUGINS-SPEC 8.8.3).
    const Json named = options.value("targets_file", Json());
    if (!named.is_null()) {
      if (info.targets.size() < 2) throw CommandError("\"" + info.name + "\" has one target: targets_file is for a grid");
      if (!named.is_string() || named.get<std::string>().empty()) throw CommandError("targets_file: the path of a targets file");
      try {
        return std::make_unique<FileTargetsRun>(info, read_targets_file(named.get<std::string>()), core);
      } catch (const std::runtime_error& e) {
        throw CommandError(e.what());
      }
    }
    if (info.targets.size() > 1) {
      if (core.produced(out::Target::kId)) return std::make_unique<FileTargetsRun>(info, std::nullopt, core);
      return std::make_unique<FixationsRun>(calibration, info, options.value("window", Json()), core);
    }
    // One target over a stretch of the file: the subject looks at it throughout (SPEC 16.9); else
    // the next frame is the one.
    if (options.contains("window")) return std::make_unique<StretchRun>(info, options["window"], core, cameras_at_center);
    return std::make_unique<NextFrameRun>(info, core, cameras_at_center);
  }
  return std::make_unique<TargetsRun>(info, core, cameras_at_center);
}

}  // namespace oi
