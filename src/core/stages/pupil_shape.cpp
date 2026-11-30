// The pupil's shape as harmonics of its radius (pupil_shape.hpp, D534).
#include "openiris/pupil_shape.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

#include "openiris/glint_search.hpp"

namespace oi {

namespace {

// The prior's default (PupilShapePrior): 0.8 at order 2 (a spread of 1.1 px, 0.05 mm at the scale the defaults were made at),
// from a sweep on a synthetic pupil with a lid over it
// (96 % of a real ellipticity kept when the whole edge is seen, the center within 0.8, 1.5 and 2.6 px at radius
// 34 with a lid over 15, 30 and 45 % of the diameter; with no prior, four harmonics in a lid-sized gap go wild),
// growing as k⁴: a spread of r0 / k², the amplitude a convex curve allows, so the higher orders, which only make
// the curve wobble, cost much more.
// The robust weights' tuning (Huber's 1.345 σ) and the least scale: the rays' own resolution, px.
constexpr double kHuber = 1.345;
constexpr double kLeastScale = 0.5;
constexpr int kReweights = 3;     // reweighted fits after the first
constexpr int kCenterMoves = 2;   // times the center is moved to where order 1 vanishes
constexpr int kLeastSeen = 6;     // rays: the center, the size and an ellipse, and one more

struct Ray {
  double theta, r;
};

// Solves the symmetric positive definite system m c = y (size n, row-major) in place by Cholesky.
bool solve(std::vector<double>& m, std::vector<double>& y, int n) {
  for (int j = 0; j < n; ++j) {
    double d = m[static_cast<std::size_t>(j * n + j)];
    for (int k = 0; k < j; ++k) d -= m[static_cast<std::size_t>(j * n + k)] * m[static_cast<std::size_t>(j * n + k)];
    if (!(d > 1e-12)) return false;
    d = std::sqrt(d);
    m[static_cast<std::size_t>(j * n + j)] = d;
    for (int i = j + 1; i < n; ++i) {
      double s = m[static_cast<std::size_t>(i * n + j)];
      for (int k = 0; k < j; ++k) s -= m[static_cast<std::size_t>(i * n + k)] * m[static_cast<std::size_t>(j * n + k)];
      m[static_cast<std::size_t>(i * n + j)] = s / d;
    }
  }
  for (int i = 0; i < n; ++i) {
    double s = y[static_cast<std::size_t>(i)];
    for (int k = 0; k < i; ++k) s -= m[static_cast<std::size_t>(i * n + k)] * y[static_cast<std::size_t>(k)];
    y[static_cast<std::size_t>(i)] = s / m[static_cast<std::size_t>(i * n + i)];
  }
  for (int i = n - 1; i >= 0; --i) {
    double s = y[static_cast<std::size_t>(i)];
    for (int k = i + 1; k < n; ++k) s -= m[static_cast<std::size_t>(k * n + i)] * y[static_cast<std::size_t>(k)];
    y[static_cast<std::size_t>(i)] = s / m[static_cast<std::size_t>(i * n + i)];
  }
  return true;
}

// The coefficients [r0, a1, b1, a2, b2, …] of the penalized weighted least squares to the rays.
bool fit(const std::vector<Ray>& rays, const std::vector<double>& w, int orders, double penalty, double exponent,
         std::vector<double>& c) {
  const int np = 1 + 2 * orders;
  std::vector<double> m(static_cast<std::size_t>(np * np), 0.0), y(static_cast<std::size_t>(np), 0.0), row(static_cast<std::size_t>(np));
  for (std::size_t i = 0; i < rays.size(); ++i) {
    row[0] = 1.0;
    for (int k = 1; k <= orders; ++k) {
      row[static_cast<std::size_t>(2 * k - 1)] = std::cos(k * rays[i].theta);
      row[static_cast<std::size_t>(2 * k)] = std::sin(k * rays[i].theta);
    }
    for (int p = 0; p < np; ++p) {
      const double wp = w[i] * row[static_cast<std::size_t>(p)];
      y[static_cast<std::size_t>(p)] += wp * rays[i].r;
      for (int q = 0; q <= p; ++q) m[static_cast<std::size_t>(p * np + q)] += wp * row[static_cast<std::size_t>(q)];
    }
  }
  for (int k = 2; k <= orders; ++k) {
    const double lam = penalty * std::pow(k / 2.0, exponent);
    m[static_cast<std::size_t>((2 * k - 1) * np + 2 * k - 1)] += lam;
    m[static_cast<std::size_t>(2 * k * np + 2 * k)] += lam;
  }
  c = y;
  return solve(m, c, np);
}

double value_at(const std::vector<double>& c, int orders, double theta) {
  double r = c[0];
  for (int k = 1; k <= orders; ++k) {
    r += c[static_cast<std::size_t>(2 * k - 1)] * std::cos(k * theta) + c[static_cast<std::size_t>(2 * k)] * std::sin(k * theta);
  }
  return r;
}

// Whether the curve r0 + Σ (c cos kθ + s sin kθ) (coefficients as `fit` gives them, orders from 1) stays
// above 0 and never turns the wrong way. Curvature has the sign of r² + 2r'² − r r''.
void check_curve(const std::vector<double>& c, int orders, bool& positive, bool& convex) {
  positive = convex = true;
  constexpr int kSamples = 180;
  for (int s = 0; s < kSamples; ++s) {
    const double t = kTwoPi * s / kSamples;
    double r = c[0], d1 = 0, d2 = 0;
    for (int k = 1; k <= orders; ++k) {
      const double ca = c[static_cast<std::size_t>(2 * k - 1)], cb = c[static_cast<std::size_t>(2 * k)];
      const double cs = std::cos(k * t), sn = std::sin(k * t);
      r += ca * cs + cb * sn;
      d1 += k * (-ca * sn + cb * cs);
      d2 += -k * k * (ca * cs + cb * sn);
    }
    if (!(r > 0)) positive = false;
    if (r * r + 2 * d1 * d1 - r * d2 < 0) convex = false;
  }
}

double median_of(std::vector<double> v) {
  const auto mid = v.begin() + static_cast<std::ptrdiff_t>(v.size() / 2);
  std::nth_element(v.begin(), mid, v.end());
  return *mid;
}

}  // namespace

PupilShapePrior pupil_shape_prior(double spread_mm, double exponent, double mm_per_px) {
  PupilShapePrior prior;
  prior.exponent = exponent;
  if (const double spread = px_at_eye(spread_mm, mm_per_px); spread > 0) prior.order2 = 1.0 / (spread * spread);
  return prior;
}

double PupilShapeFit::radius_at(double theta) const {
  double r = radius;
  for (int k = 0; k < terms; ++k) {
    const double order = k + 2;
    r += a[static_cast<std::size_t>(k)] * std::cos(order * theta) + b[static_cast<std::size_t>(k)] * std::sin(order * theta);
  }
  return r;
}

PupilShapeFit fit_pupil_shape(double cx, double cy, const float* radii, int n, int terms, const PupilShapePrior& prior) {
  PupilShapeFit out;
  terms = std::clamp(terms, 1, kMaxShapeTerms);
  const int orders = terms + 1;
  // The seen edge points, in the image: they stay put while the center moves.
  std::vector<double> px, py;
  for (int i = 0; i < n; ++i) {
    if (std::isnan(radii[i]) || !(radii[i] > 0)) continue;
    const double t = kTwoPi * i / n;
    px.push_back(cx + radii[i] * std::cos(t));
    py.push_back(cy + radii[i] * std::sin(t));
  }
  const int seen = static_cast<int>(px.size());
  if (seen < kLeastSeen) return out;

  const double penalty = prior.order2 * n / 32.0;
  double ox = cx, oy = cy;
  std::vector<Ray> rays(static_cast<std::size_t>(seen));
  std::vector<double> w(static_cast<std::size_t>(seen)), c, e(static_cast<std::size_t>(seen));
  auto around_center = [&] {
    for (int i = 0; i < seen; ++i) {
      const double dx = px[static_cast<std::size_t>(i)] - ox, dy = py[static_cast<std::size_t>(i)] - oy;
      rays[static_cast<std::size_t>(i)] = {std::atan2(dy, dx), std::hypot(dx, dy)};
    }
  };
  // One fit about the current center: plain, then reweighted so the rays far from the rest count less.
  auto robust_fit = [&] {
    std::fill(w.begin(), w.end(), 1.0);
    for (int it = 0; it <= kReweights; ++it) {
      if (!fit(rays, w, orders, penalty, prior.exponent, c)) return false;
      if (it == kReweights) break;
      for (int i = 0; i < seen; ++i) e[static_cast<std::size_t>(i)] = std::abs(rays[static_cast<std::size_t>(i)].r - value_at(c, orders, rays[static_cast<std::size_t>(i)].theta));
      const double scale = std::max(kLeastScale, 1.4826 * median_of(e));
      const double limit = kHuber * scale;
      for (int i = 0; i < seen; ++i) w[static_cast<std::size_t>(i)] = e[static_cast<std::size_t>(i)] <= limit ? 1.0 : limit / e[static_cast<std::size_t>(i)];
    }
    return true;
  };
  for (int move = 0; move <= kCenterMoves; ++move) {
    around_center();
    if (!robust_fit()) return out;
    if (move == kCenterMoves) break;
    ox += c[1];  // order 1 is the center's offset: a shifted circle
    oy += c[2];
  }

  out.fitted = true;
  out.center = {ox, oy};
  out.radius = c[0];
  out.terms = terms;
  for (int k = 0; k < terms; ++k) {
    out.a[static_cast<std::size_t>(k)] = c[static_cast<std::size_t>(2 * (k + 2) - 1)];
    out.b[static_cast<std::size_t>(k)] = c[static_cast<std::size_t>(2 * (k + 2))];
  }
  for (int i = 0; i < seen; ++i) out.rejected += w[static_cast<std::size_t>(i)] < 0.5 ? 1 : 0;

  // The longest stretch no ray saw: the longest run of unseen rays around the circle, in the angle
  // they are apart (every ray seen: none), as the radial shape was cast, whatever the center moved to.
  {
    int longest = 0, run = 0;
    for (int i = 0; i < 2 * n; ++i) {  // twice around, so a run across the start is whole
      const bool unseen = std::isnan(radii[i % n]) || !(radii[i % n] > 0);
      run = unseen ? run + 1 : 0;
      longest = std::max(longest, std::min(run, n));
    }
    out.gap = 360.0 * longest / n;
  }

  // Positive and convex, on the curve as stored (order 1 dropped: it is ~0 about the center).
  {
    std::vector<double> stored(static_cast<std::size_t>(1 + 2 * orders), 0.0);
    stored[0] = out.radius;
    for (int k = 0; k < terms; ++k) {
      stored[static_cast<std::size_t>(2 * (k + 2) - 1)] = out.a[static_cast<std::size_t>(k)];
      stored[static_cast<std::size_t>(2 * (k + 2))] = out.b[static_cast<std::size_t>(k)];
    }
    check_curve(stored, orders, out.positive, out.convex);
  }
  return out;
}

int hide_rays_at_lids(double cx, double cy, float* radii, int n, const Point* outline, int count, double margin) {
  if (count < 3) return 0;
  int hidden = 0;
  for (int i = 0; i < n; ++i) {
    if (std::isnan(radii[i])) continue;
    const double t = kTwoPi * i / n;
    const double x = cx + radii[i] * std::cos(t), y = cy + radii[i] * std::sin(t);
    bool inside = false;
    double nearest = std::numeric_limits<double>::infinity();
    for (int a = 0, b = count - 1; a < count; b = a++) {
      const Point& p = outline[a];
      const Point& q = outline[b];
      if ((p.y > y) != (q.y > y) && x < (q.x - p.x) * (y - p.y) / (q.y - p.y) + p.x) inside = !inside;
      // The distance to the segment p q.
      const double dx = q.x - p.x, dy = q.y - p.y, len2 = dx * dx + dy * dy;
      const double u = len2 > 0 ? std::clamp(((x - p.x) * dx + (y - p.y) * dy) / len2, 0.0, 1.0) : 0.0;
      nearest = std::min(nearest, std::hypot(x - (p.x + u * dx), y - (p.y + u * dy)));
    }
    if (!inside || nearest < margin) {
      radii[i] = std::numeric_limits<float>::quiet_NaN();
      ++hidden;
    }
  }
  return hidden;
}

}  // namespace oi
