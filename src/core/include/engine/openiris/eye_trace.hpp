// The eye's surfaces traced, in one place (docs/spec/RENDERED-EYE-SPEC.md 2 and 9, docs/spec/P4-SPEC.md): a ray through the eye's surfaces (`EyeSurfaces`: the anterior and
// posterior cornea, the iris's plane, the lens's front and back), refracted and reflected as the law says, and the Purkinje images P1 to P4 of a light as a
// camera sees them. The renderer draws with it, the eye model predicts with it, the fit and the gaze solve run it backwards: one model, so what is drawn, what
// is predicted and what is fitted cannot differ.
//
// Everything here is in the optical frame: x along the eye's optic axis, the origin the eye's rest center B, millimeters. The surfaces are conics about the
// axis (spheres and the eye's aspheric cornea and lens; rotation about the axis changes nothing), so the frame needs only the axis; `OpticalFrame` makes one
// from a point and an axis.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

#include "openiris/eye_surfaces.hpp"
#include "openiris/geometry.hpp"

namespace oi::eye_trace {

/// The indices outside the lens: the cornea's tissue, the aqueous, the vitreous and the tear film. (The lens's two are the eye's, `EyeSurfaces::n_lens` and
/// `n_cortex`.)
inline constexpr double kNCornea = 1.3771, kNAqueous = 1.3374, kNVitreous = 1.336, kNTear = 1.336;

/// Unpolarized Fresnel reflectance at a surface between indices n1 (incoming side) and n2, for a ray making the angle whose cosine is ci with the normal.
[[nodiscard]] double fresnel(double ci, double n1, double n2);

/// The nearest positive root t of the ray o + t d (d unit) on the conic `s`: the surface the ray meets first, from outside it or from inside. The ray is
/// given by its parts along the axis (`ox`, `dx`) and across it (`oo` = |o across|², `od` = o across · d across, `dd` = |d across|²), so a caller that has the
/// optical frame only as an axis in space needs no frame.
[[nodiscard]] bool nearest_root(const Conic& s, double ox, double dx, double oo, double od, double dd, double& t);
/// The same for the ray o + t d in the optical frame.
[[nodiscard]] bool nearest_root(const Vec3& o, const Vec3& d, const Conic& s, double& t);
/// The nearest positive root on the sphere of radius r about (cx, 0, 0).
[[nodiscard]] bool nearest_root(const Vec3& o, const Vec3& d, double cx, double r, double& t);
/// The conic's unit normal at the point p on it, pointing out of the surface's convex side (toward +x at the vertex of a surface that bulges toward +x).
[[nodiscard]] Vec3 normal(const Conic& s, const Vec3& p);
/// Refraction of the unit direction d at a surface with unit normal n facing the incoming ray, eta = n_from / n_to. Gives the unpolarized Fresnel
/// reflectance R. False: total internal reflection.
[[nodiscard]] bool refract(const Vec3& d, const Vec3& n, double eta, Vec3& out, double& R);
[[nodiscard]] Vec3 reflect(const Vec3& d, const Vec3& n);

/// What a ray entering the eye meets first, and how far it goes in.
enum class Hit { Canthus, Sclera, Limbus, Iris, Pupil };

/// What a ray entering the eye sees, and the exit rays of its four Purkinje paths: image k (P1 to P4) leaves the eye from `eo[k]` along `ed[k]`, with the
/// fraction `w[k]` of the light it carries (the surfaces' Fresnel reflectances and transmittances), when `ok[k]`.
struct Path {
  Hit hit = Hit::Canthus;
  Vec3 p{.x = 0, .y = 0, .z = 0}, n{.x = 0, .y = 0, .z = 0};  ///< The first surface.
  Vec3 inner{.x = 0, .y = 0, .z = 0};                         ///< Where it meets the iris's plane.
  bool plane = false;
  double t_in = 1;  ///< Transmission from the air into the aqueous.
  std::array<bool, 4> ok{};
  std::array<Vec3, 4> eo{Vec3{.x = 0, .y = 0, .z = 0}, Vec3{.x = 0, .y = 0, .z = 0}, Vec3{.x = 0, .y = 0, .z = 0}, Vec3{.x = 0, .y = 0, .z = 0}};
  std::array<Vec3, 4> ed{Vec3{.x = 0, .y = 0, .z = 0}, Vec3{.x = 0, .y = 0, .z = 0}, Vec3{.x = 0, .y = 0, .z = 0}, Vec3{.x = 0, .y = 0, .z = 0}};
  std::array<double, 4> w{};
  bool sclera_reflection = false;
  Vec3 sd{.x = 0, .y = 0, .z = 0};
  double sw = 0;
};

/// The ray from `o` along the unit `d` through the eye: what it meets, and the exit rays of the Purkinje images up to image `last` (0 for P1 alone, 3 for all
/// four). `pupil_r` is the pupil's radius: a path that crosses the iris's plane outside it ends there (use `g.iris_r` for where a reflection hidden behind the
/// iris would be).
void trace(const EyeSurfaces& g, double pupil_r, const Vec3& o, const Vec3& d, Path& e, int last = 3);

/// Newton's method on a pixel (u, v) for a residual of two components. False if it doesn't converge.
template <class F>
[[nodiscard]] bool solve_pixel(F residual, double& u, double& v, double tolerance = 1e-9) {
  double r[2];
  if (!residual(u, v, r)) return false;
  double err = std::hypot(r[0], r[1]);
  for (int it = 0; it < 60; ++it) {
    if (err < tolerance) return true;
    constexpr double h = 1e-3;
    double a[2], b[2], c[2], d[2];
    if (!residual(u + h, v, a) || !residual(u - h, v, b) || !residual(u, v + h, c) || !residual(u, v - h, d)) {
      return err < 1e-6;
    }
    const double j00 = (a[0] - b[0]) / (2 * h), j10 = (a[1] - b[1]) / (2 * h);
    const double j01 = (c[0] - d[0]) / (2 * h), j11 = (c[1] - d[1]) / (2 * h);
    double du = 0, dv = 0;
    if (!solve_2x2(j00, j01, j10, j11, r[0], r[1], du, dv, 1e-300)) return false;
    du = -du;
    dv = -dv;
    const double step = std::hypot(du, dv);
    if (step > 40) {
      du *= 40 / step;
      dv *= 40 / step;
    }
    bool better = false;
    for (int k = 0; k < 30 && !better; ++k) {
      double rn[2];
      if (residual(u + du, v + dv, rn) && std::hypot(rn[0], rn[1]) < err) {
        u += du;
        v += dv;
        r[0] = rn[0];
        r[1] = rn[1];
        err = std::hypot(r[0], r[1]);
        better = true;
      }
      du *= 0.5;
      dv *= 0.5;
    }
    if (!better) return err < 1e-6;
  }
  return err < 1e-6;
}

/// Where Purkinje image k (0 = P1 to 3 = P4) of the light at `led` shows to the camera at `camera`: the pixel (u, v) whose ray, through the eye's surfaces and
/// reflected at surface k, leaves the eye straight at the light. `ray(u, v)` is the unit direction of the camera's ray through a pixel and `project(point, u, v)`
/// the pixel a point shows at (both in the optical frame, the camera's lens whatever it is); `right` and `down` are the image's axes there (any two directions
/// that are not parallel: they only say which way a miss is measured). Newton's method from the point whose mirror's normal bisects the directions to the light
/// and to the camera, ignoring refraction; with `search`, else a search over the pupil's image, then Newton from the best point. `pupil_r` as in `trace`.
template <class Ray, class Project>
[[nodiscard]] bool solve_purkinje(const EyeSurfaces& g, double pupil_r, int k, const Vec3& led, const Vec3& camera, const Vec3& right, const Vec3& down,
                                  const Ray& ray, const Project& project, double& u, double& v, bool search = true) {
  const auto ks = static_cast<std::size_t>(k);
  auto residual = [&](double x, double y, double* r) {
    Path e;
    trace(g, pupil_r, camera, ray(x, y), e, k);
    if (!e.ok[ks]) return false;
    const Vec3 w = led - e.eo[ks];
    const Vec3 dir = e.ed[ks];
    const Vec3 perp = w - dot(w, dir) * dir;
    r[0] = dot(perp, right);
    r[1] = dot(perp, down);
    return true;
  };
  // A start: the mirror's point whose normal bisects the directions to the light and the camera, ignoring refraction.
  auto bisecting = [&](double cx, double radius) {
    const Vec3 c{.x = cx, .y = 0, .z = 0};
    return c + radius * unit(unit(led - c) + unit(camera - c));
  };
  Vec3 start;
  if (k <= 1) {
    start = bisecting(g.c1, g.r1);
  } else if (k == 2) {
    start = bisecting(g.c3, g.r3);
  } else {
    start = bisecting(g.c4, -g.r4);
  }
  double u0, v0;
  if (project(start, u0, v0)) {
    u = u0;
    v = v0;
    if (solve_pixel(residual, u, v)) return true;
  }
  if (!search) return false;
  // Else a search over the pupil's image, then Newton from the best point.
  double pu, pv;
  if (!project(Vec3{.x = g.iris_x, .y = 0, .z = 0}, pu, pv)) return false;
  double pr = 0;
  {
    double eu, ev;
    if (project(Vec3{.x = g.iris_x, .y = pupil_r, .z = 0}, eu, ev)) pr = std::hypot(eu - pu, ev - pv);
  }
  pr = std::max(pr * 1.3, 3.0);
  double best = std::numeric_limits<double>::infinity();
  for (int iy = -6; iy <= 6; ++iy) {
    for (int ix = -6; ix <= 6; ++ix) {
      const double x = pu + pr * ix / 6.0, y = pv + pr * iy / 6.0;
      double r[2];
      if (residual(x, y, r) && std::hypot(r[0], r[1]) < best) {
        best = std::hypot(r[0], r[1]);
        u = x;
        v = y;
      }
    }
  }
  return std::isfinite(best) && solve_pixel(residual, u, v);
}

}  // namespace oi::eye_trace
