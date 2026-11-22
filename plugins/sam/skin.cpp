// The skin around an eye, found again frame after frame: how the head (or the camera) moved in the
// image near the eye, without the eye's own movement, for head.skin. Lucas-Kanade alignment of a
// similarity on a patch with a hole for the eye's opening, inverse compositional (Baker and
// Matthews, "Lucas-Kanade 20 years on", 2004), coarse to fine. No network here.
#include <algorithm>
#include <cmath>
#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

#include "openiris/measures.hpp"
#include "sam.hpp"

namespace oi {
namespace sam {

namespace {

constexpr int kLevels = 4;       // scales: 1, 1/2, 1/4, 1/8
constexpr int kIterations = 30;  // Gauss-Newton steps at most, per scale
constexpr double kTukey = 4.685;
constexpr int kSearch = 8;  // a look around, at the coarsest scale: shifts up to 8 of its pixels (64 at full size)
constexpr double kLookAround = 0.8;  // below this match from the last place, look around too

/// A gray image's pixels in [x0, x1) x [y0, y1) at kLevels scales, each smoothed (sigma 1 pixel of
/// its scale) for its gradients. Pixel (i, j) of scale L is the image's (x0 + 2^L i, y0 + 2^L j):
/// OpenCV's pyrDown centers each pixel on the even pixel of the scale before.
struct Pyramid {
  std::array<cv::Mat, kLevels> level;  // CV_32F
  int x0 = 0, y0 = 0;
};

Pyramid pyramid(const std::uint8_t* gray, int w, int h, int stride, int x0, int y0, int x1, int y1) {
  const cv::Mat image(h, w, CV_8U, const_cast<std::uint8_t*>(gray), static_cast<std::size_t>(stride));
  Pyramid p;
  p.x0 = x0;
  p.y0 = y0;
  cv::Mat cur;
  image(cv::Rect(x0, y0, x1 - x0, y1 - y0)).convertTo(cur, CV_32F);
  for (int l = 0; l < kLevels; ++l) {
    if (l > 0) cv::pyrDown(cur, cur);
    cv::GaussianBlur(cur, p.level[static_cast<std::size_t>(l)], cv::Size(0, 0), 1.0);
  }
  return p;
}

/// Bilinear sample, false outside the image's pixel centers.
bool sample(const cv::Mat& m, double x, double y, float& out) {
  if (!(x >= 0.0 && y >= 0.0 && x <= m.cols - 1 && y <= m.rows - 1)) return false;
  const int i = std::min(static_cast<int>(x), m.cols - 2), j = std::min(static_cast<int>(y), m.rows - 2);
  const float fx = static_cast<float>(x - i), fy = static_cast<float>(y - j);
  const float* r0 = m.ptr<float>(j) + i;
  const float* r1 = m.ptr<float>(j + 1) + i;
  out = (1.0F - fy) * ((1.0F - fx) * r0[0] + fx * r0[1]) + fy * ((1.0F - fx) * r1[0] + fx * r1[1]);
  return true;
}

/// p o d^-1: the inverse compositional update (similarities as complex numbers z -> A z + t).
Similarity compose_inverse(const Similarity& p, const Similarity& d) {
  const double pa = 1.0 + p.a, pb = p.b, da = 1.0 + d.a, db = d.b;
  const double n = da * da + db * db;
  // d^-1: A' = conj(Ad) / |Ad|^2, t' = -A' td.
  const double ia = da / n, ib = -db / n;
  const double itx = -(ia * d.tx - ib * d.ty), ity = -(ib * d.tx + ia * d.ty);
  Similarity r;
  r.a = (pa * ia - pb * ib) - 1.0;
  r.b = pa * ib + pb * ia;
  r.tx = pa * itx - pb * ity + p.tx;
  r.ty = pb * itx + pa * ity + p.ty;
  return r;
}

double median_of(std::vector<float>& v) {
  if (v.empty()) return 0.0;
  const auto mid = v.begin() + static_cast<std::ptrdiff_t>(v.size() / 2);
  std::nth_element(v.begin(), mid, v.end());
  return *mid;
}

}  // namespace

double Similarity::roll() const { return std::atan2(b, 1.0 + a); }
double Similarity::scale() const { return std::hypot(1.0 + a, b); }

bool SkinPatch::set(const std::uint8_t* gray, int w, int h, int stride, Box patch, double hole_w, double hole_h) {
  levels_.clear();
  // The hole is centered on the patch as given; its pixels are those within the image.
  center_ = {(patch.x0 + patch.x1) / 2.0, (patch.y0 + patch.y1) / 2.0};
  const double ax = hole_w * (patch.x1 - patch.x0 + 1.0) / 2.0, ay = hole_h * (patch.y1 - patch.y0 + 1.0) / 2.0;
  box_ = {std::max(0.0, patch.x0), std::max(0.0, patch.y0), std::min(w - 1.0, patch.x1), std::min(h - 1.0, patch.y1)};
  if (box_.x1 - box_.x0 < 16 || box_.y1 - box_.y0 < 16) return false;
  // A margin for the smoothing and the gradients at the coarsest scale.
  const int m = 4 << kLevels;
  const int x0 = std::max(0, static_cast<int>(std::floor(box_.x0)) - m);
  const int y0 = std::max(0, static_cast<int>(std::floor(box_.y0)) - m);
  const int x1 = std::min(w, static_cast<int>(std::ceil(box_.x1)) + 1 + m);
  const int y1 = std::min(h, static_cast<int>(std::ceil(box_.y1)) + 1 + m);
  const Pyramid p = pyramid(gray, w, h, stride, x0, y0, x1, y1);
  for (int l = 0; l < kLevels; ++l) {
    const cv::Mat& im = p.level[static_cast<std::size_t>(l)];
    const int s = 1 << l;
    Level lv;
    lv.step = s;
    for (int j = 1; j + 1 < im.rows; ++j) {
      const float* row = im.ptr<float>(j);
      for (int i = 1; i + 1 < im.cols; ++i) {
        const double x = p.x0 + static_cast<double>(s) * i, y = p.y0 + static_cast<double>(s) * j;
        if (x < box_.x0 || x > box_.x1 || y < box_.y0 || y > box_.y1) continue;
        const double u = x - center_.x, v = y - center_.y;
        if (ax > 0 && ay > 0 && (u / ax) * (u / ax) + (v / ay) * (v / ay) <= 1.0) continue;
        // The gradient per image pixel (central differences at this scale).
        const double gx = (row[i + 1] - row[i - 1]) / (2.0 * s);
        const double gy = (im.ptr<float>(j + 1)[i] - im.ptr<float>(j - 1)[i]) / (2.0 * s);
        lv.u.push_back(static_cast<float>(u));
        lv.v.push_back(static_cast<float>(v));
        lv.t.push_back(row[i]);
        lv.sd.push_back({static_cast<float>(gx * u + gy * v), static_cast<float>(-gx * v + gy * u),
                         static_cast<float>(gx), static_cast<float>(gy)});
      }
    }
    if (lv.t.size() < (l == 0 ? 400U : 50U)) break;  // too small at this scale: start from the one before
    levels_.push_back(std::move(lv));
  }
  if (levels_.empty()) return false;
  // Texture to align on, in every direction of the four: the Hessian at full size, its turn and
  // scale columns in pixels at the patch's edge, has a smallest eigenvalue of at least a hundredth
  // of a gray level per pixel, squared, per pixel.
  const Level& l0 = levels_.front();
  const double r = 0.5 * std::hypot(box_.x1 - box_.x0, box_.y1 - box_.y0);
  cv::Matx44d H = cv::Matx44d::zeros();
  for (const auto& d : l0.sd) {
    const double q[4] = {d[0] / r, d[1] / r, d[2], d[3]};
    for (int a = 0; a < 4; ++a)
      for (int b = 0; b < 4; ++b) H(a, b) += q[a] * q[b];
  }
  cv::Mat values;
  cv::eigen(cv::Mat(H), values);
  if (!(values.at<double>(3) / static_cast<double>(l0.sd.size()) >= 1e-4)) {
    levels_.clear();
    return false;
  }
  return true;
}

bool SkinPatch::find(const std::uint8_t* gray, int w, int h, int stride, Similarity& s, double& match) const {
  match = 0.0;
  if (levels_.empty()) return false;
  Similarity p = s;
  // The image around where the patch was, with room for the first look's shifts and the steps.
  double bx0 = 1e300, by0 = 1e300, bx1 = -1e300, by1 = -1e300;
  for (const auto& [x, y] : {std::pair{box_.x0, box_.y0}, std::pair{box_.x1, box_.y0}, std::pair{box_.x1, box_.y1},
                             std::pair{box_.x0, box_.y1}}) {
    const double u = x - center_.x, v = y - center_.y;
    const double X = center_.x + p.tx + (1.0 + p.a) * u - p.b * v, Y = center_.y + p.ty + p.b * u + (1.0 + p.a) * v;
    bx0 = std::min(bx0, X);
    by0 = std::min(by0, Y);
    bx1 = std::max(bx1, X);
    by1 = std::max(by1, Y);
  }
  if (!std::isfinite(bx0) || !std::isfinite(by0)) return false;
  const double m = (kSearch + 4) << (kLevels - 1);
  const int x0 = std::clamp(static_cast<int>(std::floor(bx0 - m)), 0, w);
  const int y0 = std::clamp(static_cast<int>(std::floor(by0 - m)), 0, h);
  const int x1 = std::clamp(static_cast<int>(std::ceil(bx1 + m)) + 1, 0, w);
  const int y1 = std::clamp(static_cast<int>(std::ceil(by1 + m)) + 1, 0, h);
  if (x1 - x0 < 32 || y1 - y0 < 32) return false;
  const Pyramid pyr = pyramid(gray, w, h, stride, x0, y0, x1, y1);

  std::vector<float> iw, e, wt, abs_e;
  std::vector<std::uint8_t> in;
  // The patch's pixels at scale l under p, shifted by (dx, dy) image pixels: how many fell in the image.
  auto warp = [&](const Level& lv, const cv::Mat& im, const Similarity& q, double dx, double dy) {
    const std::size_t n = lv.t.size();
    iw.resize(n);
    in.resize(n);
    std::size_t count = 0;
    const double inv = 1.0 / lv.step;
    for (std::size_t k = 0; k < n; ++k) {
      const double u = lv.u[k], v = lv.v[k];
      const double X = center_.x + q.tx + dx + (1.0 + q.a) * u - q.b * v;
      const double Y = center_.y + q.ty + dy + q.b * u + (1.0 + q.a) * v;
      in[k] = sample(im, (X - pyr.x0) * inv, (Y - pyr.y0) * inv, iw[k]) ? 1 : 0;
      count += in[k];
    }
    return count;
  };
  // The correlation of the warped image with the template over the pixels in the image.
  auto correlation = [&](const Level& lv) {
    double n = 0, si = 0, st = 0, sii = 0, stt = 0, sit = 0;
    for (std::size_t k = 0; k < lv.t.size(); ++k) {
      if (!in[k]) continue;
      const double a = iw[k], b = lv.t[k];
      n += 1;
      si += a;
      st += b;
      sii += a * a;
      stt += b * b;
      sit += a * b;
    }
    if (n < 2) return 0.0;
    const double cov = sit - si * st / n, vi = sii - si * si / n, vt = stt - st * st / n;
    return vi > 0 && vt > 0 ? cov / std::sqrt(vi * vt) : 0.0;
  };

  // Coarse to fine from a start: the similarity found, and its match at full size.
  const int top = static_cast<int>(levels_.size()) - 1;
  auto refine = [&](Similarity p, Similarity& out, double& out_match) {
    for (int l = top; l >= 0; --l) {
      const Level& lv = levels_[static_cast<std::size_t>(l)];
      const cv::Mat& im = pyr.level[static_cast<std::size_t>(l)];
      const std::size_t n = lv.t.size();
      e.resize(n);
      wt.resize(n);
      for (int it = 0; it < kIterations; ++it) {
        if (warp(lv, im, p, 0.0, 0.0) * 2 < n) return false;
        // The image's gain and offset to the patch's, then Tukey's weights on what's left; twice,
        // the second fit with the first's weights.
        for (std::size_t k = 0; k < n; ++k) wt[k] = in[k];
        for (int round = 0; round < 2; ++round) {
          double sw = 0, si = 0, st = 0, sii = 0, sit = 0;
          for (std::size_t k = 0; k < n; ++k) {
            const double c = wt[k];
            if (c <= 0) continue;
            sw += c;
            si += c * iw[k];
            st += c * lv.t[k];
            sii += c * iw[k] * iw[k];
            sit += c * iw[k] * lv.t[k];
          }
          const double det = sw * sii - si * si;
          if (!(sw > 0) || !(std::abs(det) > 1e-9)) return false;
          const double gain = (sw * sit - si * st) / det, offset = (st - gain * si) / sw;
          abs_e.clear();
          for (std::size_t k = 0; k < n; ++k) {
            e[k] = static_cast<float>(gain * iw[k] + offset - lv.t[k]);
            if (in[k]) abs_e.push_back(std::abs(e[k]));
          }
          // The residuals' robust spread, at least half a gray level (an image matched to itself).
          const double sigma = std::max(0.5, 1.4826 * median_of(abs_e));
          const double c = 1.0 / (kTukey * sigma);
          for (std::size_t k = 0; k < n; ++k) {
            const double r = e[k] * c;
            wt[k] = in[k] && std::abs(r) < 1.0 ? static_cast<float>((1.0 - r * r) * (1.0 - r * r)) : 0.0F;
          }
        }
        cv::Matx44d H = cv::Matx44d::zeros();
        cv::Vec4d g = cv::Vec4d::all(0.0);
        for (std::size_t k = 0; k < n; ++k) {
          const double c = wt[k];
          if (c <= 0) continue;
          const auto& d = lv.sd[k];
          for (int a = 0; a < 4; ++a) {
            g[a] += c * d[a] * e[k];
            for (int b = a; b < 4; ++b) H(a, b) += c * d[a] * d[b];
          }
        }
        for (int a = 0; a < 4; ++a)
          for (int b = 0; b < a; ++b) H(a, b) = H(b, a);
        cv::Vec4d dp;
        if (!cv::solve(H, g, dp, cv::DECOMP_CHOLESKY)) return false;
        p = compose_inverse(p, {dp[0], dp[1], dp[2], dp[3]});
        if (!std::isfinite(p.a) || !std::isfinite(p.b) || !std::isfinite(p.tx) || !std::isfinite(p.ty)) return false;
        if (std::abs(p.roll()) > 0.25 * kPi || p.scale() < 0.5 || p.scale() > 2.0) return false;
        // Done at this scale when the step is a hundredth of its pixel at the patch's edge.
        const double r = 0.5 * std::hypot(box_.x1 - box_.x0, box_.y1 - box_.y0);
        if (std::hypot(dp[2], dp[3]) < 0.01 * lv.step && std::hypot(dp[0], dp[1]) * r < 0.01 * lv.step) break;
      }
    }
    const Level& l0 = levels_.front();
    if (warp(l0, pyr.level[0], p, 0.0, 0.0) * 2 < l0.t.size()) return false;
    out = p;
    out_match = correlation(l0);
    return true;
  };

  // From the last frame's place first. Only if that fails or barely matches (a fast movement, or
  // the skin lost for a while), the shifts around it at the coarsest scale too, and the better
  // match of the two: a look around at every frame would jump to another place whenever the lids
  // change the skin's look (looking down, a blink).
  Similarity best = s;
  double best_match = -1.0;
  const bool from_last = refine(s, best, best_match);
  if (!from_last || best_match < kLookAround) {
    const Level& lv = levels_[static_cast<std::size_t>(top)];
    const cv::Mat& im = pyr.level[static_cast<std::size_t>(top)];
    double c_best = -2.0, bdx = 0.0, bdy = 0.0;
    for (int jy = -kSearch; jy <= kSearch; ++jy) {
      for (int jx = -kSearch; jx <= kSearch; ++jx) {
        const double dx = static_cast<double>(jx) * lv.step, dy = static_cast<double>(jy) * lv.step;
        if (warp(lv, im, s, dx, dy) * 2 < lv.t.size()) continue;
        const double c = correlation(lv);
        // A tie goes to the smaller shift.
        if (c > c_best + 1e-9 || (std::abs(c - c_best) <= 1e-9 && std::hypot(dx, dy) < std::hypot(bdx, bdy))) {
          c_best = c;
          bdx = dx;
          bdy = dy;
        }
      }
    }
    Similarity start = s, found;
    start.tx += bdx;
    start.ty += bdy;
    double found_match = -1.0;
    if (c_best > -1.5 && refine(start, found, found_match) && found_match > best_match) {
      best = found;
      best_match = found_match;
    }
  }
  if (best_match < -0.5) return false;
  s = best;
  match = best_match;
  return true;
}

}  // namespace sam
}  // namespace oi
