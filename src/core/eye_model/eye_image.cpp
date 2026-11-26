// The eye in the image (PLUGINS-SPEC 8.5.3): its outline, the limbus and the sphere as ellipses, the eye turned and seen through a camera, the sphere's grid. Declared in eye_model.hpp.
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

EyeOutline eye_outline(const EyeShape& shape, double iris_mm) {
  EyeOutline o;
  const double r = shape.cornea_radius_mm;
  o.limbus_radius_mm = std::clamp(iris_mm, 1.0, 2 * r - 0.1) / 2;
  o.limbus_depth_mm = shape.cornea_offset_mm + std::sqrt(r * r - o.limbus_radius_mm * o.limbus_radius_mm);
  o.globe_radius_mm = std::hypot(o.limbus_depth_mm, o.limbus_radius_mm);
  return o;
}

/// The ellipse qa x² + 2 qb xy + qc y² + 2 qd x + 2 qe y + qg = 0, when the conic is one (false for a
/// hyperbola, a parabola, or none): full axes, the angle from +x toward +y in degrees.
static bool ellipse_of_conic(double qa, double qb, double qc, double qd, double qe, double qg, Ellipse& out) {
  if (qa < 0) qa = -qa, qb = -qb, qc = -qc, qd = -qd, qe = -qe, qg = -qg;  // its quadratic part positive
  const double det = qa * qc - qb * qb;
  if (!(det > 0)) return false;  // not an ellipse
  const double x0 = (qb * qe - qc * qd) / det, y0 = (qb * qd - qa * qe) / det;
  const double at_center = qg + qd * x0 + qe * y0;
  if (!(at_center < 0)) return false;
  // The quadratic part's eigenvalues: the half-axes are √(−at_center / λ), the major along the
  // smaller's direction, a right angle from the larger's (½ atan2(2 qb, qa − qc)).
  const double mean = 0.5 * (qa + qc), spread = std::hypot(0.5 * (qa - qc), qb);
  out.center = {x0, y0};
  out.major = 2.0 * std::sqrt(-at_center / (mean - spread));
  out.minor = 2.0 * std::sqrt(-at_center / (mean + spread));
  double angle = 0.5 * std::atan2(2.0 * qb, qa - qc) * kDegPerRad + 90.0;
  if (angle >= 90.0) angle -= 180.0;
  out.angle = spread > 1e-9 * mean ? angle : 0.0;  // a circle: any angle, so 0
  return true;
}

bool circle_in_image(const Camera& camera, const Vec3& center, const Vec3& normal, double radius, Ellipse& out) {
  const Intrinsics& lens = camera.lens;
  if (!lens.known || !(lens.f > 0) || !(radius > 0)) return false;
  const Pose to_camera = inverse(camera.frame_from_camera);
  const Vec3 c = to_camera(center), n = unit(to_camera.turn(normal));
  // Wholly in front of the camera: its point nearest the camera's plane.
  if (!(c.z - radius * std::sqrt(std::max(0.0, 1.0 - n.z * n.z)) > 1e-9)) return false;
  // The cone from the pinhole through the circle: the direction q meets the circle's plane at s q,
  // s = n·c / n·q, on the circle when |s q − c|² = r²; times (n·q)², qᵀ M q = 0 with
  // M = (n·c)² I − (n·c)(n cᵀ + c nᵀ) + (|c|² − r²) n nᵀ.
  const double nc = dot(n, c);
  if (!(std::abs(nc) > 1e-9 * norm(c))) return false;  // its plane through the pinhole: seen as a line
  const double cc = dot(c, c) - radius * radius;
  const double nv[3] = {n.x, n.y, n.z}, cv[3] = {c.x, c.y, c.z};
  double m[3][3];
  for (int i = 0; i < 3; ++i) {
    for (int j = 0; j < 3; ++j) m[i][j] = (i == j ? nc * nc : 0.0) - nc * (nv[i] * cv[j] + cv[i] * nv[j]) + cc * nv[i] * nv[j];
  }
  // In px: q = A (x, y, 1), A's rows (1/fx, 0, −cx/fx), (0, 1/f, −cy/f), (0, 0, 1), fx = −f through a
  // mirror (Intrinsics::project); the conic is Aᵀ M A.
  const double fx = lens.mirrored ? -lens.f : lens.f;
  const double a[3][3] = {{1.0 / fx, 0.0, -lens.cx / fx}, {0.0, 1.0 / lens.f, -lens.cy / lens.f}, {0.0, 0.0, 1.0}};
  double ma[3][3] = {}, q[3][3] = {};
  for (int i = 0; i < 3; ++i) {
    for (int j = 0; j < 3; ++j) {
      for (int k = 0; k < 3; ++k) ma[i][j] += m[i][k] * a[k][j];
    }
  }
  for (int i = 0; i < 3; ++i) {
    for (int j = 0; j < 3; ++j) {
      for (int k = 0; k < 3; ++k) q[i][j] += a[k][i] * ma[k][j];
    }
  }
  return ellipse_of_conic(q[0][0], q[0][1], q[1][1], q[0][2], q[1][2], q[2][2], out);
}

bool ellipse_through(std::span<const Point> points, Ellipse& out, double& worst_px) {
  // In units about the points' spread around their mean, for the least squares to be well posed.
  if (points.size() < 6) return false;
  double mx = 0, my = 0;
  for (const Point& p : points) mx += p.x, my += p.y;
  mx /= static_cast<double>(points.size());
  my /= static_cast<double>(points.size());
  double spread = 0;
  for (const Point& p : points) spread += (p.x - mx) * (p.x - mx) + (p.y - my) * (p.y - my);
  spread = std::sqrt(spread / static_cast<double>(points.size()));
  if (!(spread > 0)) return false;
  // a x² + b xy + c y² + d x + e y = 1 (the mean is inside), least squares: its normal equations.
  double n[5][6] = {};
  for (const Point& p : points) {
    const double x = (p.x - mx) / spread, y = (p.y - my) / spread;
    const double row[5] = {x * x, x * y, y * y, x, y};
    for (int i = 0; i < 5; ++i) {
      for (int j = 0; j < 5; ++j) n[i][j] += row[i] * row[j];
      n[i][5] += row[i];
    }
  }
  for (int c = 0; c < 5; ++c) {  // Gauss–Jordan, the largest pivot first
    int best = c;
    for (int r = c + 1; r < 5; ++r) best = std::abs(n[r][c]) > std::abs(n[best][c]) ? r : best;
    if (!(std::abs(n[best][c]) > 1e-12)) return false;
    for (int j = 0; j < 6; ++j) std::swap(n[c][j], n[best][j]);
    for (int r = 0; r < 5; ++r) {
      if (r == c) continue;
      const double f = n[r][c] / n[c][c];
      for (int j = c; j < 6; ++j) n[r][j] -= f * n[c][j];
    }
  }
  double k[5];
  for (int i = 0; i < 5; ++i) k[i] = n[i][5] / n[i][i];
  Ellipse e;
  if (!ellipse_of_conic(k[0], k[1] / 2, k[2], k[3] / 2, k[4] / 2, -1.0, e)) return false;
  out = {.center = {mx + spread * e.center.x, my + spread * e.center.y}, .major = spread * e.major,
         .minor = spread * e.minor, .angle = e.angle};
  // How far the points are from it, along the ray from its center: its own error.
  worst_px = 0;
  const double a = out.angle * kRadPerDeg;
  for (const Point& p : points) {
    const double dx = p.x - out.center.x, dy = p.y - out.center.y;
    const double u = dx * std::cos(a) + dy * std::sin(a), v = -dx * std::sin(a) + dy * std::cos(a);
    const double r = std::hypot(u, v), t = std::atan2(v / (0.5 * out.minor), u / (0.5 * out.major));
    worst_px = std::max(worst_px, std::abs(r - std::hypot(0.5 * out.major * std::cos(t), 0.5 * out.minor * std::sin(t))));
  }
  return true;
}

bool sphere_in_image(const Camera& camera, const Vec3& center, double radius, Ellipse& out) {
  // The circle where the camera's rays graze the sphere: r²/d from its center toward the camera.
  const Vec3 to_camera = camera.position() - center;
  const double d = norm(to_camera);
  if (!(d > radius)) return false;
  const Vec3 w = to_camera / d;
  return circle_in_image(camera, center + (radius * radius / d) * w, w, radius * std::sqrt(1.0 - radius * radius / (d * d)),
                         out);
}

bool limbus_in_image(const Eye3D& eye, const Quaternion& orientation, Ellipse& out) {
  const EyeOutline o = eye_outline(eye.shape, eye.iris_mm);
  const Vec3 axis = rotate(quaternion_product(orientation, kappa_turn(eye.kappa_h, eye.kappa_v)), Vec3{.x = 1.0, .y = 0.0, .z = 0.0});
  return circle_in_image(eye.camera, eye_on_axis(eye, axis, o.limbus_depth_mm), axis, o.limbus_radius_mm, out);
}

double iris_width_px(const Eye3D& eye) {
  Ellipse e;
  return limbus_in_image(eye, kNoTurn, e) ? e.major : kNaN;
}

double iris_mm_showing(const Eye3D& eye, double iris_px) {
  if (!(iris_px > 0)) return kNaN;
  Eye3D trial = eye;
  auto off = [&](double mm) {
    trial.iris_mm = mm;
    return iris_width_px(trial) - iris_px;
  };
  // From 1 mm to the cornea's reach (eye_outline's bounds): the width seen grows with the true one.
  double lo = 1.0, hi = 2 * eye.shape.cornea_radius_mm - 0.1;
  double f_lo = off(lo), f_hi = off(hi);
  if (!std::isfinite(f_lo) || !std::isfinite(f_hi) || f_lo > 0 || f_hi < 0) return kNaN;
  // Regula falsi, the Illinois way: the side that stays is halved, so it closes from both.
  int side = 0;
  double mm = lo;
  for (int i = 0; i < 60; ++i) {
    mm = (lo * f_hi - hi * f_lo) / (f_hi - f_lo);
    const double f = off(mm);
    if (!std::isfinite(f)) return kNaN;
    if (std::abs(f) < 1e-4 || hi - lo < 1e-7) break;
    if (f > 0) {
      hi = mm, f_hi = f;
      if (side == -1) f_lo /= 2;
      side = -1;
    } else {
      lo = mm, f_lo = f;
      if (side == 1) f_hi /= 2;
      side = 1;
    }
  }
  return mm;
}

bool keep_iris(Eye3D& eye) {
  if (!std::isfinite(eye.iris_px)) return true;
  const double mm = iris_mm_showing(eye, eye.iris_px);
  if (!std::isfinite(mm)) return false;
  eye.iris_mm = mm;
  return true;
}

bool eye_in_image(const Eye3D& eye, const Quaternion& orientation, EyeInImage& out) {
  const EyeOutline o = eye_outline(eye.shape, eye.iris_mm);
  // The eye's own axes: forward its pupil's axis, left and up turned with it by kappa.
  const Quaternion own = quaternion_product(orientation, kappa_turn(eye.kappa_h, eye.kappa_v));
  const Vec3 axis = rotate(own, Vec3{.x = 1.0, .y = 0.0, .z = 0.0});
  double x = kNaN, y = kNaN;
  const Vec3 globe = eye_center_at(eye, axis);  // where the globe is at this gaze
  if (!eye.camera.project(globe, x, y)) return false;
  out.center = {x, y};
  out.pupil = out.apex = {kNaN, kNaN};
  if (eye.camera.project(eye_on_axis(eye, axis, eye.shape.pupil_distance_mm), x, y)) out.pupil = {x, y};
  if (eye.camera.project(eye_on_axis(eye, axis, eye.shape.cornea_offset_mm + eye.shape.cornea_radius_mm), x, y)) {
    out.apex = {x, y};
  }
  if (!sphere_in_image(eye.camera, globe, o.globe_radius_mm, out.globe)) return false;
  // The iris's edge as it shows: the limbus, white to white (PLUGINS-SPEC 8.13), on the cornea's
  // outer surface, so seen straight: an exact ellipse (limbus_in_image). Where the globe turns it away
  // from the camera (the eye turned far) it's hidden: the arcs seen, their ends found by halving the
  // step between a point seen and one not.
  const Vec3 u = rotate(own, Vec3{.x = 0.0, .y = 1.0, .z = 0.0}), w = rotate(own, Vec3{.x = 0.0, .y = 0.0, .z = 1.0});
  const Vec3 limbus = eye_on_axis(eye, axis, o.limbus_depth_mm);
  const Vec3 camera_at = eye.camera.position();
  // Where the point at `a` round the limbus shows (`p`), and whether the globe faces the camera there
  // (false: behind it). False when it doesn't show at all.
  auto iris_point = [&](double a, Point& p, bool& in_cap) {
    const Vec3 at = limbus + o.limbus_radius_mm * (std::cos(a) * u + std::sin(a) * w);
    double px = kNaN, py = kNaN;
    if (!eye.camera.project(at, px, py)) return false;
    in_cap = dot(at - globe, camera_at - at) > 0;
    p = {px, py};
    return true;
  };
  auto seen_at = [&](double a, Point& p) {
    bool in_cap = false;
    return iris_point(a, p, in_cap) && in_cap;
  };
  constexpr int kN = EyeInImage::kIrisPoints;
  const double step = 2.0 * kPi / kN;
  std::array<Point, kN> ring{};
  std::array<bool, kN> shown{};
  std::size_t seen = 0;
  for (int k = 0; k < kN; ++k) {
    const auto i = static_cast<std::size_t>(k);
    bool in_cap = false;
    if (!iris_point(k * step, ring[i], in_cap)) continue;
    shown[i] = in_cap;
    if (in_cap) ++seen;
  }
  out.iris_arcs = 1;
  out.iris_seen[0] = {};
  if (!limbus_in_image(eye, orientation, out.iris) || seen == 0) {
    // Not in front of the camera, or wholly behind the globe (the eye turned far): no iris, the rest
    // drawn.
    out.iris = {};
    out.iris_arcs = 0;
  } else if (seen < static_cast<std::size_t>(kN)) {
    // Each run of points seen, going round; its ends to within a 64th of the step.
    auto edge = [&](double in, double out_a) {  // between a point seen and one not: the last seen
      Point p = ring[static_cast<std::size_t>((static_cast<int>(std::lround(in / step)) % kN + kN) % kN)];
      for (int i = 0; i < 6; ++i) {
        const double mid = 0.5 * (in + out_a);
        Point q;
        if (seen_at(mid, q)) in = mid, p = q;
        else out_a = mid;
      }
      return p;
    };
    // Their angles on the ellipse (its own parameter, deg), the arc from the first through the middle.
    const double ea = out.iris.angle * kRadPerDeg;
    auto param = [&](const Point& p) {
      const double dx = p.x - out.iris.center.x, dy = p.y - out.iris.center.y;
      const double pu = dx * std::cos(ea) + dy * std::sin(ea), pv = -dx * std::sin(ea) + dy * std::cos(ea);
      return std::atan2(pv / (0.5 * out.iris.minor), pu / (0.5 * out.iris.major)) / kRadPerDeg;
    };
    auto ahead_of = [](double from, double t) { return std::fmod(std::fmod(t - from, 360.0) + 360.0, 360.0); };
    out.iris_arcs = 0;
    for (int k = 0; k < kN && out.iris_arcs < EyeInImage::kMaxArcs; ++k) {
      if (!shown[static_cast<std::size_t>(k)] || shown[static_cast<std::size_t>((k + kN - 1) % kN)]) continue;
      int len = 0;
      while (len < kN && shown[static_cast<std::size_t>((k + len) % kN)]) ++len;
      const Point first = edge(k * step, (k - 1) * step);
      const Point last = edge((k + len - 1) * step, (k + len) * step);
      const Point middle = ring[static_cast<std::size_t>((k + len / 2) % kN)];
      const double t0 = param(first), t1 = param(last), tm = param(middle);
      EyeInImage::Arc& arc = out.iris_seen[static_cast<std::size_t>(out.iris_arcs++)];
      if (ahead_of(t0, tm) <= ahead_of(t0, t1)) arc = {t0, t0 + ahead_of(t0, t1)};
      else arc = {t1, t1 + ahead_of(t1, t0)};
    }
  }
  // The globe and the cornea in the camera's frame, for their grids: their centers, the eye's own
  // axes, where each grid stops or starts (the limbus, where the spheres meet), and the lens.
  const Pose to_camera = inverse(eye.camera.frame_from_camera);
  out.turn = quaternion_product(to_camera.rotation, own);
  out.globe_center = to_camera(globe);
  out.globe_radius = o.globe_radius_mm;
  out.limbus_deg = std::atan2(o.limbus_radius_mm, o.limbus_depth_mm) / kRadPerDeg;
  out.cornea_center = to_camera(eye_on_axis(eye, axis, eye.shape.cornea_offset_mm));
  out.cornea_radius = eye.shape.cornea_radius_mm;
  out.cornea_cap_deg = cornea_cap_rad(eye.shape, eye.iris_mm) / kRadPerDeg;
  const Intrinsics& lens = eye.camera.lens;
  out.lens = {.fx = lens.mirrored ? -lens.f : lens.f, .fy = lens.f, .cx = lens.cx, .cy = lens.cy};
  return true;
}

std::vector<std::vector<Point>> sphere_grid(const Vec3& center, const Quaternion& turn, double radius, double from_deg,
                                            double to_deg, double step_deg, double sample_deg, const GridLens& lens) {
  std::vector<std::vector<Point>> lines;
  if (!(radius > 0) || !(step_deg > 0) || !(sample_deg > 0)) return lines;
  const Vec3 axis = rotate(turn, Vec3{.x = 1.0, .y = 0.0, .z = 0.0}), u = rotate(turn, Vec3{.x = 0.0, .y = 1.0, .z = 0.0}),
             v = rotate(turn, Vec3{.x = 0.0, .y = 0.0, .z = 1.0});
  // The point of direction d is center + r d; it faces the pinhole (the origin) when w·d > r, w the
  // way from the center to it.
  const Vec3 w = -1.0 * center;
  const double from = from_deg * kRadPerDeg, to = std::min(to_deg * kRadPerDeg, kPi), step = step_deg * kRadPerDeg,
               sample = sample_deg * kRadPerDeg;
  // An arc of directions d(t), t0 to t1, through the lens.
  auto arc = [&](const auto& direction, double t0, double t1) {
    const int n = std::max(2, static_cast<int>(std::ceil((t1 - t0) / sample)) + 1);
    std::vector<Point> line;
    line.reserve(static_cast<std::size_t>(n));
    for (int k = 0; k < n; ++k) {
      const Vec3 p = center + radius * direction(t0 + (t1 - t0) * k / (n - 1));
      if (!(p.z > 1e-9)) return;  // behind the camera: nothing of it is drawn
      line.push_back({lens.cx + lens.fx * p.x / p.z, lens.cy + lens.fy * p.y / p.z});
    }
    lines.push_back(std::move(line));
  };
  // The meridians, d(θ) = cos θ axis + sin θ s, from `from` to `to`: facing the camera within
  // acos(r / √(A² + B²)) of atan2(B, A), A and B the camera's way along the axis and along s, so an
  // arc ends exactly where it passes behind the sphere, on its outline.
  for (int k = 0; k * step < 2.0 * kPi - 1e-9; ++k) {
    const Vec3 s = std::cos(k * step) * u + std::sin(k * step) * v;
    const double a = dot(w, axis), b = dot(w, s), reach = std::hypot(a, b);
    if (!(reach > radius)) continue;  // behind the sphere all the way round
    const double mid = std::atan2(b, a), half = std::acos(radius / reach);
    for (const double t : {-2.0 * kPi, 0.0, 2.0 * kPi}) {  // the span facing the camera, on [from, to]
      const double lo = std::max(from, mid - half + t), hi = std::min(to, mid + half + t);
      if (hi > lo) arc([&](double th) { return std::cos(th) * axis + std::sin(th) * s; }, lo, hi);
    }
  }
  // The parallels, d(φ) = cos θ axis + sin θ (cos φ u + sin φ v), every step from `from`, short of `to`: w·d =
  // cos θ A + sin θ ρ cos(φ − φ0), so facing the camera within acos((r − cos θ A) / (sin θ ρ)) of φ0.
  const double a = dot(w, axis), pu = dot(w, u), pv = dot(w, v), rho = std::hypot(pu, pv);
  for (int k = 1; from + k * step < to - 1e-9; ++k) {
    const double th = from + k * step;
    auto around = [&](double phi) { return std::cos(th) * axis + std::sin(th) * (std::cos(phi) * u + std::sin(phi) * v); };
    const double c = rho > 0 ? (radius - std::cos(th) * a) / (std::sin(th) * rho) : (std::cos(th) * a > radius ? -2.0 : 2.0);
    if (c >= 1.0) continue;
    if (c <= -1.0) {
      arc(around, 0.0, 2.0 * kPi);
    } else {
      const double phi0 = std::atan2(pv, pu), half = std::acos(c);
      arc(around, phi0 - half, phi0 + half);
    }
  }
  return lines;
}

}  // namespace oi
