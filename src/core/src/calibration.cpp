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

using Json = nlohmann::json;

Json Model::to_json() const {
  return {{"id", id},         {"source", source}, {"by", by},           {"fitted_at", std::isnan(fitted_at) ? Json() : Json(fitted_at)},
          {"time", wall_time}, {"values", values}, {"quality", quality}};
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
  return m;
}

void ModelStore::set(Model model) {
  auto p = std::make_shared<const Model>(std::move(model));
  std::lock_guard lock(mutex_);
  models_[p->id] = std::move(p);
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

// ---- Gaze from the pupil: a second-order polynomial fitted on targets ----

/// The terms of the polynomial at a normalized point.
std::array<double, 6> terms(double x, double y) { return {1.0, x, y, x * y, x * x, y * y}; }

/// Least squares: rows of terms → values. False if singular.
bool solve6(const std::vector<std::array<double, 6>>& a, const std::vector<double>& b, std::array<double, 6>& out) {
  double m[6][7] = {};
  for (std::size_t r = 0; r < a.size(); ++r) {
    for (int i = 0; i < 6; ++i) {
      for (int j = 0; j < 6; ++j) m[i][j] += a[r][static_cast<std::size_t>(i)] * a[r][static_cast<std::size_t>(j)];
      m[i][6] += a[r][static_cast<std::size_t>(i)] * b[r];
    }
  }
  for (int c = 0; c < 6; ++c) {
    int pivot = c;
    for (int r = c + 1; r < 6; ++r) {
      if (std::abs(m[r][c]) > std::abs(m[pivot][c])) pivot = r;
    }
    if (std::abs(m[pivot][c]) < 1e-12) return false;
    for (int k = 0; k < 7; ++k) std::swap(m[c][k], m[pivot][k]);
    for (int r = 0; r < 6; ++r) {
      if (r == c) continue;
      const double f = m[r][c] / m[c][c];
      for (int k = c; k < 7; ++k) m[r][k] -= f * m[c][k];
    }
  }
  for (int i = 0; i < 6; ++i) out[static_cast<std::size_t>(i)] = m[i][6] / m[i][i];
  return true;
}

class GazePolyCalibration : public CalibrationPlugin {
 public:
  [[nodiscard]] std::string name() const override { return "gaze.poly"; }

  void declare(Declarations& d) override {
    d.describe("Gaze (targets)",
               "Where each eye looks, in degrees, after the subject looks at a grid of targets. The standard "
               "calibration for a head-fixed setup.",
               "Second-order polynomial (1, x, y, xy, x², y²) per eye and axis, from the median pupil center (or "
               "pupil-glint vector) at each target to the target's angles; least squares on normalized inputs. "
               "Applied every sample.");
    Settings& s = d.settings();
    grid_ = Param<int>{s.declare_int("calibration.gaze.grid", 3, 3, 7, "",
                                     "Targets per row and column: 3 gives 9 targets, 5 gives 25.")};
    amplitude_ = Param<double>{s.declare_double("calibration.gaze.amplitude", 10, 1, 40, "deg",
                                                "How far the outer targets are from the center.")};
    settle_ = Param<double>{s.declare_double("calibration.gaze.settle", 0.6, 0.05, 5, "s",
                                             "After a target appears, time for the eye to get there before collecting.")};
    collect_ = Param<double>{s.declare_double("calibration.gaze.collect", 0.8, 0.05, 10, "s", "Collected per target.")};
    use_glints_ = Param<bool>{s.declare_bool("calibration.gaze.use_glints", false,
                                             "Use the pupil-to-glint vector instead of the pupil center: tolerates small "
                                             "movements of the camera relative to the head.")};
    center_ = d.require<out::PupilCenter>("Per eye.");
    glints_ = d.can_use<out::GlintsPoints>("With use_glints: the pupil-to-glint vector.");
    d.reads_model("oi/model/gaze", "The fitted polynomial.");
    gaze_ = d.provide<out::GazeAngles>("Horizontal and vertical angle per eye (Fick), deg.");
    d.procedure({"grid",
                 "Fit gaze model",
                 "Targets on a grid (9 by default); the subject looks at each until it moves.",
                 {{"oi/pupil/center", "At each target."},
                  {"oi/glints/points", "With use_glints.", false},
                  {"targets", "Where each target was."}},
                 {{"oi/model/gaze", "The polynomial per eye, and its error at the targets."}}});
  }

  [[nodiscard]] std::vector<ProcedureInfo> procedures(const SettingsSnapshot& s) const override {
    ProcedureInfo p;
    p.id = "grid";
    const int n = s.get(grid_);
    p.name = "Fit gaze model, " + std::to_string(n * n) + " targets";
    p.description = "Look at each target until it moves.";
    p.targets = grid_targets(n, s.get(amplitude_));
    p.settle_seconds = s.get(settle_);
    p.collect_seconds = s.get(collect_);
    return {p};
  }

  /// What the polynomial reads for an eye: the pupil center, or the pupil-to-glint vector. False
  /// if unusable.
  bool input(const SampleBlock& s, int eye, bool glints, double& x, double& y) const {
    const int view = s.layout().view_of(static_cast<Eye>(eye));
    if (view < 0 || !s.info.views[static_cast<std::size_t>(view)].tracked) return false;
    const auto c = s.get(center_, view);
    if (!c.good()) return false;
    x = c->center.x;
    y = c->center.y;
    if (glints) {
      const auto g = s.get(glints_, view);
      if (!g || g->glints.count < 1) return false;
      x -= g->glints.items[0].position.x;
      y -= g->glints.items[0].position.y;
    }
    return !std::isnan(x) && !std::isnan(y);
  }
  static bool tracked(const SampleBlock& s, int eye) {
    const int view = s.layout().view_of(static_cast<Eye>(eye));
    return view >= 0 && s.info.views[static_cast<std::size_t>(view)].tracked;
  }

  FitResult fit(const std::string&, const std::vector<TaggedSample>& samples, const ModelStore&,
                const SettingsSnapshot& s) override {
    FitResult result;
    const bool glints = s.get(use_glints_);
    Model m;
    m.id = "oi/model/gaze";
    m.source = "fitted";
    m.by = "gaze.poly";
    m.values = Json::object();
    m.quality = {{"error_deg", Json::object()}, {"max_error_deg", Json::object()}};
    std::string summary;
    for (int e = 0; e < kEyeCount; ++e) {
      // The median input at each target: robust to blinks and the eye arriving late.
      std::map<int, std::pair<std::vector<double>, std::vector<double>>> per_target;
      std::map<int, Target> where;
      for (const auto& t : samples) {
        double x = 0, y = 0;
        if (!input(*t.sample, e, glints, x, y)) continue;
        per_target[t.target].first.push_back(x);
        per_target[t.target].second.push_back(y);
        where[t.target] = t.at;
      }
      std::vector<double> xs, ys, hs, vs;
      for (auto& [k, xy] : per_target) {
        if (xy.first.size() < 3) continue;
        xs.push_back(median(xy.first));
        ys.push_back(median(xy.second));
        hs.push_back(where[k].h);
        vs.push_back(where[k].v);
      }
      if (xs.size() < 6) {
        summary += std::string(summary.empty() ? "" : "; ") + eye_key(e) + ": too few targets seen (" +
                   std::to_string(xs.size()) + " of at least 6)";
        continue;
      }
      // Normalized inputs, for a well-conditioned fit.
      double mx = 0, my = 0;
      for (std::size_t i = 0; i < xs.size(); ++i) {
        mx += xs[i];
        my += ys[i];
      }
      mx /= static_cast<double>(xs.size());
      my /= static_cast<double>(ys.size());
      double scale = 0;
      for (std::size_t i = 0; i < xs.size(); ++i) scale = std::max({scale, std::abs(xs[i] - mx), std::abs(ys[i] - my)});
      if (scale <= 0) scale = 1;
      std::vector<std::array<double, 6>> rows;
      for (std::size_t i = 0; i < xs.size(); ++i) rows.push_back(terms((xs[i] - mx) / scale, (ys[i] - my) / scale));
      std::array<double, 6> ch{}, cv{};
      if (!solve6(rows, hs, ch) || !solve6(rows, vs, cv)) {
        summary += std::string(summary.empty() ? "" : "; ") + eye_key(e) + ": the targets don't separate";
        continue;
      }
      double sum2 = 0, worst = 0;
      for (std::size_t i = 0; i < rows.size(); ++i) {
        double h = 0, v = 0;
        for (std::size_t k = 0; k < 6; ++k) {
          h += ch[k] * rows[i][k];
          v += cv[k] * rows[i][k];
        }
        const double d = std::hypot(h - hs[i], v - vs[i]);
        sum2 += d * d;
        worst = std::max(worst, d);
      }
      const double rms = std::sqrt(sum2 / static_cast<double>(rows.size()));
      m.values[eye_key(e)] = {{"input", glints ? "pupil-glint" : "pupil"}, {"mx", mx}, {"my", my}, {"scale", scale},
                              {"h", ch},       {"v", cv},                           {"targets", rows.size()}};
      m.quality["error_deg"][eye_key(e)] = rms;
      m.quality["max_error_deg"][eye_key(e)] = worst;
      char buf[96];
      std::snprintf(buf, sizeof buf, "%s %.2f°", eye_key(e), rms);
      summary += std::string(summary.empty() ? "" : ", ") + buf;
    }
    if (m.values.empty()) {
      result.message = summary;
      return result;
    }
    result.ok = true;
    result.message = "gaze error " + summary;
    result.models.push_back(std::move(m));
    return result;
  }

  void apply(SampleBlock& s, const ModelStore& models, const SettingsSnapshot&) override {
    const auto model = models.get("oi/model/gaze");
    if (model.get() != decoded_.get()) decode(model);
    for (int e = 0; e < kEyeCount; ++e) {
      const Coeffs& c = coeffs_[static_cast<std::size_t>(e)];
      if (!c.valid) continue;
      double x = 0, y = 0;
      if (!input(s, e, c.glints, x, y)) {
        s.write(gaze_, e, tracked(s, e) ? Status::NoPupil : Status::NotMeasured);
        continue;
      }
      const auto t = terms((x - c.mx) / c.scale, (y - c.my) / c.scale);
      double h = 0, v = 0;
      for (std::size_t k = 0; k < 6; ++k) {
        h += c.h[k] * t[k];
        v += c.v[k] * t[k];
      }
      s.set(gaze_, e, {.h = h, .v = v}, Status::Good);
    }
  }

 private:
  struct Coeffs {
    bool valid = false;
    bool glints = false;
    double mx = 0, my = 0, scale = 1;
    std::array<double, 6> h{}, v{};
  };

  // Reads the model's coefficients once per model (not per sample).
  void decode(const std::shared_ptr<const Model>& model) {
    decoded_ = model;
    for (int e = 0; e < kEyeCount; ++e) {
      Coeffs c;
      if (model && model->values.contains(eye_key(e))) {
        const Json& v = model->values[eye_key(e)];
        c.valid = true;
        c.glints = v.value("input", "pupil") == "pupil-glint";
        c.mx = v.value("mx", 0.0);
        c.my = v.value("my", 0.0);
        c.scale = v.value("scale", 1.0);
        for (std::size_t k = 0; k < 6; ++k) {
          c.h[k] = v["h"][k].get<double>();
          c.v[k] = v["v"][k].get<double>();
        }
      }
      coeffs_[static_cast<std::size_t>(e)] = c;
    }
  }

  Param<int> grid_;
  Param<double> amplitude_, settle_, collect_;
  Param<bool> use_glints_;
  In<out::PupilCenter> center_;
  In<out::GlintsPoints> glints_;
  Out<out::GazeAngles> gaze_;
  std::shared_ptr<const Model> decoded_;
  std::array<Coeffs, kEyeCount> coeffs_{};
};

// ---- Head reference: the head pose while looking straight ahead ----

/// Gaze from a fixed gain: degrees = pixels from the center / pixels per degree. No grid: one
/// look at the center target sets the center (oi/model/gaze_center). For quick checks, or when
/// the gain is known from the camera setup.
class GazeGainCalibration : public CalibrationPlugin {
 public:
  [[nodiscard]] std::string name() const override { return "gaze.gain"; }

  void declare(Declarations& d) override {
    d.describe("Gaze (fixed gain)",
               "Where each eye looks, in degrees, from a gain set by hand (pixels per degree) and one look at the "
               "center target. For quick checks, or when the gain is known from the camera setup; Gaze (targets) is "
               "more accurate.",
               "Linear: h = (x - x0) / gain_h, v = -(y - y0) / gain_v per eye, from the pupil center; x0, y0 are the "
               "median pupil center while the subject looks at the center target. Ignores the sine of the rotation "
               "and any cross terms: good within about 10 degrees.");
    Settings& s = d.settings();
    gain_h_ = Param<double>{s.declare_double("calibration.gain.horizontal", 10, 0.1, 1000, "px/deg",
                                             "Pupil movement in the image per degree of horizontal eye rotation.")};
    gain_v_ = Param<double>{s.declare_double("calibration.gain.vertical", 10, 0.1, 1000, "px/deg",
                                             "Pupil movement in the image per degree of vertical eye rotation.")};
    mirror_ = Param<bool>{s.declare_bool("calibration.gain.mirror", false,
                                         "The image is mirrored: the pupil moves left in the image when the eye turns "
                                         "to the subject's right (a camera in front of the subject, not through a "
                                         "mirror).")};
    collect_ = Param<double>{s.declare_double("calibration.gain.collect", 0.8, 0.1, 5, "s",
                                              "How long the pupil is averaged at the center target.")};
    center_ = d.require<out::PupilCenter>("Per eye.");
    d.reads_model("oi/model/gaze_center", "Where the pupil is looking straight ahead.");
    gaze_ = d.provide<out::GazeAngles>("Horizontal and vertical angle per eye, deg.");
    d.procedure({"center",
                 "Set gaze center",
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
    p.name = "Set gaze center";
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
    m.by = "gaze.gain: Set gaze center";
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
    for (int e = 0; e < kEyeCount; ++e) {
      const Center& c = centers_[static_cast<std::size_t>(e)];
      if (!c.valid) continue;
      double x = 0, y = 0;
      bool tracked = false;
      if (!pupil(s, e, x, y, tracked)) {
        s.write(gaze_, e, tracked ? Status::NoPupil : Status::NotMeasured);
        continue;
      }
      // Image y grows downward; v is + up.
      s.set(gaze_, e, {.h = (x - c.x) / gh, .v = -(y - c.y) / gv}, Status::Good);
    }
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
  std::shared_ptr<const Model> decoded_;
  std::array<Center, kEyeCount> centers_{};
};

class HeadReferenceCalibration : public CalibrationPlugin {
 public:
  [[nodiscard]] std::string name() const override { return "head.reference"; }

  void declare(Declarations& d) override {
    d.describe("Head reference",
               "The head's pose relative to a moment looking straight ahead, so head angles start at zero. Needs a "
               "camera that sees the face, or Head fixed.",
               "The median head yaw, pitch and roll over the collection period is the reference; applied by "
               "subtracting the angles (good for small rotations).");
    collect_ = Param<double>{d.settings().declare_double("calibration.head.collect", 0.5, 0.1, 5, "s",
                                                         "How long the head is averaged while looking straight ahead.")};
    orientation_ = d.require<out::HeadOrientation>("From a face stage, or Head fixed.");
    d.reads_model("oi/model/head_reference", "The reference.");
    relative_ = d.provide<out::HeadRelative>("Yaw, pitch, roll relative to the reference, deg.");
    d.procedure({"reset",
                 "Reset head reference",
                 "Half a second looking straight ahead, head at rest.",
                 {{"oi/head/orientation", "While looking straight ahead."}},
                 {{"oi/model/head_reference", "Yaw, pitch and roll at rest."}}});
  }

  [[nodiscard]] std::vector<ProcedureInfo> procedures(const SettingsSnapshot& s) const override {
    ProcedureInfo p;
    p.id = "reset";
    p.name = "Reset head reference";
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
      result.message = "no head pose: this needs a camera that sees the face";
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
  r.add({"gaze.poly", "Gaze from the pupil, fitted on a grid of targets.",
         [] { return std::make_unique<GazePolyCalibration>(); }});
  r.add({"gaze.gain", "Gaze from a fixed gain and one look at the center.",
         [] { return std::make_unique<GazeGainCalibration>(); }});
  r.add({"head.reference", "Head pose relative to looking straight ahead.",
         [] { return std::make_unique<HeadReferenceCalibration>(); }});
  register_eye_model_calibration();
  register_ridge_calibration();
}

}  // namespace oi
