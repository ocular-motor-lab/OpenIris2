// P4 in the eye model (docs/spec/P4-SPEC.md 9, PLUGINS-SPEC 8.5.3; eye_p4.hpp): the model of the fourth Purkinje image the eye model's joint fit and its
// gaze use when P1 and P4 are in the pipeline (the eye model's glints and P4 inputs both connected).
//
// A grid is one fit (the eye model's: the eye, its cornea and the camera shown against the pupil at each target), and P1 and P4 are in it, both reflections of the
// rig's light traced through the eye's surfaces (`eye_purkinje`, the ray tracer the renderer draws with): P1 off the cornea's front, P4 off the lens's back, seen
// back through the lens and the cornea, from where the light and the camera really are and wherever the head has put the eye. Nothing in P4 is fitted for the head's
// move or the light's angle: the optics give them. The lens is the population's at the eye's size (the lens's front is where the cornea shows the pupil, its
// thickness and front radius and the indices the population's), and its back radius, as a share of the eye's size, is the one number of it the fit moves: the
// data say how far (`from_data`). It is where what the cornea and the pupil do not explain of P4 − P1 goes, not a measured lens.
//
// Gaze is the model run backwards on every frame: the line of sight, and the eye's shift against where it was placed, that make the fitted eye show P1 and P4
// as seen, each weighted as the fit weights it (the lights are not collimated, so a shift moves P1 and P4 by different amounts: the model has those). One target
// and placing by hand set nothing: the model says where P4 shows, and what it leaves at the target is said.
#include "openiris/eye_p4.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>

#include "openiris/eye_purkinje.hpp"
#include "openiris/glint_pattern.hpp"
#include "openiris/p4.hpp"
#include "openiris/stats.hpp"

namespace oi::eye_p4 {

namespace {

/// The population's lens at the eye's size: every length of it a fixed share of the globe's radius (the lens grows with the eye as the cornea does), but the back
/// radius, which is `back_share` of the globe's radius (the one number of the lens the fit moves).
EyeLens lens_of(const EyePopulation& population, const Eye3D& eye, double back_share) {
  const double globe = EyeShape::globe_radius_mm(eye.shape.cornea_offset_mm, eye.shape.cornea_radius_mm, eye.iris_mm);
  EyeLens lens = EyeLens::of(population);
  lens.thickness_mm *= globe / population.radius_mm;
  lens.front_radius_mm *= globe / population.radius_mm;
  lens.back_radius_mm = back_share * globe;
  return lens;
}

Json lens_json(const EyeLens& lens) {
  return {{"thickness", lens.thickness_mm}, {"front_radius", lens.front_radius_mm}, {"back_radius", lens.back_radius_mm},
          {"index", lens.index}, {"cortex_index", lens.cortex_index}};
}

bool lens_from_json(const Json& j, EyeLens& lens) {
  if (!j.is_object()) return false;
  for (const char* key : {"thickness", "front_radius", "back_radius", "index", "cortex_index"}) {
    if (!j.contains(key) || !j[key].is_number()) return false;
  }
  lens = {.thickness_mm = j["thickness"].get<double>(),
          .front_radius_mm = j["front_radius"].get<double>(),
          .back_radius_mm = j["back_radius"].get<double>(),
          .index = j["index"].get<double>(),
          .cortex_index = j["cortex_index"].get<double>()};
  return true;
}

/// P4 as the eye shows it when the pupil's axis is `axis`: the center of the lights' images (a light's image is what the optics give for that light; with
/// several, the centroid of what the P4 step finds is not one of them, so their mean is the model's, as P1's is), through the camera. False when no light's
/// image reaches the camera.
bool p4_at(const Eye3D& eye, const std::vector<Vec3>& lights, const EyeSurfaces& surfaces, const Vec3& axis, Point& p4) {
  double sx = 0, sy = 0;
  int n = 0;
  for (const Vec3& light : lights) {
    double x = 0, y = 0;
    if (!eye_purkinje(eye, surfaces, axis, light, 3, x, y, true)) continue;
    sx += x;
    sy += y;
    ++n;
  }
  if (n == 0) return false;
  p4 = {sx / n, sy / n};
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

struct Left {
  double rms1 = 0, largest1 = 0, rms4 = 0, largest4 = 0;
  std::vector<Point> unreached;  ///< (h, v), deg
};

/// "; the model shows no P1 or P4 at (h, v), …" for the targets left out, or nothing.
std::string unreached_note(const Left& left) {
  std::string note;
  for (std::size_t i = 0; i < left.unreached.size(); ++i) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%s(%.1f°, %.1f°)", i == 0 ? "; the model shows no P1 or P4 at " : ", ", left.unreached[i].x, left.unreached[i].y);
    note += buf;
  }
  return note;
}

Json unreached_json(const Left& left) {
  Json j = Json::array();
  for (const Point& u : left.unreached) j.push_back({{"h", u.x}, {"v", u.y}});
  return j;
}

/// What the model leaves of P1 and P4 at the targets (px, rms over the targets' coordinates, and the largest), with the eye's `surfaces`. A target at which the
/// model shows no P1 or no P4 (the light's image does not reach the camera at that gaze, with the eye and the rig as they are) is left out and listed in
/// `unreached`, as the fit leaves out what it cannot explain; false when fewer than `at_least` of the others have P1 and P4 (`message` says so).
bool leave(const Placed& se, const EyeSurfaces& surfaces, const std::vector<Target>& targets, std::size_t at_least, Left& out, std::string& message) {
  double ss1 = 0, ss4 = 0;
  std::size_t n = 0;
  out = {};
  for (const Target& t : targets) {
    if (!t.seen.good()) continue;
    Eye3D moved = se.eye;  // where the head's wander had it at this target
    moved.rest_center = se.eye.rest_center + t.shift;
    const Vec3 axis = pupil_axis_of(moved, fick_direction(t.h, t.v), 0.0);
    Point p1, p4;
    if (!p1_at(Placed{moved, se.lights, se.glint_offset}, axis, p1) || !p4_at(moved, se.lights, surfaces, axis, p4)) {
      out.unreached.push_back({t.h, t.v});
      continue;
    }
    const double e1x = t.seen.p1.x - p1.x, e1y = t.seen.p1.y - p1.y, e4x = t.seen.p4.x - p4.x, e4y = t.seen.p4.y - p4.y;
    ss1 += e1x * e1x + e1y * e1y;
    ss4 += e4x * e4x + e4y * e4y;
    out.largest1 = std::max(out.largest1, std::max(std::abs(e1x), std::abs(e1y)));
    out.largest4 = std::max(out.largest4, std::max(std::abs(e4x), std::abs(e4y)));
    ++n;
  }
  if (n < at_least || n == 0) {
    message = "too few targets with P1 and P4 that the model shows" + unreached_note(out);
    return false;
  }
  out.rms1 = std::sqrt(ss1 / (2.0 * static_cast<double>(n)));
  out.rms4 = std::sqrt(ss4 / (2.0 * static_cast<double>(n)));
  return true;
}

}  // namespace

std::vector<PriorParameter> parameters(const EyePopulation& population) {
  const double share = population.optics.lens_back_radius.mean;
  return {{.name = "lens_back_radius_fraction", .value = share, .mean = share, .width = kLensBackSd * share, .step = 1e-4, .lo = 1e-3}};
}

bool shown(const EyePopulation& population, const Eye3D& eye, const std::vector<Vec3>& lights, const Vec3& axis, const std::vector<double>& parameters,
           Point& p4) {
  EyeSurfaces surfaces;
  return !parameters.empty() && EyeSurfaces::from_eye(eye.shape, eye.iris_mm, lens_of(population, eye, parameters[0]), surfaces) &&
         p4_at(eye, lights, surfaces, axis, p4);
}

bool settle(const EyePopulation& population, const Placed& se, const std::vector<double>& parameters, const std::vector<Target>& targets, Json& values,
            std::string& message) {
  const Eye3D& eye = se.eye;
  EyeSurfaces surfaces;
  if (parameters.empty() || !EyeSurfaces::from_eye(eye.shape, eye.iris_mm, lens_of(population, eye, parameters[0]), surfaces)) {
    message = "the fitted lens gives no P4";
    return false;
  }
  Left left;
  if (!leave(se, surfaces, targets, 5, left, message)) return false;
  const EyeLens lens = lens_of(population, eye, parameters[0]), typical = lens_of(population, eye, population.optics.lens_back_radius.mean);
  values = Json::object();
  values["lens_mm"] = lens_json(lens);
  values["population_lens_mm"] = lens_json(typical);
  values["residual_px"] = {{"p1", left.rms1}, {"p1_max", left.largest1}, {"p4", left.rms4}, {"p4_max", left.largest4}};
  if (!left.unreached.empty()) values["unreached"] = unreached_json(left);
  char buf[260];
  std::snprintf(buf, sizeof buf,
                "P4 is the lens's back surface's image: the lens %.2f mm thick, its back radius %.2f mm (the %s eye's: %.2f and %.2f); at the targets the model leaves "
                "P1 %.2f px rms (%.2f at most) and P4 %.2f px rms (%.2f at most)",
                lens.thickness_mm, lens.back_radius_mm, population.name.c_str(), typical.thickness_mm, typical.back_radius_mm, left.rms1, left.largest1, left.rms4,
                left.largest4);
  message = buf + unreached_note(left);
  return true;
}

bool place(const std::vector<Target>& targets, const Placed& se, const EyePopulation& population, const Json& previous, Json& values, std::string& message) {
  if (targets.empty()) {
    message = "no P1 and P4 at the target";
    return false;
  }
  // The lens of the eye model in effect, else the population's: before a grid, the subject's kind of eye's P4. A target sets nothing: what the model leaves of
  // P4 there is said, not taken up.
  EyeLens lens = lens_of(population, se.eye, population.optics.lens_back_radius.mean);
  if (previous.is_object() && previous.contains("lens_mm")) (void)lens_from_json(previous["lens_mm"], lens);
  EyeSurfaces surfaces;
  if (!EyeSurfaces::from_eye(se.eye.shape, se.eye.iris_mm, lens, surfaces)) {
    message = "the " + population.name + " eye's lens gives no P4";
    return false;
  }
  Left left;
  if (!leave(se, surfaces, targets, 1, left, message)) return false;
  values = previous.is_object() ? previous : Json::object();
  values["lens_mm"] = lens_json(lens);
  values["residual_px"] = {{"p1", left.rms1}, {"p1_max", left.largest1}, {"p4", left.rms4}, {"p4_max", left.largest4}};
  if (!left.unreached.empty()) values["unreached"] = unreached_json(left);
  char buf[200];
  std::snprintf(buf, sizeof buf, "at the target the model leaves P1 %.2f px off and P4 %.2f px", left.rms1, left.rms4);
  message = buf + unreached_note(left);
  return true;
}

bool gaze(const Seen& seen, const Placed& se, const Json& values, Solved& out) {
  EyeLens lens;
  EyeSurfaces surfaces;
  if (!seen.good() || !values.contains("lens_mm") || !lens_from_json(values["lens_mm"], lens) ||
      !EyeSurfaces::from_eye(se.eye.shape, se.eye.iris_mm, lens, surfaces)) {
    return false;
  }
  const Vec3 right = se.eye.camera.right(), down = se.eye.camera.down();
  constexpr double kInf = std::numeric_limits<double>::infinity();
  const double sigma = kNoisePx;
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
    if (!p1_at(Placed{moved, se.lights, se.glint_offset}, axis, p1) || !p4_at(moved, se.lights, surfaces, axis, p4)) return false;
    r = {(seen.p1.x - p1.x) / sigma, (seen.p1.y - p1.y) / sigma, (seen.p4.x - p4.x) / sigma, (seen.p4.y - p4.y) / sigma};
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
