// The eye's shape and corners (PLUGINS-SPEC 8.5): EyeShape's derived numbers, plausibility, and their JSON as the eye model keeps them. Declared in eye_model.hpp.
#include "openiris/eye_model.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <span>
#include <vector>

#include "openiris/calibration.hpp"
#include "openiris/eye_population.hpp"
#include "openiris/globe.hpp"
#include "openiris/head_angles.hpp"
#include "openiris/rig.hpp"
#include "openiris/stats.hpp"

namespace oi {

using Json = nlohmann::json;

EyeShape EyeShape::scaled_to(double pupil_distance) const {
  const double f = pupil_distance / pupil_distance_mm;
  return {.pupil_distance_mm = pupil_distance, .cornea_offset_mm = f * cornea_offset_mm, .cornea_radius_mm = f * cornea_radius_mm};
}

double EyeShape::limbus_depth_mm(double cornea_offset_mm, double cornea_radius_mm, double iris_mm) {
  const double half = 0.5 * iris_mm;
  if (!(half > 0) || !(cornea_radius_mm > half)) return kNaN;
  return cornea_offset_mm + std::sqrt(cornea_radius_mm * cornea_radius_mm - half * half);
}

double EyeShape::globe_radius_mm(double cornea_offset_mm, double cornea_radius_mm, double iris_mm) {
  const double limbus = limbus_depth_mm(cornea_offset_mm, cornea_radius_mm, iris_mm);
  return std::isfinite(limbus) ? std::hypot(limbus, 0.5 * iris_mm) : kNaN;
}

EyeShape EyeShape::from_cornea(double cornea_offset_mm, double cornea_radius_mm, double iris_mm, double pupil_offset_mm) {
  const double limbus = limbus_depth_mm(cornea_offset_mm, cornea_radius_mm, iris_mm);
  if (!std::isfinite(limbus)) return {.pupil_distance_mm = kNaN, .cornea_offset_mm = kNaN, .cornea_radius_mm = kNaN};
  return {.pupil_distance_mm = limbus - pupil_offset_mm, .cornea_offset_mm = cornea_offset_mm, .cornea_radius_mm = cornea_radius_mm};
}

EyeShape EyeShape::with_globe_radius(double iris_mm, double radius_mm) const {
  const double half = 0.5 * iris_mm;
  if (!(half > 0) || !(radius_mm > half) || !(cornea_radius_mm > half)) return *this;
  const double limbus = limbus_depth_mm(cornea_offset_mm, cornea_radius_mm, iris_mm);
  if (!std::isfinite(limbus)) return *this;
  const double center = std::sqrt(radius_mm * radius_mm - half * half) - std::sqrt(cornea_radius_mm * cornea_radius_mm - half * half);
  const EyeShape out = from_cornea(center, cornea_radius_mm, iris_mm, limbus - pupil_distance_mm);
  return out.plausible() ? out : *this;
}

bool EyeShape::plausible() const {
  return pupil_distance_mm > 0 && cornea_radius_mm > 0 &&
         cornea_offset_mm >= min_cornea_offset_mm() && cornea_offset_mm <= max_cornea_offset_mm();
}

Json eye_shape_json(const EyeShape& shape) {
  return {{"pupil_distance_mm", shape.pupil_distance_mm},
          {"cornea_offset_mm", shape.cornea_offset_mm},
          {"cornea_radius_mm", shape.cornea_radius_mm}};
}

bool eye_shape_from_json(const Json& values, EyeShape& shape) {
  if (!values.is_object()) return false;
  for (const char* k : {"pupil_distance_mm", "cornea_offset_mm", "cornea_radius_mm"}) {
    if (!values.contains(k) || !values[k].is_number()) return false;
  }
  const EyeShape read{.pupil_distance_mm = values["pupil_distance_mm"].get<double>(),
                      .cornea_offset_mm = values["cornea_offset_mm"].get<double>(),
                      .cornea_radius_mm = values["cornea_radius_mm"].get<double>()};
  if (!read.plausible()) return false;
  shape = read;
  return true;
}

bool EyeCorners::plausible(const EyeShape& shape) const {
  const double apex = shape.apex_mm();
  const bool apart = std::abs(inner_h - outer_h) > 1e-6 || std::abs(inner_v - outer_v) > 1e-6;
  return radius_mm >= apex - 1e-9 && radius_mm <= 3 * apex && apart && std::abs(inner_h) < 180 &&
         std::abs(outer_h) < 180 && std::abs(inner_v) < 90 && std::abs(outer_v) < 90;
}

EyeCorners typical_corners(int eye, const EyeShape& shape) {
  constexpr double kAzimuth = 55.0, kInnerV = -2.0, kOuterV = 3.0;
  const double nasal = eye == 0 ? 1.0 : -1.0;  // the left eye's nose is to its right
  return {.radius_mm = shape.apex_mm(),
          .inner_h = nasal * kAzimuth,
          .inner_v = kInnerV,
          .outer_h = -nasal * kAzimuth,
          .outer_v = kOuterV};
}

Json eye_corners_json(const EyeCorners& c) {
  return {{"radius_mm", c.radius_mm},
          {"inner", {{"h", c.inner_h}, {"v", c.inner_v}}},
          {"outer", {{"h", c.outer_h}, {"v", c.outer_v}}},
          {"placed", c.placed}};
}

bool eye_corners_from_json(const Json& lids, const EyeShape& shape, EyeCorners& corners) {
  if (!lids.is_object() || !lids.contains("radius_mm") || !lids["radius_mm"].is_number() || !lids.contains("placed") ||
      !lids["placed"].is_boolean()) {
    return false;
  }
  auto point = [&](const char* k, double& h, double& v) {
    const Json& p = lids.value(k, Json());
    if (!p.is_object() || !p.contains("h") || !p.contains("v") || !p["h"].is_number() || !p["v"].is_number()) {
      return false;
    }
    h = p["h"].get<double>();
    v = p["v"].get<double>();
    return true;
  };
  EyeCorners read{.radius_mm = lids["radius_mm"].get<double>(), .placed = lids["placed"].get<bool>()};
  if (!point("inner", read.inner_h, read.inner_v) || !point("outer", read.outer_h, read.outer_v) || !read.plausible(shape)) {
    return false;
  }
  corners = read;
  return true;
}

}  // namespace oi
