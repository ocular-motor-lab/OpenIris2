#include "openiris/rig.hpp"

#include <cmath>
#include <fstream>
#include <mutex>
#include <sstream>

#include <nlohmann/json.hpp>

#include "openiris/app_folders.hpp"
#include "openiris/eye_model.hpp"
#include "openiris/log.hpp"
#include "openiris/settings.hpp"

namespace oi {

using Json = nlohmann::json;

namespace {

/// The pupil's depth in front of the eye's center of rotation, where the pixel size is taken.
double pupil_depth_mm() { return EyePopulation::pupil_distance_mm; }

double number(const SettingsSnapshot& s, const std::string& path, double def) {
  const int i = s.index_of(path);
  if (i < 0) return def;
  const Value& v = s.value(i);
  if (const auto* d = std::get_if<double>(&v)) return *d;
  if (const auto* n = std::get_if<std::int64_t>(&v)) return static_cast<double>(*n);
  return def;
}

}  // namespace

double CameraRig::mm_per_px() const {
  const double depth = distance - pupil_depth_mm();
  if (!(focal_length > 0) || !(pixel_size > 0) || !(depth > 0)) return 0.0;
  return pixel_size / 1000.0 * depth / focal_length;
}

double CameraRig::focal_length_for(double mm) const {
  const double depth = distance - pupil_depth_mm();
  if (!(mm > 0) || !(depth > 0)) return focal_length;
  return pixel_size / 1000.0 * depth / mm;
}

std::string camera_rig_prefix(int camera) { return "rig.camera" + std::to_string(camera) + "."; }

void declare_camera_rig(Settings& s, int camera) {
  const std::string p = camera_rig_prefix(camera);
  const CameraRig d;
  // Read when tracking starts and by the calibrations: not live, so a change never lands mid-fit.
  s.declare_choice(p + "fixed_to", "head", {"head", "world"},
                   "What the camera is fixed to: the head (goggles, a headset: it sees the eye in the head) or the "
                   "world (a desk tracker, a webcam: the head's pose takes what it sees to the head).",
                   false);
  s.declare_bool(p + "mirror", d.mirror,
                 "The camera sees the eye through a mirror (a hot mirror), so its image is mirrored: the pupil moves "
                 "right in the image when the eye turns to the subject's right.",
                 false);
  s.declare_double(p + "distance", d.distance, 5, 3000, "mm",
                   "From the eye's center of rotation to the camera, along the light's path (through a mirror, to "
                   "the camera's image in it); for a camera that sees both eyes, from the point between them. Where "
                   "an eye usually is: the eye model fits this subject's.",
                   false);
  s.declare_double(p + "azimuth", d.azimuth, -90, 90, "deg",
                   "Where the camera is, seen from the eye (through a mirror, its image): positive to the subject's "
                   "right.",
                   false);
  s.declare_double(p + "elevation", d.elevation, -90, 90, "deg",
                   "Where the camera is, seen from the eye: positive above (a camera below the eye, looking up, is "
                   "negative).",
                   false);
  s.declare_double(p + "roll", d.roll, -180, 180, "deg", "The image turned clockwise, as displayed.", false);
  s.declare_double(p + "focal_length", d.focal_length, 0.5, 500, "mm", "The lens's focal length.", false);
  s.declare_double(p + "pixel_size", d.pixel_size, 0.5, 50, "µm",
                   "The sensor's pixel pitch (with binning, the binned pixel's). With the focal length and the "
                   "distance, the size of a pixel at the eye.",
                   false);
  s.declare_double(p + "principal_x", d.principal_x, -5000, 5000, "px",
                   "Where the lens's axis meets the sensor, from its center (0: the center).", false);
  s.declare_double(p + "principal_y", d.principal_y, -5000, 5000, "px", "As principal_x, down.", false);
  s.declare_int(p + "sensor_width", d.sensor_width, 0, 20000, "px",
                "The sensor's whole width (0: not known). With the lens's center, where the camera points in its "
                "images, so where each eye is in the rig.",
                false);
  s.declare_int(p + "sensor_height", d.sensor_height, 0, 20000, "px", "The sensor's whole height (0: not known).",
                false);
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
  place.label = "Place";
  place.help = "Where the camera is, seen from the eye (through a mirror, its image), and its image's turn.";
  place.parts = {{"azimuth", p + "azimuth"}, {"elevation", p + "elevation"}, {"distance", p + "distance"}, {"roll", p + "roll"}};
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
    s.declare_double(p + k, 0.0, -10, 10, "", "Radial distortion, as OpenCV's (0: none).", false);
  }
  for (const char* k : {"p1", "p2"}) {
    s.declare_double(p + k, 0.0, -10, 10, "", "Tangential distortion, as OpenCV's (0: none).", false);
  }
  declare_rig_shared(s);
}

int declare_rig_eye_distance(Settings& s) {
  return s.declare_double(kRigEyeDistance, 63.0, 40, 80, "mm",
                          "Between the eyes' centers of rotation: where the eyes usually are (no subject's sit exactly "
                          "there), for the targets' directions from each eye and a camera that sees both.",
                          false);
}

void declare_rig_shared(Settings& s) {
  (void)declare_rig_eye_distance(s);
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
}

Json rig_shared_values(const RigShared& shared) {
  return Json{{kRigEyeDistance, shared.eye_distance},
              {kRigLights, lights_text(shared.lights)},
              {kRigLightsFixedTo, shared.lights_head_fixed ? "head" : "world"}};
}

void set_rig_shared(Settings& s, const RigShared& shared, ChangeOrigin origin) {
  (void)s.load_json(rig_shared_values(shared), origin);
}

RigShared rig_shared(const SettingsSnapshot& s) {
  RigShared r;
  r.eye_distance = number(s, kRigEyeDistance, r.eye_distance);
  if (const int i = s.index_of(kRigLights); i >= 0) {
    if (const auto* t = std::get_if<std::string>(&s.value(i))) (void)parse_lights(*t, r.lights);
  }
  if (const int i = s.index_of(kRigLightsFixedTo); i >= 0) {
    if (const auto* t = std::get_if<std::string>(&s.value(i))) r.lights_head_fixed = *t != "world";
  }
  return r;
}

void set_camera_rig(Settings& s, int camera, const CameraRig& rig, ChangeOrigin origin) {
  (void)s.load_json(camera_rig_values(camera, rig), origin);  // one change for all of them
}

Json camera_rig_values(int camera, const CameraRig& rig) {
  const std::string p = camera_rig_prefix(camera);
  return {{p + "fixed_to", rig.head_fixed ? "head" : "world"},
            {p + "mirror", rig.mirror},
            {p + "distance", rig.distance},
            {p + "azimuth", rig.azimuth},
            {p + "elevation", rig.elevation},
            {p + "roll", rig.roll},
            {p + "focal_length", rig.focal_length},
            {p + "pixel_size", rig.pixel_size},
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
  r.distance = number(s, p + "distance", r.distance);
  r.azimuth = number(s, p + "azimuth", r.azimuth);
  r.elevation = number(s, p + "elevation", r.elevation);
  r.roll = number(s, p + "roll", r.roll);
  r.focal_length = number(s, p + "focal_length", r.focal_length);
  r.pixel_size = number(s, p + "pixel_size", r.pixel_size);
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

double rig_eye_distance(const SettingsSnapshot& s) { return number(s, kRigEyeDistance, 63.0); }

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
          {"distance", r.distance},
          {"azimuth", r.azimuth},
          {"elevation", r.elevation},
          {"roll", r.roll},
          {"focal_length", r.focal_length},
          {"pixel_size", r.pixel_size},
          {"principal_point", {r.principal_x, r.principal_y}},
          {"sensor", {r.sensor_width, r.sensor_height}},
          {"distortion", {r.k1, r.k2, r.p1, r.p2, r.k3}},
          {"mm_per_px", r.mm_per_px()}};
}

bool from_json(const Json& j, CameraRig& r) {
  if (!j.is_object()) return false;
  CameraRig out = r;
  if (j.contains("fixed_to")) out.head_fixed = j.value("fixed_to", "head") != "world";
  out.mirror = j.value("mirror", out.mirror);
  out.distance = j.value("distance", out.distance);
  out.azimuth = j.value("azimuth", out.azimuth);
  out.elevation = j.value("elevation", out.elevation);
  out.roll = j.value("roll", out.roll);
  out.focal_length = j.value("focal_length", out.focal_length);
  out.pixel_size = j.value("pixel_size", out.pixel_size);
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
  return {{"eye_distance", r.eye_distance}, {"lights", lights}, {"lights_fixed_to", r.lights_head_fixed ? "head" : "world"}};
}

bool from_json(const Json& j, RigShared& r) {
  if (!j.is_object()) return false;
  RigShared out = r;
  out.eye_distance = j.value("eye_distance", out.eye_distance);
  if (j.contains("lights_fixed_to")) out.lights_head_fixed = j.value("lights_fixed_to", "head") != "world";
  if (const auto it = j.find("lights"); it != j.end() && it->is_array()) {
    out.lights.clear();
    for (const auto& l : *it) {
      if (l.is_array() && l.size() == 3) out.lights.push_back({l[0].get<double>(), l[1].get<double>(), l[2].get<double>()});
    }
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
  CameraRig r;
  if (!from_json((*cams)[key], r)) return false;
  rig = r;
  return true;
}

void save_camera_rig(const std::string& key, const CameraRig* rig) {
  if (key.empty()) return;
  std::lock_guard lock(rigs_mutex());
  Json j = read_rigs_locked();
  if (!j.contains("cameras") || !j["cameras"].is_object()) j["cameras"] = Json::object();
  if (rig != nullptr) {
    Json r = to_json(*rig);
    r.erase("mm_per_px");  // derived
    j["cameras"][key] = r;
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

Json rig_json(const SettingsSnapshot& s) {
  Json cameras = Json::array();
  for (int c = 0; s.index_of(camera_rig_prefix(c) + "distance") >= 0; ++c) cameras.push_back(to_json(camera_rig(s, c)));
  Json out = to_json(rig_shared(s));
  out["cameras"] = cameras;
  return out;
}

}  // namespace oi
