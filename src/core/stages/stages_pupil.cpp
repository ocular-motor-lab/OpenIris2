// The pupil stages: a first pass, a blob detector on a coarse grid that finds the pupil and not the
// lashes, then the pupil from rays to its edge, convex, and the area inside it weighted at the edge:
// its centroid, area, ellipse and radial shape (spec 10.2).
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numbers>
#include <type_traits>
#include <vector>

#include "openiris/calibration.hpp"
#include "openiris/eye_model.hpp"
#include "openiris/eye_population.hpp"
#include "openiris/glint_search.hpp"
#include "openiris/globe.hpp"
#include "openiris/rig.hpp"
#include "openiris/pipeline.hpp"
#include "openiris/pupil.hpp"
#include "openiris/pupil_shape.hpp"
#include "openiris/smoothing.hpp"

namespace oi {

namespace {

Rect clip(const Rect& r, const Rect& bounds) {
  const int x0 = std::max(r.x, bounds.x);
  const int y0 = std::max(r.y, bounds.y);
  const int x1 = std::min(r.x + r.width, bounds.x + bounds.width);
  const int y1 = std::min(r.y + r.height, bounds.y + bounds.height);
  return {x0, y0, std::max(0, x1 - x0), std::max(0, y1 - y0)};
}

// The gray levels the threshold reads: the image as it is, or smoothed (pipeline.pupil.blur) over
// what `smoothed` covers. Smoothing steadies the threshold's decisions (which cells are dark, where
// a ray crosses the edge); the second pass, a weighted sum of pixels that averages the noise by
// itself, reads the image as it is, whose edge stays sharp inside its band. Glints are always found
// on the image as it is: smoothing dims their peak below the glint level and spreads their halo by
// its radius.
struct Levels {
  const EyeImage& image;
  Rect region;                         // the eye's region: the image as it is can be read here
  const Smoothed* smoothed = nullptr;  // null: no smoothing
  int blur = 0;                        // the smoothing's reach, px

  // Where the levels can be read.
  [[nodiscard]] const Rect& bounds() const { return smoothed ? smoothed->area() : region; }
  [[nodiscard]] double at(int x, int y) const { return smoothed ? smoothed->at(x, y) : image.at(x, y); }
  [[nodiscard]] double raw(int x, int y) const { return image.at(x, y); }
};

// std::floor and std::lround of a pixel position, as ints, without their library calls (MSVC's default flags make
// them calls; the rays make thousands a frame, issue 140). The same results: v − trunc(v) is exact.
int floor_int(double v) {
  const int i = static_cast<int>(v);
  return i > v ? i - 1 : i;
}
int round_int(double v) {  // half away from zero, as std::lround
  const int i = static_cast<int>(v);
  const double f = v - i;
  return f >= 0.5 ? i + 1 : (f <= -0.5 ? i - 1 : i);
}

// The rays' directions, the cosine and sine of kTwoPi * i / n for each ray i: the same every frame for a number of
// rays, so computed once per thread.
const double* ray_directions(int n) {
  thread_local std::array<double, 2 * kMaxRadialAngles> dirs{};
  thread_local int for_n = 0;
  if (for_n != n) {
    for (int i = 0; i < n; ++i) {
      const double t = kTwoPi * i / n;
      dirs[static_cast<std::size_t>(2 * i)] = std::cos(t);
      dirs[static_cast<std::size_t>(2 * i + 1)] = std::sin(t);
    }
    for_n = n;
  }
  return dirs.data();
}

// Bilinear sample at full-sensor coordinates of `at` (a level at whole pixels); false if outside
// `bounds`.
template <class At>
bool sample(const At& at, const Rect& bounds, double x, double y, double& out) {
  const int x0 = floor_int(x);
  const int y0 = floor_int(y);
  if (x0 < bounds.x || y0 < bounds.y || x0 + 1 >= bounds.x + bounds.width || y0 + 1 >= bounds.y + bounds.height) {
    return false;
  }
  const double fx = x - x0;
  const double fy = y - y0;
  const double a = at(x0, y0);
  const double b = at(x0 + 1, y0);
  const double c = at(x0, y0 + 1);
  const double d = at(x0 + 1, y0 + 1);
  out = (a * (1 - fx) + b * fx) * (1 - fy) + (c * (1 - fx) + d * fx) * fy;
  return true;
}

bool sample_raw(const Levels& g, double x, double y, double& out) {
  const int x0 = floor_int(x);
  const int y0 = floor_int(y);
  const Rect& bounds = g.region;
  if (x0 < bounds.x || y0 < bounds.y || x0 + 1 >= bounds.x + bounds.width || y0 + 1 >= bounds.y + bounds.height) {
    return false;
  }
  const Frame& frame = *g.image.frame;
  const Rect& roi = frame.info().roi;
  const std::uint8_t* px = frame.row(y0 - roi.y) + (x0 - roi.x);
  const std::ptrdiff_t below = frame.stride();
  const double fx = x - x0;
  const double fy = y - y0;
  const double a = px[0];
  const double b = px[1];
  const double c = px[below];
  const double d = px[below + 1];
  out = (a * (1 - fx) + b * fx) * (1 - fy) + (c * (1 - fx) + d * fx) * fy;
  return true;
}

bool sample_level(const Levels& g, double x, double y, double& out) {
  if (!g.smoothed) return sample_raw(g, x, y, out);  // the same levels, read faster
  return sample([&g](int px, int py) { return g.at(px, py); }, g.bounds(), x, y, out);
}


// Fast atan2 (max error about 0.0015 rad): enough to look up the radial shape.
double fast_atan2(double y, double x) {
  const double ax = std::abs(x);
  const double ay = std::abs(y);
  if (ax == 0.0 && ay == 0.0) return 0.0;
  const double a = std::min(ax, ay) / std::max(ax, ay);
  const double s = a * a;
  double r = ((-0.0464964749 * s + 0.15931422) * s - 0.327622764) * s * a + a;
  if (ay > ax) r = 1.57079632679489661923 - r;
  if (x < 0) r = kPi - r;
  if (y < 0) r = -r;
  return r;
}

constexpr int kReflection = 32;  // px across: the largest reflection in the pupil counted as pupil

// How far past a crossing of the threshold the levels must still be across it for it to be the edge, px: a speckle of noise is a pixel's reach
// (bilinear reads spread it over one pixel each side), a pupil's edge rises through the threshold and on, over two or three.
constexpr double kSpeckle = 1.5;

// How far from a glint-bright pixel a crossing counts as its halo, px: `base` and the smoothing's
// reach, over the edge tolerance (pipeline.pupil.centroid.edge_tolerance: the more, the nearer a glint an
// edge point is kept; a ring of LEDs puts glints all around the pupil's edge, the Varjo's).
int halo_reach(double base, int blur, const PupilParams& p) {
  return std::max(1, static_cast<int>(std::lround((base + blur) / std::max(0.01, p.edge_tolerance))));
}

// A glint-bright pixel within `reach` (a square) of (x, y): a crossing there may be its halo.
bool glint_near(const Levels& g, double x, double y, int reach, const PupilParams& p) {
  const int px = round_int(x);
  const int py = round_int(y);
  const Rect& r = g.region;
  const int x0 = std::max(px - reach, r.x), x1 = std::min(px + reach, r.x + r.width - 1);
  const int y0 = std::max(py - reach, r.y), y1 = std::min(py + reach, r.y + r.height - 1);
  const Frame& frame = *g.image.frame;
  const Rect& roi = frame.info().roi;
  for (int yy = y0; yy <= y1; ++yy) {
    const std::uint8_t* row = frame.row(yy - roi.y) - roi.x;
    for (int xx = x0; xx <= x1; ++xx) {
      if (row[xx] >= p.glint_level) return true;
    }
  }
  return false;
}

// Marches outward along n rays from (cx, cy) to the first threshold crossing. A glint (or its halo)
// in the way is passed when the pupil comes back within kReflection after it: it's over the pupil,
// as P1 often is in a dual Purkinje tracker. NaN where the edge isn't seen: the ray leaves the image
// (or what was smoothed), or a glint is on the edge, hiding it.
void radial_shape(const Levels& g, double cx, double cy, const PupilParams& p, int n, float* radii) {
  constexpr double kStep = 0.5;
  double center_v = 0;
  const bool center_ok = sample_level(g, cx, cy, center_v);
  const double* dirs = ray_directions(n);
  const int halo_ahead = halo_reach(4.0, g.blur, p), halo_around = halo_reach(3.0, g.blur, p);
  for (int i = 0; i < n; ++i) {
    const double dx = dirs[2 * i];
    const double dy = dirs[2 * i + 1];
    float radius = std::numeric_limits<float>::quiet_NaN();
    double prev_r = 0;
    double prev_v = center_v;
    // The centroid may sit under a glint (an illuminator near the camera axis puts it at the
    // pupil's center): pass through it until the ray is in dark pupil.
    bool in_pupil = center_v < p.threshold;
    for (double r = kStep; center_ok && r <= p.max_radius; r += kStep) {
      double v;
      if (!sample_level(g, cx + r * dx, cy + r * dy, v)) break;  // left the image: unseen
      if (!in_pupil) {
        if (v < p.threshold) in_pupil = true;
        prev_r = r;
        prev_v = v;
        continue;
      }
      double raw = v;
      if (g.smoothed) sample_raw(g, cx + r * dx, cy + r * dy, raw);
      // Past a glint met at r: on into the pupil beyond it, or false (the edge behind it unseen).
      auto pass_glint = [&](double& at, double& level) {
        const double end = std::min(at + kReflection, p.max_radius);
        for (double ahead = at + kStep; ahead <= end; ahead += kStep) {
          double va = 0, ra = 0;
          if (!sample_level(g, cx + ahead * dx, cy + ahead * dy, va)) return false;
          ra = va;
          if (g.smoothed) sample_raw(g, cx + ahead * dx, cy + ahead * dy, ra);
          if (va < p.threshold && ra < p.glint_level) {
            at = ahead;
            level = va;
            return true;
          }
        }
        return false;
      };
      if (raw >= p.glint_level) {
        if (!pass_glint(r, v)) break;  // a glint on the edge: unseen
        prev_r = r;
        prev_v = v;
        continue;
      }
      if (v >= p.threshold) {
        // A glint's halo also crosses the threshold. If a glint-bright pixel follows within a
        // few pixels (and the smoothing's reach), this crossing is the glint, and the real edge
        // behind it is unseen.
        bool glint_ahead = false;
        for (double ahead = r + kStep; ahead <= r + halo_ahead; ahead += kStep) {
          double va;
          if (!sample_raw(g, cx + ahead * dx, cy + ahead * dy, va)) break;
          if (va >= p.glint_level) {
            glint_ahead = true;
            break;
          }
        }
        // A ray passing just beside a glint stops on its halo without touching it: look for glint
        // pixels around the crossing point too.
        if (!glint_ahead) glint_ahead = glint_near(g, cx + r * dx, cy + r * dy, halo_around, p);
        if (glint_ahead) {
          if (!pass_glint(r, v)) break;  // a glint on the edge: unseen
          prev_r = r;
          prev_v = v;
          continue;
        }
        // Noise in the pupil (its level near the threshold) crosses it for a pixel or two: the edge is where the levels stay across it. A little
        // farther out they are back below it: a speckle, not the edge, and the ray goes on (#119). Where they can't be read the crossing stands.
        double beyond = 0;
        if (sample_level(g, cx + (r + kSpeckle) * dx, cy + (r + kSpeckle) * dy, beyond) && beyond < p.threshold) {
          prev_r = r;
          prev_v = v;
          continue;
        }
        const double f = (v != prev_v) ? (p.threshold - prev_v) / (v - prev_v) : 0.5;
        radius = static_cast<float>(prev_r + std::clamp(f, 0.0, 1.0) * kStep);
        break;
      }
      prev_r = r;
      prev_v = v;
    }
    radii[i] = radius;
  }
}

// How far a ray's edge may be from its neighbors' (their median), px: real pupil edges are smooth;
// `tolerance` scales it (pipeline.pupil.centroid.edge_tolerance, 1 as usual).
double neighbor_tolerance(double r, double tolerance) { return tolerance * std::max(2.5, 0.12 * r); }

// Real pupil edges are smooth: a radius far from its neighbors' median was stopped by something
// else (a glint's halo, an eyelash), so its edge counts as unseen.
void reject_outlier_radii(float* radii, int n, double tolerance) {
  if (n < 8) return;
  // Global check: no real edge is far from the typical radius. This also catches short rays that
  // have no valid neighbors to compare with (a glint deep inside the pupil can stop several).
  std::array<float, kMaxRadialAngles> sorted{};
  int valid = 0;
  for (int i = 0; i < n; ++i) {
    if (!std::isnan(radii[i])) sorted[static_cast<std::size_t>(valid++)] = radii[i];
  }
  if (valid < 3) return;
  std::sort(sorted.begin(), sorted.begin() + valid);
  const float global = sorted[static_cast<std::size_t>(valid / 2)];
  std::array<float, kMaxRadialAngles> out{};
  for (int i = 0; i < n; ++i) {
    float r = radii[i];
    if (!std::isnan(r) && (r < 0.6f * global || r > 1.6f * global)) r = std::numeric_limits<float>::quiet_NaN();
    out[static_cast<std::size_t>(i)] = r;
  }
  // Local check: a radius far from its neighbors' median.
  std::array<float, kMaxRadialAngles> result = out;
  for (int i = 0; i < n; ++i) {
    if (std::isnan(out[static_cast<std::size_t>(i)])) continue;
    std::array<float, 4> nb{};
    int k = 0;
    for (int d : {-2, -1, 1, 2}) {
      const float r = out[static_cast<std::size_t>((i + d + n) % n)];
      if (!std::isnan(r)) nb[static_cast<std::size_t>(k++)] = r;
    }
    if (k < 2) continue;
    std::sort(nb.begin(), nb.begin() + k);
    const float med = (k % 2) ? nb[static_cast<std::size_t>(k / 2)]
                              : 0.5f * (nb[static_cast<std::size_t>(k / 2 - 1)] + nb[static_cast<std::size_t>(k / 2)]);
    if (std::abs(out[static_cast<std::size_t>(i)] - med) > neighbor_tolerance(med, tolerance)) {
      result[static_cast<std::size_t>(i)] = std::numeric_limits<float>::quiet_NaN();
    }
  }
  for (int i = 0; i < n; ++i) radii[i] = result[static_cast<std::size_t>(i)];
}

// The least difference between the pupil's level and the iris's for an edge between them, gray levels.
constexpr double kMinContrast = 10;

// `values` (one per ray) with the unseen ones (NaN) filled by interpolating their nearest seen
// neighbors, in `filled` (not `values`). Returns how many are seen.
template <class T>
int fill_unseen(const T* values, int n, double* filled) {
  int seen = 0;
  for (int i = 0; i < n; ++i) seen += std::isnan(values[i]) ? 0 : 1;
  if (seen == 0) return 0;
  for (int i = 0; i < n; ++i) {
    if (!std::isnan(values[i])) {
      filled[i] = values[i];
      continue;
    }
    int a = i, b = i, da = 0, db = 0;
    do { a = (a + n - 1) % n; ++da; } while (std::isnan(values[a]));
    do { b = (b + 1) % n; ++db; } while (std::isnan(values[b]));
    filled[i] = values[a] + (static_cast<double>(values[b]) - values[a]) * da / static_cast<double>(da + db);
  }
  return seen;
}

// See refine_pupil. Returns false if the levels can't be estimated (keeps the first pass). On the
// image as it is, around the radial shape the rays found.
bool edge_weighted_centroid(const Levels& g, const PupilMeasure& m, const PupilParams& p, PupilMeasure& out) {
  const Rect& region = g.region;
  const int n = m.angles;
  std::array<double, kMaxRadialAngles> filled{};
  if (fill_unseen(m.radii.data(), n, filled.data()) < n / 2) return false;
  double rmax = m.diameter / 2.0;
  for (int i = 0; i < n; ++i) rmax = std::max(rmax, filled[static_cast<std::size_t>(i)]);

  constexpr double kInner = 1.5;  // pixels deeper than this inside the edge are pupil
  constexpr double kOuter = 2.0;  // the band reaches this far outside the edge
  const int x0 = std::max(region.x, static_cast<int>(std::floor(m.cx - rmax - 5)));
  const int x1 = std::min(region.x + region.width - 1, static_cast<int>(std::ceil(m.cx + rmax + 5)));
  const int y0 = std::max(region.y, static_cast<int>(std::floor(m.cy - rmax - 5)));
  const int y1 = std::min(region.y + region.height - 1, static_cast<int>(std::ceil(m.cy + rmax + 5)));

  // Local levels, along the rays (every pixel of the area says the same for far more work): the
  // pupil from a fifth to 0.7 of the way to the edge, all rays together; the iris just outside the
  // band, each seen ray its own (it can be darker on one side than on another), an unseen ray's
  // from its seen neighbors' (its edge isn't seen, nor what's past it: a glint's halo, the lid).
  double sum_in = 0, n_in = 0;
  std::array<double, kMaxRadialAngles> iris{};
  auto level_at = [&](double r, double ux, double uy, double& v) {
    return sample_raw(g, m.cx + r * ux, m.cy + r * uy, v) && v < p.glint_level;  // between pixels (#120)
  };
  for (int i = 0; i < n; ++i) {
    const double ux = ray_directions(n)[2 * i], uy = ray_directions(n)[2 * i + 1];
    const double rb = filled[static_cast<std::size_t>(i)];
    double v = 0;
    for (double r = 0.2 * rb; r < 0.7 * rb; r += 1.0) {
      if (level_at(r, ux, uy, v)) sum_in += v, n_in += 1;
    }
    double sum_out = 0, n_out = 0;
    if (!std::isnan(m.radii[static_cast<std::size_t>(i)])) {
      for (double r = rb + kOuter + 0.25; r < rb + kOuter + 2.5; r += 0.5) {
        if (level_at(r, ux, uy, v)) sum_out += v, n_out += 1;
      }
    }
    iris[static_cast<std::size_t>(i)] = n_out > 0 ? sum_out / n_out : kNaN;
  }
  if (n_in < 10) return false;
  const double pupil_level = sum_in / n_in;
  if (const auto measured = iris; fill_unseen(measured.data(), n, iris.data()) < n / 2) return false;
  double iris_mean = 0;
  for (int i = 0; i < n; ++i) iris_mean += iris[static_cast<std::size_t>(i)] / n;
  if (iris_mean - pupil_level < kMinContrast) return false;
  // Where the iris is barely brighter than the pupil, the weights would divide by almost nothing.
  for (int i = 0; i < n; ++i) {
    iris[static_cast<std::size_t>(i)] = std::max(iris[static_cast<std::size_t>(i)], pupil_level + kMinContrast);
  }

  // The edge's radius, and the iris's level, at an angle.
  auto at = [&](double theta, const std::array<double, kMaxRadialAngles>& of) {
    double fi = theta / (kTwoPi) * n;
    if (fi < 0) fi += n;
    const int whole = static_cast<int>(fi);  // fi >= 0: its floor
    const int i0 = whole >= n ? whole - n : whole;
    const int i1 = i0 + 1 == n ? 0 : i0 + 1;
    const double f = fi - whole;
    return of[static_cast<std::size_t>(i0)] + (of[static_cast<std::size_t>(i1)] - of[static_cast<std::size_t>(i0)]) * f;
  };
  // How far a pixel is outside the edge (negative: inside).
  auto outside = [&](int x, int y) {
    const double dx = x - m.cx, dy = y - m.cy;
    return std::sqrt(dx * dx + dy * dy) - at(fast_atan2(dy, dx), filled);
  };
  double sx = 0, sy = 0, sw = 0, sxx = 0, syy = 0, sxy = 0;  // about (m.cx, m.cy), for precision
  // A pixel of the band, or one inside the edge out of the rows' runs below.
  auto add = [&](int x, int y) {
    const double dx = x - m.cx, dy = y - m.cy;
    const double rho = std::sqrt(dx * dx + dy * dy);
    const double theta = fast_atan2(dy, dx);
    const double rb = at(theta, filled);
    double w;
    if (rho < rb - kInner) {
      w = 1.0;  // inside: pupil, even under a glint
    } else if (rho < rb + kOuter) {
      const double v = g.raw(x, y);
      const double iris_level = at(theta, iris);
      if (v >= p.glint_level || v > iris_level + 25) {
        // A glint or its halo (brighter than the iris): it covers the pupil inside the edge.
        w = rho < rb ? 1.0 : 0.0;
      } else {
        w = std::clamp((iris_level - v) / (iris_level - pupil_level), 0.0, 1.0);
      }
    } else {
      return;
    }
    sx += w * dx;
    sy += w * dy;
    sxx += w * dx * dx;
    syy += w * dy * dy;
    sxy += w * dx * dy;
    sw += w;
  };
  // Row by row: the shape is convex (reject_dents), so along a row the pixels short of the band's
  // outer edge are one run, and those well inside (counted fully) one run within it. Each run's
  // ends found from the row before's (they move little), the inner run added up at once, the band
  // pixel by pixel.
  const int xc = std::clamp(static_cast<int>(std::lround(m.cx)), x0, x1);
  int guess_left = xc, guess_right = xc, guess_a = xc, guess_b = xc;
  for (int y = y0; y <= y1; ++y) {
    if (outside(xc, y) >= kOuter) continue;  // the row misses the shape
    // The last pixel from `from` toward `to` short of `limit` (`from` is), looked for from `guess`.
    auto last = [&](int guess, int from, int to, double limit) {
      const int step = to >= from ? 1 : -1;
      int x = step > 0 ? std::clamp(guess, from, to) : std::clamp(guess, to, from);
      if (outside(x, y) < limit) {
        while (x != to && outside(x + step, y) < limit) x += step;
        return x;
      }
      do x -= step; while (x != from && outside(x, y) >= limit);
      return x;
    };
    const int right = last(guess_right, xc, x1, kOuter), left = last(guess_left, xc, x0, kOuter);
    guess_right = right;
    guess_left = left;
    int a = xc, b = xc - 1;  // the run inside: none
    if (outside(xc, y) < -kInner) {
      a = last(guess_a, xc, left, -kInner);
      b = last(guess_b, xc, right, -kInner);
      guess_a = a;
      guess_b = b;
      // Its sums at once: n pixels, dx = u, u + 1, …
      const double cnt = b - a + 1, u = a - m.cx, dy = y - m.cy;
      const double s1 = cnt * u + cnt * (cnt - 1) / 2;
      const double s2 = cnt * u * u + u * cnt * (cnt - 1) + (cnt - 1) * cnt * (2 * cnt - 1) / 6;
      sw += cnt;
      sx += s1;
      sy += cnt * dy;
      sxx += s2;
      syy += cnt * dy * dy;
      sxy += dy * s1;
    }
    for (int x = left; x < a; ++x) add(x, y);
    for (int x = b + 1; x <= right; ++x) add(x, y);
  }
  if (sw < p.min_area()) return false;
  const double mx = sx / sw, my = sy / sw;
  out.cx = m.cx + mx;
  out.cy = m.cy + my;
  out.area = sw;
  // Each pixel a unit square: its own second moment, 1/12 along each axis, added.
  out.mu20 = sxx / sw - mx * mx + 1.0 / 12.0;
  out.mu02 = syy / sw - my * my + 1.0 / 12.0;
  out.mu11 = sxy / sw - mx * my;
  return true;
}

// The pupil is convex: an edge point more than this far inside the convex shape of the others
// (px, or this share of its radius when that's more) is where something over the pupil stopped the
// ray, a reflection too dim to be a glint (P4, a glint's faint halo), not the pupil's edge.
constexpr double kDentPx = 1.0;
// Where the rays start, the dark pixels' centroid: within the first pass's own radius of its center,
// this much more (and 4 px), so the whole pupil is in and little else.
constexpr double kStartReach = 1.35;
constexpr double kDentShare = 0.03;

// Marks unseen (NaN) the radii that dent the convex hull of the seen edge points (kDentPx). Nothing
// when fewer than three are seen, or when the center isn't inside their hull.
void reject_dents(double cx, double cy, float* radii, int n, double tolerance) {
  std::array<Point, kMaxRadialAngles> pts{};
  int k = 0;
  for (int i = 0; i < n; ++i) {
    if (std::isnan(radii[i])) continue;
    const double* u = ray_directions(n) + 2 * i;
    pts[static_cast<std::size_t>(k++)] = {radii[i] * u[0], radii[i] * u[1]};  // from the center
  }
  if (k < 3) return;
  // The hull (Andrew's monotone chain), counterclockwise in this frame.
  std::array<Point, kMaxRadialAngles> sorted = pts;
  std::sort(sorted.begin(), sorted.begin() + k,
            [](const Point& a, const Point& b) { return a.x < b.x || (a.x == b.x && a.y < b.y); });
  auto cross = [](const Point& o, const Point& a, const Point& b) {
    return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x);
  };
  std::array<Point, 2 * kMaxRadialAngles> hull{};
  int h = 0;
  for (int i = 0; i < k; ++i) {
    while (h >= 2 && cross(hull[static_cast<std::size_t>(h - 2)], hull[static_cast<std::size_t>(h - 1)], sorted[static_cast<std::size_t>(i)]) <= 0) --h;
    hull[static_cast<std::size_t>(h++)] = sorted[static_cast<std::size_t>(i)];
  }
  for (int i = k - 2, lower = h + 1; i >= 0; --i) {
    while (h >= lower && cross(hull[static_cast<std::size_t>(h - 2)], hull[static_cast<std::size_t>(h - 1)], sorted[static_cast<std::size_t>(i)]) <= 0) --h;
    hull[static_cast<std::size_t>(h++)] = sorted[static_cast<std::size_t>(i)];
  }
  --h;  // the last point is the first
  if (h < 3) return;
  // The center inside: on the left of every edge.
  for (int j = 0; j < h; ++j) {
    if (cross(hull[static_cast<std::size_t>(j)], hull[static_cast<std::size_t>((j + 1) % h)], Point{0, 0}) <= 0) return;
  }
  int from = 0;  // the hull's edge the last ray crossed: the rays go around as the hull does
  for (int i = 0; i < n; ++i) {
    if (std::isnan(radii[i])) continue;
    const double ux = ray_directions(n)[2 * i], uy = ray_directions(n)[2 * i + 1];
    // Where the ray meets the hull: the edge it crosses going out, looked for from the last one's.
    double reach = radii[i];
    for (int tried = 0; tried < h; ++tried) {
      const int j = (from + tried) % h;
      const Point& a = hull[static_cast<std::size_t>(j)];
      const Point& b = hull[static_cast<std::size_t>((j + 1) % h)];
      const double ex = b.x - a.x, ey = b.y - a.y;
      const double denom = ux * ey - uy * ex;
      if (std::abs(denom) < 1e-12) continue;
      const double along = (a.x * ey - a.y * ex) / denom;  // distance along the ray
      const double s = (a.x * uy - a.y * ux) / denom;      // where on the edge, 0 to 1
      if (along > 0 && s >= -1e-9 && s <= 1 + 1e-9) {
        reach = along;
        from = j;
        break;
      }
    }
    if (reach - radii[i] > tolerance * std::max(kDentPx, kDentShare * reach)) radii[i] = std::numeric_limits<float>::quiet_NaN();
  }
}

// The edges' levels, on the levels the rays read. A ray leaves the pupil where the levels cross the
// threshold, but that's where its edge is only when the iris past it is as bright as everywhere
// else: the edge is halfway between the pupil's level and the iris's past it, on each ray its own.
// Where the iris is darker the threshold is crossed late, or not at all; where it's brighter, early.
struct Ray {
  const Levels& g;
  const PupilParams& p;
  double cx, cy, ux, uy;

  // The level at r along the ray (false outside what can be read).
  bool level(double r, double& v) const { return sample_level(g, cx + r * ux, cy + r * uy, v); }
  // The level at r, and whether a glint is there (on the image as it is: smoothing dims a glint).
  bool level(double r, double& v, bool& glint) const {
    if (!level(r, v)) return false;
    double raw = v;
    if (g.smoothed && !sample_raw(g, cx + r * ux, cy + r * uy, raw)) return false;
    glint = raw >= p.glint_level;
    return true;
  }
  // The iris's level past an edge at r: the mean of the levels 2.5 to 4.5 px beyond it (as far as
  // the weighted area's band reaches), glints left out. NaN if none can be read.
  [[nodiscard]] double iris_past(double r) const {
    double sum = 0, v = 0;
    bool glint = false;
    int count = 0;
    for (double s = r + 2.5; s <= r + 4.5; s += 0.5) {
      if (level(s, v, glint) && !glint) sum += v, ++count;
    }
    return count > 0 ? sum / count : kNaN;
  }
  // Where the levels cross `half` going out, the crossing nearest r: back from r while they're at
  // least `half` (as far as `back`), else on while they're below it (as far as `ahead`). NaN if
  // there's none there, or a glint or the image's edge is in the way.
  [[nodiscard]] double crossing(double r, double half, double back, double ahead) const {
    constexpr double kStep = 0.5;
    double v = 0;
    bool glint = false;
    if (!level(r, v)) return kNaN;
    if (v >= half) {
      for (double s = r - kStep; s >= r - back && s > 0; s -= kStep) {
        double w = 0;
        if (!level(s, w, glint) || glint) return kNaN;
        if (w < half) return s + kStep * (half - w) / (v - w);  // v: the level a step out
        v = w;
      }
      return kNaN;
    }
    for (double s = r + kStep; s <= r + ahead; s += kStep) {
      double w = 0;
      if (!level(s, w, glint) || glint) return kNaN;
      if (w >= half) return s - kStep + kStep * (half - v) / (w - v);  // v: the level a step in
      v = w;
    }
    return kNaN;
  }
};

// The pupil's level on the levels the rays read: the mean of those darker than the threshold from a
// fifth to 0.7 of the way out each seen ray (as the weighted area measures it), every 2 px. NaN with
// too few.
double pupil_level(const Levels& g, double cx, double cy, const float* radii, int n, const PupilParams& p) {
  double sum = 0;
  int count = 0;
  for (int i = 0; i < n; ++i) {
    if (std::isnan(radii[i])) continue;
    const Ray ray{g, p, cx, cy, ray_directions(n)[2 * i], ray_directions(n)[2 * i + 1]};
    for (double r = 0.2 * radii[i]; r < 0.7 * radii[i]; r += 2.0) {
      double v = 0;
      if (ray.level(r, v) && v < p.threshold) sum += v, ++count;
    }
  }
  return count >= 10 ? sum / count : kNaN;
}

// Each seen ray's edge moved from where it crossed the threshold to where it crosses its own half
// level: back as far as half the radius (a ray into a darker iris may go far past the edge before
// it crosses the threshold), on as far as the iris's level is measured from. A ray with no half
// level there, or too little between the pupil and the iris, keeps the threshold's crossing.
void half_level_edges(const Levels& g, double cx, double cy, float* radii, int n, double pupil, const PupilParams& p) {
  for (int i = 0; i < n; ++i) {
    if (std::isnan(radii[i])) continue;
    const Ray ray{g, p, cx, cy, ray_directions(n)[2 * i], ray_directions(n)[2 * i + 1]};
    const double r = radii[i];
    const double iris = ray.iris_past(r);
    if (!(iris - pupil >= kMinContrast)) continue;
    const double edge = ray.crossing(r, 0.5 * (pupil + iris), 0.5 * r, 2.5);
    if (!std::isnan(edge)) radii[i] = static_cast<float>(edge);
  }
}

// A second look at each unseen ray, where its seen neighbors put the edge (within what
// reject_outlier_radii allows): a ray stopped on a spot inside the pupil too dim to be a glint, one
// stopped on noise just short of the edge, or one into an iris darker than the threshold, which
// crossed it far past the edge or never. Its edge there is the steepest rise that leaves the pupil
// (darker than the threshold just inside it) for a level at least halfway from the pupil's to the
// threshold, at its half level. Not where a glint or its halo is (the edge behind it is unseen), or
// where the image ends. Returns whether any ray was seen this way.
bool second_look(const Levels& g, double cx, double cy, float* radii, int n, double pupil, const PupilParams& p) {
  std::array<double, kMaxRadialAngles> expected{};
  if (fill_unseen(radii, n, expected.data()) < std::max(3, n / 2)) return false;
  const double least = std::max(kMinContrast, 0.5 * (p.threshold - pupil));
  constexpr double kStep = 0.5;
  bool found = false;
  for (int i = 0; i < n; ++i) {
    if (!std::isnan(radii[i])) continue;
    const Ray ray{g, p, cx, cy, ray_directions(n)[2 * i], ray_directions(n)[2 * i + 1]};
    const double re = expected[static_cast<std::size_t>(i)];
    const double tol = neighbor_tolerance(re, p.edge_tolerance);
    const double from = std::max(2.0 + kStep, re - tol), to = re + tol;
    // The levels from 2 px inside the window to the iris past it (for a radius up to about 1000 px).
    std::array<double, 512> lv{};
    const double start = from - 2.0;
    const int count = static_cast<int>((to + 4.5 - start) / kStep) + 1;
    if (count > static_cast<int>(lv.size())) continue;
    bool readable = true, glint = false;
    for (int k = 0; k < count && readable; ++k) {
      readable = ray.level(start + k * kStep, lv[static_cast<std::size_t>(k)], glint) && !glint;
    }
    if (!readable) continue;
    auto at = [&](double r) { return lv[static_cast<std::size_t>(round_int((r - start) / kStep))]; };
    double best = kNaN, steepest = 0;
    for (double r = from; r <= to; r += kStep) {
      const double rise = at(r + 1.0) - at(r - 1.0);
      if (rise <= steepest) continue;
      double sum = 0;
      for (double s = r + 2.5; s <= r + 4.5; s += kStep) sum += at(s);
      const double iris = sum / 5.0;
      const double half = 0.5 * (pupil + iris);
      if (at(r - 2.0) >= p.threshold || iris - pupil < least || at(r - 2.0) >= half) continue;
      const double edge = ray.crossing(r, half, 2.0, 2.5);
      if (std::isnan(edge) || glint_near(g, cx + edge * ray.ux, cy + edge * ray.uy, halo_reach(3.0, g.blur, p), p)) continue;
      best = edge;
      steepest = rise;
    }
    if (!std::isnan(best)) {
      radii[i] = static_cast<float>(best);
      found = true;
    }
  }
  return found;
}

// The radial shape from (m.cx, m.cy): the rays to where each leaves the pupil, their edges at their
// half levels, then what's far from the others and the dents; a second look at the rays that are
// unseen, and what's far and the dents again if any is seen then. `pupil`: the pupil's level, the
// frame's: measured on these rays if NaN.
void shape(const Levels& g, PupilMeasure& m, const PupilParams& p, double& pupil) {
  float* radii = m.radii.data();
  const int n = m.angles;
  radial_shape(g, m.cx, m.cy, p, n, radii);
  if (std::isnan(pupil)) pupil = pupil_level(g, m.cx, m.cy, radii, n, p);
  if (!std::isnan(pupil)) half_level_edges(g, m.cx, m.cy, radii, n, pupil, p);
  reject_outlier_radii(radii, n, p.edge_tolerance);
  reject_dents(m.cx, m.cy, radii, n, p.edge_tolerance);
  if (!std::isnan(pupil) && second_look(g, m.cx, m.cy, radii, n, pupil, p)) {
    reject_outlier_radii(radii, n, p.edge_tolerance);
    reject_dents(m.cx, m.cy, radii, n, p.edge_tolerance);
  }
}

// Where the edge isn't measured well enough for the weighted area (too few rays seen, the levels
// unclear): the polygon of the seen radii, the unseen ones across, its exact area, centroid and
// second moments (Green's theorem). False with fewer than three seen.
bool shape_area(const PupilMeasure& m, PupilMeasure& out) {
  std::array<Point, kMaxRadialAngles> v{};
  int k = 0;
  for (int i = 0; i < m.angles; ++i) {
    const float r = m.radii[static_cast<std::size_t>(i)];
    if (std::isnan(r)) continue;
    const double* u = ray_directions(m.angles) + 2 * i;
    v[static_cast<std::size_t>(k++)] = {r * u[0], r * u[1]};
  }
  if (k < 3) return false;
  double a2 = 0, sx = 0, sy = 0, sxx = 0, syy = 0, sxy = 0;
  for (int i = 0; i < k; ++i) {
    const Point& p0 = v[static_cast<std::size_t>(i)];
    const Point& p1 = v[static_cast<std::size_t>((i + 1) % k)];
    const double a = p0.x * p1.y - p1.x * p0.y;
    a2 += a;
    sx += (p0.x + p1.x) * a;
    sy += (p0.y + p1.y) * a;
    sxx += (p0.x * p0.x + p0.x * p1.x + p1.x * p1.x) * a;
    syy += (p0.y * p0.y + p0.y * p1.y + p1.y * p1.y) * a;
    sxy += (p0.x * p1.y + 2.0 * p0.x * p0.y + 2.0 * p1.x * p1.y + p1.x * p0.y) * a;
  }
  const double area = 0.5 * a2;
  if (!(area > 1.0)) return false;
  const double mx = sx / (6.0 * area), my = sy / (6.0 * area);
  out.cx = m.cx + mx;
  out.cy = m.cy + my;
  out.area = area;
  out.mu20 = sxx / (12.0 * area) - mx * mx;
  out.mu02 = syy / (12.0 * area) - my * my;
  out.mu11 = sxy / (24.0 * area) - mx * my;
  return true;
}

}  // namespace

Rect eye_region(const EyeImage& image) {
  const Rect& roi = image.frame->info().roi;
  return image.region.empty() ? roi : clip(image.region, roi);
}

namespace {

// The first pass's grid: a cell every `step` pixels, inside a border of bright cells so that no
// neighbor needs a bounds check. Its buffers are kept per thread, so a frame allocates nothing.
struct CoarseGrid {
  struct Run {
    int y, x0, x1;  // a row's run of bright cells
    int parent;     // joined runs: a tree, whose root holds the region's size and whether it reaches the edge
    int size;
    bool edge;
  };
  int w = 0;  // with the border
  int h = 0;
  std::vector<Run> runs;
  std::vector<int> depth;
  std::vector<std::uint8_t> dark;
  std::vector<std::uint8_t> mark;
  std::vector<int> stack;
  std::vector<float> column;  // with smoothing: one grid row after the vertical pass
  std::vector<float> level;  // the quick first pass's (approximate_pupil): the level at each cell, as `dark`, for its blobs' contrast; else empty
};


// The chamfer distance (3 per step along a row or column, 4 along a diagonal: within 8 % of the
// Euclidean distance) from each dark cell to the nearest bright one or the grid's edge, in two
// sweeps that touch only the dark cells. Returns the cell farthest from them all: the center of the
// widest dark disc.
int deepest_cell(const std::uint8_t* dk, std::vector<int>& d, int w, int h) {
  constexpr int kFar = 1 << 28;
  d.resize(static_cast<std::size_t>(w) * h);
  for (std::size_t c = 0; c < d.size(); ++c) d[c] = dk[c] ? kFar : 0;
  for (int y = 1; y < h - 1; ++y) {
    const std::uint8_t* m = dk + static_cast<std::ptrdiff_t>(y) * w;
    int* r = d.data() + static_cast<std::ptrdiff_t>(y) * w;
    const int* u = r - w;
    for (int x = 1; x < w - 1; ++x) {
      if (!m[x]) continue;
      const int along = std::min(r[x - 1], u[x]) + 3;
      const int diagonal = std::min(u[x - 1], u[x + 1]) + 4;
      r[x] = std::min(r[x], std::min(along, diagonal));
    }
  }
  int best = 0;
  int best_depth = 0;
  for (int y = h - 2; y >= 1; --y) {
    const std::uint8_t* m = dk + static_cast<std::ptrdiff_t>(y) * w;
    int* r = d.data() + static_cast<std::ptrdiff_t>(y) * w;
    const int* b = r + w;
    for (int x = w - 2; x >= 1; --x) {
      if (!m[x]) continue;
      const int along = std::min(r[x + 1], b[x]) + 3;
      const int diagonal = std::min(b[x - 1], b[x + 1]) + 4;
      r[x] = std::min(r[x], std::min(along, diagonal));
      if (r[x] >= best_depth) best_depth = r[x], best = y * w + x;  // ties: the first in reading order
    }
  }
  return best;
}

// Bright spots inside the pupil, its reflections (P1, P4), count as dark before the erosion, which
// would otherwise cut the pupil apart around them: each bright region (4-connected) that is enclosed
// by dark cells (doesn't reach the grid's edge) and has at most `largest` cells. Found from the
// bright runs of each row, joined with the runs they touch in the row above.
void fill_reflections(CoarseGrid& g, int largest) {
  const int w = g.w;
  const int h = g.h;
  std::uint8_t* dk = g.dark.data();
  auto& runs = g.runs;
  runs.clear();
  g.stack.assign(static_cast<std::size_t>(h) + 1, 0);  // where each row's runs start
  auto root = [&](int i) {
    while (runs[static_cast<std::size_t>(i)].parent != i) {
      auto& r = runs[static_cast<std::size_t>(i)];
      r.parent = runs[static_cast<std::size_t>(r.parent)].parent;
      i = r.parent;
    }
    return i;
  };
  for (int y = 0; y < h; ++y) {
    g.stack[static_cast<std::size_t>(y)] = static_cast<int>(runs.size());
    const std::uint8_t* d = dk + static_cast<std::ptrdiff_t>(y) * w;
    for (int x = 0; x < w;) {
      if (d[x]) {
        ++x;
        continue;
      }
      const int x0 = x;
      while (x < w && !d[x]) ++x;
      const int id = static_cast<int>(runs.size());
      runs.push_back({y, x0, x - 1, id, x - x0, y == 0 || y == h - 1 || x0 == 0 || x == w});
    }
    if (y == 0) continue;
    // Join with the runs of the row above that share a column.
    int a = g.stack[static_cast<std::size_t>(y - 1)];
    const int a_end = g.stack[static_cast<std::size_t>(y)];
    for (int b = a_end; b < static_cast<int>(runs.size()); ++b) {
      while (a < a_end && runs[static_cast<std::size_t>(a)].x1 < runs[static_cast<std::size_t>(b)].x0) ++a;
      for (int k = a; k < a_end && runs[static_cast<std::size_t>(k)].x0 <= runs[static_cast<std::size_t>(b)].x1; ++k) {
        int ra = root(k);
        int rb = root(b);
        if (ra == rb) continue;
        if (runs[static_cast<std::size_t>(ra)].size < runs[static_cast<std::size_t>(rb)].size) std::swap(ra, rb);
        auto& big = runs[static_cast<std::size_t>(ra)];
        auto& small = runs[static_cast<std::size_t>(rb)];
        small.parent = ra;
        big.size += small.size;
        big.edge = big.edge || small.edge;
      }
    }
  }
  for (int i = 0; i < static_cast<int>(runs.size()); ++i) {
    const auto& r = runs[static_cast<std::size_t>(i)];
    const auto& top = runs[static_cast<std::size_t>(root(i))];
    if (!top.edge && top.size <= largest) {
      std::fill(dk + static_cast<std::ptrdiff_t>(r.y) * w + r.x0, dk + static_cast<std::ptrdiff_t>(r.y) * w + r.x1 + 1, 1);
    }
  }
}

// What the first pass knows of its blob besides its center and area: what the level finder and the quick first pass judge a blob by.
struct BlobShape {
  double reach = 0;          // px: the radius of the widest dark disc in it
  double elongation = 1;     // its second moments' major axis over their minor: 1 a disc, 1.9 half a disc, a band far more
  double contrast = kNaN;    // gray levels: how much darker it is than the ring around it, all around (the quick first pass's, of a blob like a pupil)
  double ratio = kNaN;       // the ring's mean level over the blob's: how many times brighter than it the surround is (the quick first pass's, of a blob like a pupil)
  bool at_edge = false;      // it reaches the region's edge: the pupil may go on outside it
};

// The grid for a region of gw × gh cells, none dark yet. Kept per thread, so a frame allocates nothing.
CoarseGrid& coarse_grid(int gw, int gh) {
  thread_local CoarseGrid grid;
  grid.w = gw + 2;
  grid.h = gh + 2;
  const auto cells = static_cast<std::size_t>(grid.w) * static_cast<std::size_t>(grid.h);
  grid.dark.assign(cells, 0);
  grid.mark.resize(cells);
  grid.level.clear();
  return grid;
}

// The picture's levels at the grid's points, each given to put(j, i, level): grid row j, column i; an integer from the pixels as they
// are, a float from the smoothed image (a binomial kernel of radius `blur`: what Smoothed gives at those points, from the vertical pass
// across the region for each row the grid reads, then the horizontal pass at its columns; beyond the region its edge repeats).
template <class Put>
void sample_grid(const EyeImage& image, const Rect& region, int step, int blur, CoarseGrid& g, Put&& put) {
  const int gw = g.w - 2;
  const int gh = g.h - 2;
  const Rect& roi = image.frame->info().roi;
  if (blur == 0) {
    for (int j = 0; j < gh; ++j) {
      const std::uint8_t* pixels = image.frame->row(region.y + j * step - roi.y) + (region.x - roi.x);
      for (int i = 0; i < gw; ++i) put(j, i, pixels[i * step]);
    }
    return;
  }
  const auto k = binomial_kernel(blur);
  const int taps = 2 * blur + 1;
  const int rw = region.width;
  g.column.resize(static_cast<std::size_t>(rw));
  float* col = g.column.data();
  for (int j = 0; j < gh; ++j) {
    const int y = region.y + j * step;
    std::fill_n(col, rw, 0.0f);
    for (int t = 0; t < taps; ++t) {
      const int sy = std::clamp(y - blur + t, region.y, region.y + region.height - 1);
      const std::uint8_t* src = image.frame->row(sy - roi.y) + (region.x - roi.x);
      const float kt = k[static_cast<std::size_t>(t)];
      for (int x = 0; x < rw; ++x) col[x] += kt * static_cast<float>(src[x]);
    }
    for (int i = 0; i < gw; ++i) {
      float v = 0;
      for (int t = 0; t < taps; ++t) {
        v += k[static_cast<std::size_t>(t)] * col[std::clamp(i * step - blur + t, 0, rw - 1)];
      }
      put(j, i, v);
    }
  }
}

// What the quick first pass takes for a pupil among the blobs at the threshold. Shares of the picture's width and a ratio, never the rig's
// millimetres or the eye model's iris (D583): the pass runs from the first frame, before a scale or an iris is known.
constexpr double kPassNarrowest = 0.03;  // the narrowest pupil, its diameter over the picture's width: 2 mm in a picture of the whole eye, brow to cheek (about 65 mm)
constexpr double kPassWidest = 0.5;      // the widest: half the picture's width, as find_pupil's
constexpr double kPassLongest = 3.0;     // its moments' major axis over their minor, at most (ElSe's limit, Fuhl 2016): a disc is 1, half a disc under a lid 1.9
constexpr double kPassDarker = 1.3;      // the ring's mean level over the blob's, at least (find_pupil's kFindRange: a pupil is more than 1.3 times darker than the iris): shade and a lash's shadow are not

// The smallest pupil is for a blob that is not round; a round one may be smaller (D618). Both are mine, not measured: the first from the pupil
// of the EyeLink 3 example (a blob 18 to 20 px across, elongation 1.0 to 1.4, 1.14 at the median) under a limit of 22 px, the second from the
// closing eyes of the sample videos (blobs 19 px across, elongation 1.4 to 1.5): a disc is half as wide as the smallest pupil at the least, and
// the blob needs all of it by an elongation of kPassRoundEnough, in between by the elongation, linearly.
constexpr double kPassRoundShare = 0.5;    // how small a perfectly round blob may be, over the smallest pupil
constexpr double kPassRoundEnough = 1.4;   // the elongation from which a blob needs the smallest pupil whole

// The smallest radius (px) a blob of this elongation (its moments' major axis over its minor) may have: the smallest pupil, `p.min_radius`, for
// a blob at least kPassRoundEnough long, `p.round_share` of it for a disc.
double smallest_radius(const PupilParams& p, double elongation) {
  const double t = std::clamp((elongation - 1.0) / (kPassRoundEnough - 1.0), 0.0, 1.0);
  return p.min_radius * (p.round_share + (1.0 - p.round_share) * t);
}

// Whether a blob of this diameter (px) and elongation is a pupil's size and shape, in a picture `width` px wide, the widest pupil `p.widest`
// where a scale says (D606), the smallest as `smallest_radius` says for its shape (D618; `min_radius` holds the picture's 3 % share where that
// is more). (And it survived the erosion, which blob_from_seed knows: a speck under three cells across, of mascara or a lash's tip, is no
// pupil.)
bool pupil_like(double diameter, double elongation, int width, const PupilParams& p) {
  const double widest = std::isfinite(p.widest) ? std::min(kPassWidest * width, p.widest) : kPassWidest * width;
  return diameter >= 2.0 * smallest_radius(p, elongation) && diameter <= widest && elongation <= kPassLongest;
}

// The first pass's blob around cell `seed` of the dark cells of `g` (their distances to a bright cell in g.depth, g.mark clear there), found at
// `region`'s `step`: the cells of the dark region that are not near its edge, 8-connected from the seed, after one erosion, grown back.
// NoPupil if it is smaller than the smallest pupil.
PupilMeasure blob_from_seed(CoarseGrid& g, int seed, const Rect& region, int step, const PupilParams& p, BlobShape* shape) {
  PupilMeasure m;
  const int w = g.w;
  const std::uint8_t* dk = g.dark.data();

  // Its blob after one erosion, 8-connected: the cells whose eight neighbors are dark too (their
  // distance to a bright cell is at least two steps), so anything under three cells thick goes. If
  // the pupil is too small to survive the erosion, its blob as it is.
  const int n8[8] = {-w - 1, -w, -w + 1, -1, 1, w - 1, w, w + 1};
  const int* depth = g.depth.data();
  const int core = depth[seed] > 4 ? 4 : 0;  // 3 and 4: a bright neighbor along a row or a diagonal
  std::uint8_t* blob = g.mark.data();
  int x0 = seed % w, x1 = x0, y0 = seed / w, y1 = y0;
  g.stack.resize(static_cast<std::size_t>(g.w) * static_cast<std::size_t>(g.h));  // each cell goes on it at most once
  int* stack = g.stack.data();
  int top = 0;
  stack[top++] = seed;
  blob[seed] = 1;
  while (top > 0) {
    const int c = stack[--top];
    const int cy = c / w;
    const int cx = c - cy * w;
    x0 = std::min(x0, cx);
    x1 = std::max(x1, cx);
    y0 = std::min(y0, cy);
    y1 = std::max(y1, cy);
    for (const int o : n8) {
      const int k = c + o;
      if (!blob[k] && depth[k] > core) {
        blob[k] = 1;
        stack[top++] = k;
      }
    }
  }

  // Grown back: the dark cells within one cell of the blob. Its moments; with the levels kept, the mean level of its cells darker than
  // the threshold (not the reflections filled in), and its cells marked in a box two cells wider than it on each side, for its ring.
  const bool levels = shape != nullptr && !g.level.empty();
  const int bx0 = std::max(1, x0 - 3), bx1 = std::min(w - 2, x1 + 3), by0 = std::max(1, y0 - 3), by1 = std::min(g.h - 2, y1 + 3);
  const int bw = bx1 - bx0 + 1, bh = by1 - by0 + 1;
  thread_local std::vector<std::uint8_t> grown, widened;
  if (levels) grown.assign(static_cast<std::size_t>(bw) * bh, 0);
  double sx = 0, sy = 0, sxx = 0, syy = 0, sxy = 0;
  double n = 0;
  double below = 0, below_n = 0;
  for (int y = std::max(1, y0 - 1); y <= std::min(g.h - 2, y1 + 1); ++y) {
    for (int x = std::max(1, x0 - 1); x <= std::min(w - 2, x1 + 1); ++x) {
      const int c = y * w + x;
      if (!dk[c]) continue;
      bool in = blob[c] == 1;
      for (int k = 0; k < 8 && !in; ++k) in = blob[c + n8[k]] == 1;
      if (!in) continue;
      sx += x, sy += y, n += 1;
      sxx += static_cast<double>(x) * x, syy += static_cast<double>(y) * y, sxy += static_cast<double>(x) * y;
      if (levels) {
        grown[static_cast<std::size_t>((y - by0) * bw + (x - bx0))] = 1;
        if (const double v = g.level[static_cast<std::size_t>(c)]; v < p.threshold) below += v, below_n += 1;
      }
    }
  }
  const double area = n * step * step;
  // The moments' axes: each cell a unit square, so a twelfth more along each.
  const double mx = sx / n, my = sy / n;
  const double vx = sxx / n - mx * mx + 1.0 / 12, vy = syy / n - my * my + 1.0 / 12, vxy = sxy / n - mx * my;
  const double mean = 0.5 * (vx + vy), spread = std::sqrt(0.25 * (vx - vy) * (vx - vy) + vxy * vxy);
  const double elongation = std::sqrt((mean + spread) / (mean - spread));
  // The smallest pupil by the blob's shape (D618): a round one may be smaller than one that is not.
  const double smallest = smallest_radius(p, elongation);
  if (area < kPi * smallest * smallest) {
    m.status = Status::NoPupil;
    return m;
  }
  if (shape) {
    // The distance is in thirds of a cell to the nearest bright cell's center: the dark disc reaches half a cell short of it. The eroded
    // blob keeps a cell from the border, so the grown one reaches the first or last cell of a row or column from the second.
    shape->reach = (depth[seed] / 3.0 - 0.5) * step;
    shape->at_edge = x0 <= 2 || y0 <= 2 || x1 >= w - 3 || y1 >= g.h - 3;
    shape->elongation = elongation;
    // The contrast, of a blob the quick first pass could take for a pupil. Its ring: the cells within two of it (a square of five around
    // each of its cells: along the rows, then the columns) that are not in it. The ring's mean level less the mean of its cells darker
    // than the threshold, times the share of the ring that is not dark: a pupil is darker than the iris all around it, a clump of lashes
    // or the tip of a brow only where it ends on the skin (PuRe's test, Santini 2018: the share of the outline darker inside than out).
    if (levels && below_n > 0 && core > 0 && pupil_like(2.0 * std::sqrt(area / kPi), shape->elongation, region.width, p)) {
      widened.assign(grown.size(), 0);
      for (int y = 0; y < bh; ++y) {
        const std::uint8_t* row = grown.data() + static_cast<std::ptrdiff_t>(y) * bw;
        std::uint8_t* out = widened.data() + static_cast<std::ptrdiff_t>(y) * bw;
        for (int x = 0; x < bw; ++x) {
          if (row[x]) std::fill(out + std::max(0, x - 2), out + std::min(bw, x + 3), std::uint8_t{1});
        }
      }
      double ring = 0, ring_n = 0, light = 0;
      for (int y = 0; y < bh; ++y) {
        const int k0 = std::max(0, y - 2), k1 = std::min(bh - 1, y + 2);
        for (int x = 0; x < bw; ++x) {
          if (grown[static_cast<std::size_t>(y * bw + x)]) continue;
          bool by_it = false;
          for (int k = k0; k <= k1 && !by_it; ++k) by_it = widened[static_cast<std::size_t>(k * bw + x)] == 1;
          if (!by_it) continue;
          const double v = g.level[static_cast<std::size_t>((by0 + y) * w + bx0 + x)];
          ring += v;
          ring_n += 1;
          if (v >= p.threshold) light += 1;
        }
      }
      if (ring_n > 0) {
        shape->contrast = (ring / ring_n - below / below_n) * (light / ring_n);
        shape->ratio = (ring / ring_n) / (below / below_n);
      }
    }
  }
  // From the grid (with its border) to full-sensor coordinates.
  m.cx = region.x + (sx / n - 1) * step;
  m.cy = region.y + (sy / n - 1) * step;
  m.area = area;
  m.diameter = 2.0 * std::sqrt(area / kPi);
  m.status = Status::Good;
  m.quality = 1.0;
  return m;
}

// A blob of the first pass with its shape.
struct Blob {
  PupilMeasure m;
  BlobShape shape;
};

// The blob of every dark region (8-connected) of `g` that could hold a pupil, not only the one with the widest disc: each around its own
// widest disc. For the level finder, where a shaded corner darker than the pupil has the widest disc at some levels, and the quick first pass.
void blobs_in_grid(CoarseGrid& g, const Rect& region, int step, const PupilParams& p, std::vector<Blob>& out) {
  out.clear();
  const int longest = std::max(1, kReflection / step);
  fill_reflections(g, longest * longest);
  deepest_cell(g.dark.data(), g.depth, g.w, g.h);  // the distances, for every region
  std::fill(g.mark.begin(), g.mark.end(), 0);      // each region's blob is its own: none touches another's
  const int w = g.w;
  const int cells = g.w * g.h;
  thread_local std::vector<std::uint8_t> seen;
  seen.assign(static_cast<std::size_t>(cells), 0);
  g.stack.resize(static_cast<std::size_t>(cells));
  thread_local std::vector<int> region_cells;  // the cells of the region being walked (blob_from_seed uses g.stack)
  const int n8[8] = {-w - 1, -w, -w + 1, -1, 1, w - 1, w, w + 1};
  const double smallest = p.min_area() * p.round_share * p.round_share / (static_cast<double>(step) * step);  // cells: of a disc, the blob that may be the smallest
  for (int start = w + 1; start < cells - w - 1; ++start) {
    if (!g.dark[static_cast<std::size_t>(start)] || seen[static_cast<std::size_t>(start)]) continue;
    region_cells.clear();
    region_cells.push_back(start);
    seen[static_cast<std::size_t>(start)] = 1;
    int seed = start;
    for (std::size_t at = 0; at < region_cells.size(); ++at) {  // breadth first: region_cells is its own queue
      const int c = region_cells[at];
      if (g.depth[static_cast<std::size_t>(c)] > g.depth[static_cast<std::size_t>(seed)]) seed = c;
      for (const int o : n8) {
        const int k = c + o;
        if (g.dark[static_cast<std::size_t>(k)] && !seen[static_cast<std::size_t>(k)]) {
          seen[static_cast<std::size_t>(k)] = 1;
          region_cells.push_back(k);
        }
      }
    }
    if (static_cast<double>(region_cells.size()) < smallest) continue;  // too few cells for the smallest pupil
    Blob b;
    b.m = blob_from_seed(g, seed, region, step, p, &b.shape);
    if (b.m.good()) out.push_back(b);
  }
}

}  // namespace

PupilMeasure approximate_pupil(const EyeImage& image, const PupilParams& p) {
  // A blob detector on a coarse grid of the pixels darker than the threshold. Eyelashes, mascara and the lid's crease can be as dark as
  // the pupil, but thin: one erosion removes them and cuts them off the pupil, and growing each blob back by the cell the erosion took
  // gives its centroid and area. The pupil is, of the blobs a pupil's size and shape, the one most darker than what is around it, all
  // around: a dark disc on a lighter iris, as the literature's detectors choose it (Swirski 2012's centre-surround; ElSe, Fuhl 2016, and
  // PuRe, Santini 2018: inside darker than outside). Hair, a brow or a shadow in a wide picture can hold a wider dark disc than the pupil,
  // but they are wider than a pupil, longer, or not darker than everything around them; a clump of lashes is darker than the skin it ends
  // on, not than the lashes beside it. And a blob is a pupil only if that holds for real (D605): it is more than kPassDarker times darker
  // than its ring, which a patch of shade or a closed lid's lashes are not, and the picture shows its ring all around, not cut off by the
  // edge (a headset's dark rim, the lid's shadow at the side). When no blob is, there is no pupil: the frame says so (NoPupil), never a
  // fill-in with the widest dark disc.
  PupilMeasure m;
  const Rect region = eye_region(image);
  const int step = std::max(1, p.coarse_step);
  const int gw = (region.width + step - 1) / step;
  const int gh = (region.height + step - 1) / step;
  if (gw <= 0 || gh <= 0) {
    m.status = Status::NoPupil;
    return m;
  }
  CoarseGrid& g = coarse_grid(gw, gh);
  std::uint8_t* const dark = g.dark.data() + g.w + 1;  // the first cell, inside the border
  const int blur = std::clamp(p.blur, 0, kMaxBlur);
  const int threshold = static_cast<int>(std::ceil(p.threshold));  // gray levels are whole numbers
  g.level.assign(g.dark.size(), 0.0f);
  float* const levels = g.level.data() + g.w + 1;
  sample_grid(image, region, step, blur, g, [&](int j, int i, auto level) {
    if constexpr (std::is_integral_v<decltype(level)>) dark[j * g.w + i] = level < threshold;
    else dark[j * g.w + i] = level < p.threshold;
    levels[j * g.w + i] = static_cast<float>(level);
  });

  // The blobs at least as wide as the narrowest pupil (the rest are not walked); of those of a pupil's size and shape (the only ones
  // whose contrast is measured), the one most darker than its ring all around.
  PupilParams narrow = p;
  narrow.min_radius = std::max(p.min_radius, 0.5 * kPassNarrowest * region.width);
  narrow.round_share = kPassRoundShare;
  thread_local std::vector<Blob> found;
  blobs_in_grid(g, region, step, narrow, found);
  const Blob* best = nullptr;
  const bool placed = std::isfinite(p.reach) && std::isfinite(p.globe.x) && std::isfinite(p.globe.y);
  for (const Blob& b : found) {
    if (!(b.shape.contrast > 0) || b.shape.at_edge || b.shape.ratio < kPassDarker) continue;
    if (placed && std::hypot(b.m.cx - p.globe.x, b.m.cy - p.globe.y) > p.reach) continue;  // beyond where the pupil can be (D606)
    if (best == nullptr || b.shape.contrast > best->shape.contrast) best = &b;
  }
  if (best != nullptr) return best->m;
  m.status = Status::NoPupil;
  return m;
}

namespace {

// How find_pupil judges a pupil. Each is a ratio or a share, never a gray level: a gain, an exposure or a light moves every level of the
// picture, and these are about how the levels stand against each other.
constexpr int kFindLevels = 40;           // the levels tried, spaced evenly in their logarithm
constexpr double kFindUpTo = 0.6;         // the picture's share the highest level makes dark: a pupil is far darker than that
constexpr double kFindSameArea = 1.35;    // the blob's area over a range of levels, largest over smallest, to be the same blob
constexpr double kFindRange = 1.3;        // the levels' range it must hold over, highest over lowest: the pupil's edge sits between its level and the iris's
constexpr double kFindCompact = 2.5;      // area over that of the widest disc in it: 1 a disc, 2 a disc half under a lid, a band or a wedge far more
constexpr double kFindWidest = 0.5;       // the widest pupil, its diameter over the picture's width
constexpr double kFindNarrowest = 0.1;    // the narrowest, over the picture's width: a speck is no pupil
constexpr double kFindInside = kFindSameArea * kFindSameArea;  // the area of a blob around another, over that other's, at least: a different blob, not the same one at a nearby level

// A blob the first pass found at one level.
struct LevelBlob {
  int level = 0;
  double cx = kNaN, cy = kNaN, area = 0, radius = 0;  // radius: of a disc of its area
};

// A blob that holds over a range of levels, from the candidate at the first of them.
struct Plateau {
  const LevelBlob* first = nullptr;
  double largest = 0;           // its largest area over the range
  int from = 0, to = 0;         // the range, as indices of the levels tried
};

}  // namespace

PupilFound find_pupil(const EyeImage& image, const PupilParams& p) {
  PupilFound out;
  const Rect region = eye_region(image);
  const int step = std::max(1, p.coarse_step);
  const int gw = (region.width + step - 1) / step;
  const int gh = (region.height + step - 1) / step;
  if (gw <= 0 || gh <= 0) {
    out.why = "there is no picture to look at";
    return out;
  }
  CoarseGrid& g = coarse_grid(gw, gh);
  // The picture at the grid's points, whole levels, and how many cells are at each.
  thread_local std::vector<std::uint8_t> levels;
  levels.resize(static_cast<std::size_t>(gw) * static_cast<std::size_t>(gh));
  std::array<int, 256> at_level{};
  sample_grid(image, region, step, std::clamp(p.blur, 0, kMaxBlur), g, [&](int j, int i, auto level) {
    const auto v = static_cast<std::uint8_t>(std::clamp(static_cast<int>(level + 0.5f), 0, 255));
    levels[static_cast<std::size_t>(j) * static_cast<std::size_t>(gw) + static_cast<std::size_t>(i)] = v;
    ++at_level[v];
  });

  // The levels to try, from the darkest there is to the one that makes `kFindUpTo` of the picture dark.
  const int cells = gw * gh;
  int lowest = 0;
  while (at_level[static_cast<std::size_t>(lowest)] == 0) ++lowest;
  int highest = lowest;
  for (int below = at_level[static_cast<std::size_t>(lowest)]; below < kFindUpTo * cells && highest < 255;) {
    below += at_level[static_cast<std::size_t>(++highest)];
  }
  const double from = lowest + 1.0;  // a cell is dark when darker than the level
  const double to = highest + 1.0;
  if (!(to > from)) {
    out.why = "the picture has no contrast: it is all about one gray";
    return out;
  }
  std::vector<int> tried;
  for (int k = 0; k < kFindLevels; ++k) {
    const int level = static_cast<int>(std::lround(from * std::pow(to / from, k / (kFindLevels - 1.0))));
    if (tried.empty() || level != tried.back()) tried.push_back(level);
  }

  // The first pass's blobs at each: the dark cells are those darker than the level. Those that are no larger than the largest pupil and
  // compact are the candidates (a lash or a lid's crease is no disc; the iris, the skin and a shadow are larger).
  std::uint8_t* const dark = g.dark.data() + g.w + 1;  // the first cell, inside the border
  auto first_pass = [&](int level) {
    for (int j = 0; j < gh; ++j) {
      for (int i = 0; i < gw; ++i) dark[j * g.w + i] = levels[static_cast<std::size_t>(j) * static_cast<std::size_t>(gw) + static_cast<std::size_t>(i)] < level;
    }
  };
  // The sizes are shares of the picture's width, never the rig's millimetres: the first time a system is used it has no scale and no iris size
  // yet (Center eyes comes first, then the iris is estimated, then the eyes are calibrated), and a wrong one would turn the pupil away.
  const double largest = 0.5 * kFindWidest * region.width;  // radii
  PupilParams narrow = p;
  narrow.min_radius = 0.5 * kFindNarrowest * region.width;  // the first pass drops every blob smaller than that
  thread_local std::vector<Blob> found;
  std::vector<std::vector<LevelBlob>> candidates;  // by level
  bool any_found = false, any_small_enough = false, any_plausible = false;
  for (const int level : tried) {
    first_pass(level);
    blobs_in_grid(g, region, step, narrow, found);
    std::vector<LevelBlob>& here = candidates.emplace_back();
    for (const Blob& b : found) {
      any_found = true;
      const double radius = 0.5 * b.m.diameter;
      if (radius > largest) continue;
      any_small_enough = true;
      if (b.m.area > kFindCompact * kPi * b.shape.reach * b.shape.reach) continue;
      any_plausible = true;
      here.push_back({level, b.m.cx, b.m.cy, b.m.area, radius});
    }
  }

  // The plateaus: the candidates that hold over a range of levels, their edge sitting between their own level and the next one's, so the blob
  // does not change while the level crosses that. (A lash, a lid's crease and a shadow are no disc; the iris and the skin are larger than a
  // pupil can be, unless a lid covers most of them.)
  const int n = static_cast<int>(candidates.size());
  std::vector<Plateau> plateaus;
  for (int a = 0; a < n; ++a) {
    for (const LevelBlob& first : candidates[static_cast<std::size_t>(a)]) {
      double least = first.area, most = first.area;
      int last = a;
      for (int b = a + 1; b < n; ++b) {
        const LevelBlob* next = nullptr;  // the candidate here at the same place, the nearest
        double nearest = 0.5 * first.radius;
        for (const LevelBlob& c : candidates[static_cast<std::size_t>(b)]) {
          if (const double d = std::hypot(c.cx - first.cx, c.cy - first.cy); d <= nearest) nearest = d, next = &c;
        }
        if (next == nullptr || std::max(most, next->area) > kFindSameArea * std::min(least, next->area)) break;
        least = std::min(least, next->area);
        most = std::max(most, next->area);
        last = b;
      }
      if (tried[static_cast<std::size_t>(last)] >= kFindRange * first.level) plateaus.push_back({&first, most, a, last});
    }
  }
  // The pupil is the largest of them that holds no other: a plateau around one is the iris, or a lid's half of it, and the pupil is the
  // darker blob inside. (A clump of mascara is darker than the pupil and smaller; it is not in it.)
  const Plateau* best = nullptr;
  for (const Plateau& outer : plateaus) {
    bool holds_one = false;
    for (const Plateau& inner : plateaus) {
      holds_one = holds_one || (outer.largest > kFindInside * inner.largest &&
                                std::hypot(inner.first->cx - outer.first->cx, inner.first->cy - outer.first->cy) < outer.first->radius);
    }
    if (!holds_one && (best == nullptr || outer.largest > best->largest)) best = &outer;
  }
  if (best != nullptr) {
    out.level_low = tried[static_cast<std::size_t>(best->from)];
    out.level_high = tried[static_cast<std::size_t>(best->to)];
    out.level = std::round(std::sqrt(out.level_low * out.level_high));
    // The blob at the middle of the range: the one there nearest the candidate's place.
    first_pass(static_cast<int>(out.level));
    blobs_in_grid(g, region, step, narrow, found);
    const Blob* at = nullptr;
    double nearest = std::numeric_limits<double>::infinity();
    for (const Blob& c : found) {
      if (const double d = std::hypot(c.m.cx - best->first->cx, c.m.cy - best->first->cy); d < nearest) nearest = d, at = &c;
    }
    if (at != nullptr) {
      out.measure = at->m;
      out.at_edge = at->shape.at_edge;
      return out;
    }
  }
  out.level = out.level_low = out.level_high = kNaN;
  out.measure.status = Status::NoPupil;
  if (!any_found) {
    out.why = "nothing dark is as wide as a tenth of the picture, the narrowest a pupil is taken to be";
  } else if (!any_small_enough) {
    out.why = "what is dark is wider than half the picture, wider than a pupil is taken to be";
  } else if (!any_plausible) {
    out.why = "what is dark is not round: lashes, a lid's crease or a shadow, not a pupil";
  } else {
    out.why = "a dark round shape appears but changes with the level: no pupil's edge";
  }
  return out;
}

PupilMeasure refine_pupil(const EyeImage& image, const PupilMeasure& approx, const PupilParams& p) {
  PupilMeasure m;
  if (!approx.good()) {
    m.status = approx.status;
    return m;
  }
  const Rect region = eye_region(image);
  if (!region.contains(static_cast<int>(approx.cx), static_cast<int>(approx.cy))) {
    m.status = Status::OutOfRoi;
    return m;
  }

  // With smoothing, the levels come from the image smoothed as far as the largest pupil reaches, and
  // a margin around it: the rays look past the edge for glints. A ray leaving what was smoothed is
  // unseen, as one leaving the image.
  thread_local Smoothed smoothed;
  Levels g{image, region};
  if (p.blur > 0) {
    constexpr int kMargin = 16;  // px
    g.blur = std::min(p.blur, kMaxBlur);
    const int half = static_cast<int>(std::ceil(p.max_radius)) + kMargin + g.blur;
    smoothed.compute(image,
                     Rect{static_cast<int>(approx.cx) - half, static_cast<int>(approx.cy) - half, 2 * half + 1, 2 * half + 1},
                     g.blur);
    g.smoothed = &smoothed;
  }

  m.angles = std::clamp(p.angles, 3, kMaxRadialAngles);
  m.cx = approx.cx;
  m.cy = approx.cy;
  m.diameter = approx.diameter;
  // Where the rays start: inside what's seen of the pupil (the first pass's center may be where the
  // whole pupil's is, under a lid). The centroid of the pixels darker than the threshold within the
  // first pass's own size of its center, a bit more (kStartReach). Also what's measured when too
  // little of the edge is seen.
  struct {
    double cx = kNaN, cy = kNaN, area = 0;
  } dark;
  {
    const double first = approx.diameter > 0 ? 0.5 * approx.diameter : p.max_radius;
    const double reach = std::min(p.max_radius, kStartReach * first + 4.0);
    const int half = static_cast<int>(std::ceil(reach)) + 2;
    const Rect window = clip(Rect{static_cast<int>(approx.cx) - half, static_cast<int>(approx.cy) - half, 2 * half + 1,
                                  2 * half + 1}, g.bounds());
    double sx = 0, sy = 0, sw = 0;
    if (g.smoothed) {
      for (int y = window.y; y < window.y + window.height; ++y) {
        for (int x = window.x; x < window.x + window.width; ++x) {
          if (g.at(x, y) < p.threshold) sx += x, sy += y, sw += 1;
        }
      }
    } else {
      // The image as it is: each gray level's weight (1: darker than the threshold) once, the rows
      // read straight, without a branch per pixel.
      std::array<float, 256> table{};
      for (int v = 0; v < 256; ++v) table[static_cast<std::size_t>(v)] = v < p.threshold ? 1.0f : 0.0f;
      const Rect& roi = image.frame->info().roi;
      for (int y = window.y; y < window.y + window.height; ++y) {
        const std::uint8_t* row = image.frame->row(y - roi.y) + (window.x - roi.x);
        double rw = 0, rx = 0;  // this row's count, and its x moment from the window's left
        for (int i = 0; i < window.width; ++i) {
          const float w = table[row[i]];
          rw += w;
          rx += w * i;
        }
        sx += rx + rw * window.x;
        sy += rw * y;
        sw += rw;
      }
    }
    if (sw >= p.min_area()) {
      m.cx = sx / sw;
      m.cy = sy / sw;
      dark = {sx / sw, sy / sw, sw};
    }
  }
  // From there, once: the rays to the edge (shape), and the area they enclose. The weighted area
  // (edge_weighted_centroid) removes the bias of a plain threshold, which erodes or dilates the edge;
  // where it can't be measured, the rays' polygon. The rays keep their origin (ox, oy): a second
  // area from the first's centroid, or the rays cast again from it, changed nothing measurable (D596).
  m.ox = m.cx;
  m.oy = m.cy;
  double pupil = kNaN;  // its level, found from the rays
  shape(g, m, p, pupil);
  PupilMeasure next = m;
  const bool found = edge_weighted_centroid(g, m, p, next) || shape_area(m, next);
  if (found) {
    m.cx = next.cx;
    m.cy = next.cy;
    m.area = next.area;
    m.mu20 = next.mu20;
    m.mu02 = next.mu02;
    m.mu11 = next.mu11;
    m.diameter = 2.0 * std::sqrt(m.area / kPi);
  }
  if (!found || !(m.area >= p.min_area())) {
    if (!(dark.area >= p.min_area())) {
      m.status = Status::NoPupil;
      return m;
    }
    // The edge not measured (too little of it seen): the dark pixels' centroid.
    m.cx = dark.cx;
    m.cy = dark.cy;
    m.area = dark.area;
    m.diameter = 2.0 * std::sqrt(m.area / kPi);
    m.mu20 = m.mu02 = m.area / (4.0 * kPi);  // a disc as large
    m.mu11 = 0.0;
  }
  int valid = 0;
  for (int i = 0; i < m.angles; ++i) valid += std::isnan(m.radii[static_cast<std::size_t>(i)]) ? 0 : 1;
  m.quality = static_cast<double>(valid) / m.angles;
  m.status = Status::Good;
  return m;
}

Ellipse moment_ellipse(double cx, double cy, double mu20, double mu02, double mu11) {
  const double mean = 0.5 * (mu20 + mu02);
  const double spread = std::sqrt(0.25 * (mu20 - mu02) * (mu20 - mu02) + mu11 * mu11);
  Ellipse e;
  e.center = {cx, cy};
  e.major = 4.0 * std::sqrt(std::max(0.0, mean + spread));
  e.minor = 4.0 * std::sqrt(std::max(0.0, mean - spread));
  e.angle = 0.5 * std::atan2(2.0 * mu11, mu20 - mu02) * kDegPerRad;
  return e;
}

namespace {

/// How far off the pixel size at the eye may be, either way, for the pupil's sizes: a camera's distance or lens typed roughly, or the eye nearer
/// or farther than where it was measured, with no chinrest (1.6 to 1.8 times on the recording of D594). The smallest pupil is this many times smaller than the subject's kind of eye's, and the
/// rays look this many times as far as the iris (D595).
constexpr double kScaleOff = 2.0;

/// How many of its widths the scale and the eye's place are allowed to be off, once they were measured or declared (D606): the population's spread of
/// the iris's width is how well the iris tells the scale, the rig's head tolerance is how far the eye may be from where it was put; three of either
/// leave one eye in a thousand outside.
constexpr double kCover = 3.0;

/// What a view's scale and the globe's place say about the first pass's pupil (D606). NaN, or 1 px for the smallest: nothing said.
struct PupilLimits {
  double smallest = 1.0;    ///< px, a radius: no smaller pupil is taken.
  double widest = kNaN;     ///< px, a diameter: no wider.
  Point globe{kNaN, kNaN};  ///< px: where the globe's center shows ...
  double reach = kNaN;      ///< ... and how far from it the pupil's center may be, px.
};

/// What a view's scale says of the pupil (px), and with a calibrated globe, where it is. The sizes in mm are the subject's kind of eye's (`pupil_min`,
/// `pupil_max`, D266, the real pupil) as the cornea shows them (`cornea_magnification`), by the pixel size at the eye. By how well the scale and the globe
/// are known (D606; D595 for the smallest):
///  - the view's camera not known (the default camera a rig starts with, which nobody typed in or measured): no scale, 1 px and no widest, "never a guess";
///  - the camera typed in or fitted to a board: the lens, not the distance the subject is at, and a typed number may be a default or an exact one: kScaleOff
///    off, either way (the smallest that much smaller, the widest that much wider);
///  - the scale measured at the eye (the camera known by the iris, or a calibrated eye model's: its iris as measured): off by the population's spread of the
///    iris's width, and by how far the rig lets the head go in depth (`rig.head_tolerance.x`; 0 holds it), kCover widths;
///  - a calibrated globe: where it shows, the pupil's center within the pupil's distance of it (the sphere the pupil turns on, in the eye model's own shape)
///    and kCover times how far the rig lets the eye be from where it was put (`rig.head_tolerance`: 10 mm by default, which does not narrow it).
/// The default eye, where the rig expects one, is a place to look, never a measure: it narrows nothing. Worked out again in mm only when the settings
/// change. It replaces `pipeline.pupil.min_radius` (D595).
class PupilSizes {
 public:
  /// The first pass's limits.
  PupilLimits first_pass(ViewContext& v, GlobeOf& globe_of, const GlobeInputs& head) {
    PupilLimits out;
    const GlobeInView* g = nullptr;
    const double mm_per_px = eye_scale(v, globe_of, head, g);
    const CameraKnown camera = camera_known(v);
    if (camera == CameraKnown::None) return out;
    refresh(v.settings);
    const bool calibrated = g->known && g->calibrated;
    double margin = kScaleOff;
    if (camera == CameraKnown::Iris || calibrated) {
      double spread = iris_spread_;
      if (depth_mm_ > 0 && g->camera_distance_mm > 0) spread = std::hypot(spread, depth_mm_ / g->camera_distance_mm);
      margin = 1.0 + kCover * spread;
    }
    if (const double px = px_at_eye(smallest_mm_ / margin, mm_per_px); std::isfinite(px)) out.smallest = std::max(1.0, px);
    out.widest = px_at_eye(widest_mm_ * margin, mm_per_px);
    if (Eye3D eye; calibrated && mm_per_px > 0 && std::isfinite(g->image.x) && std::isfinite(g->image.y) && globe_of.eye_now(eye)) {
      out.globe = g->image;
      out.reach = (eye.shape.pupil_distance_mm + kCover * place_mm_) / mm_per_px;
    }
    return out;
  }

  /// The smallest pupil (px, a radius) the pupil step after it takes, kScaleOff off, at `mm_per_px`.
  double smallest(const ViewContext& v, double mm_per_px) {
    if (camera_known(v) == CameraKnown::None) return 1.0;
    refresh(v.settings);
    const double px = px_at_eye(smallest_mm_ / kScaleOff, mm_per_px);
    return std::isfinite(px) ? std::max(1.0, px) : 1.0;
  }

 private:
  static CameraKnown camera_known(const ViewContext& v) {
    const auto& rig = v.settings.rig_ptr();
    return rig ? rig->camera(v.info.camera).calibration : CameraKnown::None;
  }
  void refresh(const SettingsSnapshot& s) {
    if (&s == settings_ && s.version() == version_) return;
    settings_ = &s;
    version_ = s.version();
    const EyePopulation kind = population_of(s);
    const double magnification = cornea_magnification(kind.shape());
    smallest_mm_ = 0.5 * magnification * kind.mm(kind.pupil_min);  // a radius
    widest_mm_ = magnification * kind.mm(kind.pupil_max);          // a diameter
    iris_spread_ = kind.iris_radius.mean > 0 ? kind.iris_radius.sd / kind.iris_radius.mean : 0.0;
    const HeadTolerance& t = s.rig().shared.head_tolerance;
    depth_mm_ = t.x;
    place_mm_ = std::sqrt(t.x * t.x + t.y * t.y + t.z * t.z);
  }

  const SettingsSnapshot* settings_ = nullptr;
  std::uint64_t version_ = 0;
  double smallest_mm_ = kNaN, widest_mm_ = kNaN, iris_spread_ = 0.0, depth_mm_ = 0.0, place_mm_ = 0.0;
};

/// Every setting of the pupil (centroid) step: the two its family shares (the threshold and the smoothing: declared from the
/// family's record, families.hpp), which the first pass reads too, and its own, under its address, so a pipeline without
/// this step doesn't show them.
void declare_pupil_settings(Declarations& d, PupilHandles& h) {
  Settings& s = d.settings();
  h.threshold = shared_eye_setting<double>(s, "pupil", "threshold");
  h.blur = shared_eye_setting<int>(s, "pupil", "blur");
  {
    ParamDesc e;
    e.path = d.prefix() + "edge_tolerance";
    e.label = "Pupil edge tolerance";
    e.type = ParamType::Double;
    e.default_value = 1.0;
    e.min = 0.25;
    e.max = 5.0;
    e.units = "×";
    e.help = "How readily a point on the pupil's edge is kept rather than discarded (a red dot) as something over "
             "the pupil: a point inside the outline the others make or far from its neighbors (a lash, a faint "
             "reflection), or one near a glint, taken for its halo. More keeps more: rough edges, and edges close to "
             "glints (a headset's ring of LEDs puts them all around the pupil); the zone around a glint shrinks as it "
             "grows (3 px plus the smoothing at 1, half that at 2). 1: as usual; less to be stricter.";
    h.edge_tolerance = s.declare_per_eye_param<double>(std::move(e));
  }
  h.angles = Param<int>{s.declare_int(d.prefix() + "angles", 32, 4, kMaxRadialAngles, "",
                                      "Number of angles of the radial shape.")};
  h.harmonics = Param<int>{s.declare_int(d.prefix() + "harmonics", 3, 1, kMaxShapeTerms, "",
                                         "Harmonics of the pupil's fitted shape after the center's: orders 2 up to this +1 "
                                         "(2: the ellipse, 3: an egg shape, 4: squarer). More follow the edge closer and "
                                         "ask more of it.")};
  // In mm at the eye (settings-in-mm): the 1.1 px it was (a precision of 0.8 px⁻²), at the scale the defaults were made at (kSizeDefaultsMmPerPx).
  h.harmonics_spread = Param<double>{s.declare_double(d.prefix() + "harmonics_spread", 0.05, 0.005, 5.0, "mm",
                                                      "How far from round the fitted shape is expected to be: the spread of the ellipse's amplitude "
                                                      "(order 2), in mm at the eye, as the globe in view scales it (the head's pose, the calibration's "
                                                      "and the slip's); an edge point is taken to be good to about 1 px. Less: pulled toward round "
                                                      "harder. Higher orders are allowed less, by harmonics_decay. The center and the size "
                                                      "are not pulled. Large: no pull. No scale at the eye: 1.1 px.")};
  h.harmonics_decay = Param<double>{s.declare_double(d.prefix() + "harmonics_decay", PupilShapePrior{}.exponent, 0.0, 12.0, "",
                                                     "How fast the spread each order is allowed falls with the order: the spread at order 2 "
                                                     "times (2 / order) to the power of half this. 4: it falls as 1 / order², the most a "
                                                     "convex curve allows; 0: every order the same.")};
  h.use_lids = Param<bool>{s.declare_bool(d.prefix() + "use_lids", false,
                                          "Read the eyelids' outline (the eyelids step's, from the frame before) and take the rays that stop on a "
                                          "lid for hidden: unseen for the pupil's shape, which the lid does not decide. Off: they count as the "
                                          "pupil's edge. Needs the eyelids step.")};
  h.lid_margin = Param<double>{s.declare_double(d.prefix() + "lid_margin", 0.1, 0.0, 2.0, "mm",
                                                "With the eyelids read: a ray whose end is this close to the lid's margin, in mm at the "
                                                "eye, or beyond it, is on the lid.")};
  h.glint_level = Param<double>{s.declare_double(d.prefix() + "glint_level", 230, 0, 256, "gray level",
                                                 "Pixels this bright are glints: the pupil edge behind them is unseen.")};
}

class PupilApproxStage : public Stage {
 public:
  void declare(Declarations& d) override {
    d.describe("Pupil, first pass", "A quick first look, so later steps know where to search",
               "A quick first look for the pupil, so the later steps know where to search.",
               "A blob detector on a coarse grid (its step setting) of the pixels darker than the pupil "
               "threshold, its reflections counted as dark, each blob after one erosion that cuts off what's thin "
               "(eyelashes, the lid's crease), grown back. Of the blobs a pupil's size and shape (3 % to half of the "
               "picture's width across, no smaller than the smallest pupil, which a round blob may undercut by up to half, "
               "the less round the less, and where a scale is known, no wider than the "
               "largest, no more than three times as long as "
               "wide, thick enough to survive the erosion), the one most darker than the ring "
               "around it, all around: the ring's mean level less the blob's, times the share of the ring that is not "
               "dark (hair, a brow, a shadow or a clump of lashes is not darker than all around it). A blob is taken "
               "only if its ring is more than 1.3 times as bright as it and the picture shows the ring all around, "
               "not cut off by the edge of the eye's region (a headset's dark rim, the shade of a closing lid or the "
               "lashes of a closed eye are not). When no blob is, there is no pupil: the step says so, with no "
               "fill-in. Its centroid and area. Where the camera is known (typed in, fitted to a board or by the iris), the "
               "pupil's sizes are the subject's kind of eye's (Settings, Eye model), as the cornea shows them, at the "
               "pixel size at the eye: no smaller than its smallest and no wider than its largest, the scale taken to be "
               "off by 2 where it was typed in or fitted to a board, and by three widths of the iris's spread and of "
               "the depth the rig allows where it was measured at the eye (the iris, or a calibrated eye model); with the "
               "camera not known, 1 px and the picture's shares. With a calibrated eye model, the pupil is within the "
               "pupil's distance of the globe's center, and three times how far the rig lets the eye be from where it "
               "was put (rig.head_tolerance). With "
               "pipeline.pupil.blur, the threshold reads the image smoothed.");
    // Only what it reads (UI-SPEC 5.3): the threshold and the smoothing, the pupil family's shared settings, which this step of
    // another family reads (PLUGINS-SPEC 25.4).
    threshold_ = shared_eye_setting<double>(d.settings(), "pupil", "threshold");
    blur_ = shared_eye_setting<int>(d.settings(), "pupil", "blur");
    step_ = Param<int>{d.settings().declare_int(d.prefix() + "step", 4, 1, 16, "px",
                                                "Grid step of the quick first search.")};
    (void)d.require<out::ImageEye>("The eye's image.");
    head_.declare(d, "The pixel size at the eye: the smallest pupil, the subject's kind of eye's, is in mm.");
    center_ = d.provide<out::PupilApproxCenter>("Rough center, for the stages after it.");
    size_ = d.provide<out::PupilApproxSize>("Rough size, for the glints' search radius.");
  }
  void process(ViewContext& v) override {
    PupilParams p;
    const int e = index(v.eye());
    p.threshold = v.settings.get(threshold_[e]);
    const PupilLimits limits = sizes_.first_pass(v, globe_of_, head_);
    p.min_radius = limits.smallest;
    p.widest = limits.widest;
    p.globe = limits.globe;
    p.reach = limits.reach;
    p.blur = v.settings.get(blur_[e]);
    p.coarse_step = v.settings.get(step_);
    const PupilMeasure m = approximate_pupil(v.image, p);
    v.set(center_, {.center = {m.cx, m.cy}}, m.status, m.quality);
    v.set(size_, {.area = m.area, .diameter = m.diameter}, m.status, m.quality);
  }

 private:
  EyeParam<double> threshold_;
  EyeParam<int> blur_;
  Param<int> step_;
  GlobeInputs head_;
  GlobeOf globe_of_;
  PupilSizes sizes_;
  Out<out::PupilApproxCenter> center_;
  Out<out::PupilApproxSize> size_;
};

// How far back the eyelids' outline may come from (ms): the last frame's, and a few more if it had none.
constexpr double kLidWindowMs = 100.0;

class PupilCentroidStage : public Stage {
 public:
  void declare(Declarations& d) override {
    d.describe("Pupil (centroid)", "The pupil's center, size, ellipse and outline",
               "Finds the pupil: its center, its size, its ellipse and its outline, with gaps where an eyelid or a "
               "reflection hides it. For infrared eye trackers, those that track the fourth Purkinje image (P4) included: reflections in "
               "the pupil or on its edge don't move it.",
               "From the first pass: the centroid of the pixels darker than the threshold within its size, a bit "
               "more; rays from there at N angles to where each leaves the pupil (crosses the threshold and stays across it, not a speckle of noise), out to "
               "twice the iris's radius at most (the subject's iris width over the pixel size: the eye model's, else "
               "the rig's, which may be off). Each ray's edge is then where its levels cross halfway between the pupil's and the iris's "
               "past it, on that ray: where the iris is darker on one side, its edge is still found, and the "
               "threshold only says what's pupil. A ray is unseen where a glint hides the edge (pixels brighter than "
               "glint_level, or their halo), where it leaves the image, where it's far from the others, or where it "
               "stops more than 1 px (3 % of the radius) inside the convex hull of the others' ends: the pupil is "
               "convex, so something over it stopped that ray (P4, a faint reflection; the convex hull is Ryan "
               "Ressmeyer's idea, OpenIrisDPI). An unseen ray gets a second look where its neighbors put the edge: "
               "the steepest rise there from the pupil to a level at least halfway to the threshold (a ray stopped "
               "on a dim spot inside the pupil, or into an iris darker than the threshold). Then the area inside "
               "that edge, the unseen rays across, every pixel a band's width inside it counted fully (under a "
               "glint too), and each pixel of the band weighted by its gray level between the pupil's and the "
               "iris's on its ray: its centroid, area and second moments (the ellipse). Once: the radial shape keeps "
               "its rays' origin, the dark pixels' centroid. With too little of the edge seen, the dark "
               "pixels' centroid. Smaller than the smallest pupil, none: the subject's kind of eye's (Settings, Eye "
               "model), as the cornea shows it, halved for a scale that is off; with the camera not known (typed in or "
               "measured), 1 px. With pipeline.pupil.blur, the threshold and the rays read the image smoothed "
               "(for grainy images); the band and the glints read it as it is.");
    declare_pupil_settings(d, h_);
    // Promised (D546): its ID, the stable outputs it gives, and that it will never require more than it does here.
    d.mark(Mark::Stable);
    (void)d.require<out::ImageEye>("The eye's image.");
    head_.declare(d, "The pixel size at the eye: the smallest pupil, the subject's kind of eye's, is in mm, and the eye model's, from the iris it "
                     "measured, gives how wide the largest is.");
    approx_ = d.can_use<out::PupilApproxCenter>("Where to start looking; without it, the stage makes its own first pass.");
    approx_size_ = d.can_use<out::PupilApproxSize>("How far from it to look first.");
    center_ = d.provide<out::PupilCenter>("Area centroid.");
    size_ = d.provide<out::PupilSize>("Area.");
    ellipse_ = d.provide<out::PupilEllipse>("The ellipse with the area's first and second moments.");
    contour_ = d.provide<out::PupilContour>("Radial shape from where its rays start (the dark pixels' centroid), NaN where unseen.");
    // The eyelids of the frame before (the eyelids step reads this frame's pupil, so this frame's are not there yet): the margin
    // moves slowly against a frame, a blink's closing in a few px.
    d.reads_past(kLidWindowMs, "The eyelids' outline of the frame before, to tell a ray that stopped on a lid from one on the pupil's edge.");
    lids_ = d.reads_from_past<out::EyelidsOutline>("The eyes' opening: where a lid hides the pupil's edge (its use_lids setting).");
    shape_ = d.provide<out::PupilShape>("A few harmonics of the radius about a fitted center: the edge as a smooth closed curve.");
    // On the eye all the time (UI-SPEC 8.2): the outline in the logo's lime, dots where unseen,
    // and the center in its red (the PI, 2026-11-17).
    d.overlay({.kind = OverlayMark::Kind::Contour, .output = "oi/pupil/contour", .field = "contour", .color = 0xD7DF23FFu});
    d.overlay({.kind = OverlayMark::Kind::Shape, .output = "oi/pupil/shape", .field = "center", .size = "radius", .color = 0xD7DF23FFu,
               .cosines = "cosines", .sines = "sines", .layer = "fitted shape"});
    d.overlay({.kind = OverlayMark::Kind::Cross, .output = "oi/pupil/center", .field = "center", .color = 0xE53935FFu,
               .missing = "Pupil not found"});
  }
  void process(ViewContext& v) override {
    const double mm_per_px = eye_scale(v, globe_of_, head_);
    PupilParams p = h_.read(v.settings, v.eye(), mm_per_px);
    p.min_radius = sizes_.smallest(v, mm_per_px);
    p.max_radius = largest(v);
    PupilMeasure approx;
    if (const auto a = v.get(approx_); a && a.status() != Status::NotMeasured) {
      approx.status = a.status();
      approx.quality = a.header->quality;
      approx.cx = a->center.x;
      approx.cy = a->center.y;
      if (const auto z = v.get(approx_size_); z.good()) approx.diameter = z->diameter;
    } else {
      approx = approximate_pupil(v.image, p);
    }
    PupilMeasure m = refine_pupil(v.image, approx, p);
    v.set(center_, {.center = {m.cx, m.cy}}, m.status, m.quality);
    v.set(size_, {.area = m.area}, m.status, m.quality);
    v.set(ellipse_, {.ellipse = moment_ellipse(m.cx, m.cy, m.mu20, m.mu02, m.mu11)}, m.status, m.quality);
    // The rays that stopped on a lid, not on the pupil (when asked: its use_lids setting): unseen for the contour and the shape. The area,
    // the center and the ellipse are as measured.
    double shape_quality = m.quality;
    if (p.use_lids && m.good()) {
      for (int k = 1; k <= v.past.count(); ++k) {
        const auto lids = v.past.at(k)->get(lids_, v.view);
        if (!lids.good()) continue;
        if (hide_rays_at_lids(m.ox, m.oy, m.radii.data(), m.angles, lids->outline.points.data(), lids->outline.count, p.lid_margin) > 0) {
          int seen = 0;
          for (int i = 0; i < m.angles; ++i) seen += std::isnan(m.radii[static_cast<std::size_t>(i)]) ? 0 : 1;
          shape_quality = static_cast<double>(seen) / m.angles;
        }
        break;  // the newest outline there is
      }
    }
    auto& c = v.write(contour_, m.status, shape_quality);
    c.contour.origin = {m.ox, m.oy};  // where the rays start (D596)
    c.contour.count = std::clamp(m.angles, 0, static_cast<int>(c.contour.radii.size()));
    std::copy_n(m.radii.begin(), c.contour.count, c.contour.radii.begin());
    // The shape fitted to those radii (D534). Measured where the pupil was and enough of its edge was seen.
    const PupilShapeFit fit = m.good() ? fit_pupil_shape(m.ox, m.oy, m.radii.data(), m.angles, p.harmonics, p.shape_prior) : PupilShapeFit{};
    auto& s = v.write(shape_, m.good() && !fit.fitted ? Status::Failed : m.status, shape_quality);
    if (fit.fitted) {
      s.center = fit.center;
      s.radius = fit.radius;
      s.gap = fit.gap;
      const int used = std::clamp(fit.terms, 0, static_cast<int>(s.cosines.values.size()));
      s.cosines.count = s.sines.count = used;
      for (int k = 0; k < used; ++k) {
        s.cosines.values[static_cast<std::size_t>(k)] = static_cast<float>(fit.a[static_cast<std::size_t>(k)]);
        s.sines.values[static_cast<std::size_t>(k)] = static_cast<float>(fit.b[static_cast<std::size_t>(k)]);
      }
    }
  }

 private:
  /// How far the rays look (px): the iris's radius (IrisRadiusOf), the largest pupil (D175), kScaleOff times, for a pixel size at the eye
  /// that is off (D595). Unknown (no iris width or no pixel size): as far as the eye's region reaches.
  double largest(const ViewContext& v) {
    if (const double r = iris_px_(v, head_.eye_model); r > 0) return kScaleOff * r;
    const Rect r = eye_region(v.image);
    return std::hypot(r.width, r.height);
  }

  PupilHandles h_;
  GlobeInputs head_;
  GlobeOf globe_of_;
  PupilSizes sizes_;
  In<out::PupilApproxCenter> approx_;
  In<out::PupilApproxSize> approx_size_;
  Out<out::PupilCenter> center_;
  Out<out::PupilSize> size_;
  Out<out::PupilEllipse> ellipse_;
  Out<out::PupilContour> contour_;
  Out<out::PupilShape> shape_;
  In<out::EyelidsOutline> lids_;
  IrisRadiusOf iris_px_;
};

}  // namespace

PupilParams PupilHandles::read(const SettingsSnapshot& s, Eye eye, double mm_per_px) const {
  const int e = index(eye);
  PupilParams p;
  p.threshold = s.get(threshold[e]);
  p.blur = s.get(blur[e]);
  p.edge_tolerance = s.get(edge_tolerance[e]);
  p.angles = s.get(angles);
  p.harmonics = s.get(harmonics);
  p.use_lids = s.get(use_lids);
  if (const double m = px_at_eye(s.get(lid_margin), mm_per_px); std::isfinite(m)) p.lid_margin = m;  // no scale: 2 px
  p.shape_prior = pupil_shape_prior(s.get(harmonics_spread), s.get(harmonics_decay), mm_per_px);  // no scale: 1.1 px
  p.glint_level = s.get(glint_level);
  return p;
}

void register_builtin_stages() {
  static bool done = false;
  if (done) return;
  done = true;
  auto& r = StageRegistry::instance();
  r.add({"pupil_approx", "blob", "Quick blob detector on a coarse grid: the round dark blob darker than all around it, not the lashes or the hair.",
         [] { return std::make_unique<PupilApproxStage>(); }});
  r.add({"pupil", "centroid", "Area centroid inside the pupil's edge, and its radial shape.",
         [] { return std::make_unique<PupilCentroidStage>(); }});
  register_glint_stages();
  register_p4_stages();
  register_torsion_stages();
  register_eyelid_stages();
  register_head_stages();
  register_slip_estimator_stages();
}

}  // namespace oi
