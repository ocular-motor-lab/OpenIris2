#include "openiris/prior_fit.hpp"

#include <algorithm>
#include <cmath>

namespace oi {

namespace {

/// Solves a·x = b (n × n, row-major) by Gaussian elimination with partial pivoting; false when
/// singular.
bool solve(std::vector<double> a, std::vector<double> b, std::vector<double>& x) {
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

}  // namespace

int parameter_index(const std::vector<PriorParameter>& params, const std::string& name) {
  for (std::size_t i = 0; i < params.size(); ++i) {
    if (params[i].name == name) return static_cast<int>(i);
  }
  return -1;
}

bool fit_with_priors(std::vector<PriorParameter>& params, const Residuals& residuals, int max_iterations) {
  const std::size_t n = params.size();
  std::vector<std::size_t> free;
  for (std::size_t i = 0; i < n; ++i) {
    if (!params[i].held()) free.push_back(i);
  }
  const std::size_t m = free.size();
  std::vector<double> values(n);
  for (std::size_t i = 0; i < n; ++i) values[i] = params[i].value;
  // Every residual, the data's then each prior's: z² near the mean (a normal of the prior's
  // width), growing only as ν log(1 + z²/ν) far from it (Student's t's tail), so clear data win.
  constexpr double kDegrees = 4.0;
  auto all = [&](const std::vector<double>& v, std::vector<double>& r) {
    if (!residuals(v, r)) return false;
    for (std::size_t i : free) {
      if (!std::isfinite(params[i].width)) continue;
      const double z = (v[i] - params[i].mean) / params[i].width;
      r.push_back(std::copysign(std::sqrt(kDegrees * std::log1p(z * z / kDegrees)), z));
    }
    return true;
  };
  auto cost = [](const std::vector<double>& r) {
    double c = 0;
    for (double x : r) c += x * x;
    return c;
  };
  std::vector<double> r;
  if (!all(values, r)) return false;
  double c = cost(r);
  // J (rows: residuals; columns: the free parameters), by central differences.
  std::vector<double> jac, rp, rm;
  auto jacobian = [&](const std::vector<double>& at, std::size_t rows) {
    jac.assign(rows * m, 0.0);
    for (std::size_t j = 0; j < m; ++j) {
      const std::size_t i = free[j];
      std::vector<double> plus = at, minus = at;
      plus[i] += params[i].step;
      minus[i] -= params[i].step;
      if (!all(plus, rp) || !all(minus, rm) || rp.size() != rows || rm.size() != rows) continue;  // its column stays 0
      for (std::size_t k = 0; k < rows; ++k) jac[k * m + j] = (rp[k] - rm[k]) / (2 * params[i].step);
    }
  };
  double lambda = 1e-3;
  for (int iteration = 0; iteration < max_iterations && m > 0; ++iteration) {
    jacobian(values, r.size());
    std::vector<double> a(m * m, 0.0), b(m, 0.0);
    for (std::size_t k = 0; k < r.size(); ++k) {
      for (std::size_t j = 0; j < m; ++j) {
        b[j] -= jac[k * m + j] * r[k];
        for (std::size_t l = 0; l < m; ++l) a[j * m + l] += jac[k * m + j] * jac[k * m + l];
      }
    }
    bool improved = false;
    double last_step = 0;
    while (lambda < 1e10) {
      std::vector<double> damped = a, delta;
      for (std::size_t j = 0; j < m; ++j) damped[j * m + j] += lambda * std::max(a[j * m + j], 1e-12);
      if (!solve(damped, b, delta)) {
        lambda *= 10;
        continue;
      }
      std::vector<double> next = values;
      for (std::size_t j = 0; j < m; ++j) {
        const std::size_t i = free[j];
        next[i] = std::clamp(values[i] + delta[j], params[i].lo, params[i].hi);
      }
      std::vector<double> rn;
      if (all(next, rn) && rn.size() == r.size()) {
        if (const double cn = cost(rn); cn < c) {
          last_step = 0;
          for (std::size_t j = 0; j < m; ++j) last_step = std::max(last_step, std::abs(delta[j]) / params[free[j]].step);
          const bool tiny_gain = c - cn < 1e-12 * std::max(1.0, c);
          values = std::move(next);
          r = std::move(rn);
          c = cn;
          lambda = std::max(lambda / 3, 1e-12);
          improved = true;
          if (tiny_gain) last_step = 0;
          break;
        }
      }
      lambda *= 4;
    }
    if (!improved || last_step < 1e-6) break;
  }
  // What's known of each free parameter after the fit: the posterior's covariance, (JᵀJ)⁻¹ with the
  // priors' rows in J.
  for (std::size_t i = 0; i < n; ++i) {
    params[i].value = values[i];
    params[i].spread = 0.0;
    params[i].from_data = 0.0;
  }
  if (m == 0) return true;
  jacobian(values, r.size());
  std::vector<double> a(m * m, 0.0);
  for (std::size_t k = 0; k < r.size(); ++k) {
    for (std::size_t j = 0; j < m; ++j) {
      for (std::size_t l = 0; l < m; ++l) a[j * m + l] += jac[k * m + j] * jac[k * m + l];
    }
  }
  for (std::size_t j = 0; j < m; ++j) {
    std::vector<double> e(m, 0.0), column;
    e[j] = 1.0;
    PriorParameter& p = params[free[j]];
    if (!solve(a, e, column) || !(column[j] > 0)) {
      // Nothing tells it apart: as unknown as the prior says.
      p.spread = std::isfinite(p.width) ? p.width : std::numeric_limits<double>::infinity();
      continue;
    }
    p.spread = std::sqrt(column[j]);
    p.from_data = std::isfinite(p.width) ? std::clamp(1.0 - (p.spread * p.spread) / (p.width * p.width), 0.0, 1.0) : 1.0;
  }
  return true;
}

}  // namespace oi
