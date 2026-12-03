// The rig (PLUGINS-SPEC 8.9, 8.14): what the calibrations know about the setup, apart from the
// subject. Each camera's lens, whether it sees the eye through a mirror, its pose from the point
// between the eyes, and what it's fixed to (the head or the world); and the lights. Where the eyes
// are is the head model's (PLUGINS-SPEC 8.14), a typical head's until a calibration finds this
// subject's.
//
// Typed in as settings: rig.cameras, how many cameras there are (PLUGINS-SPEC 8.15), rig.camera<N>.*,
// all kMaxCameras of them declared, and rig.lights and rig.lights_fixed_to. They belong to the setup
// and are saved with the profile (the PI, 2026-11-23: "calibrate once and keep with the profile"),
// started from what the source knows of its geometry (the rendered eyes, a headset) where the
// profile gives none, and copied into every recording and calibration record's runs. Steps read them through the settings' snapshot (`SettingsSnapshot::rig()`):
// the rig decoded from the rig.* settings whenever one changes, a part per camera with the lights
// copied in, so what a step reads is what the settings say, and nothing else keeps it in step.
#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json_fwd.hpp>

#include "openiris/geometry.hpp"
#include "openiris/output_types.hpp"  // Vec3

namespace oi {

class Settings;
class SettingsSnapshot;
enum class ChangeOrigin : std::uint8_t;

/// A light's beam, the half-intensity half-angle (deg) a new light has: 37, a cos^3 falloff about the axis.
inline constexpr double kDefaultLightBeamDeg = 37.0;

/// A light (an LED for the glints): mm from the point between the eyes' centers of rotation, in the
/// head's frame (x forward, y to the subject's right, z down: SPEC 9.2), and where it points, as a camera does: its axis in
/// Fick angles with the subject's signs (SPEC 9.3: yaw + to the subject's right, pitch + up, 180 and 0 facing the subject),
/// and its beam, the angle about that axis at which its intensity is half (deg, 1 to 89): a light reaches an eye by
/// its intensity at the angle between its axis and the eye, cos^n with half at the beam, and not at all behind it.
struct RigLight {
  double x = 40.0;
  double y = 0.0;
  double z = 0.0;
  double yaw = 180.0;
  double pitch = 0.0;
  double beam = kDefaultLightBeamDeg;
  friend bool operator==(const RigLight&, const RigLight&) = default;
};

/// The light's axis in the rig's frame, a unit vector (a camera's forward for the same yaw and pitch).
[[nodiscard]] Vec3 light_axis(const RigLight& light);

/// Where the interface points something without typing angles (a light's or a camera's aim): the pupil of the typical head's left eye, of its right eye, or the point
/// between them, the eyes looking straight ahead as camera_facing() aims at them, never this subject's measured eyes. It is how the interface fills in yaw and pitch:
/// what is stored is the angles.
enum class AimAt : std::uint8_t { LeftEye, RightEye, Between };
/// A direction as a camera's yaw and pitch (deg; SPEC 9.3).
struct AimAngles {
  double yaw = 180.0;
  double pitch = 0.0;
};
/// The typical head's place for a target (the rig's frame).
[[nodiscard]] Vec3 aim_place(AimAt target);
/// The yaw and pitch that point from `from` toward `at` (180 and 0 if they coincide).
[[nodiscard]] AimAngles aim_angles(const Vec3& from, const Vec3& at);
/// The nearer of the two eyes' usual places, from `from`.
[[nodiscard]] AimAt nearer_eye(const Vec3& from);
/// The target a direction from `from` points at, within `tolerance_deg` (so angles written rounded still read as it); none for any other: a custom angle.
[[nodiscard]] std::optional<AimAt> aim_target_of(const Vec3& from, double yaw, double pitch, double tolerance_deg = 0.25);

/// The light's angle to an eye `at` (the rig's frame), deg: between its axis and the direction from the light to `at`. 180 when they coincide.
[[nodiscard]] double light_angle_to(const RigLight& light, const Vec3& at);
/// The lights that reach eye `eye` (0 left, 1 right): those whose beam holds the eye where the rig expects it, the center of the typical head's eye
/// (usual_eye_places, EyeView::place: what a light is aimed at in a rig made by hand or by a generator, within a few degrees of the pupil's): the angle between the
/// light's axis and the eye is within the beam, the angle where the intensity is half. Their indices in `lights`, in order. A light beyond its beam still lights the eye dimly (cos^n has no edge), but this
/// says which lights it is made for: the glints of an eye are the ones that reach it (PLUGINS-SPEC 8.5.3, oi/glints).
[[nodiscard]] std::vector<int> lights_reaching(const std::vector<RigLight>& lights, int eye);
/// The lights that reach eye `eye` themselves (lights_reaching, in the lights' order), for what takes a list of lights and does not number them: the eye model's fit and the
/// calibrations predict an eye's glints from these only, the set the glint step looks for and the recording has columns for (D531).
[[nodiscard]] std::vector<RigLight> reaching_lights(const std::vector<RigLight>& lights, int eye);

/// The light at (x, y, z) aimed at `target` (the rig's frame), with `beam`.
[[nodiscard]] RigLight light_aimed_at(double x, double y, double z, const Vec3& target, double beam = kDefaultLightBeamDeg);
/// A light at (x, y, z) aimed at the nearer of the eyes' usual places, with the default beam: what a light added by hand starts as.
[[nodiscard]] RigLight light_aimed_at_nearest_eye(double x, double y, double z);

/// How far in front of an eye's center of rotation the tip of its cornea is on the typical eye (the default eye's `apex_mm()`, 13.5 mm). The rig's
/// distances are stored from the eyes' centers of rotation, what the head's frame and the math are built on, and shown from the cornea's tip, what
/// can be measured when a subject is placed (`ParamDesc::shown_offset`). The typical eye's, not this subject's: the rig is the same for every subject.
[[nodiscard]] double typical_cornea_tip_mm();

/// The screen's distance from the eyes' centers until one is set (rig.screen.distance), mm: 600 mm from the typical cornea's tip (a test holds it).
inline constexpr double kDefaultDisplayDistanceMm = 613.5;

/// What the cameras share, typed once: the lights (rig.lights, rig.lights_fixed_to) and the screen
/// the targets are shown on (rig.screen.*): the setup's, with the profile (PLUGINS-SPEC 8.14).
/// How far the head may be from where the rig puts it (PLUGINS-SPEC 8.5.3): the width of the eye model's prior on
/// each of the head's dimensions, a standard deviation about 0 (a deviation from where the head step puts the head).
/// A width of 0 holds a dimension: by default the depth, yaw and pitch, which the images can't tell; the head's
/// left, up and roll are fitted. The setup's: a chin rest holds the head to a couple of mm, a headset to ten.
struct HeadTolerance {
  double x = 10.0, y = 10.0, z = 10.0;         ///< mm: forward (the depth), left, up.
  double yaw = 0.0, pitch = 0.0, roll = 5.0;   ///< deg.
  friend bool operator==(const HeadTolerance&, const HeadTolerance&) = default;
};

struct RigShared {
  HeadTolerance head_tolerance;
  bool lights_head_fixed = true;  ///< The lights move with the head (goggles), or stay with the world (a desk).
  std::vector<RigLight> lights;
  int screen_monitor = 0;              ///< The screen the targets are on: 0 a second screen if there is one; 1, 2… one.
  double screen_distance_mm = kDefaultDisplayDistanceMm;  ///< From the eyes' centers of rotation to it (shown from the cornea's tip).
  double screen_width_mm = 0.0;        ///< Its visible width; 0: as the screen reports it.
  friend bool operator==(const RigShared&, const RigShared&) = default;
};

/// How a camera's lens and pose are known (PLUGINS-SPEC 8.14 (d)): typed in (or a source's exact
/// numbers), by the iris, with the printed dot grid (board), or not at all: then there's no cameras'
/// model, and nothing that needs it can run.
enum class CameraKnown : std::uint8_t { None, Typed, Iris, Board };
[[nodiscard]] const char* to_string(CameraKnown known);
/// "none", "typed", "iris", "board"; false for anything else.
bool parse_camera_known(const std::string& text, CameraKnown& out);
/// A camera's measured number (its pose, its lens, its distortion: rig.camera<N>.x … .p2), the camera
/// in `camera`: a person typing one types the camera in (PLUGINS-SPEC 8.14 (d)). Not the mirror or
/// what it's fixed to (stated, never measured), nor how it's known.
bool camera_measure_path(const std::string& path, int& camera);

/// One camera of the rig (PLUGINS-SPEC 8.14): its pose in the rig's frame and its lens. The
/// defaults: a camera 50 mm in front of the point between the eyes facing it, through a mirror, the
/// focal length of an 8 mm lens on 3.45 µm pixels (as the old OpenIris took an unknown camera), not
/// calibrated; camera_facing() puts it in front of an eye.
struct CameraRig {
  bool head_fixed = true;  ///< Fixed to the head (goggles, a headset); false: to the world (a desk tracker, a webcam).
  bool mirror = true;      ///< Sees the eye through a mirror (a hot mirror), so its images arrive flipped left to right: they are flipped back with the rotation, in one pass.
  /// deg, 0, 90, 180 or 270: how the camera is mounted (upside down, on its side). Its frames are turned clockwise
  /// by this much (then flipped left to right when `mirror`) before anything sees them: the views, the steps, the recordings.
  /// Every other number of the camera (pose, roll, lens, sensor size) describes the image as corrected, the camera as if it saw the eye directly. `roll` is the small turn a calibration
  /// finds; it never turns the image.
  int rotation = 0;
  /// Where it is (mm) in the rig's frame, the head's at rest (SPEC 9.2: x forward, y to the subject's
  /// right, z down), from the point between the eyes (behind a mirror, as if it saw the eye directly).
  double x = 50.0, y = 0.0, z = 0.0;
  /// Its orientation (deg): Fick angles with the subject's signs (SPEC 9.3), as the camera's own:
  /// where its axis points, yaw + to the subject's right and pitch + up (180, 0: facing the
  /// subject), then roll about its axis, + clockwise as the camera sees (its image turns the other
  /// way).
  double yaw = 180.0, pitch = 0.0, roll = 0.0;
  /// px: the lens's focal length in pixels, what the model uses (a focal length in mm over the
  /// pixel's pitch; a calibration measures it in pixels).
  double focal_px = 8.0 / 3.45e-3;
  double principal_x = 0.0;   ///< px: the principal point, from the sensor's center.
  double principal_y = 0.0;
  /// px: the sensor's whole size, so where its center is, and so where the camera points in its
  /// images (PLUGINS-SPEC 8.12). 0: not known (the eyes then stay where the rig says).
  int sensor_width = 0;
  int sensor_height = 0;
  double k1 = 0.0, k2 = 0.0, p1 = 0.0, p2 = 0.0, k3 = 0.0;  ///< The lens's distortion, as OpenCV's.
  CameraKnown calibration = CameraKnown::None;  ///< How the rest is known.
  /// The rig's lights, as the camera's part of the cameras' model holds them (PLUGINS-SPEC 8.14,
  /// decision 2): typed once, copied into every camera's part. Not the camera's own settings
  /// (camera_rig()), nor kept with it in rigs.json.
  std::vector<RigLight> lights;
  bool lights_head_fixed = true;  ///< They move with the head (goggles), or stay with the world (a desk).

  /// The size of a pixel (mm) at `depth` mm in front of the camera: what a pinhole of this focal
  /// length gives there. At an eye's pupil: the eye's center's distance less its pupil's (EyeShape).
  [[nodiscard]] double mm_per_px(double depth) const;
  /// The focal length (px) that gives `mm_per_px` at `depth` mm in front of the camera (a source
  /// that knows its images' scale).
  [[nodiscard]] static double focal_px_for(double mm_per_px, double depth);

  friend bool operator==(const CameraRig&, const CameraRig&) = default;
};

/// The camera body's pose in the rig's frame (rig_from_camera, the camera's frame x right, y down,
/// z forward): where it is, and how its yaw, pitch and roll turn it; its right is its image's.
[[nodiscard]] Pose rig_from_camera(const CameraRig& rig);
/// The yaw, pitch and roll that give these axes (forward, and the image's right).
void set_camera_orientation(CameraRig& rig, const Vec3& forward, const Vec3& right);
/// `rig` placed `distance` mm from an eye's center of rotation at `eye` (the rig's frame), in the
/// direction (`azimuth`, `elevation`) seen from it (Fick, deg, + to the subject's right and up),
/// its axis on that eye's pupil looking straight ahead (the default eye model's, EyeShape), its roll
/// kept: a camera facing an eye. A camera that sees both eyes faces the point between them (`eye`
/// 0, 0, 0).
[[nodiscard]] CameraRig camera_facing(CameraRig rig, const Vec3& eye, double distance, double azimuth = 0.0,
                                      double elevation = 0.0);
/// The rig's defaults for a camera that sees eye `eye` (0 left, 1 right; −1: both, or neither): facing
/// where a typical head's eye is (or the point between them), 50 mm away.
[[nodiscard]] CameraRig default_camera_rig(int eye);
/// The same with the lens that makes a pixel `mm_per_px` at its eye's pupil (the default eye
/// model's): a source that knows its images' scale, not its lens.
[[nodiscard]] CameraRig default_camera_rig(int eye, double mm_per_px);

/// How many cameras the rig has (PLUGINS-SPEC 8.15): the profile's, 1 to kMaxCameras (frameset.hpp), changed while idle. The cameras'
/// settings, rig.camera0 to rig.camera7, are always all declared: this says how many count, so no profile depends on the order its keys are read in.
inline constexpr const char* kRigCameras = "rig.cameras";
/// "rig.camera0.": the settings of camera `camera`.
[[nodiscard]] std::string camera_rig_prefix(int camera);
/// Whether `path` is one camera's setting, "rig.camera" and its number then a dot; not rig.cameras, which starts the same.
[[nodiscard]] bool is_camera_rig_path(const std::string& path);
/// "rig.camera0.sees": what camera `camera` sees (UI-SPEC 5.2): "left eye", "right eye", "both eyes",
/// "face"… A choice the source's cameras give (Tracker), not one of the camera's measured numbers.
[[nodiscard]] std::string camera_sees_path(int camera);
/// Whether `path` is one camera's `sees`.
[[nodiscard]] bool is_camera_sees_path(const std::string& path);
/// How many lights the rig has (PLUGINS-SPEC 8.15 as the cameras'): 0 to kMaxLights. The lights' settings, rig.light1 to rig.light32, are always all declared
/// (like the cameras'): this says how many count. Numbered from 1, as the glints' columns are, and never renumbered: one added is the last, and the last is the
/// one removed. And what they're fixed to ("head" or "world").
inline constexpr const char* kRigLights = "rig.lights";
/// "rig.light1.": the settings of light `light` (from 1): x, y, z, yaw, pitch, beam.
[[nodiscard]] std::string light_rig_prefix(int light);
/// Whether `path` is one light's setting, "rig.light" and its number then a dot; not rig.lights, which starts the same.
[[nodiscard]] bool is_light_rig_path(const std::string& path);
inline constexpr const char* kRigLightsFixedTo = "rig.lights_fixed_to";
/// The screen the targets are shown on (the display model, PLUGINS-SPEC 8.2): which, how far from the
/// eyes, how wide (mm).
inline constexpr const char* kRigScreenMonitor = "rig.screen.monitor";
inline constexpr const char* kRigScreenDistance = "rig.screen.distance";
inline constexpr const char* kRigScreenWidth = "rig.screen.width";
inline constexpr const char* kRigHeadTolerance = "rig.head_tolerance.";  // + x, y, z, yaw, pitch, roll
/// One of what the cameras share (the lights, the screen), as a camera's own are its rig.cameraN.*.
[[nodiscard]] bool rig_shared_path(const std::string& path);

/// Declares camera `camera`'s settings (rig.camera<N>.*, again: the same), and the shared ones.
void declare_camera_rig(Settings& settings, int camera);
/// Declares rig.cameras and the settings of all kMaxCameras cameras (and the shared ones).
void declare_rig_cameras(Settings& settings);
/// Declares the shared settings: rig.lights and the settings of all kMaxLights lights, rig.lights_fixed_to, the screen and the head's tolerance.
void declare_rig_lights(Settings& settings);
void declare_rig_shared(Settings& settings);
/// What was refused, as Settings::load_json says it (the lights can't change while tracking: Live::Idle).
std::vector<std::string> set_rig_shared(Settings& settings, const RigShared& shared, ChangeOrigin origin);
/// The lights' settings for `lights`: rig.lights and every light's, {path: value} (the declared defaults for the lights beyond them, so they replace what was).
[[nodiscard]] nlohmann::json rig_lights_values(const std::vector<RigLight>& lights);
/// Those settings' values for `shared`, {path: value}.
[[nodiscard]] nlohmann::json rig_shared_values(const RigShared& shared);
/// The lights as settings given as JSON ({path: value}, a recording's) say: rig.lights of them, the declared defaults for what is missing.
[[nodiscard]] std::vector<RigLight> rig_lights(const nlohmann::json& settings);
/// As the settings say; the defaults where they aren't declared.
[[nodiscard]] RigShared rig_shared(const SettingsSnapshot& settings);
/// Sets them all.
void set_camera_rig(Settings& settings, int camera, const CameraRig& rig, ChangeOrigin origin);
/// Camera `camera`'s rig settings' values for `rig`, {path: value}.
[[nodiscard]] nlohmann::json camera_rig_values(int camera, const CameraRig& rig);
/// Camera `camera`'s rig as the settings say; the defaults where they aren't declared.
[[nodiscard]] CameraRig camera_rig(const SettingsSnapshot& settings, int camera);

nlohmann::json to_json(const CameraRig& rig);
/// False if it isn't a camera's rig. Fields not given keep `rig`'s.
bool from_json(const nlohmann::json& j, CameraRig& rig);
nlohmann::json to_json(const RigShared& shared);
bool from_json(const nlohmann::json& j, RigShared& shared);

/// The rig as a step reads it (PLUGINS-SPEC 8.14): each camera's part, in the source's order, with the
/// rig's lights in each, and what the cameras share (the lights, the screen).
struct Rig {
  std::vector<CameraRig> cameras;
  RigShared shared;
  /// Camera `camera`'s part; the defaults (CameraRig{}, no lights) for one it doesn't have.
  [[nodiscard]] const CameraRig& camera(int camera) const;
  /// Whether each of the first `count` cameras says how it's known (CameraKnown), at least one:
  /// then what a calibration reads of the cameras is there (PLUGINS-SPEC 8.14 (d)).
  [[nodiscard]] bool known(int count) const;
};

/// The rig the settings say: the first rig.cameras cameras, each as camera_rig() has it with the lights, and what they share.
/// The settings' snapshot holds it (SettingsSnapshot::rig).
[[nodiscard]] std::shared_ptr<const Rig> make_rig(const SettingsSnapshot& settings);

}  // namespace oi
