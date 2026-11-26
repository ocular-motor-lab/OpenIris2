// Frames, poses and cameras (SPEC 9.2, PLUGINS-SPEC 8.12 part 5), in one place.
//
// Every rigid transform is a Pose: a rotation (a unit quaternion) and a translation, named by the
// frames it joins, `a_from_b` taking a point given in frame b to frame a. They compose by product
// and invert; nothing else turns or moves a point. Each camera is its Pose and its Intrinsics, the
// pinhole that takes a point in the camera's own frame (x right, y down, z forward, as the image)
// to pixels. Angles (Fick, yaw-pitch-roll, a camera's azimuth and elevation) are only where a person
// types them or reads them, never carried between computations.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>

#include "openiris/output_types.hpp"

namespace oi {

// ---- Vectors ----

[[nodiscard]] inline Vec3 operator+(const Vec3& a, const Vec3& b) { return {.x = a.x + b.x, .y = a.y + b.y, .z = a.z + b.z}; }
[[nodiscard]] inline Vec3 operator-(const Vec3& a, const Vec3& b) { return {.x = a.x - b.x, .y = a.y - b.y, .z = a.z - b.z}; }
[[nodiscard]] inline Vec3 operator-(const Vec3& a) { return {.x = -a.x, .y = -a.y, .z = -a.z}; }
[[nodiscard]] inline Vec3 operator*(double s, const Vec3& a) { return {.x = s * a.x, .y = s * a.y, .z = s * a.z}; }
[[nodiscard]] inline Vec3 operator*(const Vec3& a, double s) { return s * a; }
[[nodiscard]] inline Vec3 operator/(const Vec3& a, double s) { return {.x = a.x / s, .y = a.y / s, .z = a.z / s}; }
[[nodiscard]] inline double dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
[[nodiscard]] inline Vec3 cross(const Vec3& a, const Vec3& b) {
  return {.x = a.y * b.z - a.z * b.y, .y = a.z * b.x - a.x * b.z, .z = a.x * b.y - a.y * b.x};
}
[[nodiscard]] inline double norm(const Vec3& a) { return std::sqrt(dot(a, a)); }
/// `a` scaled to length 1; as it is when it has none.
[[nodiscard]] inline Vec3 unit(const Vec3& a) {
  const double n = norm(a);
  return n > 0 ? a / n : a;
}

// ---- Rotations: unit quaternions (w, x, y, z) ----

inline constexpr Quaternion kNoTurn{.w = 1.0, .x = 0.0, .y = 0.0, .z = 0.0};

/// Hamilton's product: (a × b) turns by b, then by a.
[[nodiscard]] inline Quaternion quaternion_product(const Quaternion& a, const Quaternion& b) {
  return Quaternion{.w = a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z,
                    .x = a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
                    .y = a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
                    .z = a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w};
}
[[nodiscard]] inline Quaternion quaternion_inverse(const Quaternion& q) {
  return Quaternion{.w = q.w, .x = -q.x, .y = -q.y, .z = -q.z};
}
/// The vector `v` turned by `q`.
[[nodiscard]] inline Vec3 rotate(const Quaternion& q, const Vec3& v) {
  // t = 2 (q × v); v + w t + q × t
  const double tx = 2 * (q.y * v.z - q.z * v.y), ty = 2 * (q.z * v.x - q.x * v.z), tz = 2 * (q.x * v.y - q.y * v.x);
  return Vec3{.x = v.x + q.w * tx + (q.y * tz - q.z * ty),
              .y = v.y + q.w * ty + (q.z * tx - q.x * tz),
              .z = v.z + q.w * tz + (q.x * ty - q.y * tx)};
}
/// A turn of `rad` about the unit `axis`, right-hand.
[[nodiscard]] inline Quaternion quaternion_about(const Vec3& axis, double rad) {
  const double s = std::sin(rad / 2);
  return Quaternion{.w = std::cos(rad / 2), .x = s * axis.x, .y = s * axis.y, .z = s * axis.z};
}
/// The rotation that takes x, y and z to the unit vectors `x`, `y`, `z` (orthonormal, right-handed).
[[nodiscard]] inline Quaternion quaternion_from_axes(const Vec3& x, const Vec3& y, const Vec3& z) {
  // The matrix whose columns are x, y, z (Shepperd's method).
  const double m00 = x.x, m10 = x.y, m20 = x.z, m01 = y.x, m11 = y.y, m21 = y.z, m02 = z.x, m12 = z.y, m22 = z.z;
  const double trace = m00 + m11 + m22;
  Quaternion q;
  if (trace > 0) {
    const double s = std::sqrt(trace + 1.0) * 2;
    q = {.w = 0.25 * s, .x = (m21 - m12) / s, .y = (m02 - m20) / s, .z = (m10 - m01) / s};
  } else if (m00 > m11 && m00 > m22) {
    const double s = std::sqrt(1.0 + m00 - m11 - m22) * 2;
    q = {.w = (m21 - m12) / s, .x = 0.25 * s, .y = (m01 + m10) / s, .z = (m02 + m20) / s};
  } else if (m11 > m22) {
    const double s = std::sqrt(1.0 + m11 - m00 - m22) * 2;
    q = {.w = (m02 - m20) / s, .x = (m01 + m10) / s, .y = 0.25 * s, .z = (m12 + m21) / s};
  } else {
    const double s = std::sqrt(1.0 + m22 - m00 - m11) * 2;
    q = {.w = (m10 - m01) / s, .x = (m02 + m20) / s, .y = (m12 + m21) / s, .z = 0.25 * s};
  }
  return q;
}
/// The angle of the turn `q` (rad, 0 to π).
[[nodiscard]] inline double turn_angle(const Quaternion& q) {
  return 2 * std::acos(std::clamp(std::abs(q.w), 0.0, 1.0));
}

// ---- Poses ----

/// A rigid transform: a point p goes to rotation·p + translation.
struct Pose {
  Quaternion rotation = kNoTurn;
  Vec3 translation{.x = 0.0, .y = 0.0, .z = 0.0};
  /// The point `p` moved.
  [[nodiscard]] Vec3 operator()(const Vec3& p) const { return rotate(rotation, p) + translation; }
  /// The direction `d` turned (directions don't move).
  [[nodiscard]] Vec3 turn(const Vec3& d) const { return rotate(rotation, d); }
};
/// `a` after `b`: (a * b)(p) = a(b(p)); a_from_b * b_from_c = a_from_c.
[[nodiscard]] inline Pose operator*(const Pose& a, const Pose& b) {
  return {.rotation = quaternion_product(a.rotation, b.rotation), .translation = a(b.translation)};
}
[[nodiscard]] inline Pose inverse(const Pose& p) {
  const Quaternion r = quaternion_inverse(p.rotation);
  return {.rotation = r, .translation = -rotate(r, p.translation)};
}

// ---- Cameras ----

/// A camera's lens, a pinhole with square pixels (PLUGINS-SPEC 8.14): a point (x, y, z) in the
/// camera's own frame (x right, y down, z forward, as the camera's body has them) shows at
/// (cx ± f·x/z, cy + f·y/z), full-sensor px, the image flipped left to right (−) when the camera
/// sees through a mirror. Not `known` when the rig doesn't give the focal length, the pixel's size
/// and the sensor's size; whether it's mirrored is known regardless.
struct Intrinsics {
  bool known = false;
  bool mirrored = false;
  double f = 0.0;             ///< px, the focal length over the pixel's size
  double cx = 0.0, cy = 0.0;  ///< px, the lens's center on the full sensor
  /// Where `p` (the camera's frame) shows. False behind the camera.
  bool project(const Vec3& p, double& x, double& y) const {
    if (!(p.z > 1e-9)) return false;
    x = cx + (mirrored ? -f : f) * p.x / p.z;
    y = cy + f * p.y / p.z;
    return true;
  }
  /// The direction (camera's frame, unit) of the line of sight through (x, y).
  [[nodiscard]] Vec3 ray(double x, double y) const {
    return unit(Vec3{.x = (x - cx) / (mirrored ? -f : f), .y = (y - cy) / f, .z = 1.0});
  }
};

/// A camera: where it is and how it's turned (`frame_from_camera`, in whatever frame it's given
/// in), and its lens.
struct Camera {
  Pose frame_from_camera;
  Intrinsics lens;
  [[nodiscard]] Vec3 position() const { return frame_from_camera.translation; }
  [[nodiscard]] Vec3 forward() const { return frame_from_camera.turn({.x = 0.0, .y = 0.0, .z = 1.0}); }
  [[nodiscard]] Vec3 right() const { return frame_from_camera.turn({.x = 1.0, .y = 0.0, .z = 0.0}); }
  [[nodiscard]] Vec3 down() const { return frame_from_camera.turn({.x = 0.0, .y = 1.0, .z = 0.0}); }
  /// Its image's right: the body's, the other way through a mirror.
  [[nodiscard]] Vec3 image_right() const { return lens.mirrored ? -right() : right(); }
  /// Where the point `p` (its frame) shows in the image. False behind the camera, or when the lens
  /// isn't known.
  bool project(const Vec3& p, double& x, double& y) const {
    return lens.known && lens.project(inverse(frame_from_camera)(p), x, y);
  }
  /// The same camera seen in another frame: `to_from_frame` takes its frame to that one.
  [[nodiscard]] Camera in(const Pose& to_from_frame) const { return {to_from_frame * frame_from_camera, lens}; }
};

/// Solves the 2 × 2 system [a b; c d] (x, y) = (r0, r1): a Newton step, or the normal equations of a least
/// squares with two unknowns. False, x and y left as they were, when the determinant is not above `min_det`
/// in magnitude (or is NaN).
inline bool solve_2x2(double a, double b, double c, double d, double r0, double r1, double& x, double& y,
                      double min_det = 1e-12) {
  const double det = a * d - b * c;
  if (!(std::abs(det) > min_det)) return false;
  x = (d * r0 - b * r1) / det;
  y = (-c * r0 + a * r1) / det;
  return true;
}
/// The inverse of [a b; c d], row-major. False, `inverse` left as it was, when the determinant is not above
/// `min_det` in magnitude (or is NaN).
inline bool invert_2x2(double a, double b, double c, double d, std::array<double, 4>& inverse, double min_det = 1e-12) {
  const double det = a * d - b * c;
  if (!(std::abs(det) > min_det)) return false;
  inverse = {d / det, -b / det, -c / det, a / det};
  return true;
}

}  // namespace oi
