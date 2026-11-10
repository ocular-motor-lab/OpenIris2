// gaze.ridge: gaze on the screen straight from a feature vector (PLUGINS-SPEC 16.4), as SaccadeJS
// (de Leeuw et al.) calibrates its eye network. No model of the eye and no angles: a linear map,
// fitted on this subject, from the embedding (oi/eyes/embedding) to where the targets were on the
// screen (mm from its center). Ridge regression, every frame one example, weighted by the frame's
// usability, no intercept (the screen's center is the zero), penalty 3: SaccadeJS's defaults.
//
// The map is valid for the network it was fitted on (named by its file's SHA-256 in the model; it
// won't apply another network's numbers), the screen distance of the calibration, and the head
// where it was then.
#include <algorithm>
#include <cmath>
#include <map>
#include <string>
#include <vector>

#include "openiris/calibration.hpp"
#include "openiris/log.hpp"
#include "openiris/model_files.hpp"
#include "openiris/outputs.hpp"
#include "saccadejs.hpp"

namespace oi {

using Json = nlohmann::json;

namespace {

constexpr double kDeg = 3.14159265358979323846 / 180.0;
constexpr double kRidgeEps = 1e-7;  // as SaccadeJS: sqrt(w + eps), so a weight of 0 still counts a little

struct Row {
  const float* e = nullptr;
  double w = 1;
  double x = 0, y = 0;  // target, mm
  int target = -1;
};

// Weighted ridge without intercept, solved by Cholesky: (Xᵀ W X + λ I) k = Xᵀ W y, for x and y.
bool solve_ridge(const std::vector<Row>& rows, int d, double lambda, std::vector<double>& kx, std::vector<double>& ky,
                 int skip_target = -1) {
  const auto n = static_cast<std::size_t>(d);
  std::vector<double> a(n * n, 0.0), bx(n, 0.0), by(n, 0.0), xw(n);
  std::size_t used = 0;
  for (const Row& r : rows) {
    if (r.target == skip_target) continue;
    ++used;
    const double s = std::sqrt(std::max(0.0, r.w) + kRidgeEps);
    for (std::size_t i = 0; i < n; ++i) xw[i] = r.e[i] * s;
    for (std::size_t i = 0; i < n; ++i) {
      const double v = xw[i];
      if (v == 0) continue;
      for (std::size_t j = i; j < n; ++j) a[i * n + j] += v * xw[j];
      bx[i] += v * r.x * s;
      by[i] += v * r.y * s;
    }
  }
  if (used == 0) return false;
  for (std::size_t i = 0; i < n; ++i) {
    a[i * n + i] += lambda;
    for (std::size_t j = 0; j < i; ++j) a[i * n + j] = a[j * n + i];
  }
  for (std::size_t i = 0; i < n; ++i) {  // A = L Lᵀ, in place
    for (std::size_t j = 0; j <= i; ++j) {
      double sum = a[i * n + j];
      for (std::size_t k = 0; k < j; ++k) sum -= a[i * n + k] * a[j * n + k];
      if (i == j) {
        if (sum <= 0) return false;
        a[i * n + i] = std::sqrt(sum);
      } else {
        a[i * n + j] = sum / a[j * n + j];
      }
    }
  }
  auto solve = [&](const std::vector<double>& b, std::vector<double>& out) {
    std::vector<double> y(n);
    for (std::size_t i = 0; i < n; ++i) {
      double s = b[i];
      for (std::size_t k = 0; k < i; ++k) s -= a[i * n + k] * y[k];
      y[i] = s / a[i * n + i];
    }
    out.assign(n, 0.0);
    for (std::size_t ii = n; ii-- > 0;) {
      double s = y[ii];
      for (std::size_t k = ii + 1; k < n; ++k) s -= a[k * n + ii] * out[k];
      out[ii] = s / a[ii * n + ii];
    }
  };
  solve(bx, kx);
  solve(by, ky);
  return true;
}

double dot(const float* e, const std::vector<double>& k) {
  double s = 0;
  for (std::size_t i = 0; i < k.size(); ++i) s += e[i] * k[i];
  return s;
}

std::string current_network_sha() {
  for (const auto& f : model_files()) {
    if (f.plugin == "eyes.saccadejs") return f.sha256;
  }
  return {};
}

class GazeRidgeCalibration : public CalibrationPlugin {
 public:
  [[nodiscard]] std::string name() const override { return "gaze.ridge"; }

  void declare(Declarations& d) override {
    d.describe("Gaze on the screen (webcam)",
               "Where the subject looks on the screen, from a webcam network's numbers, after they look at targets. "
               "No model of the eye: valid for this screen distance and while the head stays where it was during the "
               "calibration.",
               "Ridge regression (SaccadeJS's method, de Leeuw et al.) from oi/eyes/embedding to the targets' positions "
               "on the screen (mm from its center, from calibration.display.distance), no intercept, every frame one "
               "example weighted by its quality, penalty lambda. Quality: RMS error over the frames, and each target "
               "predicted by a fit without it (leave-one-target-out), mm and deg. Applied every sample, only to the "
               "network it was fitted on (its SHA-256).");
    Settings& s = d.settings();
    targets_ = Param<std::string>{s.declare_choice("calibration.ridge.targets", "13", {"9", "13", "25"},
                                                   "How many targets: 9 (3 x 3), 13 (3 x 3 and 4 between, as SaccadeJS) "
                                                   "or 25 (5 x 5).")};
    amplitude_ = Param<double>{s.declare_double("calibration.ridge.amplitude", 10, 1, 40, "deg",
                                                "How far the outer targets are from the center.")};
    settle_ = Param<double>{s.declare_double("calibration.ridge.settle", 1.0, 0.05, 5, "s",
                                             "After a target appears, time for the eyes to get there before collecting.")};
    collect_ = Param<double>{s.declare_double("calibration.ridge.collect", 0.5, 0.05, 10, "s", "Collected per target.")};
    lambda_ = Param<double>{s.declare_double("calibration.ridge.lambda", 3, 0.001, 1000, "",
                                             "Ridge penalty: larger keeps the fit simpler (SaccadeJS's default is 3).")};
    weighting_ = Param<std::string>{s.declare_choice("calibration.ridge.weighting", "model", {"model", "uniform"},
                                                     "Weight each frame by the network's usability rating (model), or "
                                                     "count every frame the same (uniform).")};
    distance_ = Param<double>{s.declare_double("calibration.display.distance", 600, 100, 5000, "mm",
                                               "From the subject's eyes to the screen.")};
    embedding_ = d.require<out::EyesEmbedding>("Both eyes, every frame.");
    d.reads_model("oi/model/gaze_ridge", "The fitted map, and the network it belongs to.");
    gaze_ = d.provide<out::GazeBinocularScreenPoint>("Where both eyes look on the screen, mm from its center.");
    d.procedure({"grid",
                 "Fit gaze on the screen",
                 "Targets on the screen (13 by default); the subject looks at each until it moves.",
                 {{"oi/eyes/embedding", "Every frame at each target."}, {"targets", "Where each target was."}},
                 {{"oi/model/gaze_ridge", "The map from the network's numbers to the screen, and its errors."}}});
  }

  [[nodiscard]] std::vector<ProcedureInfo> procedures(const SettingsSnapshot& s) const override {
    ProcedureInfo p;
    p.id = "grid";
    const std::string n = s.get(targets_);
    const double a = s.get(amplitude_);
    p.targets = grid_targets(n == "25" ? 5 : 3, a);
    if (n == "13") {
      for (double h : {-a / 2, a / 2}) {
        for (double v : {a / 2, -a / 2}) p.targets.push_back({h, v});
      }
    }
    p.name = "Fit gaze on the screen, " + std::to_string(p.targets.size()) + " targets";
    p.description = "Look at each target until it moves.";
    p.settle_seconds = s.get(settle_);
    p.collect_seconds = s.get(collect_);
    return {p};
  }

  FitResult fit(const std::string&, const std::vector<TaggedSample>& samples, const ModelStore&,
                const SettingsSnapshot& s) override {
    FitResult result;
    const double distance = s.get(distance_);
    const double lambda = s.get(lambda_);
    const bool weighted = s.get(weighting_) == "model";
    std::vector<Row> rows;
    int d = -1;
    std::map<int, std::pair<double, double>> where;
    for (const auto& t : samples) {
      const auto e = t.sample->get(embedding_);
      if (!e.good() || e->values.count <= 0) continue;
      if (d < 0) d = e->values.count;
      if (e->values.count != d) {
        result.message = "the network's output length changed during the calibration (" + std::to_string(d) + " vs " +
                         std::to_string(e->values.count) + ")";
        return result;
      }
      Row r;
      r.e = e->values.values.data();
      const double q = e.header->quality;
      r.w = weighted && !std::isnan(q) ? q : 1.0;
      r.x = distance * std::tan(t.at.h * kDeg);  // screen mm, x right
      r.y = distance * std::tan(t.at.v * kDeg);  // y up
      r.target = t.target;
      where[t.target] = {r.x, r.y};
      rows.push_back(r);
    }
    if (where.size() < 5) {
      result.message = "too few targets with the eyes seen (" + std::to_string(where.size()) + " of at least 5)";
      return result;
    }
    std::vector<double> kx, ky;
    if (!solve_ridge(rows, d, lambda, kx, ky)) {
      result.message = "the fit failed (no usable frames)";
      return result;
    }
    // Errors over the frames used, and each target predicted by a fit without it: the honest one.
    double sum2 = 0;
    for (const Row& r : rows) sum2 += std::pow(dot(r.e, kx) - r.x, 2) + std::pow(dot(r.e, ky) - r.y, 2);
    const double rms_mm = std::sqrt(sum2 / static_cast<double>(rows.size()));
    double loo2 = 0;
    int loo_n = 0;
    for (const auto& [target, xy] : where) {
      std::vector<double> lx, ly;
      if (!solve_ridge(rows, d, lambda, lx, ly, target)) continue;
      double mx = 0, my = 0;
      int k = 0;
      for (const Row& r : rows) {
        if (r.target != target) continue;
        mx += dot(r.e, lx);
        my += dot(r.e, ly);
        ++k;
      }
      if (k == 0) continue;
      loo2 += std::pow(mx / k - xy.first, 2) + std::pow(my / k - xy.second, 2);
      ++loo_n;
    }
    const double loo_mm = loo_n > 0 ? std::sqrt(loo2 / loo_n) : kNaN;
    const auto to_deg = [&](double mm) { return std::atan(mm / distance) / kDeg; };

    Model m;
    m.id = "oi/model/gaze_ridge";
    m.source = "fitted";
    m.by = "gaze.ridge";
    Json network = Json::object();
    for (const auto& f : model_files()) {
      if (f.plugin == "eyes.saccadejs") network = {{"name", f.name}, {"version", f.version}, {"sha256", f.sha256}};
    }
    m.values = {{"dim", d},
                {"lambda", lambda},
                {"weighting", weighted ? "model" : "uniform"},
                {"fit", "frames"},
                {"distance_mm", distance},
                {"kernel_x", kx},
                {"kernel_y", ky},
                {"network", network},
                {"frames", rows.size()},
                {"targets", where.size()}};
    m.quality = {{"rms_error_mm", rms_mm},
                 {"rms_error_deg", to_deg(rms_mm)},
                 {"leave_one_out_error_mm", loo_mm},
                 {"leave_one_out_error_deg", to_deg(loo_mm)}};
    result.ok = true;
    char buf[200];
    std::snprintf(buf, sizeof buf,
                  "%zu targets, %zu frames: error %.1f mm (%.1f°); on a target left out of the fit %.1f mm (%.1f°)",
                  where.size(), rows.size(), rms_mm, to_deg(rms_mm), loo_mm, to_deg(loo_mm));
    result.message = buf;
    result.models.push_back(std::move(m));
    return result;
  }

  void apply(SampleBlock& s, const ModelStore& models, const SettingsSnapshot&) override {
    const auto model = models.get("oi/model/gaze_ridge");
    if (model.get() != decoded_.get()) decode(model);
    if (!valid_) return;
    const auto e = s.get(embedding_);
    if (!e.good() || e->values.count != static_cast<int>(kx_.size())) {
      s.write(gaze_, 0, e ? e.status() : Status::NotMeasured);
      return;
    }
    const float* v = e->values.values.data();
    s.set(gaze_, 0, {.point = {dot(v, kx_), dot(v, ky_)}}, Status::Good, e.header->quality);
  }

 private:
  // Once per model, not per sample.
  void decode(const std::shared_ptr<const Model>& model) {
    decoded_ = model;
    valid_ = false;
    if (!model) return;
    const Json& v = model->values;
    kx_ = v.value("kernel_x", std::vector<double>{});
    ky_ = v.value("kernel_y", std::vector<double>{});
    const std::string fitted_on = v.contains("network") ? v["network"].value("sha256", "") : "";
    const std::string running = current_network_sha();
    if (!fitted_on.empty() && !running.empty() && fitted_on != running) {
      log_warning("gaze.ridge", "the gaze map was fitted on another network (" + fitted_on.substr(0, 12) + ", now " +
                                    running.substr(0, 12) + "): not applied; calibrate again");
      return;
    }
    valid_ = !kx_.empty() && kx_.size() == ky_.size();
  }

  Param<std::string> targets_, weighting_;
  Param<double> amplitude_, settle_, collect_, lambda_, distance_;
  In<out::EyesEmbedding> embedding_;
  Out<out::GazeBinocularScreenPoint> gaze_;
  std::shared_ptr<const Model> decoded_;
  bool valid_ = false;
  std::vector<double> kx_, ky_;
};

}  // namespace

bool ridge_kernels(const std::vector<std::vector<float>>& embeddings, const std::vector<double>& weights,
                   const std::vector<double>& x, const std::vector<double>& y, double lambda, std::vector<double>& kx,
                   std::vector<double>& ky) {
  if (embeddings.empty()) return false;
  std::vector<Row> rows;
  for (std::size_t i = 0; i < embeddings.size(); ++i) {
    Row r;
    r.e = embeddings[i].data();
    r.w = i < weights.size() ? weights[i] : 1.0;
    r.x = x[i];
    r.y = y[i];
    r.target = static_cast<int>(i);
    rows.push_back(r);
  }
  return solve_ridge(rows, static_cast<int>(embeddings[0].size()), lambda, kx, ky);
}

void register_ridge_calibration() {
  CalibrationRegistry::instance().add({"gaze.ridge", "Gaze on the screen from a webcam network's numbers (SaccadeJS).",
                                       [] { return std::make_unique<GazeRidgeCalibration>(); }});
}

}  // namespace oi
