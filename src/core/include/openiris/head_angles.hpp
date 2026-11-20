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

#include "openiris/geometry.hpp"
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
[[nodiscard]] inline Vec3 head_position_from_camera(double right, double up, double distance) {
  return Vec3{.x = -distance, .y = -right, .z = up};
}

inline void camera_from_head_position(const Vec3& p, double& right, double& up, double& distance) {
  right = -p.y;
  up = p.z;
  distance = -p.x;
}

}  // namespace oi
