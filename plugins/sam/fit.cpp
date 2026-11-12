// The geometry of the sam plugin: a mask's edge from its logits, a robust circle, and a first look
// for the iris. No network here.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numeric>

#include "sam.hpp"

namespace oi {
namespace sam {

std::vector<Pt> mask_edge(const float* L, int w, int h, Pt& centroid, int& area) {
  std::vector<Pt> out;
  area = 0;
  centroid = {};
  if (w < 2 || h < 2) return out;
  // The largest 4-connected part inside (a flood fill per part, labels in one pass).
  std::vector<int> label(static_cast<std::size_t>(w) * static_cast<std::size_t>(h), 0);
  std::vector<int> stack;
  int best = 0, best_size = 0, next = 0;
  for (int y = 0; y < h; ++y) {
    for (int x = 0; x < w; ++x) {
      const std::size_t i = static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x);
      if (L[i] <= 0.0F || label[i] != 0) continue;
      ++next;
      int size = 0;
      stack.assign(1, static_cast<int>(i));
      label[i] = next;
      while (!stack.empty()) {
        const int k = stack.back();
        stack.pop_back();
        ++size;
        const int kx = k % w, ky = k / w;
        const int nb[4][2] = {{kx - 1, ky}, {kx + 1, ky}, {kx, ky - 1}, {kx, ky + 1}};
        for (const auto& q : nb) {
          if (q[0] < 0 || q[1] < 0 || q[0] >= w || q[1] >= h) continue;
          const std::size_t j =
              static_cast<std::size_t>(q[1]) * static_cast<std::size_t>(w) + static_cast<std::size_t>(q[0]);
          if (L[j] > 0.0F && label[j] == 0) {
            label[j] = next;
            stack.push_back(static_cast<int>(j));
          }
        }
      }
      if (size > best_size) {
        best_size = size;
        best = next;
      }
    }
  }
  if (best == 0) return out;
  // What's outside it: reached from the image's border without crossing it. Holes in it (a
  // reflection on the cornea leaves one in an iris) aren't outside: their edges aren't its outline.
  std::vector<std::uint8_t> outside(label.size(), 0);
  stack.clear();
  auto seed = [&](int x, int y) {
    const std::size_t i = static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x);
    if (label[i] != best && !outside[i]) {
      outside[i] = 1;
      stack.push_back(static_cast<int>(i));
    }
  };
  for (int x = 0; x < w; ++x) {
    seed(x, 0);
    seed(x, h - 1);
  }
  for (int y = 0; y < h; ++y) {
    seed(0, y);
    seed(w - 1, y);
  }
  while (!stack.empty()) {
    const int k = stack.back();
    stack.pop_back();
    const int kx = k % w, ky = k / w;
    const int nb[4][2] = {{kx - 1, ky}, {kx + 1, ky}, {kx, ky - 1}, {kx, ky + 1}};
    for (const auto& q : nb) {
      if (q[0] >= 0 && q[1] >= 0 && q[0] < w && q[1] < h) seed(q[0], q[1]);
    }
  }
  double sx = 0.0, sy = 0.0;
  for (int y = 0; y < h; ++y) {
    for (int x = 0; x < w; ++x) {
      const std::size_t i = static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x);
      if (label[i] != best) continue;
      sx += x;
      sy += y;
      ++area;
      // Its edge: a crossing to a pixel outside it, right and down (and left and up, so each
      // crossing is found once from the inside).
      const int nb[4][2] = {{x + 1, y}, {x - 1, y}, {x, y + 1}, {x, y - 1}};
      for (const auto& q : nb) {
        if (q[0] < 0 || q[1] < 0 || q[0] >= w || q[1] >= h) continue;
        const std::size_t j =
            static_cast<std::size_t>(q[1]) * static_cast<std::size_t>(w) + static_cast<std::size_t>(q[0]);
        if (!outside[j] || L[j] > 0.0F) continue;  // only its outline, where the logits cross zero
        const double a = L[i], b = L[j];
        const double t = (a - b) != 0.0 ? a / (a - b) : 0.5;  // a > 0 >= b: where the line crosses zero
        out.push_back({x + t * (q[0] - x), y + t * (q[1] - y)});
      }
    }
  }
  centroid = {sx / area, sy / area};
  return out;
}

float sample_bilinear(const float* img, int w, int h, double x, double y) {
  x = std::clamp(x, 0.0, static_cast<double>(w - 1));
  y = std::clamp(y, 0.0, static_cast<double>(h - 1));
  const int x0 = std::min(static_cast<int>(x), w - 2 < 0 ? 0 : w - 2);
  const int y0 = std::min(static_cast<int>(y), h - 2 < 0 ? 0 : h - 2);
  const int x1 = std::min(x0 + 1, w - 1), y1 = std::min(y0 + 1, h - 1);
  const double fx = x - x0, fy = y - y0;
  auto at = [&](int xx, int yy) {
    return static_cast<double>(
        img[static_cast<std::size_t>(yy) * static_cast<std::size_t>(w) + static_cast<std::size_t>(xx)]);
  };
  return static_cast<float>((1 - fy) * ((1 - fx) * at(x0, y0) + fx * at(x1, y0)) +
                            fy * ((1 - fx) * at(x0, y1) + fx * at(x1, y1)));
}

namespace {

/// Weighted least squares for a circle: Kasa's algebraic fit (x² + y² = 2ax + 2by + c).
bool kasa(const std::vector<Pt>& p, const std::vector<double>& wts, double& cx, double& cy, double& r) {
  // Normal equations of [2x 2y 1][a b c]' = x² + y².
  std::array<double, 9> A{};
  std::array<double, 3> b{};
  for (std::size_t i = 0; i < p.size(); ++i) {
    const double w = wts[i];
    if (w <= 0) continue;
    const double row[3] = {2 * p[i].x, 2 * p[i].y, 1.0};
    const double rhs = p[i].x * p[i].x + p[i].y * p[i].y;
    for (int j = 0; j < 3; ++j) {
      for (int k = 0; k < 3; ++k) A[static_cast<std::size_t>(3 * j + k)] += w * row[j] * row[k];
      b[static_cast<std::size_t>(j)] += w * row[j] * rhs;
    }
  }
  // Solve 3 x 3 by Cramer's rule.
  auto det3 = [](const std::array<double, 9>& m) {
    return m[0] * (m[4] * m[8] - m[5] * m[7]) - m[1] * (m[3] * m[8] - m[5] * m[6]) + m[2] * (m[3] * m[7] - m[4] * m[6]);
  };
  const double d = det3(A);
  if (std::abs(d) < 1e-12) return false;
  std::array<double, 3> s{};
  for (int c = 0; c < 3; ++c) {
    auto m = A;
    for (int j = 0; j < 3; ++j) m[static_cast<std::size_t>(3 * j + c)] = b[static_cast<std::size_t>(j)];
    s[static_cast<std::size_t>(c)] = det3(m) / d;
  }
  cx = s[0];
  cy = s[1];
  const double rr = s[2] + cx * cx + cy * cy;
  if (rr <= 0) return false;
  r = std::sqrt(rr);
  return true;
}

/// Gauss-Newton on the distances, weighted.
void geometric(const std::vector<Pt>& p, const std::vector<double>& wts, double& cx, double& cy, double& r) {
  for (int it = 0; it < 8; ++it) {
    std::array<double, 9> JtJ{};
    std::array<double, 3> Jtr{};
    for (std::size_t i = 0; i < p.size(); ++i) {
      const double w = wts[i];
      if (w <= 0) continue;
      const double dx = p[i].x - cx, dy = p[i].y - cy;
      const double n = std::hypot(dx, dy);
      if (n < 1e-9) continue;
      const double res = n - r;
      const double J[3] = {-dx / n, -dy / n, -1.0};
      for (int j = 0; j < 3; ++j) {
        for (int k = 0; k < 3; ++k) JtJ[static_cast<std::size_t>(3 * j + k)] += w * J[j] * J[k];
        Jtr[static_cast<std::size_t>(j)] += w * J[j] * res;
      }
    }
    // delta = -(JᵀJ)⁻¹ Jᵀr, by Cramer's rule.
    auto det3 = [](const std::array<double, 9>& m) {
      return m[0] * (m[4] * m[8] - m[5] * m[7]) - m[1] * (m[3] * m[8] - m[5] * m[6]) +
             m[2] * (m[3] * m[7] - m[4] * m[6]);
    };
    const double d = det3(JtJ);
    if (std::abs(d) < 1e-12) return;
    std::array<double, 3> delta{};
    for (int c = 0; c < 3; ++c) {
      auto m = JtJ;
      for (int j = 0; j < 3; ++j) m[static_cast<std::size_t>(3 * j + c)] = -Jtr[static_cast<std::size_t>(j)];
      delta[static_cast<std::size_t>(c)] = det3(m) / d;
    }
    cx += delta[0];
    cy += delta[1];
    r += delta[2];
    if (std::abs(delta[0]) + std::abs(delta[1]) + std::abs(delta[2]) < 1e-6) return;
  }
}

double median_of(std::vector<double> v) {
  if (v.empty()) return 0.0;
  const auto mid = v.begin() + static_cast<std::ptrdiff_t>(v.size() / 2);
  std::nth_element(v.begin(), mid, v.end());
  return *mid;
}

}  // namespace

/// The circle through three points; false if they're (nearly) on a line.
bool circle3(const Pt& a, const Pt& b, const Pt& c, double& cx, double& cy, double& r) {
  const double d = 2 * (a.x * (b.y - c.y) + b.x * (c.y - a.y) + c.x * (a.y - b.y));
  if (std::abs(d) < 1e-9) return false;
  const double a2 = a.x * a.x + a.y * a.y, b2 = b.x * b.x + b.y * b.y, c2 = c.x * c.x + c.y * c.y;
  cx = (a2 * (b.y - c.y) + b2 * (c.y - a.y) + c2 * (a.y - b.y)) / d;
  cy = (a2 * (c.x - b.x) + b2 * (a.x - c.x) + c2 * (b.x - a.x)) / d;
  r = std::hypot(a.x - cx, a.y - cy);
  return true;
}

bool robust_circle(const std::vector<Pt>& p, Circle& out) {
  if (p.size() < 12) return false;
  std::vector<double> wts(p.size(), 1.0), res(p.size()), absres;
  double cx = 0, cy = 0, r = 0, spread = 0;
  // A start most points agree with (RANSAC: the circle through three of them with the most points
  // within 1 pixel or 2% of its radius), so a lid's edge among them can't pull it; the same draws
  // every time (a fixed generator).
  {
    std::uint64_t state = 0x9E3779B97F4A7C15ull;
    auto next = [&](std::size_t n) {
      state = state * 6364136223846793005ull + 1442695040888963407ull;
      return static_cast<std::size_t>((state >> 33) % n);
    };
    int best = -1;
    // No circle much bigger than the points' spread: three nearly collinear points make huge ones
    // that, with a tolerance in proportion, would hold every point.
    double minx = p[0].x, maxx = p[0].x, miny = p[0].y, maxy = p[0].y;
    for (const Pt& q : p) {
      minx = std::min(minx, q.x);
      maxx = std::max(maxx, q.x);
      miny = std::min(miny, q.y);
      maxy = std::max(maxy, q.y);
    }
    spread = std::hypot(maxx - minx, maxy - miny);
    for (int it = 0; it < 200; ++it) {
      double x = 0, y = 0, rr = 0;
      if (!circle3(p[next(p.size())], p[next(p.size())], p[next(p.size())], x, y, rr)) continue;
      if (rr < 1.0 || rr > 2.0 * spread) continue;
      const double tol = std::max(1.0, 0.02 * rr);
      int count = 0;
      for (const Pt& q : p) count += std::abs(std::hypot(q.x - x, q.y - y) - rr) < tol;
      if (count > best) {
        best = count;
        cx = x;
        cy = y;
        r = rr;
      }
    }
    if (best < 12) return false;
    const double tol = std::max(1.0, 0.02 * r);
    for (std::size_t i = 0; i < p.size(); ++i)
      wts[i] = std::abs(std::hypot(p[i].x - cx, p[i].y - cy) - r) < 2 * tol ? 1.0 : 0.0;
  }
  for (int round = 0; round < 4; ++round) {
    geometric(p, wts, cx, cy, r);
    absres.clear();
    for (std::size_t i = 0; i < p.size(); ++i) {
      res[i] = std::hypot(p[i].x - cx, p[i].y - cy) - r;
      absres.push_back(std::abs(res[i]));
    }
    const double scale = 1.4826 * median_of(absres) + 0.2;
    int kept = 0;
    for (std::size_t i = 0; i < p.size(); ++i) {
      const double u = res[i] / (4.685 * scale);
      wts[i] = std::abs(u) < 1 ? (1 - u * u) * (1 - u * u) : 0.0;
      kept += wts[i] > 0;
    }
    if (kept < 12) return false;
  }
  if (!(r > 0) || r > 2.0 * spread || !std::isfinite(cx) || !std::isfinite(cy)) return false;  // ran away
  double ss = 0;
  int n = 0;
  std::array<bool, 72> bins{};
  for (std::size_t i = 0; i < p.size(); ++i) {
    if (wts[i] <= 0) continue;
    const double d = std::hypot(p[i].x - cx, p[i].y - cy) - r;
    ss += d * d;
    ++n;
    double a = std::atan2(p[i].y - cy, p[i].x - cx) * 180.0 / 3.14159265358979323846;
    if (a < 0) a += 360.0;
    bins[static_cast<std::size_t>(std::min(71, static_cast<int>(a / 5.0)))] = true;
  }
  out = {cx, cy, r, n, std::sqrt(ss / n), 5.0 * static_cast<double>(std::count(bins.begin(), bins.end(), true))};
  return true;
}

bool robust_center(const std::vector<Pt>& p, double R, Pt start, Circle& out) {
  if (p.size() < 12 || !(R > 0)) return false;
  double cx = start.x, cy = start.y;
  std::vector<double> wts(p.size()), res(p.size()), absres;
  // To start, the points near the circle at the start.
  for (std::size_t i = 0; i < p.size(); ++i)
    wts[i] = std::abs(std::hypot(p[i].x - cx, p[i].y - cy) - R) < 0.15 * R ? 1.0 : 0.0;
  for (int round = 0; round < 5; ++round) {
    for (int it = 0; it < 6; ++it) {  // Gauss-Newton on the center
      double a = 0, b = 0, c = 0, gx = 0, gy = 0;
      for (std::size_t i = 0; i < p.size(); ++i) {
        if (wts[i] <= 0) continue;
        const double dx = p[i].x - cx, dy = p[i].y - cy, n = std::hypot(dx, dy);
        if (n < 1e-9) continue;
        const double jx = -dx / n, jy = -dy / n, r = n - R;
        a += wts[i] * jx * jx;
        b += wts[i] * jx * jy;
        c += wts[i] * jy * jy;
        gx += wts[i] * jx * r;
        gy += wts[i] * jy * r;
      }
      const double det = a * c - b * b;
      if (std::abs(det) < 1e-12) return false;
      cx -= (c * gx - b * gy) / det;
      cy -= (a * gy - b * gx) / det;
    }
    absres.clear();
    for (std::size_t i = 0; i < p.size(); ++i) {
      res[i] = std::hypot(p[i].x - cx, p[i].y - cy) - R;
      if (wts[i] > 0) absres.push_back(std::abs(res[i]));
    }
    if (absres.size() < 12) return false;
    const double scale = 1.4826 * median_of(absres) + 0.2;
    int kept = 0;
    for (std::size_t i = 0; i < p.size(); ++i) {
      const double u = res[i] / (4.685 * scale);
      wts[i] = std::abs(u) < 1 ? (1 - u * u) * (1 - u * u) : 0.0;
      kept += wts[i] > 0;
    }
    if (kept < 12) return false;
  }
  double ss = 0;
  int n = 0;
  std::array<bool, 72> bins{};
  for (std::size_t i = 0; i < p.size(); ++i) {
    if (wts[i] <= 0) continue;
    ss += res[i] * res[i];
    ++n;
    double a = std::atan2(p[i].y - cy, p[i].x - cx) * 180.0 / 3.14159265358979323846;
    if (a < 0) a += 360.0;
    bins[static_cast<std::size_t>(std::min(71, static_cast<int>(a / 5.0)))] = true;
  }
  out = {cx, cy, R, n, std::sqrt(ss / n), 5.0 * static_cast<double>(std::count(bins.begin(), bins.end(), true))};
  return std::isfinite(cx) && std::isfinite(cy);
}

void to_reference(const EyeCorners& now, const EyeCorners& ref, double& x, double& y) {
  const double dx = x - now.x, dy = y - now.y;
  const double turn = ref.angle - now.angle, scale = ref.length / now.length;
  x = ref.x + scale * (std::cos(turn) * dx - std::sin(turn) * dy);
  y = ref.y + scale * (std::sin(turn) * dx + std::cos(turn) * dy);
}

bool find_dark_disc(const std::uint8_t* gray, int w, int h, int stride, const std::vector<double>& radii, Pt& center,
                    double& radius, Box within) {
  if (within.x1 <= within.x0 || within.y1 <= within.y0)
    within = {0.0, 0.0, static_cast<double>(w), static_cast<double>(h)};
  // A quarter-size copy (4 x 4 means), then an integral image for disc and ring means by sampling.
  const int sw = w / 4, sh = h / 4;
  if (sw < 8 || sh < 8) return false;
  std::vector<float> small(static_cast<std::size_t>(sw) * static_cast<std::size_t>(sh));
  for (int y = 0; y < sh; ++y) {
    for (int x = 0; x < sw; ++x) {
      int s = 0;
      for (int dy = 0; dy < 4; ++dy) {
        const std::uint8_t* row = gray + static_cast<std::ptrdiff_t>(4 * y + dy) * stride + 4 * x;
        s += row[0] + row[1] + row[2] + row[3];
      }
      small[static_cast<std::size_t>(y) * static_cast<std::size_t>(sw) + static_cast<std::size_t>(x)] =
          static_cast<float>(s) / 16.0F;
    }
  }
  double best = -1e9;
  bool found = false;
  for (double R : radii) {
    const double rs = R / 4.0;
    if (rs < 2.0) continue;
    // Offsets of a disc and a ring, sampled on the quarter-size grid.
    std::vector<std::array<int, 2>> disc, ring;
    const int reach = static_cast<int>(std::ceil(1.6 * rs));
    for (int dy = -reach; dy <= reach; ++dy) {
      for (int dx = -reach; dx <= reach; ++dx) {
        const double d = std::hypot(dx, dy);
        if (d <= 0.75 * rs)
          disc.push_back({dx, dy});
        else if (d >= 1.15 * rs && d <= 1.6 * rs)
          ring.push_back({dx, dy});
      }
    }
    if (disc.empty() || ring.empty()) continue;
    const int step = std::max(1, static_cast<int>(rs / 6.0));
    const int ylo = std::max(reach, static_cast<int>(within.y0 / 4)),
              yhi = std::min(sh - reach, static_cast<int>(within.y1 / 4));
    const int xlo = std::max(reach, static_cast<int>(within.x0 / 4)),
              xhi = std::min(sw - reach, static_cast<int>(within.x1 / 4));
    for (int y = ylo; y < yhi; y += step) {
      for (int x = xlo; x < xhi; x += step) {
        double sd = 0, sr = 0;
        for (const auto& o : disc)
          sd += small[static_cast<std::size_t>(y + o[1]) * static_cast<std::size_t>(sw) +
                      static_cast<std::size_t>(x + o[0])];
        for (const auto& o : ring)
          sr += small[static_cast<std::size_t>(y + o[1]) * static_cast<std::size_t>(sw) +
                      static_cast<std::size_t>(x + o[0])];
        const double score = sr / static_cast<double>(ring.size()) - sd / static_cast<double>(disc.size());
        if (score > best) {
          best = score;
          center = {4.0 * x + 1.5, 4.0 * y + 1.5};
          radius = R;
          found = true;
        }
      }
    }
  }
  return found && best > 5.0;
}

}  // namespace sam
}  // namespace oi
