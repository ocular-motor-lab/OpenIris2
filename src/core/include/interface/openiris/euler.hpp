// Euler angles, in one place (SPEC 9.3): the only conversion between a rotation (a unit quaternion) and
// the three angles a person reads or a file records. Inside, a rotation is a quaternion.
//
// The frame (SPEC 9.2) is x forward, y to the subject's right, z down, right-handed, so the right-hand
// rule is the subject's: a turn about z (down) is + to the right (yaw; an eye's horizontal angle H), about
// y (right) + up (pitch; V: the right-hand turn about y raises the nose), about x (forward) + clockwise as
// the subject sees (right ear down; roll; an eye's torsion T). The angles are the plain Euler angles of the
// quaternion, applied about z, then y, then x (intrinsic ZYX, "Fick" for an eye: horizontal, vertical,
// torsion), with no negation, for the eyes, the head, the cameras and the trackers alike.
#pragma once

#include <algorithm>
#include <cmath>

#include "openiris/geometry.hpp"
#include "openiris/output_types.hpp"

namespace oi {

/// The rotation of Euler angles (degrees) applied about z, then y, then x (intrinsic ZYX), as a unit
/// quaternion.
[[nodiscard]] inline Quaternion quaternion_from_euler_zyx(const Euler& deg) {
  constexpr double kHalfRad = kPi / 360.0;
  const double cz = std::cos(deg.z * kHalfRad), sz = std::sin(deg.z * kHalfRad);
  const double cy = std::cos(deg.y * kHalfRad), sy = std::sin(deg.y * kHalfRad);
  const double cx = std::cos(deg.x * kHalfRad), sx = std::sin(deg.x * kHalfRad);
  return Quaternion{.w = cx * cy * cz + sx * sy * sz,
                    .x = sx * cy * cz - cx * sy * sz,
                    .y = cx * sy * cz + sx * cy * sz,
                    .z = cx * cy * sz - sx * sy * cz};
}

/// The Euler angles (degrees, about z, then y, then x) of a unit quaternion: the inverse of
/// quaternion_from_euler_zyx.
[[nodiscard]] inline Euler euler_zyx_from_quaternion(const Quaternion& q) {
  const double s = std::clamp(2 * (q.w * q.y - q.z * q.x), -1.0, 1.0);
  return Euler{.z = std::atan2(2 * (q.w * q.z + q.x * q.y), 1 - 2 * (q.y * q.y + q.z * q.z)) * kDegPerRad,
               .y = std::asin(s) * kDegPerRad,
               .x = std::atan2(2 * (q.w * q.x + q.y * q.z), 1 - 2 * (q.x * q.x + q.y * q.y)) * kDegPerRad};
}

/// The unit vector of a direction given by its horizontal angle `h` (+ to the subject's right) and vertical
/// angle `v` (+ up), degrees: the line of sight of Fick angles (h, v), (cos v cos h, cos v sin h, -sin v).
[[nodiscard]] inline Vec3 direction_of_angles(double h_deg, double v_deg) {
  const double h = h_deg * kRadPerDeg, v = v_deg * kRadPerDeg;
  return Vec3{.x = std::cos(v) * std::cos(h), .y = std::cos(v) * std::sin(h), .z = -std::sin(v)};
}

/// The horizontal and vertical angles (degrees) of the direction `d`: the inverse of direction_of_angles.
inline void angles_of_direction(const Vec3& d, double& h_deg, double& v_deg) {
  h_deg = std::atan2(d.y, d.x) * kDegPerRad;
  v_deg = std::asin(std::clamp(-d.z, -1.0, 1.0)) * kDegPerRad;
}

/// A head seen by a camera, from the camera (the camera at the origin, the head behind it, facing it): its
/// position in the frame's axes from the nose's place as the camera sees it, to the subject's right and up,
/// and the distance (mm). x is -distance: the head is behind the camera's own forward.
[[nodiscard]] inline Vec3 head_position_from_camera(double right, double up, double distance) {
  return Vec3{.x = -distance, .y = right, .z = -up};
}

inline void camera_from_head_position(const Vec3& p, double& right, double& up, double& distance) {
  right = p.y;
  up = -p.z;
  distance = -p.x;
}

}  // namespace oi
