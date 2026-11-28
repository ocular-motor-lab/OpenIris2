#include "openiris/synthetic.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <numbers>
#include <random>

#include "openiris/clock.hpp"
#include "openiris/eye_model.hpp"
#include "openiris/eye_places.hpp"
#include "openiris/mix.hpp"
#include "openiris/settings.hpp"
#include "openiris/simulated_subject.hpp"

namespace oi {

namespace {


// A table of standard normal noise, shared by all synthetic cameras.
constexpr std::size_t kNoiseSize = 1u << 20;
const std::vector<float>& noise_table() {
  static const std::vector<float> table = [] {
    std::vector<float> t(kNoiseSize);
    std::mt19937 rng(12345);
    std::normal_distribution<float> normal(0.0f, 1.0f);
    for (auto& x : t) x = normal(rng);
    return t;
  }();
  return table;
}

/// The synthetic eyes' pixel size, mm: the default eye's pupil sphere drawn 150 px in radius (what its
/// rig says, and how wide it draws the iris: the typical width, 169 px).
double synthetic_mm_per_px() { return EyeShape{}.pupil_distance_mm / 150.0; }

/// Where the reflections are, from where the pupil is. P1 (the glint) moves about half as much as
/// the pupil and sits near its lower right; P4 moves almost as much as the pupil and sits near its
/// center, up and left. So P4 − P1 = 0.4 × (pupil − image center) + a fixed offset: it follows the
/// eye's rotation, as in a dual Purkinje tracker.
void place_reflections(SyntheticTruth& s, const SyntheticParams& p) {
  s.glint_x = p.width / 2.0 + 0.5 * (s.cx - p.width / 2.0) + 0.55 * p.pupil_radius;
  s.glint_y = p.height / 2.0 + 0.5 * (s.cy - p.height / 2.0) + 0.65 * p.pupil_radius;
  s.p4_x = p.width / 2.0 + 0.9 * (s.cx - p.width / 2.0) - 0.25 * p.pupil_radius;
  s.p4_y = p.height / 2.0 + 0.9 * (s.cy - p.height / 2.0) - 0.2 * p.pupil_radius;
}

}  // namespace

double SyntheticTruth::radius_at(double theta) const {
  return radius * (1.0 + a2 * std::cos(2.0 * (theta - phi2)) + a3 * std::cos(3.0 * theta));
}

double SyntheticTruth::area() const {
  return kPi * radius * radius * (1.0 + (a2 * a2 + a3 * a3) / 2.0);
}

SyntheticTruth synthetic_truth(Eye eye, double t, const SyntheticParams& p) {
  SyntheticTruth s;
  const double amp = 0.18 * std::min(p.width, p.height) * p.motion;
  const double vergence = eye == Eye::Left ? 2.0 : -2.0;
  const double phase = eye == Eye::Left ? 0.0 : 0.4;
  s.cx = p.width / 2.0 + vergence * p.motion +
         amp * (0.5 * std::sin(kTwoPi * 0.7 * t) + saccade_offset(t, 17));
  s.cy = p.height / 2.0 + amp * (0.4 * std::sin(kTwoPi * 0.45 * t + phase) + 0.5 * saccade_offset(t, 91));
  s.radius = p.pupil_radius * (1.0 + 0.12 * std::sin(kTwoPi * 0.15 * t));
  s.iris_radius = kTypicalIrisMm / 2 / synthetic_mm_per_px();
  s.a2 = 0.08 * p.irregularity;
  s.phi2 = 0.3 + 0.2 * std::sin(kTwoPi * 0.1 * t);
  s.a3 = 0.04 * p.irregularity;
  {
    // Area centroid of the polar shape: (1/3 ∮ r³ (cos θ, sin θ) dθ) / (1/2 ∮ r² dθ).
    constexpr int kSteps = 720;
    double a = 0, mx = 0, my = 0;
    for (int i = 0; i < kSteps; ++i) {
      const double th = kTwoPi * (i + 0.5) / kSteps;
      const double r = s.radius_at(th);
      a += 0.5 * r * r;
      mx += r * r * r * std::cos(th) / 3.0;
      my += r * r * r * std::sin(th) / 3.0;
    }
    s.centroid_x = s.cx + mx / a;
    s.centroid_y = s.cy + my / a;
  }
  s.glint = p.glint;
  s.p4 = p.p4;
  place_reflections(s, p);
  return s;
}

void synthetic_gaze_position(Eye eye, double h_deg, double v_deg, const SyntheticParams& p, double& x, double& y) {
  // A rotating globe seen from the front: the pupil moves with the sine of the angle (radius
  // 150 px of image at the pupil plane), plus a small cross term from the camera's tilt.
  const double vergence = eye == Eye::Left ? 2.0 : -2.0;
  const double sh = std::sin(h_deg * kRadPerDeg), sv = std::sin(v_deg * kRadPerDeg);
  x = p.width / 2.0 + vergence + 150.0 * sh + 8.0 * sh * sv;
  y = p.height / 2.0 - 150.0 * sv + 6.0 * sh * sh;
}

SyntheticTruth SyntheticEyeSource::truth(Eye eye, double t, const SyntheticParams& p) const {
  SyntheticTruth s = synthetic_truth(eye, t, p);
  const auto looking = subject_.gaze(t, usual_eye_places());
  if (!looking) return s;
  double x = 0, y = 0;
  const Target& at = (*looking)[static_cast<std::size_t>(index(eye))];
  synthetic_gaze_position(eye, at.h, at.v, p, x, y);
  const double ox = s.centroid_x - s.cx, oy = s.centroid_y - s.cy;  // the shape's centroid offset
  s.cx = x;
  s.cy = y;
  s.centroid_x = x + ox;
  s.centroid_y = y + oy;
  place_reflections(s, p);
  return s;
}

void render_synthetic_eye(Frame& frame, const SyntheticTruth& s, double noise, std::uint64_t noise_seed) {
  render_synthetic_eye(frame, s, noise, noise_seed, Rect{0, 0, frame.width(), frame.height()}, 0.8, 0.0);
}

void render_synthetic_eye(Frame& frame, const SyntheticTruth& s, double noise, std::uint64_t noise_seed,
                          const Rect& roi, double exposure_ms, double gain_db) {
  const int w = frame.width();
  const int h = frame.height();
  // Frame pixel (x, y) is sensor pixel (x + ox, y + oy); the truth is in sensor coordinates.
  const double ox = roi.x;
  const double oy = roi.y;
  const double cx = s.cx - ox;
  const double cy = s.cy - oy;
  for (int y = 0; y < h; ++y) std::memset(frame.mutable_row(y), SyntheticLevels::sclera, static_cast<std::size_t>(w));

  auto blend = [](double a, double b, double coverage) { return a + (b - a) * coverage; };

  // Iris: a disc of fixed size around the pupil (the iris doesn't dilate).
  const double iris_r = s.iris_radius;
  {
    const int x0 = std::max(0, static_cast<int>(cx - iris_r - 2));
    const int x1 = std::min(w - 1, static_cast<int>(cx + iris_r + 2));
    const int y0 = std::max(0, static_cast<int>(cy - iris_r - 2));
    const int y1 = std::min(h - 1, static_cast<int>(cy + iris_r + 2));
    for (int y = y0; y <= y1; ++y) {
      std::uint8_t* row = frame.mutable_row(y);
      const double dy = y - cy;
      for (int x = x0; x <= x1; ++x) {
        const double dx = x - cx;
        const double cov = std::clamp(iris_r - std::sqrt(dx * dx + dy * dy) + 0.5, 0.0, 1.0);
        if (cov > 0.0) row[x] = static_cast<std::uint8_t>(blend(row[x], SyntheticLevels::iris, cov));
      }
    }
  }

  // Pupil: the irregular shape, with an anti-aliased edge.
  {
    const double rmax = s.radius * (1.0 + std::abs(s.a2) + std::abs(s.a3)) + 2.0;
    const int x0 = std::max(0, static_cast<int>(cx - rmax));
    const int x1 = std::min(w - 1, static_cast<int>(cx + rmax));
    const int y0 = std::max(0, static_cast<int>(cy - rmax));
    const int y1 = std::min(h - 1, static_cast<int>(cy + rmax));
    for (int y = y0; y <= y1; ++y) {
      std::uint8_t* row = frame.mutable_row(y);
      const double dy = y - cy;
      for (int x = x0; x <= x1; ++x) {
        const double dx = x - cx;
        const double rho = std::sqrt(dx * dx + dy * dy);
        if (rho > rmax) continue;
        const double cov = std::clamp(s.radius_at(std::atan2(dy, dx)) - rho + 0.5, 0.0, 1.0);
        if (cov > 0.0) row[x] = static_cast<std::uint8_t>(blend(row[x], SyntheticLevels::pupil, cov));
      }
    }
  }

  // P4: a dim Gaussian spot inside the pupil, added to it (DPI).
  if (s.p4) {
    constexpr double sigma = 1.4;
    const double px = s.p4_x - ox;
    const double py = s.p4_y - oy;
    const int x0 = std::max(0, static_cast<int>(px - 6));
    const int x1 = std::min(w - 1, static_cast<int>(px + 6));
    const int y0 = std::max(0, static_cast<int>(py - 6));
    const int y1 = std::min(h - 1, static_cast<int>(py + 6));
    for (int y = y0; y <= y1; ++y) {
      std::uint8_t* row = frame.mutable_row(y);
      for (int x = x0; x <= x1; ++x) {
        const double d2 = (x - px) * (x - px) + (y - py) * (y - py);
        const double v = row[x] + SyntheticLevels::p4_rise * std::exp(-d2 / (2 * sigma * sigma));
        row[x] = static_cast<std::uint8_t>(std::min(255L, std::lround(v)));
      }
    }
  }

  // Glint: a small bright Gaussian spot.
  if (s.glint) {
    constexpr double sigma = 1.6;
    const double gx = s.glint_x - ox;
    const double gy = s.glint_y - oy;
    const int x0 = std::max(0, static_cast<int>(gx - 6));
    const int x1 = std::min(w - 1, static_cast<int>(gx + 6));
    const int y0 = std::max(0, static_cast<int>(gy - 6));
    const int y1 = std::min(h - 1, static_cast<int>(gy + 6));
    for (int y = y0; y <= y1; ++y) {
      std::uint8_t* row = frame.mutable_row(y);
      for (int x = x0; x <= x1; ++x) {
        const double d2 = (x - gx) * (x - gx) + (y - gy) * (y - gy);
        const double g = std::exp(-d2 / (2 * sigma * sigma));
        row[x] = static_cast<std::uint8_t>(blend(row[x], SyntheticLevels::glint, std::min(1.0, 1.4 * g)));
      }
    }
  }

  // Exposure and gain, then sensor noise (amplified by the gain). The defaults change nothing.
  const double gain = std::pow(10.0, gain_db / 20.0);
  const float scale = static_cast<float>(exposure_ms / 0.8 * gain);
  const bool scaled = std::abs(scale - 1.0f) > 1e-6f;
  if (noise > 0.0 || scaled) {
    const auto& table = noise_table();
    std::size_t offset = static_cast<std::size_t>(mix(noise_seed)) & (kNoiseSize - 1);
    const float sigma = static_cast<float>(noise * gain);
    for (int y = 0; y < h; ++y) {
      std::uint8_t* row = frame.mutable_row(y);
      for (int x = 0; x < w; ++x) {
        float v = static_cast<float>(row[x]) * scale;
        if (sigma > 0.0f) {
          v += sigma * table[offset];
          offset = (offset + 1) & (kNoiseSize - 1);
        }
        row[x] = static_cast<std::uint8_t>(std::clamp(v + 0.5f, 0.0f, 255.0f));
      }
    }
  }
}

bool SyntheticEyeSource::grab_full_frame(int camera, Frame& frame) {
  if (camera < 0 || camera >= cameras_) return false;
  SyntheticParams p;
  {
    std::lock_guard lock(params_mutex_);
    p = params_;
  }
  // The eye as it is now (or at the start, if not running).
  const double t = std::max(0.0, now() - t0_.load());
  const Rect sensor{0, 0, p.width, p.height};
  const auto& cam = p.cameras[static_cast<std::size_t>(camera)];
  frame.resize(p.width, p.height);
  render_synthetic_eye(frame, truth(camera == 0 ? Eye::Left : Eye::Right, t, p), p.noise, 1, sensor,
                       cam.exposure_ms, cam.gain_db);
  auto& info = frame.mutable_info();
  info.camera = camera;
  info.role = FrameRole::Eye;
  info.roi = sensor;
  info.source_position = -1;
  info.exposure_ms = cam.exposure_ms;  // what it simulates
  info.gain_db = cam.gain_db;
  return true;
}

Rect synthetic_roi(const SyntheticParams& p, int camera) {
  const Rect& r = p.cameras[static_cast<std::size_t>(camera)].roi;
  if (r.width <= 0 || r.height <= 0) return Rect{0, 0, p.width, p.height};
  constexpr int kMin = 16;
  const int w = std::clamp(r.width, kMin, p.width);
  const int h = std::clamp(r.height, kMin, p.height);
  const int x = std::clamp(r.x, 0, p.width - w);
  const int y = std::clamp(r.y, 0, p.height - h);
  return Rect{x, y, w, h};
}

double synthetic_period(const SyntheticParams& p) {
  double period = 1.0 / p.frame_rate;
  for (const auto& c : p.cameras) period = std::max(period, c.exposure_ms / 1000.0);
  return period;
}

SyntheticEyeSource::SyntheticEyeSource(SyntheticParams params, int cameras) : cameras_(std::clamp(cameras, 1, 2)), params_(params) {}

std::vector<CameraInfo> SyntheticEyeSource::cameras() const {
  std::lock_guard lock(params_mutex_);
  // The sensor size, and the rate the exposure allows.
  const double rate = 1.0 / synthetic_period(params_);
  std::vector<CameraInfo> out = {{"synthetic left", FrameRole::Eye, params_.width, params_.height, rate, false, CameraClock::Simulated},
                                 {"synthetic right", FrameRole::Eye, params_.width, params_.height, rate, false, CameraClock::Simulated}};
  out.resize(static_cast<std::size_t>(cameras_));
  return out;
}

Capabilities SyntheticEyeSource::capabilities() const {
  Capabilities c;
  c.hardware_timestamps = true;  // the synthetic camera clock is exact
  c.movable_roi = true;
  c.exposure_control = true;
  return c;
}

std::optional<CameraReport> SyntheticEyeSource::report(int camera) const {
  if (camera < 0 || camera >= cameras_) return std::nullopt;
  std::lock_guard lock(params_mutex_);
  refresh_params();  // as the settings are now: what the next frame is drawn with
  const auto& cam = params_.cameras[static_cast<std::size_t>(camera)];
  CameraReport r;
  r.device = camera == 0 ? "synthetic left" : "synthetic right";
  r.sensor_width = params_.width;
  r.sensor_height = params_.height;
  r.roi = synthetic_roi(params_, camera);
  r.exposure_ms = cam.exposure_ms;
  r.gain_db = cam.gain_db;
  r.note = simulated_camera_note(cam.roi, r.roi, params_.frame_rate, 1.0 / synthetic_period(params_));
  return r;
}

std::array<EyeRegion, kEyeCount> SyntheticEyeSource::eye_mapping() const {
  // Camera 0 draws the left eye and camera 1 the right: with one camera, the right eye has none.
  return {EyeRegion{0, {}, {}}, EyeRegion{cameras_ > 1 ? 1 : -1, {}, {}}};
}

CameraRig synthetic_camera_rig(int eye, int width, int height) {
  // 50 mm in front of its eye, facing it; the synthetic eye draws the default eye's pupil sphere
  // 150 px in radius.
  CameraRig r = default_camera_rig(eye, synthetic_mm_per_px());
  r.mirror = true;  // the pupil moves right in the image when the eye turns to the subject's right
  r.sensor_width = width;  // an eye where eyes usually are, at the image's center
  r.sensor_height = height;
  r.calibration = CameraKnown::Typed;  // exact: the camera that draws them (PLUGINS-SPEC 8.14 (d))
  return r;
}

void SyntheticEyeSource::declare_settings(Settings& settings) {
  settings_ = &settings;
  // The simulated world: the interface keeps these in the Rig, folded (a camera's own controls are the device's).
  Settings::AsSimulation simulation;
  Settings::section("Simulation");
  settings.declare_double("source.synthetic.frame_rate", params_.frame_rate, 1, 5000, "Hz",
                          "Frame rate of the synthetic cameras.", Live::Idle);
  settings.declare_double("source.synthetic.noise", params_.noise, 0, 30, "gray level",
                          "Standard deviation of the simulated sensor noise.");
  settings.declare_double("source.synthetic.pupil_radius", params_.pupil_radius, 5, 80, "px",
                          "Mean pupil radius.");
  settings.declare_double("source.synthetic.irregularity", params_.irregularity, 0, 3, "",
                          "How far the pupil is from a circle (0 = circle).");
  settings.declare_double("source.synthetic.motion", params_.motion, 0, 3, "",
                          "Scale of the simulated eye movements (0 = still).");
  settings.declare_bool("source.synthetic.glint", params_.glint, "Draw a glint next to the pupil.");
  settings.declare_bool("source.synthetic.p4", params_.p4,
                        "Also draw P4, the dim reflection from the back of the lens, inside the pupil (for dual "
                        "Purkinje tracking). P4 − P1 follows the eye's rotation.");
  // Camera controls, named as every camera source names them (UI-SPEC 5.2):
  // source.<name>.camera<N>.roi.x|y|width|height, .exposure, .gain.
  for (int c = 0; c < 2; ++c) {
    Settings::AsDevice device;
    const std::string p = "source.synthetic.camera" + std::to_string(c) + ".";
    const auto& cam = params_.cameras[static_cast<std::size_t>(c)];
    settings.declare_int(p + "roi.x", cam.roi.x, 0, 100000, "px", "Hardware region of interest: left edge on the sensor.");
    settings.declare_int(p + "roi.y", cam.roi.y, 0, 100000, "px", "Hardware region of interest: top edge on the sensor.");
    settings.declare_int(p + "roi.width", cam.roi.width, 0, 100000, "px",
                         "Hardware region of interest: width (0: the whole sensor). Smaller frames are faster.");
    settings.declare_int(p + "roi.height", cam.roi.height, 0, 100000, "px",
                         "Hardware region of interest: height (0: the whole sensor).");
    GroupDesc roi;
    roi.path = p + "roi";
    roi.kind = GroupKind::Rectangle;
    roi.label = "ROI";
    roi.help = "Hardware region of interest: what the sensor sends. Smaller frames are faster.";
    roi.parts = {{"x", p + "roi.x"}, {"y", p + "roi.y"}, {"width", p + "roi.width"}, {"height", p + "roi.height"}};
    roi.camera = c;
    roi.named = {{std::int64_t{0}, "Whole sensor"}};
    settings.declare_group(std::move(roi));
    {
      Settings::WithImage with_image;  // shown with the camera's image (the Cameras tab)
    settings.declare_double(p + "exposure", cam.exposure_ms, 0.02, 20, "ms",
                            "Exposure time: longer is brighter, and the frame rate can't exceed 1 / exposure.");
    settings.declare_double(p + "gain", cam.gain_db, 0, 24, "dB", "Gain: brighter, but the noise grows with it.");
    }
  }
}

void SyntheticEyeSource::refresh_params() const {
  if (!settings_) return;
  auto snap = settings_->snapshot();
  auto get = [&](const char* path, double& out) {
    int i = settings_->index_of(path);
    if (i >= 0) out = std::get<double>(snap->value(i));
  };
  get("source.synthetic.frame_rate", params_.frame_rate);
  get("source.synthetic.noise", params_.noise);
  get("source.synthetic.pupil_radius", params_.pupil_radius);
  get("source.synthetic.irregularity", params_.irregularity);
  get("source.synthetic.motion", params_.motion);
  if (int i = settings_->index_of("source.synthetic.glint"); i >= 0) params_.glint = std::get<bool>(snap->value(i));
  if (int i = settings_->index_of("source.synthetic.p4"); i >= 0) params_.p4 = std::get<bool>(snap->value(i));
  auto get_int = [&](const std::string& path, int& out) {
    int i = settings_->index_of(path);
    if (i >= 0) out = static_cast<int>(std::get<std::int64_t>(snap->value(i)));
  };
  auto get_d = [&](const std::string& path, double& out) {
    int i = settings_->index_of(path);
    if (i >= 0) out = std::get<double>(snap->value(i));
  };
  for (int c = 0; c < 2; ++c) {
    const std::string p = "source.synthetic.camera" + std::to_string(c) + ".";
    auto& cam = params_.cameras[static_cast<std::size_t>(c)];
    get_int(p + "roi.x", cam.roi.x);
    get_int(p + "roi.y", cam.roi.y);
    get_int(p + "roi.width", cam.roi.width);
    get_int(p + "roi.height", cam.roi.height);
    get_d(p + "exposure", cam.exposure_ms);
    get_d(p + "gain", cam.gain_db);
  }
}

void SyntheticEyeSource::start(Pacing pacing) {
  FrameSource::start(pacing);
  {
    std::lock_guard lock(params_mutex_);
    refresh_params();
  }
  stopping_ = false;
  next_ = {0, 0};
  anchor_t_ = {0, 0};
  anchor_k_ = {0, 0};
  period_ = {0, 0};
  t0_ = now() + 0.01;
  subject_.restart();  // the frames' times start again
}

bool SyntheticEyeSource::grab(int camera, Frame& frame) {
  if (stopping_) return false;
  if (camera < 0 || camera >= cameras_) return false;
  // Settings may change while running (noise, motion...). Reading them is cheap.
  SyntheticParams p;
  {
    std::lock_guard lock(params_mutex_);
    if (settings_) {
      const std::uint64_t v = settings_->snapshot()->version();
      if (v != seen_version_[static_cast<std::size_t>(camera)]) {
        seen_version_[static_cast<std::size_t>(camera)] = v;
        refresh_params();
      }
    }
    p = params_;
  }
  const double period = synthetic_period(p);
  const auto c = static_cast<std::size_t>(camera);
  auto& k = next_[c];
  if (period != period_[c]) {
    if (period_[c] > 0) {
      anchor_t_[c] += static_cast<double>(k - anchor_k_[c]) * period_[c];
      anchor_k_[c] = k;
    }
    period_[c] = period;
  }
  // Camera time of frame i (seconds since the start).
  auto frame_time = [&](std::uint64_t i) { return anchor_t_[c] + static_cast<double>(i - anchor_k_[c]) * period; };
  if (pacing_ == Pacing::RealTime) {
    // Like a real camera with an SDK buffer: frames are produced on time; a late grab gets the
    // buffered frame. Only when the buffer (50 ms) overflows are frames lost, and the number jumps.
    constexpr double kBuffer = 0.05;
    const double t0 = t0_.load();
    const double late = now() - (t0 + frame_time(k));
    if (late > kBuffer) k += static_cast<std::uint64_t>((late - kBuffer) / period) + 1;
    sleep_until(t0 + frame_time(k));
    if (stopping_) return false;
  }
  const std::uint64_t n = k++;
  const double t = frame_time(n);
  subject_.frame_at(t);
  // The hardware ROI: the frame is only that part of the sensor, and says where it is.
  const Rect roi = synthetic_roi(p, camera);
  const auto& cam = p.cameras[static_cast<std::size_t>(camera)];
  frame.resize(roi.width, roi.height);
  const Eye eye = camera == 0 ? Eye::Left : Eye::Right;
  render_synthetic_eye(frame, truth(eye, t, p), p.noise, n * 2 + static_cast<std::uint64_t>(camera), roi,
                       cam.exposure_ms, cam.gain_db);
  auto& info = frame.mutable_info();
  info.camera = camera;
  info.role = FrameRole::Eye;
  info.frame_number = n;
  info.hw_timestamp = t;
  info.host_timestamp = now();
  info.roi = roi;
  info.source_position = -1;
  info.exposure_ms = cam.exposure_ms;  // what it simulates
  info.gain_db = cam.gain_db;
  return true;
}

}  // namespace oi
