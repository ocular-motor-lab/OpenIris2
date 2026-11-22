// The eye model fitted from eye movements, by the iris (PLUGINS-SPEC 8.8.4): see iris_fit.hpp.
#include "openiris/iris_fit.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>

namespace oi {

namespace {

/// The median of the frames' finite speeds; infinity when none (every frame counts as slow).
double median_speed(const std::vector<IrisFrame>& frames) {
  std::vector<double> speeds;
  speeds.reserve(frames.size());
  for (const IrisFrame& f : frames) {
    if (std::isfinite(f.speed)) speeds.push_back(f.speed);
  }
  if (speeds.empty()) return std::numeric_limits<double>::infinity();
  const auto mid = speeds.begin() + static_cast<std::ptrdiff_t>(speeds.size() / 2);
  std::nth_element(speeds.begin(), mid, speeds.end());
  return *mid;
}

bool usable(const IrisFrame& f, double slow) { return std::isfinite(f.roundness) && !(std::isfinite(f.speed) && f.speed > slow); }

}  // namespace

std::size_t iris_reference_frame(const std::vector<IrisFrame>& frames) {
  const double slow = median_speed(frames);
  std::size_t best = frames.size();
  double roundest = -1;
  for (std::size_t i = 0; i < frames.size(); ++i) {
    if (usable(frames[i], slow) && frames[i].roundness > roundest) roundest = frames[i].roundness, best = i;
  }
  return best;
}

std::array<std::size_t, kEyeCount> iris_reference_frames(const std::array<std::vector<IrisFrame>, kEyeCount>& frames,
                                                         const std::vector<std::uint64_t>& skip) {
  const std::array<double, kEyeCount> slow{median_speed(frames[0]), median_speed(frames[1])};
  std::map<std::uint64_t, std::size_t> right;
  for (std::size_t j = 0; j < frames[1].size(); ++j) right[frames[1][j].frame] = j;
  std::array<std::size_t, kEyeCount> best{frames[0].size(), frames[1].size()};
  double roundest = -1;
  for (std::size_t i = 0; i < frames[0].size(); ++i) {
    const IrisFrame& a = frames[0][i];
    if (std::find(skip.begin(), skip.end(), a.frame) != skip.end()) continue;
    const auto r = right.find(a.frame);
    if (r == right.end()) continue;
    const IrisFrame& b = frames[1][r->second];
    if (!usable(a, slow[0]) || !usable(b, slow[1])) continue;
    if (const double m = std::min(a.roundness, b.roundness); m > roundest) roundest = m, best = {i, r->second};
  }
  return best;
}

std::vector<float> iris_reference(const std::vector<IrisFrame>& frames, std::size_t ref, const Eye3D& eye) {
  if (ref >= frames.size()) return {};
  IrisPattern iris;
  iris.resize(kIrisFitRings, kIrisFitAngles);
  std::vector<float> p(iris.size(), kNaN);
  const IrisFrame& s = frames[ref];
  if (!iris.read(eye, s.view, s.pupil, s.pupil_r, s.masks, p.data())) return {};
  return p;
}

std::vector<double> iris_correlations(const std::vector<IrisFrame>& frames, std::size_t ref, const Eye3D& eye) {
  std::vector<double> out(frames.size(), 0.0);
  const std::vector<float> reference = iris_reference(frames, ref, eye);
  if (reference.empty()) return out;
  IrisPattern iris;
  iris.resize(kIrisFitRings, kIrisFitAngles);
  std::vector<float> p(iris.size(), kNaN);
  for (std::size_t i = 0; i < frames.size(); ++i) {
    const IrisFrame& s = frames[i];
    if (!iris.read(eye, s.view, s.pupil, s.pupil_r, s.masks, p.data())) continue;
    double shift = 0, peak = 0;
    (void)iris.correlate(p.data(), reference.data(), kIrisFitMaxShift, 1.0, shift, peak);
    if (std::isfinite(peak) && peak > 0) out[i] = peak;
  }
  return out;
}

double iris_mean_correlation(const std::vector<IrisFrame>& frames, std::size_t ref, const Eye3D& eye) {
  if (frames.empty()) return 0;
  double sum = 0;
  for (const double c : iris_correlations(frames, ref, eye)) sum += c;
  return sum / static_cast<double>(frames.size());
}

Globe globe_nelder_mead(const Globe& start, const std::function<double(const Globe&)>& score, double step_px, double step_f,
                        int evals) {
  using P = std::array<double, 3>;
  auto globe = [&](const P& p) { return Globe{p[0], p[1], start.f * std::exp(p[2])}; };
  std::array<P, 4> s{P{start.cx, start.cy, 0}, P{start.cx + step_px, start.cy, 0}, P{start.cx, start.cy + step_px, 0},
                     P{start.cx, start.cy, step_f}};
  std::array<double, 4> v{};
  for (std::size_t i = 0; i < 4; ++i) v[i] = -score(globe(s[i]));
  int used = 4;
  while (used < evals) {
    std::array<std::size_t, 4> o{0, 1, 2, 3};
    std::sort(o.begin(), o.end(), [&](std::size_t a, std::size_t b) { return v[a] < v[b]; });
    const P worst = s[o[3]];
    P c{};
    for (std::size_t k = 0; k < 3; ++k) {
      for (std::size_t j = 0; j < 3; ++j) c[j] += s[o[k]][j] / 3;
    }
    auto along = [&](double t) {
      P p{};
      for (std::size_t j = 0; j < 3; ++j) p[j] = c[j] + t * (worst[j] - c[j]);
      return p;
    };
    const P r = along(-1);
    const double vr = -score(globe(r));
    ++used;
    if (vr < v[o[0]]) {
      const P e = along(-2);
      const double ve = -score(globe(e));
      ++used;
      s[o[3]] = ve < vr ? e : r;
      v[o[3]] = std::min(ve, vr);
    } else if (vr < v[o[2]]) {
      s[o[3]] = r;
      v[o[3]] = vr;
    } else {
      const P k = along(0.5);
      const double vk = -score(globe(k));
      ++used;
      if (vk < v[o[3]]) {
        s[o[3]] = k;
        v[o[3]] = vk;
      } else {  // shrink toward the best
        for (std::size_t i = 1; i < 4; ++i) {
          for (std::size_t j = 0; j < 3; ++j) s[o[i]][j] = 0.5 * (s[o[i]][j] + s[o[0]][j]);
          v[o[i]] = -score(globe(s[o[i]]));
          ++used;
        }
      }
    }
  }
  return globe(s[static_cast<std::size_t>(std::min_element(v.begin(), v.end()) - v.begin())]);
}

Globe fit_globe(const Globe& start, const std::function<double(const Globe&)>& score, double reach_px, double step_px) {
  Globe best = start;
  double best_score = score(start);
  for (double dx = -reach_px; dx <= reach_px; dx += 15) {
    for (double dy = -reach_px; dy <= reach_px; dy += 15) {
      for (const double sf : {0.85, 1.0, 1.15}) {
        const Globe g{start.cx + dx, start.cy + dy, start.f * sf};
        if (const double v = score(g); v > best_score) best_score = v, best = g;
      }
    }
  }
  return globe_nelder_mead(best, score, step_px, 0.04, 80);
}

}  // namespace oi
