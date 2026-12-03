// What P1 and P4 can tell about an eye's optics (an experiment, 2026-12-02; no decision yet): the Jacobian of the images' places, as the renderer's ray
// tracer gives them, with respect to the cornea's and the lens's numbers, and how far the data narrows each against the population's width.
//
//   openiris2-dpi-optics [--noise PX]     the identifiability tables (below)
//   openiris2-dpi-optics fit [--noise PX]  the grid's fit on the ray tracer's truth: w free, w ~ 1, w = 1, P1 and P4 apart, and noisy grids
//   openiris2-dpi-optics paraxial          the four paraxial numbers' Jacobian, and the size of a decentered or tilted lens
//
// The parameters (EyeSurfaces' own): the anterior cornea's radius and its center's distance from the rest center B, the lens's depth behind the apex, its
// thickness, its two radii. Observables per condition: P1 and P4 of each light, px. Conditions: a grid of gaze targets (the head and the lights still), the
// head moved (the lights and the camera in the world), more lights. Free: P1's and P4's zero (a constant, x and y), and in a head-shift scenario a common
// translation of both per head place. Rows are in px over `--noise` (0.1 px: DPI's kTargetPx), columns in prior widths: what comes out is, per direction in
// the parameters, how many prior widths of information the data give (above 1: the data narrow it below the prior).
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "openiris/eye_population.hpp"
#include "openiris/eye_surfaces.hpp"
#include "openiris/rendered_eye.hpp"

using namespace oi;

namespace {

constexpr int kN = 6;
const char* const kNames[kN] = {"cornea r1", "cornea ctr c1", "lens depth", "lens thick", "lens front r", "lens back r"};

struct Prior {
  std::array<double, kN> mean{}, sd{};
};

/// The renderer's surfaces for the numbers th (mm), the rest as an eye population's (Le Grand's) globe gives them.
EyeSurfaces surfaces_of(const EyeSurfaces& base, const std::array<double, kN>& th) {
  EyeSurfaces g = base;
  const EyeSurfaces le;
  g.r1 = th[0];
  g.c1 = th[1];
  const double apex = g.c1 + g.r1;
  g.iris_x = apex - th[2];
  const double thickness_cornea = ((le.c1 + le.r1) - (le.c2 + le.r2)) * (g.r1 / le.r1);
  const double posterior_apex = apex - thickness_cornea;
  g.c2 = (g.iris_x * g.iris_x + g.iris_r * g.iris_r - posterior_apex * posterior_apex) / (2.0 * (g.iris_x - posterior_apex));
  g.r2 = posterior_apex - g.c2;
  g.r3 = th[4];
  g.c3 = g.iris_x - g.r3;
  g.r4 = th[5];
  g.c4 = g.iris_x - th[3] + g.r4;
  g.limbus_x = g.c1 + std::sqrt(g.r1 * g.r1 - g.limbus_r * g.limbus_r);
  return g;
}

struct Condition {
  double h = 0, v = 0;          ///< gaze, deg
  double head_x = 0, head_y = 0, head_z = 0;  ///< mm
  int place = 0;                ///< which head place (0: the base)
};

struct Setup {
  RenderedLights lights = RenderedLights::One;
  int cam = 0;
  Eye eye = Eye::Left;
};

struct Row {
  double value = 0;
  int kind = 0;   ///< 0 P1 x, 1 P1 y, 2 P4 x, 3 P4 y
  int light = 0;
  int cond = 0;
};

/// The images' places for every condition: P1 and P4 of each light; false when one isn't there.
bool observe(const EyeSurfaces& g, const Setup& s, const std::vector<Condition>& conds, std::vector<Row>& rows, double* mm_per_px = nullptr) {
  rows.clear();
  for (std::size_t c = 0; c < conds.size(); ++c) {
    RenderedEyeParams p;
    p.setup = RenderedSetup::Dpi;
    p.lights = s.lights;
    p.geometry = g;
    p.torsion = 0.0;
    p.head_x = conds[c].head_x;
    p.head_y = conds[c].head_y;
    p.head_z = conds[c].head_z;
    const RenderedEyeState st = rendered_eye_looking(s.eye, 0.0, conds[c].h, conds[c].v, p);
    const RenderedEyeTruth t = rendered_eye_truth(p, s.cam, s.eye, st);
    if (mm_per_px && c == 0) *mm_per_px = t.mm_per_px;
    for (int j = 0; j < t.leds; ++j) {
      const PurkinjeImage& q1 = t.purkinje[static_cast<std::size_t>(j)][0];
      const PurkinjeImage& q4 = t.purkinje[static_cast<std::size_t>(j)][3];
      if (!q1.found || !q4.found) return false;
      rows.push_back({q1.x, 0, j, static_cast<int>(c)});
      rows.push_back({q1.y, 1, j, static_cast<int>(c)});
      rows.push_back({q4.x, 2, j, static_cast<int>(c)});
      rows.push_back({q4.y, 3, j, static_cast<int>(c)});
    }
  }
  return true;
}

using Mat = std::vector<std::vector<double>>;

/// Solves a x = b (a is n × n, destroyed) by Gaussian elimination with pivoting; b may have several columns.
bool solve(Mat a, Mat b, Mat& x) {
  const int n = static_cast<int>(a.size());
  for (int c = 0; c < n; ++c) {
    int pivot = c;
    for (int r = c + 1; r < n; ++r) {
      if (std::abs(a[r][c]) > std::abs(a[pivot][c])) pivot = r;
    }
    if (std::abs(a[pivot][c]) < 1e-300) return false;
    std::swap(a[c], a[pivot]);
    std::swap(b[c], b[pivot]);
    for (int r = 0; r < n; ++r) {
      if (r == c) continue;
      const double f = a[r][c] / a[c][c];
      if (f == 0) continue;
      for (std::size_t k = 0; k < a[r].size(); ++k) a[r][k] -= f * a[c][k];
      for (std::size_t k = 0; k < b[r].size(); ++k) b[r][k] -= f * b[c][k];
    }
  }
  x = b;
  for (int r = 0; r < n; ++r)
    for (auto& v : x[r]) v /= a[r][r];
  return true;
}

/// Eigenvalues (descending) and vectors (columns of v) of the symmetric a, by Jacobi's rotations.
void eigen(Mat a, std::vector<double>& w, Mat& v) {
  const int n = static_cast<int>(a.size());
  v.assign(n, std::vector<double>(n, 0.0));
  for (int i = 0; i < n; ++i) v[i][i] = 1.0;
  for (int sweep = 0; sweep < 100; ++sweep) {
    double off = 0;
    for (int i = 0; i < n; ++i)
      for (int j = i + 1; j < n; ++j) off += a[i][j] * a[i][j];
    if (off < 1e-22) break;
    for (int p = 0; p < n; ++p) {
      for (int q = p + 1; q < n; ++q) {
        if (std::abs(a[p][q]) < 1e-300) continue;
        const double theta = (a[q][q] - a[p][p]) / (2.0 * a[p][q]);
        const double t = (theta >= 0 ? 1.0 : -1.0) / (std::abs(theta) + std::sqrt(theta * theta + 1.0));
        const double c = 1.0 / std::sqrt(t * t + 1.0), s = t * c;
        for (int k = 0; k < n; ++k) {
          const double akp = a[k][p], akq = a[k][q];
          a[k][p] = c * akp - s * akq;
          a[k][q] = s * akp + c * akq;
        }
        for (int k = 0; k < n; ++k) {
          const double apk = a[p][k], aqk = a[q][k];
          a[p][k] = c * apk - s * aqk;
          a[q][k] = s * apk + c * aqk;
        }
        for (int k = 0; k < n; ++k) {
          const double vkp = v[k][p], vkq = v[k][q];
          v[k][p] = c * vkp - s * vkq;
          v[k][q] = s * vkp + c * vkq;
        }
      }
    }
  }
  std::vector<int> order(n);
  for (int i = 0; i < n; ++i) order[i] = i;
  std::sort(order.begin(), order.end(), [&](int x, int y) { return a[x][x] > a[y][y]; });
  w.resize(n);
  Mat vs(n, std::vector<double>(n));
  for (int j = 0; j < n; ++j) {
    w[j] = a[order[j]][order[j]];
    for (int k = 0; k < n; ++k) vs[k][j] = v[k][order[j]];
  }
  v = vs;
}

struct Scenario {
  std::string name;
  Setup setup;
  std::vector<Condition> conds;
  int head_places = 1;           ///< places beyond the base each get a common translation of P1 and P4 (2 free numbers)
  bool translation_free = true;
  bool p1_only_per_light = false; ///< P4 is one number (the mean over the lights), as the pipeline gives
  bool mean_p1 = false;           ///< P1 is the pattern's center, as the pipeline's gaze reads it
};

struct Result {
  std::vector<double> info;   ///< eigenvalues of the prior-scaled information the data give about the numbers (nuisance marginalised)
  Mat vectors;
  std::array<double, kN> ratio{};  ///< posterior sd / prior sd
  int rows = 0, nuisance = 0;
};

Result analyse(const EyeSurfaces& base, const Prior& prior, const Scenario& sc, double noise_px) {
  Result res;
  std::vector<Row> rows0;
  double mm_per_px = 0;
  if (!observe(surfaces_of(base, prior.mean), sc.setup, sc.conds, rows0, &mm_per_px)) {
    std::printf("  (a reflection is missing at the base point)\n");
    return res;
  }
  // Reduce rows as the pipeline does: the pattern's P1 center and one P4 (the mean over the lights), per condition.
  auto reduce = [&](const std::vector<Row>& rows) {
    if (!sc.p1_only_per_light && !sc.mean_p1) return rows;
    std::vector<Row> out;
    const std::size_t per_cond = rows.size() / sc.conds.size();
    const std::size_t lights = per_cond / 4;
    for (std::size_t c = 0; c < sc.conds.size(); ++c) {
      double s[4] = {0, 0, 0, 0};
      for (std::size_t j = 0; j < lights; ++j)
        for (int k = 0; k < 4; ++k) s[k] += rows[c * per_cond + j * 4 + k].value / lights;
      for (std::size_t j = 0; j < lights; ++j) {
        if (sc.mean_p1) {
          // P1's center (one value per axis) and P4's mean: one light's worth of rows
          if (j > 0) continue;
          out.push_back({s[0], 0, 0, static_cast<int>(c)});
          out.push_back({s[1], 1, 0, static_cast<int>(c)});
          out.push_back({s[2], 2, 0, static_cast<int>(c)});
          out.push_back({s[3], 3, 0, static_cast<int>(c)});
        } else {
          // P1 of each light, P4 as the mean (only once)
          out.push_back(rows[c * per_cond + j * 4 + 0]);
          out.push_back(rows[c * per_cond + j * 4 + 1]);
        }
      }
      if (!sc.mean_p1) {
        out.push_back({s[2], 2, 0, static_cast<int>(c)});
        out.push_back({s[3], 3, 0, static_cast<int>(c)});
      }
    }
    return out;
  };
  const std::vector<Row> base_rows = reduce(rows0);
  const int m = static_cast<int>(base_rows.size());
  res.rows = m;
  // Jacobian by central differences.
  Mat j(m, std::vector<double>(kN, 0.0));
  for (int k = 0; k < kN; ++k) {
    const double step = 0.002 * std::max(1.0, std::abs(prior.mean[static_cast<std::size_t>(k)]));
    auto th = prior.mean;
    th[static_cast<std::size_t>(k)] += step;
    std::vector<Row> hi, lo;
    if (!observe(surfaces_of(base, th), sc.setup, sc.conds, hi)) return res;
    th[static_cast<std::size_t>(k)] -= 2 * step;
    if (!observe(surfaces_of(base, th), sc.setup, sc.conds, lo)) return res;
    const auto rh = reduce(hi), rl = reduce(lo);
    for (int i = 0; i < m; ++i) j[i][k] = (rh[static_cast<std::size_t>(i)].value - rl[static_cast<std::size_t>(i)].value) / (2 * step);
  }
  // Nuisance columns: P1's and P4's zeros (x, y) at the base place, and a common translation (x, y) for each other place.
  const int places = sc.head_places;
  const int nn = 4 + (sc.translation_free ? 2 * (places - 1) : 0);
  res.nuisance = nn;
  const int n_all = kN + nn;
  Mat jf(m, std::vector<double>(n_all, 0.0));
  for (int i = 0; i < m; ++i) {
    for (int k = 0; k < kN; ++k) jf[i][k] = j[i][k] * prior.sd[static_cast<std::size_t>(k)] / noise_px;  // columns in prior widths, rows in noise
    const Row& r = base_rows[static_cast<std::size_t>(i)];
    const int place = sc.conds[static_cast<std::size_t>(r.cond)].place;
    // zero: separate for P1 and P4, each axis, base place; a moved place adds a common shift of both
    jf[i][kN + r.kind] = 1.0 / noise_px;
    if (place > 0 && sc.translation_free) jf[i][kN + 4 + 2 * (place - 1) + (r.kind % 2)] = 1.0 / noise_px;
  }
  // A = JᵀJ + prior precision (1 on the numbers, a hair on the nuisance); the posterior covariance of the numbers is the top-left block of A⁻¹.
  Mat a(n_all, std::vector<double>(n_all, 0.0));
  for (int p = 0; p < n_all; ++p)
    for (int q = 0; q < n_all; ++q) {
      double s = 0;
      for (int i = 0; i < m; ++i) s += jf[i][p] * jf[i][q];
      a[p][q] = s;
    }
  Mat anum(kN, std::vector<double>(kN));
  for (int p = 0; p < kN; ++p)
    for (int q = 0; q < kN; ++q) anum[p][q] = a[p][q];
  // The information about the numbers with the nuisance marginalised: the Schur complement.
  Mat ann(nn, std::vector<double>(nn)), ann_inv_anm(nn, std::vector<double>(kN)), anm(nn, std::vector<double>(kN));
  for (int p = 0; p < nn; ++p) {
    for (int q = 0; q < nn; ++q) ann[p][q] = a[kN + p][kN + q] + (p == q ? 1e-9 : 0.0);
    for (int q = 0; q < kN; ++q) anm[p][q] = a[kN + p][q];
  }
  Mat sol;
  if (!solve(ann, anm, sol)) return res;
  Mat info(kN, std::vector<double>(kN));
  for (int p = 0; p < kN; ++p)
    for (int q = 0; q < kN; ++q) {
      double s = anum[p][q];
      for (int k = 0; k < nn; ++k) s -= a[kN + k][p] * sol[k][q];
      info[p][q] = s;
    }
  eigen(info, res.info, res.vectors);
  Mat post(kN, std::vector<double>(kN));
  for (int p = 0; p < kN; ++p)
    for (int q = 0; q < kN; ++q) post[p][q] = info[p][q] + (p == q ? 1.0 : 0.0);
  Mat id(kN, std::vector<double>(kN, 0.0)), cov;
  for (int p = 0; p < kN; ++p) id[p][p] = 1.0;
  if (!solve(post, id, cov)) return res;
  for (int p = 0; p < kN; ++p) res.ratio[static_cast<std::size_t>(p)] = std::sqrt(std::max(0.0, cov[p][p]));
  return res;
}

void print(const char* title, const Result& r, const Prior& prior) {
  std::printf("%s\n  rows %d, nuisance %d.\n  information the data give in prior widths², by direction (big = narrower than the prior):", title, r.rows, r.nuisance);
  for (double v : r.info) std::printf(" %.3g", v);
  std::printf("\n  directions (components in prior widths) of the ones above 0.5:\n");
  for (std::size_t k = 0; k < r.info.size(); ++k) {
    if (r.info[k] < 0.5) continue;
    std::printf("    info %9.3g:", r.info[k]);
    for (int p = 0; p < kN; ++p) {
      const double c = r.vectors[static_cast<std::size_t>(p)][k];
      if (std::abs(c) > 0.2) std::printf("  %+0.2f %s", c, kNames[p]);
    }
    std::printf("\n");
  }
  std::printf("  posterior sd / prior sd:");
  for (int p = 0; p < kN; ++p) std::printf("  %s %.3f (%.3g mm)", kNames[p], r.ratio[static_cast<std::size_t>(p)], r.ratio[static_cast<std::size_t>(p)] * prior.sd[static_cast<std::size_t>(p)]);
  std::printf("\n\n");
}


// ---- paraxial gains against the ray tracer, and the grid's fit with w free, with w at 1, and P1 and P4 apart ----

/// The paraxial numbers the trace gives for the surfaces th (mm): P1's turn gain (the cornea's center from B), P4's turn gain, P1's and P4's gain for the light's direction.
struct Gains {
  double a1, a4, g1, g4;
};

Gains paraxial_gains(const EyePopulation& pop, const std::array<double, kN>& th) {
  EyePopulation p = pop;
  p.cornea_radius.mean = th[0] / p.radius_mm;
  p.cornea_offset.mean = th[1] / p.radius_mm;
  p.optics.lens_depth.mean = th[2] / p.radius_mm;
  p.optics.lens_thickness.mean = th[3] / p.radius_mm;
  p.optics.lens_front_radius.mean = th[4] / p.radius_mm;
  p.optics.lens_back_radius.mean = th[5] / p.radius_mm;
  const Purkinje pk = p.purkinje();
  return {th[1], pk.turn_radius_mm + th[1], pk.p1_gain_mm, pk.p4_gain_mm};
}


// ---- a paraxial trace with a decentered or tilted lens, for the size of what the zero absorbs ----
struct P3 {
  // (y, n*slope, 1) affine
  double a = 1, b = 0, c = 0, d = 1, e = 0, f = 0;
  [[nodiscard]] P3 then(const P3& n) const {
    return {n.a * a + n.b * c, n.a * b + n.b * d, n.c * a + n.d * c, n.c * b + n.d * d, n.a * e + n.b * f + n.e, n.c * e + n.d * f + n.f};
  }
};
P3 refr(double n1, double n2, double radius, double decenter = 0.0) {
  // the surface's center of curvature is `decenter` off the axis: the ray's height relative to it is y - decenter
  return {1, 0, -(n2 - n1) / radius, 1, 0, (n2 - n1) / radius * decenter};
}
P3 refl(double n, double radius, double decenter = 0.0) { return {1, 0, -2.0 * n / radius, 1, 0, 2.0 * n / radius * decenter}; }
P3 trav(double distance, double n) { return {1, distance / n, 0, 1, 0, 0}; }

/// P4's place across the axis (mm) for a parallel beam on the axis, with the lens's two centers of curvature off the axis by df and db (mm); and the cornea's by dc.
double p4_across(const EyePopulation& pop, double dc, double df, double db) {
  const double r1 = pop.mm(pop.cornea_radius), depth = pop.mm(pop.optics.lens_depth), thick = pop.mm(pop.optics.lens_thickness);
  const double front = pop.mm(pop.optics.lens_front_radius), back = pop.mm(pop.optics.lens_back_radius), nl = pop.optics.lens_index.mean;
  const double scale = r1 / 7.8, tc = 0.55 * scale, r2 = 6.5 * scale;
  const double n1 = 1.3771, n2 = 1.3374;
  P3 m = refr(1.0, n1, r1, dc).then(trav(tc, n1)).then(refr(n1, n2, r2, dc)).then(trav(depth - tc, n2)).then(refr(n2, nl, front, df)).then(trav(thick, nl)).then(refl(nl, back, db)).then(trav(thick, nl))
             .then(refr(nl, n2, -front, df)).then(trav(depth - tc, n2)).then(refr(n2, n1, -r2, dc)).then(trav(tc, n1)).then(refr(n1, 1.0, -r1, dc));
  const double z = -m.a / m.c;
  return m.e + z * m.f;  // the offset the decentering adds at the image plane (the on-axis beam adds nothing else)
}

void decentration(const EyePopulation& pop) {
  const double base = p4_across(pop, 0, 0, 0);
  std::printf("a decentered or tilted lens (paraxial trace; P4's shift across the axis in the eye's frame, mm, a constant that turns with the eye; base %.4f):\n", base);
  const double mm = 0.5;
  const double front = pop.mm(pop.optics.lens_front_radius), back = pop.mm(pop.optics.lens_back_radius), thick = pop.mm(pop.optics.lens_thickness);
  std::printf("  the back surface 0.5 mm off the axis: %+.3f mm\n", p4_across(pop, 0, 0, mm) - base);
  std::printf("  the whole lens 0.5 mm off the axis: %+.3f mm\n", p4_across(pop, 0, mm, mm) - base);
  const double tilt = 4.0 * 3.14159265358979 / 180.0;
  // tilt about the lens's middle: each surface's center of curvature moves by tilt * its distance from the lens's middle along the axis (front center is behind the front vertex by `front` in the eye's
  // frame going back; sign conventions aside, the size).
  const double front_center = front - 0.5 * thick, back_center = -(back - 0.5 * thick);
  std::printf("  a 4 deg tilt about the lens's middle (front center %+.2f mm, back center %+.2f mm from it): %+.3f mm\n", front_center, back_center,
              p4_across(pop, 0, tilt * front_center, tilt * back_center) - base);
  std::printf("  the cornea 0.5 mm off the axis: %+.3f mm (P1 moves 0.5 with it)\n", p4_across(pop, mm, 0, 0) - base);
}

void paraxial_jacobian(const EyePopulation& pop, const Prior& prior) {
  const std::array<double, kN> th = prior.mean;
  const Gains g0 = paraxial_gains(pop, th);
  std::printf("paraxial: the four numbers P1 and P4 give (A1, A4 turn gains; g1, g4 light gains, mm) and how each moves by one prior width of each parameter:\n");
  std::printf("  %-14s %9s %9s %9s %9s\n", "", "A1", "A4", "g1", "g4");
  std::printf("  %-14s %9.3f %9.3f %9.3f %9.3f\n", "value", g0.a1, g0.a4, g0.g1, g0.g4);
  for (int k = 0; k < kN; ++k) {
    auto hi = th, lo = th;
    const double step = 0.01 * prior.sd[static_cast<std::size_t>(k)] + 1e-6;
    hi[static_cast<std::size_t>(k)] += step;
    lo[static_cast<std::size_t>(k)] -= step;
    const Gains a = paraxial_gains(pop, hi), b = paraxial_gains(pop, lo);
    const double f = prior.sd[static_cast<std::size_t>(k)] / (2 * step);
    std::printf("  %-14s %+9.3f %+9.3f %+9.3f %+9.3f   (per prior width %.3f mm)\n", kNames[k], (a.a1 - b.a1) * f, (a.a4 - b.a4) * f, (a.g1 - b.g1) * f, (a.g4 - b.g4) * f, prior.sd[static_cast<std::size_t>(k)]);
  }
  std::printf("\n");
}

struct Fit3 {
  double z[2];
  double r, w;
};

/// Least squares of y = z + r u + w p over the rows (one axis at a time shares r and w; z per axis), optionally with a prior w ~ 1 ± wsd (0: free, < 0: fixed at 1).
bool fit_r_w(const std::vector<std::array<double, 2>>& u, const std::vector<std::array<double, 2>>& p1, const std::vector<std::array<double, 2>>& p4, double wsd, Fit3& out) {
  // Unknowns: zx, zy, r, w
  Mat a(4, std::vector<double>(4, 0.0)), b(4, std::vector<double>(1, 0.0));
  auto row = [&](const double c[4], double y, double wt) {
    for (int i = 0; i < 4; ++i) {
      b[i][0] += wt * c[i] * y;
      for (int j = 0; j < 4; ++j) a[i][j] += wt * c[i] * c[j];
    }
  };
  for (std::size_t k = 0; k < u.size(); ++k) {
    const double cx[4] = {1, 0, u[k][0], wsd < 0 ? 0.0 : p1[k][0]}, cy[4] = {0, 1, u[k][1], wsd < 0 ? 0.0 : p1[k][1]};
    row(cx, p4[k][0] - (wsd < 0 ? p1[k][0] : 0.0), 1.0);
    row(cy, p4[k][1] - (wsd < 0 ? p1[k][1] : 0.0), 1.0);
  }
  if (wsd > 0) {
    const double prior = 0.1 / wsd;
    const double c[4] = {0, 0, 0, prior};
    row(c, prior, 1.0);
  }
  if (wsd < 0) {
    const double c[4] = {0, 0, 0, 1e-9};
    row(c, 0.0, 1.0);
  }
  Mat x;
  if (!solve(a, b, x)) return false;
  out = {{x[0][0], x[1][0]}, x[2][0], wsd < 0 ? 1.0 : x[3][0]};
  return true;
}

void fit_experiment(const EyePopulation& pop, double noise_px, int draws) {
  const EyeSurfaces g = EyeSurfaces::from_population(pop);
  std::array<double, kN> th = {g.r1, g.c1, (g.c1 + g.r1) - g.iris_x, g.iris_x - (g.c4 - g.r4), g.r3, g.r4};
  const Gains gains = paraxial_gains(pop, th);
  std::printf("paraxial (EyePopulation::purkinje): P1's turn gain A1 %.3f mm, P4's A4 %.3f mm, R = A4 - A1 %.3f mm, g1 %.3f mm, g4 %.3f mm, k %.3f\n", gains.a1, gains.a4,
              gains.a4 - gains.a1, gains.g1, gains.g4, 1.0 - gains.g4 / gains.g1);
  // The ray tracer: a 5 x 5 grid at +-8 deg, and 12 points in between (not on the grid).
  const Setup setup{RenderedLights::One, 0, Eye::Left};
  std::vector<std::pair<double, double>> grid, between;
  for (int i = -2; i <= 2; ++i)
    for (int j = -2; j <= 2; ++j) grid.push_back({4.0 * i, 4.0 * j});
  for (const auto& hv : std::vector<std::pair<double, double>>{{2, 1}, {-3, 2}, {5, -3}, {-6, -5}, {1, 7}, {7, 6}, {-7, 0.5}, {3, -7}, {-1, -1.5}, {0.5, 3.5}, {6, -1}, {-4.5, 6}})
    between.push_back(hv);
  struct Sample {
    std::array<double, 2> u, p1, p4;
  };
  auto sample = [&](double h, double v, double dy, double dz, Sample& s) {
    RenderedEyeParams p;
    p.setup = RenderedSetup::Dpi;
    p.lights = setup.lights;
    p.geometry = g;
    p.torsion = 0.0;
    p.head_y = dy;
    p.head_z = dz;
    const RenderedEyeState st = rendered_eye_looking(setup.eye, 0.0, h, v, p);
    const RenderedEyeTruth t = rendered_eye_truth(p, setup.cam, setup.eye, st);
    const PurkinjeImage& q1 = t.purkinje[0][0];
    const PurkinjeImage& q4 = t.purkinje[0][3];
    if (!q1.found || !q4.found) return false;
    s.p1 = {q1.x, q1.y};
    s.p4 = {q4.x, q4.y};
    // u: the pupil's projected center per mm on its sphere (the pupil's distance from B), px per mm; the eye model's own u is this with its fitted camera.
    const double s_mm = g.iris_x;  // the real pupil's distance from B (the iris's plane)
    s.u = {t.pupil_unrefracted_x / s_mm, t.pupil_unrefracted_y / s_mm};
    return true;
  };
  std::vector<Sample> gs, bs;
  for (const auto& hv : grid) {
    Sample s;
    if (sample(hv.first, hv.second, 0, 0, s)) gs.push_back(s);
  }
  for (const auto& hv : between) {
    Sample s;
    if (sample(hv.first, hv.second, 0, 0, s)) bs.push_back(s);
  }
  // Their zero: the center target's u is subtracted so that u = 0 straight ahead (the model's u has its zero there).
  Sample c0;
  sample(0, 0, 0, 0, c0);
  for (auto* v : {&gs, &bs})
    for (auto& s : *v) {
      s.u[0] -= c0.u[0];
      s.u[1] -= c0.u[1];
    }
  RenderedEyeParams p0;
  p0.setup = RenderedSetup::Dpi;
  const RenderedEyeTruth t0 = rendered_eye_truth(p0, 0, Eye::Left, rendered_eye_looking(Eye::Left, 0.0, 0, 0, p0));
  const double mm_per_px = t0.mm_per_px;
  std::printf("ray tracer, camera %.4f mm/px, %zu grid and %zu in-between points, noise-free:\n", mm_per_px, gs.size(), bs.size());
  auto cols = [](const std::vector<Sample>& v, std::vector<std::array<double, 2>>& u, std::vector<std::array<double, 2>>& p1, std::vector<std::array<double, 2>>& p4) {
    u.clear();
    p1.clear();
    p4.clear();
    for (const auto& s : v) {
      u.push_back(s.u);
      p1.push_back(s.p1);
      p4.push_back(s.p4);
    }
  };
  std::vector<std::array<double, 2>> u, p1, p4, ub, p1b, p4b;
  cols(gs, u, p1, p4);
  cols(bs, ub, p1b, p4b);
  struct Variant {
    const char* name;
    double wsd;
  };
  for (const Variant& var : {Variant{"zero, R, w free (the regression's collinear)", 0.0}, Variant{"the plugin's: w ~ 1 +- 0.02", 0.02}, Variant{"w = 1 exactly, R from P4 - P1", -1.0}}) {
    Fit3 f;
    if (!fit_r_w(u, p1, p4, var.wsd, f)) {
      std::printf("  %-48s singular\n", var.name);
      continue;
    }
    auto rms_of = [&](const std::vector<std::array<double, 2>>& uu, const std::vector<std::array<double, 2>>& a1, const std::vector<std::array<double, 2>>& a4) {
      double ss = 0, mx = 0;
      for (std::size_t k = 0; k < uu.size(); ++k)
        for (int c = 0; c < 2; ++c) {
          const double r = a4[k][c] - (f.z[c] + f.r * uu[k][c] + f.w * a1[k][c]);
          ss += r * r;
          mx = std::max(mx, std::abs(r));
        }
      return std::pair{std::sqrt(ss / (2.0 * uu.size())), mx};
    };
    const auto [rms_g, max_g] = rms_of(u, p1, p4);
    const auto [rms_b, max_b] = rms_of(ub, p1b, p4b);
    // A head shift of 1 mm (the same for P1 and P4: a translation) moves P4 - w P1 by (1 - w) * shift: 0.0262 mm per px.
    const double shift_px = 1.0 / mm_per_px;
    std::printf("  %-48s R %.3f mm, w %.4f | grid residual rms %.3f px (max %.3f), between %.3f (max %.3f) | 1 mm head shift: %.2f px = %.2f deg\n", var.name, f.r, f.w, rms_g, max_g, rms_b, max_b,
                std::abs(1.0 - f.w) * shift_px, std::abs(1.0 - f.w) * shift_px / (f.r / mm_per_px * 0.0174533));
  }
  // P1 and P4 apart: each against u.
  {
    auto lin = [&](int which, double& a, double z[2], double& rms, double& mx) {
      // y = z + a u, one a for both axes
      Mat m(3, std::vector<double>(3, 0.0)), r(3, std::vector<double>(1, 0.0));
      for (std::size_t k = 0; k < u.size(); ++k)
        for (int c = 0; c < 2; ++c) {
          const double y = (which == 1 ? p1 : p4)[k][c];
          const double col[3] = {c == 0 ? 1.0 : 0.0, c == 1 ? 1.0 : 0.0, u[k][c]};
          for (int i = 0; i < 3; ++i) {
            r[i][0] += col[i] * y;
            for (int j = 0; j < 3; ++j) m[i][j] += col[i] * col[j];
          }
        }
      Mat x;
      solve(m, r, x);
      z[0] = x[0][0];
      z[1] = x[1][0];
      a = x[2][0];
      double ss = 0;
      mx = 0;
      for (std::size_t k = 0; k < u.size(); ++k)
        for (int c = 0; c < 2; ++c) {
          const double e = (which == 1 ? p1 : p4)[k][c] - (z[c] + a * u[k][c]);
          ss += e * e;
          mx = std::max(mx, std::abs(e));
        }
      rms = std::sqrt(ss / (2.0 * u.size()));
    };
    double a1, a4, z1[2], z4[2], rms1, rms4, mx1, mx4;
    lin(1, a1, z1, rms1, mx1);
    lin(4, a4, z4, rms4, mx4);
    std::printf("  P1 and P4 each against u: A1 %.3f mm (rms %.3f px, max %.3f), A4 %.3f mm (rms %.3f px, max %.3f); R = A4 - A1 = %.3f mm; paraxial A1 %.3f, A4 %.3f\n", a1, rms1, mx1, a4, rms4, mx4,
                a4 - a1, gains.a1, gains.a4);
  }
  // Noise: 0.1 px on every coordinate of P1 and P4 at the grid's targets (u exact); the fits again, their R and w and the gaze error between the targets.
  if (draws > 0 && noise_px > 0) {
    std::uint32_t seed = 12345;
    auto rnd = [&seed]() {  // a Gaussian from two uniforms (xorshift)
      auto uni = [&seed]() {
        seed ^= seed << 13;
        seed ^= seed >> 17;
        seed ^= seed << 5;
        return (seed + 0.5) / 4294967296.0;
      };
      return std::sqrt(-2.0 * std::log(uni())) * std::cos(6.283185307179586 * uni());
    };
    const double px_per_deg = 0.0174533 * 6.43 / mm_per_px;  // P4 - P1 per degree of the eye's turn
    struct Variant2 {
      const char* name;
      double wsd;
    };
    for (const Variant2& var : {Variant2{"the plugin's: w ~ 1 +- 0.02", 0.02}, Variant2{"w = 1 exactly", -1.0}}) {
      double sum_r = 0, sum_r2 = 0, sum_w = 0, sum_w2 = 0, sum_e = 0, worst_e = 0;
      int ok = 0;
      for (int d = 0; d < draws; ++d) {
        auto q1 = p1, q4 = p4;
        for (auto& a : q1) {
          a[0] += noise_px * rnd();
          a[1] += noise_px * rnd();
        }
        for (auto& a : q4) {
          a[0] += noise_px * rnd();
          a[1] += noise_px * rnd();
        }
        Fit3 f;
        if (!fit_r_w(u, q1, q4, var.wsd, f)) continue;
        ++ok;
        sum_r += f.r;
        sum_r2 += f.r * f.r;
        sum_w += f.w;
        sum_w2 += f.w * f.w;
        for (std::size_t k = 0; k < ub.size(); ++k) {
          double e2 = 0;
          for (int c = 0; c < 2; ++c) {
            const double e = p4b[k][c] - f.w * p1b[k][c] - f.z[c] - f.r * ub[k][c];
            e2 += e * e;
          }
          const double deg = std::sqrt(e2) / px_per_deg;
          sum_e += deg;
          worst_e = std::max(worst_e, deg);
        }
      }
      const double mr = sum_r / ok, mw = sum_w / ok;
      std::printf("  %d noisy grids at %.2f px, %s: R %.3f +- %.3f mm, w %.4f +- %.4f; gaze error between the targets %.3f deg on average, %.3f at worst (the fit's own model error included; noise-free: see above)\n", ok, noise_px, var.name, mr,
                  std::sqrt(std::max(0.0, sum_r2 / ok - mr * mr)), mw, std::sqrt(std::max(0.0, sum_w2 / ok - mw * mw)), sum_e / (ok * ub.size()), worst_e);
    }
  }
}

}  // namespace

int main(int argc, char** argv) {
  double noise = 0.1;
  for (int i = 1; i < argc; ++i) {
    if (!std::strcmp(argv[i], "--noise") && i + 1 < argc) noise = std::atof(argv[++i]);
  }
  const EyePopulation* le = EyePopulations::instance().find("le-grand");
  const EyePopulation* human = EyePopulations::instance().find("human");
  const EyePopulation* berkeley = EyePopulations::instance().find("berkeley-emmetropic");
  if (!le || !human || !berkeley) {
    std::fprintf(stderr, "populations missing\n");
    return 1;
  }
  const EyeSurfaces base = EyeSurfaces::from_population(*le);
  Prior prior;
  const double apex = base.c1 + base.r1;
  prior.mean = {base.r1, base.c1, apex - base.iris_x, base.iris_x - (base.c4 - base.r4), base.r3, base.r4};
  // Widths: the cornea's and where B sits are the human entry's (cornea_radius.sd, cornea_offset.sd, times its R); the lens's are the Berkeley
  // entry's (fitted models, PLUGINS-SPEC 8.5.4 shipped entries carry 0 for them).
  prior.sd = {human->sd_mm(human->cornea_radius), human->sd_mm(human->cornea_offset), berkeley->sd_mm(berkeley->optics.lens_depth),
              berkeley->sd_mm(berkeley->optics.lens_thickness), berkeley->sd_mm(berkeley->optics.lens_front_radius),
              berkeley->sd_mm(berkeley->optics.lens_back_radius)};
  if (argc > 1 && !std::strcmp(argv[1], "fit")) {
    fit_experiment(*le, noise, 400);
    return 0;
  }
  if (argc > 1 && !std::strcmp(argv[1], "paraxial")) {
    Prior pr;
    const EyeSurfaces b0 = EyeSurfaces::from_population(*le);
    pr.mean = {b0.r1, b0.c1, (b0.c1 + b0.r1) - b0.iris_x, b0.iris_x - (b0.c4 - b0.r4), b0.r3, b0.r4};
    pr.sd = {human->sd_mm(human->cornea_radius), human->sd_mm(human->cornea_offset), berkeley->sd_mm(berkeley->optics.lens_depth),
             berkeley->sd_mm(berkeley->optics.lens_thickness), berkeley->sd_mm(berkeley->optics.lens_front_radius), berkeley->sd_mm(berkeley->optics.lens_back_radius)};
    paraxial_jacobian(*le, pr);
    decentration(*le);
    return 0;
  }
  std::printf("noise %.3f px per coordinate\nbase (Le Grand, as the renderer draws it) and the prior's width, mm:\n", noise);
  for (int p = 0; p < kN; ++p) std::printf("  %-14s %7.3f  sd %.3f\n", kNames[p], prior.mean[static_cast<std::size_t>(p)], prior.sd[static_cast<std::size_t>(p)]);

  // The grid: 5 × 5 over ±8°.
  std::vector<Condition> grid;
  for (int i = -2; i <= 2; ++i)
    for (int j = -2; j <= 2; ++j) grid.push_back({4.0 * i, 4.0 * j, 0, 0, 0, 0});

  {
    Scenario s;
    s.name = "grid alone, one light (the DPI profile's rig), P1 and P4";
    s.setup = {RenderedLights::One, 0, Eye::Left};
    s.conds = grid;
    s.head_places = 1;
    print(s.name.c_str(), analyse(base, prior, s, noise), prior);
  }
  {
    Scenario s;
    s.name = "grid + head moved (5 places, ±3 mm; size unknown: a free common translation each), one light";
    s.setup = {RenderedLights::One, 0, Eye::Left};
    s.conds = grid;
    const double d = 3.0;
    const double places[4][3] = {{0, d, 0}, {0, -d, 0}, {0, 0, d}, {0, 0, -d}};
    int k = 1;
    for (const auto& pl : places) {
      for (const auto& hv : {std::pair{0.0, 0.0}, std::pair{4.0, 0.0}, std::pair{-4.0, 0.0}, std::pair{0.0, 4.0}, std::pair{0.0, -4.0}}) {
        s.conds.push_back({hv.first, hv.second, pl[0], pl[1], pl[2], k});
      }
      ++k;
    }
    s.head_places = k;
    print(s.name.c_str(), analyse(base, prior, s, noise), prior);
    s.translation_free = false;
    s.name = "same, the head's moves known exactly (no free translation)";
    print(s.name.c_str(), analyse(base, prior, s, noise), prior);
  }
  {
    Scenario s;
    s.name = "grid, two lights (±16° of the camera), P1 per light and P4 the mean (what the pipeline could give)";
    s.setup = {RenderedLights::Two, 0, Eye::Left};
    s.conds = grid;
    s.p1_only_per_light = true;
    print(s.name.c_str(), analyse(base, prior, s, noise), prior);
    s.name = "grid, two lights, P1 and P4 of each light (a P4 per light: not built)";
    s.p1_only_per_light = false;
    print(s.name.c_str(), analyse(base, prior, s, noise), prior);
    s.name = "grid, two lights, P1 the pattern's center and P4 the mean (the pipeline's two inputs; the second light gives nothing new)";
    s.mean_p1 = true;
    print(s.name.c_str(), analyse(base, prior, s, noise), prior);
  }
  return 0;
}
