#include "openiris/calibration.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <ctime>
#include <stdexcept>

#include "openiris/clock.hpp"
#include "openiris/head_angles.hpp"
#include "openiris/plugin_loader.hpp"

namespace oi {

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
    s.set(angles_, 0, {.h = (l.h + r.h) / 2, .v = (l.v + r.v) / 2}, Status::Good, std::min(l.quality, r.quality));
  } else if (lg || rg) {
    const EyeGaze& e = lg ? l : r;
    s.set(angles_, 0, {.h = e.h, .v = e.v}, Status::Good, e.quality);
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

void CalibrationRegistry::add(CalibrationInfo info) {
  registered_by_[info.name] = registering_plugin();
  for (auto& p : plugins_) {
    if (p.name == info.name) {
      p = std::move(info);
      return;
    }
  }
  plugins_.push_back(std::move(info));
}

std::string CalibrationRegistry::plugin_of(const std::string& name) const {
  const auto it = registered_by_.find(name);
  return it == registered_by_.end() ? std::string() : it->second;
}

CalibrationPluginPtr CalibrationRegistry::create(const std::string& name) const {
  for (const auto& p : plugins_) {
    if (p.name == name) return p.create();
  }
  return nullptr;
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

const char* eye_key(int e) { return e == 0 ? "left" : "right"; }

// ---- Head reference: the head pose while looking straight ahead ----

/// Gaze from a fixed gain: degrees = pixels from the center / pixels per degree. No grid: one
/// look at the center target sets the center (oi/model/gaze_center). For quick checks, or when
/// the gain is known from the camera setup.
class GazeGainCalibration : public CalibrationPlugin {
 public:
  [[nodiscard]] std::string name() const override { return "gaze.gain"; }

  void declare(Declarations& d) override {
    d.describe("Fixed gain",
               "Where each eye looks, in degrees, from a gain set by hand (pixels per degree) and one look at the "
               "center target. For quick checks, or when the gain is known from the camera setup; the 3D eye model "
               "or a regression on targets is more accurate.",
               "Linear: h = (x - x0) / gain_h, v = -(y - y0) / gain_v per eye, from the pupil center; x0, y0 are the "
               "median pupil center while the subject looks at the center target. Ignores the sine of the rotation "
               "and any cross terms: good within about 10 degrees.");
    Settings& s = d.settings();
    gain_h_ = Param<double>{s.declare_double(d.prefix() + "horizontal", 10, 0.1, 1000, "px/deg",
                                             "Pupil movement in the image per degree of horizontal eye rotation.")};
    gain_v_ = Param<double>{s.declare_double(d.prefix() + "vertical", 10, 0.1, 1000, "px/deg",
                                             "Pupil movement in the image per degree of vertical eye rotation.")};
    mirror_ = Param<bool>{s.declare_bool(d.prefix() + "mirror", false,
                                         "The image is mirrored: the pupil moves left in the image when the eye turns "
                                         "to the subject's right (a camera in front of the subject, not through a "
                                         "mirror).")};
    collect_ = Param<double>{s.declare_double(d.prefix() + "collect", 0.8, 0.1, 5, "s",
                                              "How long the pupil is averaged at the center target.")};
    center_ = d.require<out::PupilCenter>("Per eye.");
    d.reads_model("oi/model/gaze_center", "Where the pupil is looking straight ahead.");
    gaze_ = d.provide<out::GazeAngles>("Horizontal and vertical angle per eye, deg.");
    both_.declare(d, false);
    d.procedure({"center",
                 "Calibrate, 1 target",
                 "One look at the center target.",
                 {{"oi/pupil/center", "At the center target."}, {"targets", "The center target."}},
                 {{"oi/model/gaze_center", "The pupil's center looking straight ahead, per eye."}}});
  }

  /// The pupil center of an eye, if tracked and good.
  bool pupil(const SampleBlock& s, int eye, double& x, double& y, bool& tracked) const {
    const int view = s.layout().view_of(static_cast<Eye>(eye));
    tracked = view >= 0 && s.info.views[static_cast<std::size_t>(view)].tracked;
    if (!tracked) return false;
    const auto c = s.get(center_, view);
    if (!c.good()) return false;
    x = c->center.x;
    y = c->center.y;
    return true;
  }

  [[nodiscard]] std::vector<ProcedureInfo> procedures(const SettingsSnapshot& s) const override {
    ProcedureInfo p;
    p.id = "center";
    p.name = "Calibrate, 1 target";
    p.description = "Look at the center target.";
    p.targets = {{0.0, 0.0}};
    p.settle_seconds = 0.4;
    p.collect_seconds = s.get(collect_);
    return {p};
  }

  FitResult fit(const std::string&, const std::vector<TaggedSample>& samples, const ModelStore&,
                const SettingsSnapshot&) override {
    FitResult result;
    Model m;
    m.id = "oi/model/gaze_center";
    m.source = "fitted";
    m.by = "gaze.gain: Calibrate, 1 target";
    std::string missing;
    for (int e = 0; e < kEyeCount; ++e) {
      std::vector<double> xs, ys;
      for (const auto& t : samples) {
        double x = 0, y = 0;
        bool tracked = false;
        if (!pupil(*t.sample, e, x, y, tracked)) continue;
        xs.push_back(x);
        ys.push_back(y);
      }
      if (xs.size() < 5) {
        missing += std::string(missing.empty() ? "" : ", ") + eye_key(e);
        continue;
      }
      m.values[eye_key(e)] = {{"x", median(xs)}, {"y", median(ys)}};
      m.quality["samples"][eye_key(e)] = xs.size();
    }
    if (m.values.is_null()) {
      result.message = "no pupil at the center target";
      return result;
    }
    result.ok = true;
    result.message = missing.empty() ? "gaze center set" : "gaze center set; no pupil for the " + missing + " eye";
    result.models.push_back(std::move(m));
    return result;
  }

  void apply(SampleBlock& s, const ModelStore& models, const SettingsSnapshot& settings) override {
    const auto model = models.get("oi/model/gaze_center");
    if (model.get() != decoded_.get()) {
      decoded_ = model;
      for (int e = 0; e < kEyeCount; ++e) {
        Center& c = centers_[static_cast<std::size_t>(e)];
        c.valid = model && model->values.contains(eye_key(e));
        if (c.valid) {
          c.x = model->values[eye_key(e)].value("x", 0.0);
          c.y = model->values[eye_key(e)].value("y", 0.0);
        }
      }
    }
    const double gh = settings.get(gain_h_) * (settings.get(mirror_) ? -1.0 : 1.0);
    const double gv = settings.get(gain_v_);
    std::array<BothEyesGaze::EyeGaze, kEyeCount> both{};
    for (int e = 0; e < kEyeCount; ++e) {
      const Center& c = centers_[static_cast<std::size_t>(e)];
      if (!c.valid) continue;
      double x = 0, y = 0;
      bool tracked = false;
      if (!pupil(s, e, x, y, tracked)) {
        both[static_cast<std::size_t>(e)].status = tracked ? Status::NoPupil : Status::NotMeasured;
        s.write(gaze_, e, both[static_cast<std::size_t>(e)].status);
        continue;
      }
      // Image y grows downward; v is + up.
      const double h = (x - c.x) / gh, v = -(y - c.y) / gv;
      s.set(gaze_, e, {.h = h, .v = v}, Status::Good);
      both[static_cast<std::size_t>(e)] = {.status = Status::Good, .h = h, .v = v};
    }
    both_.write(s, both);  // both eyes together, and the vergence (PLUGINS-SPEC 20)
  }

 private:
  struct Center {
    bool valid = false;
    double x = 0, y = 0;
  };
  Param<double> gain_h_, gain_v_, collect_;
  Param<bool> mirror_;
  In<out::PupilCenter> center_;
  Out<out::GazeAngles> gaze_;
  BothEyesGaze both_;
  std::shared_ptr<const Model> decoded_;
  std::array<Center, kEyeCount> centers_{};
};

class HeadReferenceCalibration : public CalibrationPlugin {
 public:
  [[nodiscard]] std::string name() const override { return "head.reference"; }

  void declare(Declarations& d) override {
    d.describe("Head reference",
               "The head's pose relative to a moment looking straight ahead, so head angles start at zero. Needs a "
               "camera that sees the face, a headset that tracks the head (Varjo), or Head fixed.",
               "The median head yaw, pitch and roll over the collection period is the reference; applied by "
               "subtracting the angles (good for small rotations).");
    collect_ = Param<double>{d.settings().declare_double(d.prefix() + "collect", 0.5, 0.1, 5, "s",
                                                         "How long the head is averaged while looking straight ahead.")};
    orientation_ = d.require<out::HeadOrientation>("From a face stage, a headset (head.varjo), or Head fixed.");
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
      result.message = "no head pose: this needs a camera that sees the face, a headset, or Head fixed";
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
  r.add({"gaze.gain", "Gaze from a fixed gain and one look at the center.",
         [] { return std::make_unique<GazeGainCalibration>(); }});
  r.add({"head.reference", "Head pose relative to looking straight ahead.",
         [] { return std::make_unique<HeadReferenceCalibration>(); }});
  register_eye_model_calibration();
  register_regression_calibrations();
}

}  // namespace oi
