// The subject's fixations in a stretch of a file, for a calibration on them (PLUGINS-SPEC 8.8.3).
#include "openiris/fixations.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <tuple>

#include "openiris/eye_model.hpp"

namespace oi {

namespace {

bool has_gaze(const GazePoint& p) { return std::isfinite(p.t) && std::isfinite(p.h) && std::isfinite(p.v); }

double median_of(std::vector<double> v) {
  if (v.empty()) return kNaN;
  const auto mid = v.begin() + static_cast<std::ptrdiff_t>(v.size() / 2);
  std::nth_element(v.begin(), mid, v.end());
  return *mid;
}

}  // namespace

double fixation_spread(const std::vector<GazePoint>& points, const FixationSettings& s) {
  // The noise from one frame to the next, h and v together: most frames are in fixations, so the
  // median of the steps is the noise's (a Gaussian's step has a median 0.954 times its SD).
  std::vector<double> steps;
  steps.reserve(2 * points.size());
  for (std::size_t k = 1; k < points.size(); ++k) {
    if (!has_gaze(points[k]) || !has_gaze(points[k - 1]) || points[k].t - points[k - 1].t > s.max_gap_seconds) continue;
    steps.push_back(std::abs(points[k].h - points[k - 1].h));
    steps.push_back(std::abs(points[k].v - points[k - 1].v));
  }
  const double noise = steps.size() < 20 ? 0.0 : median_of(std::move(steps)) / 0.954;
  return std::max(s.spread_deg, 3.5 * noise);
}

std::vector<Fixation> find_fixations(const std::vector<GazePoint>& points, const FixationSettings& s) {
  std::vector<Fixation> out;
  const std::size_t n = points.size();
  const double spread = fixation_spread(points, s);
  constexpr std::size_t kNone = static_cast<std::size_t>(-1);
  // Whether point k follows point k - 1 closely enough to be in the same fixation.
  auto follows = [&](std::size_t k) {
    return has_gaze(points[k]) && points[k].t >= points[k - 1].t && points[k].t - points[k - 1].t <= s.max_gap_seconds;
  };
  std::size_t i = 0;
  while (i < n) {
    if (!has_gaze(points[i])) {
      ++i;
      continue;
    }
    // From point i, each point within `spread` of the center so far joins (the center follows);
    // one beyond it is skipped, and the fixation ends when the gaze stays beyond it (at least two
    // points and leave_seconds: a saccade, not a noisy frame), at a gap, or where gaze is missing.
    double h = points[i].h, v = points[i].v;
    double count = 1;
    std::size_t last_in = i, first_out = kNone;
    for (std::size_t k = i + 1; k < n && follows(k); ++k) {
      if (fick_angle_between(points[k].h, points[k].v, h, v) <= spread) {
        count += 1;
        h += (points[k].h - h) / count;
        v += (points[k].v - v) / count;
        last_in = k;
        first_out = kNone;
      } else {
        if (first_out == kNone) first_out = k;
        if (k > first_out && points[k].t - points[first_out].t >= s.leave_seconds) break;
      }
    }
    if (points[last_in].t - points[i].t >= s.min_seconds) {
      Fixation f;
      f.first = i;
      f.last = last_in;
      f.h = h;
      f.v = v;
      f.start = points[i].t;
      f.end = points[last_in].t;
      out.push_back(f);
    }
    // The next starts where the gaze left: after a fixation, or after a start too short to be one
    // (a saccade's frame, the gaze leaving at once).
    i = first_out != kNone ? first_out : last_in + 1;
  }
  return out;
}

std::vector<FixationCluster> cluster_fixations(const std::vector<Fixation>& fixations, const FixationSettings& s) {
  std::vector<FixationCluster> clusters;
  clusters.reserve(fixations.size());
  for (std::size_t k = 0; k < fixations.size(); ++k) {
    const Fixation& f = fixations[k];
    FixationCluster c;
    c.h = f.h;
    c.v = f.v;
    c.seconds = std::max(f.end - f.start, 0.0);
    c.start = f.start;
    c.fixations = {k};
    clusters.push_back(std::move(c));
  }
  // Each center weighted by how long it was held (a fixation of no length still counts a little).
  auto weight = [](const FixationCluster& c) { return std::max(c.seconds, 1e-3); };
  while (clusters.size() > 1) {
    double best = std::numeric_limits<double>::infinity();
    std::size_t a = 0, b = 0;
    for (std::size_t i = 0; i < clusters.size(); ++i) {
      for (std::size_t j = i + 1; j < clusters.size(); ++j) {
        const double d = fick_angle_between(clusters[i].h, clusters[i].v, clusters[j].h, clusters[j].v);
        if (d < best) {
          best = d;
          a = i;
          b = j;
        }
      }
    }
    if (!(best < s.radius_deg)) break;
    FixationCluster& x = clusters[a];
    FixationCluster& y = clusters[b];
    const double wx = weight(x), wy = weight(y);
    x.h = (x.h * wx + y.h * wy) / (wx + wy);
    x.v = (x.v * wx + y.v * wy) / (wx + wy);
    x.seconds += y.seconds;
    x.start = std::min(x.start, y.start);
    x.fixations.insert(x.fixations.end(), y.fixations.begin(), y.fixations.end());
    std::sort(x.fixations.begin(), x.fixations.end());
    clusters.erase(clusters.begin() + static_cast<std::ptrdiff_t>(b));
  }
  std::stable_sort(clusters.begin(), clusters.end(), [](const FixationCluster& x, const FixationCluster& y) { return x.start < y.start; });
  for (auto& c : clusters) c.keep = c.seconds >= s.short_seconds;
  return clusters;
}

TargetMatch match_targets(const std::vector<FixationCluster>& clusters, const std::vector<Target>& targets) {
  TargetMatch out;
  out.targets.assign(clusters.size(), std::nullopt);
  std::vector<std::size_t> kept;
  for (std::size_t i = 0; i < clusters.size(); ++i) {
    if (clusters[i].keep && std::isfinite(clusters[i].h) && std::isfinite(clusters[i].v)) kept.push_back(i);
  }
  if (kept.empty() || targets.empty()) return out;
  // A cluster takes a target only within half the distance between the closest two targets.
  double closest = std::numeric_limits<double>::infinity();
  for (std::size_t i = 0; i < targets.size(); ++i) {
    for (std::size_t j = i + 1; j < targets.size(); ++j) {
      const double d = fick_angle_between(targets[i].h, targets[i].v, targets[j].h, targets[j].v);
      if (d > 1e-9) closest = std::min(closest, d);
    }
  }
  const double reach = std::isfinite(closest) ? closest / 2 : 5.0;
  auto weight = [&](std::size_t i) { return std::max(clusters[i].seconds, 1e-3); };

  struct Transform {
    double scale = 1, h = 0, v = 0;
  };
  // Each kept cluster's target under a transform (one cluster per target, the closest pairs first),
  // as indices into targets (-1: none).
  auto assign = [&](const Transform& tr) {
    std::vector<std::tuple<double, std::size_t, std::size_t>> pairs;
    for (std::size_t k = 0; k < kept.size(); ++k) {
      const FixationCluster& c = clusters[kept[k]];
      const double h = tr.scale * c.h + tr.h, v = tr.scale * c.v + tr.v;
      for (std::size_t j = 0; j < targets.size(); ++j) {
        const double d = fick_angle_between(h, v, targets[j].h, targets[j].v);
        if (d <= reach) pairs.emplace_back(d, k, j);
      }
    }
    std::sort(pairs.begin(), pairs.end());
    std::vector<int> of(kept.size(), -1);
    std::vector<bool> taken(targets.size(), false);
    for (const auto& [d, k, j] : pairs) {
      if (of[k] >= 0 || taken[j]) continue;
      of[k] = static_cast<int>(j);
      taken[j] = true;
    }
    return of;
  };
  // The scale and shift that best put the assigned clusters on their targets (weighted least
  // squares, no rotation), the scale kept within 0.5 to 2.
  auto refit = [&](const std::vector<int>& of, Transform& tr) {
    double w = 0, ch = 0, cv = 0, th = 0, tv = 0;
    for (std::size_t k = 0; k < kept.size(); ++k) {
      if (of[k] < 0) continue;
      const double wk = weight(kept[k]);
      const FixationCluster& c = clusters[kept[k]];
      const Target& t = targets[static_cast<std::size_t>(of[k])];
      w += wk;
      ch += wk * c.h;
      cv += wk * c.v;
      th += wk * t.h;
      tv += wk * t.v;
    }
    if (w <= 0) return;
    ch /= w;
    cv /= w;
    th /= w;
    tv /= w;
    double cross = 0, var = 0;
    for (std::size_t k = 0; k < kept.size(); ++k) {
      if (of[k] < 0) continue;
      const double wk = weight(kept[k]);
      const FixationCluster& c = clusters[kept[k]];
      const Target& t = targets[static_cast<std::size_t>(of[k])];
      cross += wk * ((c.h - ch) * (t.h - th) + (c.v - cv) * (t.v - tv));
      var += wk * ((c.h - ch) * (c.h - ch) + (c.v - cv) * (c.v - cv));
    }
    tr.scale = var > 1e-9 ? std::clamp(cross / var, 0.5, 2.0) : 1.0;
    tr.h = th - tr.scale * ch;
    tr.v = tv - tr.scale * cv;
  };
  // What a matching places (fixation time) and how far off it leaves them (weighted squares).
  auto score = [&](const std::vector<int>& of, const Transform& tr) {
    double placed = 0, off = 0;
    for (std::size_t k = 0; k < kept.size(); ++k) {
      if (of[k] < 0) continue;
      const FixationCluster& c = clusters[kept[k]];
      const Target& t = targets[static_cast<std::size_t>(of[k])];
      placed += weight(kept[k]);
      off += weight(kept[k]) * (std::pow(tr.scale * c.h + tr.h - t.h, 2) + std::pow(tr.scale * c.v + tr.v - t.v, 2));
    }
    return std::make_pair(placed, off);
  };

  bool found = false;
  std::vector<int> best_of;
  Transform best_tr;
  std::pair<double, double> best_score{0, 0};
  // Every cluster on every target as the start: the shift that puts it there, then refined.
  for (std::size_t a = 0; a < kept.size(); ++a) {
    for (const Target& t : targets) {
      Transform tr;
      tr.h = t.h - clusters[kept[a]].h;
      tr.v = t.v - clusters[kept[a]].v;
      std::vector<int> of = assign(tr);
      for (int again = 0; again < 3; ++again) {
        refit(of, tr);
        std::vector<int> next = assign(tr);
        if (next == of) break;
        of = std::move(next);
      }
      const auto sc = score(of, tr);
      if (sc.first <= 0) continue;
      // Ties (a few clusters fit the grid in several places): the gain nearest the rough gaze's,
      // then the smallest shift from its zero.
      auto same = [](double a, double b) { return std::abs(a - b) <= 1e-9 * std::max({1.0, std::abs(a), std::abs(b)}); };
      bool better = !found || (sc.first > best_score.first && !same(sc.first, best_score.first));
      if (!better && same(sc.first, best_score.first)) {
        const double ds = std::abs(std::log(tr.scale)), best_ds = std::abs(std::log(best_tr.scale));
        if (!same(sc.second, best_score.second)) better = sc.second < best_score.second;
        else if (!same(ds, best_ds)) better = ds < best_ds;
        else better = std::hypot(tr.h, tr.v) < std::hypot(best_tr.h, best_tr.v) - 1e-9;
      }
      if (better) {
        found = true;
        best_of = std::move(of);
        best_tr = tr;
        best_score = sc;
      }
    }
  }
  if (!found) return out;
  for (std::size_t k = 0; k < kept.size(); ++k) {
    if (best_of[k] >= 0) out.targets[kept[k]] = targets[static_cast<std::size_t>(best_of[k])];
  }
  // The transform maps the clusters onto the targets: the clusters spread 1/scale as far.
  out.scale = 1.0 / best_tr.scale;
  return out;
}

}  // namespace oi
