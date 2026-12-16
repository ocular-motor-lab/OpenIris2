#include "openiris/rig.hpp"

#include <cctype>
#include <cstdlib>
#include <string_view>
#include <algorithm>
#include <cmath>
#include <mutex>
#include <sstream>

#include <nlohmann/json.hpp>

#include "openiris/calibration.hpp"
#include "openiris/euler.hpp"
#include "openiris/eye_model.hpp"
#include "openiris/eye_places.hpp"
#include "openiris/frameset.hpp"
#include "openiris/output_store.hpp"
#include "openiris/outputs.hpp"
#include "openiris/settings.hpp"

namespace oi {

using Json = nlohmann::json;

namespace {

double number(const SettingsSnapshot& s, const std::string& path, double def) {
  const int i = s.index_of(path);
  if (i < 0) return def;
  const Value& v = s.value(i);
  if (const auto* d = std::get_if<double>(&v)) return *d;
  if (const auto* n = std::get_if<std::int64_t>(&v)) return static_cast<double>(*n);
  return def;
}

}  // namespace

const char* to_string(CameraKnown known) {
  switch (known) {
    case CameraKnown::Typed: return "typed";
    case CameraKnown::Iris: return "iris";
    case CameraKnown::Board: return "board";
    case CameraKnown::None: break;
  }
  return "none";
}

bool parse_camera_known(const std::string& text, CameraKnown& out) {
  for (const CameraKnown k : {CameraKnown::None, CameraKnown::Typed, CameraKnown::Iris, CameraKnown::Board}) {
    if (text == to_string(k)) {
      out = k;
      return true;
    }
  }
  return false;
}

bool camera_measure_path(const std::string& path, int& camera) {
  constexpr std::string_view kCam = "rig.camera";
  if (path.rfind(kCam, 0) != 0) return false;
  const std::size_t dot = path.find('.', kCam.size());
  if (dot == std::string::npos || dot == kCam.size()) return false;
  const std::string what = path.substr(dot + 1);
  for (const char* m : {"x", "y", "z", "yaw", "pitch", "roll", "focal_px", "principal_x", "principal_y", "sensor_width",
                        "sensor_height", "k1", "k2", "k3", "p1", "p2"}) {
    if (what == m) {
      camera = std::atoi(path.c_str() + kCam.size());
      return true;
    }
  }
  return false;
}

double CameraRig::mm_per_px(double depth) const {
  if (!(focal_px > 0) || !(depth > 0)) return 0.0;
  return depth / focal_px;
}

double CameraRig::focal_px_for(double mm, double depth) { return mm > 0 && depth > 0 ? depth / mm : 0.0; }

namespace {
/// The level right (horizontal, its axis × up) and down of a camera looking along `f`.
void level_axes(const Vec3& f, Vec3& right0, Vec3& down0) {
  double rx = -f.y, ry = f.x;  // f × up, up being -z
  const double rn = std::sqrt(rx * rx + ry * ry);
  if (rn < 1e-9) {  // straight up or down: the subject's left as its right
    rx = 0.0;
    ry = -1.0;
  } else {
    rx /= rn;
    ry /= rn;
  }
  right0 = {.x = rx, .y = ry, .z = 0.0};
  down0 = {.x = f.y * 0.0 - f.z * ry, .y = f.z * rx - f.x * 0.0, .z = f.x * ry - f.y * rx};  // f × right0
}
}  // namespace

Pose rig_from_camera(const CameraRig& rig) {
  const Vec3 forward = direction_of_angles(rig.yaw, rig.pitch);  // yaw + to the subject's right (+y), pitch + up (-z)
  Vec3 r0, d0;
  level_axes(forward, r0, d0);
  // Roll, clockwise as the camera sees: its right turns toward its down.
  const double cr = std::cos(rig.roll * kRadPerDeg), sr = std::sin(rig.roll * kRadPerDeg);
  const Vec3 right = cr * r0 + sr * d0, down = cr * d0 - sr * r0;
  return {.rotation = quaternion_from_axes(right, down, forward), .translation = {.x = rig.x, .y = rig.y, .z = rig.z}};
}

void set_camera_orientation(CameraRig& rig, const Vec3& forward, const Vec3& right) {
  const double n = std::sqrt(forward.x * forward.x + forward.y * forward.y + forward.z * forward.z);
  if (!(n > 0)) return;
  const Vec3 f{.x = forward.x / n, .y = forward.y / n, .z = forward.z / n};
  angles_of_direction(f, rig.yaw, rig.pitch);
  Vec3 r0, d0;
  level_axes(f, r0, d0);
  const double along = right.x * r0.x + right.y * r0.y + right.z * r0.z;
  const double down = right.x * d0.x + right.y * d0.y + right.z * d0.z;
  rig.roll = std::atan2(down, along) / kRadPerDeg;
}

CameraRig camera_facing(CameraRig rig, const Vec3& eye, double distance, double azimuth, double elevation) {
  // Seen from the eye, toward the camera: Fick, + to the subject's right (+y) and above the eye (-z).
  const Vec3 toward = direction_of_angles(azimuth, elevation);
  rig.x = eye.x + distance * toward.x;
  rig.y = eye.y + distance * toward.y;
  rig.z = eye.z + distance * toward.z;
  // Its axis on that eye's pupil, looking straight ahead.
  const AimAngles aim = aim_angles({.x = rig.x, .y = rig.y, .z = rig.z}, {.x = eye.x + EyeShape{}.pupil_distance_mm, .y = eye.y, .z = eye.z});
  rig.yaw = aim.yaw;
  rig.pitch = aim.pitch;
  return rig;
}

namespace {
constexpr double kDefaultDistanceMm = 50.0;  // a default camera from its eye's center
}  // namespace

CameraRig default_camera_rig(int eye) {
  const double side = eye == 0 ? -0.5 : eye == 1 ? 0.5 : 0.0;  // the left eye to -y, the right eye to +y
  return camera_facing(CameraRig{}, Vec3{.x = 0.0, .y = side * kTypicalEyeDistanceMm, .z = 0.0}, kDefaultDistanceMm);
}

CameraRig default_camera_rig(int eye, double mm_per_px) {
  CameraRig r = default_camera_rig(eye);
  r.focal_px = CameraRig::focal_px_for(mm_per_px, kDefaultDistanceMm - EyeShape{}.pupil_distance_mm);
  return r;
}

std::string camera_rig_prefix(int camera) { return "rig.camera" + std::to_string(camera) + "."; }
bool is_camera_rig_path(const std::string& path) {
  constexpr std::size_t kPrefix = 10;  // "rig.camera"
  return path.rfind("rig.camera", 0) == 0 && path.size() > kPrefix && std::isdigit(static_cast<unsigned char>(path[kPrefix]));
}
std::string light_rig_prefix(int light) { return "rig.light" + std::to_string(light) + "."; }
bool is_light_rig_path(const std::string& path) {
  constexpr std::size_t kPrefix = 9;  // "rig.light"
  return path.rfind("rig.light", 0) == 0 && path.size() > kPrefix && std::isdigit(static_cast<unsigned char>(path[kPrefix]));
}
std::string camera_sees_path(int camera) { return camera_rig_prefix(camera) + "sees"; }
bool is_camera_sees_path(const std::string& path) {
  return path.rfind("rig.camera", 0) == 0 && path.size() > 5 && path.compare(path.size() - 5, 5, ".sees") == 0;
}

namespace {
/// The rig changes while tracking (the Cameras stage calibrates a camera then, PLUGINS-SPEC 8.14 (d)),
/// and never while recording: a recording's cameras are the ones it started with (PLUGINS-SPEC 8.7,
/// decision 2).
constexpr Live kRigLive = Live::Tracking;

/// A distance of the rig along x, kept from the eyes' centers of rotation and shown from the typical cornea's tip (D527, `ParamDesc::shown_offset`).
int declare_from_the_tip(Settings& s, std::string path, double def, double min, double max, std::string help) {
  ParamDesc d;
  d.path = std::move(path);
  d.type = ParamType::Double;
  d.default_value = def;
  d.min = min;
  d.max = max;
  d.units = "mm";
  d.help = std::move(help);
  d.live = kRigLive;
  d.shown_offset = typical_cornea_tip_mm();
  return s.declare(std::move(d));
}
}  // namespace

double typical_cornea_tip_mm() { return EyeShape{}.apex_mm(); }

namespace {
/// What is placed in the rig (a camera, a light) is declared alike (UI-SPEC 13.3): a Place group over `prefix`x, y and z, an Angles group over its yaw and pitch (and
/// roll, if `angles` has it), and the place's `aim`: the angles' group, which the interface gives an Aim row.
void declare_placed(Settings& s, const std::string& prefix, const std::string& what, const std::string& note, const std::vector<std::string>& angles) {
  GroupDesc place;
  place.path = prefix + "place";
  place.kind = GroupKind::Place;
  place.label = "Place";
  place.help = "Where " + what + " is, from the point between the tips of the typical eyes' corneas (" + note + "): forward, to the subject's right and down.";
  place.parts = {{"x", prefix + "x"}, {"y", prefix + "y"}, {"z", prefix + "z"}};
  place.aim = prefix + "angles";
  s.declare_group(std::move(place));
  GroupDesc turn;
  turn.path = prefix + "angles";
  turn.kind = GroupKind::Angles;
  turn.label = "Angles";
  turn.help = "Where " + what + " points, as Euler angles (Fick, SPEC 9.3): yaw about the vertical, + to the subject's right, 180 facing the subject; pitch + up"
              + (angles.size() > 2 ? "; roll about its own axis" : "") + ".";
  for (const auto& a : angles) turn.parts.emplace_back(a, prefix + a);
  s.declare_group(std::move(turn));
}
}  // namespace

void declare_camera_rig(Settings& s, int camera) {
  const std::string p = camera_rig_prefix(camera);
  const CameraRig d;
  // The cameras' model follows a change at once, as its readers decode it again when it changes.
  s.declare_choice(p + "fixed_to", "head", {"head", "world"},
                   "What the camera is fixed to: the head (goggles, a headset: it sees the eye in the head) or the "
                   "world (a desk tracker, a webcam: the head's pose takes what it sees to the head).", kRigLive);
  {
    Settings::WithImage with_image;  // the mounting shows with the camera's image (the Cameras tab)
    s.declare_bool(p + "mirror", d.mirror,
                   "The camera sees the eye through a mirror (a hot mirror), so its images arrive flipped left to right: they are flipped "
                   "back, with the rotation, before anything sees them, so every view, step and recording has the eye as a camera facing it "
                   "would see it (the pupil moves left in the image when the eye turns to the subject's right). The pose and the lens below "
                   "describe that image. While tracking, the steps are made again for it and what was fitted is forgotten.", kRigLive,
                   {"directly", "via mirror"});
    Settings::AsTurns as_turns("with up pointing");  // buttons side by side, each an up arrow turned by it
    s.declare_choice(p + "rotation", "0", {"0", "90", "180", "270"},
                     "How the camera is mounted: its images are turned clockwise by this many degrees (upside down: 180; on "
                     "its side: 90 or 270) before anything sees them, so every view, step and recording has the eye upright. "
                     "The pose and the lens below describe the image as turned. While tracking, the steps are made again for it and what was fitted is forgotten.",
                     kRigLive);
  }
  declare_from_the_tip(s, p + "x", d.x, -3000, 3000,
                       "Where the camera is: forward (x +) of the point between the tips of the typical eyes' corneas, the head at rest (behind a mirror, "
                       "as if it saw the eye directly). Kept from the eyes' centers (13.5 mm more). Where an eye is is the head model's: a typical head's "
                       "(63 mm apart) until a calibration finds this subject's.");
  s.declare_double(p + "y", d.y, -3000, 3000, "mm", "Where the camera is: to the subject's right (y +) of the middle between the eyes; to its left, negative.", kRigLive);
  s.declare_double(p + "z", d.z, -3000, 3000, "mm", "Where the camera is: below (z +) the point between the eyes; above it, negative (the axes are x forward, y right, z down).", kRigLive);
  // The camera's pose in the world frame (x forward, y right, z down), its orientation as Fick angles about z, then y, then x, of the camera's
  // own axes (x its axis, y its image's right, z its image's down): one pose, so one description for the three (SPEC 9.3).
  s.declare_double(p + "yaw", d.yaw, -180, 180, "deg",
                   "The camera's orientation in the world, as Euler angles (Fick, SPEC 9.3): yaw, about the vertical (z), positive to the "
                   "subject's right; 180 faces the subject. With pitch and roll.", kRigLive);
  s.declare_double(p + "pitch", d.pitch, -90, 90, "deg",
                   "The camera's orientation in the world, as Euler angles: pitch, about the subject's right (y), positive up (a camera below the "
                   "eye, looking up at it, is positive). With yaw and roll.", kRigLive);
  s.declare_double(p + "roll", d.roll, -180, 180, "deg",
                   "The camera's orientation in the world, as Euler angles: roll, about the camera's own axis, positive clockwise seen from behind "
                   "the camera (its image turns the other way). With yaw and pitch.", kRigLive);
  s.declare_double(p + "focal_px", d.focal_px, 100, 50000, "px",  // a few mm to a long lens over a 3 to 5 µm pixel: a slider over a range that holds real lenses
                   "The lens's focal length in pixels: from one in mm, divide by the pixel's pitch in mm (8 mm on 3.45 µm "
                   "pixels: 8 / 0.00345 = 2319). With the distance, the size of a pixel at the eye. In pixels, so the sensor's size in mm does not matter, "
                   "but it is for the image as delivered: a smaller image made by scaling (a webcam asked for fewer "
                   "pixels) scales it and the lens's center with it; a crop (the ROI) leaves it.", kRigLive);
  s.declare_choice(p + "calibration", to_string(d.calibration), {"none", "typed", "iris", "board"},
                   "How this camera's lens and pose are known (PLUGINS-SPEC 8.14 (d)): typed in (or the source's "
                   "exact numbers), by the iris, with the printed dot grid (board); none: not calibrated, and nothing "
                   "that needs the cameras can run.", kRigLive);
  s.declare_double(p + "principal_x", d.principal_x, -2000, 2000, "px",
                   "Where the lens's axis meets the sensor, from its center (0: the center).", kRigLive);
  s.declare_double(p + "principal_y", d.principal_y, -2000, 2000, "px", "As principal_x, down.", kRigLive);
  s.declare_int(p + "sensor_width", d.sensor_width, 0, 20000, "px",
                "The sensor's whole width (0: not known). With the lens's center, where the camera points in its "
                "images, so where each eye is in the rig.", kRigLive);
  s.declare_int(p + "sensor_height", d.sensor_height, 0, 20000, "px", "The sensor's whole height (0: not known).", kRigLive);
  GroupDesc sensor;  // one row (UI-SPEC 13.3)
  sensor.path = p + "sensor";
  sensor.kind = GroupKind::Size;
  sensor.label = "Sensor";
  sensor.help = "The sensor's whole size in pixels (0: not known): where its center is.";
  sensor.parts = {{"width", p + "sensor_width"}, {"height", p + "sensor_height"}};
  sensor.camera = camera;
  s.declare_group(std::move(sensor));
  // Groups (UI-SPEC 13.3): where the camera is, where it points (with an Aim row), and the lens's center.
  declare_placed(s, p, "the camera", "behind a mirror, as if it saw the eye directly", {"yaw", "pitch", "roll"});
  GroupDesc center;
  center.path = p + "principal";
  center.kind = GroupKind::Point;
  center.label = "Lens center";
  center.help = "Where the lens's axis meets the sensor, from its center (0, 0: the center).";
  center.parts = {{"x", p + "principal_x"}, {"y", p + "principal_y"}};
  center.camera = camera;
  s.declare_group(std::move(center));
  for (const char* k : {"k1", "k2", "k3"}) {
    s.declare_double(p + k, 0.0, -2, 2, "", "Radial distortion, as OpenCV's (0: none).", kRigLive);
  }
  for (const char* k : {"p1", "p2"}) {
    s.declare_double(p + k, 0.0, -0.2, 0.2, "", "Tangential distortion, as OpenCV's (0: none).", kRigLive);
  }
  declare_rig_shared(s);
}

void declare_rig_cameras(Settings& s) {
  s.declare_int(kRigCameras, 2, 1, kMaxCameras, "",
                "How many cameras the rig has, 1 to " + std::to_string(kMaxCameras) + ": the profile's, with the camera type, which has its own "
                "limit (the synthetic eyes two, a headset two, a webcam one). The cameras are numbered from 0 and never renumbered: one added "
                "is the last, and the last is the one removed.", Live::Idle);
  for (int c = 0; c < kMaxCameras; ++c) declare_camera_rig(s, c);
}

void declare_rig_lights(Settings& s) {
  s.declare_int(kRigLights, 0, 0, kMaxLights, "",
                "How many lights the rig has, 0 to " + std::to_string(kMaxLights) + " (the LEDs whose reflections are the glints): the profile's. The lights are "
                "numbered from 1 and never renumbered: one added is the last, and the last is the one removed. A light reaches an eye by how near the eye is to its axis: "
                "the eye is within its beam, where its intensity is half (an eye has glints for the lights that reach it, and no others).", kRigLive);
  const RigLight d;
  for (int n = 1; n <= kMaxLights; ++n) {
    const std::string p = light_rig_prefix(n);
    declare_from_the_tip(s, p + "x", d.x, -3000, 3000,
                         "Where the light is: forward (x +) of the point between the tips of the typical eyes' corneas, the head at rest. Kept from the eyes' centers (13.5 mm more).");
    s.declare_double(p + "y", d.y, -3000, 3000, "mm", "Where the light is: to the subject's right (y +) of the middle between the eyes; to its left, negative.", kRigLive);
    s.declare_double(p + "z", d.z, -3000, 3000, "mm", "Where the light is: below (z +) the point between the eyes; above it, negative.", kRigLive);
    s.declare_double(p + "yaw", d.yaw, -180, 180, "deg",
                     "Where the light points, as a camera's: yaw, about the vertical (z), positive to the subject's right; 180 faces the subject. With pitch.", kRigLive);
    s.declare_double(p + "pitch", d.pitch, -90, 90, "deg",
                     "Where the light points, as a camera's: pitch, about the subject's right (y), positive up. With yaw.", kRigLive);
    s.declare_double(p + "beam", d.beam, 1, 89, "deg", "The angle about the light's axis where its intensity is half (1 to 89 degrees).", kRigLive);
    declare_placed(s, p, "the light", "the head at rest", {"yaw", "pitch"});
  }
}

void declare_rig_shared(Settings& s) {
  declare_rig_lights(s);
  s.declare_choice(kRigLightsFixedTo, "head", {"head", "world"},
                   "What the lights are fixed to: the head (goggles, a headset) or the world (a desk).", kRigLive);
  // The screen the targets are shown on (the display model, PLUGINS-SPEC 8.2): the setup's, as the
  // cameras are (the PI: "the options in the calibration about the monitor. Should really come from
  // the rig").
  const RigShared d;
  {
    ParamDesc monitor;  // a screen's number names it: typed (UI-SPEC 13.3)
    monitor.path = kRigScreenMonitor;
    monitor.type = ParamType::Int;
    monitor.default_value = std::int64_t{d.screen_monitor};
    monitor.min = 0;
    monitor.max = 9;
    monitor.help = "The screen the calibration's targets are shown on: 0 picks a second screen if there is one; 1, 2… a "
                   "given screen.";
    monitor.typed = true;
    monitor.live = kRigLive;
    monitor.named = {{std::int64_t{0}, "A second screen if there is one"}};
    s.declare(std::move(monitor));
  }
  declare_from_the_tip(s, kRigScreenDistance, d.screen_distance_mm, 100, 5000,
                       "From the tip of the subject's cornea to the screen, as it can be measured. Kept from the eyes' centers (13.5 mm more).");
  s.declare_double(kRigScreenWidth, d.screen_width_mm, 0, 5000, "mm", "The screen's visible width (0: as the screen reports it).", kRigLive);
  // How far the head may be from where the rig puts it (PLUGINS-SPEC 8.5.3): the eye model's prior on each of its dimensions.
  const std::string h = kRigHeadTolerance;
  const HeadTolerance t = d.head_tolerance;
  s.declare_double(h + "x", t.x, 0, 200, "mm",
                   "How far the head may be from where the rig puts it, forward (the depth): ±, a standard deviation. 0 holds it. A "
                   "calibration holds it whatever this says (it can't tell it from the eyes' distance); a correction (one target with a "
                   "calibration in effect) finds it from the eyes' size.", kRigLive);
  s.declare_double(h + "y", t.y, 0, 200, "mm", "How far the head may be from where the rig puts it, sideways (y): ±. 0 holds it.", kRigLive);
  s.declare_double(h + "z", t.z, 0, 200, "mm", "How far the head may be from where the rig puts it, up or down (z): ±. 0 holds it.", kRigLive);
  s.declare_double(h + "yaw", t.yaw, 0, 90, "deg",
                   "How far the head may be turned about the vertical from where the rig puts it: ±. 0 holds it (it moves the "
                   "eyes' depths, not their places in the image; alpha then holds what it turns).", kRigLive);
  s.declare_double(h + "pitch", t.pitch, 0, 90, "deg",
                   "How far the head may be tilted up or down from where the rig puts it: ±. 0 holds it (it moves neither eye).", kRigLive);
  s.declare_double(h + "roll", t.roll, 0, 90, "deg", "How far the head may be rolled, right ear down, from where the rig puts it: ±. 0 holds it.", kRigLive);
}

bool rig_shared_path(const std::string& path) {
  return path == kRigLights || is_light_rig_path(path) || path == kRigLightsFixedTo || path.rfind("rig.screen.", 0) == 0 || path.rfind(kRigHeadTolerance, 0) == 0;
}

Json rig_lights_values(const std::vector<RigLight>& lights) {
  Json j = {{kRigLights, static_cast<std::int64_t>(lights.size())}};
  // Every light's settings, the declared defaults for those the rig doesn't have: what is written replaces what was.
  for (int n = 1; n <= kMaxLights; ++n) {
    const RigLight l = static_cast<std::size_t>(n) <= lights.size() ? lights[static_cast<std::size_t>(n - 1)] : RigLight{};
    const std::string p = light_rig_prefix(n);
    j[p + "x"] = l.x;
    j[p + "y"] = l.y;
    j[p + "z"] = l.z;
    j[p + "yaw"] = l.yaw;
    j[p + "pitch"] = l.pitch;
    j[p + "beam"] = l.beam;
  }
  return j;
}

Json rig_shared_values(const RigShared& shared) {
  Json j = {{kRigLightsFixedTo, shared.lights_head_fixed ? "head" : "world"},
              {kRigScreenMonitor, static_cast<std::int64_t>(shared.screen_monitor)},
              {kRigScreenDistance, shared.screen_distance_mm},
              {kRigScreenWidth, shared.screen_width_mm},
              {std::string(kRigHeadTolerance) + "x", shared.head_tolerance.x},
              {std::string(kRigHeadTolerance) + "y", shared.head_tolerance.y},
              {std::string(kRigHeadTolerance) + "z", shared.head_tolerance.z},
              {std::string(kRigHeadTolerance) + "yaw", shared.head_tolerance.yaw},
              {std::string(kRigHeadTolerance) + "pitch", shared.head_tolerance.pitch},
              {std::string(kRigHeadTolerance) + "roll", shared.head_tolerance.roll}};
  j.update(rig_lights_values(shared.lights));
  return j;
}

std::vector<std::string> set_rig_shared(Settings& s, const RigShared& shared, ChangeOrigin origin) {
  return s.load_json(rig_shared_values(shared), origin);
}

std::vector<RigLight> rig_lights(const Json& settings) {
  auto number = [&](const std::string& path, double def) {
    const auto it = settings.find(path);
    return it != settings.end() && it->is_number() ? it->get<double>() : def;
  };
  std::vector<RigLight> lights;
  const int n = std::clamp(static_cast<int>(number(kRigLights, 0)), 0, kMaxLights);
  for (int k = 1; k <= n; ++k) {
    const std::string p = light_rig_prefix(k);
    RigLight l;
    l.x = number(p + "x", l.x);
    l.y = number(p + "y", l.y);
    l.z = number(p + "z", l.z);
    l.yaw = number(p + "yaw", l.yaw);
    l.pitch = number(p + "pitch", l.pitch);
    l.beam = number(p + "beam", l.beam);
    lights.push_back(l);
  }
  return lights;
}

RigShared rig_shared(const SettingsSnapshot& s) {
  RigShared r;
  const int lights = std::clamp(static_cast<int>(number(s, kRigLights, 0)), 0, kMaxLights);
  for (int n = 1; n <= lights; ++n) {
    const std::string p = light_rig_prefix(n);
    RigLight l;
    l.x = number(s, p + "x", l.x);
    l.y = number(s, p + "y", l.y);
    l.z = number(s, p + "z", l.z);
    l.yaw = number(s, p + "yaw", l.yaw);
    l.pitch = number(s, p + "pitch", l.pitch);
    l.beam = number(s, p + "beam", l.beam);
    r.lights.push_back(l);
  }
  if (const int i = s.index_of(kRigLightsFixedTo); i >= 0) {
    if (const auto* t = std::get_if<std::string>(&s.value(i))) r.lights_head_fixed = *t != "world";
  }
  r.screen_monitor = static_cast<int>(number(s, kRigScreenMonitor, r.screen_monitor));
  r.screen_distance_mm = number(s, kRigScreenDistance, r.screen_distance_mm);
  r.screen_width_mm = number(s, kRigScreenWidth, r.screen_width_mm);
  const std::string h = kRigHeadTolerance;
  r.head_tolerance.x = number(s, h + "x", r.head_tolerance.x);
  r.head_tolerance.y = number(s, h + "y", r.head_tolerance.y);
  r.head_tolerance.z = number(s, h + "z", r.head_tolerance.z);
  r.head_tolerance.yaw = number(s, h + "yaw", r.head_tolerance.yaw);
  r.head_tolerance.pitch = number(s, h + "pitch", r.head_tolerance.pitch);
  r.head_tolerance.roll = number(s, h + "roll", r.head_tolerance.roll);
  return r;
}

void set_camera_rig(Settings& s, int camera, const CameraRig& rig, ChangeOrigin origin) {
  (void)s.load_json(camera_rig_values(camera, rig), origin);  // one change for all of them
}

Json camera_rig_values(int camera, const CameraRig& rig) {
  const std::string p = camera_rig_prefix(camera);
  return {{p + "fixed_to", rig.head_fixed ? "head" : "world"},
            {p + "mirror", rig.mirror},
            {p + "rotation", std::to_string(rig.rotation)},
            {p + "x", rig.x},
            {p + "y", rig.y},
            {p + "z", rig.z},
            {p + "yaw", rig.yaw},
            {p + "pitch", rig.pitch},
            {p + "roll", rig.roll},
            {p + "focal_px", rig.focal_px},
            {p + "calibration", std::string(to_string(rig.calibration))},
            {p + "principal_x", rig.principal_x},
            {p + "principal_y", rig.principal_y},
            {p + "sensor_width", static_cast<std::int64_t>(rig.sensor_width)},
            {p + "sensor_height", static_cast<std::int64_t>(rig.sensor_height)},
            {p + "k1", rig.k1},
            {p + "k2", rig.k2},
            {p + "p1", rig.p1},
            {p + "p2", rig.p2},
            {p + "k3", rig.k3}};
}

CameraRig camera_rig(const SettingsSnapshot& s, int camera) {
  CameraRig r;
  if (camera < 0) return r;
  const std::string p = camera_rig_prefix(camera);
  if (const int i = s.index_of(p + "fixed_to"); i >= 0) {
    if (const auto* t = std::get_if<std::string>(&s.value(i))) r.head_fixed = *t != "world";
  }
  if (const int i = s.index_of(p + "mirror"); i >= 0) {
    if (const auto* b = std::get_if<bool>(&s.value(i))) r.mirror = *b;
  }
  if (const int i = s.index_of(p + "rotation"); i >= 0) {
    if (const auto* t = std::get_if<std::string>(&s.value(i))) r.rotation = std::atoi(t->c_str());
  }
  r.x = number(s, p + "x", r.x);
  r.y = number(s, p + "y", r.y);
  r.z = number(s, p + "z", r.z);
  r.yaw = number(s, p + "yaw", r.yaw);
  r.pitch = number(s, p + "pitch", r.pitch);
  r.roll = number(s, p + "roll", r.roll);
  r.focal_px = number(s, p + "focal_px", r.focal_px);
  if (const int i = s.index_of(p + "calibration"); i >= 0) {
    if (const auto* t = std::get_if<std::string>(&s.value(i))) (void)parse_camera_known(*t, r.calibration);
  }
  r.principal_x = number(s, p + "principal_x", r.principal_x);
  r.principal_y = number(s, p + "principal_y", r.principal_y);
  r.sensor_width = static_cast<int>(number(s, p + "sensor_width", 0.0));
  r.sensor_height = static_cast<int>(number(s, p + "sensor_height", 0.0));
  r.k1 = number(s, p + "k1", 0.0);
  r.k2 = number(s, p + "k2", 0.0);
  r.p1 = number(s, p + "p1", 0.0);
  r.p2 = number(s, p + "p2", 0.0);
  r.k3 = number(s, p + "k3", 0.0);
  return r;
}


Vec3 light_axis(const RigLight& l) {
  return direction_of_angles(l.yaw, l.pitch);  // the camera's convention: Fick, the subject's signs
}

Vec3 aim_place(AimAt target) {
  // The pupil of the typical eye looking straight ahead, as camera_facing() aims at it.
  const EyePlaces eyes = usual_eye_places();
  const double pupil = EyeShape{}.pupil_distance_mm;
  switch (target) {
    case AimAt::LeftEye: return Vec3{.x = eyes[0].x + pupil, .y = eyes[0].y, .z = eyes[0].z};
    case AimAt::RightEye: return Vec3{.x = eyes[1].x + pupil, .y = eyes[1].y, .z = eyes[1].z};
    case AimAt::Between: break;
  }
  return Vec3{.x = pupil, .y = 0.0, .z = 0.0};
}

double light_angle_to(const RigLight& light, const Vec3& at) {
  const Vec3 axis = light_axis(light);
  const double fx = at.x - light.x, fy = at.y - light.y, fz = at.z - light.z;
  const double n = std::sqrt(fx * fx + fy * fy + fz * fz);
  if (!(n > 0)) return 180.0;
  const double c = std::clamp((axis.x * fx + axis.y * fy + axis.z * fz) / n, -1.0, 1.0);
  return std::acos(c) * kDegPerRad;
}

std::vector<int> lights_reaching(const std::vector<RigLight>& lights, int eye) {
  const Vec3 at = usual_eye_places()[static_cast<std::size_t>(eye == 0 ? 0 : 1)];
  std::vector<int> out;
  for (std::size_t k = 0; k < lights.size(); ++k) {
    if (light_angle_to(lights[k], at) <= lights[k].beam) out.push_back(static_cast<int>(k));
  }
  return out;
}

std::vector<RigLight> reaching_lights(const std::vector<RigLight>& lights, int eye) {
  std::vector<RigLight> out;
  for (const int k : lights_reaching(lights, eye)) out.push_back(lights[static_cast<std::size_t>(k)]);
  return out;
}

AimAngles aim_angles(const Vec3& from, const Vec3& at) {
  AimAngles a;
  const double fx = at.x - from.x, fy = at.y - from.y, fz = at.z - from.z;
  const double n = std::sqrt(fx * fx + fy * fy + fz * fz);
  if (!(n > 0)) return a;
  angles_of_direction({.x = fx / n, .y = fy / n, .z = fz / n}, a.yaw, a.pitch);
  return a;
}

AimAt nearer_eye(const Vec3& from) {
  auto d2 = [&](const Vec3& e) { return (e.x - from.x) * (e.x - from.x) + (e.y - from.y) * (e.y - from.y) + (e.z - from.z) * (e.z - from.z); };
  return d2(aim_place(AimAt::RightEye)) < d2(aim_place(AimAt::LeftEye)) ? AimAt::RightEye : AimAt::LeftEye;
}

std::optional<AimAt> aim_target_of(const Vec3& from, double yaw, double pitch, double tolerance_deg) {
  RigLight probe;
  probe.yaw = yaw;
  probe.pitch = pitch;
  const Vec3 axis = light_axis(probe);
  for (const AimAt target : {AimAt::LeftEye, AimAt::RightEye, AimAt::Between}) {
    RigLight want;
    const AimAngles a = aim_angles(from, aim_place(target));
    want.yaw = a.yaw;
    want.pitch = a.pitch;
    const Vec3 w = light_axis(want);
    const double c = std::clamp(axis.x * w.x + axis.y * w.y + axis.z * w.z, -1.0, 1.0);
    if (std::acos(c) <= tolerance_deg * kRadPerDeg) return target;
  }
  return std::nullopt;
}

RigLight light_aimed_at(double x, double y, double z, const Vec3& target, double beam) {
  RigLight l;
  l.x = x;
  l.y = y;
  l.z = z;
  l.beam = beam;
  const AimAngles a = aim_angles({.x = x, .y = y, .z = z}, target);
  l.yaw = a.yaw;
  l.pitch = a.pitch;
  return l;
}

RigLight light_aimed_at_nearest_eye(double x, double y, double z) {
  return light_aimed_at(x, y, z, aim_place(nearer_eye({.x = x, .y = y, .z = z})));
}

Json to_json(const CameraRig& r) {
  return {{"fixed_to", r.head_fixed ? "head" : "world"},
          {"mirror", r.mirror},
          {"rotation", r.rotation},
          {"position", {r.x, r.y, r.z}},
          {"yaw", r.yaw},
          {"pitch", r.pitch},
          {"roll", r.roll},
          {"focal_px", r.focal_px},
          {"calibration", to_string(r.calibration)},
          {"principal_point", {r.principal_x, r.principal_y}},
          {"sensor", {r.sensor_width, r.sensor_height}},
          {"distortion", {r.k1, r.k2, r.p1, r.p2, r.k3}}};
}

bool from_json(const Json& j, CameraRig& r) {
  if (!j.is_object()) return false;
  CameraRig out = r;
  if (j.contains("fixed_to")) out.head_fixed = j.value("fixed_to", "head") != "world";
  out.mirror = j.value("mirror", out.mirror);
  out.rotation = j.value("rotation", out.rotation);
  if (out.rotation != 0 && out.rotation != 90 && out.rotation != 180 && out.rotation != 270) return false;
  if (const auto it = j.find("position"); it != j.end() && it->is_array() && it->size() == 3) {
    out.x = (*it)[0].get<double>();
    out.y = (*it)[1].get<double>();
    out.z = (*it)[2].get<double>();
  }
  out.yaw = j.value("yaw", out.yaw);
  out.pitch = j.value("pitch", out.pitch);
  out.roll = j.value("roll", out.roll);
  out.focal_px = j.value("focal_px", out.focal_px);
  if (const auto it = j.find("calibration"); it != j.end() && it->is_string()) (void)parse_camera_known(it->get<std::string>(), out.calibration);
  if (const auto it = j.find("principal_point"); it != j.end() && it->is_array() && it->size() == 2) {
    out.principal_x = (*it)[0].get<double>();
    out.principal_y = (*it)[1].get<double>();
  }
  if (const auto it = j.find("sensor"); it != j.end() && it->is_array() && it->size() == 2) {
    out.sensor_width = (*it)[0].get<int>();
    out.sensor_height = (*it)[1].get<int>();
  }
  if (const auto it = j.find("distortion"); it != j.end() && it->is_array() && it->size() == 5) {
    out.k1 = (*it)[0].get<double>();
    out.k2 = (*it)[1].get<double>();
    out.p1 = (*it)[2].get<double>();
    out.p2 = (*it)[3].get<double>();
    out.k3 = (*it)[4].get<double>();
  }
  r = std::move(out);
  return true;
}

Json to_json(const RigShared& r) {
  Json lights = Json::array();
  for (const auto& l : r.lights) lights.push_back({l.x, l.y, l.z, l.yaw, l.pitch, l.beam});
  return {{"lights", lights},
          {"lights_fixed_to", r.lights_head_fixed ? "head" : "world"},
          {"screen", {{"monitor", r.screen_monitor}, {"distance_mm", r.screen_distance_mm}, {"width_mm", r.screen_width_mm}}},
          {"head_tolerance", {{"x", r.head_tolerance.x}, {"y", r.head_tolerance.y}, {"z", r.head_tolerance.z},
                              {"yaw", r.head_tolerance.yaw}, {"pitch", r.head_tolerance.pitch}, {"roll", r.head_tolerance.roll}}}};
}

bool from_json(const Json& j, RigShared& r) {
  if (!j.is_object()) return false;
  RigShared out = r;
  if (j.contains("lights_fixed_to")) out.lights_head_fixed = j.value("lights_fixed_to", "head") != "world";
  if (const auto it = j.find("lights"); it != j.end() && it->is_array()) {
    out.lights.clear();
    for (const auto& l : *it) {
      if (l.is_array() && l.size() == 6) {
        out.lights.push_back({l[0].get<double>(), l[1].get<double>(), l[2].get<double>(), l[3].get<double>(), l[4].get<double>(), l[5].get<double>()});
      }
    }
  }
  if (const auto it = j.find("screen"); it != j.end() && it->is_object()) {
    out.screen_monitor = it->value("monitor", out.screen_monitor);
    out.screen_distance_mm = it->value("distance_mm", out.screen_distance_mm);
    out.screen_width_mm = it->value("width_mm", out.screen_width_mm);
  }
  if (const auto it = j.find("head_tolerance"); it != j.end() && it->is_object()) {
    out.head_tolerance.x = it->value("x", out.head_tolerance.x);
    out.head_tolerance.y = it->value("y", out.head_tolerance.y);
    out.head_tolerance.z = it->value("z", out.head_tolerance.z);
    out.head_tolerance.yaw = it->value("yaw", out.head_tolerance.yaw);
    out.head_tolerance.pitch = it->value("pitch", out.head_tolerance.pitch);
    out.head_tolerance.roll = it->value("roll", out.head_tolerance.roll);
  }
  r = std::move(out);
  return true;
}

const CameraRig& Rig::camera(int camera) const {
  static const CameraRig defaults;
  return camera >= 0 && static_cast<std::size_t>(camera) < cameras.size() ? cameras[static_cast<std::size_t>(camera)] : defaults;
}

bool Rig::known(int count) const {
  if (count <= 0) return false;
  for (int c = 0; c < count; ++c) {
    if (static_cast<std::size_t>(c) >= cameras.size() || cameras[static_cast<std::size_t>(c)].calibration == CameraKnown::None) return false;
  }
  return true;
}

std::shared_ptr<const Rig> make_rig(const SettingsSnapshot& s) {
  auto rig = std::make_shared<Rig>();
  rig->shared = rig_shared(s);
  const int count = std::clamp(static_cast<int>(number(s, kRigCameras, 0.0)), 0, kMaxCameras);
  for (int c = 0; c < count; ++c) {
    CameraRig part = camera_rig(s, c);
    part.lights = rig->shared.lights;  // every camera has every light (PLUGINS-SPEC 8.14, decision 2)
    part.lights_head_fixed = rig->shared.lights_head_fixed;
    rig->cameras.push_back(std::move(part));
  }
  return rig;
}

}  // namespace oi
