// The eye's center in the image, the slip's measure (slip.hpp).
#include "openiris/slip.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace oi {

SlipGeometry slip_geometry(const EyeView& view, const std::vector<RigLight>& lights, const EyeShape& shape) {
  SlipGeometry g;
  const double p = shape.pupil_distance_mm, c = shape.cornea_offset_mm, r = shape.cornea_radius_mm;
  // The cornea's center, the eye looking straight ahead where it usually is; the camera, and the
  // nearest light (none: a light at the camera).
  const Vec3 cornea = view.place + Vec3{.x = c, .y = 0.0, .z = 0.0};
  const Vec3 lens = view.rig_camera.position();
  const double camera = norm(lens - cornea);
  double light = camera;
  Vec3 nearest = lens;
  for (const auto& l : lights) {
    const Vec3 at{.x = l.x, .y = l.y, .z = l.z};
    if (const double dl = norm(at - cornea); dl < light) {
      light = dl;
      nearest = at;
    }
  }
  if (camera > 1.0 && light > 1.0) {
    g.glint_shift = std::max(0.1, 1.0 - r / 2 * (1.0 / light + 1.0 / camera));
  }
  // In the image: the glint, on the cornea's surface, is nearer the camera than the pupil, so its
  // image moves that much more for the same move (5 % at 70 mm).
  const double glint_depth = view.distance - c - r;
  if (glint_depth > 1.0 && view.distance > p) g.glint_shift *= (view.distance - p) / glint_depth;
  const double share = c * g.glint_shift / p;
  g.k = share / (1.0 - share);
  const double gain = (1.0 + g.k) * g.glint_shift - g.k;  // how far q moves for the eye's own move
  // The center's image moves less than the pupil's: it's farther.
  const double depth = view.distance > p ? (view.distance - p) / view.distance : 1.0;
  if (gain > 0.2) g.scale = depth / gain;
  g.to_center = {g.scale, 0.0, 0.0, g.scale};
  if (!view.rig_camera.lens.known) return g;
  g.ax = view.rig_camera.lens.cx;
  g.ay = view.rig_camera.lens.cy;
  // Through the rig's pinhole: the eye moved 1 mm left, then 1 mm up (finite differences over half
  // a mm each way).
  std::array<EyeImagePoints, 4> at{};
  constexpr double kStep = 0.5;  // mm
  const Vec3 o = view.place;
  const std::array<Vec3, 4> places = {Vec3{o.x, o.y - kStep, o.z}, Vec3{o.x, o.y + kStep, o.z}, Vec3{o.x, o.y, o.z - kStep},
                                      Vec3{o.x, o.y, o.z + kStep}};
  for (std::size_t i = 0; i < 4; ++i) {
    if (!eye_image_points(view.rig_camera, shape, nearest, places[i], at[i])) return g;
  }
  auto per_mm = [&](double EyeImagePoints::* x, double EyeImagePoints::* y) {
    return std::array<double, 4>{(at[1].*x - at[0].*x) / (2 * kStep), (at[3].*x - at[2].*x) / (2 * kStep),
                                 (at[1].*y - at[0].*y) / (2 * kStep), (at[3].*y - at[2].*y) / (2 * kStep)};
  };
  g.pupil_per_mm = per_mm(&EyeImagePoints::px, &EyeImagePoints::py);
  g.glint_per_mm = per_mm(&EyeImagePoints::gx, &EyeImagePoints::gy);
  g.center_per_mm = per_mm(&EyeImagePoints::cx, &EyeImagePoints::cy);
  // q's move per mm, inverted: the center's move for q's.
  std::array<double, 4> q{};
  for (std::size_t i = 0; i < 4; ++i) q[i] = (1 + g.k) * g.glint_per_mm[i] - g.k * g.pupil_per_mm[i];
  const double det = q[0] * q[3] - q[1] * q[2];
  if (!(std::abs(det) > 1e-9)) return g;
  const std::array<double, 4> inv = {q[3] / det, -q[1] / det, -q[2] / det, q[0] / det};
  const auto& m = g.center_per_mm;
  g.to_center = {m[0] * inv[0] + m[1] * inv[2], m[0] * inv[1] + m[1] * inv[3], m[2] * inv[0] + m[3] * inv[2],
                 m[2] * inv[1] + m[3] * inv[3]};
  g.exact = true;
  return g;
}

Point eye_center_in_image(const SlipGeometry& g, const Point& glint, const Point& pupil) {
  // q doesn't move when the eye turns; about the lens's center, to_center makes its moves the
  // center's image's when the eye moves against the camera.
  const double qx = (1 + g.k) * glint.x - g.k * pupil.x - g.ax, qy = (1 + g.k) * glint.y - g.k * pupil.y - g.ay;
  const auto& m = g.to_center;
  return {g.ax + m[0] * qx + m[1] * qy, g.ay + m[2] * qx + m[3] * qy};
}

}  // namespace oi
