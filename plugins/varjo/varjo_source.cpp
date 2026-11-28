// The source "varjo" (VARJO-SPEC 3, 4, 10): the headset's two eye cameras, or a simulated headset
// with known truth. Either way, each frame's head pose (and Varjo's gaze) goes into the source's
// frame record before the frame is delivered, and the source gives them as outputs of its own
// (PLUGINS-SPEC 9.1): the head's orientation and position, and Varjo's gaze and pupil, written into
// each frame's sample before the whole-frame steps run.
#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>
#include <numbers>
#include <stdexcept>

#include "openiris/clock.hpp"
#include "openiris/eye_model.hpp"
#include "openiris/eye_places.hpp"
#include "openiris/euler.hpp"
#include "openiris/log.hpp"
#include "openiris/pipeline.hpp"
#include "openiris/settings.hpp"
#include "openiris/simulated_subject.hpp"
#include "openiris/synthetic.hpp"
#include "varjo.hpp"
#include "varjo/outputs.hpp"  // the plugin's own outputs (PLUGINS-SPEC 18.10)
#include "varjo_headset.hpp"

namespace oi::varjo {

namespace {

constexpr int kCameras = 2;
constexpr int kWidth = 640;  // Varjo's eye camera images, until the headset says (VARJO-SPEC 1)
constexpr int kHeight = 480;
constexpr double kRate = 200.0;
constexpr double kPupilPx = 28.0;  // the simulated pupil's radius in the image at 4 mm

class VarjoSource : public FrameSource {
 public:
  ~VarjoSource() override { VarjoSource::close(); }

  [[nodiscard]] std::string name() const override { return "varjo"; }

  /// The simulated headset draws the synthetic eyes (0.0693 mm per pixel, through a mirror); a real
  /// headset's cameras aren't known yet (VARJO-SPEC question 6): the rig's defaults.
  [[nodiscard]] std::optional<CameraRig> camera_rig(int camera) const override {
    if (!simulated()) return std::nullopt;
    // 50 mm in front of its eye, facing it, the synthetic eyes' scale.
    CameraRig r = default_camera_rig(eye_seen_by(camera), EyeShape{}.pupil_distance_mm / 150.0);
    r.sensor_width = kWidth;  // the synthetic eyes, drawn at the image's center
    r.sensor_height = kHeight;
    r.calibration = CameraKnown::Typed;  // exact: the camera that draws them (PLUGINS-SPEC 8.14 (d))
    return r;
  }
  /// The simulated headset and a real one each have their own rig.
  [[nodiscard]] std::string camera_key(int camera) const override {
    return std::string("varjo/") + (simulated() ? "simulated/" : "headset/") + std::to_string(camera);
  }

  [[nodiscard]] std::vector<CameraInfo> cameras() const override {
    const bool sim = simulated();
    StreamInfo s{kWidth, kHeight, kRate};
    {
      std::lock_guard lock(mutex_);
      if (headset_ && !sim) s = headset_->stream();
    }
    const std::string prefix = sim ? "Simulated Varjo, " : "Varjo, ";
    return {{prefix + "left eye camera", FrameRole::Eye, s.width, s.height, s.frame_rate},
            {prefix + "right eye camera", FrameRole::Eye, s.width, s.height, s.frame_rate}};
  }

  [[nodiscard]] Capabilities capabilities() const override {
    Capabilities c;
    c.hardware_timestamps = true;
    return c;
  }

  [[nodiscard]] std::array<EyeRegion, kEyeCount> eye_mapping() const override {
    EyeRegion left{0, {}, {}};
    EyeRegion right{1, {}, {}};
    left.eye = Eye::Left;
    right.eye = Eye::Right;
    return {left, right};
  }

  void declare_settings(Settings& settings) override {
    settings_ = &settings;
    input_ = settings.declare_choice(
        "source.varjo.input", "headset", {"headset", "simulated"},
        "The headset's eye cameras (Windows, Varjo Base running), or a simulated headset with known truth, on any "
        "computer: synthetic eyes, a moving head, Varjo's gaze (VARJO-SPEC 4). Applies at Start.", Live::Idle);
    swap_ = settings.declare_bool("source.varjo.swap_eyes", false,
                                  "Headset: camera 0 shows Varjo's second channel and camera 1 its first. Off: the SDK's "
                                  "order, the first channel the left eye (VARJO-SPEC 9, question 1). Applies at Start.",
                                  Live::Idle);
    gaze_ = settings.declare_bool("source.varjo.gaze", true,
                                  "Also give Varjo's own gaze and pupil (varjo/gaze, varjo/pupil), beside OpenIris's: "
                                  "read from Varjo's gaze API, unfiltered, at its highest rate, the sample of each "
                                  "frame. Varjo gives it about 3 ms after the frame, and each frame waits for it: off, "
                                  "they aren't in the samples and the frames come that much sooner. Applies at Start.", Live::Idle);
    head_ = settings.declare_double("source.varjo.simulated.head", 30, 0, 90, "deg",
                                    "Simulated headset: how far the head turns (yaw; pitch and roll less), as slow sines.");
    eyes_ = settings.declare_double("source.varjo.simulated.eyes", 12, 0, 30, "deg",
                                    "Simulated headset: how far the eyes move in the head when there's no target.");
    noise_ = settings.declare_double("source.varjo.simulated.noise", 2, 0, 30, "",
                                     "Simulated headset: sensor noise, standard deviation in gray levels.");
    rest_[0] = settings.declare_double("source.varjo.simulated.rest_yaw", 0, -180, 180, "deg",
                                       "Simulated headset: the head's rest posture in Varjo's tracking space, yaw (+ to "
                                       "the right): what the head reference should find.");
    rest_[1] = settings.declare_double("source.varjo.simulated.rest_pitch", 0, -60, 60, "deg",
                                       "Simulated headset: the head's rest posture, pitch (+ chin up).");
    rest_[2] = settings.declare_double("source.varjo.simulated.rest_roll", 0, -60, 60, "deg",
                                       "Simulated headset: the head's rest posture, roll (+ right ear down).");
    GroupDesc rest;
    rest.path = "source.varjo.simulated.rest";
    rest.kind = GroupKind::Angles;
    rest.label = "Head at rest";
    rest.help = "Simulated headset: the head's rest posture in Varjo's tracking space: what the head reference should find.";
    rest.parts = {{"yaw", "source.varjo.simulated.rest_yaw"}, {"pitch", "source.varjo.simulated.rest_pitch"},
                  {"roll", "source.varjo.simulated.rest_roll"}};
    settings.declare_group(std::move(rest));
  }

  // What the source gives besides its images (VARJO-SPEC 10): the head's pose with each frame,
  // and Varjo's gaze and pupil unless source.varjo.gaze is off.
  void declare(Declarations& d) override {
    d.describe("Varjo headset", "The headset's head pose and its own gaze, with each frame",
               "The headset's own tracking, with every frame of its eye cameras: the head's orientation and position "
               "at the moment each frame was taken, and Varjo's own gaze and pupil size for each eye, beside "
               "OpenIris's (source.varjo.gaze). The head's angles are in the headset's tracking space, where straight "
               "ahead is wherever Varjo's origin faces: the head pose step takes the heading at rest with the "
               "calibration's one target, and gives the head from there.",
               "The pose that came with each frame (varjo_StreamFrame::hmdPose) if it has one; an XR-4's frames "
               "don't, and then Varjo's head pose from its frame loop (75 Hz, for each display time), interpolated "
               "to the frame's timestamp. Found by the frame's number and checked against its timestamp. Varjo's axes (x right, y up, -z forward, m) become "
               "SPEC 9.2's (x forward, y right, z down, mm). Varjo's gaze: the sample with the frame's timestamp, which "
               "the headset's frames wait for (it comes about 3 ms after them; at most 10 ms), taken within half a "
               "frame period; none, and it's not measured. Gaze rays become head-frame directions and Fick angles "
               "(VARJO-SPEC 3, 9, 10).");
    pose_ = d.provide<out::HeadTrackerPose>(
        "The headset's orientation and position (mm) in Varjo's tracking space, with each frame: the head step "
        "(head.sensor) gives the head in the world from it.");
    gives_gaze_ = get_bool(gaze_, true);
    if (gives_gaze_) {
      gaze_out_ = d.provide<out::varjo::Gaze>("Each eye's line of sight, as Varjo measures it.");
      pupil_out_ = d.provide<out::varjo::Pupil>("Each eye's pupil diameter (mm) and openness, as Varjo measures them.");
    }
  }

  void write(const FrameSet& set, SampleBlock& sample) override {
    // The first camera's frame: the set's number and moment (both of the headset's are the same).
    if (set.camera_count <= 0 || !set.frames[0]) return;  // every output stays not measured
    const FrameInfo& f = set.frames[0]->info();
    HeadPose p;
    if (record_.pose(f.frame_number, f.hw_timestamp, p)) {
      auto& o = sample.write(pose_, 0, Status::Good);
      o.quaternion = p.orientation;
      o.euler = p.euler;
      o.position = p.position;
    }
    if (!gives_gaze_) return;
    // The frame period, from the frames themselves (Varjo says its rate only once the stream runs).
    if (std::isfinite(last_time_) && f.frame_number > last_number_) {
      const double period = (f.hw_timestamp - last_time_) / static_cast<double>(f.frame_number - last_number_);
      if (period > 0 && period < 0.1) period_ = period;
    }
    last_number_ = f.frame_number;
    last_time_ = f.hw_timestamp;
    const double tolerance = std::isfinite(period_) ? period_ / 2 : 0.0025;  // 200 Hz until known
    GazeSample g;
    if (!record_.gaze_near(f.hw_timestamp, tolerance, g)) return;
    for (const Eye eye : kEyes) {
      const int i = index(eye);
      const EyeSample& e = g.eyes[static_cast<std::size_t>(i)];
      // Varjo's status: 3 tracked, 2 tracked but the headset moved since its calibration, 1 seen
      // but not tracked (a saccade, a blink), 0 not seen.
      const Status status = e.status >= 2 ? Status::Good : e.status == 1 ? Status::Failed : Status::NotMeasured;
      auto& gz = sample.write(gaze_out_, i, status, e.status == 3 ? 1.0 : e.status == 2 ? 0.5 : kNaN);
      if (status == Status::Good) {
        gz.direction = e.direction;
        fick_angles(e.direction, gz.h, gz.v);
      }
      if (e.status >= 1) {
        auto& pu = sample.write(pupil_out_, i, Status::Good);
        pu.diameter = e.pupil_mm;
        pu.openness = e.openness;
      }
    }
  }

  void open() override {
    if (simulated()) return;  // nothing to open
    std::lock_guard lock(mutex_);
    if (headset_) return;
    headset_ = open_headset(get_bool(swap_, false), get_bool(gaze_, true), record_);
    const StreamInfo s = headset_->stream();
    log_info("varjo", "eye cameras: " + std::to_string(s.width) + " x " + std::to_string(s.height) + " at " +
                          std::to_string(s.frame_rate) + " Hz");
  }

  void close() override {
    std::unique_ptr<Headset> h;
    {
      std::lock_guard lock(mutex_);
      h = std::move(headset_);
    }
    if (h) h->stop();
    h.reset();
    record_.reset();  // nothing of this run is about the frames of whatever comes next
  }

  void start(Pacing pacing) override {
    FrameSource::start(pacing);
    record_.reset();
    last_number_ = 0;
    last_time_ = kNaN;
    period_ = kNaN;
    stopping_ = false;
    running_sim_ = simulated();
    if (!running_sim_) {
      std::lock_guard lock(mutex_);
      if (!headset_) throw std::runtime_error("the Varjo headset isn't open");
      headset_->start();
      return;
    }
    next_ = {0, 0};
    t0_ = now() + 0.01;
    subject_.restart();  // the frames' times start again
  }

  void stop() override {
    stopping_ = true;
    std::lock_guard lock(mutex_);
    if (headset_) headset_->stop();
  }

  bool grab(int camera, Frame& frame) override {
    if (stopping_ || camera < 0 || camera >= kCameras) return false;
    if (!running_sim_) {
      Headset* h = nullptr;
      {
        std::lock_guard lock(mutex_);
        h = headset_.get();
      }
      return h != nullptr && h->grab(camera, frame);
    }
    return grab_simulated(camera, frame);
  }

  /// The simulated headset's subject: it looks at the targets, each eye from its place, the rig's usual one;
  /// both eyes, as an eye behind a cover keeps following the other.
  SimulatedSubject* subject() override { return &subject_; }

  /// The headset's eye cameras stream only while it's on and worn: its presence sensor sees a head
  /// (VARJO-SPEC 8.1).
  [[nodiscard]] std::string when_no_frames() const override {
    return simulated() ? std::string() : "a Varjo headset's eye cameras send frames only while it's on and worn";
  }

  /// The real headset draws the targets (VARJO-SPEC 11); the simulated one has nobody to show them to.
  [[nodiscard]] bool draws_targets() const override { return !simulated(); }
  /// Its display opens with the first target, which takes a moment: the run waits for it.
  [[nodiscard]] bool target_shown() const override {
    std::lock_guard lock(mutex_);
    return !headset_ || headset_->target_shown();
  }

  /// The real headset draws it, for the eyes that see it (VARJO-SPEC 11).
  void show_target(bool visible, double h_deg, double v_deg, double distance_mm, TargetEyes eyes) override {
    std::lock_guard lock(mutex_);
    if (headset_) headset_->show_target({visible, h_deg, v_deg, distance_mm, eyes});
  }

  /// The luminance behind the targets, as the calibration says (CalibrationBackground): the headset's field.
  void show_background(double level) override {
    std::lock_guard lock(mutex_);
    if (headset_) headset_->show_background(level);
  }

 private:
  [[nodiscard]] bool simulated() const {
    if (!settings_ || input_ < 0) return false;
    const Value v = settings_->snapshot()->value(input_);
    const auto* s = std::get_if<std::string>(&v);
    return s != nullptr && *s == "simulated";
  }
  [[nodiscard]] bool get_bool(int index, bool fallback) const {
    if (!settings_ || index < 0) return fallback;
    const Value v = settings_->snapshot()->value(index);
    const auto* b = std::get_if<bool>(&v);
    return b ? *b : fallback;
  }
  [[nodiscard]] double get_double(int index, double fallback) const {
    if (!settings_ || index < 0) return fallback;
    const Value v = settings_->snapshot()->value(index);
    const auto* d = std::get_if<double>(&v);
    return d ? *d : fallback;
  }

  // The simulated headset: frames on time (real time) or at once (offline), both cameras with the
  // same frame numbers. Camera 0's grab writes the frame record (the pose, Varjo's gaze): a frame set
  // is complete only once camera 0's frame is in, so write() always finds it.
  bool grab_simulated(int camera, Frame& frame) {
    SimulatedParams p;
    p.head = get_double(head_, p.head);
    p.eyes = get_double(eyes_, p.eyes);
    p.noise = get_double(noise_, p.noise);
    p.rest_yaw = get_double(rest_[0], 0.0);
    p.rest_pitch = get_double(rest_[1], 0.0);
    p.rest_roll = get_double(rest_[2], 0.0);
    const double period = 1.0 / p.frame_rate;
    auto& k = next_[static_cast<std::size_t>(camera)];
    if (pacing_ == Pacing::RealTime) {
      // As a camera with a short buffer (50 ms): a late grab gets a buffered frame; past it, frames
      // are lost and the number jumps.
      constexpr double kBuffer = 0.05;
      const double late = now() - (t0_ + static_cast<double>(k) * period);
      if (late > kBuffer) k += static_cast<std::uint64_t>((late - kBuffer) / period) + 1;
      sleep_until(t0_ + static_cast<double>(k) * period);
      if (stopping_) return false;
    }
    const std::uint64_t n = k++;
    const double t = static_cast<double>(n) * period;
    subject_.frame_at(t);
    Look look;
    if (const auto g = subject_.gaze(t, usual_eye_places())) {
      look = {true, {(*g)[0].h, (*g)[1].h}, {(*g)[0].v, (*g)[1].v}};
    }
    const SimulatedTruth truth = simulated_truth(t, p, look);
    const Eye eye = camera == 0 ? Eye::Left : Eye::Right;
    const auto e = static_cast<std::size_t>(camera);

    if (camera == 0) {
      // What Varjo gives with each frame, through Varjo's axes as the headset would.
      double m[16];
      varjo_matrix_from_head(quaternion_from_euler_zyx({.z = truth.yaw, .y = truth.pitch, .x = truth.roll}),
                             truth.position, m);
      record_.put_pose(n, t, head_pose_from_varjo(m));
      GazeSample g;
      g.time = t;
      for (std::size_t i = 0; i < 2; ++i) {
        double f[3];
        varjo_gaze_from_head_direction(fick_direction(truth.h[i], truth.v[i]), f);
        g.eyes[i] = {.status = 3, .direction = head_direction_from_varjo_gaze(f), .pupil_mm = truth.pupil_mm[i], .openness = 1.0};
      }
      record_.put_gaze(g);
    }

    // The eye, drawn by the core's synthetic eyes at this eye's angles in the head.
    SyntheticParams sp;
    sp.width = p.width;
    sp.height = p.height;
    sp.pupil_radius = kPupilPx;
    sp.motion = 0;
    SyntheticTruth s = synthetic_truth(eye, t, sp);
    double x = 0, y = 0;
    synthetic_gaze_position(eye, truth.h[e], truth.v[e], sp, x, y);
    const double ox = s.centroid_x - s.cx, oy = s.centroid_y - s.cy;
    s.cx = x;
    s.cy = y;
    s.centroid_x = x + ox;
    s.centroid_y = y + oy;
    s.radius = kPupilPx * truth.pupil_mm[e] / 4.0;
    // The glint (the LED's reflection on the cornea) moves half as much as the pupil.
    s.glint_x = p.width / 2.0 + 0.5 * (s.cx - p.width / 2.0) + 0.55 * kPupilPx;
    s.glint_y = p.height / 2.0 + 0.5 * (s.cy - p.height / 2.0) + 0.65 * kPupilPx;
    frame.resize(p.width, p.height);
    render_synthetic_eye(frame, s, p.noise, n * 2 + static_cast<std::uint64_t>(camera));
    auto& info = frame.mutable_info();
    info.camera = camera;
    info.role = FrameRole::Eye;
    info.frame_number = n;
    info.hw_timestamp = t;
    info.host_timestamp = now();
    info.roi = Rect{0, 0, p.width, p.height};
    info.source_position = -1;
    return true;
  }

  // Each frame's pose and Varjo's gaze samples, as they came (the headset's threads, or the
  // simulated camera 0), for write() on the live thread. Outlives the headset, which writes it.
  FrameRecord record_;
  Out<out::HeadTrackerPose> pose_;
  Out<out::varjo::Gaze> gaze_out_;
  Out<out::varjo::Pupil> pupil_out_;
  bool gives_gaze_ = true;
  // Varjo's gaze nearest each frame: the frame period, measured (the live thread's).
  std::uint64_t last_number_ = 0;
  double last_time_ = kNaN;
  double period_ = kNaN;

  Settings* settings_ = nullptr;
  int input_ = -1, swap_ = -1, gaze_ = -1, head_ = -1, eyes_ = -1, noise_ = -1;
  std::array<int, 3> rest_{-1, -1, -1};
  mutable std::mutex mutex_;  // the headset
  std::unique_ptr<Headset> headset_;
  std::atomic<bool> stopping_{false};
  bool running_sim_ = false;
  double t0_ = 0;
  std::array<std::uint64_t, kCameras> next_{0, 0};
  SimulatedSubject subject_;  // who looks at the calibration's targets, on the frames' clock
};

}  // namespace

SimulatedTruth simulated_truth(double t, const SimulatedParams& p, const Look& look) {
  SimulatedTruth s;
  // The head: slow sines at unrelated frequencies, so no two angles move together.
  const double a = p.head;
  s.yaw = p.rest_yaw + a * std::sin(kTwoPi * 0.23 * t);
  s.pitch = p.rest_pitch + 0.4 * a * std::sin(kTwoPi * 0.17 * t + 1.0);
  s.roll = p.rest_roll + 0.25 * a * std::sin(kTwoPi * 0.11 * t + 2.0);
  // Standing at Varjo's origin, the eyes 1.6 m above the floor, swaying a few cm.
  const double sway = a / 30.0;
  // z is down: the eyes 1.6 m above the floor are at z = -1600.
  s.position = {.x = 30.0 * sway * std::sin(kTwoPi * 0.13 * t), .y = -20.0 * sway * std::sin(kTwoPi * 0.19 * t + 0.5),
                .z = -(1600.0 + 10.0 * sway * std::sin(kTwoPi * 0.29 * t))};
  // The eyes in the head: on their own schedule, converging a little (each 1° inward); or on the
  // target, which moves with the head (the subject's gaze, tremor and all).
  for (std::size_t e = 0; e < 2; ++e) {
    if (look.on) {
      s.h[e] = look.h[e];
      s.v[e] = look.v[e];
    } else {
      s.h[e] = p.eyes * std::sin(kTwoPi * 0.37 * t) + (e == 0 ? 1.0 : -1.0);
      s.v[e] = 0.6 * p.eyes * std::sin(kTwoPi * 0.29 * t + 0.7);
    }
    s.pupil_mm[e] = 4.0 * (1.0 + 0.12 * std::sin(kTwoPi * 0.15 * t));
  }
  return s;
}

FrameSourcePtr make_source() { return std::make_unique<VarjoSource>(); }

}  // namespace oi::varjo
