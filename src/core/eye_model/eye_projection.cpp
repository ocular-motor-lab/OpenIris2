// The eye turned and projected (PLUGINS-SPEC 8.5): Fick angles and the orientation they make, Listing's law, kappa, the eye's pupil and glint through a camera, and back. Declared in eye_model.hpp.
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
#include "openiris/euler.hpp"
#include "openiris/eye_surfaces.hpp"
#include "openiris/rig.hpp"
#include "openiris/stats.hpp"

namespace oi {

using Json = nlohmann::json;

Vec3 fick_direction(double h_deg, double v_deg) { return direction_of_angles(h_deg, v_deg); }

double fick_angle_between(double h1_deg, double v1_deg, double h2_deg, double v2_deg) {
  const Vec3 a = fick_direction(h1_deg, v1_deg), b = fick_direction(h2_deg, v2_deg);
  return std::atan2(norm(cross(a, b)), dot(a, b)) / kRadPerDeg;
}

Quaternion fick_quaternion(double h_deg, double v_deg, double torsion_deg) {
  // Fick's angles are the Euler angles about z (down: + to the right), then y (right: + up), then x (forward: + clockwise).
  return quaternion_from_euler_zyx({.z = h_deg, .y = v_deg, .x = torsion_deg});
}

namespace {
/// A turn of `rad` about the unit vector `axis`, right-hand.
Quaternion turn_about(const Vec3& axis, double rad) {
  const double s = std::sin(rad / 2);
  return {.w = std::cos(rad / 2), .x = s * axis.x, .y = s * axis.y, .z = s * axis.z};
}
/// Listing's law's orientation looking along `line` (unit): from straight ahead (x) about x × line.
Quaternion listing_turn(const Vec3& line) {
  const double side = std::hypot(line.y, line.z);  // |x × line|
  if (side < 1e-15) return {.w = 1.0, .x = 0.0, .y = 0.0, .z = 0.0};
  return turn_about({.x = 0.0, .y = -line.z / side, .z = line.y / side}, std::atan2(side, line.x));
}
constexpr Vec3 kAhead{.x = 1.0, .y = 0.0, .z = 0.0};
}  // namespace

namespace {
/// The turn that pitches straight ahead up to Listing's primary position (a turn about y, right: + raises the nose).
Quaternion primary_turn(double primary_pitch_deg) { return turn_about({.x = 0.0, .y = 1.0, .z = 0.0}, primary_pitch_deg * kRadPerDeg); }
}  // namespace

Quaternion eye_orientation(const Vec3& line, double torsion_deg, double primary_pitch_deg) {
  if (primary_pitch_deg == 0.0) return quaternion_product(turn_about(line, torsion_deg * kRadPerDeg), listing_turn(line));
  // Listing's law holds in the frame of its plane: the line there, the turn there, the frame's turn after.
  const Quaternion frame = primary_turn(primary_pitch_deg);
  const Vec3 in_plane = rotate(quaternion_inverse(frame), line);
  return quaternion_product(frame, quaternion_product(turn_about(in_plane, torsion_deg * kRadPerDeg), listing_turn(in_plane)));
}

double listing_torsion(const Quaternion& orientation, double primary_pitch_deg) {
  const Quaternion frame = primary_turn(primary_pitch_deg);
  const Quaternion in_plane = quaternion_product(quaternion_inverse(frame), orientation);
  const Vec3 line = rotate(in_plane, kAhead);
  const Quaternion own = quaternion_product(in_plane, quaternion_inverse(listing_turn(line)));
  return 2.0 * std::atan2(own.x * line.x + own.y * line.y + own.z * line.z, own.w) / kRadPerDeg;
}

Quaternion kappa_turn(double kappa_h, double kappa_v) { return fick_quaternion(-kappa_h, -kappa_v, 0.0); }

Vec3 line_of_sight(const Vec3& pupil_axis, double kappa_h, double kappa_v, double torsion, double primary_pitch_deg,
                   double tolerance_rad) {
  // The line of sight turned until its eye's pupil axis is the one given: each step turns it as far
  // as the axis is off, which shrinks the miss by about kappa's share (12 steps at most to 1e-13,
  // gaze to 35°, kappa to 8°).
  const Quaternion k = kappa_turn(kappa_h, kappa_v);
  Vec3 line = rotate(quaternion_inverse(k), pupil_axis);  // as if the eye were straight ahead
  for (int step = 0; step < 30; ++step) {
    const Vec3 axis = rotate(quaternion_product(eye_orientation(line, torsion, primary_pitch_deg), k), kAhead);
    const Vec3 miss{.x = axis.y * pupil_axis.z - axis.z * pupil_axis.y, .y = axis.z * pupil_axis.x - axis.x * pupil_axis.z,
                    .z = axis.x * pupil_axis.y - axis.y * pupil_axis.x};
    const double sine = std::sqrt(miss.x * miss.x + miss.y * miss.y + miss.z * miss.z);
    const double angle = std::atan2(sine, axis.x * pupil_axis.x + axis.y * pupil_axis.y + axis.z * pupil_axis.z);
    if (angle < tolerance_rad) break;
    line = rotate(turn_about({.x = miss.x / sine, .y = miss.y / sine, .z = miss.z / sine}, angle), line);
    const double n = std::sqrt(line.x * line.x + line.y * line.y + line.z * line.z);
    line = {.x = line.x / n, .y = line.y / n, .z = line.z / n};
  }
  return line;
}

Vec3 pupil_axis_of(const Eye3D& eye, const Vec3& line, double torsion_deg) {
  return rotate(quaternion_product(eye_orientation(line, torsion_deg, eye.primary_pitch_deg), kappa_turn(eye.kappa_h, eye.kappa_v)),
                kAhead);
}

bool eye_project(const Eye3D& eye, const Vec3& line, double torsion_deg, double& x, double& y) {
  const Vec3 axis = pupil_axis_of(eye, line, torsion_deg);
  const Vec3 pupil = eye_on_axis(eye, axis, eye.shape.pupil_distance_mm);
  // The pupil faces the camera: it's on the sphere's side toward it.
  if (!(dot(axis, eye.camera.position() - pupil) > 0)) return false;
  return eye.camera.project(pupil, x, y);
}

namespace {
/// The pupil's center's shift with its size (`PupilSizeTerm`) as a vector in the head's frame (mm), the eye turned by `q` (eye → head) with its
/// pupil's axis `axis`: (right, up) in the eye's frame, so it turns with the eye. Zero without the term or a diameter.
Vec3 pupil_size_shift(const Eye3D& eye, const Quaternion& q, const Vec3& axis, double diameter_mm) {
  const PupilSizeTerm& t = eye.pupil_size;
  if (!t.fitted() || !std::isfinite(diameter_mm)) return {.x = 0.0, .y = 0.0, .z = 0.0};
  // The pupil's axis off the direction to the camera, along the camera's right and down seen from the eye.
  const Vec3 toward = unit(eye.camera.position() - eye.rest_center);
  auto across = [&](const Vec3& a) { return unit(a - dot(a, toward) * toward); };
  const Vec3 right = across(eye.camera.right()), down = across(eye.camera.down());
  const double gx = std::asin(std::clamp(dot(axis, right), -1.0, 1.0)) / kRadPerDeg;
  const double gy = std::asin(std::clamp(dot(axis, down), -1.0, 1.0)) / kRadPerDeg;
  const double change = diameter_mm - t.reference_mm;
  const double to_right = (t.shift[0] + t.slope[0][0] * gx + t.slope[0][1] * gy) * change;
  const double up = (t.shift[1] + t.slope[1][0] * gx + t.slope[1][1] * gy) * change;
  return rotate(q, Vec3{.x = 0.0, .y = to_right, .z = -up});  // the subject's right is +y and up is -z in the eye's frame
}
}  // namespace

bool eye_project(const Eye3D& eye, const Vec3& line, double torsion_deg, double diameter_mm, double& x, double& y) {
  const Quaternion q = quaternion_product(eye_orientation(line, torsion_deg, eye.primary_pitch_deg), kappa_turn(eye.kappa_h, eye.kappa_v));
  const Vec3 axis = rotate(q, kAhead);
  const Vec3 pupil = eye_on_axis(eye, axis, eye.shape.pupil_distance_mm) + pupil_size_shift(eye, q, axis, diameter_mm);
  if (!(dot(axis, eye.camera.position() - pupil) > 0)) return false;
  return eye.camera.project(pupil, x, y);
}

bool eye_pupil_without_size_term(const Eye3D& eye, double x, double y, double diameter_mm, double& cx, double& cy) {
  cx = x;
  cy = y;
  if (!eye.pupil_size.fitted() || !std::isfinite(diameter_mm)) return true;
  // The term moves the pupil in the image by a few pixels, a little differently at each gaze: the shift at the gaze the pupil shows
  // without it, taken off, then the gaze again: it settles in a few rounds.
  for (int round = 0; round < 8; ++round) {
    Vec3 axis;
    if (!eye_pupil_axis(eye, cx, cy, axis)) return false;
    const Vec3 line = line_of_sight(axis, eye.kappa_h, eye.kappa_v, 0.0, eye.primary_pitch_deg);
    const Quaternion q = quaternion_product(eye_orientation(line, 0.0, eye.primary_pitch_deg), kappa_turn(eye.kappa_h, eye.kappa_v));
    const Vec3 on = eye_on_axis(eye, axis, eye.shape.pupil_distance_mm);
    double x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    if (!eye.camera.project(on, x0, y0) || !eye.camera.project(on + pupil_size_shift(eye, q, axis, diameter_mm), x1, y1)) return false;
    const double nx = x - (x1 - x0), ny = y - (y1 - y0);
    const bool settled = std::hypot(nx - cx, ny - cy) < 1e-9;
    cx = nx;
    cy = ny;
    if (settled) break;
  }
  return true;
}

bool eye_sphere_point(const Eye3D& eye, double x, double y, double radius_mm, Vec3& p) {
  if (!eye.camera.lens.known) return false;
  // The ray o + t d meets |p − c| = r at t² + 2 t d·(o − c) + |o − c|² − r² = 0: the nearer root.
  const Vec3 o = eye.camera.position(), d = eye.camera.frame_from_camera.turn(eye.camera.lens.ray(x, y));
  const Vec3 oc = o - eye.rest_center;
  const double b = dot(d, oc), q = b * b - (dot(oc, oc) - radius_mm * radius_mm);
  if (!(q >= 0)) return false;
  const double t = -b - std::sqrt(q);
  if (!(t > 0)) return false;
  p = oc + t * d;
  return true;
}

double eye_ray_distance(const Eye3D& eye, double x, double y) {
  if (!eye.camera.lens.known) return kNaN;
  const Vec3 d = eye.camera.frame_from_camera.turn(eye.camera.lens.ray(x, y));
  const Vec3 oc = eye.camera.position() - eye.rest_center;
  return norm(oc - dot(oc, d) * d);
}

bool eye_pupil_axis(const Eye3D& eye, double x, double y, Vec3& axis) {
  if (!eye.camera.lens.known) return false;
  // The pupil is on an ellipsoid (PLUGINS-SPEC 8.5.3, the law): about rest − d e_x, with semi-axes (s/ρ, s/ρ, s),
  // so the camera's ray meets it in closed form, in the space that makes it a unit sphere; the point
  // there is the axis. A sphere (ρ = 1) is the pupil's sphere about the center, as before.
  const double s = eye.shape.pupil_distance_mm, reach = s + axes_offset_mm(eye);
  const Vec3 e{.x = eye.rest_center.x - axes_offset_mm(eye), .y = eye.rest_center.y, .z = eye.rest_center.z};
  const Vec3 o = eye.camera.position() - e;
  const Vec3 u = eye.camera.frame_from_camera.turn(eye.camera.lens.ray(x, y));
  const Vec3 o2{.x = o.x / reach, .y = o.y / reach, .z = o.z / s}, u2{.x = u.x / reach, .y = u.y / reach, .z = u.z / s};
  const double a = dot(u2, u2), b = dot(o2, u2), q = b * b - a * (dot(o2, o2) - 1.0);
  if (!(q >= 0)) return false;
  const double t = (-b - std::sqrt(q)) / a;  // the nearer root: the side facing the camera
  if (!(t > 0)) return false;
  axis = o2 + t * u2;
  if (axes_offset_mm(eye) == 0.0) return true;
  // The law is about the visual axis, which the pupil's axis gives through kappa (eye_center_at): the
  // ellipsoid is the first guess, then the ray meets the pupil's sphere about the center at this gaze, a few rounds.
  const Vec3 from = eye.camera.position(), ray = eye.camera.frame_from_camera.turn(eye.camera.lens.ray(x, y));
  for (int round = 0; round < 100; ++round) {
    const Vec3 center = eye_center_at(eye, axis);
    const Vec3 oc = from - center;
    const double b2 = dot(oc, ray), q2 = b2 * b2 - (dot(oc, oc) - s * s);
    if (!(q2 >= 0)) return false;
    const double t2 = -b2 - std::sqrt(q2);
    if (!(t2 > 0)) return false;
    const Vec3 next = (oc + t2 * ray) / s;
    const bool settled = norm(next - axis) < 1e-14;
    axis = next;
    if (settled) break;
  }
  return true;
}

bool eye_pupil_axis(const Eye3D& eye, double x, double y, double diameter_mm, Vec3& axis) {
  double cx = x, cy = y;
  return eye_pupil_without_size_term(eye, x, y, diameter_mm, cx, cy) && eye_pupil_axis(eye, cx, cy, axis);
}

double cornea_cap_rad(const EyeShape& shape, double iris_mm) {
  // The angle of the cornea's normal from the axis where the cornea is as wide as the iris: the conic's, which for a sphere is asin(limbus_r / r).
  const double lr = eye_outline(shape, iris_mm).limbus_radius_mm, r = shape.cornea_radius_mm, k = 1.0 + kCorneaAsphericity;
  const double w = lr * lr / (r + std::sqrt(r * r - k * lr * lr));  // behind the apex there
  return std::atan2(lr, r - k * w);
}

bool eye_glint(const Eye3D& eye, const Vec3& axis, const Vec3& light, double& x, double& y, bool cap) {
  const EyeOutline outline = eye_outline(eye.shape, eye.iris_mm);
  const Vec3 lens = eye.camera.position();
  const Vec3 cornea = eye_on_axis(eye, axis, eye.shape.cornea_offset_mm);
  const double r = eye.shape.cornea_radius_mm, apex = eye.shape.apex_mm(), k = 1.0 + kCorneaAsphericity;
  // The cornea's point whose unit normal is n (the conic's: its normal across the axis is the point's offset, along it R - k w): out along n from the axis by
  // mu, and w = (R - mu n_x) / k behind the apex.
  auto point_with_normal = [&](const Vec3& n) {
    const double nx = dot(n, axis);
    const double mu = r / std::sqrt(nx * nx + k * (1.0 - nx * nx));
    return eye_on_axis(eye, axis, apex - (r - mu * nx) / k) + mu * (n - nx * axis);
  };
  // The law of reflection: the cornea's normal at the glint halves the directions to the light and to
  // the camera, from the glint. From the cornea's center first, then from where that puts the glint.
  Vec3 n = unit(unit(light - cornea) + unit(lens - cornea));
  Vec3 glint = point_with_normal(n);
  for (int i = 0; i < 5; ++i) {
    n = unit(unit(light - glint) + unit(lens - glint));
    glint = point_with_normal(n);
  }
  if (cap) {  // past the limbus's ring: on the sclera
    const Vec3 from_center = glint - eye_center_at(eye, axis);
    const Vec3 across = from_center - dot(from_center, axis) * axis;
    if (!(dot(across, across) <= outline.limbus_radius_mm * outline.limbus_radius_mm)) return false;
  }
  return eye.camera.project(glint, x, y);
}

bool eye_project(const EyeGeometry& g, double h_deg, double v_deg, double& x, double& y) {
  // The pupil's axis: the eye turned as Listing's law says for this line of sight, kappa fixed in it.
  const Vec3 axis = rotate(quaternion_product(eye_orientation(fick_direction(h_deg, v_deg), 0.0), kappa_turn(g.kappa_h, g.kappa_v)), kAhead);
  const Vec3 d{axis.x, axis.y, axis.z};
  const EyeCameraAxes c = eye_camera_axes(g.camera);
  if (dot(d, c.toward) <= 0) return false;
  x = g.center_x + g.gain * dot(d, c.right);
  y = g.center_y + g.gain * dot(d, c.down);
  return true;
}

bool eye_pupil_axis(const EyeGeometry& g, double x, double y, Vec3& axis) {
  if (!(g.gain > 0)) return false;
  const double a = (x - g.center_x) / g.gain, b = (y - g.center_y) / g.gain;
  const double q = 1.0 - a * a - b * b;
  if (!(q >= 0)) return false;
  const double w = std::sqrt(q);
  const EyeCameraAxes c = eye_camera_axes(g.camera);
  axis = {.x = a * c.right.x + b * c.down.x + w * c.toward.x, .y = a * c.right.y + b * c.down.y + w * c.toward.y,
          .z = a * c.right.z + b * c.down.z + w * c.toward.z};
  return true;
}

bool eye_unproject(const EyeGeometry& g, double x, double y, double& h_deg, double& v_deg) {
  Vec3 axis;
  if (!eye_pupil_axis(g, x, y, axis)) return false;
  const Vec3 line = line_of_sight(axis, g.kappa_h, g.kappa_v, 0.0);
  angles_of_direction(line, h_deg, v_deg);
  return true;
}

std::vector<Vec3> lights_or_camera(std::vector<Vec3> lights, const Camera& camera) {
  if (lights.empty()) lights.push_back(camera.position());
  return lights;
}

bool nearest_glint(const Eye3D& eye, const Vec3& axis, const std::vector<Vec3>& lights, double gx, double gy, double& x,
                   double& y, bool cap) {
  double best = std::numeric_limits<double>::infinity();
  for (const Vec3& l : lights) {
    double u = 0, v = 0;
    if (!eye_glint(eye, axis, l, u, v, cap)) continue;
    if (const double d = std::hypot(u - gx, v - gy); d < best) {
      best = d;
      x = u;
      y = v;
    }
  }
  return std::isfinite(best);
}

bool pupil_axis_from_vector(const Eye3D& eye, const std::vector<Vec3>& lights, double px, double py, double gx,
                            double gy, Vec3& axis) {
  if (!eye_pupil_axis(eye, px, py, axis)) axis = unit(eye.camera.position() - eye.rest_center);
  // The axis as two angles (Fick, rad), turned until the vector is the one seen.
  double a = 0, b = 0;
  angles_of_direction(axis, a, b);
  a *= kRadPerDeg;
  b *= kRadPerDeg;
  auto axis_of = [](double h, double v) { return direction_of_angles(h / kRadPerDeg, v / kRadPerDeg); };
  // Which light: the one whose glint is nearest the glint seen, from where it starts.
  std::vector<Vec3> light;
  {
    double best = std::numeric_limits<double>::infinity();
    for (const Vec3& l : lights) {
      double u = 0, v = 0;
      if (eye_glint(eye, axis, l, u, v) && std::hypot(u - gx, v - gy) < best) {
        best = std::hypot(u - gx, v - gy);
        light = {l};
      }
    }
    if (light.empty()) return false;
  }
  auto vector_at = [&](double h, double v, double& vx, double& vy) {
    const Vec3 d = axis_of(h, v);
    double ux = 0, uy = 0, lx = 0, ly = 0;
    if (!eye.camera.project(eye_on_axis(eye, d, eye.shape.pupil_distance_mm), ux, uy) || !eye_glint(eye, d, light[0], lx, ly)) {
      return false;
    }
    vx = ux - lx;
    vy = uy - ly;
    return true;
  };
  const double wx = px - gx, wy = py - gy;
  constexpr double kStep = 1e-5;  // rad
  for (int iteration = 0; iteration < 20; ++iteration) {
    double vx = 0, vy = 0, ax = 0, ay = 0, bx = 0, by = 0;
    if (!vector_at(a, b, vx, vy) || !vector_at(a + kStep, b, ax, ay) || !vector_at(a, b + kStep, bx, by)) return false;
    const double j00 = (ax - vx) / kStep, j01 = (bx - vx) / kStep, j10 = (ay - vy) / kStep, j11 = (by - vy) / kStep;
    double da = 0, db = 0;
    if (!solve_2x2(j00, j01, j10, j11, wx - vx, wy - vy, da, db)) return false;
    a += da;
    b += db;
    if (std::hypot(da, db) < 1e-10) break;
  }
  axis = axis_of(a, b);
  return true;
}

Quaternion orientation_from_axis(const Vec3& axis, const Eye3D& eye, double torsion, const Quaternion& turn) {
  if (!std::isfinite(torsion)) {
    return eye_orientation(line_of_sight(axis, eye.kappa_h, eye.kappa_v, 0.0, eye.primary_pitch_deg), 0.0, eye.primary_pitch_deg);
  }
  const Vec3 in_camera = rotate(quaternion_inverse(turn), axis);
  return quaternion_product(turn,
                            eye_orientation(line_of_sight(in_camera, eye.kappa_h, eye.kappa_v, torsion), torsion));
}

bool aim_at_zero(Eye3D& eye, double x, double y) {
  const Eye3D start = eye;
  EyeCamera seen0;
  double distance = 0;
  if (!camera_from_globe(start.camera, start.rest_center, seen0, distance)) return false;
  const EyeCameraAxes from = eye_camera_axes(seen0);
  auto turned = [&](double azimuth, double elevation) {
    // The rotation that takes the camera as seen from the eye to that direction: to · fromᵀ.
    const EyeCameraAxes to = eye_camera_axes(EyeCamera{azimuth, elevation, seen0.roll});
    const Quaternion q = quaternion_from_axes(turned_as(from, to, {.x = 1.0, .y = 0.0, .z = 0.0}),
                                              turned_as(from, to, {.x = 0.0, .y = 1.0, .z = 0.0}),
                                              turned_as(from, to, {.x = 0.0, .y = 0.0, .z = 1.0}));
    Eye3D m = start;
    m.camera.frame_from_camera = Pose{.rotation = kNoTurn, .translation = start.rest_center} * Pose{.rotation = q} *
                                 Pose{.rotation = kNoTurn, .translation = -start.rest_center} * start.camera.frame_from_camera;
    return m;
  };
  const Vec3 ahead{.x = 1.0, .y = 0.0, .z = 0.0};
  double a = seen0.azimuth, b = seen0.elevation;
  constexpr double kStep = 1e-4;  // deg
  for (int iteration = 0; iteration < 60; ++iteration) {
    double px = 0, py = 0, ax = 0, ay = 0, bx = 0, by = 0;
    if (!eye_project(turned(a, b), ahead, 0.0, px, py) || !eye_project(turned(a + kStep, b), ahead, 0.0, ax, ay) ||
        !eye_project(turned(a, b + kStep), ahead, 0.0, bx, by)) {
      return false;
    }
    const double rx = x - px, ry = y - py;
    if (std::hypot(rx, ry) < 1e-9) {
      eye = turned(a, b);
      return true;
    }
    const double j00 = (ax - px) / kStep, j01 = (bx - px) / kStep, j10 = (ay - py) / kStep, j11 = (by - py) / kStep;
    double da = 0, db = 0;
    if (!solve_2x2(j00, j01, j10, j11, rx, ry, da, db)) return false;
    a += da;
    b += db;
  }
  return false;
}

}  // namespace oi
