#include "openiris/glint_find.hpp"

#include <algorithm>
#include <cmath>

namespace oi {

namespace {
/// Bright blocks this many apart (or closer) are one region: 2, a dark block between them (a lash across the lit skin).
constexpr int kLashGap = 2;

Rect clip(const Rect& r, const Rect& bounds) {
  const int x0 = std::max(r.x, bounds.x);
  const int y0 = std::max(r.y, bounds.y);
  const int x1 = std::min(r.x + r.width, bounds.x + bounds.width);
  const int y1 = std::min(r.y + r.height, bounds.y + bounds.height);
  return {x0, y0, std::max(0, x1 - x0), std::max(0, y1 - y0)};
}

/// A square of half-width r around (x, y), clipped.
Rect square(double x, double y, int r, const Rect& bounds) {
  const int cx = static_cast<int>(std::lround(x));
  const int cy = static_cast<int>(std::lround(y));
  return clip(Rect{cx - r, cy - r, 2 * r + 1, 2 * r + 1}, bounds);
}

bool known(const Point& p) { return std::isfinite(p.x) && std::isfinite(p.y); }
}  // namespace

int choose_glint(std::span<const GlintRegion> regions, Point nearest_to, GlintPick pick) {
  double brightest = 0;
  for (const GlintRegion& r : regions) brightest = std::max(brightest, r.light);
  int first = -1;
  double best = -1;
  for (std::size_t i = 0; i < regions.size(); ++i) {
    const GlintRegion& r = regions[i];
    if (pick == GlintPick::Nearest && known(nearest_to)) {
      if (r.light < kFirstGlintLight * brightest) continue;
      const double off = -std::hypot(r.at.x - nearest_to.x, r.at.y - nearest_to.y);  // the nearest has the greatest
      if (first < 0 || off > best) {
        first = static_cast<int>(i);
        best = off;
      }
    } else if (first < 0 || r.light > best) {
      first = static_cast<int>(i);
      best = r.light;
    }
  }
  return first;
}

const std::vector<GlintRegion>& GlintFinder::find(const EyeImage& image, std::span<const Point> centers, double radius_px, const GlintFindParams& p) {
  regions_.clear();
  const Rect region = eye_region(image);
  const bool circles = !centers.empty() && std::isfinite(radius_px);
  const double R = circles ? std::max(1.0, radius_px) : 200.0;
  // The square the bright regions are found in: round the circles, and wider by the widest glint, so a region reaching into a circle is seen whole (or seen wider
  // than a glint).
  Rect window = region;
  if (circles) {
    const int half = static_cast<int>(std::ceil(R + std::max(0.0, p.max_diameter))) + 1;
    window = Rect{};
    for (const Point& c : centers) {
      if (!known(c)) continue;
      const Rect w = square(c.x, c.y, half, region);
      if (w.empty()) continue;
      if (window.empty()) {
        window = w;
      } else {
        const int x0 = std::min(window.x, w.x), y0 = std::min(window.y, w.y);
        const int x1 = std::max(window.x + window.width, w.x + w.width), y1 = std::max(window.y + window.height, w.y + w.height);
        window = Rect{x0, y0, x1 - x0, y1 - y0};
      }
    }
  }
  if (window.empty()) return regions_;

  // Rough positions, from the bright blocks of the smoothed image (Ryan's downsampling: blocks radius / 100 px wide, 2 × 2 at the default radius of 200, the pupil's
  // scale). Smoothing first, as his does, keeps a single noisy pixel from counting.
  smoothed_.compute(image, window, p.blur);
  area_ = smoothed_.area();
  step_ = std::max(1, static_cast<int>(std::lround(R / 100.0)));
  const double block_threshold = p.threshold * step_ * step_;
  gw_ = area_.width / step_;
  gh_ = area_.height / step_;
  if (gw_ <= 0 || gh_ <= 0) return regions_;
  // Which blocks are bright: 0 dark; -1 bright, inside a circle, and -2 beyond them (not yet in a region); then the region's number. Over the whole square, so a region a
  // circle cuts (the lit skin) is seen whole.
  constexpr int kInCircle = -1, kBeyond = -2;
  cells_.assign(static_cast<std::size_t>(gw_) * static_cast<std::size_t>(gh_), 0);
  light_.resize(cells_.size());  // read only where bright
  auto cell = [&](int gx, int gy) -> int& { return cells_[static_cast<std::size_t>(gy) * static_cast<std::size_t>(gw_) + static_cast<std::size_t>(gx)]; };
  auto center_x = [&](int gx) { return area_.x + gx * step_ + 0.5 * (step_ - 1); };
  auto center_y = [&](int gy) { return area_.y + gy * step_ + 0.5 * (step_ - 1); };
  for (int gy = 0; gy < gh_; ++gy) {
    const int by = area_.y + gy * step_;
    const double cy = center_y(gy);
    for (int gx = 0; gx < gw_; ++gx) {
      const int bx = area_.x + gx * step_;
      const double cx = center_x(gx);
      double sum = 0;
      for (int yy = by; yy < by + step_; ++yy) {
        for (int xx = bx; xx < bx + step_; ++xx) sum += smoothed_.at(xx, yy);
      }
      if (sum < block_threshold) continue;
      bool in = !circles;
      for (const Point& c : centers) {
        if (in) break;
        if (known(c) && (cx - c.x) * (cx - c.x) + (cy - c.y) * (cy - c.y) <= R * R) in = true;
      }
      cell(gx, gy) = in ? kInCircle : kBeyond;
      light_[static_cast<std::size_t>(gy) * static_cast<std::size_t>(gw_) + static_cast<std::size_t>(gx)] = static_cast<float>(sum - block_threshold);
    }
  }

  // The bright regions: groups of bright blocks touching or a gap apart, so the lashes crossing the lit skin don't cut it into pieces as small as a glint. Only those
  // reaching into a circle can be a glint. One wider than the widest (the lid's skin or the sclera, lit by the light) is not.
  int label = 0;
  for (int gy = 0; gy < gh_; ++gy) {
    for (int gx = 0; gx < gw_; ++gx) {
      if (cell(gx, gy) >= 0) continue;
      ++label;
      double count = 0, rx = 0, ry = 0, light = 0;
      bool in = cell(gx, gy) == kInCircle;
      int x0 = gx, x1 = gx, y0 = gy, y1 = gy;
      stack_.clear();
      stack_.push_back(gy * gw_ + gx);
      cell(gx, gy) = label;
      while (!stack_.empty()) {
        const int k = stack_.back();
        stack_.pop_back();
        const int kx = k % gw_, ky = k / gw_;
        count += 1;
        light += light_[static_cast<std::size_t>(k)];
        rx += center_x(kx);
        ry += center_y(ky);
        x0 = std::min(x0, kx);
        x1 = std::max(x1, kx);
        y0 = std::min(y0, ky);
        y1 = std::max(y1, ky);
        for (int dy = -kLashGap; dy <= kLashGap; ++dy) {
          for (int dx = -kLashGap; dx <= kLashGap; ++dx) {
            const int nx = kx + dx, ny = ky + dy;
            if (nx < 0 || ny < 0 || nx >= gw_ || ny >= gh_ || cell(nx, ny) >= 0) continue;
            in = in || cell(nx, ny) == kInCircle;
            cell(nx, ny) = label;
            stack_.push_back(ny * gw_ + nx);
          }
        }
      }
      const double width = static_cast<double>(std::max(x1 - x0 + 1, y1 - y0 + 1) * step_);
      if (!in || width > p.max_diameter) continue;
      // Its blocks and the rim of blocks touching them (a pixel counts as the glint's when its block or a neighbor's is the region's): where `measure` reads.
      const Rect box = clip(Rect{area_.x + (x0 - 1) * step_, area_.y + (y0 - 1) * step_, (x1 - x0 + 3) * step_, (y1 - y0 + 3) * step_}, area_);
      regions_.push_back({.at = {rx / count, ry / count}, .light = light, .size_px = width, .label = label, .box = box});
    }
  }
  return regions_;
}

GlintSpot GlintFinder::measure(std::span<const int> labels, const GlintFindParams& p) {
  GlintSpot failed;
  failed.status = Status::Failed;
  if (gw_ <= 0 || gh_ <= 0 || labels.empty()) return failed;
  int most = 0;
  for (const int l : labels) most = std::max(most, l);
  chosen_.assign(static_cast<std::size_t>(most) + 1, 0);
  for (const int l : labels) chosen_[static_cast<std::size_t>(l)] = 1;
  auto cell = [&](int gx, int gy) { return cells_[static_cast<std::size_t>(gy) * static_cast<std::size_t>(gw_) + static_cast<std::size_t>(gx)]; };
  // Measured on the smoothed image, on the glint's own pixels: those of its region's blocks and of the blocks touching them (its rim, below the block threshold, still has
  // bright pixels), read where they are (the regions' boxes, joined). Nothing else bright counts (the lit skin, a bright fleck of the iris).
  const int step = step_;
  const Rect area = area_;
  auto block_of = [&](int d) { return d >= 0 ? d / step : -((step - 1 - d) / step); };  // rounded down
  auto own = [&](int x, int y) {
    const int gx = block_of(x - area.x);
    const int gy = block_of(y - area.y);
    for (int ny = std::max(0, gy - 1); ny <= std::min(gh_ - 1, gy + 1); ++ny) {
      for (int nx = std::max(0, gx - 1); nx <= std::min(gw_ - 1, gx + 1); ++nx) {
        const int c = cell(nx, ny);
        if (c > 0 && c <= most && chosen_[static_cast<std::size_t>(c)]) return true;
      }
    }
    return false;
  };
  Rect where;
  for (const GlintRegion& r : regions_) {
    if (r.label > most || !chosen_[static_cast<std::size_t>(r.label)]) continue;
    if (where.empty()) {
      where = r.box;
    } else {
      const int x0 = std::min(where.x, r.box.x), y0 = std::min(where.y, r.box.y);
      const int x1 = std::max(where.x + where.width, r.box.x + r.box.width), y1 = std::max(where.y + where.height, r.box.y + r.box.height);
      where = Rect{x0, y0, x1 - x0, y1 - y0};
    }
  }
  if (where.empty()) return failed;
  GlintSpot spot = measure_spot(smoothed_, where, p.threshold, p.min_diameter, own);
  if (spot.good() && spot.major > p.max_diameter) spot.status = Status::Failed;
  return spot;
}

}  // namespace oi
