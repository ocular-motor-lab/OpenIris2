// Synthetic eyes with known ground truth (spec 5, 20): a v1 frame source and the basis of the
// accuracy tests.
//
// Each eye is drawn from a deterministic "truth" that depends only on time: pupil center, size
// and shape, and a glint. The pupil is deliberately not an ellipse: its edge follows
// r(θ) = R (1 + a2 cos 2(θ − φ) + a3 cos 3θ) around the shape's center (cx, cy). The two harmonics
// interact, so the true area centroid is slightly off the center (by about R·a2·a3); it's
// integrated numerically into centroid_x/y. The true area is π R² (1 + (a2² + a3²) / 2).
#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <vector>

#include "openiris/source.hpp"

namespace oi {

struct SyntheticParams {
  int width = 320;
  int height = 240;
  double frame_rate = 1000.0;
  double pupil_radius = 28.0;  ///< Mean radius R, px.
  double irregularity = 1.0;   ///< Scales a2 and a3; 0 gives a circle.
  double motion = 1.0;         ///< Scales eye movements; 0 keeps the eyes still.
  double noise = 2.0;          ///< Standard deviation of the sensor noise, gray levels.
  bool glint = true;
};

struct SyntheticTruth {
  double cx = 0.0;  ///< Center of the pupil shape, full-sensor px.
  double cy = 0.0;
  double centroid_x = 0.0;  ///< True area centroid of the pupil: what a tracker should report.
  double centroid_y = 0.0;
  double radius = 0.0;  ///< R
  double iris_radius = 0.0;  ///< Fixed: the iris doesn't dilate.
  double a2 = 0.0;
  double phi2 = 0.0;
  double a3 = 0.0;
  double glint_x = 0.0;
  double glint_y = 0.0;
  bool glint = false;

  [[nodiscard]] double radius_at(double theta) const;  ///< r(θ), θ in the image convention.
  [[nodiscard]] double area() const;
};

/// The truth for an eye at time t (seconds since the start).
SyntheticTruth synthetic_truth(Eye eye, double t, const SyntheticParams& p);

/// Draws an eye into a frame (already sized). `noise_seed` varies the noise between frames.
void render_synthetic_eye(Frame& frame, const SyntheticTruth& truth, double noise, std::uint64_t noise_seed);

/// Gray levels used by the renderer, for tests and default thresholds.
struct SyntheticLevels {
  static constexpr int pupil = 25;
  static constexpr int iris = 110;
  static constexpr int sclera = 190;
  static constexpr int glint = 255;
};

/// Two cameras, one eye each, at up to 1000 Hz or more.
class SyntheticEyeSource : public FrameSource {
 public:
  explicit SyntheticEyeSource(SyntheticParams params = {});

  [[nodiscard]] std::string name() const override { return "synthetic"; }
  [[nodiscard]] std::vector<CameraInfo> cameras() const override;
  [[nodiscard]] Capabilities capabilities() const override;
  [[nodiscard]] std::array<EyeRegion, kEyeCount> eye_mapping() const override;

  void declare_settings(Settings& settings) override;
  void start(Pacing pacing) override;
  void stop() override { stopping_ = true; }
  bool grab(int camera, Frame& frame) override;

  [[nodiscard]] SyntheticParams params() const {
    std::lock_guard lock(params_mutex_);
    return params_;
  }

 private:
  void refresh_params();

  SyntheticParams params_;
  mutable std::mutex params_mutex_;
  std::array<std::uint64_t, 2> seen_version_{0, 0};
  Settings* settings_ = nullptr;
  double t0_ = 0.0;
  std::array<std::uint64_t, 2> next_{0, 0};
  std::atomic<bool> stopping_{false};
};

}  // namespace oi
