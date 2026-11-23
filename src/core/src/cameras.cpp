// The Cameras stage (PLUGINS-SPEC 8.14 (d)).
#include "openiris/cameras.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <vector>

#include "openiris/eye_model.hpp"
#include "openiris/eye_places.hpp"
#include "openiris/measures.hpp"
#include "openiris/prior_fit.hpp"

namespace oi {

namespace {

/// Solves a·x = b (n × n, row-major) by Gaussian elimination with partial pivoting; false when singular.
bool solve_linear(std::vector<double> a, std::vector<double> b, std::vector<double>& x) {
  const std::size_t n = b.size();
  for (std::size_t c = 0; c < n; ++c) {
    std::size_t pivot = c;
    for (std::size_t r = c + 1; r < n; ++r) {
      if (std::abs(a[r * n + c]) > std::abs(a[pivot * n + c])) pivot = r;
    }
    if (!(std::abs(a[pivot * n + c]) > 1e-300)) return false;
    if (pivot != c) {
      for (std::size_t k = 0; k < n; ++k) std::swap(a[c * n + k], a[pivot * n + k]);
      std::swap(b[c], b[pivot]);
    }
    for (std::size_t r = c + 1; r < n; ++r) {
      const double f = a[r * n + c] / a[c * n + c];
      for (std::size_t k = c; k < n; ++k) a[r * n + k] -= f * a[c * n + k];
      b[r] -= f * b[c];
    }
  }
  x.assign(n, 0.0);
  for (std::size_t i = n; i-- > 0;) {
    double s = b[i];
    for (std::size_t k = i + 1; k < n; ++k) s -= a[i * n + k] * x[k];
    x[i] = s / a[i * n + i];
  }
  return true;
}

/// The homography (row-major, h[8] = 1) taking the plane's points (a, b) to the image's (u, v), by
/// least squares on points normalized about their means (Hartley's). False when it can't be made.
bool homography(const std::vector<Point>& plane, const std::vector<Point>& image, std::array<double, 9>& h) {
  const std::size_t n = plane.size();
  if (n < 4 || image.size() != n) return false;
  // Each set moved to its mean and scaled to a mean distance of √2: T (3 × 3, row-major).
  auto normalizer = [n](const std::vector<Point>& p) {
    double mx = 0, my = 0;
    for (const Point& q : p) mx += q.x, my += q.y;
    mx /= static_cast<double>(n), my /= static_cast<double>(n);
    double d = 0;
    for (const Point& q : p) d += std::hypot(q.x - mx, q.y - my);
    const double s = d > 0 ? std::sqrt(2.0) * static_cast<double>(n) / d : 1.0;
    return std::array<double, 9>{s, 0, -s * mx, 0, s, -s * my, 0, 0, 1};
  };
  const auto tp = normalizer(plane), ti = normalizer(image);
  // A·h = b for h's first eight (h[8] = 1): two rows a point.
  std::vector<double> ata(64, 0.0), atb(8, 0.0);
  for (std::size_t i = 0; i < n; ++i) {
    const double x = tp[0] * plane[i].x + tp[2], y = tp[4] * plane[i].y + tp[5];
    const double u = ti[0] * image[i].x + ti[2], v = ti[4] * image[i].y + ti[5];
    const std::array<double, 8> r1{x, y, 1, 0, 0, 0, -u * x, -u * y}, r2{0, 0, 0, x, y, 1, -v * x, -v * y};
    for (std::size_t j = 0; j < 8; ++j) {
      for (std::size_t k = 0; k < 8; ++k) ata[j * 8 + k] += r1[j] * r1[k] + r2[j] * r2[k];
      atb[j] += r1[j] * u + r2[j] * v;
    }
  }
  std::vector<double> s;
  if (!solve_linear(ata, atb, s)) return false;
  const std::array<double, 9> hn{s[0], s[1], s[2], s[3], s[4], s[5], s[6], s[7], 1.0};
  // h = ti⁻¹ · hn · tp.
  const double k = ti[0];
  const std::array<double, 9> ti_inv{1 / k, 0, -ti[2] / k, 0, 1 / k, -ti[5] / k, 0, 0, 1};
  auto mul = [](const std::array<double, 9>& a, const std::array<double, 9>& b) {
    std::array<double, 9> c{};
    for (int r = 0; r < 3; ++r) {
      for (int col = 0; col < 3; ++col) {
        for (int j = 0; j < 3; ++j) c[static_cast<std::size_t>(r * 3 + col)] += a[static_cast<std::size_t>(r * 3 + j)] * b[static_cast<std::size_t>(j * 3 + col)];
      }
    }
    return c;
  };
  h = mul(mul(ti_inv, hn), tp);
  return std::isfinite(h[0]) && std::isfinite(h[8]);
}

}  // namespace

bool aim_camera(CameraRig& rig, const Vec3& point, const Point& at) {
  const Camera camera = rig_camera(rig);
  double x = 0, y = 0;
  if (!camera.lens.known || !std::isfinite(at.x) || !std::isfinite(at.y) || !camera.project(point, x, y)) return false;
  // In the camera's frame: where the point should show, and where it shows. Turned by the turn that
  // takes the first to the second, the camera shows it at `at` (its direction from the camera kept).
  Vec3 want = camera.lens.ray(at.x, at.y), now = camera.lens.ray(x, y);
  want = want / norm(want);
  now = now / norm(now);
  const Vec3 axis = cross(want, now);
  const double s = norm(axis);
  if (!(s > 1e-12)) return true;  // already there
  const Pose turned = camera.frame_from_camera * Pose{.rotation = quaternion_about(axis / s, std::atan2(s, dot(want, now)))};
  set_camera_orientation(rig, turned.turn({.x = 0.0, .y = 0.0, .z = 1.0}), turned.turn({.x = 1.0, .y = 0.0, .z = 0.0}));
  return true;
}

bool camera_by_iris(const CameraRig& was, int eye, int sensor_width, int sensor_height, double iris_px, double iris_mm,
                    double distance_mm, const Point& pupil_at, CameraRig& out) {
  if (!(iris_px > 0) || !(iris_mm > 0) || !(distance_mm > 0) || sensor_width <= 0 || sensor_height <= 0) return false;
  const EyeShape shape;  // the default eye's: where the limbus is behind the cornea's front
  const EyeOutline outline = eye_outline(shape, iris_mm);
  const double to_center = distance_mm + shape.apex_mm();                 // the camera to the eye's center
  const double to_limbus = to_center - outline.limbus_depth_mm;           // the camera to the limbus's plane
  CameraRig fresh;
  fresh.mirror = was.mirror;
  fresh.head_fixed = was.head_fixed;
  const double side = eye == 0 ? 0.5 : eye == 1 ? -0.5 : 0.0;  // the left eye to +y; both: between them
  out = camera_facing(fresh, Vec3{.x = 0.0, .y = side * kTypicalEyeDistanceMm, .z = 0.0}, to_center);
  out.focal_px = iris_px * to_limbus / iris_mm;
  out.principal_x = out.principal_y = 0.0;
  out.sensor_width = sensor_width;
  out.sensor_height = sensor_height;
  out.k1 = out.k2 = out.p1 = out.p2 = out.k3 = 0.0;
  out.calibration = CameraKnown::Iris;
  // The default eye (or both), its kappa typical, looking into the camera: where its pupil is, and
  // how wide its iris shows (the limbus's major axis).
  auto looking = [&](Vec3& pupil, double& shown) {
    pupil = {.x = 0.0, .y = 0.0, .z = 0.0};
    shown = 0;
    int n = 0;
    for (const int e : {0, 1}) {
      if (eye >= 0 && e != eye) continue;
      Eye3D one;
      one.center = {.x = 0.0, .y = (e == 0 ? 0.5 : -0.5) * kTypicalEyeDistanceMm, .z = 0.0};
      one.kappa_h = typical_kappa_h_deg(e);
      one.iris_mm = iris_mm;
      one.camera = rig_camera(out);
      Vec3 line = one.camera.position() - one.center;
      line = line / norm(line);
      pupil = pupil + one.center + one.shape.pupil_distance_mm * pupil_axis_of(one, line, 0.0);
      Ellipse limbus;
      if (!limbus_in_image(one, eye_orientation(line, 0.0), limbus) || !(limbus.major > 0)) return false;
      shown += limbus.major;
      ++n;
    }
    pupil = (1.0 / n) * pupil;
    shown /= n;
    return true;
  };
  // Turned so the pupil shows where it was found; off the camera's axis an iris looks a little wider
  // (perspective), so the focal length that shows it as wide as marked there, and turned again with
  // it, until both settle.
  const bool aim = std::isfinite(pupil_at.x) && std::isfinite(pupil_at.y);
  for (int round = 0; round < 8; ++round) {
    Vec3 pupil;
    double shown = 0;
    if (!looking(pupil, shown)) return false;
    if (aim && !aim_camera(out, pupil, pupil_at)) return false;
    if (aim && !looking(pupil, shown)) return false;
    const double scale = iris_px / shown;
    out.focal_px *= scale;
    if (std::abs(scale - 1) < 1e-12) break;
  }
  return true;
}

bool iris_on(const HeldImage& image, const Point& pupil, double pupil_radius, std::span<const IrisMask> glints,
             LimbusFound& out) {
  out = LimbusFound{};
  if (image.width <= 0 || image.height <= 0 ||
      image.gray.size() < static_cast<std::size_t>(image.width) * static_cast<std::size_t>(image.height) || !(pupil_radius > 0)) {
    return false;
  }
  const GrayView gray{.data = image.gray.data(), .width = image.width, .height = image.height, .stride = image.width,
                      .x0 = image.roi.x, .y0 = image.roi.y};
  return find_limbus(gray, pupil, 1.3 * pupil_radius, 6.0 * pupil_radius, 0.0, 1.0, glints, out);
}

std::string target_problem(const DotGridFound& grid, bool mirror, int eye) {
  if (!grid.fiducial) return "the grid's center (the missing dots) isn't in view, or isn't clear";
  if (grid.mirrored != mirror) {
    return mirror ? "the grid doesn't look mirrored, but the rig says this camera sees through a mirror: check Mirror in "
                    "Settings, Rig"
                  : "the grid looks mirrored, but the rig says this camera sees the eye directly: check Mirror in Settings, "
                    "Rig";
  }
  if (eye >= 0 && grid.eye != eye) {
    return std::string("it sees the ") + (grid.eye == 0 ? "left" : "right") +
           " eye's grid: are the cameras swapped (or the page upside down)?";
  }
  return {};
}

bool camera_by_target(const CameraRig& was, int eye, int sensor_width, int sensor_height, std::span<const TargetView> views,
                      const TargetOptions& options, TargetFit& out, std::string& why) {
  out = TargetFit{};
  why.clear();
  auto fail = [&why](std::string text) {
    why = std::move(text);
    return false;
  };
  if (views.empty()) return fail("no views of the target");
  for (const TargetView& v : views) {
    if (const std::string p = target_problem(v.grid, was.mirror, eye); !p.empty()) return fail(p);
    if (v.grid.grid != views[0].grid.grid) return fail("use the same grid (A, B or C) in every view");
    if (v.grid.eye != views[0].grid.eye) return fail("every view must be of the same eye's grid");
    if (v.grid.dots.size() < 12 || v.grid.dots.size() != v.grid.at.size()) return fail("too few dots in a view");
  }
  if (!(options.ruler_x_mm > 0) || !(options.ruler_y_mm > 0) || !(options.distance_mm > 0) || !std::isfinite(options.eye_behind_mm)) {
    return fail("the rulers, the eye's depth and the distance must be numbers, the rulers and the distance above 0");
  }
  const int width = was.sensor_width > 0 && was.sensor_height > 0 ? was.sensor_width : sensor_width;
  const int height = was.sensor_width > 0 && was.sensor_height > 0 ? was.sensor_height : sensor_height;
  if (width <= 0 || height <= 0) return fail("the camera's sensor size isn't known");
  const TargetGrid& grid = printed_grids()[static_cast<std::size_t>(views[0].grid.grid)];
  out.grid = views[0].grid.grid;
  out.eye = views[0].grid.eye;
  // The rig's frame (x forward, y to the subject's left, z up): the eye's center where the head model
  // has it; the grid's center `eye_behind` in front of it at position 0. The page faces the cameras,
  // so its columns (to the right as printed) go to the subject's left, its rows down.
  const Vec3 eye_center = usual_eye_places()[static_cast<std::size_t>(out.eye)];
  const double pitch_x = grid.pitch_mm * options.ruler_x_mm / kTargetRulerMm;
  const double pitch_y = grid.pitch_mm * options.ruler_y_mm / kTargetRulerMm;
  auto grid_center = [&](double position) { return eye_center + Vec3{.x = options.eye_behind_mm + position, .y = 0.0, .z = 0.0}; };
  auto on_page = [&](const std::array<int, 2>& at) { return Vec3{.x = 0.0, .y = at[0] * pitch_x, .z = -at[1] * pitch_y}; };
  const double cx = (width - 1) / 2.0 + was.principal_x, cy = (height - 1) / 2.0 + was.principal_y;
  const double sign = was.mirror ? -1.0 : 1.0;  // through a mirror the image is flipped left to right
  double lo = views[0].position_mm, hi = lo;
  for (const TargetView& v : views) {
    lo = std::min(lo, v.position_mm), hi = std::max(hi, v.position_mm);
    out.dots += static_cast<int>(v.grid.dots.size());
  }
  out.distance_measured = hi - lo > 0.1;
  // Where to start, as the old OpenIris: each view's pixels per mm (1 / it linear with the position
  // gives the focal length, its slope −1/f); with one position, at the distance assumed.
  double f = 0;
  {
    double mean_scale = 0;
    std::vector<double> ps, inv;
    for (const TargetView& v : views) {
      const double s = v.grid.pitch_px / ((pitch_x + pitch_y) / 2);
      mean_scale += s / static_cast<double>(views.size());
      ps.push_back(v.position_mm);
      inv.push_back(1 / s);
    }
    f = mean_scale * options.distance_mm;
    if (out.distance_measured) {
      double mp = 0, mi = 0;
      for (std::size_t i = 0; i < ps.size(); ++i) mp += ps[i] / static_cast<double>(ps.size()), mi += inv[i] / static_cast<double>(ps.size());
      double sxx = 0, sxy = 0;
      for (std::size_t i = 0; i < ps.size(); ++i) sxx += (ps[i] - mp) * (ps[i] - mp), sxy += (ps[i] - mp) * (inv[i] - mi);
      if (const double slope = sxy / sxx; slope < 0) f = -1 / slope;
    }
  }
  if (!(f > 0)) return fail("the dots' size doesn't give a focal length");
  // The pose to start from: the homography of the view with the most dots (its plane to the image's
  // rays), then the camera's center from it.
  const TargetView* best = &views[0];
  for (const TargetView& v : views) {
    if (v.grid.dots.size() > best->grid.dots.size()) best = &v;
  }
  Quaternion turn0;  // the rig's frame to the camera's
  Vec3 center0;      // the camera, in the rig's frame
  {
    std::vector<Point> plane, rays;
    for (std::size_t i = 0; i < best->grid.dots.size(); ++i) {
      const Vec3 p = on_page(best->grid.at[i]);
      plane.push_back({p.y, p.z});
      rays.push_back({sign * (best->grid.dots[i].x - cx) / f, (best->grid.dots[i].y - cy) / f});
    }
    std::array<double, 9> h{};
    if (!homography(plane, rays, h)) return fail("the dots don't make a view of a flat grid");
    Vec3 h1{.x = h[0], .y = h[3], .z = h[6]}, h2{.x = h[1], .y = h[4], .z = h[7]}, h3{.x = h[2], .y = h[5], .z = h[8]};
    double lambda = 2 / (norm(h1) + norm(h2));
    if (h3.z * lambda < 0) lambda = -lambda;  // the page in front of the camera
    const Vec3 ry = unit(lambda * h1);        // the rig's y (the page's columns) in the camera's frame
    const Vec3 rz = unit(lambda * h2 - dot(lambda * h2, ry) * ry);
    const Vec3 rx = cross(ry, rz);
    turn0 = quaternion_from_axes(rx, ry, rz);
    center0 = grid_center(best->position_mm) - rotate(quaternion_inverse(turn0), lambda * h3);
  }
  // The camera's place as seen from the eye: its distance and direction (Fick, + to the subject's
  // right and up, as camera_seen_from()), and a turn δ (the camera's frame) after turn0.
  const Vec3 rel = center0 - eye_center;
  constexpr double kNoPrior = std::numeric_limits<double>::infinity();  // left to the data
  std::vector<PriorParameter> params{
      {.name = "focal_px", .value = f, .mean = f, .width = out.distance_measured ? kNoPrior : 0.0, .step = 1e-2, .lo = 1.0},
      {.name = "k1", .value = 0.0, .mean = 0.0, .width = options.k1 ? kNoPrior : 0.0, .step = 1e-5},
      {.name = "distance", .value = norm(rel), .mean = 0.0, .step = 1e-4, .lo = 1.0},
      {.name = "azimuth", .value = std::atan2(-rel.y, rel.x), .mean = 0.0, .step = 1e-7},
      {.name = "elevation", .value = std::asin(std::clamp(rel.z / norm(rel), -1.0, 1.0)), .mean = 0.0, .step = 1e-7},
      {.name = "turn_x", .value = 0.0, .mean = 0.0, .step = 1e-7},
      {.name = "turn_y", .value = 0.0, .mean = 0.0, .step = 1e-7},
      {.name = "turn_z", .value = 0.0, .mean = 0.0, .step = 1e-7}};
  struct Pinhole {
    double f, k1;
    Vec3 center;
    Quaternion turn;
  };
  auto camera_of = [&](const std::vector<double>& v) {
    const double d = v[2], az = v[3], el = v[4];
    const Vec3 at = eye_center + d * Vec3{.x = std::cos(el) * std::cos(az), .y = -std::cos(el) * std::sin(az), .z = std::sin(el)};
    const Vec3 delta{.x = v[5], .y = v[6], .z = v[7]};
    const double angle = norm(delta);
    const Quaternion turn = angle > 0 ? quaternion_product(quaternion_about(delta / angle, angle), turn0) : turn0;
    return Pinhole{v[0], v[1], at, turn};
  };
  auto project = [&](const Pinhole& c, const Vec3& p, double& x, double& y) {
    const Vec3 q = rotate(c.turn, p - c.center);
    if (!(q.z > 1e-6)) return false;
    const double u = q.x / q.z, w = q.y / q.z, k = 1 + c.k1 * (u * u + w * w);
    x = cx + sign * c.f * u * k;
    y = cy + c.f * w * k;
    return true;
  };
  auto residuals = [&](const std::vector<double>& v, std::vector<double>& r) {
    const Pinhole c = camera_of(v);
    r.clear();
    for (const TargetView& view : views) {
      const Vec3 o = grid_center(view.position_mm);
      for (std::size_t i = 0; i < view.grid.dots.size(); ++i) {
        double x = 0, y = 0;
        if (!project(c, o + on_page(view.grid.at[i]), x, y)) return false;
        r.push_back(x - view.grid.dots[i].x);
        r.push_back(y - view.grid.dots[i].y);
      }
    }
    return true;
  };
  if (!fit_with_priors(params, residuals, 300)) return fail("the fit couldn't start: the page behind the camera?");
  std::vector<double> values, r;
  for (const PriorParameter& p : params) values.push_back(p.value);
  if (!residuals(values, r)) return fail("the fit ended with the page behind the camera");
  // The error: each view's, and all; the spreads scaled by it (the residuals were in px, not in units
  // of their own spread).
  double all = 0;
  std::size_t k = 0;
  for (const TargetView& view : views) {
    double s = 0;
    for (std::size_t i = 0; i < 2 * view.grid.dots.size(); ++i, ++k) s += r[k] * r[k];
    all += s;
    out.view_rms_px.push_back(std::sqrt(s / static_cast<double>(view.grid.dots.size())));
  }
  out.rms_px = std::sqrt(all / out.dots);
  int fitted = 0;
  for (const PriorParameter& p : params) fitted += p.held() ? 0 : 1;
  const double sigma = std::sqrt(all / std::max(1.0, static_cast<double>(r.size()) - fitted));
  const Pinhole c = camera_of(values);
  out.focal_spread_px = params[0].spread * sigma;
  out.k1_spread = params[1].spread * sigma;
  out.distance_mm = values[2];
  out.distance_spread_mm = params[2].spread * sigma;
  out.azimuth_deg = values[3] / kRadPerDeg;
  out.azimuth_spread_deg = params[3].spread * sigma / kRadPerDeg;
  out.elevation_deg = values[4] / kRadPerDeg;
  out.elevation_spread_deg = params[4].spread * sigma / kRadPerDeg;
  out.roll_spread_deg = params[7].spread * sigma / kRadPerDeg;
  // At the grid's center at position 0: pixels per mm, and which way the head's up shows.
  const Vec3 o0 = grid_center(0.0);
  out.px_per_mm = c.f / rotate(c.turn, o0 - c.center).z;
  double x0 = 0, y0 = 0, x1 = 0, y1 = 0;
  if (project(c, o0, x0, y0) && project(c, o0 + Vec3{.x = 0.0, .y = 0.0, .z = 1.0}, x1, y1)) {
    out.head_up_deg = std::atan2(x1 - x0, -(y1 - y0)) / kRadPerDeg;
  }
  // The camera: in the rig's frame, its image's right before any mirror (the body's).
  CameraRig& rig = out.rig;
  rig.mirror = was.mirror;
  rig.head_fixed = was.head_fixed;
  rig.x = c.center.x;
  rig.y = c.center.y;
  rig.z = c.center.z;
  const Quaternion to_rig = quaternion_inverse(c.turn);
  set_camera_orientation(rig, rotate(to_rig, Vec3{.x = 0.0, .y = 0.0, .z = 1.0}), rotate(to_rig, Vec3{.x = 1.0, .y = 0.0, .z = 0.0}));
  rig.focal_px = c.f;
  rig.principal_x = was.principal_x;
  rig.principal_y = was.principal_y;
  rig.sensor_width = width;
  rig.sensor_height = height;
  rig.k1 = c.k1;
  rig.k2 = rig.k3 = rig.p1 = rig.p2 = 0.0;
  rig.calibration = CameraKnown::Board;
  return true;
}

}  // namespace oi
