// The cornea's refraction (PLUGINS-SPEC 8.5.1): the eye model's cornea as one refracting surface,
// for what is seen through it, the pupil and the iris. The model's entrance pupil
// (`pupil_distance_mm`) is where the cornea shows the real pupil looking straight on; the real pupil's
// depth and the magnification follow from the cornea's sphere and its index, so the shape needs no
// other number.
#include <algorithm>
#include <cmath>

#include "openiris/eye_model.hpp"
#include "openiris/measures.hpp"

namespace oi {

namespace {

/// The real pupil's depth behind the cornea's apex (mm), for the entrance pupil `e` mm behind it: a
/// spherical surface of radius `r` from the index n to air shows a point t inside at e,
/// n / t = (n − 1) / r + 1 / e.
double real_depth(double e, double r) { return kCorneaIndex / ((kCorneaIndex - 1.0) / r + 1.0 / e); }

/// Fick angles (rad) of a unit axis, and back.
Vec3 axis_of(double h, double v) { return {.x = std::cos(v) * std::cos(h), .y = -std::cos(v) * std::sin(h), .z = std::sin(v)}; }

}  // namespace

double real_pupil_distance_mm(const EyeShape& s) {
  const double apex = s.apex_mm();
  return apex - real_depth(apex - s.pupil_distance_mm, s.cornea_radius_mm);
}

double cornea_magnification(const EyeShape& s) {
  const double e = s.apex_mm() - s.pupil_distance_mm;
  return kCorneaIndex * e / real_depth(e, s.cornea_radius_mm);
}

bool eye_ray_into_cornea(const Eye3D& eye, const Vec3& axis, double x, double y, Vec3& at, Vec3& inside, bool whole) {
  if (!eye.camera.lens.known) return false;
  const Vec3 from = eye.camera.position();
  const Vec3 dir = eye.camera.frame_from_camera.turn(eye.camera.lens.ray(x, y));
  const double r = eye.shape.cornea_radius_mm;
  const Vec3 center = eye_on_axis(eye, axis, eye.shape.cornea_offset_mm);
  const Vec3 oc = from - center;
  const double b = dot(oc, dir), c = dot(oc, oc) - r * r, disc = b * b - c;
  if (!(disc >= 0)) return false;
  at = from + (-b - std::sqrt(disc)) * dir;
  const Vec3 n = (at - center) / r;  // outward
  if (!whole && !(dot(n, axis) >= std::cos(cornea_cap_rad(eye.shape, eye.iris_mm)))) return false;  // the sclera
  // Snell's law, from air into the cornea.
  const double eta = 1.0 / kCorneaIndex, cosi = -dot(n, dir), k = 1.0 - eta * eta * (1.0 - cosi * cosi);
  if (!(k >= 0)) return false;
  inside = unit(eta * dir + (eta * cosi - std::sqrt(k)) * n);
  return true;
}

bool eye_pupil_axis_through_cornea(const Eye3D& eye, double x, double y, Vec3& axis) {
  // From the axis straight through the lens: turned until the real pupil is on the refracted ray.
  Vec3 start;
  if (!eye_pupil_axis(eye, x, y, start)) return false;
  const double real = real_pupil_distance_mm(eye.shape);
  double h = std::atan2(-start.y, start.x), v = std::asin(std::clamp(start.z, -1.0, 1.0));
  // How far the real pupil is off the refracted ray (mm), across the ray.
  auto miss = [&](double hh, double vv, Vec3& m) {
    const Vec3 a = axis_of(hh, vv);
    Vec3 at, inside;
    if (!eye_ray_into_cornea(eye, a, x, y, at, inside)) return false;
    const Vec3 q = eye_on_axis(eye, a, real) - at;
    m = q - dot(q, inside) * inside;
    return true;
  };
  constexpr double kStep = 1e-5;  // rad
  for (int it = 0; it < 20; ++it) {
    Vec3 m, mh, mv;
    if (!miss(h, v, m)) return false;
    if (norm(m) < 1e-7) break;
    if (!miss(h + kStep, v, mh) || !miss(h, v + kStep, mv)) return false;
    const Vec3 jh = (mh - m) / kStep, jv = (mv - m) / kStep;
    // Least squares: the 2 × 2 normal equations.
    const double a11 = dot(jh, jh), a12 = dot(jh, jv), a22 = dot(jv, jv), b1 = -dot(jh, m), b2 = -dot(jv, m);
    const double det = a11 * a22 - a12 * a12;
    if (!(std::abs(det) > 1e-18)) return false;
    h += (a22 * b1 - a12 * b2) / det;
    v += (a11 * b2 - a12 * b1) / det;
    if (it == 19) return false;
  }
  axis = axis_of(h, v);
  return true;
}

bool eye_show_through_cornea(const Eye3D& eye, const Vec3& axis, const Vec3& p, double& x, double& y, bool whole) {
  // The refracted ray where it crosses the plane through p across the axis, against p: Newton's
  // method on where the ray starts in the image, on the cornea's whole sphere; the cap checked only
  // where it settles (a step past the cap's edge on the way is no reason to stop: it made points
  // near the limbus look hidden when their ray enters well inside the cap).
  auto meets = [&](double xx, double yy, Vec3& q) {
    Vec3 at, inside;
    if (!eye_ray_into_cornea(eye, axis, xx, yy, at, inside, true)) return false;
    const double along = dot(inside, axis);
    if (!(std::abs(along) > 1e-9)) return false;
    q = at + (dot(p - at, axis) / along) * inside;
    return true;
  };
  constexpr double kStep = 0.25;  // px
  Vec3 q;
  if (!meets(x, y, q)) {
    // A start whose ray misses the sphere (far off the camera's axis, the point seen straight can be
    // past the cornea's outline): moved toward where the cornea's center shows until it meets it.
    double cx = 0, cy = 0;
    if (!eye.camera.project(eye_on_axis(eye, axis, eye.shape.cornea_offset_mm), cx, cy)) return false;
    for (int k = 0; !meets(x, y, q); ++k) {
      if (k == 20) return false;
      x = 0.5 * (x + cx);
      y = 0.5 * (y + cy);
    }
  }
  for (int it = 0; it < 30; ++it) {
    const Vec3 r = p - q;
    const double miss = norm(r);
    if (miss < 1e-6) {
      Vec3 at, inside;
      return whole || eye_ray_into_cornea(eye, axis, x, y, at, inside);
    }
    // The slopes by differences, backward where forward misses the sphere (near its outline).
    Vec3 qx, qy;
    double hx = kStep, hy = kStep;
    if (!meets(x + hx, y, qx) && !meets(x + (hx = -kStep), y, qx)) return false;
    if (!meets(x, y + hy, qy) && !meets(x, y + (hy = -kStep), qy)) return false;
    const Vec3 jx = (qx - q) / hx, jy = (qy - q) / hy;
    const double a11 = dot(jx, jx), a12 = dot(jx, jy), a22 = dot(jy, jy), b1 = dot(jx, r), b2 = dot(jy, r);
    const double det = a11 * a22 - a12 * a12;
    if (!(std::abs(det) > 1e-18)) return false;
    double dx = (a22 * b1 - a12 * b2) / det, dy = (a11 * b2 - a12 * b1) / det;
    // A step to a ray that misses the sphere, or lands no nearer: halved until it doesn't (far off
    // the camera's axis a whole step can overshoot the sphere's outline). The point it lands on is
    // the next step's start.
    Vec3 next;
    for (int k = 0; !(meets(x + dx, y + dy, next) && norm(p - next) < miss); ++k) {
      if (k == 20) return false;
      dx *= 0.5;
      dy *= 0.5;
    }
    x += dx;
    y += dy;
    q = next;
  }
  return false;
}

}  // namespace oi
