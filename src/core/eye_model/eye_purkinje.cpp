#include "openiris/eye_purkinje.hpp"

#include <cmath>

namespace oi {

namespace {

/// The optical frame of an eye at a gaze: the origin the globe's center, x along the optic axis. The surfaces are spheres about the axis, so any two directions
/// across it will do.
struct OpticalFrame {
  Vec3 origin{.x = 0, .y = 0, .z = 0}, ex{.x = 1, .y = 0, .z = 0}, ey{.x = 0, .y = 1, .z = 0}, ez{.x = 0, .y = 0, .z = 1};
  [[nodiscard]] static OpticalFrame of(const Vec3& origin, const Vec3& axis) {
    OpticalFrame f;
    f.origin = origin;
    f.ex = unit(axis);
    const Vec3 across = std::abs(f.ex.z) < 0.9 ? Vec3{.x = 0, .y = 0, .z = 1} : Vec3{.x = 0, .y = 1, .z = 0};
    f.ey = unit(cross(across, f.ex));
    f.ez = cross(f.ex, f.ey);
    return f;
  }
  [[nodiscard]] Vec3 direction(const Vec3& d) const { return {.x = dot(d, ex), .y = dot(d, ey), .z = dot(d, ez)}; }
  [[nodiscard]] Vec3 point(const Vec3& p) const { return direction(p - origin); }
  [[nodiscard]] Vec3 world(const Vec3& p) const { return origin + p.x * ex + p.y * ey + p.z * ez; }
};

}  // namespace

bool eye_purkinje(const Eye3D& eye, const EyeSurfaces& surfaces, const Vec3& axis, const Vec3& light, int k, double& x, double& y, bool search) {
  const Camera& camera = eye.camera;
  if (!camera.lens.known || k < 0 || k > 3) return false;
  const OpticalFrame f = OpticalFrame::of(eye_center_at(eye, axis), axis);
  const Pose to_camera = inverse(camera.frame_from_camera);
  auto ray = [&](double u, double v) { return f.direction(camera.frame_from_camera.turn(camera.lens.ray(u, v))); };
  auto project = [&](const Vec3& p, double& u, double& v) { return camera.lens.project(to_camera(f.world(p)), u, v); };
  return eye_trace::solve_purkinje(surfaces, surfaces.iris_r, k, f.point(light), f.point(camera.position()), f.direction(camera.right()), f.direction(camera.down()), ray,
                                   project, x, y, search);
}

bool eye_pupil_refraction(const Eye3D& eye, const Vec3& line, double torsion_deg, double diameter_mm, double& dx, double& dy) {
  const Camera& camera = eye.camera;
  EyeSurfaces surfaces;
  const Vec3 axis = pupil_axis_of(eye, line, torsion_deg), shift = eye_pupil_shift(eye, line, torsion_deg, diameter_mm);
  double x0 = 0, y0 = 0;
  if (!camera.lens.known || !EyeSurfaces::from_eye(eye.shape, eye.iris_mm, EyeLens{}, surfaces) ||
      !camera.project(eye_on_axis(eye, axis, eye.shape.pupil_distance_mm) + shift, x0, y0)) {
    return false;
  }
  const OpticalFrame f = OpticalFrame::of(eye_center_at(eye, axis), axis);
  // The ray is aimed at the iris's pupil, which the cornea magnifies into the entrance pupil the shift is of.
  const Vec3 from = f.point(camera.position()), aim = f.direction(shift) / cornea_magnification(eye.shape);
  // The refracted ray's miss of the pupil on the iris's plane, across the axis (the optical frame's y and z): zero where the pupil's center shows.
  auto miss = [&](double u, double v, double* r) {
    eye_trace::Path e;
    eye_trace::trace(surfaces, surfaces.iris_r, from, f.direction(camera.frame_from_camera.turn(camera.lens.ray(u, v))), e, 1);
    if (!e.plane) return false;
    r[0] = e.inner.y - aim.y;
    r[1] = e.inner.z - aim.z;
    return true;
  };
  double x = x0, y = y0;
  if (!eye_trace::solve_pixel(miss, x, y)) return false;
  dx = x - x0;
  dy = y - y0;
  return true;
}

}  // namespace oi
