// P4 in the eye model (docs/spec/P4-SPEC.md 9, PLUGINS-SPEC 8.5.3; eye_p4.hpp): the model of the fourth Purkinje image the eye model's joint fit and its
// gaze use when P1 and P4 are in the pipeline (the eye model's glints and P4 inputs both connected).
//
// A grid is one fit (the eye model's: the eye, its cornea and the camera shown against the pupil at each target), and P1 and P4 are in it: P1 is the glint, the
// cornea's reflection of the rig's light (the eye model's own, with the cornea's center and radius free within the population's widths); P4 is the image of the
// light the cornea and the lens make together, a point on the pupil's axis A4 from the eye's rotation center (A4 = P4's depth from the center less what its
// image does for the light's angle: the paraxial optics, `purkinje_of`, of the fitted cornea and the lens), shown through the camera, and its zero (a constant
// in the image: the light's angle). The lens's depth, thickness and back radius are parameters with the population's widths (the front radius and the indices
// are the population's): one light's P1 and P4 determine the cornea's center and one mix of the rest (the identifiability note of 2026-12-02), so a lens the
// population holds stays the population's and the data move the others as far as they say, each reported with how much of it the data gave (`from_data`).
//
// Gaze is the model run backwards on every frame: the line of sight, and the eye's shift against where it was placed, that make the fitted eye show P1 and P4
// as seen, each weighted as the fit weights it (the lights are not collimated, so a shift moves P1 and P4 by different amounts: the model has those). One target
// and placing by hand set P4's zero only.
#include "openiris/eye_p4.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>

#include "openiris/glint_pattern.hpp"
#include "openiris/p4.hpp"
#include "openiris/stats.hpp"

namespace oi::eye_p4 {

namespace {

/// P4's gain A4 (mm) in an eye of cornea `shape` with a lens of `depth`, `thickness` and `back` radius (mm) and the rest the population's: the distance
/// from the eye's rotation center of the point P4 turns as, and the sphere P4 − P1 turns on (`radius`). False when the lens gives no P4.
bool turn_of(const EyePopulation& population, const EyeShape& shape, double depth, double thickness, double back, double& a4, double& radius) {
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
bool p4_at(const Eye3D& eye, const Vec3& axis, double a4, Point zero, Point& p4) {
  double x = 0, y = 0;
  if (!eye.camera.project(eye_on_axis(eye, axis, a4), x, y)) return false;
  p4 = {x + zero.x, y + zero.y};
  return true;
}

/// The glints' pattern's center as the eye shows it (the mean of the lights' reflections, what the glint step gives, `glints_center`), the glint offset
/// the fit found added. False when no light reaches the camera.
bool p1_at(const Placed& se, const Vec3& axis, Point& p1) {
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

}  // namespace

std::vector<PriorParameter> parameters(const EyePopulation& population) {
  constexpr double kInf = std::numeric_limits<double>::infinity();
  auto lens = [&](const char* name, const PopulationValue& v) {
    return PriorParameter{.name = name, .value = population.mm(v), .mean = population.mm(v), .width = population.sd_mm(v), .step = 1e-3, .lo = 1e-3};
  };
  return {lens("lens_depth", population.optics.lens_depth), lens("lens_thickness", population.optics.lens_thickness),
          lens("lens_back_radius", population.optics.lens_back_radius),
          PriorParameter{.name = "p4_zero_x", .value = 0.0, .mean = 0.0, .width = kInf, .step = 1e-2},
          PriorParameter{.name = "p4_zero_y", .value = 0.0, .mean = 0.0, .width = kInf, .step = 1e-2}};
}

bool shown(const EyePopulation& population, const Eye3D& eye, const Vec3& axis, const std::vector<double>& parameters, Point& p4) {
  double a4 = 0, radius = 0;
  return parameters.size() >= 5 && turn_of(population, eye.shape, parameters[0], parameters[1], parameters[2], a4, radius) &&
         p4_at(eye, axis, a4, {parameters[3], parameters[4]}, p4);
}

bool settle(const EyePopulation& population, const Placed& se, const std::vector<double>& parameters, const std::vector<Target>& targets, Json& values,
            std::string& message) {
  const Eye3D& eye = se.eye;
  double a4 = 0, radius = 0;
  if (parameters.size() < 5 || !turn_of(population, eye.shape, parameters[0], parameters[1], parameters[2], a4, radius)) {
    message = "the fitted lens gives no P4";
    return false;
  }
  const Point zero{parameters[3], parameters[4]};
  // What the model leaves at the targets: P1 and P4 as seen against as shown (px).
  double ss1 = 0, ss4 = 0, largest1 = 0, largest4 = 0;
  std::size_t n = 0;
  for (const Target& t : targets) {
    if (!t.seen.good()) continue;
    const Vec3 axis = pupil_axis_of(eye, fick_direction(t.h, t.v), 0.0);
    Point p1, p4;
    if (!p1_at(se, axis, p1) || !p4_at(eye, axis, a4, zero, p4)) {
      message = "a target is out of the model's reach";
      return false;
    }
    const double e1x = t.seen.p1.x - p1.x, e1y = t.seen.p1.y - p1.y, e4x = t.seen.p4.x - p4.x, e4y = t.seen.p4.y - p4.y;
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

bool place(const std::vector<Target>& targets, const Placed& se, const EyePopulation& population, const Json& previous, Json& values, std::string& message) {
  const Eye3D& eye = se.eye;
  if (targets.empty()) {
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
    if (!turn_of(population, eye.shape, population.mm(population.optics.lens_depth), population.mm(population.optics.lens_thickness),
                 population.mm(population.optics.lens_back_radius), a4, radius)) {
      message = "the " + population.name + " eye's lens gives no P4";
      return false;
    }
  }
  // What the target shows of P4 − P1 beyond what the eye shows: the zero (the head moves both alike, so it is their difference).
  std::vector<double> zx, zy;
  for (const Target& t : targets) {
    if (!t.seen.good()) continue;
    const Vec3 axis = pupil_axis_of(eye, fick_direction(t.h, t.v), 0.0);
    Point p1, p4;
    if (!p1_at(se, axis, p1) || !p4_at(eye, axis, a4, {0.0, 0.0}, p4)) {
      message = "the target is out of the model's reach";
      return false;
    }
    zx.push_back((t.seen.p4.x - t.seen.p1.x) - (p4.x - p1.x));
    zy.push_back((t.seen.p4.y - t.seen.p1.y) - (p4.y - p1.y));
  }
  if (zx.empty()) {
    message = "no P1 and P4 at the target";
    return false;
  }
  values["a4_mm"] = a4;
  values["p4_zero_px"] = {median(zx), median(zy)};
  return true;
}

bool gaze(const Seen& seen, const Placed& se, const Json& values, Solved& out) {
  if (!seen.good() || !values.contains("a4_mm") || !values.contains("p4_zero_px")) return false;
  const double a4 = values["a4_mm"].get<double>();
  const Point zero = point_of(values["p4_zero_px"]);
  const Vec3 right = se.eye.camera.right(), down = se.eye.camera.down();
  constexpr double kInf = std::numeric_limits<double>::infinity();
  const double sigma1 = kNoisePx, sigma4 = spread_px();
  // The line of sight (deg) and the eye's shift across its camera's view (mm); from straight ahead, where it was placed.
  std::vector<PriorParameter> parameters = {
      {.name = "h", .value = 0.0, .mean = 0.0, .width = kInf, .step = 1e-2},
      {.name = "v", .value = 0.0, .mean = 0.0, .width = kInf, .step = 1e-2},
      {.name = "shift_right_mm", .value = 0.0, .mean = 0.0, .width = kShiftPriorMm, .step = 1e-2},
      {.name = "shift_down_mm", .value = 0.0, .mean = 0.0, .width = kShiftPriorMm, .step = 1e-2}};
  Eye3D moved = se.eye;
  const Residuals residuals = [&](const std::vector<double>& x, std::vector<double>& r) {
    moved.rest_center = se.eye.rest_center + x[2] * right + x[3] * down;
    const Vec3 axis = pupil_axis_of(moved, fick_direction(x[0], x[1]), 0.0);
    Point p1, p4;
    if (!p1_at(Placed{moved, se.lights, se.glint_offset}, axis, p1) || !p4_at(moved, axis, a4, zero, p4)) return false;
    r = {(seen.p1.x - p1.x) / sigma1, (seen.p1.y - p1.y) / sigma1, (seen.p4.x - p4.x) / sigma4, (seen.p4.y - p4.y) / sigma4};
    return true;
  };
  if (!fit_with_priors(parameters, residuals, 30)) return false;
  out.h = parameters[0].value;
  out.v = parameters[1].value;
  out.shift_mm = {parameters[2].value, parameters[3].value};
  out.shift_spread_mm = {parameters[2].spread, parameters[3].spread};
  return std::isfinite(out.h) && std::isfinite(out.v);
}

bool center(const Seen& seen, const EyeShape& shape, const EyePopulation& population, Point& c) {
  if (!seen.good()) return false;
  c = eye_center_from_p1_p4(seen.p1, seen.p4, shape, population.purkinje());
  return std::isfinite(c.x) && std::isfinite(c.y);
}

}  // namespace oi::eye_p4
