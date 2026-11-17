#include "openiris/calibration.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <ctime>
#include <stdexcept>

#include "openiris/clock.hpp"
#include "openiris/head_angles.hpp"
#include "openiris/plugin_loader.hpp"
#include "openiris/rig.hpp"

namespace oi {

void GazeRange::add(double h, double v) {
  if (!std::isfinite(h) || !std::isfinite(v)) return;
  if (empty()) {
    h_min = h_max = h;
    v_min = v_max = v;
    return;
  }
  h_min = std::min(h_min, h);
  h_max = std::max(h_max, h);
  v_min = std::min(v_min, v);
  v_max = std::max(v_max, v);
}

nlohmann::json GazeRange::to_json() const {
  if (empty()) return nullptr;
  return {{"h", {h_min, h_max}}, {"v", {v_min, v_max}}};
}

GazeRange GazeRange::from_json(const nlohmann::json& j) {
  GazeRange r;
  if (!j.is_object() || !j.contains("h") || !j.contains("v") || !j["h"].is_array() || !j["v"].is_array() ||
      j["h"].size() != 2 || j["v"].size() != 2) {
    return r;
  }
  r.h_min = j["h"][0].get<double>();
  r.h_max = j["h"][1].get<double>();
  r.v_min = j["v"][0].get<double>();
  r.v_max = j["v"][1].get<double>();
  return r;
}

Label gaze_basis::of(bool average, bool fallback, double h, double v, const GazeRange& range, bool taught) {
  if (average) return kAverage;
  const bool outside = !range.empty() && (h < range.h_min - kOutsideDeg || h > range.h_max + kOutsideDeg ||
                                          v < range.v_min - kOutsideDeg || v > range.v_max + kOutsideDeg);
  if (taught) return outside ? kTaughtOutside : kTaught;
  if (fallback) return outside ? kFallbackOutside : kFallback;
  return outside ? kFittedOutside : kFitted;
}

void BothEyesGaze::declare(Declarations& d, bool screen) {
  angles_ = d.provide<out::GazeConjugateAngles>("Both eyes together: the mean of the eyes measured, or the one.");
  vergence_ = d.provide<out::GazeVergence>("Left minus right, when both eyes are measured.");
  screen_on_ = screen;
  if (screen) screen_ = d.provide<out::GazeConjugateScreenPoint>("Both eyes together, on the screen.");
}

void BothEyesGaze::write(SampleBlock& s, const std::array<EyeGaze, kEyeCount>& eyes) const {
  const EyeGaze& l = eyes[0];
  const EyeGaze& r = eyes[1];
  const bool lg = l.status == Status::Good, rg = r.status == Status::Good;
  // Why it's missing: the first eye's reason that isn't "good".
  const Status missing = !lg ? l.status : r.status;
  // Both together: the mean, or the one eye measured (PLUGINS-SPEC 20.3).
  if (lg && rg) {
    s.set(angles_, 0, {.h = (l.h + r.h) / 2, .v = (l.v + r.v) / 2, .basis = std::max(l.basis, r.basis)}, Status::Good,
          std::min(l.quality, r.quality));
  } else if (lg || rg) {
    const EyeGaze& e = lg ? l : r;
    s.set(angles_, 0, {.h = e.h, .v = e.v, .basis = e.basis}, Status::Good, e.quality);
  } else {
    s.write(angles_, 0, missing);
  }
  // Left minus right: h > 0 converging, v > 0 left eye higher, t > 0 incyclovergence.
  if (lg && rg) {
    const double t = std::isfinite(l.torsion) && std::isfinite(r.torsion) ? l.torsion - r.torsion : kNaN;
    s.set(vergence_, 0, {.h = l.h - r.h, .v = l.v - r.v, .t = t}, Status::Good, std::min(l.quality, r.quality));
  } else {
    s.write(vergence_, 0, missing == Status::Good ? Status::NotMeasured : missing);
  }
  if (!screen_on_) return;
  const bool ls = lg && std::isfinite(l.x) && std::isfinite(l.y), rs = rg && std::isfinite(r.x) && std::isfinite(r.y);
  if (ls || rs) {
    const double x = ls && rs ? (l.x + r.x) / 2 : ls ? l.x : r.x;
    const double y = ls && rs ? (l.y + r.y) / 2 : ls ? l.y : r.y;
    const double q = ls && rs ? std::min(l.quality, r.quality) : ls ? l.quality : r.quality;
    s.write(screen_, 0, Status::Good, q).point = {x, y};
  } else {
    s.write(screen_, 0, missing == Status::Good ? Status::NotMeasured : missing);
  }
}

using Json = nlohmann::json;

Json Model::to_json() const {
  Json j = {{"id", id},         {"source", source}, {"by", by},           {"fitted_at", std::isnan(fitted_at) ? Json() : Json(fitted_at)},
            {"time", wall_time}, {"values", values}, {"quality", quality}};
  if (!file.empty()) j["file"] = file;
  return j;
}

Model Model::from_json(const Json& j) {
  Model m;
  if (!j.is_object()) return m;
  m.id = j.value("id", "");
  m.source = j.value("source", "");
  m.by = j.value("by", "");
  if (j.contains("fitted_at") && j["fitted_at"].is_number()) m.fitted_at = j["fitted_at"].get<double>();
  m.wall_time = j.value("time", "");
  if (j.contains("values")) m.values = j["values"];
  if (j.contains("quality")) m.quality = j["quality"];
  m.file = j.value("file", "");
  return m;
}

void ModelStore::set(Model model) {
  auto p = std::make_shared<const Model>(std::move(model));
  std::lock_guard lock(mutex_);
  models_[p->id] = std::move(p);
  version_.fetch_add(1, std::memory_order_acq_rel);
}

void ModelStore::update(const std::string& id, const std::function<void(Model&)>& change) {
  std::lock_guard lock(mutex_);
  auto it = models_.find(id);
  Model m;
  if (it != models_.end()) m = *it->second;
  m.id = id;
  change(m);
  models_[id] = std::make_shared<const Model>(std::move(m));
  version_.fetch_add(1, std::memory_order_acq_rel);
}

std::shared_ptr<const Model> ModelStore::get(const std::string& id) const {
  std::lock_guard lock(mutex_);
  auto it = models_.find(id);
  return it == models_.end() ? nullptr : it->second;
}

std::vector<std::shared_ptr<const Model>> ModelStore::all() const {
  std::lock_guard lock(mutex_);
  std::vector<std::shared_ptr<const Model>> out;
  for (const auto& [id, m] : models_) out.push_back(m);
  return out;
}

void ModelStore::clear(const std::string& id) {
  std::lock_guard lock(mutex_);
  if (models_.erase(id) > 0) version_.fetch_add(1, std::memory_order_acq_rel);
}

void ModelStore::clear_all() {
  std::lock_guard lock(mutex_);
  models_.clear();
  version_.fetch_add(1, std::memory_order_acq_rel);
}

CalibrationRegistry& CalibrationRegistry::instance() {
  static CalibrationRegistry r;
  return r;
}

CalibrationPluginPtr CalibrationRegistry::create(const std::string& name) const {
  const auto p = find(name);
  return p ? p->create() : nullptr;
}

bool fick_to_screen(double h_deg, double v_deg, double distance, double& x, double& y) {
  constexpr double kRad = 3.14159265358979323846 / 180.0;
  const double h = h_deg * kRad, v = v_deg * kRad;
  // The line of sight (Fick: turned h about the vertical, then v up): forward cos v cos h, right
  // cos v sin h, up sin v; it meets the screen where forward = distance.
  const double forward = std::cos(v) * std::cos(h);
  if (!(forward > 1e-9) || !(distance > 0)) return false;
  x = distance * std::cos(v) * std::sin(h) / forward;
  y = distance * std::sin(v) / forward;
  return true;
}

void screen_to_fick(double x, double y, double distance, double& h_deg, double& v_deg) {
  constexpr double kDeg = 180.0 / 3.14159265358979323846;
  h_deg = std::atan2(x, distance) * kDeg;
  v_deg = std::atan2(y, std::hypot(distance, x)) * kDeg;
}

EyePlaces usual_eye_places(double eye_distance_mm) {
  const double half = eye_distance_mm / 2;
  return {Vec3{.x = 0, .y = half, .z = 0}, Vec3{.x = 0, .y = -half, .z = 0}};  // the left eye to the subject's left, +y
}

bool model_eye_place(const nlohmann::json& values, int eye, Vec3& place) {
  const char* key = eye == 0 ? "left" : "right";
  if (!values.is_object() || !values.contains(key) || !values[key].is_object() || !values[key].contains("place_mm")) {
    return false;
  }
  const auto& p = values[key]["place_mm"];
  if (!p.is_array() || p.size() != 3) return false;
  place = {.x = p[0].get<double>(), .y = p[1].get<double>(), .z = p[2].get<double>()};
  return true;
}

EyePlaces eye_places(const SettingsSnapshot& settings, const ModelStore& models) {
  EyePlaces places = usual_eye_places(rig_eye_distance(settings));
  if (const auto eye = models.get("oi/model/eye")) {
    for (int e = 0; e < kEyeCount; ++e) (void)model_eye_place(eye->values, e, places[static_cast<std::size_t>(e)]);
  }
  return places;
}

EyePlaces moved_places(const EyePlaces& places, const HeadMove& move) {
  constexpr double kRad = 3.14159265358979323846 / 180.0;
  const double cy = (places[0].y + places[1].y) / 2, cz = (places[0].z + places[1].z) / 2;
  const double c = std::cos(move.roll_deg * kRad), s = std::sin(move.roll_deg * kRad);
  EyePlaces out = places;
  for (auto& p : out) {
    const double y = p.y - cy, z = p.z - cz;  // about the point midway, around the forward axis
    p.y = cy + move.left_mm + c * y - s * z;
    p.z = cz + move.up_mm + s * y + c * z;
  }
  return out;
}

EyePlaces eyes_in_world(const EyePlaces& places, const HeadMove& move) {
  return move.cameras_on_head ? places : moved_places(places, move);
}

bool head_move_from_eyes(const EyePlaces& places, const std::array<std::optional<Vec3>, kEyeCount>& moved,
                         double held_roll_deg, HeadMove& out) {
  constexpr double kDeg = 180.0 / 3.14159265358979323846;
  const auto& l = moved[0];
  const auto& r = moved[1];
  if (l && r) {
    // Where each eye is now: the point midway moved, and the line between them turned.
    const double ly = places[0].y + l->y, lz = places[0].z + l->z, ry = places[1].y + r->y, rz = places[1].z + r->z;
    out.left_mm = (l->y + r->y) / 2;
    out.up_mm = (l->z + r->z) / 2;
    out.roll_deg = (std::atan2(lz - rz, ly - ry) - std::atan2(places[0].z - places[1].z, places[0].y - places[1].y)) * kDeg;
    return true;
  }
  if (!l && !r) return false;
  // One eye: the head moved so that this eye is where it's seen, with the roll held.
  const int e = l ? 0 : 1;
  const Vec3& d = l ? *l : *r;
  out = {.left_mm = 0, .up_mm = 0, .roll_deg = held_roll_deg};
  const Vec3 turned = moved_places(places, out)[static_cast<std::size_t>(e)];
  const Vec3& at = places[static_cast<std::size_t>(e)];
  out.left_mm = at.y + d.y - turned.y;
  out.up_mm = at.z + d.z - turned.z;
  return true;
}

double target_distance(const SettingsSnapshot& settings) {
  if (const int i = settings.index_of("calibration.display.distance"); i >= 0) {
    if (const auto* d = std::get_if<double>(&settings.value(i))) return *d;
  }
  return 600.0;
}

Target eye_target(const Target& at, const Vec3& place, double distance) {
  double x = 0, y = 0;
  // Far away, or not on the screen: as seen from between the eyes.
  if (!std::isfinite(distance) || !fick_to_screen(at.h, at.v, distance, x, y)) return at;
  // The target from the eye: forward, to the subject's right (−y) and up.
  Target t;
  screen_to_fick(x + place.y, y - place.z, distance - place.x, t.h, t.v);
  return t;
}

bool eye_to_screen(double h_deg, double v_deg, const Vec3& place, double distance, double& x, double& y) {
  if (!fick_to_screen(h_deg, v_deg, distance - place.x, x, y)) return false;
  x -= place.y;  // the eye is place.y to the subject's left: −place.y to the right
  y += place.z;
  return true;
}

void place_eye_targets(std::vector<TaggedSample>& samples, const SettingsSnapshot& settings, const ModelStore& models) {
  const EyePlaces places = eye_places(settings, models);
  const double distance = target_distance(settings);
  for (auto& t : samples) {
    for (std::size_t e = 0; e < places.size(); ++e) t.eyes[e] = eye_target(t.at, places[e], distance);
  }
}

std::vector<Target> grid_targets(int n, double amplitude) {
  n = std::max(1, n | 1);  // odd, so there's a center
  std::vector<Target> out{{0.0, 0.0}};
  const int half = n / 2;
  for (int j = half; j >= -half; --j) {  // top row first, left to right
    for (int i = -half; i <= half; ++i) {
      if (i == 0 && j == 0) continue;
      out.push_back({amplitude * i / std::max(1, half), amplitude * j / std::max(1, half)});
    }
  }
  return out;
}

std::string wall_time_now() {
  const std::time_t t = std::time(nullptr);
  std::tm tm{};
#ifdef _WIN32
  localtime_s(&tm, &t);
#else
  localtime_r(&t, &tm);
#endif
  char buf[16];
  std::strftime(buf, sizeof buf, "%H:%M:%S", &tm);
  return buf;
}

namespace {

double median(std::vector<double> v) {
  if (v.empty()) return kNaN;
  const auto mid = v.begin() + static_cast<std::ptrdiff_t>(v.size() / 2);
  std::nth_element(v.begin(), mid, v.end());
  return *mid;
}

// ---- Head reference: the head pose while looking straight ahead ----

class HeadReferenceCalibration : public CalibrationPlugin {
 public:
  [[nodiscard]] std::string name() const override { return "head.reference"; }

  void declare(Declarations& d) override {
    d.describe("Head reference", "Head angles from zero, looking straight ahead",
               "The head's pose relative to a moment looking straight ahead, so head angles start at zero. Needs a "
               "camera that sees the face, or a headset that tracks the head (Varjo).",
               "The median head yaw, pitch and roll over the collection period is the reference; applied by "
               "subtracting the angles (good for small rotations).");
    collect_ = Param<double>{d.settings().declare_double(d.prefix() + "collect", 0.5, 0.1, 5, "s",
                                                         "How long the head is averaged while looking straight ahead.")};
    orientation_ = d.require<out::HeadOrientation>("From a face stage, or a headset's source (varjo).");
    d.reads_model("oi/model/head_reference", "The reference.");
    relative_ = d.provide<out::HeadRelative>("Yaw, pitch, roll relative to the reference, deg.");
    d.procedure({"reset",
                 "Set head reference",
                 "Half a second looking straight ahead, head at rest.",
                 {{"oi/head/orientation", "While looking straight ahead."}},
                 {{"oi/model/head_reference", "Yaw, pitch and roll at rest."}}});
  }

  [[nodiscard]] std::vector<ProcedureInfo> procedures(const SettingsSnapshot& s) const override {
    ProcedureInfo p;
    p.id = "reset";
    p.name = "Set head reference";
    p.description = "Look straight ahead at the target, head at rest.";
    p.targets = {{0.0, 0.0}};
    p.settle_seconds = 0.3;
    p.collect_seconds = s.get(collect_);
    return {p};
  }

  FitResult fit(const std::string&, const std::vector<TaggedSample>& samples, const ModelStore&,
                const SettingsSnapshot&) override {
    FitResult result;
    std::vector<double> yaw, pitch, roll;
    for (const auto& t : samples) {
      const auto h = t.sample->get(orientation_, 0);
      if (!h.good()) continue;
      double y = 0, p = 0, r = 0;
      ypr_from_head_euler(h->euler, y, p, r);
      yaw.push_back(y);
      pitch.push_back(p);
      roll.push_back(r);
    }
    if (yaw.size() < 5) {
      result.message = "no head pose: this needs a camera that sees the face, or a headset";
      return result;
    }
    const double my = median(yaw);
    double spread = 0;
    for (double y : yaw) spread = std::max(spread, std::abs(y - my));
    Model m;
    m.id = "oi/model/head_reference";
    m.source = "fitted";
    m.by = "head.reference";
    m.values = {{"yaw", my}, {"pitch", median(pitch)}, {"roll", median(roll)}};
    m.quality = {{"spread_deg", spread}, {"samples", yaw.size()}};
    char buf[96];
    std::snprintf(buf, sizeof buf, "head reference set (moved %.1f° while collecting)", spread);
    result.ok = true;
    result.message = buf;
    result.models.push_back(std::move(m));
    return result;
  }

  void apply(SampleBlock& s, const ModelStore& models, const SettingsSnapshot&) override {
    const auto model = models.get("oi/model/head_reference");
    if (model.get() != decoded_.get()) {
      decoded_ = model;
      // The model keeps yaw, pitch and roll as people read them; the outputs are right-hand angles.
      if (model) {
        ref_ = head_euler_from_ypr(model->values.value("yaw", 0.0), model->values.value("pitch", 0.0),
                                   model->values.value("roll", 0.0));
      }
    }
    const auto h = s.get(orientation_, 0);
    if (!decoded_ || !h.good()) return;
    s.set(relative_, 0, {.euler = {.z = h->euler.z - ref_.z, .y = h->euler.y - ref_.y, .x = h->euler.x - ref_.x}},
          Status::Good);
  }

 private:
  Param<double> collect_;
  In<out::HeadOrientation> orientation_;
  Out<out::HeadRelative> relative_;
  std::shared_ptr<const Model> decoded_;
  Euler ref_;
};

}  // namespace

void register_builtin_calibrations() {
  static bool done = false;
  if (done) return;
  done = true;
  auto& r = CalibrationRegistry::instance();
  r.add({"head.reference", "Head pose relative to looking straight ahead.",
         [] { return std::make_unique<HeadReferenceCalibration>(); }});
  register_eye_model_calibration();
  register_regression_calibrations();
}

}  // namespace oi
