// Head pose conventions (SPEC 9.2, 9.3, PLUGINS-SPEC 3.7), in one place.
//
// People, milestone 1's columns and the face stage's settings speak of yaw (+ toward the subject's right),
// pitch (+ chin up) and roll (+ right ear down). The output oi/head/orientation holds right-hand
// Euler angles about the axes of SPEC 9.2 (x forward, y to the subject's left, z up), applied in
// the order z, y, x, and the same rotation as a quaternion (w, x, y, z). A right-handed turn about
// z (up) is to the subject's left, so z = -yaw; about y (left), chin down, so y = -pitch; about x
// (forward), right ear down, so x = roll.
//
// Positions: a face stage measures the nose from the camera (to the subject's right, up, and the
// distance); oi/head/position is in the axes of SPEC 9.2 with the camera (or the screen) at the
// origin: the head is behind it (x = -distance), right is -y.
#pragma once

#include <algorithm>
#include <cmath>

#include "openiris/output_types.hpp"

namespace oi {

[[nodiscard]] inline Euler head_euler_from_ypr(double yaw, double pitch, double roll) {
  return Euler{.z = -yaw, .y = -pitch, .x = roll};
}

inline void ypr_from_head_euler(const Euler& e, double& yaw, double& pitch, double& roll) {
  yaw = -e.z;
  pitch = -e.y;
  roll = e.x;
}

/// The rotation of right-hand Euler angles (degrees) applied about z, then y, then x (intrinsic
/// ZYX), as a unit quaternion.
[[nodiscard]] inline Quaternion quaternion_from_euler_zyx(const Euler& deg) {
  constexpr double kHalfRad = 3.14159265358979323846 / 360.0;
  const double cz = std::cos(deg.z * kHalfRad), sz = std::sin(deg.z * kHalfRad);
  const double cy = std::cos(deg.y * kHalfRad), sy = std::sin(deg.y * kHalfRad);
  const double cx = std::cos(deg.x * kHalfRad), sx = std::sin(deg.x * kHalfRad);
  return Quaternion{.w = cx * cy * cz + sx * sy * sz,
                    .x = sx * cy * cz - cx * sy * sz,
                    .y = cx * sy * cz + sx * cy * sz,
                    .z = cx * cy * sz - sx * sy * cz};
}

/// Rotations as unit quaternions (w, x, y, z), Hamilton's product: (a × b) turns by b, then by a.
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
/// A turn of `deg` about z (up), right-hand: + to the subject's left.
[[nodiscard]] inline Quaternion quaternion_about_z(double deg) {
  constexpr double kHalfRad = 3.14159265358979323846 / 360.0;
  return Quaternion{.w = std::cos(deg * kHalfRad), .x = 0, .y = 0, .z = std::sin(deg * kHalfRad)};
}
/// The right-hand Euler angles (degrees, about z, then y, then x) of a unit quaternion: the inverse
/// of quaternion_from_euler_zyx.
[[nodiscard]] inline Euler euler_zyx_from_quaternion(const Quaternion& q) {
  constexpr double kDeg = 180.0 / 3.14159265358979323846;
  const double s = std::clamp(2 * (q.w * q.y - q.z * q.x), -1.0, 1.0);
  return Euler{.z = std::atan2(2 * (q.w * q.z + q.x * q.y), 1 - 2 * (q.y * q.y + q.z * q.z)) * kDeg,
               .y = std::asin(s) * kDeg,
               .x = std::atan2(2 * (q.w * q.x + q.y * q.z), 1 - 2 * (q.x * q.x + q.y * q.y)) * kDeg};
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

[[nodiscard]] inline Vec3 head_position_from_camera(double right, double up, double distance) {
  return Vec3{.x = -distance, .y = -right, .z = up};
}

inline void camera_from_head_position(const Vec3& p, double& right, double& up, double& distance) {
  right = -p.y;
  up = p.z;
  distance = -p.x;
}

}  // namespace oi
