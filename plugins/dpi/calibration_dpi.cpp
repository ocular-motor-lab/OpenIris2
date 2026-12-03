// dpi.gaze.eye_model (DPI-SPEC 9, PLUGINS-SPEC 8.8.2): gaze from P1 and P4 with the core's 3D eye model. The
// eye model does everything it does for the pupil (placing by hand, one target, the grid, the globe,
// the head, the slip); this adds its signal: P1 and P4, two inputs, and
//
//   P1 = zero1 + A1 × u(gaze) + head          P4 = zero4 + A4 × u(gaze) + head       per eye, in the image
//
// where u is how the eye's turn shows in the image per mm on the sphere (the pupil's axis, with the
// camera's direction and roll and kappa the pupil fit gave, and its pixel size), and the head moves both images alike. A1 is the cornea's
// center's distance from the eye's rotation center, A4 the same for P4's image (their optics, PLUGINS-SPEC 8.5.4): a grid of targets with one
// light fits those two gains and the zeros, the only numbers P1 and P4 determine of the eye's optics there (docs: the identifiability note
// of 2026-12-02); everything else of the cornea and the lens stays the population's. Gaze is from P4 − P1 = zero + R u, R = A4 − A1, the sphere
// P4 − P1 turns on: P1 and P4 move together with the head, so P1's weight is 1, not a number to fit. One target and placing by hand set the
// zero only.
#include "dpi.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

#include "openiris/eye_model_signal.hpp"
#include "openiris/glint_pattern.hpp"
#include "openiris/outputs.hpp"
#include "openiris/stats.hpp"
#include "dpi/outputs.hpp"  // the plugin's own outputs (PLUGINS-SPEC 18.10)

namespace oi {

namespace {

using Json = nlohmann::json;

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

}  // namespace

namespace dpi {

namespace {
/// y = zero + a u over the points (x and y rows sharing `a`): least squares, the residual's rms and largest, px.
bool fit_gain(const std::vector<Point>& u, const std::vector<Point>& y, Point& zero, double& a, double& rms, double& largest) {
  std::vector<double> m(9, 0.0), b(3, 0.0);
  auto row = [&](const double c[3], double v) {
    for (int i = 0; i < 3; ++i) {
      b[i] += c[i] * v;
      for (int j = 0; j < 3; ++j) m[i * 3 + j] += c[i] * c[j];
    }
  };
  for (std::size_t k = 0; k < u.size(); ++k) {
    const double rx[3] = {1, 0, u[k].x}, ry[3] = {0, 1, u[k].y};
    row(rx, y[k].x);
    row(ry, y[k].y);
  }
  std::vector<double> x;
  if (!::oi::solve(m, b, 3, x)) return false;
  zero = {x[0], x[1]};
  a = x[2];
  double ss = 0;
  largest = 0;
  for (std::size_t k = 0; k < u.size(); ++k) {
    const double ex = y[k].x - zero.x - a * u[k].x, ey = y[k].y - zero.y - a * u[k].y;
    ss += ex * ex + ey * ey;
    largest = std::max(largest, std::max(std::abs(ex), std::abs(ey)));
  }
  rms = std::sqrt(ss / (2.0 * static_cast<double>(u.size())));
  return true;
}
}  // namespace

bool fit_turn_gains(const std::vector<Point>& u, const std::vector<Point>& p1, const std::vector<Point>& p4, TurnGains& out) {
  if (u.size() < 3 || p1.size() != u.size() || p4.size() != u.size()) return false;
  return fit_gain(u, p1, out.zero1, out.a1_mm, out.rms1_px, out.largest1_px) && fit_gain(u, p4, out.zero4, out.a4_mm, out.rms4_px, out.largest4_px);
}

}  // namespace dpi

namespace {

class DpiSignal : public EyeModelSignal {
 public:
  void declare(Declarations& d) override {
    d.describe("3D eye model (DPI)", "Gaze from P1 and P4 with the eye model: targets or by hand",
               "Where each eye looks, from P1 and P4 (dual Purkinje imaging), with the 3D eye model: the pupil places "
               "the eye's globe as in every eye model, and P4 − P1 turns about it on its own sphere as the eye turns, "
               "both moving with the head. One look at a target is enough for roughly right gaze (an average eye, Le "
               "Grand's); a grid of targets fits the eye's own P1 and P4 gains (what its cornea and lens make of the "
               "turn) and shows them next to the population's. Or Calibrate "
               "by hand, with no targets. Gaze is from P1 and P4 on every frame: where P4 isn't seen (beyond about "
               "±10°, behind the iris), there's no gaze.",
               "DPI-SPEC 9, PLUGINS-SPEC 8.8.2: the core's 3D eye model (oi.gaze.eye_model's procedures, the globe from "
               "the pupil, the head and the slip) with the DPI signal. Per eye, P1 = zero1 + A1 u + head and P4 = zero4 + A4 u + head, "
               "u the eye's turn in the image per mm on the sphere (eye_project with the pupil fit's camera, kappa and pixel "
               "size); gaze from P4 − P1 = zero + R u, R = A4 − A1 (P1 and P4 move together with the head: P1's weight is 1). "
               "One target and by hand: the zero, with R the subject's kind of eye's (from its cornea and lens, 8.5.4) or the grid's. A "
               "grid: the two gains and the zeros by linear least squares, the only numbers of the eye's optics that P1 and P4 "
               "determine with one light; the record keeps them (turn_mm), the population's (population_turn_mm) and what P1 and P4 leave off a line "
               "(residual_px).");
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
    values.assign({p1.x, p1.y, p4->position.x, p4->position.y});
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
    // The population's numbers: P1 turns on the cornea's center's distance from the eye's rotation center, P4 on its own (P4 − P1's sphere is their difference).
    const double a1_population = population.mm(population.cornea_offset), a4_population = purkinje.turn_radius_mm + a1_population;
    double radius = purkinje.turn_radius_mm;
    if (previous.is_object()) radius = previous.value("radius_mm", radius);
    Point zero;
    values = previous.is_object() ? previous : Json::object();  // one target keeps what the grid measured
    if (procedure == "grid") {
      if (obs.size() < 5) {
        message = "too few targets with P1 and P4";
        return false;
      }
      std::vector<Point> p1, p4;
      for (const auto& o : obs) {
        p1.push_back({o.values[0], o.values[1]});
        p4.push_back({o.values[2], o.values[3]});
      }
      dpi::TurnGains g;
      if (!dpi::fit_turn_gains(u, p1, p4, g) || !(g.a4_mm - g.a1_mm > 0)) {
        message = "P1 and P4 at the targets don't separate";
        return false;
      }
      zero = {g.zero4.x - g.zero1.x, g.zero4.y - g.zero1.y};
      radius = g.a4_mm - g.a1_mm;
      values["turn_mm"] = {{"p1", g.a1_mm}, {"p4", g.a4_mm}};
      values["population_turn_mm"] = {{"p1", a1_population}, {"p4", a4_population}};
      values["residual_px"] = {{"p1", g.rms1_px}, {"p1_max", g.largest1_px}, {"p4", g.rms4_px}, {"p4_max", g.largest4_px}};
      char buf[200];
      std::snprintf(buf, sizeof buf, "P1 turns on %.2f mm and P4 on %.2f (the %s eye's: %.2f and %.2f), so P4 − P1's sphere is %.2f mm; P4 is %.2f px rms from a line (%.2f at most)", g.a1_mm,
                    g.a4_mm, population.name.c_str(), a1_population, a4_population, radius, g.rms4_px, g.largest4_px);
      message = buf;
    } else {
      // The zero alone, R as it is.
      std::vector<double> zx, zy;
      for (std::size_t k = 0; k < obs.size(); ++k) {
        const auto& v = obs[k].values;
        zx.push_back(v[2] - v[0] - radius * u[k].x);
        zy.push_back(v[3] - v[1] - radius * u[k].y);
      }
      zero = {median(zx), median(zy)};
    }
    values["zero_px"] = {zero.x, zero.y};
    values["radius_mm"] = radius;
    return true;
  }

  bool gaze(const std::vector<double>& signal, const EyeGeometry& eye, double mm_per_px, const Json& values,
            Point /*shift*/, double& h, double& v) const override {
    if (signal.size() < 4 || !(mm_per_px > 0) || !values.contains("zero_px") || !values.contains("radius_mm")) return false;
    // P4 − P1 on the sphere around its zero. The head moves P1 and P4 alike, so the slip moves nothing here.
    EyeGeometry g = eye;
    g.center_x = values["zero_px"][0].get<double>();
    g.center_y = values["zero_px"][1].get<double>();
    g.gain = values["radius_mm"].get<double>() / mm_per_px;
    return eye_unproject(g, signal[2] - signal[0], signal[3] - signal[1], h, v);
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
      {"gaze", "eye_model", "Gaze from P1 and P4 (DPI) with the 3D eye model.",
       [] { return make_eye_model_calibration(std::make_unique<DpiSignal>()); }});
}

}  // namespace oi
