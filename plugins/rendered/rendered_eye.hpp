// Rendered eyes (docs/spec/RENDERED-EYE-SPEC.md): a physical eye seen by a camera under infrared
// lights, ray traced on the CPU, with exact ground truth.
//
// The eye is Le Grand's schematic eye (cornea and lens as spheres, with their refractive indices)
// turning about a center of rotation 13.5 mm behind the corneal apex; a procedural iris fixed to
// the eye (so torsion turns it), a pupil whose size changes, head-fixed eyelids with lashes. LEDs
// are small discs: their reflections in the cornea and the lens are the Purkinje images P1 to P4.
// The camera is a pinhole, seeing the eye directly or through a hot mirror.
//
// Everything is a function of the parameters, the camera (0: left eye, 1: right) and the eye's
// state, so every frame is repeatable, and the ground truth comes from the same tracer as the
// image: the pupil's center as seen through the cornea, P1–P4 of every LED, gaze and torsion.
#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <deque>
#include <mutex>
#include <optional>
#include <string>

#include "openiris/measures.hpp"
#include "openiris/output_types.hpp"
#include "openiris/source.hpp"

namespace oi {

/// Where the camera is (RENDERED-EYE-SPEC 6).
enum class RenderedSetup : std::uint8_t { Goggles, Headset, Desk, Dpi, Custom };
/// Which lights (RENDERED-EYE-SPEC 5).
enum class RenderedLights : std::uint8_t { One, Two, Ring, Coaxial, Custom };

const char* to_string(RenderedSetup s);
const char* to_string(RenderedLights l);

/// An LED as seen from the eye's center of rotation.
struct RenderedLed {
  double azimuth = 0.0;    ///< deg, + to the subject's right.
  double elevation = 0.0;  ///< deg, + up.
  double distance = 40.0;  ///< mm from the center of rotation.
};

struct RenderedCameraParams {
  // The camera's geometry when the setup is Custom (defaults: the goggles).
  bool mirror = true;          ///< Seen through a hot mirror: the image is mirrored.
  double distance = 70.0;      ///< mm from the eye's center of rotation (virtual position, with a mirror).
  double azimuth = 0.0;        ///< deg, where the camera is seen from the eye, + to the subject's right.
  double elevation = -10.0;    ///< deg, + above the eye.
  double roll = 0.0;           ///< deg, the image turned clockwise as displayed.
  double focal_length = 8.0;   ///< mm
  double pixel_size = 6.0;     ///< µm
  // The lights when the lights are Custom (defaults: the One preset for this eye).
  int leds = 1;
  std::array<RenderedLed, 4> led{};
  // Camera controls, as every camera source has them (UI-SPEC 5.2).
  Rect roi;                    ///< On the sensor; width or height 0: the whole sensor.
  double exposure_ms = 0.8;    ///< Brightness scales with it.
  double gain_db = 0.0;        ///< Amplifies the image and its noise.
};

struct RenderedEyeParams {
  int width = 640;  ///< Sensor size.
  int height = 480;
  double frame_rate = 60.0;
  RenderedSetup setup = RenderedSetup::Goggles;
  RenderedLights lights = RenderedLights::One;
  double noise = 2.0;   ///< Sensor noise, gray levels (standard deviation).
  double blur = 0.5;    ///< The optics' blur, Gaussian σ in px (0: none).
  int samples = 4;      ///< Rays per side of a pixel at edges.
  int threads = 0;      ///< 0: all cores.
  double motion = 1.0;  ///< Scale of the eye movements; 0 keeps the eyes still.
  double torsion = 2.0; ///< deg, amplitude of torsion about the line of sight.
  bool listing = true;  ///< The eye follows Listing's law.
  double pupil_diameter = 4.0;   ///< mm, the real pupil.
  double pupil_variation = 0.1;  ///< Hippus: fraction of the diameter.
  double kappa = 5.0;            ///< deg, the line of sight nasal of the optical axis.
  double upper_lid = 18.0;       ///< deg, upper lid's margin at straight-ahead gaze, seen from the center of rotation.
  double lower_lid = -22.0;      ///< deg
  double lid_follow = 0.8;       ///< How much the upper lid follows the eye's vertical movements.
  double blinks = 0.0;           ///< Per minute.
  bool lashes = true;
  int iris_seed = 1;             ///< Which iris (the right eye's is iris_seed + 1000).
  double led_power = 1.0;        ///< Irradiance at the eye, 1: the sclera at about 190 gray levels.
  double led_radius = 1.5;       ///< mm, the LEDs' discs with custom lights or a custom setup.
  std::array<RenderedCameraParams, 2> cameras;

  RenderedEyeParams();
};

/// What a camera actually uses once the presets are applied.
struct RenderedRig {
  bool mirror = true;
  double distance = 70, azimuth = 0, elevation = -10, roll = 0, focal_length = 8, pixel_size = 6;
  int leds = 1;
  std::array<RenderedLed, 4> led{};
  double led_radius = 1.5;
};
RenderedRig rendered_rig(const RenderedEyeParams& p, int camera);

/// What an eye is doing at one moment.
struct RenderedEyeState {
  double h = 0.0;        ///< Line of sight, Fick deg, + to the subject's right.
  double v = 0.0;        ///< + up.
  double torsion = 0.0;  ///< deg about the line of sight, + clockwise for the subject, added to Listing's orientation (or the Fick torsion, without Listing's law).
  bool listing = true;
  double pupil_diameter = 4.0;  ///< mm, the real pupil.
  double upper_lid = 18.0;      ///< deg, the margins' heights in the middle (after following the eye and blinks).
  double lower_lid = -22.0;
};

/// The eye's default movements at time t (s): pursuit and saccades, torsion, hippus, lids, blinks.
RenderedEyeState rendered_eye_state(Eye eye, double t, const RenderedEyeParams& p);
/// The eye looking at (h, v) deg, otherwise as at time t (pupil, torsion, lids).
RenderedEyeState rendered_eye_looking(Eye eye, double t, double h_deg, double v_deg, const RenderedEyeParams& p);

/// A Purkinje image of one LED.
struct PurkinjeImage {
  double x = kNaN;  ///< Full-sensor px: where the ray from the LED's center reaches the camera.
  double y = kNaN;
  bool found = false;    ///< The reflection exists (the path through the eye's surfaces works).
  bool visible = false;  ///< On the sensor and not hidden by the iris, the lids or a lash.
  /// The fraction of the LED's radiance it shows (its surface's Fresnel reflectance and the
  /// transmittances on the way in and out): about 2.4 % for P1, 0.020 % P2, 0.030 % P3, 0.032 % P4.
  double reflectance = 0;
};

struct RenderedEyeTruth {
  // The pupil, as the camera sees it through the cornea (the area centroid of its image).
  double pupil_x = kNaN;
  double pupil_y = kNaN;
  double pupil_area = kNaN;  ///< px²
  // The real pupil's centroid as it would look without a cornea (projected straight).
  double pupil_unrefracted_x = kNaN;
  double pupil_unrefracted_y = kNaN;
  double pupil_edge_visible = 0.0;  ///< Fraction of the pupil's edge not hidden by the lids or lashes.
  double pupil_diameter_mm = kNaN;  ///< The real pupil.
  // The limbus (the iris's visible edge): centroid of its image and its equivalent diameter.
  double iris_x = kNaN;
  double iris_y = kNaN;
  double iris_diameter = kNaN;  ///< px
  int leds = 0;
  std::array<std::array<PurkinjeImage, 4>, 4> purkinje{};  ///< [led][0..3] = P1..P4
  // Gaze: Fick angles of the line of sight (deg, subject's signs) and the orientation, head frame.
  double h = kNaN;
  double v = kNaN;
  double torsion = kNaN;
  Vec3 gaze;
  Vec3 optical_axis;
  Quaternion orientation;
  // The lid margins at the column of the pupil's center (SPEC 10.5), px.
  double upper_lid_y = kNaN;
  double lower_lid_y = kNaN;
  double mm_per_px = kNaN;  ///< At the pupil.
};

/// The ground truth of a frame (RENDERED-EYE-SPEC 9).
RenderedEyeTruth rendered_eye_truth(const RenderedEyeParams& p, int camera, const RenderedEyeState& s);

/// Renders the sensor region `roi` of camera `camera` (frame size = roi size), with the camera's
/// exposure and gain and noise. `noise_seed` varies the noise between frames.
void render_rendered_eye(Frame& frame, const RenderedEyeParams& p, int camera, const RenderedEyeState& s, const Rect& roi,
                         std::uint64_t noise_seed);

/// The camera's region of interest, clipped to the sensor (at least 16 × 16).
Rect rendered_roi(const RenderedEyeParams& p, int camera);
/// The frame period: 1 / frame_rate, never shorter than the longest exposure.
double rendered_period(const RenderedEyeParams& p);

/// Two cameras, one rendered eye each.
class RenderedEyeSource : public FrameSource {
 public:
  explicit RenderedEyeSource(RenderedEyeParams params = {});

  [[nodiscard]] std::string name() const override { return "rendered"; }
  [[nodiscard]] std::vector<CameraInfo> cameras() const override;
  [[nodiscard]] Capabilities capabilities() const override;
  [[nodiscard]] std::array<EyeRegion, kEyeCount> eye_mapping() const override;

  void declare_settings(Settings& settings) override;
  void start(Pacing pacing) override;
  void stop() override { stopping_ = true; }
  bool grab(int camera, Frame& frame) override;
  bool grab_full_frame(int camera, Frame& frame) override;
  /// The subject looks at the target 0.15 s after it appears, and holds still on it.
  void show_target(bool visible, double h_deg, double v_deg) override;

  [[nodiscard]] RenderedEyeParams params() const {
    std::lock_guard lock(params_mutex_);
    return params_;
  }
  /// The eye's state when the camera took a recent frame (the last 512 frames are kept).
  [[nodiscard]] std::optional<RenderedEyeState> state(int camera, std::uint64_t frame_number) const;
  /// The ground truth of a recent frame.
  [[nodiscard]] std::optional<RenderedEyeTruth> truth(int camera, std::uint64_t frame_number) const;

 private:
  void refresh_params();
  [[nodiscard]] RenderedEyeState state_at(Eye eye, double t, const RenderedEyeParams& p) const;

  RenderedEyeParams params_;
  mutable std::mutex params_mutex_;
  std::array<std::uint64_t, 2> seen_version_{0, 0};
  Settings* settings_ = nullptr;
  std::atomic<double> t0_{0.0};
  std::array<std::uint64_t, 2> next_{0, 0};
  std::array<double, 2> anchor_t_{0, 0};
  std::array<std::uint64_t, 2> anchor_k_{0, 0};
  std::array<double, 2> period_{0, 0};
  std::atomic<bool> stopping_{false};
  std::atomic<bool> target_visible_{false};
  std::atomic<double> target_h_{0.0};
  std::atomic<double> target_v_{0.0};
  std::atomic<double> target_since_{0.0};
  // Recent frames' states, for the truth.
  struct Kept {
    std::uint64_t frame_number;
    RenderedEyeState state;
    RenderedEyeParams params;
  };
  mutable std::mutex kept_mutex_;
  std::array<std::deque<Kept>, 2> kept_;
};

}  // namespace oi
