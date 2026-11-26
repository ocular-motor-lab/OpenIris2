#include "openiris/regression.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>

namespace oi {

namespace {

constexpr double kNan = std::numeric_limits<double>::quiet_NaN();

void expand(const double* z, int n, const RegressionTerms& t, double* out) {
  int k = 0;
  for (int i = 0; i < n; ++i) out[k++] = z[i];
  if (t.quadratic) {
    for (int i = 0; i < n; ++i) out[k++] = z[i] * z[i];
  }
  if (t.cubic) {
    for (int i = 0; i < n; ++i) out[k++] = z[i] * z[i] * z[i];
  }
  if (t.interactions) {
    for (int i = 0; i < n; ++i) {
      for (int j = i + 1; j < n; ++j) out[k++] = z[i] * z[j];
    }
  }
}

// Solves the symmetric positive definite system M x = b for two right-hand sides, by Cholesky.
bool solve2(std::vector<double> m, int n, const std::vector<double>& b1, const std::vector<double>& b2,
            std::vector<double>& x1, std::vector<double>& x2) {
  const auto N = static_cast<std::size_t>(n);
  for (std::size_t i = 0; i < N; ++i) {
    for (std::size_t j = 0; j <= i; ++j) {
      double s = m[i * N + j];
      for (std::size_t k = 0; k < j; ++k) s -= m[i * N + k] * m[j * N + k];
      if (i == j) {
        if (!(s > 0)) return false;
        m[i * N + i] = std::sqrt(s);
      } else {
        m[i * N + j] = s / m[j * N + j];
      }
    }
  }
  auto solve = [&](const std::vector<double>& b, std::vector<double>& x) {
    std::vector<double> y(N);
    for (std::size_t i = 0; i < N; ++i) {
      double s = b[i];
      for (std::size_t k = 0; k < i; ++k) s -= m[i * N + k] * y[k];
      y[i] = s / m[i * N + i];
    }
    x.assign(N, 0.0);
    for (std::size_t i = N; i-- > 0;) {
      double s = y[i];
      for (std::size_t k = i + 1; k < N; ++k) s -= m[k * N + i] * x[k];
      x[i] = s / m[i * N + i];
    }
  };
  solve(b1, x1);
  solve(b2, x2);
  return true;
}

// Sums over the rows of one group: the normal equations' pieces, and the group's mean features and
// target (the left-out error compares the group's mean prediction with its target).
struct GroupSums {
  std::vector<double> a, bh, bv;  // P x P, P, P
  std::vector<double> mean_phi;   // P
  double th = 0, tv = 0, w = 0;
  double tth = 0, ttv = 0;  // the targets' weighted sums of squares (the left-out error by row)
};

}  // namespace

int regression_features(int inputs, const RegressionTerms& t) {
  return inputs * (1 + (t.quadratic ? 1 : 0) + (t.cubic ? 1 : 0)) + (t.interactions ? inputs * (inputs - 1) / 2 : 0);
}

std::string regression_terms_text(const RegressionTerms& t) {
  std::vector<const char*> parts{"linear"};
  if (t.quadratic) parts.push_back("quadratic");
  if (t.cubic) parts.push_back("cubic");
  if (t.interactions) parts.push_back("interactions");
  std::string out;
  for (std::size_t i = 0; i < parts.size(); ++i) {
    out += i == 0 ? "" : i + 1 == parts.size() ? " and " : ", ";
    out += parts[i];
  }
  return out;
}

void RegressionFit::predict(const double* x, double& h, double& v, std::vector<double>& work) const {
  const int p = features();
  if (static_cast<int>(work.size()) < p + inputs) work.resize(static_cast<std::size_t>(p + inputs));
  double* z = work.data() + p;
  for (int i = 0; i < inputs; ++i) z[i] = (x[i] - mean[static_cast<std::size_t>(i)]) / scale[static_cast<std::size_t>(i)];
  expand(z, inputs, terms, work.data());
  h = b_h;
  v = b_v;
  for (int k = 0; k < p; ++k) {
    h += coef_h[static_cast<std::size_t>(k)] * work[static_cast<std::size_t>(k)];
    v += coef_v[static_cast<std::size_t>(k)] * work[static_cast<std::size_t>(k)];
  }
}

RegressionFit fit_regression(const std::vector<RegressionRow>& rows, const RegressionOptions& options) {
  RegressionFit fit;
  if (rows.size() < 2) {
    fit.why = "too few frames (" + std::to_string(rows.size()) + ")";
    return fit;
  }
  const int n = static_cast<int>(rows[0].x.size());
  if (n == 0) {
    fit.why = "no inputs";
    return fit;
  }
  for (const auto& r : rows) {
    if (static_cast<int>(r.x.size()) != n) {
      fit.why = "rows with different numbers of inputs";
      return fit;
    }
  }
  const auto N = static_cast<std::size_t>(n);
  fit.inputs = n;
  fit.intercept = options.intercept;
  fit.rows = static_cast<int>(rows.size());

  // Standardize: weighted mean and SD of each input.
  fit.mean.assign(N, 0.0);
  fit.scale.assign(N, 1.0);
  double wsum = 0;
  for (const auto& r : rows) wsum += r.w + options.weight_eps;
  if (!(wsum > 0)) {
    fit.why = "every frame has weight 0";
    return fit;
  }
  if (options.standardize) {
    for (const auto& r : rows) {
      for (std::size_t i = 0; i < N; ++i) fit.mean[i] += (r.w + options.weight_eps) * r.x[i];
    }
    for (auto& m : fit.mean) m /= wsum;
    std::vector<double> var(N, 0.0);
    for (const auto& r : rows) {
      for (std::size_t i = 0; i < N; ++i) var[i] += (r.w + options.weight_eps) * std::pow(r.x[i] - fit.mean[i], 2);
    }
    for (std::size_t i = 0; i < N; ++i) {
      const double sd = std::sqrt(var[i] / wsum);
      fit.scale[i] = sd > 1e-12 ? sd : 1.0;
    }
  }

  std::map<int, std::size_t> group_index;
  for (const auto& r : rows) group_index.emplace(r.group, group_index.size());
  const std::size_t G = group_index.size();
  fit.groups = static_cast<int>(G);
  fit.terms = n <= options.max_terms_inputs ? options.terms : RegressionTerms{};
  for (const auto& shift : options.invariant_shifts) {
    if (shift.size() != N) {
      fit.why = "a shift with a different number of inputs";
      return fit;
    }
  }

  // The groups' sums: the normal equations' pieces, with the rule's penalty (when shifts are
  // given) in each row's group, so a group left out takes its own share of it along.
  const int p = regression_features(n, fit.terms);
  const int P = p + (options.intercept ? 1 : 0);
  const auto PP = static_cast<std::size_t>(P);
  const std::size_t off = options.intercept ? 1 : 0;
  std::vector<GroupSums> sums(G);
  for (auto& g : sums) {
    g.a.assign(PP * PP, 0.0);
    g.bh.assign(PP, 0.0);
    g.bv.assign(PP, 0.0);
    g.mean_phi.assign(PP, 0.0);
  }
  std::vector<double> z(N), zs(N), phi(PP), phi_s(PP), d(PP);
  for (const auto& r : rows) {
    GroupSums& g = sums[group_index[r.group]];
    for (std::size_t i = 0; i < N; ++i) z[i] = (r.x[i] - fit.mean[i]) / fit.scale[i];
    if (options.intercept) phi[0] = 1.0;
    expand(z.data(), n, fit.terms, phi.data() + off);
    const double w = r.w + options.weight_eps;
    for (std::size_t i = 0; i < PP; ++i) {
      const double wi = w * phi[i];
      for (std::size_t j = i; j < PP; ++j) g.a[i * PP + j] += wi * phi[j];
      g.bh[i] += wi * r.h;
      g.bv[i] += wi * r.v;
      g.mean_phi[i] += wi;
    }
    g.th += w * r.h;
    g.tv += w * r.v;
    g.tth += w * r.h * r.h;
    g.ttv += w * r.v * r.v;
    g.w += w;
    // The rule: gaze shouldn't change under each shift, so (φ(x + s) − φ(x))·β is penalized.
    for (const auto& shift : options.invariant_shifts) {
      for (std::size_t i = 0; i < N; ++i) zs[i] = (r.x[i] + shift[i] - fit.mean[i]) / fit.scale[i];
      if (options.intercept) phi_s[0] = 1.0;
      expand(zs.data(), n, fit.terms, phi_s.data() + off);
      for (std::size_t i = 0; i < PP; ++i) d[i] = phi_s[i] - phi[i];
      for (std::size_t i = off; i < PP; ++i) {
        const double wi = w * d[i];
        for (std::size_t j = i; j < PP; ++j) g.a[i * PP + j] += wi * d[j];
      }
    }
  }
  for (auto& g : sums) {
    for (std::size_t i = 0; i < PP; ++i) {
      for (std::size_t j = 0; j < i; ++j) g.a[i * PP + j] = g.a[j * PP + i];
      g.mean_phi[i] /= g.w;
    }
    g.th /= g.w;
    g.tv /= g.w;
  }
  std::vector<double> total(PP * PP, 0.0), th(PP, 0.0), tv(PP, 0.0);
  for (const auto& g : sums) {
    for (std::size_t k = 0; k < PP * PP; ++k) total[k] += g.a[k];
    for (std::size_t k = 0; k < PP; ++k) {
      th[k] += g.bh[k];
      tv[k] += g.bv[k];
    }
  }

  // Every λ, each group left out in turn.
  struct Candidate {
    double lambda;
    double loo;
  };
  std::vector<Candidate> tried;
  for (const double lambda : options.lambdas) {
    double loo = kNan;
    if (G >= 3) {
      double e2 = 0, rows_w = 0;
      bool solved = true;
      std::vector<double> m(PP * PP), bh(PP), bv(PP), ch, cv;
      for (const auto& g : sums) {
        for (std::size_t k = 0; k < PP * PP; ++k) m[k] = total[k] - g.a[k];
        for (std::size_t k = 0; k < PP; ++k) {
          bh[k] = th[k] - g.bh[k];
          bv[k] = tv[k] - g.bv[k];
        }
        for (std::size_t i = off; i < PP; ++i) m[i * PP + i] += lambda;
        if (!solve2(m, P, bh, bv, ch, cv)) {
          solved = false;
          break;
        }
        if (options.loo_by_row) {
          // Σ w (φ·c − t)² over the group's rows, from its sums: cᵀAc − 2 c·b + Σ w t².
          double qh = 0, qv = 0;
          for (std::size_t i = 0; i < PP; ++i) {
            double ah = 0, av = 0;
            for (std::size_t j = 0; j < PP; ++j) {
              ah += g.a[i * PP + j] * ch[j];
              av += g.a[i * PP + j] * cv[j];
            }
            qh += ch[i] * (ah - 2 * g.bh[i]);
            qv += cv[i] * (av - 2 * g.bv[i]);
          }
          e2 += std::max(0.0, qh + g.tth) + std::max(0.0, qv + g.ttv);
          rows_w += g.w;
          continue;
        }
        double ph = 0, pv = 0;
        for (std::size_t k = 0; k < PP; ++k) {
          ph += g.mean_phi[k] * ch[k];
          pv += g.mean_phi[k] * cv[k];
        }
        e2 += std::pow(ph - g.th, 2) + std::pow(pv - g.tv, 2);
      }
      if (!solved) continue;
      loo = options.loo_by_row ? std::sqrt(e2 / rows_w) : std::sqrt(e2 / static_cast<double>(G));
    }
    tried.push_back({lambda, loo});
  }
  if (tried.empty()) {
    fit.why = "nothing could be fitted (the inputs don't vary)";
    return fit;
  }

  // The choice: the smallest left-out error; with too few groups to validate, λ = 1 if offered
  // (a fixed λ is used as given).
  const Candidate* best = nullptr;
  if (!std::isnan(tried.front().loo)) {
    for (const auto& c : tried) {
      if (!best || c.loo < best->loo) best = &c;
    }
  } else {
    for (const auto& c : tried) {
      if (!best || std::abs(std::log(c.lambda)) < std::abs(std::log(best->lambda))) best = &c;
    }
  }
  fit.lambda = best->lambda;
  fit.loo_error = best->loo;

  // The final fit, on every row.
  std::vector<double> m = total, ch, cv;
  for (std::size_t i = off; i < PP; ++i) m[i * PP + i] += fit.lambda;
  if (!solve2(m, P, th, tv, ch, cv)) {
    fit.why = "the fit is singular (the inputs don't vary with the targets)";
    return fit;
  }
  fit.b_h = options.intercept ? ch[0] : 0.0;
  fit.b_v = options.intercept ? cv[0] : 0.0;
  fit.coef_h.assign(ch.begin() + static_cast<std::ptrdiff_t>(off), ch.end());
  fit.coef_v.assign(cv.begin() + static_cast<std::ptrdiff_t>(off), cv.end());
  fit.ok = true;

  std::vector<double> work;
  double e2 = 0, wt = 0;
  for (const auto& r : rows) {
    double h = 0, v = 0;
    fit.predict(r.x.data(), h, v, work);
    const double w = r.w + options.weight_eps;
    e2 += w * (std::pow(h - r.h, 2) + std::pow(v - r.v, 2));
    wt += w;
  }
  fit.rms_error = std::sqrt(e2 / wt);
  return fit;
}

}  // namespace oi
