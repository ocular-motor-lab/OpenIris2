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
constexpr int kLeastSeen = 6;  // rays: the center, the size and an ellipse, and one more
// The minimization stops when no parameter moves by more than kTolerance px in a step, or after kMostSteps steps.
// In the benchmark of issue 140 (400 elliptic pupils with noise, open and under lids over up to 45 % of the
// diameter, with and without a lash) it took 3 to 6 steps (95 %), 14 at most, and 4 steps gave the converged center
// within 0.002 px.
constexpr double kTolerance = 1e-3;
constexpr int kMostSteps = 8;
constexpr int kHalvings = 6;  // a step that raises the loss is halved, at most this many times

// Solves the symmetric positive definite system m c = y (size n, row-major, its lower triangle) in place by Cholesky.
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
  // The seen edge points, in the image: what the curve is fitted to, wherever its center goes.
  std::vector<double> px, py;
  for (int i = 0; i < n; ++i) {
    if (std::isnan(radii[i]) || !(radii[i] > 0)) continue;
    const double t = kTwoPi * i / n;
    px.push_back(cx + radii[i] * std::cos(t));
    py.push_back(cy + radii[i] * std::sin(t));
  }
  const int seen = static_cast<int>(px.size());
  if (seen < kLeastSeen) return out;

  // The parameters: the center (x, y), r0, then a_k and b_k for k = 2 … terms + 1; the prior's precision on each (none
  // on the center and the size). They start as a circle about where the rays were cast from.
  const int np = 3 + 2 * terms;
  std::vector<double> theta(static_cast<std::size_t>(np), 0.0), precision(static_cast<std::size_t>(np), 0.0);
  const double penalty = prior.order2 * n / 32.0;
  for (int k = 2; k <= terms + 1; ++k) {
    const double lam = penalty * std::pow(k / 2.0, prior.exponent);
    precision[static_cast<std::size_t>(2 * k - 1)] = precision[static_cast<std::size_t>(2 * k)] = lam;
  }
  theta[0] = cx;
  theta[1] = cy;
  for (int i = 0; i < seen; ++i) {
    theta[2] += std::hypot(px[static_cast<std::size_t>(i)] - cx, py[static_cast<std::size_t>(i)] - cy) / seen;
  }

  // Each point's residual, its distance from the center less the curve's radius at its angle about the center,
  // e = |p − c| − R(φ), at `t`; with `jacobian`, its derivatives too. cos kφ and sin kφ come from the point's own
  // direction by the multiple-angle recurrence: no trigonometric call.
  std::vector<double> e(static_cast<std::size_t>(seen)), jac(static_cast<std::size_t>(seen * np));
  auto residuals = [&](const std::vector<double>& t, bool jacobian) {
    for (int i = 0; i < seen; ++i) {
      const double dx = px[static_cast<std::size_t>(i)] - t[0], dy = py[static_cast<std::size_t>(i)] - t[1];
      const double rho = std::max(std::sqrt(dx * dx + dy * dy), 1e-9);
      const double c1 = dx / rho, s1 = dy / rho;
      double ck = c1, sk = s1, r = t[2], slope = 0;  // the curve's radius at φ, and its derivative in φ
      double* row = jac.data() + static_cast<std::size_t>(i * np);
      for (int k = 2; k <= terms + 1; ++k) {
        const double c = ck * c1 - sk * s1, s = sk * c1 + ck * s1;
        ck = c;
        sk = s;
        const double a = t[static_cast<std::size_t>(2 * k - 1)], b = t[static_cast<std::size_t>(2 * k)];
        r += a * ck + b * sk;
        slope += k * (b * ck - a * sk);
        if (jacobian) {
          row[2 * k - 1] = -ck;
          row[2 * k] = -sk;
        }
      }
      e[static_cast<std::size_t>(i)] = rho - r;
      if (jacobian) {
        row[0] = -c1 - slope * s1 / rho;  // moving the center shortens the distance and turns the angle
        row[1] = -s1 + slope * c1 / rho;
        row[2] = -1.0;
      }
    }
  };
  // The loss at `t` for Huber's threshold `limit`: each residual's square while it's within the threshold, growing
  // only linearly beyond it (twice Huber's ρ), and the prior.
  auto loss = [&](const std::vector<double>& t, double limit) {
    residuals(t, false);
    double sum = 0;
    for (int i = 0; i < seen; ++i) {
      const double a = std::abs(e[static_cast<std::size_t>(i)]);
      sum += a <= limit ? a * a : 2 * limit * a - limit * limit;
    }
    for (int j = 3; j < np; ++j) {
      sum += precision[static_cast<std::size_t>(j)] * t[static_cast<std::size_t>(j)] * t[static_cast<std::size_t>(j)];
    }
    return sum;
  };
  // Huber's threshold from the residuals as they are (their robust scale), and each point's weight under it: 1
  // within it, less beyond. Returns the threshold.
  std::vector<double> w(static_cast<std::size_t>(seen), 1.0), size(static_cast<std::size_t>(seen));
  auto weigh = [&] {
    for (int i = 0; i < seen; ++i) size[static_cast<std::size_t>(i)] = std::abs(e[static_cast<std::size_t>(i)]);
    const double limit = kHuber * std::max(kLeastScale, 1.4826 * median_of(size));
    for (int i = 0; i < seen; ++i) {
      const double a = size[static_cast<std::size_t>(i)];
      w[static_cast<std::size_t>(i)] = a <= limit ? 1.0 : limit / a;
    }
    return limit;
  };

  // Gauss-Newton on the loss with the weights of each step's residuals (iteratively reweighted least squares): the
  // center, the size and the shape together, until they stop moving.
  std::vector<double> m(static_cast<std::size_t>(np * np)), g(static_cast<std::size_t>(np)), next(static_cast<std::size_t>(np));
  for (int step = 0; step < kMostSteps; ++step) {
    residuals(theta, true);
    const double limit = weigh();
    // (Jᵀ W J + Λ) δ = −(Jᵀ W e + Λ θ)
    std::fill(m.begin(), m.end(), 0.0);
    std::fill(g.begin(), g.end(), 0.0);
    for (int i = 0; i < seen; ++i) {
      const double* row = jac.data() + static_cast<std::size_t>(i * np);
      for (int p = 0; p < np; ++p) {
        const double wp = w[static_cast<std::size_t>(i)] * row[p];
        g[static_cast<std::size_t>(p)] -= wp * e[static_cast<std::size_t>(i)];
        for (int q = 0; q <= p; ++q) m[static_cast<std::size_t>(p * np + q)] += wp * row[q];
      }
    }
    for (int j = 3; j < np; ++j) {
      m[static_cast<std::size_t>(j * np + j)] += precision[static_cast<std::size_t>(j)];
      g[static_cast<std::size_t>(j)] -= precision[static_cast<std::size_t>(j)] * theta[static_cast<std::size_t>(j)];
    }
    if (!solve(m, g, np)) return out;
    // The step, or a fraction of it if the whole would raise the loss; none if no fraction lowers it.
    const double before = loss(theta, limit);
    double fraction = 1.0;
    bool lower = false;
    for (int h = 0; h <= kHalvings && !lower; ++h) {
      for (int j = 0; j < np; ++j) {
        next[static_cast<std::size_t>(j)] = theta[static_cast<std::size_t>(j)] + fraction * g[static_cast<std::size_t>(j)];
      }
      lower = loss(next, limit) <= before;
      if (!lower) fraction *= 0.5;
    }
    if (!lower) break;
    double moved = 0;
    for (int j = 0; j < np; ++j) {
      moved = std::max(moved, std::abs(next[static_cast<std::size_t>(j)] - theta[static_cast<std::size_t>(j)]));
    }
    theta.swap(next);
    if (moved < kTolerance) break;
  }

  out.fitted = true;
  out.center = {theta[0], theta[1]};
  out.radius = theta[2];
  out.terms = terms;
  for (int k = 0; k < terms; ++k) {
    out.a[static_cast<std::size_t>(k)] = theta[static_cast<std::size_t>(2 * (k + 2) - 1)];
    out.b[static_cast<std::size_t>(k)] = theta[static_cast<std::size_t>(2 * (k + 2))];
  }
  // The rays the fitted curve gives less than half their say.
  residuals(theta, false);
  weigh();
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
