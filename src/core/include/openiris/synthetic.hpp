// Synthetic eyes with known ground truth (spec 5, 20): a milestone 1 frame source and the basis of the
// accuracy tests.
//
// Each eye is drawn from a deterministic "truth" that depends only on time: pupil center, size
// and shape, a glint (P1) and, when asked, P4 for dual Purkinje imaging (DPI-SPEC). The pupil
// is deliberately not an ellipse: its edge follows
// r(θ) = R (1 + a2 cos 2(θ − φ) + a3 cos 3θ) around the shape's center (cx, cy). The two harmonics
// interact, so the true area centroid is slightly off the center (by about R·a2·a3); it's
// integrated numerically into centroid_x/y. The true area is π R² (1 + (a2² + a3²) / 2).
#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <vector>

#include "openiris/simulated_subject.hpp"
#include "openiris/source.hpp"

namespace oi {

/// What a real camera lets you control, simulated (UI-SPEC 5.2): a hardware region of interest
/// (the sensor sends only that part), exposure and gain.
struct SyntheticCameraControls {
  Rect roi;                  ///< On the sensor; width or height 0: the whole sensor.
  double exposure_ms = 0.8;  ///< Brightness scales with it; the frame period can't be shorter.
  double gain_db = 0.0;      ///< Amplifies the image and its noise.
};

struct SyntheticParams {
  int width = 320;   ///< Sensor size.
  int height = 240;
  double frame_rate = 1000.0;
  double pupil_radius = 28.0;  ///< Mean radius R, px.
  double irregularity = 1.0;   ///< Scales a2 and a3; 0 gives a circle.
  double motion = 1.0;         ///< Scales eye movements; 0 keeps the eyes still.
  double noise = 2.0;          ///< Standard deviation of the sensor noise, gray levels.
  bool glint = true;
  /// Also draw P4, the dim reflection from the back of the lens, inside the pupil (dual Purkinje
  /// imaging). Off by default: ordinary infrared trackers rarely see it.
  bool p4 = false;
  std::array<SyntheticCameraControls, 2> cameras{};
};

/// The camera's region of interest, clipped to the sensor (at least 16 × 16).
Rect synthetic_roi(const SyntheticParams& p, int camera);
/// The frame period: 1 / frame_rate, but never shorter than the longest exposure (the two cameras
/// are triggered together, like a synchronized rig).
double synthetic_period(const SyntheticParams& p);

struct SyntheticTruth {
  double cx = 0.0;  ///< Center of the pupil shape, full-sensor px.
  double cy = 0.0;
  double centroid_x = 0.0;  ///< True area centroid of the pupil: what a tracker should report.
  double centroid_y = 0.0;
  double radius = 0.0;  ///< R
  double iris_radius = 0.0;  ///< Fixed (the iris doesn't dilate): the typical width at the rig's pixel size.
  double a2 = 0.0;
  double phi2 = 0.0;
  double a3 = 0.0;
  double glint_x = 0.0;  ///< The glint is P1, the corneal reflection.
  double glint_y = 0.0;
  bool glint = false;
  /// P4 moves almost as much as the pupil and P1 half as much, so P4 − P1 follows the eye's
  /// rotation, as in a dual Purkinje tracker (DPI-SPEC 1). The synthetic eyes don't shift.
  double p4_x = 0.0;
  double p4_y = 0.0;
  bool p4 = false;

  [[nodiscard]] double radius_at(double theta) const;  ///< r(θ), θ in the image convention.
  [[nodiscard]] double area() const;
};

/// The truth for an eye at time t (seconds since the start).
SyntheticTruth synthetic_truth(Eye eye, double t, const SyntheticParams& p);

/// Where the pupil center is when the simulated subject looks at a target (h right, v up, deg):
/// a nonlinear mapping, like a real eye seen by a camera, that a calibration has to learn.
void synthetic_gaze_position(Eye eye, double h_deg, double v_deg, const SyntheticParams& p, double& x, double& y);

/// Draws an eye into a frame (already sized). `noise_seed` varies the noise between frames.
void render_synthetic_eye(Frame& frame, const SyntheticTruth& truth, double noise, std::uint64_t noise_seed);

/// The same, for a frame showing the sensor region `roi` (frame size = roi size), with the
/// camera's exposure and gain: brightness scales by exposure / 0.8 ms × gain, saturating at 255;
/// gain amplifies the noise too.
void render_synthetic_eye(Frame& frame, const SyntheticTruth& truth, double noise, std::uint64_t noise_seed,
                          const Rect& roi, double exposure_ms, double gain_db);

/// Gray levels used by the renderer, for tests and default thresholds.
struct SyntheticLevels {
  static constexpr int pupil = 25;
  static constexpr int iris = 110;
  static constexpr int sclera = 190;
  static constexpr int glint = 255;
  static constexpr int p4_rise = 80;  ///< P4's peak above the pupil.
};

/// The camera the synthetic eyes are drawn by, for the eye it sees: an eye seen through a mirror, straight ahead, at 150 px per unit sine of a
/// 10.4 mm pupil sphere (0.0693 mm per pixel at the pupil), at the image's center, exact. Where a test wants the rig of these eyes.
CameraRig synthetic_camera_rig(int eye, int width, int height);

/// Two cameras, one eye each, at up to 1000 Hz or more.
class SyntheticEyeSource : public FrameSource {
 public:
  /// `cameras`: one (the left eye's) or two (one per eye), the rig's count (PLUGINS-SPEC 8.15).
  explicit SyntheticEyeSource(SyntheticParams params = {}, int cameras = 2);

  [[nodiscard]] std::string name() const override { return "synthetic"; }
  [[nodiscard]] std::vector<CameraInfo> cameras() const override;
  [[nodiscard]] Capabilities capabilities() const override;
  [[nodiscard]] std::array<EyeRegion, kEyeCount> eye_mapping() const override;
  /// What each simulated camera applies: the exposure and gain it draws with, the window it cut (the sensor
  /// limits it), and a note where it limited the window or the frame rate.
  [[nodiscard]] std::optional<CameraReport> report(int camera) const override;

  void declare_settings(Settings& settings) override;
  [[nodiscard]] std::optional<NumberLimits> frame_rate_limits() const override;
  [[nodiscard]] std::optional<CameraControls> camera_controls(int camera) const override;
  void start(Pacing pacing) override;
  void stop() override { stopping_ = true; }
  bool grab(int camera, Frame& frame) override;
  bool grab_full_frame(int camera, Frame& frame) override;
  /// The subject the targets are shown to: it looks at them, each eye from its place, the rig's
  /// usual one (63 mm apart).
  SimulatedSubject* subject() override { return &subject_; }

  [[nodiscard]] SyntheticParams params() const {
    std::lock_guard lock(params_mutex_);
    return params_;
  }

 private:
  void refresh_params() const;

  int cameras_ = 2;
  mutable SyntheticParams params_;  // read from the settings when they change (params_mutex_ held)
  mutable std::mutex params_mutex_;
  std::array<std::uint64_t, 2> seen_version_{0, 0};
  Settings* settings_ = nullptr;
  std::atomic<double> t0_{0.0};  // read by grab_full_frame() from other threads
  std::array<std::uint64_t, 2> next_{0, 0};
  // Frame timing, re-anchored when the period changes (exposure, frame rate) so that the next
  // frame comes one new period after the last one, not at frame_number × new period.
  std::array<double, 2> anchor_t_{0, 0};          // camera time of frame anchor_k_
  std::array<std::uint64_t, 2> anchor_k_{0, 0};
  std::array<double, 2> period_{0, 0};
  std::atomic<bool> stopping_{false};
  /// Who looks at the calibration's targets, and the frames' clock they are shown on.
  SimulatedSubject subject_;
  /// The truth at time t, looking at the target if one is shown.
  [[nodiscard]] SyntheticTruth truth(Eye eye, double t, const SyntheticParams& p) const;
};

}  // namespace oi
