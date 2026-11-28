#include "openiris/calibration.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <ctime>
#include <set>
#include <sstream>
#include <stdexcept>

#include "openiris/clock.hpp"
#include "openiris/eye_model.hpp"
#include "openiris/euler.hpp"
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

HeadForGaze head_for_gaze(const SampleBlock& s, const In<out::HeadOrientation>& head) {
  if (!head.declared() || s.layout().input_entry(head.producer(), head.input()) == nullptr) return {};  // no head step: where it is expected
  const auto h = s.get(head, 0);
  if (!h.good()) return {.ok = false};
  return {.ok = true, .q = h->quaternion};
}

void write_gaze(SampleBlock& s, const Out<out::Gaze>& gaze, int eye, const HeadForGaze& head, const Vec3& direction,
                double quality) {
  if (!head.ok) {
    s.write(gaze, eye, Status::NotMeasured);
    return;
  }
  const Vec3 w = rotate(head.q, direction);
  double h = 0, v = 0;
  angles_of_direction(w, h, v);
  s.set(gaze, eye, {.direction = w, .h = h, .v = v}, Status::Good, quality);
}

void BothEyesGaze::declare(Declarations& d, bool screen) {
  angles_ = d.provide<out::GazeConjugateAngles>("Both eyes together: the half-way rotation of the eyes it gives gaze for, in the world, when all are measured.");
  vergence_ = d.provide<out::GazeVergence>("The eyes' relative rotation, left against right, when both eyes are measured.");
  screen_on_ = screen;
  if (screen) screen_ = d.provide<out::GazeConjugateScreenPoint>("Both eyes together, on the screen.");
}

Quaternion BothEyesGaze::orientation_of(const EyeGaze& e) {
  if (std::isfinite(e.torsion)) return fick_quaternion(e.h, e.v, e.torsion);
  return eye_orientation(fick_direction(e.h, e.v), 0.0);
}

void BothEyesGaze::write(SampleBlock& s, const std::array<EyeGaze, kEyeCount>& eyes, const HeadForGaze& head) const {
  const EyeGaze& l = eyes[0];
  const EyeGaze& r = eyes[1];
  const bool lg = l.status == Status::Good, rg = r.status == Status::Good;
  // Why it's missing: the first eye's reason that isn't "good" (of those it gives gaze for).
  const Status missing = l.calibrated && !lg ? l.status : r.calibrated && !rg ? r.status : !lg ? l.status : r.status;
  // Both together (PLUGINS-SPEC 20.3): the half-way rotation of the eyes the calibration gives gaze for, on a
  // frame that has them all. With two, none when one is lost: the other alone would jump by half the vergence
  // (and a saccade detector reading it would see a saccade), and anything standing in for the lost eye would be
  // a guess. Exact: the spherical mean of the two orientations (in the head), then the head's.
  const bool all = (l.calibrated || r.calibrated) && (!l.calibrated || lg) && (!r.calibrated || rg);
  if (all && head.ok) {
    const bool both = l.calibrated && r.calibrated;
    const EyeGaze& one = l.calibrated ? l : r;
    Quaternion q;
    double t = kNaN;
    if (both) {
      const Quaternion ql = orientation_of(l);
      Quaternion qr = orientation_of(r);
      if (ql.w * qr.w + ql.x * qr.x + ql.y * qr.y + ql.z * qr.z < 0) qr = {.w = -qr.w, .x = -qr.x, .y = -qr.y, .z = -qr.z};
      const Quaternion sum{.w = ql.w + qr.w, .x = ql.x + qr.x, .y = ql.y + qr.y, .z = ql.z + qr.z};
      const double n = std::sqrt(sum.w * sum.w + sum.x * sum.x + sum.y * sum.y + sum.z * sum.z);
      q = {.w = sum.w / n, .x = sum.x / n, .y = sum.y / n, .z = sum.z / n};
    } else {
      q = orientation_of(one);
    }
    const Euler e = euler_zyx_from_quaternion(quaternion_product(head.q, q));
    const bool torsion_measured = both ? std::isfinite(l.torsion) && std::isfinite(r.torsion) : std::isfinite(one.torsion);
    if (torsion_measured) t = e.x;
    s.set(angles_, 0, {.h = e.z, .v = e.y, .t = t, .basis = both ? std::max(l.basis, r.basis) : one.basis}, Status::Good,
          both ? std::min(l.quality, r.quality) : one.quality);
  } else {
    s.write(angles_, 0, !all ? (missing == Status::Good ? Status::NotMeasured : missing) : Status::NotMeasured);
  }
  // The eyes' relative rotation, left against right, in the head's axes: h > 0 converging, v > 0 left eye higher,
  // t > 0 incyclovergence.
  if (lg && rg) {
    const Quaternion relative = quaternion_product(orientation_of(l), quaternion_inverse(orientation_of(r)));
    const Euler e = euler_zyx_from_quaternion(relative);
    const double t = std::isfinite(l.torsion) && std::isfinite(r.torsion) ? e.x : kNaN;
    s.set(vergence_, 0, {.h = e.z, .v = e.y, .t = t}, Status::Good, std::min(l.quality, r.quality));
  } else {
    s.write(vergence_, 0, missing == Status::Good ? Status::NotMeasured : missing);
  }
  if (!screen_on_) return;
  // On the screen, the same way.
  const bool ls = lg && std::isfinite(l.x) && std::isfinite(l.y), rs = rg && std::isfinite(r.x) && std::isfinite(r.y);
  if (all && (!l.calibrated || ls) && (!r.calibrated || rs)) {
    const bool both = l.calibrated && r.calibrated;
    const double x = both ? (l.x + r.x) / 2 : l.calibrated ? l.x : r.x;
    const double y = both ? (l.y + r.y) / 2 : l.calibrated ? l.y : r.y;
    const double q = both ? std::min(l.quality, r.quality) : l.calibrated ? l.quality : r.quality;
    s.write(screen_, 0, Status::Good, q).point = {x, y};
  } else {
    s.write(screen_, 0, missing == Status::Good ? Status::NotMeasured : missing);
  }
}

using Json = nlohmann::json;

Json Model::to_json() const {
  Json j = {{"id", id},         {"source", source}, {"by", by},           {"fitted_at", std::isnan(fitted_at) ? Json() : Json(fitted_at)},
            {"time", wall_time}, {"values", values}, {"quality", quality}};
  if (!run.empty()) j["run"] = run;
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
  m.run = j.value("run", "");
  return m;
}

std::string RunRecord::from() const {
  const Json f = head.value("from", Json());
  return f.is_string() ? f.get<std::string>() : std::string();
}

void ModelStore::set(Model model) {
  auto p = std::make_shared<const Model>(std::move(model));
  std::lock_guard lock(mutex_);
  models_[p->id] = std::move(p);
  prune_runs();
}

void ModelStore::update(const std::string& id, const std::function<void(Model&)>& change) {
  std::lock_guard lock(mutex_);
  auto it = models_.find(id);
  Model m;
  if (it != models_.end()) m = *it->second;
  m.id = id;
  change(m);
  models_[id] = std::make_shared<const Model>(std::move(m));
}

std::shared_ptr<const Model> ModelStore::get(const std::string& id) const {
  std::lock_guard lock(mutex_);
  const auto it = models_.find(id);
  return it == models_.end() ? nullptr : it->second;
}

std::shared_ptr<const Model> Models::get(const ModelIn& in) const {
  return store_ != nullptr && in.declared() ? store_->get(in.def()->id) : nullptr;
}

std::shared_ptr<const Model> Models::get(const ModelOut& out) const {
  return store_ != nullptr && out.declared() ? store_->get(out.def()->id) : nullptr;
}

void Models::update(const ModelOut& out, const std::function<void(Model&)>& change) const {
  if (store_ != nullptr && out.declared()) store_->update(out.def()->id, change);
}

std::vector<std::shared_ptr<const Model>> ModelStore::all() const {
  std::lock_guard lock(mutex_);
  std::vector<std::shared_ptr<const Model>> out;
  for (const auto& [id, m] : models_) out.push_back(m);
  return out;
}

void ModelStore::clear(const std::string& id) {
  std::lock_guard lock(mutex_);
  models_.erase(id);
  prune_runs();
}

void ModelStore::clear_all() {
  std::lock_guard lock(mutex_);
  models_.clear();
  runs_.clear();
}

void ModelStore::add(const StoreContents& contents) {
  std::lock_guard lock(mutex_);
  for (const auto& m : contents.models) models_[m.id] = std::make_shared<const Model>(m);
  for (const auto& r : contents.runs) runs_.emplace(r->id, r);
  prune_runs();
}

std::string ModelStore::unused_run_id(const std::string& base) const {
  std::lock_guard lock(mutex_);
  std::string id = base;
  for (int k = 2; runs_.count(id) != 0; ++k) id = base + "_" + std::to_string(k);
  return id;
}

RunPtr ModelStore::run(const std::string& id) const {
  std::lock_guard lock(mutex_);
  const auto it = runs_.find(id);
  return it == runs_.end() ? nullptr : it->second;
}

StoreContents ModelStore::contents() const {
  std::lock_guard lock(mutex_);
  StoreContents out;
  for (const auto& [id, m] : models_) out.models.push_back(*m);
  for (const auto& [id, r] : runs_) out.runs.push_back(r);
  return out;
}

void ModelStore::replace(const StoreContents& contents) {
  std::lock_guard lock(mutex_);
  models_.clear();
  runs_.clear();
  for (const auto& m : contents.models) models_[m.id] = std::make_shared<const Model>(m);
  for (const auto& r : contents.runs) runs_[r->id] = r;
  prune_runs();
}

void ModelStore::prune_runs() {
  // The runs the models point to, and those they moved on from.
  std::set<std::string> keep;
  std::vector<std::string> todo;
  for (const auto& [id, m] : models_) {
    if (!m->run.empty()) todo.push_back(m->run);
  }
  while (!todo.empty()) {
    const std::string id = std::move(todo.back());
    todo.pop_back();
    const auto it = runs_.find(id);
    if (it == runs_.end() || !keep.insert(id).second) continue;
    if (const std::string from = it->second->from(); !from.empty()) todo.push_back(from);
  }
  std::erase_if(runs_, [&](const auto& r) { return keep.count(r.first) == 0; });
}

CalibrationRegistry& CalibrationRegistry::instance() {
  static CalibrationRegistry r;
  return r;
}

CalibrationPtr CalibrationRegistry::create(const std::string& name) const {
  const auto p = find(name);
  return p ? p->create() : nullptr;
}

bool model_eye_place(const nlohmann::json& values, int eye, Vec3& place) {
  const char* key = eye_key(eye);
  if (!values.is_object() || !values.contains(key) || !values[key].is_object() || !values[key].contains("place_mm")) {
    return false;
  }
  const auto& p = values[key]["place_mm"];
  if (!p.is_array() || p.size() != 3) return false;
  place = {.x = p[0].get<double>(), .y = p[1].get<double>(), .z = p[2].get<double>()};
  return true;
}

EyePlaces eye_places(const Model* head_model) {
  EyePlaces places = usual_eye_places();
  if (head_model != nullptr) {
    for (int e = 0; e < kEyeCount; ++e) (void)model_eye_place(head_model->values, e, places[static_cast<std::size_t>(e)]);
  }
  return places;
}

double target_distance(const SettingsSnapshot& settings) {
  if (const int i = settings.index_of(kRigScreenDistance); i >= 0) {
    if (const auto* d = std::get_if<double>(&settings.value(i))) return *d;
  }
  return kDefaultDisplayDistanceMm;
}

void place_eye_targets(std::vector<TaggedSample>& samples, const SettingsSnapshot& settings, const Model* head_model) {
  const EyePlaces places = eye_places(head_model);
  const double distance = target_distance(settings);
  for (auto& t : samples) {
    for (std::size_t e = 0; e < places.size(); ++e) t.eyes[e] = eye_target(t.at, places[e], distance);
  }
}

const char* to_string(TargetEyes eyes) {
  switch (eyes) {
    case TargetEyes::Left: return "left";
    case TargetEyes::Right: return "right";
    case TargetEyes::Both: break;
  }
  return "both";
}

TargetEyes target_eyes(const std::string& name) {
  if (name == "left") return TargetEyes::Left;
  if (name == "right") return TargetEyes::Right;
  return TargetEyes::Both;
}

TargetEyes seen_by(const std::vector<TaggedSample>& samples) {
  bool left = false, right = false;
  for (const auto& t : samples) {
    left = left || sees(t.seen_by, 0);
    right = right || sees(t.seen_by, 1);
  }
  return left == right ? TargetEyes::Both : left ? TargetEyes::Left : TargetEyes::Right;
}

void keep_unseen_eye(FitResult& fit, TargetEyes eyes, const ModelStore& before) {
  if (eyes == TargetEyes::Both) return;
  const char* other = eyes == TargetEyes::Left ? "right" : "left";
  // Copied from `from`, or taken out when it has none.
  auto keep = [&](Json& into, const Json& from) {
    if (from.is_object() && from.contains(other)) into[other] = from[other];
    else if (into.is_object()) into.erase(other);
  };
  for (Model& m : fit.models) {
    const auto was = before.get(m.id);
    const Json values = was ? was->values : Json::object();
    keep(m.values, values);
    if (m.values.is_object() && m.values.contains("groups"))
      keep(m.values["groups"], values.value("groups", Json::object()));
  }
}

std::vector<Target> calibration_targets(int count, double amplitude, double aspect) {
  const double a = amplitude, b = amplitude / aspect;  // horizontally, vertically
  switch (count) {
    case 3: return {{0.0, 0.0}, {-a, 0.0}, {a, 0.0}};
    case 5: return {{0.0, 0.0}, {0.0, b}, {-a, 0.0}, {a, 0.0}, {0.0, -b}};
    case 9:
    case 13: {
      std::vector<Target> out{{0.0, 0.0}};
      for (const double v : {b, 0.0, -b}) {
        for (const double h : {-a, 0.0, a}) {
          if (h != 0 || v != 0) out.push_back({h, v});
        }
      }
      if (count == 13) {
        for (const double v : {b / 2, -b / 2}) {
          for (const double h : {-a / 2, a / 2}) out.push_back({h, v});
        }
      }
      return out;
    }
    default: return {};
  }
}

const std::vector<std::string>& calibration_target_counts() {
  static const std::vector<std::string> counts{"3", "5", "9", "13"};
  return counts;
}

const std::vector<std::string>& calibration_target_aspects() {
  static const std::vector<std::string> aspects{"1:1", "5:4", "4:3", "16:10", "16:9"};
  return aspects;
}

double aspect_ratio(const std::string& choice) {
  double w = 0, h = 0;
  char colon = 0;
  std::istringstream in(choice);
  return in >> w >> colon >> h && colon == ':' && w > 0 && h > 0 ? w / h : 1.0;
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

void register_builtin_calibrations() {
  static bool done = false;
  if (done) return;
  done = true;
  register_head_reference_calibration();
  register_eye_model_calibration();
  register_regression_calibrations();
}

}  // namespace oi
