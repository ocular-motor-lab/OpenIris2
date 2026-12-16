// The iris pattern (PLUGINS-SPEC 8.5.1): see iris_pattern.hpp. The method grew from OpenIris's
// (Otero-Millan et al., 2015), written fresh from its description in the spec.
#include "openiris/iris_pattern.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

#include "openiris/frame.hpp"
#include "openiris/euler.hpp"
#include "openiris/measures.hpp"

namespace oi {

namespace {

// The rings on the iris's tissue, from this far to this far of the way from the pupil's edge to the
// iris's root: the band the pupil's own edge and the limbus, the lids and lashes leave clearest
// (reaching to 2 % and 98 %, the demo videos' irises matched 0.57 against 0.63).
constexpr double kFrom = 0.15;
constexpr double kTo = 0.7;
constexpr int kHarmonics = 2;          // the distortion around the iris: once around and twice
constexpr int kMaxCircles = 8;         // circles averaged across a ring's band, about one a pixel
constexpr double kHighPassDeg = 30;    // each ring minus its moving average over this many degrees
constexpr double kWedgeWindowDeg = 6;  // a wedge's own peak, this near the whole iris's
constexpr double kRidge = 0.1;         // the harmonics held near zero, relative to the wedges' weight
constexpr double kHuberDeg = 1.5;      // a wedge this far off the fit counts less (Huber)
// Where the rings show through the cornea, worked out exactly at these radii and angles and
// interpolated between (smooth: under 0.1 px off).
constexpr int kGridRadii = 9;
constexpr int kGridAngles = 72;
constexpr float kNoValue = std::numeric_limits<float>::quiet_NaN();

}  // namespace

GrayView GrayView::of(const Frame& f) {
  return {.data = f.data(), .width = f.width(), .height = f.height(), .stride = f.stride(), .x0 = f.info().roi.x, .y0 = f.info().roi.y};
}

float GrayView::at(double x, double y) const {
  const double lx = x - x0, ly = y - y0;
  if (!(lx >= 0 && ly >= 0 && lx < width - 1 && ly < height - 1)) return kNoValue;
  const int ix = static_cast<int>(lx), iy = static_cast<int>(ly);
  const double fx = lx - ix, fy = ly - iy;
  const std::uint8_t* r0 = data + static_cast<std::ptrdiff_t>(iy) * stride + ix;
  const std::uint8_t* r1 = r0 + stride;
  return static_cast<float>((1 - fy) * ((1 - fx) * r0[0] + fx * r0[1]) + fy * ((1 - fx) * r1[0] + fx * r1[1]));
}

double IrisPattern::Sums::ncc() const {
  if (n < 16) return -1;
  const double vc = cc - c * c / n, vr = rr - r * r / n;
  if (!(vc > 0 && vr > 0)) return -1;
  return (cr - c * r / n) / std::sqrt(vc * vr);
}

void IrisPattern::resize(int rings, int angles) {
  rings_ = rings;
  angles_ = angles;
  const auto a = static_cast<std::size_t>(angles);
  raw_.assign(a, kNoValue);
  scratch_.assign(a, 0.0f);
  sum_.assign(a, 0.0f);
  count_.assign(a, 0);
}

bool IrisPattern::read(const Eye3D& eye, const GrayView& image, const Point& pupil, double pupil_r,
                       const std::vector<IrisMask>& masks, float* out, float* gray) {
  // The pupil's axis: the real pupil on the camera's ray through the pupil seen, bent by the cornea.
  Vec3 axis;
  if (!eye_pupil_axis_through_cornea(eye, pupil.x, pupil.y, axis)) return false;
  eye_ = eye;
  // The eye turned as Listing's law says for this pupil's axis, alpha a turn fixed in it
  // (PLUGINS-SPEC 8.5): the pupil's own frame, its axis, its left u and up w, exactly square.
  const double kh = eye.alpha_h, kv = eye.alpha_v;
  pupil_frame_ = quaternion_product(eye_orientation(line_of_sight(axis, kh, kv, 0.0, eye.primary_pitch_deg), 0.0, eye.primary_pitch_deg), alpha_turn(kh, kv));
  u_ = rotate(pupil_frame_, Vec3{0, -1, 0});  // left (the frame's y is the right)
  w_ = rotate(pupil_frame_, Vec3{0, 0, -1});  // up (the frame's z is down)
  // The rings, mm, on the real iris's plane: the pupil's radius seen at the entrance pupil, smaller
  // by the cornea's magnification.
  const Vec3 entrance = eye_on_axis(eye, axis, eye.shape.pupil_distance_mm);
  const double px_per_mm = eye.camera.lens.f / std::max(1.0, dot(entrance - eye.camera.position(), eye.camera.forward()));
  const double scale = 1.0 / cornea_magnification(eye.shape);
  d_ = eye_on_axis(eye, axis, real_pupil_distance_mm(eye.shape));
  // Where the rings run toward: the limbus (half the true width) brought onto the iris's plane by the
  // cornea's magnification. A fixed place on the tissue, near the iris's root, which no image shows;
  // the band (kFrom to kTo of the way) was chosen against it (PLUGINS-SPEC 8.5.1).
  const double root = eye.iris_mm / 2 * scale;
  const double pupil_mm = pupil_r / px_per_mm * scale;
  if (!(pupil_mm > 0 && pupil_mm < root)) return false;
  inner_ = pupil_mm + kFrom * (root - pupil_mm);
  outer_ = pupil_mm + kTo * (root - pupil_mm);
  // Where the rings show, on a grid of radii and angles: each from where it would show straight
  // (the cornea looking straight on, on the entrance pupil's plane).
  grid_.assign(static_cast<std::size_t>(kGridRadii * (kGridAngles + 1)), Point{kNaN, kNaN});
  for (int i = 0; i < kGridRadii; ++i) {
    const double rho = inner_ + (outer_ - inner_) * i / (kGridRadii - 1);
    for (int j = 0; j <= kGridAngles; ++j) {
      const double a = kTwoPi * j / kGridAngles;
      const Vec3 across = std::cos(a) * u_ + std::sin(a) * w_;
      double x = 0, y = 0;
      if (!eye.camera.project(entrance + (rho / scale) * across, x, y)) continue;
      if (eye_show_through_cornea(eye, axis, d_ + rho * across, x, y)) grid_[static_cast<std::size_t>(i * (kGridAngles + 1) + j)] = {x, y};
    }
  }
  // Each ring is the mean of circles across its band, about one a pixel apart, so every pixel of
  // the iris counts (a single circle per ring reads a fraction of them, and their noise).
  const double band_px = (outer_ - inner_) / rings_ * px_per_mm / scale;
  const int circles = std::clamp(static_cast<int>(std::lround(band_px)), 1, kMaxCircles);
  auto masked = [&](const Point& q) {
    for (const IrisMask& m : masks) {
      if ((q.x - m.x) * (q.x - m.x) + (q.y - m.y) * (q.y - m.y) < m.r2) return true;
    }
    return false;
  };
  for (int r = 0; r < rings_; ++r) {
    std::fill(sum_.begin(), sum_.end(), 0.0f);
    std::fill(count_.begin(), count_.end(), 0);
    for (int c = 0; c < circles; ++c) {
      const double rho = inner_ + (outer_ - inner_) * (r + (c + 0.5) / circles) / rings_;
      for (std::size_t k = 0; k < sum_.size(); ++k) {
        const Point q = ring_point(rho, kTwoPi * static_cast<double>(k) / angles_);
        const float x = image.at(q.x, q.y);
        if (x > 6.0f && x < 235.0f && !masked(q)) sum_[k] += x, ++count_[k];  // lashes and shadow; glints
      }
    }
    for (std::size_t k = 0; k < raw_.size(); ++k) {
      raw_[k] = count_[k] * 2 > circles ? sum_[k] / static_cast<float>(count_[k]) : kNoValue;
    }
    if (gray) std::copy(raw_.begin(), raw_.end(), gray + static_cast<std::ptrdiff_t>(r) * angles_);
    filter_ring(&out[static_cast<std::size_t>(r) * static_cast<std::size_t>(angles_)]);
  }
  return true;
}

Point IrisPattern::ring_point(double rho, double a) const {
  // On the real iris's plane around the pupil (mm), in the eye's frame: the angle from its left
  // toward its up, which a torsion clockwise for the subject increases. Bilinear in the grid of
  // where the rings show through the cornea.
  const double fi = std::clamp((rho - inner_) / (outer_ - inner_), 0.0, 1.0) * (kGridRadii - 1);
  double fa = a / kTwoPi * kGridAngles;
  fa -= kGridAngles * std::floor(fa / kGridAngles);
  const int i = std::min(static_cast<int>(fi), kGridRadii - 2), j = std::min(static_cast<int>(fa), kGridAngles - 1);
  const double ti = fi - i, tj = fa - j;
  auto g = [&](int ii, int jj) { return grid_[static_cast<std::size_t>(ii * (kGridAngles + 1) + jj)]; };
  const Point p00 = g(i, j), p01 = g(i, j + 1), p10 = g(i + 1, j), p11 = g(i + 1, j + 1);
  return {(1 - ti) * ((1 - tj) * p00.x + tj * p01.x) + ti * ((1 - tj) * p10.x + tj * p11.x),
          (1 - ti) * ((1 - tj) * p00.y + tj * p01.y) + ti * ((1 - tj) * p10.y + tj * p11.y)};
}

/// One ring: outliers masked; minus its moving average around the ring; in units of its spread,
/// clipped.
void IrisPattern::filter_ring(float* out) {
  const int n = angles_;
  int valid = 0;
  for (int i = 0; i < n; ++i) {
    const float x = raw_[static_cast<std::size_t>(i)];
    if (std::isfinite(x)) scratch_[static_cast<std::size_t>(valid++)] = x;
  }
  if (valid < n / 4) {
    std::fill(out, out + n, kNoValue);
    return;
  }
  // The ring's median and its median absolute deviation: the lids are outliers.
  auto mid = scratch_.begin() + valid / 2;
  std::nth_element(scratch_.begin(), mid, scratch_.begin() + valid);
  const float median = *mid;
  for (int k = 0; k < valid; ++k) scratch_[static_cast<std::size_t>(k)] = std::abs(scratch_[static_cast<std::size_t>(k)] - median);
  std::nth_element(scratch_.begin(), mid, scratch_.begin() + valid);
  const float limit = std::max(4.0f, 3.5f * 1.4826f * *mid);
  for (int i = 0; i < n; ++i) {
    float& x = raw_[static_cast<std::size_t>(i)];
    if (std::isfinite(x) && std::abs(x - median) > limit) x = kNoValue;
  }
  // Minus the moving average of the valid samples within ±kHighPassDeg / 2, around the circle.
  const int half = std::max(1, static_cast<int>(std::lround(kHighPassDeg / 2 / (360.0 / n))));
  double sum = 0;
  int count = 0;
  for (int k = -half; k <= half; ++k) {
    const float x = raw_[static_cast<std::size_t>((k + n) % n)];
    if (std::isfinite(x)) sum += x, ++count;
  }
  for (int i = 0; i < n; ++i) {
    const float x = raw_[static_cast<std::size_t>(i)];
    out[i] = std::isfinite(x) && count * 3 >= 2 * half ? static_cast<float>(x - sum / count) : kNoValue;
    const float leaving = raw_[static_cast<std::size_t>((i - half + n) % n)];
    const float entering = raw_[static_cast<std::size_t>((i + half + 1) % n)];
    if (std::isfinite(leaving)) sum -= leaving, --count;
    if (std::isfinite(entering)) sum += entering, ++count;
  }
  // In units of the ring's own spread (its median absolute value), clipped: the correlation weighs
  // each sample by its contrast squared, so without it a few strong edges (a lid's margin, a lash, a
  // reflection) outvote the faint texture of the whole iris.
  valid = 0;
  for (int i = 0; i < n; ++i) {
    if (std::isfinite(out[i])) scratch_[static_cast<std::size_t>(valid++)] = std::abs(out[i]);
  }
  if (valid < 16) return;
  mid = scratch_.begin() + valid / 2;
  std::nth_element(scratch_.begin(), mid, scratch_.begin() + valid);
  const float spread = 1.4826f * *mid;
  if (!(spread > 0)) return;
  for (int i = 0; i < n; ++i) {
    if (std::isfinite(out[i])) out[i] = std::clamp(out[i] / spread, -kClip, kClip);
  }
}

int IrisPattern::correlate(const float* pattern, const float* reference, int max_shift, double step, double& shift,
                           double& peak) {
  const int n = angles_;
  const int shifts = 2 * max_shift + 1;
  // The sums for each wedge (all rings over 360 / kWedges degrees of this pattern) at each shift
  // (this pattern's sample i against the reference's i − s).
  wsums_.assign(static_cast<std::size_t>(kWedges * shifts), Sums{});
  for (int r = 0; r < rings_; ++r) {
    const float* c = &pattern[static_cast<std::size_t>(r) * static_cast<std::size_t>(n)];
    const float* ref = &reference[static_cast<std::size_t>(r) * static_cast<std::size_t>(n)];
    for (int i = 0; i < n; ++i) {
      const float a = c[i];
      if (!std::isfinite(a)) continue;
      Sums* z = &wsums_[static_cast<std::size_t>(i * kWedges / n * shifts)];
      for (int s = -max_shift; s <= max_shift; ++s, ++z) {
        int j = i - s;
        j += j < 0 ? n : (j >= n ? -n : 0);
        const float b = ref[j];
        if (!std::isfinite(b)) continue;
        z->c += a, z->r += b, z->cc += a * a, z->rr += b * b, z->cr += a * b;
        ++z->n;
      }
    }
  }
  // The whole iris: every wedge's sums pooled.
  double best = -2;
  int best_s = 0, valid = 0;
  for (int s = -max_shift; s <= max_shift; ++s) {
    Sums all;
    for (int w = 0; w < kWedges; ++w) all.add(wsums_[at(w, s, max_shift)]);
    const double c = all.ncc();
    ncc_[static_cast<std::size_t>(s + max_shift)] = c;
    if (c > best) best = c, best_s = s, valid = all.n;
  }
  peak = best;
  shift = best_s;
  wedge_weight_.fill(0.0);
  if (best_s <= -max_shift || best_s >= max_shift) return valid;  // at the end of the range
  const double a = ncc_[static_cast<std::size_t>(best_s - 1 + max_shift)];
  const double c = ncc_[static_cast<std::size_t>(best_s + 1 + max_shift)];
  const double den = a - 2 * best + c;
  if (den < 0) shift += std::clamp(0.5 * (a - c) / den, -0.5, 0.5);
  const double tau = fit_wedges(max_shift, best_s, step);
  if (std::isfinite(tau)) shift = tau;
  return valid;
}

/// Each wedge's own shift near `center` is the turn plus a smooth distortion around the iris (once
/// around: the pupil off the iris's center; twice: the oblique view, the cornea; the eye model
/// undoes part of it), plus, for some wedges, an error of their own (a lid, lashes, a reflection). A
/// robust fit over the wedges of
///   s(θ) = τ + Σₖ aₖ cos kθ + bₖ sin kθ,  k = 1, 2
/// gives the turn τ: each wedge weighed by its peak's height times its sharpness, the harmonics held
/// near zero (a ridge) where the wedges can't tell them from τ (the lids hiding the top and bottom),
/// and wedges far off the fit weighed down (Huber: the lasso's robust form). NaN when too few wedges
/// have a peak of their own.
double IrisPattern::fit_wedges(int max_shift, int center, double step) {
  constexpr std::size_t k = 1 + 2 * kHarmonics;  // τ, a1, b1, a2, b2
  static_assert(kHarmonics == 2, "distortion() reports once and twice around");
  const double full = static_cast<double>(rings_) * angles_ / kWedges;
  const int window = std::max(2, static_cast<int>(std::lround(kWedgeWindowDeg / step)));
  const double huber = kHuberDeg / step;
  std::array<double, kWedges> theta{}, own{}, weight{};
  std::array<double, k> p{};
  p[0] = center;
  std::array<std::array<double, k>, kWedges> x{};
  distortion_ = {kNaN, kNaN, kNaN, kNaN};
  for (int w = 0; w < kWedges; ++w) {
    const auto wi = static_cast<std::size_t>(w);
    theta[wi] = kTwoPi * (w + 0.5) / kWedges;
    x[wi][0] = 1;
    for (int h = 1; h <= kHarmonics; ++h) {
      x[wi][static_cast<std::size_t>(2 * h - 1)] = std::cos(h * theta[wi]);
      x[wi][static_cast<std::size_t>(2 * h)] = std::sin(h * theta[wi]);
    }
  }
  const auto model = [&](std::size_t w) {
    double m = 0;
    for (std::size_t i = 0; i < k; ++i) m += p[i] * x[w][i];
    return m;
  };
  double tau = kNaN;
  // Twice: each wedge's peak near the whole iris's, then near what the first fit says for it.
  for (int pass = 0; pass < 2; ++pass) {
    int rows = 0;
    double total = 0;
    for (int w = 0; w < kWedges; ++w) {
      const auto wi = static_cast<std::size_t>(w);
      const int expect = pass == 0 ? center : static_cast<int>(std::lround(model(wi)));
      const int reach = pass == 0 ? window : 2;
      const int lo = std::max(-max_shift, expect - reach), hi = std::min(max_shift, expect + reach);
      weight[wi] = 0;
      if (lo >= hi) continue;
      int bs = lo;
      for (int s = lo; s <= hi; ++s) {
        if (wsums_[at(w, s, max_shift)].ncc() > wsums_[at(w, bs, max_shift)].ncc()) bs = s;
      }
      const double q = wsums_[at(w, bs, max_shift)].ncc();
      if (bs <= lo || bs >= hi || !(q > 0.1)) continue;  // no peak of its own here
      const double a = wsums_[at(w, bs - 1, max_shift)].ncc(), c = wsums_[at(w, bs + 1, max_shift)].ncc();
      const double den = a - 2 * q + c;
      if (!(den < 0)) continue;
      own[wi] = bs + std::clamp(0.5 * (a - c) / den, -0.5, 0.5);
      weight[wi] = q * -den * std::min(1.0, wsums_[at(w, bs, max_shift)].n / full);
      total += weight[wi];
      ++rows;
    }
    if (rows < static_cast<int>(k) + 2) return tau;
    std::array<double, kWedges> robust{};
    robust.fill(1.0);
    for (int it = 0; it < 6; ++it) {
      // The normal equations, with the ridge on the harmonics; solved by Gauss–Jordan (k = 5).
      std::array<std::array<double, k + 1>, k> m{};
      for (std::size_t w = 0; w < kWedges; ++w) {
        const double wt = weight[w] * robust[w];
        if (!(wt > 0)) continue;
        for (std::size_t i = 0; i < k; ++i) {
          for (std::size_t j = 0; j < k; ++j) m[i][j] += wt * x[w][i] * x[w][j];
          m[i][k] += wt * x[w][i] * own[w];
        }
      }
      for (std::size_t i = 1; i < k; ++i) m[i][i] += kRidge * total;
      for (std::size_t i = 0; i < k; ++i) {
        std::size_t pivot = i;
        for (std::size_t r = i + 1; r < k; ++r) {
          if (std::abs(m[r][i]) > std::abs(m[pivot][i])) pivot = r;
        }
        std::swap(m[i], m[pivot]);
        if (!(std::abs(m[i][i]) > 1e-12)) return tau;
        for (std::size_t r = 0; r < k; ++r) {
          if (r == i) continue;
          const double f = m[r][i] / m[i][i];
          for (std::size_t j = i; j <= k; ++j) m[r][j] -= f * m[i][j];
        }
      }
      for (std::size_t i = 0; i < k; ++i) p[i] = m[i][k] / m[i][i];
      for (std::size_t w = 0; w < kWedges; ++w) {
        const double r = std::abs(own[w] - model(w));
        robust[w] = r > huber ? huber / r : 1.0;
      }
    }
    tau = p[0];
    for (std::size_t w = 0; w < kWedges; ++w) wedge_weight_[w] = weight[w] * robust[w];
    distortion_ = {p[1] * step, p[2] * step, p[3] * step, p[4] * step};
  }
  return tau;
}

}  // namespace oi
