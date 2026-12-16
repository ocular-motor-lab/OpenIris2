// Rendered eyes (RENDERED-EYE-SPEC): a physical eye seen by a camera under infrared
// lights, ray traced on the CPU, with exact ground truth.
//
// The eye is Le Grand's schematic eye (cornea and lens as spheres, with their refractive indices)
// turning about a center of rotation 13.5 mm behind the corneal apex; a procedural iris fixed to
// the eye (so torsion turns it), a pupil whose size changes, head-fixed eyelids with lashes. LEDs
// are small discs: their reflections in the cornea and the lens are the Purkinje images P1 to P4.
// The camera is a pinhole, seeing the eye directly or through a hot mirror.
//
// Everything is a function of the parameters, the camera, the eye it sees and the eye's state, so
// every frame is repeatable, and the ground truth comes from the same tracer as the image: the
// pupil's center as seen through the cornea, P1–P4 of every LED, gaze and torsion. The cameras
// come in rigs (RENDERED-EYE-SPEC 6.1): one per eye, one for one eye, one that sees both eyes,
// three per eye, or five on a bar (both eyes, a close-up of each pupil, each eye from the side), as
// a rendered setup draws them for the tools and the tests, or as the rig says (PLUGINS-SPEC 8.15): the
// rig's cameras and lights, given to the source once, as of Start; an eye looks the same from each
// camera (its iris, its lids, its lashes).
#pragma once

#include <limits>

#include <array>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "openiris/eye_surfaces.hpp"
#include "openiris/frameset.hpp"
#include "openiris/measures.hpp"
#include "openiris/output_types.hpp"
#include "openiris/rig.hpp"
#include "openiris/simulated_subject.hpp"
#include "openiris/source.hpp"

namespace oi {

/// Where the camera is (RENDERED-EYE-SPEC 6).
enum class RenderedSetup : std::uint8_t { Goggles, Headset, Desk, Dpi, Custom };
/// Which lights (RENDERED-EYE-SPEC 5).
enum class RenderedLights : std::uint8_t { One, Two, Ring, Coaxial, Custom };

/// How many cameras, and which eyes each sees (RENDERED-EYE-SPEC 6.1).
enum class RenderedCameraRig : std::uint8_t { OnePerEye, OneEye, BothEyes, ThreePerEye, Five };
/// How the eyes are drawn (RENDERED-EYE-SPEC 12): ray traced, or simple, the same eyes, rigs and
/// truth drawn as flat shapes from their outlines, fast enough for many cameras at hundreds of Hz.
enum class RenderedModel : std::uint8_t { RayTraced, Simple };

const char* to_string(RenderedSetup s);
const char* to_string(RenderedLights l);
const char* to_string(RenderedCameraRig r);
const char* to_string(RenderedModel m);

/// The most cameras a rig has (the rig's most), and the most lights every camera draws.
constexpr int kRenderedMaxCameras = kMaxCameras;
constexpr int kRenderedMaxLights = 8;

/// An LED as seen from the eye's center of rotation.
struct RenderedLed {
  double azimuth = 0.0;    ///< deg, + to the subject's right.
  double elevation = 0.0;  ///< deg, + up.
  double distance = 40.0;  ///< mm from the center of rotation.
};

struct RenderedCameraParams {
  // The camera's geometry when the setup is Custom (defaults: the goggles).
  /// Seen through a hot mirror. A camera the source draws from the rig (`given`) draws its picture mirrored, as hardware would, and the
  /// tracker flips it back (PLUGINS-SPEC 8.9); the presets and the previews draw the picture as the pipeline sees it, and this says
  /// what rig they make (`rendered_camera_rig`).
  bool mirror = true;
  /// A camera drawn from the rig (`given`) delivers its picture turned the way the rig says it is mounted (CameraRig::rotation: the
  /// degrees clockwise the tracker turns it back), so `right` and `down` are the delivered image's axes and the delivered image is
  /// `width` × `height`; the pipeline's picture is that turned back, `height` × `width` for 90 and 270.
  int turn = 0;
  double distance = 70.0;      ///< mm from the eye's center of rotation (virtual position, with a mirror).
  double azimuth = 0.0;        ///< deg, where the camera is seen from the eye, + to the subject's right.
  double elevation = -10.0;    ///< deg, + above the eye.
  double focal_length = 8.0;   ///< mm
  double pixel_size = 6.0;     ///< µm
  /// Set: the camera's pose in the rig's frame (PLUGINS-SPEC 8.14) in place of distance, azimuth,
  /// elevation and roll: where it is from the point between the eyes (the eyes `ipd` apart), and its
  /// image's axes as the picture arrives (mirrored when `mirror`). The rig's previews: the camera where its pose puts it, aimed
  /// where its pose points, the eye centered or not.
  bool posed = false;
  Vec3 position, forward, right, down;
  /// The rig's camera (RenderedEyeParams::given): its sensor, 0 for the params' own, and which eyes it draws (`sees_left`, `sees_right`: both is
  /// the left on the right half of its image, none a camera that sees something else).
  int width = 0, height = 0;
  bool sees_left = false, sees_right = false;
  // The lights when the lights are Custom (defaults: the One preset for this eye).
  int leds = 1;
  std::array<RenderedLed, 4> led{};
  // Camera controls, as every camera source has them (UI-SPEC 5.2).
  Rect roi;                    ///< On the sensor; width or height 0: the whole sensor.
  double exposure_ms = 0.8;    ///< Brightness scales with it.
  double gain_db = 0.0;        ///< Amplifies the image and its noise.
};

/// What makes one kind of eye look unlike another in the picture besides its globe: a few numbers, the human's by default (1 is the human's for a scale).
struct EyeLook {
  double sclera_albedo = 0.74;  ///< The sclera's reflectance (the infrared picture's white of the eye).
  double iris_albedo = 1.0;     ///< The iris's brightness, times the human texture's (a darker iris below 1).
  double iris_contrast = 1.0;   ///< The iris texture's contrast about its own mean, times the human's (a flatter iris below 1).
  int upper_lashes = 140;       ///< The number of lashes on the upper lid (0: none) ...
  int lower_lashes = 40;        ///< ... and on the lower lid.
  double lash_length = 1.0;     ///< Their length, times the human's (at the eye's own scale).
  double fur = 0.0;             ///< 0 for the human's smooth skin; toward 1 the skin around the eye is fur: radial streaks of bright hair on a darker coat.
};

struct RenderedEyeParams {
  RenderedModel model = RenderedModel::RayTraced;
  int width = 640;  ///< Sensor size.
  int height = 480;
  double frame_rate = 60.0;
  RenderedSetup setup = RenderedSetup::Goggles;
  RenderedLights lights = RenderedLights::One;
  double noise = 2.0;   ///< Sensor noise, gray levels (standard deviation).
  double optics_blur = 0.5;  ///< The optics' blur, Gaussian σ in px (0: none); simple: only the small reflections'.
  int samples = 4;      ///< Rays per side of a pixel at edges (ray traced).
  int threads = 0;      ///< 0: all cores (ray traced; simple draws each camera on its own thread).
  double motion = 1.0;  ///< Scale of the eye movements; 0 keeps the eyes still.
  /// How far the line of sight of the free movement meets the screen, mm (the rig's screen distance): each eye turns to that point from its own
  /// place, so the eyes converge as a person's do. Infinity: both eyes make the same movements (a target at infinity).
  double look_distance_mm = kDefaultDisplayDistanceMm;
  double torsion = 2.0; ///< deg, amplitude of torsion about the line of sight.
  bool listing = true;  ///< The eye follows Listing's law.
  double pupil_diameter = 4.0;   ///< mm, the real pupil.
  double pupil_variation = 0.1;  ///< Hippus: fraction of the diameter.
  double alpha = 5.0;            ///< deg, the line of sight nasal of the optical axis.
  /// The eye's surfaces (SPECIES-SPEC 2): Le Grand's, as the renderer has always drawn them, or an eye population's globe
  /// (`EyeSurfaces::from_population`), drawn by the same code.
  EyeSurfaces geometry;
  /// The kind of eye drawn (an eye population's name, the subject's, `subject.population`): `geometry` is its globe.
  std::string population = "le-grand";
  /// The pupil's excursion up and down over its excursion aside (PLUGINS-SPEC 8.5.3, the eye's two centers): 1 is one
  /// center of rotation, Le Grand's; below 1 the globe also moves with the visual axis (Eye3D's law).
  double vertical_to_horizontal_ratio = 1.0;
  double upper_lid = 18.0;       ///< deg, upper lid's margin at straight-ahead gaze, seen from the center of rotation.
  double lower_lid = -22.0;      ///< deg
  double lid_follow = 0.8;       ///< How much the upper lid follows the eye's vertical movements.
  double blinks = 0.0;           ///< Per minute.
  bool lashes = true;            ///< Ray traced only.
  bool mascara = false;          ///< Thick, dark lashes, as with mascara: to test what looks at the lids.
  /// How the eye looks, apart from its geometry (SPECIES-SPEC 3): the sclera's brightness, the iris's brightness and texture, the lashes' number and
  /// length. The defaults are the human's, as the renderer always drew them; another kind of eye sets them (the other_eyes profiles).
  EyeLook look;
  int iris_seed = 1;             ///< Which iris (the right eye's is iris_seed + 1000).
  double led_power = 1.0;        ///< Irradiance at the eye, 1: the sclera at about 190 gray levels.
  double led_radius = 1.5;       ///< mm, the LEDs' discs with custom lights or a custom setup.
  RenderedCameraRig rig = RenderedCameraRig::OnePerEye;
  Eye rig_eye = Eye::Right;      ///< The eye a one-eye rig's camera sees.
  double ipd = 63.0;             ///< mm between the eyes' centers of rotation (for a camera that sees both).
  /// The subject in the rig (PLUGINS-SPEC 8.12): the rig's cameras and lights are placed from where
  /// eyes usually are (`ipd` apart, straight ahead); the subject's head may sit elsewhere. Its place
  /// (mm: forward, to the subject's right, down), its roll (deg, right ear down +), and how much farther
  /// apart its eyes are than `ipd` (mm). The eyes turn in the rig's frame: a rolled head moves them,
  /// it doesn't turn them.
  double head_x = 0.0, head_y = 0.0, head_z = 0.0;
  double head_roll = 0.0;
  double eyes_wider = 0.0;
  std::array<RenderedCameraParams, kRenderedMaxCameras> cameras;
  /// The rig given (PLUGINS-SPEC 8.15), the cameras and the lights as a value: `given_cameras` cameras, each `posed` where the rig puts it with its
  /// lens (`focal_length` over `pixel_size`), mirror, sensor and `sees_left|right`, and `given_lights` lights as the rig has them (their places in
  /// mm, the head's frame from the point between the eyes, and each one's own axis and beam), every one drawn by every camera. The rendered setup,
  /// rig and lights above are then not read: the source gives the rig it is handed at Start; the tools and tests that draw without a tracker
  /// give a setup (or this) in their params.
  bool given = false;
  int given_cameras = 0;
  int given_lights = 0;
  std::array<RigLight, kRenderedMaxLights> light{};

  RenderedEyeParams();
};

/// Camera `camera`'s sensor: the rig's own (a given camera's), else the params'.
int rendered_camera_width(const RenderedEyeParams& p, int camera);
int rendered_camera_height(const RenderedEyeParams& p, int camera);

/// What a camera actually uses once the presets are applied.
struct RenderedRig {
  bool mirror = true;
  double distance = 70, azimuth = 0, elevation = -10, focal_length = 8, pixel_size = 6;
  int leds = 1;
  std::array<RenderedLed, 4> led{};
  double led_radius = 1.5;
  /// Its pose in the rig's frame (PLUGINS-SPEC 8.14), from the place above or given (a preview's):
  /// where it is from the point between the eyes, and its image's axes as the picture arrives (mirrored when `mirror`).
  Vec3 position, forward, right, down;
};
/// Where camera `camera` is. A camera that sees both eyes is placed from the point midway between
/// their centers of rotation; the others from the center of rotation of the eye they see.
RenderedRig rendered_rig(const RenderedEyeParams& p, int camera);
/// Camera `camera` as the rig says it (PLUGINS-SPEC 8.14): its pose from the point between the eyes
/// (the eye it sees `ipd` / 2 to its side), its lens and sensor, what it's fixed to. What the source
/// is what the tools and the tests draw with.
CameraRig rendered_camera_rig(const RenderedEyeParams& p, int camera);
/// The lights of the presets: every camera's LEDs, where they are in the head, each aimed at the eye of the camera it belonged to (the nearer
/// of two), and the eyes' distance. What the tools and the tests draw with.
RigShared rendered_rig_shared(const RenderedEyeParams& p);

/// An eye a camera sees, and the sensor's columns it fills: [x0, x1).
struct RenderedEyeView {
  Eye eye = Eye::Left;
  int x0 = 0;
  int x1 = 0;
};
/// How many cameras the rig has.
int rendered_camera_count(const RenderedEyeParams& p);
/// The eyes camera `camera` sees (none past the rig's cameras): one, on the whole sensor, or both,
/// each on its half, the subject's left eye on the right half (the camera faces the subject).
std::vector<RenderedEyeView> rendered_eyes_of(const RenderedEyeParams& p, int camera);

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
  // The pupil, as the camera sees it through the cornea (the area centroid of its image); with the
  // simple model, as drawn: projected straight, the same as pupil_unrefracted_*.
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
  // The corners of the eye, where the lids' margins meet (full-sensor px).
  double corner_temporal_x = kNaN, corner_temporal_y = kNaN;
  double corner_nasal_x = kNaN, corner_nasal_y = kNaN;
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
  // The lids' middles, halfway between the corners, as seen from the eye's center: their elevation,
  // deg (PLUGINS-SPEC 24.10). The lids lie on a sphere of 13.8 mm around it.
  double upper_lid_deg = kNaN;
  double lower_lid_deg = kNaN;
  double mm_per_px = kNaN;  ///< At the pupil.
  // The globe (PLUGINS-SPEC 8.8.1): the center of rotation, and the cornea's center (its anterior
  // sphere's, 5.7 mm in front of it along the optical axis), as the camera sees them, px.
  double center_x = kNaN;
  double center_y = kNaN;
  double cornea_x = kNaN;
  double cornea_y = kNaN;
};

/// Where the subject's eye's center of rotation is (PLUGINS-SPEC 8.12): mm in the head's axes (x
/// forward, y right, z down) from the point midway between where the rig says the eyes usually are.
[[nodiscard]] Vec3 rendered_subject_eye(const RenderedEyeParams& p, Eye eye);

/// The ground truth of a frame (RENDERED-EYE-SPEC 9): eye `eye` as camera `camera` sees it,
/// in the camera's full-sensor pixels, in the picture as the pipeline sees it (a mirrored picture's flip is undone: PLUGINS-SPEC 8.9).
RenderedEyeTruth rendered_eye_truth(const RenderedEyeParams& p, int camera, Eye eye, const RenderedEyeState& s);
/// The same for the camera's first eye.
RenderedEyeTruth rendered_eye_truth(const RenderedEyeParams& p, int camera, const RenderedEyeState& s);

/// Renders the sensor region `roi` of camera `camera` (frame size = roi size), with the camera's
/// exposure and gain and noise; each eye it sees in its state (states[index(eye)]). `noise_seed`
/// varies the noise between frames.
void render_rendered_camera(Frame& frame, const RenderedEyeParams& p, int camera,
                            const std::array<RenderedEyeState, kEyeCount>& states, const Rect& roi, std::uint64_t noise_seed);
/// The same with every eye in state `s`.
void render_rendered_eye(Frame& frame, const RenderedEyeParams& p, int camera, const RenderedEyeState& s, const Rect& roi,
                         std::uint64_t noise_seed);

/// What a camera of any rig would see of Le Grand's eyes looking at the display's center (Settings,
/// Rig's previews, PLUGINS-SPEC 8.9): the rig's camera, lights and eyes as a custom setup, no
/// noise, no movement.
RigPreviewImage rendered_rig_preview(const RigPreviewRequest& request);

/// The camera's region of interest, clipped to the sensor (at least 16 × 16).
Rect rendered_roi(const RenderedEyeParams& p, int camera);
/// The frame period: 1 / frame_rate, never shorter than the longest exposure.
double rendered_period(const RenderedEyeParams& p);

/// Rendered cameras: `cameras` of them (the rig's count, given to the factory; 0: two, one per eye). The rig's cameras (their places, lenses,
/// mirrors, sensors and what each sees) and its lights are handed to the source once, as a value, when it is opened (Start): it draws them, and
/// changing the rig while tracking moves what the engine believes and never what the cameras see. A source built from params alone (a tool, a
/// test) draws those params.
class RenderedEyeSource : public FrameSource {
 public:
  explicit RenderedEyeSource(RenderedEyeParams params = {}, int cameras = 0);

  [[nodiscard]] std::vector<CameraInfo> cameras() const override;
  [[nodiscard]] Capabilities capabilities() const override;
  /// What each simulated camera applies: its exposure and gain, the window it cut (the sensor limits it), and a
  /// note where it limited the window or the frame rate.
  [[nodiscard]] std::optional<CameraReport> report(int camera) const override;
  [[nodiscard]] std::array<EyeRegion, kEyeCount> eye_mapping() const override;
  /// Each camera's eyes; a camera that sees both gives each eye its half (within its ROI).
  [[nodiscard]] std::vector<EyeRegion> views() const override;

  void declare_settings(Settings& settings) override;
  [[nodiscard]] std::optional<NumberLimits> frame_rate_limits() const override;
  [[nodiscard]] std::optional<CameraControls> camera_controls(int camera) const override;
  /// Takes the rig's cameras and lights from the settings, as they are now (PLUGINS-SPEC 8.15); refuses a rig with more lights than it draws.
  void open() override;
  void start(Pacing pacing) override;
  void stop() override;
  /// In real time the rig's cameras are triggered together (RENDERED-EYE-SPEC 10.1): when the
  /// computer can't keep up they lose the same frames, so their frame sets stay complete.
  bool grab(int camera, Frame& frame) override;
  bool grab_full_frame(int camera, Frame& frame) override;
  /// The subject the targets are shown to: it looks at them, each eye from its own place (the eyes
  /// `ipd` apart).
  SimulatedSubject* subject() override { return &subject_; }

  /// The parameters, as the settings are now.
  [[nodiscard]] RenderedEyeParams params() const;
  /// An eye's state when the camera took a recent frame (the last 512 frames are kept).
  [[nodiscard]] std::optional<RenderedEyeState> state(int camera, Eye eye, std::uint64_t frame_number) const;
  /// The ground truth of a recent frame: eye `eye` as the camera saw it.
  [[nodiscard]] std::optional<RenderedEyeTruth> truth(int camera, Eye eye, std::uint64_t frame_number) const;
  /// The same for the camera's first eye.
  [[nodiscard]] std::optional<RenderedEyeState> state(int camera, std::uint64_t frame_number) const;
  [[nodiscard]] std::optional<RenderedEyeTruth> truth(int camera, std::uint64_t frame_number) const;

 private:
  /// Reads the settings into params_ when they changed (params_mutex_ held).
  void refresh_params() const;
  /// Gives params_ the rig the settings say now: the cameras' places, lenses, mirrors, sensors and what each sees, and the lights.
  void hand_rig();
  /// How many cameras: the rig's once handed, else the factory's (or the params').
  [[nodiscard]] int camera_count(const RenderedEyeParams& p) const;
  [[nodiscard]] std::array<RenderedEyeState, kEyeCount> states_at(double t, const RenderedEyeParams& p) const;

  /// A frame the rig takes, every camera at once: its number and its time since t0.
  struct RigFrame {
    std::uint64_t number = 0;
    double time = 0.0;
    /// The eyes then, computed by the first camera to render it, so every camera shows the same.
    std::optional<std::array<RenderedEyeState, kEyeCount>> states;
  };
  /// The next frame camera `camera` renders (RENDERED-EYE-SPEC 10.1): the rig's next frame after
  /// its last; or, if it is the first to need one, a new frame it decides for the rig. Waits, in
  /// real time, for the cameras still a frame behind. Nothing when stopping.
  std::optional<RigFrame> take_frame(int camera, const RenderedEyeParams& p);
  /// The eyes in the rig's frame `f` (the first camera to ask computes them).
  std::array<RenderedEyeState, kEyeCount> rig_states(const RigFrame& f, const RenderedEyeParams& p);

  mutable RenderedEyeParams params_;
  int cameras_ = 2;  ///< How many cameras, until a rig is handed: the factory's, else the params' (a rendered setup's).
  mutable std::mutex params_mutex_;
  mutable std::uint64_t seen_version_ = 0;
  mutable std::string population_key_;  // the subject's population and its edited copy, as last drawn
  Settings* settings_ = nullptr;
  std::atomic<double> t0_{0.0};
  // The rig's frames (rig_mutex_): the recent ones it took, oldest first; the last each camera
  // took, whether it is rendering it, and when it last returned one; the frames' times (anchored
  // where the period last changed).
  std::mutex rig_mutex_;
  std::condition_variable rig_changed_;
  std::deque<RigFrame> rig_frames_;
  std::array<std::optional<std::uint64_t>, kRenderedMaxCameras> taken_{};
  std::array<bool, kRenderedMaxCameras> rendering_{};
  std::array<double, kRenderedMaxCameras> returned_at_{};
  std::uint64_t anchor_k_ = 0;
  double anchor_t_ = 0.0;
  double period_ = 0.0;
  std::atomic<bool> stopping_{false};
  /// Who looks at the calibration's targets, and the frames' clock they are shown on.
  SimulatedSubject subject_;
  // Recent frames' states, for the truth.
  struct Kept {
    std::uint64_t frame_number;
    std::array<RenderedEyeState, kEyeCount> states;
    RenderedEyeParams params;
  };
  mutable std::mutex kept_mutex_;
  std::array<std::deque<Kept>, kRenderedMaxCameras> kept_;
};

}  // namespace oi
