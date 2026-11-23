// The limbus found on an image (PLUGINS-SPEC 8.13).
#include "openiris/iris_limbus.hpp"

#include <algorithm>
#include <cstdint>
#include <vector>

namespace oi {

namespace {

constexpr double kFanDeg = 35.0;     // the rays' fans either side of the pupil, about horizontal
constexpr double kRayStepDeg = 2.5;
constexpr double kSampleStep = 0.5;  // px along a ray
constexpr int kGradientHalf = 4;     // samples: a step is measured 2 px each side
constexpr int kLevelSamples = 8;     // samples each side averaged for a step's height (4 px)
constexpr int kCandidates = 6;       // the strongest steps kept on each ray
constexpr int kTries = 400;          // circles tried through three rays' steps
constexpr double kInlierShare = 0.025;  // a step within this share of the radius is on the circle
// How far the pupil's center may sit from the limbus's, over its radius: pupils sit a few tenths of a
// millimeter off their limbus's center, nasal and up (Wildenmann & Schaeffel 2013: 0.1 to 0.3 mm on
// average, about as much spread), rarely past 0.6 mm; 0.7 mm of a 5.9 mm radius. Seen through the
// cornea from the side the pupil moves little more (0.013 of the radius on the rendered eyes looking
// 20° off). A circle through one side's limbus and a lid's or a corner's step on the other sits further
// off (0.12 to 0.19 on the demo videos' right eye).
constexpr double kPupilOffCenter = 0.12;

double median_of(std::vector<double> v) {
  if (v.empty()) return kNaN;
  const auto mid = v.begin() + static_cast<std::ptrdiff_t>(v.size() / 2);
  std::nth_element(v.begin(), mid, v.end());
  return *mid;
}

struct Step {
  Point at{kNaN, kNaN};  // full-sensor px
  double height = 0.0;   // gray levels, from the dark side to the light
};

/// The steps from dark to light along the ray from `pupil` toward (dx, dy) between `inner` and
/// `outer` px (cut at the image's edge): the strongest kCandidates of the local peaks, each at least
/// kLimbusMinContrast high, to a tenth of a pixel; none on a glint (`masks`).
std::vector<Step> steps_on(const GrayView& image, const Point& pupil, double dx, double dy, double inner, double outer,
                           std::span<const IrisMask> masks) {
  std::vector<Step> out;
  const double from = inner - kLevelSamples * kSampleStep, to = outer + kLevelSamples * kSampleStep;
  if (!(from > 0) || !(to > from)) return out;
  std::vector<double> level;
  for (int k = 0; from + k * kSampleStep <= to; ++k) {
    const double r = from + k * kSampleStep;
    const float g = image.at(pupil.x + r * dx, pupil.y + r * dy);
    if (std::isnan(g)) break;
    level.push_back(g);
  }
  const int n = static_cast<int>(level.size());
  if (n < 2 * (kLevelSamples + kGradientHalf) + 1) return out;
  std::vector<double> smooth(level);
  for (int k = 1; k + 1 < n; ++k) {
    smooth[static_cast<std::size_t>(k)] =
        (level[static_cast<std::size_t>(k - 1)] + level[static_cast<std::size_t>(k)] + level[static_cast<std::size_t>(k + 1)]) / 3.0;
  }
  auto step = [&](int k) { return smooth[static_cast<std::size_t>(k + kGradientHalf)] - smooth[static_cast<std::size_t>(k - kGradientHalf)]; };
  const int k0 = std::max(kLevelSamples, kGradientHalf + 1), k1 = std::min(n - 1 - kLevelSamples, n - 2 - kGradientHalf);
  struct Peak {
    int k;
    double g;
  };
  std::vector<Peak> peaks;
  for (int k = k0 + 1; k < k1; ++k) {
    const double g = step(k);
    if (g > 0 && g >= step(k - 1) && g > step(k + 1)) peaks.push_back({k, g});
  }
  std::sort(peaks.begin(), peaks.end(), [](const Peak& a, const Peak& b) { return a.g > b.g; });
  for (const Peak& pk : peaks) {
    if (static_cast<int>(out.size()) == kCandidates) break;
    double dark = 0, light = 0;
    for (int i = 1; i <= kLevelSamples; ++i) {
      dark += level[static_cast<std::size_t>(std::max(0, pk.k - i))];
      light += level[static_cast<std::size_t>(std::min(n - 1, pk.k + i))];
    }
    const double height = (light - dark) / kLevelSamples;
    if (height < kLimbusMinContrast) continue;
    const double a = step(pk.k - 1), b = step(pk.k), c = step(pk.k + 1), d = a - 2 * b + c;
    const double offset = d < 0 ? std::clamp(0.5 * (a - c) / d, -0.5, 0.5) : 0.0;
    const double r = from + (pk.k + offset) * kSampleStep;
    const Point at{pupil.x + r * dx, pupil.y + r * dy};
    bool on_glint = false;
    for (const IrisMask& m : masks) on_glint = on_glint || (at.x - m.x) * (at.x - m.x) + (at.y - m.y) * (at.y - m.y) < m.r2;
    if (!on_glint) out.push_back({.at = at, .height = height});
  }
  return out;
}

struct Circle {
  double cx = kNaN, cy = kNaN, r = kNaN;
};

/// The circle through three points; none when they're in a line.
Circle circle_of(const Point& a, const Point& b, const Point& c) {
  const double d = 2 * (a.x * (b.y - c.y) + b.x * (c.y - a.y) + c.x * (a.y - b.y));
  if (!(std::abs(d) > 1e-9)) return {};
  const double a2 = a.x * a.x + a.y * a.y, b2 = b.x * b.x + b.y * b.y, c2 = c.x * c.x + c.y * c.y;
  Circle o;
  o.cx = (a2 * (b.y - c.y) + b2 * (c.y - a.y) + c2 * (a.y - b.y)) / d;
  o.cy = (a2 * (c.x - b.x) + b2 * (a.x - c.x) + c2 * (b.x - a.x)) / d;
  o.r = std::hypot(a.x - o.cx, a.y - o.cy);
  return o;
}

/// The circle through `points` by least squares on x² + y² + D x + E y + F = 0 (Kåsa's).
Circle circle_through(const std::vector<Point>& points) {
  double sx = 0, sy = 0, sxx = 0, syy = 0, sxy = 0, sz = 0, sxz = 0, syz = 0;
  const auto n = static_cast<double>(points.size());
  for (const Point& p : points) {
    const double z = p.x * p.x + p.y * p.y;
    sx += p.x, sy += p.y, sxx += p.x * p.x, syy += p.y * p.y, sxy += p.x * p.y, sz += z, sxz += p.x * z, syz += p.y * z;
  }
  const double a[3][3] = {{sxx, sxy, sx}, {sxy, syy, sy}, {sx, sy, n}};
  const double b[3] = {-sxz, -syz, -sz};
  auto det3 = [](const double m[3][3]) {
    return m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) +
           m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
  };
  const double det = det3(a);
  if (!(std::abs(det) > 1e-12)) return {};
  double sol[3];
  for (int col = 0; col < 3; ++col) {
    double m[3][3];
    for (int i = 0; i < 3; ++i) {
      for (int j = 0; j < 3; ++j) m[i][j] = j == col ? b[i] : a[i][j];
    }
    sol[col] = det3(m) / det;
  }
  Circle c{.cx = -sol[0] / 2, .cy = -sol[1] / 2, .r = kNaN};
  const double r2 = c.cx * c.cx + c.cy * c.cy - sol[2];
  if (r2 > 0) c.r = std::sqrt(r2);
  return c;
}

}  // namespace

bool find_limbus(const GrayView& image, const Point& pupil, double inner, double outer, double angle_deg, double aspect,
                 std::span<const IrisMask> masks, LimbusFound& out) {
  out = LimbusFound{};
  if (!image.data || !std::isfinite(pupil.x) || !std::isfinite(pupil.y) || !(inner > 0) || !(outer > inner) ||
      !(aspect > 0.2 && aspect <= 1.0)) {
    return false;
  }
  // The steps on rays from the pupil's center in two fans about horizontal, left and right, where
  // the lids leave the limbus clearest.
  std::vector<std::vector<Step>> rays;
  const int each = static_cast<int>(std::lround(kFanDeg / kRayStepDeg));
  for (const double side : {0.0, 180.0}) {
    for (int k = -each; k <= each; ++k) {
      const double a = (side + k * kRayStepDeg) * kRadPerDeg;
      std::vector<Step> steps = steps_on(image, pupil, std::cos(a), std::sin(a), inner, outer, masks);
      if (!steps.empty()) rays.push_back(std::move(steps));
    }
  }
  out.edges = static_cast<int>(rays.size());
  if (rays.size() < 8) return false;
  // The limbus of a shape (turned `angle` deg, its minor over its major `ratio`): the circle most rays
  // agree on in the frame where that shape is one (turned by −angle, its minor axis stretched by
  // 1/ratio), each ray's nearest step within kInlierShare of it counting its height; through one step
  // of each of three rays, tried kTries times (a fixed sequence, the same each time); its center
  // within kPupilOffCenter of its radius of the pupil's. Refined by least squares on the steps it
  // chose, twice. Its score: the heights that agree.
  struct Fit {
    Circle c;
    double score = 0, angle = 0, ca = 1, sa = 0, ratio = 1;
    std::vector<const Step*> chosen;
  };
  auto fit_shape = [&](double angle, double ratio) {
    Fit f;
    f.angle = angle, f.ca = std::cos(angle * kRadPerDeg), f.sa = std::sin(angle * kRadPerDeg), f.ratio = ratio;
    auto round = [&](const Step& st) {
      const double x = st.at.x - pupil.x, y = st.at.y - pupil.y;
      return Point{x * f.ca + y * f.sa, (-x * f.sa + y * f.ca) / ratio};
    };
    std::vector<std::vector<Point>> rounded;
    for (const auto& ray : rays) {
      std::vector<Point> r;
      for (const Step& st : ray) r.push_back(round(st));
      rounded.push_back(std::move(r));
    }
    auto support = [&](const Circle& c, std::vector<const Step*>* chosen) {
      double score = 0;
      if (chosen) chosen->clear();
      for (std::size_t i = 0; i < rays.size(); ++i) {
        const Step* best = nullptr;
        double off = kInlierShare * c.r;
        for (std::size_t j = 0; j < rays[i].size(); ++j) {
          const Point& q = rounded[i][j];
          if (const double d = std::abs(std::hypot(q.x - c.cx, q.y - c.cy) - c.r); d <= off) off = d, best = &rays[i][j];
        }
        if (best) {
          score += best->height;
          if (chosen) chosen->push_back(best);
        }
      }
      return score;
    };
    std::uint64_t state = 0x9E3779B97F4A7C15ull;
    auto pick = [&](std::size_t n) {
      state ^= state << 13, state ^= state >> 7, state ^= state << 17;
      return static_cast<std::size_t>(state % n);
    };
    for (int t = 0; t < kTries; ++t) {
      const std::size_t i = pick(rays.size()), j = pick(rays.size()), k = pick(rays.size());
      if (i == j || j == k || i == k) continue;
      const Circle c = circle_of(rounded[i][pick(rounded[i].size())], rounded[j][pick(rounded[j].size())],
                                 rounded[k][pick(rounded[k].size())]);
      if (!std::isfinite(c.r) || c.r < inner || c.r > outer / ratio || std::hypot(c.cx, c.cy) > kPupilOffCenter * c.r) continue;
      if (const double sc = support(c, nullptr); sc > f.score) f.score = sc, f.c = c;
    }
    if (!std::isfinite(f.c.r)) return f;
    for (int pass = 0; pass < 2; ++pass) {
      (void)support(f.c, &f.chosen);
      if (f.chosen.size() < 8) break;
      std::vector<Point> pts;
      for (const Step* st : f.chosen) pts.push_back(round(*st));
      const Circle c = circle_through(pts);
      if (!std::isfinite(c.r)) break;
      f.c = c;
    }
    f.score = support(f.c, &f.chosen);
    return f;
  };
  // Kept when two thirds of the rays agree, the step is high enough and the pupil still sits within
  // kPupilOffCenter of the center (least squares can move it); `out` says how it went.
  auto keep = [&](const Fit& f) {
    out.points.clear();
    if (!std::isfinite(f.c.r) || f.chosen.size() < 8) return false;
    std::vector<double> off, heights;
    for (const Step* st : f.chosen) {
      const double x = st->at.x - pupil.x, y = st->at.y - pupil.y;
      const Point q{x * f.ca + y * f.sa, (-x * f.sa + y * f.ca) / f.ratio};
      off.push_back(std::abs(std::hypot(q.x - f.c.cx, q.y - f.c.cy) - f.c.r));
      heights.push_back(st->height);
      out.points.push_back(st->at);
    }
    out.agree = static_cast<int>(f.chosen.size());
    out.spread = 1.4826 * median_of(off) / f.c.r;
    out.contrast = median_of(heights);
    out.center = {pupil.x + f.c.cx * f.ca - f.c.cy * f.ratio * f.sa, pupil.y + f.c.cx * f.sa + f.c.cy * f.ratio * f.ca};
    out.angle_deg = f.angle, out.aspect = f.ratio;
    const bool centered = std::hypot(f.c.cx, f.c.cy) <= kPupilOffCenter * f.c.r;
    if (3 * out.agree < 2 * out.edges || !(out.contrast >= kLimbusMinContrast) || !centered) return false;
    out.width_px = 2 * f.c.r;
    return true;
  };
  // The shape expected; when that isn't kept, a circle (the eye model's view of the eye can be off
  // too). Not the better of the two: fans about horizontal can't tell a shape's axes apart, and a
  // circle there measures the limbus across, its minor axis when its major is upright.
  if (keep(fit_shape(angle_deg, aspect))) return true;
  return aspect < 0.999 && keep(fit_shape(0.0, 1.0));
}

}  // namespace oi
