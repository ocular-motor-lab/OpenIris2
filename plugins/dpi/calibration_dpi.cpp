// dpi.gaze.eye_model (DPI-SPEC 9, PLUGINS-SPEC 8.8.2): gaze from P1 and P4 with the core's 3D eye model. The
// eye model does everything it does for the pupil (placing by hand, one target, the grid, the globe,
// the head, the slip); this adds its signal: P1 and P4, two inputs, and a model of where each shows.
//
// A grid is one fit (the eye model's: the eye, its cornea and the camera shown against the pupil at each target), and P1 and P4 are in it: P1 is the
// glint, the cornea's reflection of the rig's light (the eye model's own, with the cornea's center and radius free within the population's widths); P4 is
// the image of the light the cornea and the lens make together, a point on the pupil's axis A4 from the eye's rotation center (A4 = P4's depth from the
// center less what its image does for the light's angle: the paraxial optics, `purkinje_of`, of the fitted cornea and the lens), shown through the
// camera, and its zero (a constant in the image: the light's angle). The lens's depth, thickness and back radius are parameters with the population's
// widths (the front radius and the indices are the population's): one light's P1 and P4 determine the cornea's center and one mix of the rest (the
// identifiability note of 2026-12-02), so a lens the population holds stays the population's and the data move the others as far as they say, each
// reported with how much of it the data gave (`from_data`).
//
// Gaze is from P4 − P1 on every frame, the fitted eye shown the same way: the line of sight whose P4 − P1 is the one seen (the head moves P1 and
// P4 alike, so P1's weight is 1). One target and placing by hand set P4's zero only.
#include "dpi.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <vector>

#include "openiris/eye_model_signal.hpp"
#include "openiris/glint_pattern.hpp"
#include "openiris/outputs.hpp"
#include "openiris/stats.hpp"
#include "dpi/outputs.hpp"  // the plugin's own outputs (PLUGINS-SPEC 18.10)

namespace oi {

namespace {

using Json = nlohmann::json;

/// How well P1 and P4 are measured, px (the weight of their residuals in the grid's fit): what DPI measures a target to, and for P4 what the paraxial
/// optics leave of its aberration (0.16 px rms off the ray tracer's truth at ±8°, the identifiability note of 2026-12-02).
constexpr double kNoisePx = 0.1, kAberrationPx = 0.16;

/// P4's gain A4 (mm) in an eye of cornea `shape` with a lens of `depth`, `thickness` and `back` radius (mm) and the rest the population's: the distance
/// from the eye's rotation center of the point P4 turns as, and the sphere P4 − P1 turns on (`radius`). False when the lens gives no P4.
bool p4_turn(const EyePopulation& population, const EyeShape& shape, double depth, double thickness, double back, double& a4, double& radius) {
  const Purkinje p = purkinje_of({.cornea_radius_mm = shape.cornea_radius_mm,
                                  .cornea_offset_mm = shape.cornea_offset_mm,
                                  .lens_depth_mm = depth,
                                  .lens_thickness_mm = thickness,
                                  .lens_front_radius_mm = population.mm(population.optics.lens_front_radius),
                                  .lens_back_radius_mm = back,
                                  .lens_index = population.optics.lens_index.mean},
                                 shape.pupil_distance_mm);
  if (!p.valid()) return false;
  radius = p.turn_radius_mm;
  a4 = radius + shape.cornea_offset_mm;
  return true;
}

/// P4 in the image when the pupil's axis is `axis`: the point A4 along it from the rotation center, through the camera, and the zero.
bool p4_shown(const Eye3D& eye, const Vec3& axis, double a4, Point zero, Point& p4) {
  double x = 0, y = 0;
  if (!eye.camera.project(eye_on_axis(eye, axis, a4), x, y)) return false;
  p4 = {x + zero.x, y + zero.y};
  return true;
}

/// The glints' pattern's center as the eye shows it (the mean of the lights' reflections, what the glint step gives, `glints_center`), the glint offset
/// the fit found added. False when no light reaches the camera.
bool p1_shown(const SignalEye& se, const Vec3& axis, Point& p1) {
  double sx = 0, sy = 0;
  int n = 0;
  for (const Vec3& light : se.lights) {
    double x = 0, y = 0;
    if (!eye_glint(se.eye, axis, light, x, y, false)) continue;
    sx += x;
    sy += y;
    ++n;
  }
  if (n == 0) return false;
  p1 = {sx / n + se.glint_offset.x, sy / n + se.glint_offset.y};
  return true;
}

Point point_of(const Json& j) { return {j.at(0).get<double>(), j.at(1).get<double>()}; }

class DpiSignal : public EyeModelSignal {
 public:
  void declare(Declarations& d) override {
    d.describe("3D eye model (DPI)", "Gaze from P1 and P4 with the eye model: targets or by hand",
               "Where each eye looks, from P1 and P4 (dual Purkinje imaging), with the 3D eye model: the pupil places "
               "the eye's globe as in every eye model, and P1 and P4 are in the same fit, P1 as the glint, P4 as the image the cornea and the lens "
               "make of the light, both moving with the head. One look at a target is enough for roughly right gaze (an average eye, Le "
               "Grand's); a grid of targets fits the eye's own cornea and, as far as the population's widths allow, its lens, and shows "
               "the gains (what its cornea and lens make of the turn) next to the population's. Or Calibrate "
               "by hand, with no targets. Gaze is from P1 and P4 on every frame: where P4 isn't seen (beyond about "
               "±10°, behind the iris), there's no gaze.",
               "DPI-SPEC 9, PLUGINS-SPEC 8.8.2: the core's 3D eye model (oi.gaze.eye_model's procedures, the globe from "
               "the pupil, the head and the slip) with the DPI signal. A grid is the eye model's one joint fit: P1 the glint (the cornea's center and "
               "radius), P4 a point on the pupil's axis A4 from the rotation center (the paraxial optics of the fitted cornea and the lens, purkinje_of) "
               "through the camera, with its zero (2 px); the lens's depth, thickness and back radius are parameters with the population's widths. "
               "Gaze from P4 − P1: the line of sight whose P4 − P1 the fitted eye shows as seen (P1 and P4 move together with the head: P1's weight is 1). "
               "One target and by hand: P4's zero, with the lens the subject's kind of eye's (from its cornea and lens, 8.5.4) or the grid's; the "
               "record keeps the gains (turn_mm), the population's (population_turn_mm) and what P1 and P4 leave at the targets (residual_px).");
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

  [[nodiscard]] std::vector<SignalParameter> parameters(const EyePopulation& population) const override {
    constexpr double kInf = std::numeric_limits<double>::infinity();
    auto lens = [&](const char* name, const PopulationValue& v) {
      return SignalParameter{.name = name, .value = population.mm(v), .mean = population.mm(v), .width = population.sd_mm(v), .step = 1e-3, .lo = 1e-3};
    };
    return {lens("lens_depth", population.optics.lens_depth), lens("lens_thickness", population.optics.lens_thickness),
            lens("lens_back_radius", population.optics.lens_back_radius),
            SignalParameter{.name = "p4_zero_x", .value = 0.0, .mean = 0.0, .width = kInf, .step = 1e-2},
            SignalParameter{.name = "p4_zero_y", .value = 0.0, .mean = 0.0, .width = kInf, .step = 1e-2}};
  }

  [[nodiscard]] double noise_px() const override { return kNoisePx; }

  bool predict(const EyePopulation& population, const Eye3D& eye, const Vec3& axis, const std::vector<double>& parameters, std::vector<double>& values,
               std::vector<double>& sigma) const override {
    double a4 = 0, radius = 0;
    Point p4;
    if (parameters.size() < 5 || !p4_turn(population, eye.shape, parameters[0], parameters[1], parameters[2], a4, radius) ||
        !p4_shown(eye, axis, a4, {parameters[3], parameters[4]}, p4)) {
      return false;
    }
    const double spread = std::hypot(kNoisePx, kAberrationPx);
    values = {kNaN, kNaN, p4.x, p4.y};  // P1 is the glint, the eye model's own
    sigma = {kNaN, kNaN, spread, spread};
    return true;
  }

  bool settle(const EyePopulation& population, const SignalEye& se, const std::vector<double>& parameters, const std::vector<SignalObservation>& obs,
              Json& values, std::string& message) const override {
    const Eye3D& eye = se.eye;
    double a4 = 0, radius = 0;
    if (parameters.size() < 5 || !p4_turn(population, eye.shape, parameters[0], parameters[1], parameters[2], a4, radius)) {
      message = "the fitted lens gives no P4, so no DPI signal";
      return false;
    }
    const Point zero{parameters[3], parameters[4]};
    // What the model leaves at the targets: P1 and P4 as seen against as shown (px).
    double ss1 = 0, ss4 = 0, largest1 = 0, largest4 = 0;
    std::size_t n = 0;
    for (const auto& o : obs) {
      if (o.values.size() < 4) continue;
      const Vec3 axis = pupil_axis_of(eye, fick_direction(o.h, o.v), 0.0);
      Point p1, p4;
      if (!p1_shown(se, axis, p1) || !p4_shown(eye, axis, a4, zero, p4)) {
        message = "a target is out of the model's reach";
        return false;
      }
      const double e1x = o.values[0] - p1.x, e1y = o.values[1] - p1.y, e4x = o.values[2] - p4.x, e4y = o.values[3] - p4.y;
      ss1 += e1x * e1x + e1y * e1y;
      ss4 += e4x * e4x + e4y * e4y;
      largest1 = std::max(largest1, std::max(std::abs(e1x), std::abs(e1y)));
      largest4 = std::max(largest4, std::max(std::abs(e4x), std::abs(e4y)));
      ++n;
    }
    if (n < 5) {
      message = "too few targets with P1 and P4";
      return false;
    }
    const double rms1 = std::sqrt(ss1 / (2.0 * static_cast<double>(n))), rms4 = std::sqrt(ss4 / (2.0 * static_cast<double>(n)));
    // The population's own, to show an eye that differs from it.
    const Purkinje typical = population.purkinje();
    const double a1_population = population.mm(population.cornea_offset), a4_population = typical.turn_radius_mm + a1_population;
    values = Json::object();
    values["a4_mm"] = a4;
    values["p4_zero_px"] = {zero.x, zero.y};
    values["turn_mm"] = {{"p1", eye.shape.cornea_offset_mm}, {"p4", a4}};
    values["population_turn_mm"] = {{"p1", a1_population}, {"p4", a4_population}};
    values["lens_mm"] = {{"depth", parameters[0]}, {"thickness", parameters[1]}, {"back_radius", parameters[2]}};
    values["residual_px"] = {{"p1", rms1}, {"p1_max", largest1}, {"p4", rms4}, {"p4_max", largest4}};
    char buf[260];
    std::snprintf(buf, sizeof buf,
                  "P1 turns on %.2f mm and P4 on %.2f (the %s eye's: %.2f and %.2f), so P4 − P1's sphere is %.2f mm; at the targets the model leaves P1 %.2f px rms "
                  "(%.2f at most) and P4 %.2f px rms (%.2f at most)",
                  eye.shape.cornea_offset_mm, a4, population.name.c_str(), a1_population, a4_population, radius, rms1, largest1, rms4, largest4);
    message = buf;
    return true;
  }

  bool fit(const std::string& procedure, const std::vector<SignalObservation>& obs, const SignalEye& se, const EyePopulation& population,
           const Json& previous, Json& values, std::string& message) const override {
    (void)procedure;  // one target and by hand alike: P4's zero, the rest as it is
    const Eye3D& eye = se.eye;
    if (obs.empty()) {
      message = "no P1 and P4 at the target";
      return false;
    }
    values = previous.is_object() ? previous : Json::object();
    // Before a grid, the subject's kind of eye's P4: from its cornea and lens.
    double a4 = 0;
    if (values.contains("a4_mm")) {
      a4 = values["a4_mm"].get<double>();
    } else {
      double radius = 0;
      if (!p4_turn(population, eye.shape, population.mm(population.optics.lens_depth), population.mm(population.optics.lens_thickness),
                   population.mm(population.optics.lens_back_radius), a4, radius)) {
        message = "the " + population.name + " eye's lens gives no P4, so no DPI signal";
        return false;
      }
    }
    // What the target shows of P4 − P1 beyond what the eye shows: the zero (the head moves both alike, so it is their difference).
    std::vector<double> zx, zy;
    for (const auto& o : obs) {
      if (o.values.size() < 4) continue;
      const Vec3 axis = pupil_axis_of(eye, fick_direction(o.h, o.v), 0.0);
      Point p1, p4;
      if (!p1_shown(se, axis, p1) || !p4_shown(eye, axis, a4, {0.0, 0.0}, p4)) {
        message = "the target is out of the model's reach";
        return false;
      }
      zx.push_back((o.values[2] - o.values[0]) - (p4.x - p1.x));
      zy.push_back((o.values[3] - o.values[1]) - (p4.y - p1.y));
    }
    if (zx.empty()) {
      message = "no P1 and P4 at the target";
      return false;
    }
    values["a4_mm"] = a4;
    values["p4_zero_px"] = {median(zx), median(zy)};
    return true;
  }

  bool gaze(const std::vector<double>& signal, const SignalEye& se, const Json& values, double& h, double& v) const override {
    if (signal.size() < 4 || !values.contains("a4_mm") || !values.contains("p4_zero_px")) return false;
    const double a4 = values["a4_mm"].get<double>();
    const Point zero = point_of(values["p4_zero_px"]);
    const Point seen{signal[2] - signal[0], signal[3] - signal[1]};
    // P4 − P1 as the eye shows it with its line of sight at (gh, gv) deg.
    auto shown = [&](double gh, double gv, Point& d) {
      const Vec3 axis = pupil_axis_of(se.eye, fick_direction(gh, gv), 0.0);
      Point p1, p4;
      if (!p1_shown(se, axis, p1) || !p4_shown(se.eye, axis, a4, zero, p4)) return false;
      d = {p4.x - p1.x, p4.y - p1.y};
      return true;
    };
    // Newton's method from straight ahead: the eye's turn shows nearly linearly.
    constexpr double kStepDeg = 0.05, kDoneDeg = 1e-5;
    double gh = 0, gv = 0;
    for (int round = 0; round < 12; ++round) {
      Point at, along_h, along_v;
      if (!shown(gh, gv, at) || !shown(gh + kStepDeg, gv, along_h) || !shown(gh, gv + kStepDeg, along_v)) return false;
      const double a = (along_h.x - at.x) / kStepDeg, c = (along_h.y - at.y) / kStepDeg;
      const double b = (along_v.x - at.x) / kStepDeg, e = (along_v.y - at.y) / kStepDeg;
      const double det = a * e - b * c;
      if (!(std::abs(det) > 1e-12)) return false;
      const double rx = seen.x - at.x, ry = seen.y - at.y;
      const double dh = (e * rx - b * ry) / det, dv = (a * ry - c * rx) / det;
      gh += dh;
      gv += dv;
      if (std::hypot(dh, dv) < kDoneDeg) {
        h = gh;
        v = gv;
        return true;
      }
    }
    return false;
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
