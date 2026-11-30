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
#include "openiris/eye_population.hpp"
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

HeadForGaze head_for_gaze(const SampleBlock& s, const In<out::HeadOrientation>& head) {
  if (!head.declared() || s.layout().input_entry(head.producer(), head.input()) == nullptr) return {};  // no head step: where it is expected
  const auto h = s.get(head, 0);
  if (!h.good()) return {.ok = false, .given = true};
  return {.ok = true, .q = h->quaternion, .given = true};
}

void GazeOnScreen::place(const SampleBlock& s, const std::shared_ptr<const Model>& head_model, const SettingsSnapshot& settings,
                         const Inputs& in, NoHeadStep no_head_step) {
  distance_ = target_distance(settings);
  // Where the head model has the eyes (PLUGINS-SPEC 8.14), read once per model, and the head it found.
  if (head_model != head_model_) {
    head_model_ = head_model;
    has_place_ = {};
    found_ = Pose{};
    if (head_model) {
      for (int e = 0; e < kEyeCount; ++e) {
        const auto i = static_cast<std::size_t>(e);
        has_place_[i] = model_eye_place(head_model->values, e, model_places_[i]);
      }
      found_ = calibrated_head(head_model->values);
    }
  }
  // Else a typical head's: the subject's kind of eye's.
  if (has_place_[0] && has_place_[1]) {
    places_ = model_places_;
  } else {
    places_ = usual_eye_places(population_of(settings).eye_distance_mm());
    for (std::size_t i = 0; i < places_.size(); ++i) {
      if (has_place_[i]) places_[i] = model_places_[i];
    }
  }
  // With the head this frame: the eyes whose camera is on the world move with it.
  auto rig = settings.rig_ptr();
  if (rig != on_world_rig_ || s.layout_ptr().get() != on_world_layout_) {
    on_world_rig_ = std::move(rig);
    on_world_layout_ = s.layout_ptr().get();
    for (int e = 0; e < kEyeCount; ++e) {
      const int view = s.layout().view_of(static_cast<Eye>(e));
      on_world_[static_cast<std::size_t>(e)] =
          view >= 0 && !on_world_rig_->camera(s.info.views[static_cast<std::size_t>(view)].camera).head_fixed;
    }
  }
  head_ = head_for_gaze(s, in.orientation);
  // No head step: a calibration whose angles are in the axes of the head as it was found says so, and the head is that one.
  if (!head_.given && no_head_step == NoHeadStep::AsFound) head_.q = found_.rotation;
  const auto position = s.get(in.position, 0);
  const auto orientation = s.get(in.orientation, 0);
  if (position.good() && orientation.good()) {
    places_ = eyes_with_head_pose(places_, found_, {.rotation = orientation->quaternion, .translation = position->position}, on_world_);
  }
  // Then the slip: moved with the head when the cameras are on the world; where they were, on the head (the rig says).
  if (const auto slip = s.get(in.slip, 0); slip.good()) {
    places_ = eyes_in_world(places_, {.left_mm = slip->left, .up_mm = slip->up, .roll_deg = slip->roll,
                                      .cameras_on_head = cameras_on_head(on_world_)});
  }
}

bool GazeOnScreen::point_from(const Vec3& place, double h, double v, double& x, double& y) const {
  x = y = kNaN;
  if (!head_.ok || !std::isfinite(h) || !std::isfinite(v)) return false;
  // The screen is in the world: the head's orientation and the angles (in the head) composed (PLUGINS-SPEC 8.11), inside; then
  // where that line from the eye's place meets the screen (8.3, 8.12).
  double wh = kNaN, wv = kNaN;
  angles_of_direction(rotate(head_.q, fick_direction(h, v)), wh, wv);
  if (!eye_to_screen(wh, wv, place, distance_, x, y) || !std::isfinite(x) || !std::isfinite(y)) {
    x = y = kNaN;
    return false;
  }
  return true;
}

bool GazeOnScreen::point(int eye, double h, double v, double& x, double& y) const {
  return point_from(places_[static_cast<std::size_t>(eye)], h, v, x, y);
}

bool GazeOnScreen::point_between(double h, double v, double& x, double& y) const {
  const Vec3 between{.x = (places_[0].x + places_[1].x) / 2, .y = (places_[0].y + places_[1].y) / 2,
                     .z = (places_[0].z + places_[1].z) / 2};
  return point_from(between, h, v, x, y);
}

OrientationAngles orientation_angles(const Quaternion& orientation) {
  const Euler e = euler_zyx_from_quaternion(orientation);
  return {.h = e.z, .v = e.y, .t = e.x, .listing_torsion = listing_torsion(orientation)};
}

void BothEyesGaze::declare(Declarations& d, bool screen) {
  angles_ = d.provide<out::GazeConjugateAngles>("Both eyes together: the half-way rotation of the eyes it gives angles for, in the head, when all are measured.");
  vergence_ = d.provide<out::GazeVergence>("The eyes' relative rotation, left against right, in the head, when both eyes are measured.");
  screen_on_ = screen;
  if (screen) screen_ = d.provide<out::GazeConjugateScreenPoint>("Both eyes together, on the screen.");
}

Quaternion BothEyesGaze::orientation_of(const EyeGaze& e) {
  if (std::isfinite(e.torsion)) return fick_quaternion(e.h, e.v, e.torsion);
  return eye_orientation(fick_direction(e.h, e.v), 0.0);
}

void BothEyesGaze::write(SampleBlock& s, const std::array<EyeGaze, kEyeCount>& eyes) const {
  const EyeGaze& l = eyes[0];
  const EyeGaze& r = eyes[1];
  const bool lg = l.status == Status::Good, rg = r.status == Status::Good;
  // Why it's missing: the first eye's reason that isn't "good" (of those it gives angles for).
  const Status missing = l.calibrated && !lg ? l.status : r.calibrated && !rg ? r.status : !lg ? l.status : r.status;
  // Both together (PLUGINS-SPEC 20.3): the half-way rotation of the eyes the calibration gives angles for, on a
  // frame that has them all. With two, none when one is lost: the other alone would jump by half the vergence
  // (and a saccade detector reading it would see a saccade), and anything standing in for the lost eye would be
  // a guess. Exact: the spherical mean of the two orientations, in the head's axes.
  const bool all = (l.calibrated || r.calibrated) && (!l.calibrated || lg) && (!r.calibrated || rg);
  if (all) {
    const bool both = l.calibrated && r.calibrated;
    const EyeGaze& one = l.calibrated ? l : r;
    Quaternion q;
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
    const OrientationAngles a = orientation_angles(q);
    const bool torsion_measured = both ? std::isfinite(l.torsion) && std::isfinite(r.torsion) : std::isfinite(one.torsion);
    s.set(angles_, 0,
          {.h = a.h, .v = a.v, .t = torsion_measured ? a.t : kNaN, .listing_torsion = torsion_measured ? a.listing_torsion : kNaN},
          Status::Good, both ? std::min(l.quality, r.quality) : one.quality);
  } else {
    s.write(angles_, 0, missing == Status::Good ? Status::NotMeasured : missing);
  }
  // The eyes' relative rotation, left against right, in the head's axes: h > 0 converging, v > 0 left eye higher,
  // t > 0 incyclovergence; its Listing torsion the left eye's minus the right's (each a deviation about its own line
  // of sight from Listing's law).
  if (lg && rg) {
    const Quaternion ql = orientation_of(l), qr = orientation_of(r);
    const OrientationAngles a = orientation_angles(quaternion_product(ql, quaternion_inverse(qr)));
    const bool torsion_measured = std::isfinite(l.torsion) && std::isfinite(r.torsion);
    s.set(vergence_, 0,
          {.h = a.h, .v = a.v, .t = torsion_measured ? a.t : kNaN,
           .listing_torsion = torsion_measured ? listing_torsion(ql) - listing_torsion(qr) : kNaN},
          Status::Good);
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
