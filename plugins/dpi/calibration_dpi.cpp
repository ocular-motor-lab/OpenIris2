// gaze.dpi (DPI-SPEC 9, PLUGINS-SPEC 8.8.2): gaze from P1 and P4 with the core's 3D eye model. The
// eye model does everything it does for the pupil (placing by hand, one target, the grid, the globe,
// the head, the slip); this adds its signal: P1 and P4, two inputs, and
//
//   P4 = zero + R × u(gaze) + w × P1     per eye, in the image
//
// where u is how the eye's turn shows in the image per mm on the sphere (the pupil's axis, with the
// camera's direction and roll and kappa the pupil fit gave, and its pixel size). Fitted: the zero
// (px), R (mm: the subject's eye's, from its lens, to start) and w (1 to start, held near it: P1 and P4 moving together
// isn't gaze). One target and placing by hand set the zero only; a grid fits the four, linearly.
#include "dpi.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

#include "openiris/eye_model_signal.hpp"
#include "openiris/glint_pattern.hpp"
#include "openiris/outputs.hpp"
#include "dpi/outputs.hpp"  // the plugin's own outputs (PLUGINS-SPEC 18.10)

namespace oi {

namespace {

using Json = nlohmann::json;

/// How firmly w stays at 1 on a grid: what 1 px at a target costs, against w this far from 1.
constexpr double kWeightWidth = 0.02;
constexpr double kTargetPx = 0.1;

double median_of(std::vector<double> v) {
  if (v.empty()) return kNaN;
  const auto mid = v.begin() + static_cast<std::ptrdiff_t>(v.size() / 2);
  std::nth_element(v.begin(), mid, v.end());
  return *mid;
}

/// Solves the small normal equations a x = b (n × n, row-major), in place. False if singular.
bool solve(std::vector<double> a, std::vector<double> b, int n, std::vector<double>& x) {
  for (int c = 0; c < n; ++c) {
    int pivot = c;
    for (int r = c + 1; r < n; ++r) {
      if (std::abs(a[r * n + c]) > std::abs(a[pivot * n + c])) pivot = r;
    }
    if (std::abs(a[pivot * n + c]) < 1e-12) return false;
    for (int k = 0; k < n; ++k) std::swap(a[c * n + k], a[pivot * n + k]);
    std::swap(b[c], b[pivot]);
    for (int r = 0; r < n; ++r) {
      if (r == c) continue;
      const double f = a[r * n + c] / a[c * n + c];
      for (int k = 0; k < n; ++k) a[r * n + k] -= f * a[c * n + k];
      b[r] -= f * b[c];
    }
  }
  x.resize(n);
  for (int c = 0; c < n; ++c) x[c] = b[c] / a[c * n + c];
  return true;
}

class DpiSignal : public EyeModelSignal {
 public:
  void declare(Declarations& d) override {
    d.describe("3D eye model (DPI)", "Gaze from P1 and P4 with the eye model: targets or by hand",
               "Where each eye looks, from P1 and P4 (dual Purkinje imaging), with the 3D eye model: the pupil places "
               "the eye's globe as in every eye model, and P4 turns about it on its own sphere as the eye turns, P1 "
               "moving with the head. One look at a target is enough for roughly right gaze (an average eye, Le "
               "Grand's); a grid of targets fits P4's sphere to the subject. Or Calibrate "
               "by hand, with no targets. Gaze is from P1 and P4 on every frame: where P4 isn't seen (beyond about "
               "±10°, behind the iris), there's no gaze.",
               "DPI-SPEC 9, PLUGINS-SPEC 8.8.2: the core's 3D eye model (gaze.eye_model's procedures, the globe from "
               "the pupil, the head and the slip) with the DPI signal. Per eye, P4 = zero + R u + w P1, u the eye's "
               "turn in the image per mm on the sphere (eye_project with the pupil fit's camera, kappa and pixel "
               "size). One target and by hand: the zero, R and w kept (the subject's kind of eye's R, from its cornea and lens, and 1 before a grid). A "
               "grid: zero, R and w by linear least squares, w held at 1 within ±0.02 against 0.1 px per target "
               "(P1 and P4 moving together isn't gaze). Under "
               "the slip, the zero moves by (1 − w) times the globe's shift.");
    glints_ = d.require<out::Glints>("Per eye: the center of the glints' pattern, P1 (with one light, its one reflection's center), one of the two inputs.");
    p4_ = d.require<out::dpi::P4>("Per eye: P4, the other.");
  }

  bool read(const SampleBlock& s, int eye, std::vector<double>& values) const override {
    const int view = s.layout().view_of(static_cast<Eye>(eye));
    if (view < 0) return false;
    const auto glints = s.get(glints_, view);
    const auto p4 = s.get(p4_, view);
    if (!glints.good() || !p4.good()) return false;
    const Point p1 = glints_center(*glints);
    if (!std::isfinite(p1.x) || !std::isfinite(p1.y)) return false;
    values.assign({p1.x, p1.y, p4->p4.x, p4->p4.y});
    return true;
  }

  bool fit(const std::string& procedure, const std::vector<SignalObservation>& obs, const EyeGeometry& eye,
           double mm_per_px, const EyePopulation& population, const Json& previous, Json& values, std::string& message) const override {
    if (obs.empty() || !(mm_per_px > 0)) {
      message = "no P1 and P4 at the targets";
      return false;
    }
    std::vector<Point> u;  // the eye's turn per mm on the sphere, px
    for (const auto& o : obs) {
      Point p;
      if (!turn_of(eye, mm_per_px, o.h, o.v, p)) {
        message = "a target is out of the model's reach";
        return false;
      }
      u.push_back(p);
    }
    // Before a grid, the subject's kind of eye's P4 − P1 sphere: from its cornea and lens.
    const Purkinje purkinje = population.purkinje();
    if (!purkinje.valid()) {
      message = "the " + population.name + " eye's lens gives no P4, so no DPI signal";
      return false;
    }
    double radius = purkinje.turn_radius_mm, weight = 1.0;
    if (previous.is_object()) {
      radius = previous.value("radius_mm", radius);
      weight = previous.value("p1_weight", weight);
    }
    Point zero;
    if (procedure == "grid") {
      if (obs.size() < 5) {
        message = "too few targets with P1 and P4";
        return false;
      }
      // Unknowns: zero x, zero y, R, w; two rows per target, and w held near 1.
      std::vector<double> ata(16, 0.0), atb(4, 0.0);
      auto row = [&](const double r[4], double b, double weight_of_row) {
        for (int i = 0; i < 4; ++i) {
          atb[i] += weight_of_row * r[i] * b;
          for (int j = 0; j < 4; ++j) ata[i * 4 + j] += weight_of_row * r[i] * r[j];
        }
      };
      for (std::size_t k = 0; k < obs.size(); ++k) {
        const auto& v = obs[k].values;
        const double rx[4] = {1, 0, u[k].x, v[0]}, ry[4] = {0, 1, u[k].y, v[1]};
        row(rx, v[2], 1.0);
        row(ry, v[3], 1.0);
      }
      const double prior = kTargetPx / kWeightWidth;
      const double rw[4] = {0, 0, 0, prior};
      row(rw, prior * 1.0, 1.0);
      std::vector<double> x;
      if (!solve(ata, atb, 4, x) || !(x[2] > 0)) {
        message = "P1 and P4 at the targets don't separate";
        return false;
      }
      zero = {x[0], x[1]};
      radius = x[2];
      weight = x[3];
      char buf[120];
      std::snprintf(buf, sizeof buf, "P4's sphere %.2f mm, P1's weight %.3f", radius, weight);
      message = buf;
    } else {
      // The zero alone, R and w as they are.
      std::vector<double> zx, zy;
      for (std::size_t k = 0; k < obs.size(); ++k) {
        const auto& v = obs[k].values;
        zx.push_back(v[2] - radius * u[k].x - weight * v[0]);
        zy.push_back(v[3] - radius * u[k].y - weight * v[1]);
      }
      zero = {median_of(zx), median_of(zy)};
    }
    values = {{"zero_px", {zero.x, zero.y}}, {"radius_mm", radius}, {"p1_weight", weight}};
    return true;
  }

  bool gaze(const std::vector<double>& signal, const EyeGeometry& eye, double mm_per_px, const Json& values,
            Point shift, double& h, double& v) const override {
    if (signal.size() < 4 || !(mm_per_px > 0) || !values.contains("zero_px") || !values.contains("radius_mm")) return false;
    const double radius = values["radius_mm"].get<double>();
    const double weight = values.value("p1_weight", 1.0);
    // P4 − w P1 on the sphere around its zero; the zero moved by what of the slip w doesn't cancel.
    EyeGeometry g = eye;
    g.center_x = values["zero_px"][0].get<double>() + (1.0 - weight) * shift.x;
    g.center_y = values["zero_px"][1].get<double>() + (1.0 - weight) * shift.y;
    g.gain = radius / mm_per_px;
    return eye_unproject(g, signal[2] - weight * signal[0], signal[3] - weight * signal[1], h, v);
  }

  [[nodiscard]] std::vector<std::string> point_names() const override { return {"P4 − P1", "P1", "P4"}; }

  void points(const std::vector<double>& signal, std::vector<double>& xy) const override {
    // signal: P1 x, y, P4 x, y (read()).
    xy = {signal[2] - signal[0], signal[3] - signal[1], signal[0], signal[1], signal[2], signal[3]};
  }

  bool center(const std::vector<double>& signal, const EyeShape& shape, const EyePopulation& population, Point& c) const override {
    if (signal.size() < 4) return false;
    c = dpi::eye_center_from_p1_p4({signal[0], signal[1]}, {signal[2], signal[3]}, shape, population.purkinje());
    return std::isfinite(c.x) && std::isfinite(c.y);
  }

 private:
  /// How the eye's turn toward (h, v) shows in the image, per mm on the sphere (px): the pupil's axis
  /// with the eye's camera and kappa.
  static bool turn_of(const EyeGeometry& eye, double mm_per_px, double h, double v, Point& u) {
    EyeGeometry g = eye;
    g.center_x = g.center_y = 0.0;
    g.gain = 1.0 / mm_per_px;
    return eye_project(g, h, v, u.x, u.y);
  }

  In<out::Glints> glints_;
  In<out::dpi::P4> p4_;
};

}  // namespace

void register_dpi_calibration() {
  CalibrationRegistry::instance().add(
      {"gaze.dpi", "Gaze from P1 and P4 (DPI) with the 3D eye model.",
       [] { return make_eye_model_calibration("gaze.dpi", std::make_unique<DpiSignal>()); }});
}

}  // namespace oi
