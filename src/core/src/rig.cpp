#include "openiris/rig.hpp"

#include <cstdlib>
#include <string_view>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <mutex>
#include <sstream>

#include <nlohmann/json.hpp>

#include "openiris/app_folders.hpp"
#include "openiris/calibration.hpp"
#include "openiris/eye_model.hpp"
#include "openiris/log.hpp"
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
  double rx = f.y, ry = -f.x;  // f × up
  const double rn = std::sqrt(rx * rx + ry * ry);
  if (rn < 1e-9) {  // straight up or down: the subject's left as its right
    rx = 0.0;
    ry = 1.0;
  } else {
    rx /= rn;
    ry /= rn;
  }
  right0 = {.x = rx, .y = ry, .z = 0.0};
  down0 = {.x = f.y * 0.0 - f.z * ry, .y = f.z * rx - f.x * 0.0, .z = f.x * ry - f.y * rx};  // f × right0
}
}  // namespace

Pose rig_from_camera(const CameraRig& rig) {
  const double cy = std::cos(rig.yaw * kRadPerDeg), sy = std::sin(rig.yaw * kRadPerDeg);
  const double cp = std::cos(rig.pitch * kRadPerDeg), sp = std::sin(rig.pitch * kRadPerDeg);
  const Vec3 forward = {.x = cp * cy, .y = -cp * sy, .z = sp};  // the subject's right is −y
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
  rig.pitch = std::asin(std::clamp(f.z, -1.0, 1.0)) / kRadPerDeg;
  rig.yaw = std::atan2(-f.y, f.x) / kRadPerDeg;
  Vec3 r0, d0;
  level_axes(f, r0, d0);
  const double along = right.x * r0.x + right.y * r0.y + right.z * r0.z;
  const double down = right.x * d0.x + right.y * d0.y + right.z * d0.z;
  rig.roll = std::atan2(down, along) / kRadPerDeg;
}

CameraRig camera_facing(CameraRig rig, const Vec3& eye, double distance, double azimuth, double elevation) {
  // Seen from the eye, toward the camera: Fick, the subject's right is −y.
  const double ca = std::cos(azimuth * kRadPerDeg), sa = std::sin(azimuth * kRadPerDeg);
  const double ce = std::cos(elevation * kRadPerDeg), se = std::sin(elevation * kRadPerDeg);
  rig.x = eye.x + distance * ce * ca;
  rig.y = eye.y - distance * ce * sa;
  rig.z = eye.z + distance * se;
  // Its axis on that eye's pupil, looking straight ahead.
  const double fx = eye.x + EyeShape{}.pupil_distance_mm - rig.x, fy = eye.y - rig.y, fz = eye.z - rig.z;
  const double n = std::sqrt(fx * fx + fy * fy + fz * fz);
  if (!(n > 0)) return rig;
  rig.pitch = std::asin(std::clamp(fz / n, -1.0, 1.0)) / kRadPerDeg;
  rig.yaw = std::atan2(-fy, fx) / kRadPerDeg;
  return rig;
}

namespace {
constexpr double kDefaultDistanceMm = 50.0;  // a default camera from its eye's center
}  // namespace

CameraRig default_camera_rig(int eye) {
  const double side = eye == 0 ? 0.5 : eye == 1 ? -0.5 : 0.0;  // the left eye to +y
  return camera_facing(CameraRig{}, Vec3{.x = 0.0, .y = side * kTypicalEyeDistanceMm, .z = 0.0}, kDefaultDistanceMm);
}

CameraRig default_camera_rig(int eye, double mm_per_px) {
  CameraRig r = default_camera_rig(eye);
  r.focal_px = CameraRig::focal_px_for(mm_per_px, kDefaultDistanceMm - EyeShape{}.pupil_distance_mm);
  return r;
}

std::string camera_rig_prefix(int camera) { return "rig.camera" + std::to_string(camera) + "."; }

void declare_camera_rig(Settings& s, int camera) {
  const std::string p = camera_rig_prefix(camera);
  const CameraRig d;
  // Live: the Cameras stage calibrates a camera while tracking (PLUGINS-SPEC 8.14 (d)); the cameras'
  // model follows at once, as its readers decode it again when it changes.
  s.declare_choice(p + "fixed_to", "head", {"head", "world"},
                   "What the camera is fixed to: the head (goggles, a headset: it sees the eye in the head) or the "
                   "world (a desk tracker, a webcam: the head's pose takes what it sees to the head).");
  s.declare_bool(p + "mirror", d.mirror,
                 "The camera sees the eye through a mirror (a hot mirror), so its image is mirrored: the pupil moves "
                 "right in the image when the eye turns to the subject's right.");
  s.declare_double(p + "x", d.x, -3000, 3000, "mm",
                   "Where the camera is: forward of the point between the eyes, the head at rest (through a mirror, "
                   "the camera's image in it). Where an eye is is the head model's: a typical head's (63 mm apart) "
                   "until a calibration finds this subject's.");
  s.declare_double(p + "y", d.y, -3000, 3000, "mm", "Where the camera is: to the subject's left of the point between the eyes.");
  s.declare_double(p + "z", d.z, -3000, 3000, "mm", "Where the camera is: above the point between the eyes.");
  s.declare_double(p + "yaw", d.yaw, -180, 180, "deg",
                   "Where the camera's axis points: positive to the subject's right; 180 faces the subject.");
  s.declare_double(p + "pitch", d.pitch, -90, 90, "deg",
                   "Where the camera's axis points: positive up (a camera below the eye, looking up at it, is "
                   "positive).");
  s.declare_double(p + "roll", d.roll, -180, 180, "deg",
                   "Turned about its axis: positive clockwise as the camera sees (its image turns the other way).");
  s.declare_double(p + "focal_px", d.focal_px, 1, 1e6, "px",
                   "The lens's focal length in pixels (a focal length in mm over the pixel's pitch in mm). With "
                   "the distance, the size of a pixel at the eye.");
  s.declare_choice(p + "calibration", to_string(d.calibration), {"none", "typed", "iris", "board"},
                   "How this camera's lens and pose are known (PLUGINS-SPEC 8.14 (d)): typed in (or the source's "
                   "exact numbers), by the iris, with the printed dot grid (board); none: not calibrated, and nothing "
                   "that needs the cameras can run.");
  s.declare_double(p + "principal_x", d.principal_x, -5000, 5000, "px",
                   "Where the lens's axis meets the sensor, from its center (0: the center).");
  s.declare_double(p + "principal_y", d.principal_y, -5000, 5000, "px", "As principal_x, down.");
  s.declare_int(p + "sensor_width", d.sensor_width, 0, 20000, "px",
                "The sensor's whole width (0: not known). With the lens's center, where the camera points in its "
                "images, so where each eye is in the rig.");
  s.declare_int(p + "sensor_height", d.sensor_height, 0, 20000, "px", "The sensor's whole height (0: not known).");
  GroupDesc sensor;  // one row (UI-SPEC 13.3)
  sensor.path = p + "sensor";
  sensor.kind = GroupKind::Size;
  sensor.label = "Sensor";
  sensor.help = "The sensor's whole size in pixels (0: not known): where its center is.";
  sensor.parts = {{"width", p + "sensor_width"}, {"height", p + "sensor_height"}};
  sensor.camera = camera;
  s.declare_group(std::move(sensor));
  // Groups (UI-SPEC 13.3): where the camera is, and the lens's center.
  GroupDesc place;
  place.path = p + "place";
  place.kind = GroupKind::Place;
  place.label = "Pose";
  place.help = "Where the camera is from the point between the eyes (through a mirror, its image), where its axis "
               "points, and its image's turn.";
  place.parts = {{"x", p + "x"},     {"y", p + "y"},         {"z", p + "z"},
                 {"yaw", p + "yaw"}, {"pitch", p + "pitch"}, {"roll", p + "roll"}};
  place.camera = camera;
  s.declare_group(std::move(place));
  GroupDesc center;
  center.path = p + "principal";
  center.kind = GroupKind::Point;
  center.label = "Lens center";
  center.help = "Where the lens's axis meets the sensor, from its center (0, 0: the center).";
  center.parts = {{"x", p + "principal_x"}, {"y", p + "principal_y"}};
  center.camera = camera;
  s.declare_group(std::move(center));
  for (const char* k : {"k1", "k2", "k3"}) {
    s.declare_double(p + k, 0.0, -10, 10, "", "Radial distortion, as OpenCV's (0: none).");
  }
  for (const char* k : {"p1", "p2"}) {
    s.declare_double(p + k, 0.0, -10, 10, "", "Tangential distortion, as OpenCV's (0: none).");
  }
  declare_rig_shared(s);
}

void declare_rig_shared(Settings& s) {
  {
    // A list of points: a row of boxes per light in an interface (UI-SPEC 13.3).
    ParamDesc lights;
    lights.path = kRigLights;
    lights.type = ParamType::Text;
    lights.default_value = std::string();
    lights.units = "mm";
    lights.help = "The lights (the LEDs whose reflections are the glints): each in mm from the point between the eyes, "
                  "forward, to the subject's left and up: \"40 -14 -24; 40 46 -24\".";
    lights.dynamic = false;
    lights.points = {"forward", "left", "up"};
    s.declare(std::move(lights));
  }
  s.declare_choice(kRigLightsFixedTo, "head", {"head", "world"},
                   "What the lights are fixed to: the head (goggles, a headset) or the world (a desk).", false);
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
    monitor.max = 16;
    monitor.help = "The screen the calibration's targets are shown on: 0 picks a second screen if there is one; 1, 2… a "
                   "given screen.";
    monitor.typed = true;
    monitor.named = {{std::int64_t{0}, "A second screen if there is one"}};
    s.declare(std::move(monitor));
  }
  s.declare_double(kRigScreenDistance, d.screen_distance_mm, 100, 5000, "mm", "From the subject's eyes to the screen.");
  s.declare_double(kRigScreenWidth, d.screen_width_mm, 0, 5000, "mm", "The screen's visible width (0: as the screen reports it).");
}

bool rig_shared_path(const std::string& path) {
  return path == kRigLights || path == kRigLightsFixedTo || path.rfind("rig.screen.", 0) == 0;
}

Json rig_shared_values(const RigShared& shared) {
  return Json{{kRigLights, lights_text(shared.lights)},
              {kRigLightsFixedTo, shared.lights_head_fixed ? "head" : "world"},
              {kRigScreenMonitor, static_cast<std::int64_t>(shared.screen_monitor)},
              {kRigScreenDistance, shared.screen_distance_mm},
              {kRigScreenWidth, shared.screen_width_mm}};
}

void set_rig_shared(Settings& s, const RigShared& shared, ChangeOrigin origin) {
  (void)s.load_json(rig_shared_values(shared), origin);
}

RigShared rig_shared(const SettingsSnapshot& s) {
  RigShared r;
  if (const int i = s.index_of(kRigLights); i >= 0) {
    if (const auto* t = std::get_if<std::string>(&s.value(i))) (void)parse_lights(*t, r.lights);
  }
  if (const int i = s.index_of(kRigLightsFixedTo); i >= 0) {
    if (const auto* t = std::get_if<std::string>(&s.value(i))) r.lights_head_fixed = *t != "world";
  }
  r.screen_monitor = static_cast<int>(number(s, kRigScreenMonitor, r.screen_monitor));
  r.screen_distance_mm = number(s, kRigScreenDistance, r.screen_distance_mm);
  r.screen_width_mm = number(s, kRigScreenWidth, r.screen_width_mm);
  return r;
}

void set_camera_rig(Settings& s, int camera, const CameraRig& rig, ChangeOrigin origin) {
  (void)s.load_json(camera_rig_values(camera, rig), origin);  // one change for all of them
}

Json camera_rig_values(int camera, const CameraRig& rig) {
  const std::string p = camera_rig_prefix(camera);
  return {{p + "fixed_to", rig.head_fixed ? "head" : "world"},
            {p + "mirror", rig.mirror},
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


std::string lights_text(const std::vector<RigLight>& lights) {
  std::ostringstream out;
  for (std::size_t i = 0; i < lights.size(); ++i) {
    out << (i ? "; " : "") << lights[i].x << " " << lights[i].y << " " << lights[i].z;
  }
  return out.str();
}

bool parse_lights(const std::string& text, std::vector<RigLight>& lights) {
  std::vector<RigLight> out;
  std::stringstream all(text);
  for (std::string one; std::getline(all, one, ';');) {
    std::stringstream in(one);
    RigLight l;
    if (!(in >> l.x)) {
      if (one.find_first_not_of(" \t") == std::string::npos) continue;  // an empty entry
      return false;
    }
    if (!(in >> l.y >> l.z)) return false;
    out.push_back(l);
  }
  lights = std::move(out);
  return true;
}

Json to_json(const CameraRig& r) {
  return {{"fixed_to", r.head_fixed ? "head" : "world"},
          {"mirror", r.mirror},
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
  for (const auto& l : r.lights) lights.push_back({l.x, l.y, l.z});
  return {{"lights", lights},
          {"lights_fixed_to", r.lights_head_fixed ? "head" : "world"},
          {"screen", {{"monitor", r.screen_monitor}, {"distance_mm", r.screen_distance_mm}, {"width_mm", r.screen_width_mm}}}};
}

bool from_json(const Json& j, RigShared& r) {
  if (!j.is_object()) return false;
  RigShared out = r;
  if (j.contains("lights_fixed_to")) out.lights_head_fixed = j.value("lights_fixed_to", "head") != "world";
  if (const auto it = j.find("lights"); it != j.end() && it->is_array()) {
    out.lights.clear();
    for (const auto& l : *it) {
      if (l.is_array() && l.size() == 3) out.lights.push_back({l[0].get<double>(), l[1].get<double>(), l[2].get<double>()});
    }
  }
  if (const auto it = j.find("screen"); it != j.end() && it->is_object()) {
    out.screen_monitor = it->value("monitor", out.screen_monitor);
    out.screen_distance_mm = it->value("distance_mm", out.screen_distance_mm);
    out.screen_width_mm = it->value("width_mm", out.screen_width_mm);
  }
  r = std::move(out);
  return true;
}

namespace {

std::mutex& rigs_mutex() {
  static std::mutex m;
  return m;
}

Json read_rigs_locked() {
  const auto file = rigs_file();
  if (file.empty()) return Json::object();
  std::ifstream in(file);
  if (!in) return Json::object();
  Json j = Json::parse(in, nullptr, false);
  return j.is_object() ? j : Json::object();
}

void write_rigs_locked(const Json& j) {
  const auto file = rigs_file();
  if (file.empty()) return;
  std::error_code ec;
  std::filesystem::create_directories(file.parent_path(), ec);
  const auto tmp = std::filesystem::path(file).concat(".tmp");
  {
    std::ofstream out(tmp, std::ios::trunc);
    out << j.dump(2) << '\n';
    if (!out) {
      log_warning("rig", "couldn't write " + tmp.string());
      return;
    }
  }
  std::filesystem::rename(tmp, file, ec);
  if (ec) log_warning("rig", "couldn't write " + file.string() + ": " + ec.message());
}

}  // namespace

std::filesystem::path rigs_file() {
  const auto folder = preferences_folder();
  return folder.empty() ? std::filesystem::path() : folder / "rigs.json";
}

bool saved_camera_rig(const std::string& key, CameraRig& rig) {
  if (key.empty()) return false;
  std::lock_guard lock(rigs_mutex());
  const Json j = read_rigs_locked();
  const auto cams = j.find("cameras");
  if (cams == j.end() || !cams->is_object() || !cams->contains(key)) return false;
  // Kept before each camera had its pose (PLUGINS-SPEC 8.14 decision 3), or before the lens in pixels
  // and how it's known ((d)): not kept, so the source's again, with no conversion ("ok to reset rigs").
  const Json& kept = (*cams)[key];
  if (!kept.contains("position") || !kept.contains("focal_px") || !kept.contains("calibration")) return false;
  CameraRig r;
  if (!from_json(kept, r)) return false;
  rig = r;
  return true;
}

void save_camera_rig(const std::string& key, const CameraRig* rig) {
  if (key.empty()) return;
  std::lock_guard lock(rigs_mutex());
  Json j = read_rigs_locked();
  if (!j.contains("cameras") || !j["cameras"].is_object()) j["cameras"] = Json::object();
  if (rig != nullptr) {
    j["cameras"][key] = to_json(*rig);
  } else {
    j["cameras"].erase(key);
  }
  write_rigs_locked(j);
}

bool saved_rig_shared(const std::string& key, RigShared& shared) {
  if (key.empty()) return false;
  std::lock_guard lock(rigs_mutex());
  const Json j = read_rigs_locked();
  const auto rigs = j.find("rigs");
  if (rigs == j.end() || !rigs->is_object() || !rigs->contains(key)) return false;
  RigShared r;
  if (!from_json((*rigs)[key], r)) return false;
  shared = r;
  return true;
}

void save_rig_shared(const std::string& key, const RigShared* shared) {
  if (key.empty()) return;
  std::lock_guard lock(rigs_mutex());
  Json j = read_rigs_locked();
  if (!j.contains("rigs") || !j["rigs"].is_object()) j["rigs"] = Json::object();
  if (shared != nullptr) {
    j["rigs"][key] = to_json(*shared);
  } else {
    j["rigs"].erase(key);
  }
  write_rigs_locked(j);
}

const CameraRig& Rig::camera(int camera) const {
  static const CameraRig defaults;
  return camera >= 0 && static_cast<std::size_t>(camera) < cameras.size() ? cameras[static_cast<std::size_t>(camera)] : defaults;
}

Model camera_model(const SettingsSnapshot& s, std::string source) {
  const RigShared shared = rig_shared(s);
  Json lights = Json::array();
  for (const auto& l : shared.lights) lights.push_back({l.x, l.y, l.z});
  Json cameras = Json::array();
  for (int c = 0; s.index_of(camera_rig_prefix(c) + "x") >= 0; ++c) {
    Json part = to_json(camera_rig(s, c));
    part["lights"] = lights;  // every camera has every light (PLUGINS-SPEC 8.14, decision 2)
    part["lights_fixed_to"] = shared.lights_head_fixed ? "head" : "world";
    cameras.push_back(std::move(part));
  }
  Model m;
  m.id = out::ModelCamera::kId;
  m.source = std::move(source);
  m.by = "source";
  m.values = {{"cameras", std::move(cameras)}};
  return m;
}

Rig rig_from_values(const Json& values) {
  Rig rig;
  const auto it = values.find("cameras");
  if (it == values.end() || !it->is_array()) return rig;
  for (const auto& part : *it) {
    CameraRig c;
    (void)from_json(part, c);
    RigShared lights;
    (void)from_json(part, lights);
    c.lights = std::move(lights.lights);
    c.lights_head_fixed = lights.lights_head_fixed;
    rig.cameras.push_back(std::move(c));
  }
  return rig;
}

std::shared_ptr<const Rig> rig_of(const Models& models, const ModelIn& in) {
  static const auto none = std::make_shared<const Rig>();
  const std::shared_ptr<const Model> model = models.get(in);
  if (!model) return none;
  // The last one decoded, shared by every reader: it changes only when the rig's settings do.
  static std::mutex mutex;
  static std::weak_ptr<const Model> last;
  static std::shared_ptr<const Rig> decoded;
  std::lock_guard lock(mutex);
  if (last.lock() != model) {
    decoded = std::make_shared<const Rig>(rig_from_values(model->values));
    last = model;
  }
  return decoded;
}

}  // namespace oi
