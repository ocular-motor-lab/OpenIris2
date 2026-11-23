// The rig (PLUGINS-SPEC 8.9, 8.14): what the calibrations know about the setup, apart from the
// subject. Each camera's lens, whether it sees the eye through a mirror, its pose from the point
// between the eyes, and what it's fixed to (the head or the world); and the lights. Where the eyes
// are is the head model's (PLUGINS-SPEC 8.14), a typical head's until a calibration finds this
// subject's.
//
// Typed in as settings, rig.camera<N>.*, declared with the source's cameras, and rig.lights and
// rig.lights_fixed_to. They belong to the setup, not to a profile: kept on this computer (rigs.json:
// each camera by the source's camera_key(), the lights by its rig_key()), started from what the
// source knows of its geometry (the rendered eyes, a headset), and copied into every recording and
// calibration file. Steps never read them: they read the cameras' model (`oi/model/camera`), which
// the core makes from them, the source's step's output, a part per camera with the lights copied in.
#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include <nlohmann/json_fwd.hpp>

#include "openiris/geometry.hpp"
#include "openiris/output_types.hpp"  // Vec3

namespace oi {

class Settings;
class SettingsSnapshot;
enum class ChangeOrigin : std::uint8_t;
struct Model;
class Models;
class ModelIn;

/// A light (an LED for the glints): mm from the point between the eyes' centers of rotation, in the
/// head's frame (x forward, y to the subject's left, z up: SPEC 9.2).
struct RigLight {
  double x = 40.0;
  double y = 0.0;
  double z = 0.0;
  friend bool operator==(const RigLight&, const RigLight&) = default;
};

/// The screen's distance from the subject's eyes until one is set (rig.screen.distance), mm.
inline constexpr double kDefaultDisplayDistanceMm = 600.0;

/// What the cameras share, typed once: the lights (rig.lights, rig.lights_fixed_to) and the screen
/// the targets are shown on (rig.screen.*): the setup's, kept on this computer (PLUGINS-SPEC 8.14).
struct RigShared {
  bool lights_head_fixed = true;  ///< The lights move with the head (goggles), or stay with the world (a desk).
  std::vector<RigLight> lights;
  int screen_monitor = 0;              ///< The screen the targets are on: 0 a second screen if there is one; 1, 2… one.
  double screen_distance_mm = kDefaultDisplayDistanceMm;  ///< From the subject's eyes to it.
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
  bool mirror = true;      ///< Sees the eye through a mirror (a hot mirror), so the image is mirrored.
  /// Where it is (mm) in the rig's frame, the head's at rest (SPEC 9.2: x forward, y to the subject's
  /// left, z up), from the point between the eyes; through a mirror, the camera's image in it.
  double x = 50.0, y = 0.0, z = 0.0;
  /// Its orientation (deg): Fick angles with the subject's signs (SPEC 9.3), as the camera's own:
  /// where its axis points, yaw + to the subject's right and pitch + up (180, 0: facing the
  /// subject), then roll about its axis, + clockwise as the camera sees (its image turns the other
  /// way). Through a mirror, its image in the mirror's: the image is then mirrored too.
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
/// z forward): where it is, and how its yaw, pitch and roll turn it; its right before any mirror.
[[nodiscard]] Pose rig_from_camera(const CameraRig& rig);
/// The yaw, pitch and roll that give these axes (forward, and the image's right before any mirror).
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

/// "rig.camera0.": the settings of camera `camera`.
[[nodiscard]] std::string camera_rig_prefix(int camera);
/// The rig's lights, as text (lights_text()), and what they're fixed to ("head" or "world").
inline constexpr const char* kRigLights = "rig.lights";
inline constexpr const char* kRigLightsFixedTo = "rig.lights_fixed_to";
/// The screen the targets are shown on (the display model, PLUGINS-SPEC 8.2): which, how far from the
/// eyes, how wide (mm).
inline constexpr const char* kRigScreenMonitor = "rig.screen.monitor";
inline constexpr const char* kRigScreenDistance = "rig.screen.distance";
inline constexpr const char* kRigScreenWidth = "rig.screen.width";
/// One of what the cameras share (the lights, the screen): kept on this computer for the rig, as a
/// camera's are.
[[nodiscard]] bool rig_shared_path(const std::string& path);

/// Declares camera `camera`'s settings (rig.camera<N>.*, again: the same), and the shared ones.
void declare_camera_rig(Settings& settings, int camera);
/// Declares the shared settings: rig.lights, rig.lights_fixed_to.
void declare_rig_shared(Settings& settings);
void set_rig_shared(Settings& settings, const RigShared& shared, ChangeOrigin origin);
/// Those settings' values for `shared`, {path: value}.
[[nodiscard]] nlohmann::json rig_shared_values(const RigShared& shared);
/// As the settings say; the defaults where they aren't declared.
[[nodiscard]] RigShared rig_shared(const SettingsSnapshot& settings);
/// Sets them all.
void set_camera_rig(Settings& settings, int camera, const CameraRig& rig, ChangeOrigin origin);
/// Camera `camera`'s rig settings' values for `rig`, {path: value}.
[[nodiscard]] nlohmann::json camera_rig_values(int camera, const CameraRig& rig);
/// Camera `camera`'s rig as the settings say; the defaults where they aren't declared.
[[nodiscard]] CameraRig camera_rig(const SettingsSnapshot& settings, int camera);

/// The lights as a setting's text, "x y z; x y z" (mm, the head's frame from the point between the
/// eyes), and back (false if it doesn't read).
[[nodiscard]] std::string lights_text(const std::vector<RigLight>& lights);
bool parse_lights(const std::string& text, std::vector<RigLight>& lights);

nlohmann::json to_json(const CameraRig& rig);
/// False if it isn't a camera's rig. Fields not given keep `rig`'s.
bool from_json(const nlohmann::json& j, CameraRig& rig);
nlohmann::json to_json(const RigShared& shared);
bool from_json(const nlohmann::json& j, RigShared& shared);

/// Where the rig is kept on this computer: rigs.json in preferences_folder(), {"cameras":
/// {camera_key: its rig}, "rigs": {rig_key: what its cameras share}}. Empty if the system gives no
/// home folder.
[[nodiscard]] std::filesystem::path rigs_file();
/// The rig kept for a camera (by its source's camera_key()); false if none is.
bool saved_camera_rig(const std::string& key, CameraRig& rig);
/// Keeps a camera's rig, or forgets it (`rig` null: the source's or the defaults again).
void save_camera_rig(const std::string& key, const CameraRig* rig);
/// What a rig's cameras share, kept by the source's rig_key(); false if nothing is.
bool saved_rig_shared(const std::string& key, RigShared& shared);
void save_rig_shared(const std::string& key, const RigShared* shared);

/// The cameras' model (`oi/model/camera`, PLUGINS-SPEC 8.14) as a step reads it: each camera's part,
/// in the source's order, with the rig's lights in each.
struct Rig {
  std::vector<CameraRig> cameras;
  /// Camera `camera`'s part; the defaults (CameraRig{}, no lights) for one it doesn't have.
  [[nodiscard]] const CameraRig& camera(int camera) const;
};

/// The cameras' model, as the core makes it from the rig's settings (the source's step's output,
/// PLUGINS-SPEC 8.14): {"cameras": [each camera's own settings, with the lights]}. `source`: where
/// the rig came from ("typed in", "the source's", "defaults", "the file's").
[[nodiscard]] Model camera_model(const SettingsSnapshot& settings, std::string source);
/// Its values decoded.
[[nodiscard]] Rig rig_from_values(const nlohmann::json& values);
/// The cameras' model a step reads through its input `in`: decoded once each time it changes, and
/// shared by every reader. An empty rig (every camera the defaults) when none is in effect.
[[nodiscard]] std::shared_ptr<const Rig> rig_of(const Models& models, const ModelIn& in);

}  // namespace oi
