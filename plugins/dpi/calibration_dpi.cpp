// The DPI calibration (docs/spec/DPI-SPEC.md 9): gaze in degrees from the DPI signal P4 − P1. The
// subject looks at a grid of targets; per eye and axis, a fit from the median P4 − P1 at each target
// to the target's angles: affine (gain, offset and rotation, as Ryan Ressmeyer's setup applies them
// outside the tracker) or quadratic (as gaze.poly does for the pupil). Applied every sample.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <map>
#include <vector>

#include "dpi.hpp"
#include "openiris/calibration.hpp"
#include "openiris/outputs.hpp"

namespace oi {

namespace {

using Json = nlohmann::json;

constexpr const char* kModel = "dpi/model/gaze";
constexpr int kMaxTerms = 6;
using Terms = std::array<double, kMaxTerms>;

const char* eye_key(int e) { return e == 0 ? "left" : "right"; }

double median(std::vector<double> v) {
  if (v.empty()) return kNaN;
  const auto mid = v.begin() + static_cast<std::ptrdiff_t>(v.size() / 2);
  std::nth_element(v.begin(), mid, v.end());
  return *mid;
}

/// The terms at a normalized point: 1, x, y (affine), then xy, x², y² (quadratic).
Terms terms(double x, double y) { return {1.0, x, y, x * y, x * x, y * y}; }
int term_count(bool quadratic) { return quadratic ? 6 : 3; }

/// Least squares on the first n terms: rows → values. False if singular.
bool solve(const std::vector<Terms>& rows, const std::vector<double>& b, int n, Terms& out) {
  double m[kMaxTerms][kMaxTerms + 1] = {};
  for (std::size_t r = 0; r < rows.size(); ++r) {
    for (int i = 0; i < n; ++i) {
      for (int j = 0; j < n; ++j) m[i][j] += rows[r][static_cast<std::size_t>(i)] * rows[r][static_cast<std::size_t>(j)];
      m[i][n] += rows[r][static_cast<std::size_t>(i)] * b[r];
    }
  }
  for (int c = 0; c < n; ++c) {
    int pivot = c;
    for (int r = c + 1; r < n; ++r) {
      if (std::abs(m[r][c]) > std::abs(m[pivot][c])) pivot = r;
    }
    if (std::abs(m[pivot][c]) < 1e-12) return false;
    for (int k = 0; k <= n; ++k) std::swap(m[c][k], m[pivot][k]);
    for (int r = 0; r < n; ++r) {
      if (r == c) continue;
      const double f = m[r][c] / m[c][c];
      for (int k = c; k <= n; ++k) m[r][k] -= f * m[c][k];
    }
  }
  out = {};
  for (int i = 0; i < n; ++i) out[static_cast<std::size_t>(i)] = m[i][n] / m[i][i];
  return true;
}

class GazeDpiCalibration : public CalibrationPlugin {
 public:
  [[nodiscard]] std::string name() const override { return "gaze.dpi"; }

  void declare(Declarations& d) override {
    d.describe("Gaze (DPI)",
               "Where each eye looks, in degrees, from the DPI signal P4 − P1, after the subject looks at a grid of "
               "targets. For dual Purkinje (DPI) trackers.",
               "Per eye and axis, a fit from the median P4 − P1 (dpi/p4_p1) at each target to the target's angles, "
               "least squares on normalized inputs: affine (1, x, y: gain, offset and rotation, as Ryan Ressmeyer's "
               "setup applies them outside the tracker) or quadratic (also xy, x², y², as gaze.poly), the setting "
               "fit. Applied every sample (DPI-SPEC 9).");
    Settings& s = d.settings();
    fit_ = Param<std::string>{s.declare_choice(d.prefix() + "fit", "quadratic", {"quadratic", "affine"},
                                               "quadratic: 6 terms per axis, for the DPI signal's curvature over larger "
                                               "angles (at least 6 targets). affine: gain, offset and rotation (at least "
                                               "4 targets).")};
    grid_ = Param<int>{s.declare_int(d.prefix() + "grid", 3, 3, 7, "",
                                     "Targets per row and column: 3 gives 9 targets, 5 gives 25.")};
    amplitude_ = Param<double>{s.declare_double(d.prefix() + "amplitude", 8, 1, 20, "deg",
                                                "How far the outer targets are from the center. P4 hides behind the "
                                                "iris beyond about 10 degrees.")};
    settle_ = Param<double>{s.declare_double(d.prefix() + "settle", 0.6, 0.05, 5, "s",
                                             "After a target appears, time for the eye to get there before collecting.")};
    collect_ = Param<double>{s.declare_double(d.prefix() + "collect", 0.8, 0.05, 10, "s", "Collected per target.")};
    signal_ = d.require<out::dpi::P4P1>("Per eye: the DPI signal.");
    d.reads_model(kModel, "The fitted map from P4 − P1 to gaze.");
    gaze_ = d.provide<out::GazeAngles>("Horizontal and vertical angle per eye (Fick), deg.");
    d.procedure({"grid",
                 "Fit DPI gaze model",
                 "Targets on a grid (9 by default); the subject looks at each until it moves.",
                 {{"dpi/p4_p1", "At each target."}, {"targets", "Where each target was."}},
                 {{kModel, "The fit per eye, and its error at the targets."}}});
  }

  [[nodiscard]] std::vector<ProcedureInfo> procedures(const SettingsSnapshot& s) const override {
    ProcedureInfo p;
    p.id = "grid";
    const int n = s.get(grid_);
    p.name = "Fit DPI gaze model, " + std::to_string(n * n) + " targets";
    p.description = "Look at each target until it moves.";
    p.targets = grid_targets(n, s.get(amplitude_));
    p.settle_seconds = s.get(settle_);
    p.collect_seconds = s.get(collect_);
    return {p};
  }

  FitResult fit(const std::string&, const std::vector<TaggedSample>& samples, const ModelStore&,
                const SettingsSnapshot& s) override {
    FitResult result;
    const bool quadratic = s.get(fit_) != "affine";
    const int n = term_count(quadratic);
    Model m;
    m.id = kModel;
    m.source = "fitted";
    m.by = "gaze.dpi";
    m.values = Json::object();
    m.quality = {{"error_deg", Json::object()}, {"max_error_deg", Json::object()}};
    std::string summary;
    for (int e = 0; e < kEyeCount; ++e) {
      // The median P4 − P1 at each target: robust to blinks and the eye arriving late.
      std::map<int, std::pair<std::vector<double>, std::vector<double>>> per_target;
      std::map<int, Target> where;
      for (const auto& t : samples) {
        double x = 0, y = 0;
        if (!input(*t.sample, e, x, y)) continue;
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
      const std::size_t needed = quadratic ? 6 : 4;
      if (xs.size() < needed) {
        summary += std::string(summary.empty() ? "" : "; ") + eye_key(e) + ": too few targets with P4 and P1 (" +
                   std::to_string(xs.size()) + " of at least " + std::to_string(needed) + ")";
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
      std::vector<Terms> rows;
      for (std::size_t i = 0; i < xs.size(); ++i) rows.push_back(terms((xs[i] - mx) / scale, (ys[i] - my) / scale));
      Terms ch{}, cv{};
      if (!solve(rows, hs, n, ch) || !solve(rows, vs, n, cv)) {
        summary += std::string(summary.empty() ? "" : "; ") + eye_key(e) + ": the targets don't separate";
        continue;
      }
      double sum2 = 0, worst = 0;
      for (std::size_t i = 0; i < rows.size(); ++i) {
        double h = 0, v = 0;
        for (std::size_t k = 0; k < kMaxTerms; ++k) {
          h += ch[k] * rows[i][k];
          v += cv[k] * rows[i][k];
        }
        const double d = std::hypot(h - hs[i], v - vs[i]);
        sum2 += d * d;
        worst = std::max(worst, d);
      }
      const double rms = std::sqrt(sum2 / static_cast<double>(rows.size()));
      m.values[eye_key(e)] = {{"fit", quadratic ? "quadratic" : "affine"},
                              {"mx", mx},
                              {"my", my},
                              {"scale", scale},
                              {"h", ch},
                              {"v", cv},
                              {"targets", rows.size()}};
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
    const auto model = models.get(kModel);
    if (model.get() != decoded_.get()) decode(model);
    for (int e = 0; e < kEyeCount; ++e) {
      const Coeffs& c = coeffs_[static_cast<std::size_t>(e)];
      if (!c.valid) continue;
      double x = 0, y = 0;
      if (!input(s, e, x, y)) {
        s.write(gaze_, e, status(s, e));
        continue;
      }
      const Terms t = terms((x - c.mx) / c.scale, (y - c.my) / c.scale);
      double h = 0, v = 0;
      for (std::size_t k = 0; k < kMaxTerms; ++k) {
        h += c.h[k] * t[k];
        v += c.v[k] * t[k];
      }
      s.set(gaze_, e, {.h = h, .v = v}, Status::Good);
    }
  }

 private:
  struct Coeffs {
    bool valid = false;
    double mx = 0, my = 0, scale = 1;
    Terms h{}, v{};  // an affine fit's last three are 0
  };

  /// P4 − P1 for an eye. False if the eye's view isn't tracked or the signal isn't good.
  bool input(const SampleBlock& s, int eye, double& x, double& y) const {
    const int view = s.layout().view_of(static_cast<Eye>(eye));
    if (view < 0 || !s.info.views[static_cast<std::size_t>(view)].tracked) return false;
    const auto d = s.get(signal_, view);
    if (!d.good()) return false;
    x = d->p4_p1.x;
    y = d->p4_p1.y;
    return !std::isnan(x) && !std::isnan(y);
  }

  /// Why there's no gaze for an eye: its view untracked, or the DPI signal's own status.
  Status status(const SampleBlock& s, int eye) const {
    const int view = s.layout().view_of(static_cast<Eye>(eye));
    if (view < 0 || !s.info.views[static_cast<std::size_t>(view)].tracked) return Status::NotMeasured;
    const auto d = s.get(signal_, view);
    return d.status() == Status::NotMeasured ? Status::Failed : d.status();
  }

  // Reads the model's coefficients once per model (not per sample).
  void decode(const std::shared_ptr<const Model>& model) {
    decoded_ = model;
    for (int e = 0; e < kEyeCount; ++e) {
      Coeffs c;
      if (model && model->values.contains(eye_key(e))) {
        const Json& v = model->values[eye_key(e)];
        c.valid = true;
        c.mx = v.value("mx", 0.0);
        c.my = v.value("my", 0.0);
        c.scale = v.value("scale", 1.0);
        for (std::size_t k = 0; k < kMaxTerms && k < v["h"].size(); ++k) {
          c.h[k] = v["h"][k].get<double>();
          c.v[k] = v["v"][k].get<double>();
        }
      }
      coeffs_[static_cast<std::size_t>(e)] = c;
    }
  }

  Param<std::string> fit_;
  Param<int> grid_;
  Param<double> amplitude_, settle_, collect_;
  In<out::dpi::P4P1> signal_;
  Out<out::GazeAngles> gaze_;
  std::shared_ptr<const Model> decoded_;
  std::array<Coeffs, kEyeCount> coeffs_{};
};

}  // namespace

void register_dpi_calibration() {
  CalibrationRegistry::instance().add({"gaze.dpi", "Gaze from P4 − P1 (DPI), fitted on a grid of targets.",
                                       [] { return std::make_unique<GazeDpiCalibration>(); }});
}

}  // namespace oi
