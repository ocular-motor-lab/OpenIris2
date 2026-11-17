// The rig (PLUGINS-SPEC 8.9): what the calibrations know about the setup, apart from the subject.
// Each camera's lens, whether it sees the eye through a mirror, where it is relative to where an eye
// usually is, and what it's fixed to (the head or the world); and what the cameras share: the
// lights, and where the eyes usually are. The eye model fits where this subject's eye is, starting
// from there.
//
// Settings rig.camera<N>.*, declared with the source's cameras, and rig.eye_distance, rig.lights and
// rig.lights_fixed_to. They belong to the setup, not to a profile: kept on this computer (rigs.json:
// each camera by the source's camera_key(), the rest by its rig_key()), started from what the source
// knows of its geometry (the rendered eyes, a headset), and copied into every recording and
// calibration file.
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include <nlohmann/json_fwd.hpp>

namespace oi {

class Settings;
class SettingsSnapshot;
enum class ChangeOrigin : std::uint8_t;

/// A light (an LED for the glints): mm from the point between the eyes' centers of rotation, in the
/// head's frame (x forward, y to the subject's left, z up: SPEC 9.2).
struct RigLight {
  double x = 40.0;
  double y = 0.0;
  double z = 0.0;
  friend bool operator==(const RigLight&, const RigLight&) = default;
};

/// What the rig's cameras share: where the eyes usually are, and the lights.
struct RigShared {
  double eye_distance = 63.0;  ///< mm between the eyes' centers of rotation.
  bool lights_head_fixed = true;  ///< The lights move with the head (goggles), or stay with the world (a desk).
  std::vector<RigLight> lights;
  friend bool operator==(const RigShared&, const RigShared&) = default;
};

/// One camera of the rig. The defaults: a camera facing the eye at 50 mm through a mirror, an 8 mm
/// lens on 3.45 µm pixels (as the old OpenIris took an unknown camera).
struct CameraRig {
  bool head_fixed = true;  ///< Fixed to the head (goggles, a headset); false: to the world (a desk tracker, a webcam).
  bool mirror = true;      ///< Sees the eye through a mirror (a hot mirror), so the image is mirrored.
  /// mm from the eye's center of rotation to the camera, along the light's path (through a mirror:
  /// to the camera's image in it); for a camera that sees both eyes, from the point between them.
  double distance = 50.0;
  double azimuth = 0.0;     ///< deg: where the camera is, seen from the eye (through a mirror, its image); + to the subject's right.
  double elevation = 0.0;   ///< deg: + above (a camera below the eye, looking up, is negative).
  double roll = 0.0;        ///< deg: the image turned clockwise as displayed.
  double focal_length = 8.0;  ///< mm.
  double pixel_size = 3.45;   ///< µm: the sensor's pixel pitch (binned: the binned pixel's).
  double principal_x = 0.0;   ///< px: the principal point, from the sensor's center.
  double principal_y = 0.0;
  /// px: the sensor's whole size, so where its center is, and so where the camera points in its
  /// images (PLUGINS-SPEC 8.12). 0: not known (the eyes then stay where the rig says).
  int sensor_width = 0;
  int sensor_height = 0;
  double k1 = 0.0, k2 = 0.0, p1 = 0.0, p2 = 0.0, k3 = 0.0;  ///< The lens's distortion, as OpenCV's.

  /// The size of a pixel at the pupil (mm), the pupil 10.4 mm in front of the eye's center of
  /// rotation: what a pinhole of this focal length gives at the distance.
  [[nodiscard]] double mm_per_px() const;
  /// The focal length that gives `mm_per_px` at the pupil, the rest as it is (a source that knows
  /// its images' scale, not its lens).
  [[nodiscard]] double focal_length_for(double mm_per_px) const;

  friend bool operator==(const CameraRig&, const CameraRig&) = default;
};

/// "rig.camera0.": the settings of camera `camera`.
[[nodiscard]] std::string camera_rig_prefix(int camera);
/// The distance between the eyes' centers (mm): where the eyes usually are, for a camera that sees both.
inline constexpr const char* kRigEyeDistance = "rig.eye_distance";
/// The rig's lights, as text (lights_text()), and what they're fixed to ("head" or "world").
inline constexpr const char* kRigLights = "rig.lights";
inline constexpr const char* kRigLightsFixedTo = "rig.lights_fixed_to";

/// Declares camera `camera`'s settings (rig.camera<N>.*, again: the same), and the shared ones.
void declare_camera_rig(Settings& settings, int camera);
/// Declares the shared settings: rig.eye_distance, rig.lights, rig.lights_fixed_to.
void declare_rig_shared(Settings& settings);
/// Declares rig.eye_distance (again: the same) and returns its index, for a step that reads it.
[[nodiscard]] int declare_rig_eye_distance(Settings& settings);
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
/// rig.eye_distance, or 63 mm.
[[nodiscard]] double rig_eye_distance(const SettingsSnapshot& settings);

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

/// The whole rig, as `oi/model/camera` keeps it: {"eye_distance": mm, "lights": [...],
/// "lights_fixed_to", "cameras": [each camera's, in order]}.
[[nodiscard]] nlohmann::json rig_json(const SettingsSnapshot& settings);

}  // namespace oi
