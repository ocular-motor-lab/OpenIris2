// The rig (PLUGINS-SPEC 8.9): what the calibrations know about each camera, apart from the subject.
// Its lens, whether it sees the eye through a mirror, where its lights are, where it is relative to
// where an eye usually is, and what it's fixed to (the head or the world). The eye model fits where
// this subject's eye is, starting from there.
//
// Settings rig.camera<N>.*, declared with the source's cameras, and rig.eye_distance. They belong to
// the cameras, not to a profile: kept on this computer for each camera (rigs.json, by the source's
// camera_key()), started from what the source knows of its geometry (the rendered eyes, a headset),
// and copied into every recording and calibration file.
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

/// A light (an LED for the glints), where it is seen from the eye's center of rotation (from the
/// point between the eyes for a camera that sees both): as the camera's place is given.
struct RigLight {
  double azimuth = 0.0;    ///< deg, + to the subject's right.
  double elevation = 0.0;  ///< deg, + above.
  double distance = 40.0;  ///< mm.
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
  double k1 = 0.0, k2 = 0.0, p1 = 0.0, p2 = 0.0, k3 = 0.0;  ///< The lens's distortion, as OpenCV's.
  std::vector<RigLight> lights;

  /// The size of a pixel at the pupil (mm), the pupil 10.4 mm in front of the eye's center of
  /// rotation: what a pinhole of this focal length gives at the distance.
  [[nodiscard]] double mm_per_px() const;
  /// The focal length that gives `mm_per_px` at the pupil, the rest as it is (a source that knows
  /// its images' scale, not its lens).
  [[nodiscard]] double focal_length_for(double mm_per_px) const;

  friend bool operator==(const CameraRig&, const CameraRig&) = default;
};

inline bool operator==(const RigLight& a, const RigLight& b) {
  return a.azimuth == b.azimuth && a.elevation == b.elevation && a.distance == b.distance;
}

/// "rig.camera0.": the settings of camera `camera`.
[[nodiscard]] std::string camera_rig_prefix(int camera);
/// The distance between the eyes' centers (mm): where the eyes usually are, for a camera that sees both.
inline constexpr const char* kRigEyeDistance = "rig.eye_distance";

/// Declares camera `camera`'s settings (rig.camera<N>.*, again: the same), and rig.eye_distance.
void declare_camera_rig(Settings& settings, int camera);
/// Sets them all.
void set_camera_rig(Settings& settings, int camera, const CameraRig& rig, ChangeOrigin origin);
/// Camera `camera`'s rig as the settings say; the defaults where they aren't declared.
[[nodiscard]] CameraRig camera_rig(const SettingsSnapshot& settings, int camera);
/// rig.eye_distance, or 63 mm.
[[nodiscard]] double rig_eye_distance(const SettingsSnapshot& settings);

/// The lights as a setting's text, "az el distance; az el distance" (deg, deg, mm), and back
/// (false if it doesn't read).
[[nodiscard]] std::string lights_text(const std::vector<RigLight>& lights);
bool parse_lights(const std::string& text, std::vector<RigLight>& lights);

nlohmann::json to_json(const CameraRig& rig);
/// False if it isn't a camera's rig. Fields not given keep `rig`'s.
bool from_json(const nlohmann::json& j, CameraRig& rig);

/// Where each camera's rig is kept on this computer: rigs.json in preferences_folder(), {"cameras":
/// {camera_key: its rig}, "eye_distance": mm}. Empty if the system gives no home folder.
[[nodiscard]] std::filesystem::path rigs_file();
/// The rig kept for a camera (by its source's camera_key()); false if none is.
bool saved_camera_rig(const std::string& key, CameraRig& rig);
/// Keeps a camera's rig, or forgets it (`rig` null: the source's or the defaults again).
void save_camera_rig(const std::string& key, const CameraRig* rig);
/// The distance between the eyes kept on this computer, if any.
bool saved_eye_distance(double& mm);
void save_eye_distance(double mm);

/// The rig of every camera declared, as `oi/model/camera` keeps it: {"eye_distance": mm,
/// "cameras": [each camera's, in order]}. What recordings and calibration files copy.
[[nodiscard]] nlohmann::json rig_json(const SettingsSnapshot& settings);

}  // namespace oi
