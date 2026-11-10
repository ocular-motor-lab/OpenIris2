// The milestone 1 pupil stages: a first pass on a coarse grid that finds the widest dark region (the
// pupil, not the lashes), then a refined centroid with a soft threshold, and the radial shape (spec 10.2).
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <vector>

#include "openiris/saccadejs.hpp"
#include "openiris/pipeline.hpp"
#include "openiris/pupil.hpp"

namespace oi {

namespace {

Rect clip(const Rect& r, const Rect& bounds) {
  const int x0 = std::max(r.x, bounds.x);
  const int y0 = std::max(r.y, bounds.y);
  const int x1 = std::min(r.x + r.width, bounds.x + bounds.width);
  const int y1 = std::min(r.y + r.height, bounds.y + bounds.height);
  return {x0, y0, std::max(0, x1 - x0), std::max(0, y1 - y0)};
}

// Bilinear sample at full-sensor coordinates; false if outside the region.
bool sample(const EyeImage& img, const Rect& region, double x, double y, double& out) {
  const int x0 = static_cast<int>(std::floor(x));
  const int y0 = static_cast<int>(std::floor(y));
  if (x0 < region.x || y0 < region.y || x0 + 1 >= region.x + region.width || y0 + 1 >= region.y + region.height) {
    return false;
  }
  const double fx = x - x0;
  const double fy = y - y0;
  const double a = img.at(x0, y0);
  const double b = img.at(x0 + 1, y0);
  const double c = img.at(x0, y0 + 1);
  const double d = img.at(x0 + 1, y0 + 1);
  out = (a * (1 - fx) + b * fx) * (1 - fy) + (c * (1 - fx) + d * fx) * fy;
  return true;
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
  if (x < 0) r = 3.14159265358979323846 - r;
  if (y < 0) r = -r;
  return r;
}

// Marches outward along n rays from (cx, cy) to the first threshold crossing. NaN where the edge
// isn't seen: the ray leaves the image, or meets a glint first.
void radial_shape(const EyeImage& image, const Rect& region, double cx, double cy, const PupilParams& p, int n,
                  float* radii) {
  constexpr double kStep = 0.5;
  double center_v = 0;
  const bool center_ok = sample(image, region, cx, cy, center_v);
  for (int i = 0; i < n; ++i) {
    const double theta = 2.0 * std::numbers::pi * i / n;
    const double dx = std::cos(theta);
    const double dy = std::sin(theta);
    float radius = std::numeric_limits<float>::quiet_NaN();
    double prev_r = 0;
    double prev_v = center_v;
    // The centroid may sit under a glint (an illuminator near the camera axis puts it at the
    // pupil's center): pass through it until the ray is in dark pupil.
    bool in_pupil = center_v < p.threshold;
    for (double r = kStep; center_ok && r <= p.max_radius; r += kStep) {
      double v;
      if (!sample(image, region, cx + r * dx, cy + r * dy, v)) break;  // left the image: unseen
      if (!in_pupil) {
        if (v < p.threshold) in_pupil = true;
        prev_r = r;
        prev_v = v;
        continue;
      }
      if (v >= p.glint_level) break;                                   // hidden by a glint: unseen
      if (v >= p.threshold) {
        // A glint's halo also crosses the threshold. If a glint-bright pixel follows within a
        // few pixels, this crossing is the glint, and the real edge behind it is unseen.
        bool glint_ahead = false;
        for (double ahead = r + kStep; ahead <= r + 4.0; ahead += kStep) {
          double va;
          if (!sample(image, region, cx + ahead * dx, cy + ahead * dy, va)) break;
          if (va >= p.glint_level) {
            glint_ahead = true;
            break;
          }
        }
        // A ray passing just beside a glint stops on its halo without touching it: look for glint
        // pixels around the crossing point too.
        if (!glint_ahead) {
          const int px = static_cast<int>(std::lround(cx + r * dx));
          const int py = static_cast<int>(std::lround(cy + r * dy));
          for (int yy = py - 3; yy <= py + 3 && !glint_ahead; ++yy) {
            for (int xx = px - 3; xx <= px + 3; ++xx) {
              if (region.contains(xx, yy) && image.at(xx, yy) >= p.glint_level) {
                glint_ahead = true;
                break;
              }
            }
          }
        }
        if (!glint_ahead) {
          const double f = (v != prev_v) ? (p.threshold - prev_v) / (v - prev_v) : 0.5;
          radius = static_cast<float>(prev_r + std::clamp(f, 0.0, 1.0) * kStep);
        }
        break;
      }
      prev_r = r;
      prev_v = v;
    }
    radii[i] = radius;
  }
}

// Real pupil edges are smooth: a radius far from its neighbors' median was stopped by something
// else (a glint's halo, an eyelash), so its edge counts as unseen.
void reject_outlier_radii(float* radii, int n) {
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
    if (std::abs(out[static_cast<std::size_t>(i)] - med) > std::max(2.5f, 0.12f * med)) {
      result[static_cast<std::size_t>(i)] = std::numeric_limits<float>::quiet_NaN();
    }
  }
  for (int i = 0; i < n; ++i) radii[i] = result[static_cast<std::size_t>(i)];
}

// See refine_pupil. Returns false if the levels can't be estimated (keeps the first pass).
bool edge_weighted_centroid(const EyeImage& image, const Rect& region, const PupilMeasure& m, const PupilParams& p,
                            double& out_cx, double& out_cy, double& out_area) {
  const int n = m.angles;
  const double req = m.diameter / 2.0;
  double rmax = req;
  int valid = 0;
  for (int i = 0; i < n; ++i) {
    const float r = m.radii[static_cast<std::size_t>(i)];
    if (!std::isnan(r)) {
      rmax = std::max(rmax, static_cast<double>(r));
      ++valid;
    }
  }
  if (valid < n / 2) return false;
  // Radii with the unseen ones (NaN) filled by interpolating their nearest seen neighbors.
  std::array<double, kMaxRadialAngles> filled{};
  for (int i = 0; i < n; ++i) {
    const float r = m.radii[static_cast<std::size_t>(i)];
    if (!std::isnan(r)) {
      filled[static_cast<std::size_t>(i)] = r;
      continue;
    }
    int a = i;
    int b = i;
    int da = 0;
    int db = 0;
    do { a = (a + n - 1) % n; ++da; } while (std::isnan(m.radii[static_cast<std::size_t>(a)]) && da < n);
    do { b = (b + 1) % n; ++db; } while (std::isnan(m.radii[static_cast<std::size_t>(b)]) && db < n);
    const double ra = m.radii[static_cast<std::size_t>(a)];
    const double rb = m.radii[static_cast<std::size_t>(b)];
    filled[static_cast<std::size_t>(i)] = ra + (rb - ra) * da / static_cast<double>(da + db);
  }
  auto r_at = [&](double theta) {
    double fi = theta / (2.0 * std::numbers::pi) * n;
    if (fi < 0) fi += n;
    const int i0 = static_cast<int>(fi) % n;
    const int i1 = (i0 + 1) % n;
    const double f = fi - std::floor(fi);
    return filled[static_cast<std::size_t>(i0)] + (filled[static_cast<std::size_t>(i1)] - filled[static_cast<std::size_t>(i0)]) * f;
  };

  constexpr double kInner = 1.5;  // pixels deeper than this inside the edge are pupil
  constexpr double kOuter = 2.0;  // the band reaches this far outside the edge
  const int x0 = std::max(region.x, static_cast<int>(std::floor(m.cx - rmax - 5)));
  const int x1 = std::min(region.x + region.width - 1, static_cast<int>(std::ceil(m.cx + rmax + 5)));
  const int y0 = std::max(region.y, static_cast<int>(std::floor(m.cy - rmax - 5)));
  const int y1 = std::min(region.y + region.height - 1, static_cast<int>(std::ceil(m.cy + rmax + 5)));

  // Local levels: the pupil well inside the edge, the iris just outside the band.
  double sum_in = 0, n_in = 0, sum_out = 0, n_out = 0;
  for (int y = y0; y <= y1; ++y) {
    for (int x = x0; x <= x1; ++x) {
      const double dx = x - m.cx;
      const double dy = y - m.cy;
      const double rho = std::sqrt(dx * dx + dy * dy);
      const double rb = r_at(fast_atan2(dy, dx));
      const double v = image.at(x, y);
      if (v >= p.glint_level) continue;
      if (rho < 0.7 * rb) {
        sum_in += v;
        n_in += 1;
      } else if (rho > rb + kOuter && rho < rb + kOuter + 2.5) {
        sum_out += v;
        n_out += 1;
      }
    }
  }
  if (n_in < 10 || n_out < 10) return false;
  const double pupil_level = sum_in / n_in;
  const double iris_level = sum_out / n_out;
  if (iris_level - pupil_level < 10) return false;

  double sx = 0, sy = 0, sw = 0;
  for (int y = y0; y <= y1; ++y) {
    for (int x = x0; x <= x1; ++x) {
      const double dx = x - m.cx;
      const double dy = y - m.cy;
      const double rho = std::sqrt(dx * dx + dy * dy);
      const double rb = r_at(fast_atan2(dy, dx));
      double w;
      if (rho < rb - kInner) {
        w = 1.0;  // inside: pupil, even under a glint
      } else if (rho < rb + kOuter) {
        const double v = image.at(x, y);
        if (v >= p.glint_level || v > iris_level + 25) {
          // A glint or its halo (brighter than the iris): it covers the pupil inside the edge.
          w = rho < rb ? 1.0 : 0.0;
        } else {
          w = std::clamp((iris_level - v) / (iris_level - pupil_level), 0.0, 1.0);
        }
      } else {
        continue;
      }
      sx += w * x;
      sy += w * y;
      sw += w;
    }
  }
  if (sw < p.min_area) return false;
  out_cx = sx / sw;
  out_cy = sy / sw;
  out_area = sw;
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
  int w = 0;  // with the border
  int h = 0;
  std::vector<std::uint8_t> dark;
  std::vector<std::uint8_t> mark;
  std::vector<int> depth;
  std::vector<int> to_core;
  std::vector<int> label;
  std::vector<int> area;  // of each dark region
  std::vector<int> stack;
  std::vector<int> spot;
  [[nodiscard]] bool border(int c) const {
    const int i = c % w;
    const int j = c / w;
    return i == 0 || j == 0 || i == w - 1 || j == h - 1;
  }
};

constexpr int kFar = 1 << 28;

// Chamfer distance, in place (3 per step along a row or column, 4 along a diagonal: within 8 % of
// the Euclidean distance): `d` is 0 on the cells it's measured from and kFar on the others. Only
// the cells of columns x0..x1 and rows y0..y1 change (inside the border).
void chamfer(std::vector<int>& d, int w, int x0, int y0, int x1, int y1) {
  for (int y = y0; y <= y1; ++y) {
    int* r = d.data() + static_cast<std::ptrdiff_t>(y) * w;
    const int* u = r - w;
    for (int x = x0; x <= x1; ++x) {
      if (r[x] == 0) continue;
      r[x] = std::min({r[x], r[x - 1] + 3, u[x] + 3, u[x - 1] + 4, u[x + 1] + 4});
    }
  }
  for (int y = y1; y >= y0; --y) {
    int* r = d.data() + static_cast<std::ptrdiff_t>(y) * w;
    const int* b = r + w;
    for (int x = x1; x >= x0; --x) {
      if (r[x] == 0) continue;
      r[x] = std::min({r[x], r[x + 1] + 3, b[x] + 3, b[x + 1] + 4, b[x - 1] + 4});
    }
  }
}

// Bright spots inside a dark region, the reflections in the pupil (P1, P4), count as dark: each
// bright region (4-connected) that doesn't reach the grid's edge and is smaller than a dark region
// (8-connected) around it. (A bright region larger than the dark ones around it, an iris ringed by
// lashes and shadows, say, stays bright.)
void fill_reflections(CoarseGrid& g) {
  const int w = g.w;
  const int cells = g.w * g.h;
  const int n8[8] = {-w - 1, -w, -w + 1, -1, 1, w - 1, w, w + 1};
  const int n4[4] = {-w, -1, 1, w};
  g.label.assign(static_cast<std::size_t>(cells), -1);
  g.area.clear();
  for (int s = 0; s < cells; ++s) {
    if (!g.dark[static_cast<std::size_t>(s)] || g.label[static_cast<std::size_t>(s)] >= 0) continue;
    const int id = static_cast<int>(g.area.size());
    int count = 0;
    g.stack.assign(1, s);
    g.label[static_cast<std::size_t>(s)] = id;
    while (!g.stack.empty()) {
      const int c = g.stack.back();
      g.stack.pop_back();
      ++count;
      for (const int o : n8) {
        const auto k = static_cast<std::size_t>(c + o);
        if (g.dark[k] && g.label[k] < 0) {
          g.label[k] = id;
          g.stack.push_back(c + o);
        }
      }
    }
    g.area.push_back(count);
  }
  if (g.area.empty()) return;
  // The bright cells reached from the border: everything that isn't a hole.
  g.mark.assign(static_cast<std::size_t>(cells), 0);
  g.stack.clear();
  for (int c = 0; c < cells; ++c) {
    if (g.border(c)) {
      g.mark[static_cast<std::size_t>(c)] = 1;
      g.stack.push_back(c);
    }
  }
  while (!g.stack.empty()) {
    const int c = g.stack.back();
    g.stack.pop_back();
    for (const int o : n4) {
      const int k = c + o;
      if (k < 0 || k >= cells) continue;
      if (!g.dark[static_cast<std::size_t>(k)] && !g.mark[static_cast<std::size_t>(k)]) {
        g.mark[static_cast<std::size_t>(k)] = 1;
        g.stack.push_back(k);
      }
    }
  }
  // The holes, each filled if it's smaller than the largest dark region it touches.
  for (int s = 0; s < cells; ++s) {
    if (g.dark[static_cast<std::size_t>(s)] || g.mark[static_cast<std::size_t>(s)]) continue;
    g.spot.clear();
    g.stack.assign(1, s);
    g.mark[static_cast<std::size_t>(s)] = 1;
    int around = 0;
    while (!g.stack.empty()) {
      const int c = g.stack.back();
      g.stack.pop_back();
      g.spot.push_back(c);
      for (const int o : n8) {
        const auto k = static_cast<std::size_t>(c + o);
        if (g.dark[k]) around = std::max(around, g.area[static_cast<std::size_t>(g.label[k])]);
      }
      for (const int o : n4) {
        const auto k = static_cast<std::size_t>(c + o);
        if (!g.dark[k] && !g.mark[k]) {
          g.mark[k] = 1;
          g.stack.push_back(c + o);
        }
      }
    }
    if (static_cast<int>(g.spot.size()) < around) {
      for (const int c : g.spot) g.dark[static_cast<std::size_t>(c)] = 1;
    }
  }
}

}  // namespace

PupilMeasure approximate_pupil(const EyeImage& image, const PupilParams& p) {
  // The pupil is the widest dark region. Eyelashes, mascara, the lid's crease and the shadows in
  // the eye's corners can be as dark, but they're thin, or narrower than the pupil. On a coarse
  // grid of the pixels darker than the threshold: find the widest dark disc (its center is the cell
  // farthest from any brighter one), keep only the dark regions a disc of half its radius fits in
  // (a morphological opening), and take the centroid of the one that holds the widest disc.
  PupilMeasure m;
  const Rect region = eye_region(image);
  const int step = std::max(1, p.coarse_step);
  const int gw = (region.width + step - 1) / step;
  const int gh = (region.height + step - 1) / step;
  if (gw <= 0 || gh <= 0) {
    m.status = Status::NoPupil;
    return m;
  }
  thread_local CoarseGrid grid;
  CoarseGrid& g = grid;
  g.w = gw + 2;
  g.h = gh + 2;
  const int w = g.w;
  const int cells = g.w * g.h;
  g.dark.assign(static_cast<std::size_t>(cells), 0);
  for (int j = 0; j < gh; ++j) {
    std::uint8_t* row = g.dark.data() + static_cast<std::ptrdiff_t>(j + 1) * w + 1;
    for (int i = 0; i < gw; ++i) row[i] = image.at(region.x + i * step, region.y + j * step) < p.threshold;
  }
  fill_reflections(g);

  // The widest dark disc: its center is the cell farthest from a brighter cell or the region's edge
  // (its depth, in thirds of a cell).
  g.depth.resize(static_cast<std::size_t>(cells));
  for (int c = 0; c < cells; ++c) g.depth[static_cast<std::size_t>(c)] = g.dark[static_cast<std::size_t>(c)] ? kFar : 0;
  chamfer(g.depth, w, 1, 1, g.w - 2, g.h - 2);
  const int deepest = *std::max_element(g.depth.begin(), g.depth.end());
  if (deepest == 0) {
    m.status = Status::NoPupil;
    return m;
  }

  // Opening with a disc of half its radius: erode (keep the cells deeper than the radius), then
  // dilate back (the cells within the radius of a kept one). Lashes and other thin dark things don't
  // survive it. The dilation reaches one cell further, to keep the pupil's thin parts (beside a
  // glint, say) without the lashes. Only the kept cells around the widest disc (its core) count,
  // so the pupil doesn't merge with another dark region through a lash.
  const int radius = deepest / 2;
  const int reach = radius + 3;
  const int margin = reach / 3 + 1;
  const int n8[8] = {-w - 1, -w, -w + 1, -1, 1, w - 1, w, w + 1};
  g.to_core.assign(static_cast<std::size_t>(cells), kFar);
  g.mark.assign(static_cast<std::size_t>(cells), 0);  // 1: core; 2: in a region
  double sx = 0;
  double sy = 0;
  double n = 0;
  // The region around each widest disc (8-connected), and its centroid. If two regions hold
  // equally wide discs, the larger.
  for (int s = 0; s < cells; ++s) {
    if (g.depth[static_cast<std::size_t>(s)] != deepest || g.mark[static_cast<std::size_t>(s)]) continue;
    // The core: the kept cells connected to it.
    int x0 = s % w;
    int x1 = x0;
    int y0 = s / w;
    int y1 = y0;
    g.spot.clear();
    g.stack.assign(1, s);
    g.mark[static_cast<std::size_t>(s)] = 1;
    while (!g.stack.empty()) {
      const int c = g.stack.back();
      g.stack.pop_back();
      g.spot.push_back(c);
      x0 = std::min(x0, c % w);
      x1 = std::max(x1, c % w);
      y0 = std::min(y0, c / w);
      y1 = std::max(y1, c / w);
      for (const int o : n8) {
        const auto k = static_cast<std::size_t>(c + o);
        if (!g.mark[k] && g.depth[k] > radius) {
          g.mark[k] = 1;
          g.stack.push_back(c + o);
        }
      }
    }
    // Distances to the core, near it.
    x0 = std::max(1, x0 - margin);
    y0 = std::max(1, y0 - margin);
    x1 = std::min(g.w - 2, x1 + margin);
    y1 = std::min(g.h - 2, y1 + margin);
    for (const int c : g.spot) g.to_core[static_cast<std::size_t>(c)] = 0;
    chamfer(g.to_core, w, x0, y0, x1, y1);
    // The dark cells within reach of the core, connected to it.
    double rx = 0;
    double ry = 0;
    double rn = 0;
    g.stack.assign(g.spot.begin(), g.spot.end());
    for (const int c : g.spot) g.mark[static_cast<std::size_t>(c)] = 2;
    while (!g.stack.empty()) {
      const int c = g.stack.back();
      g.stack.pop_back();
      rx += c % w;
      ry += c / w;
      rn += 1;
      for (const int o : n8) {
        const auto k = static_cast<std::size_t>(c + o);
        if (g.mark[k] == 2 || !g.dark[k] || g.to_core[k] > reach) continue;
        g.mark[k] = 2;
        g.stack.push_back(c + o);
      }
    }
    for (int y = y0; y <= y1; ++y) {
      std::fill_n(g.to_core.begin() + static_cast<std::ptrdiff_t>(y) * w + x0, x1 - x0 + 1, kFar);
    }
    if (rn > n) {
      sx = rx;
      sy = ry;
      n = rn;
    }
  }
  const double area = n * step * step;
  if (area < p.min_area) {
    m.status = Status::NoPupil;
    return m;
  }
  // From the grid (with its border) to full-sensor coordinates.
  m.cx = region.x + (sx / n - 1) * step;
  m.cy = region.y + (sy / n - 1) * step;
  m.area = area;
  m.diameter = 2.0 * std::sqrt(area / std::numbers::pi);
  m.status = Status::Good;
  m.quality = 1.0;
  return m;
}

PupilMeasure refine_pupil(const EyeImage& image, const PupilMeasure& approx, const PupilParams& p) {
  PupilMeasure m;
  if (!approx.good()) {
    m.status = approx.status;
    return m;
  }
  const Rect region = eye_region(image);
  const int half = static_cast<int>(std::ceil(p.max_radius)) + 2;
  const Rect window = clip(Rect{static_cast<int>(approx.cx) - half, static_cast<int>(approx.cy) - half, 2 * half + 1,
                                2 * half + 1},
                           region);
  if (window.empty()) {
    m.status = Status::OutOfRoi;
    return m;
  }

  // Soft threshold: pixels darker than threshold − softness count fully, brighter than
  // threshold + softness not at all, linearly in between. That recovers sub-pixel edge positions
  // from anti-aliased (partial) edge pixels.
  const double lo = p.threshold - p.softness;
  const double span = 2.0 * p.softness;
  double sx = 0;
  double sy = 0;
  double sw = 0;
  for (int y = window.y; y < window.y + window.height; ++y) {
    for (int x = window.x; x < window.x + window.width; ++x) {
      const double v = image.at(x, y);
      double w;
      if (span <= 0) {
        w = v < p.threshold ? 1.0 : 0.0;
      } else {
        w = std::clamp(1.0 - (v - lo) / span, 0.0, 1.0);
      }
      if (w > 0) {
        sx += w * x;
        sy += w * y;
        sw += w;
      }
    }
  }
  if (sw < p.min_area) {
    m.status = Status::NoPupil;
    return m;
  }
  m.cx = sx / sw;
  m.cy = sy / sw;
  m.area = sw;
  m.diameter = 2.0 * std::sqrt(sw / std::numbers::pi);
  m.status = Status::Good;

  // Radial shape from the first-pass centroid.
  const int n = std::clamp(p.angles, 0, kMaxRadialAngles);
  m.angles = n;
  radial_shape(image, region, m.cx, m.cy, p, n, m.radii.data());
  reject_outlier_radii(m.radii.data(), n);

  // Second pass: an area centroid whose weights are proportional to how much of each edge pixel
  // is pupil. Inside the shape every pixel counts fully (also where a glint covers the pupil);
  // in a thin band around the edge the weight comes from the pixel's gray level between the local
  // pupil and iris levels; beyond the band nothing counts. This removes the bias of a plain
  // threshold, which erodes or dilates the edge and so moves the centroid of irregular shapes.
  if (n >= 8) {
    double second_cx = m.cx;
    double second_cy = m.cy;
    double second_area = m.area;
    if (edge_weighted_centroid(image, region, m, p, second_cx, second_cy, second_area)) {
      m.cx = second_cx;
      m.cy = second_cy;
      m.area = second_area;
      m.diameter = 2.0 * std::sqrt(second_area / std::numbers::pi);
      // The radial shape's origin is the final centroid (spec 10.2).
      radial_shape(image, region, m.cx, m.cy, p, n, m.radii.data());
      reject_outlier_radii(m.radii.data(), n);
    }
  }

  int valid = 0;
  for (int i = 0; i < n; ++i) valid += std::isnan(m.radii[static_cast<std::size_t>(i)]) ? 0 : 1;
  m.quality = n > 0 ? static_cast<double>(valid) / n : 1.0;
  return m;
}

namespace {

void declare_pupil_settings(Settings& s, PupilHandles& h) {
  // Both pupil stages share these: one threshold for the user to tune.
  // The subject parameters are per eye (UI-SPEC 5.3).
  auto subject = [&](const char* path, double def, double min, double max, const char* units, const char* help,
                     Preview preview) {
    ParamDesc d;
    d.path = path;
    d.type = ParamType::Double;
    d.default_value = def;
    d.min = min;
    d.max = max;
    d.units = units;
    d.help = help;
    d.role = ParamRole::Subject;
    d.preview = std::move(preview);
    return s.declare_per_eye_param<double>(std::move(d));
  };
  // Previews (UI-SPEC 8.2): the pixels the threshold selects, the band softness allows around it,
  // and the smallest and largest pupil accepted, around the pupil.
  using Size = Preview::Size;
  h.threshold = subject("pipeline.pupil.threshold", 60, 0, 255, "gray level", "Pixels darker than this are pupil.",
                        Preview::tint_below());
  h.softness = subject("pipeline.pupil.softness", 8, 0, 50, "gray levels",
                       "Width of the soft edge around the threshold, for sub-pixel accuracy.",
                       Preview::tint_band("threshold"));
  h.min_area = subject("pipeline.pupil.min_area", 50, 1, 100000, "px²", "Smallest area accepted as a pupil.",
                       Preview::range({{}, Size::Area}, {"max_radius", Size::Radius}, "oi/pupil/center"));
  h.max_radius = subject("pipeline.pupil.max_radius", 80, 5, 400, "px", "Largest pupil radius searched.",
                         Preview::range({"min_area", Size::Area}, {{}, Size::Radius}, "oi/pupil/center"));
  h.angles = Param<int>{s.declare_int("pipeline.pupil.angles", 32, 4, kMaxRadialAngles, "",
                                      "Number of angles of the radial shape.")};
  h.glint_level = Param<double>{s.declare_double("pipeline.pupil.glint_level", 230, 0, 256, "gray level",
                                                 "Pixels this bright are glints: the pupil edge behind them is unseen.")};
}

class PupilApproxStage : public Stage {
 public:
  [[nodiscard]] Slot slot() const override { return Slot::PupilApprox; }
  [[nodiscard]] std::string name() const override { return "pupil.centroid.approx"; }
  void declare(Declarations& d) override {
    d.describe("Pupil, first pass", "A quick first look for the pupil, so the later steps know where to search.",
               "On a coarse grid (pipeline.pupil_approx.step) of the pixels darker than the pupil threshold, with "
               "the reflections in the pupil counted as dark: the widest dark region, after removing everything "
               "narrower than half of it (a morphological opening), so eyelashes, the lid's crease and dark eye "
               "corners don't pull it. Its centroid and area.");
    declare_pupil_settings(d.settings(), h_);
    step_ = Param<int>{d.settings().declare_int("pipeline.pupil_approx.step", 4, 1, 16, "px",
                                                "Grid step of the quick first search.")};
    d.uses("image", "The eye's image.");
    center_ = d.provide<out::PupilApproxCenter>("Rough center, for the stages after it.");
    size_ = d.provide<out::PupilApproxSize>("Rough size, for the glints' search radius.");
  }
  void process(ViewContext& v) override {
    PupilParams p = h_.read(v.settings, v.eye());
    p.coarse_step = v.settings.get(step_);
    const PupilMeasure m = approximate_pupil(v.image, p);
    v.set(center_, {.center = {m.cx, m.cy}}, m.status, m.quality);
    v.set(size_, {.area = m.area, .diameter = m.diameter}, m.status, m.quality);
  }

 private:
  PupilHandles h_;
  Param<int> step_;
  Out<out::PupilApproxCenter> center_;
  Out<out::PupilApproxSize> size_;
};

class PupilCentroidStage : public Stage {
 public:
  [[nodiscard]] Slot slot() const override { return Slot::Pupil; }
  [[nodiscard]] std::string name() const override { return "pupil.centroid"; }
  void declare(Declarations& d) override {
    d.describe("Pupil (centroid)",
               "Finds the pupil: its center, its size and its outline, with gaps where an eyelid or a reflection "
               "hides it. The standard choice for infrared eye trackers.",
               "Soft-threshold area centroid (sub-pixel), then rays from the center find the edge at N angles; an "
               "edge-weighted second pass refines the center. Pixels brighter than glint_level count as glints, and "
               "the edge behind them as unseen (SPEC 10.2).");
    declare_pupil_settings(d.settings(), h_);
    d.uses("image", "The eye's image.");
    approx_ = d.can_use<out::PupilApproxCenter>("Where to start looking; without it, the stage makes its own first pass.");
    center_ = d.provide<out::PupilCenter>("Area centroid.");
    size_ = d.provide<out::PupilSize>("Area and equivalent diameter.");
    contour_ = d.provide<out::PupilContour>("Radial shape, NaN where unseen.");
  }
  void process(ViewContext& v) override {
    const PupilParams p = h_.read(v.settings, v.eye());
    PupilMeasure approx;
    if (const auto a = v.get(approx_); a && a.status() != Status::NotMeasured) {
      approx.status = a.status();
      approx.quality = a.header->quality;
      approx.cx = a->center.x;
      approx.cy = a->center.y;
    } else {
      approx = approximate_pupil(v.image, p);
    }
    const PupilMeasure m = refine_pupil(v.image, approx, p);
    v.set(center_, {.center = {m.cx, m.cy}}, m.status, m.quality);
    v.set(size_, {.area = m.area, .diameter = m.diameter}, m.status, m.quality);
    auto& c = v.write(contour_, m.status, m.quality);
    c.contour.origin = {m.cx, m.cy};
    c.contour.count = std::clamp(m.angles, 0, static_cast<int>(c.contour.radii.size()));
    std::copy_n(m.radii.begin(), c.contour.count, c.contour.radii.begin());
  }

 private:
  PupilHandles h_;
  In<out::PupilApproxCenter> approx_;
  Out<out::PupilCenter> center_;
  Out<out::PupilSize> size_;
  Out<out::PupilContour> contour_;
};

}  // namespace

PupilParams PupilHandles::read(const SettingsSnapshot& s, Eye eye) const {
  const int e = index(eye);
  PupilParams p;
  p.threshold = s.get(threshold[e]);
  p.softness = s.get(softness[e]);
  p.min_area = s.get(min_area[e]);
  p.max_radius = s.get(max_radius[e]);
  p.angles = s.get(angles);
  p.glint_level = s.get(glint_level);
  return p;
}

void register_builtin_stages() {
  static bool done = false;
  if (done) return;
  done = true;
  auto& r = StageRegistry::instance();
  r.add({"pupil.centroid.approx", Slot::PupilApprox, "Quick centroid of the widest dark region on a coarse grid, ignoring lashes.",
         [] { return std::make_unique<PupilApproxStage>(); }});
  r.add({"pupil.centroid", Slot::Pupil, "Soft-threshold area centroid and radial shape.",
         [] { return std::make_unique<PupilCentroidStage>(); }});
  register_glint_stages();
  register_torsion_stages();
  register_face_stages();
  register_fixed_stages();
  register_saccadejs_stage();
}

}  // namespace oi
