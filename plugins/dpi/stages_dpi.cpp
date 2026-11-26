// Dual Purkinje imaging (docs/spec/DPI-SPEC.md): P1 (glints.p1), P4 and the DPI signal P4 − P1
// (dpi.p4, in the pupil the core's pupil.centroid finds) and the eye's center from them (dpi.center).
// The method is Ryan Ressmeyer's, from his OpenIrisDPI plugin for OpenIris
// (github.com/ryan-ressmeyer/OpenIrisDPI; Ressmeyer et al., J. Neurosci. Methods 2026, 110693);
// this is a new implementation written from a reading of it, with no code copied. DPI-SPEC 7 says
// what differs and why.
#include "dpi.hpp"
#include "openiris/glint_search.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numbers>
#include <tuple>
#include <utility>

#include "openiris/calibration.hpp"
#include "openiris/eye_model.hpp"
#include "openiris/globe.hpp"
#include "openiris/outputs.hpp"
#include "dpi/outputs.hpp"  // the plugin's own outputs (PLUGINS-SPEC 18.10)
#include "openiris/pupil.hpp"
#include "openiris/rig.hpp"

namespace oi {

namespace dpi {

namespace {

/// With P1 looked for where the lights put it: a region needs this share of the most light near
/// there to be P1 (a lit fleck of skin or iris has a fifth of a saturated P1's or less).
constexpr double kFirstLight = 0.25;
/// Bright blocks this many apart (or closer) are one region for P1: 2, a dark block between them
/// (a lash across the lit skin).
constexpr int kLashGap = 2;
/// How many spots P4's search tries (setting aside those reaching outside the pupil, or too wide)
/// before giving up.
constexpr int kMaxP4Tries = 8;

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

bool finite(const Point& p) { return std::isfinite(p.x) && std::isfinite(p.y); }

/// Brightness above `level` in `rect` of the smoothed image, where `use` says so: centroid and
/// second moments (Ryan's spot measure). Failed when nothing is above the level or the spot's
/// narrowest width is below `min_diameter`.
template <class Use>
Spot measure_spot(const Smoothed& s, const Rect& rect, double level, double min_diameter, Use use) {
  Spot spot;
  // Sums about the rectangle's center, so the second moments don't lose precision.
  const double ox = rect.x + 0.5 * (rect.width - 1);
  const double oy = rect.y + 0.5 * (rect.height - 1);
  double m = 0, mx = 0, my = 0, mxx = 0, myy = 0, mxy = 0;
  for (int y = rect.y; y < rect.y + rect.height; ++y) {
    const double dy = y - oy;
    for (int x = rect.x; x < rect.x + rect.width; ++x) {
      const double w = s.at(x, y) - level;
      if (w <= 0 || !use(x, y)) continue;
      const double dx = x - ox;
      m += w;
      mx += w * dx;
      my += w * dy;
      mxx += w * dx * dx;
      myy += w * dy * dy;
      mxy += w * dx * dy;
    }
  }
  if (m <= 0) {
    spot.status = Status::Failed;
    return spot;
  }
  const double cx = mx / m;
  const double cy = my / m;
  const Ellipse e = moment_ellipse(ox + cx, oy + cy, mxx / m - cx * cx, myy / m - cy * cy, mxy / m - cx * cy);
  spot.x = e.center.x;
  spot.y = e.center.y;
  spot.major = e.major;
  spot.minor = e.minor;
  spot.angle = e.angle;
  spot.size = std::sqrt(e.major * e.minor);
  spot.mass = m;
  spot.status = e.minor >= min_diameter ? Status::Good : Status::Failed;
  return spot;
}

}  // namespace

Spot find_p1(const EyeImage& image, Point around, const P1Params& p, Workspace& w, Point predicted) {
  Spot failed;
  failed.status = Status::Failed;
  const Rect region = eye_region(image);
  using Rough = P1Params::Rough;
  // lights: around where the light puts P1; with no prediction, as largest.
  const bool near_light = p.rough == Rough::Lights && finite(predicted);
  const Rough rule = p.rough == Rough::Lights && !near_light ? Rough::Largest : p.rough;
  const Point c0 = near_light ? predicted : around;
  const bool circle = finite(c0);
  const double R = std::max(1.0, near_light ? p.predicted_radius : p.search_radius);
  // The square the bright regions are found in: around the circle, and wider by the widest P1, so
  // a region reaching into the circle is seen whole (or seen wider than P1).
  const int half = static_cast<int>(std::ceil(R + std::max(0.0, p.max_diameter))) + 1;
  const Rect window = circle ? square(c0.x, c0.y, half, region) : region;
  if (window.empty()) return failed;

  // Rough position, from the bright blocks of the smoothed image (Ryan's downsampling: blocks
  // search_radius / 100 px wide, 2 × 2 at the default radius of 200, the pupil's scale). Smoothing
  // first, as his does, keeps a single noisy pixel from counting.
  w.smoothed.compute(image, window, p.blur);
  const Smoothed& sm = w.smoothed;
  const Rect area = sm.area();  // a copy: P1's measurement smooths another part
  const int step = std::max(1, static_cast<int>(std::lround(std::max(1.0, p.search_radius) / 100.0)));
  const double block_threshold = p.threshold * step * step;
  const int gw = area.width / step;
  const int gh = area.height / step;
  if (gw <= 0 || gh <= 0) return failed;
  // Which blocks are bright: 0 dark; -1 bright, inside the search circle, and -2 beyond it (not
  // yet in a region); then the region's number. Over the whole square around the circle, so a
  // region the circle cuts (the lit skin) is seen whole.
  constexpr int kInCircle = -1, kBeyond = -2;
  w.cells.assign(static_cast<std::size_t>(gw) * static_cast<std::size_t>(gh), 0);
  w.light.resize(w.cells.size());  // read only where bright
  auto cell = [&](int gx, int gy) -> int& {
    return w.cells[static_cast<std::size_t>(gy) * static_cast<std::size_t>(gw) + static_cast<std::size_t>(gx)];
  };
  auto center_x = [&](int gx) { return area.x + gx * step + 0.5 * (step - 1); };
  auto center_y = [&](int gy) { return area.y + gy * step + 0.5 * (step - 1); };
  for (int gy = 0; gy < gh; ++gy) {
    const int by = area.y + gy * step;
    const double cy = center_y(gy);
    for (int gx = 0; gx < gw; ++gx) {
      const int bx = area.x + gx * step;
      const double cx = center_x(gx);
      double sum = 0;
      for (int yy = by; yy < by + step; ++yy) {
        for (int xx = bx; xx < bx + step; ++xx) sum += sm.at(xx, yy);
      }
      if (sum < block_threshold) continue;
      const bool in = !circle || (cx - c0.x) * (cx - c0.x) + (cy - c0.y) * (cy - c0.y) <= R * R;
      cell(gx, gy) = in ? kInCircle : kBeyond;
      w.light[static_cast<std::size_t>(gy) * static_cast<std::size_t>(gw) + static_cast<std::size_t>(gx)] =
          static_cast<float>(sum - block_threshold);
    }
  }

  // The bright regions: groups of bright blocks touching or one block apart, so the lashes
  // crossing the lit skin don't cut it into pieces as small as P1. Only those reaching into the
  // search circle can be P1. One wider than the widest P1 (the lid's skin or the sclera, lit by
  // the light) isn't P1. Of the others, P1 is:
  // - lights: the nearest where the rig's light puts it (the circle's center), of those with at
  //   least kFirstLight of the most light there (a fleck of skin or iris barely passes the
  //   threshold; P1 saturates);
  // - largest (and lights with no prediction): the one with the most light above the threshold
  //   (P1 is the biggest reflection);
  // - all: all of them (Ryan's rule).
  w.chosen.assign(1, 0);  // by region number; 0 is no region
  w.regions.clear();
  double best = -1, best_x = 0, best_y = 0;
  int best_label = 0;
  double sx = 0, sy = 0, n = 0;
  int label = 0;
  for (int gy = 0; gy < gh; ++gy) {
    for (int gx = 0; gx < gw; ++gx) {
      if (cell(gx, gy) >= 0) continue;
      ++label;
      double count = 0, rx = 0, ry = 0, light = 0;
      bool in = cell(gx, gy) == kInCircle;
      int x0 = gx, x1 = gx, y0 = gy, y1 = gy;
      w.stack.clear();
      w.stack.push_back(gy * gw + gx);
      cell(gx, gy) = label;
      while (!w.stack.empty()) {
        const int k = w.stack.back();
        w.stack.pop_back();
        const int kx = k % gw, ky = k / gw;
        count += 1;
        light += w.light[static_cast<std::size_t>(k)];
        rx += center_x(kx);
        ry += center_y(ky);
        x0 = std::min(x0, kx);
        x1 = std::max(x1, kx);
        y0 = std::min(y0, ky);
        y1 = std::max(y1, ky);
        for (int dy = -kLashGap; dy <= kLashGap; ++dy) {
          for (int dx = -kLashGap; dx <= kLashGap; ++dx) {
            const int nx = kx + dx, ny = ky + dy;
            if (nx < 0 || ny < 0 || nx >= gw || ny >= gh || cell(nx, ny) >= 0) continue;
            in = in || cell(nx, ny) == kInCircle;
            cell(nx, ny) = label;
            w.stack.push_back(ny * gw + nx);
          }
        }
      }
      const bool candidate = in && std::max(x1 - x0 + 1, y1 - y0 + 1) * step <= p.max_diameter;
      w.chosen.push_back(candidate && rule == Rough::All ? 1 : 0);
      if (!candidate) continue;
      const double cx = rx / count, cy = ry / count;
      if (rule == Rough::Lights) {
        w.regions.push_back({.x = cx, .y = cy, .light = light, .off = std::hypot(cx - c0.x, cy - c0.y), .label = label});
        continue;
      }
      sx += rx;
      sy += ry;
      n += count;
      if (light > best) {
        best = light;
        best_x = cx;
        best_y = cy;
        best_label = label;
      }
    }
  }
  if (rule == Rough::Lights) {
    double most = 0;
    for (const auto& r : w.regions) most = std::max(most, r.light);
    const Workspace::Region* nearest = nullptr;
    for (const auto& r : w.regions) {
      if (r.light >= kFirstLight * most && (!nearest || r.off < nearest->off)) nearest = &r;
    }
    if (!nearest) return failed;
    best_x = nearest->x;
    best_y = nearest->y;
    best_label = nearest->label;
    n = 1;
  }
  if (n == 0) return failed;
  if (rule != Rough::All) w.chosen[static_cast<std::size_t>(best_label)] = 1;
  const Point rough = rule == Rough::All ? Point{sx / n, sy / n} : Point{best_x, best_y};

  // Measured in a square around it, on the smoothed image, on P1's own pixels: those of its
  // region's blocks and of the blocks touching them (P1's rim, below the block threshold, still
  // has bright pixels). Nothing else bright in the square counts (the lit skin, a bright fleck of
  // the iris).
  auto block_of = [&](int d) { return d >= 0 ? d / step : -((step - 1 - d) / step); };  // rounded down
  auto own = [&](int x, int y) {
    const int gx = block_of(x - area.x);
    const int gy = block_of(y - area.y);
    for (int ny = std::max(0, gy - 1); ny <= std::min(gh - 1, gy + 1); ++ny) {
      for (int nx = std::max(0, gx - 1); nx <= std::min(gw - 1, gx + 1); ++nx) {
        if (w.chosen[static_cast<std::size_t>(cell(nx, ny))]) return true;
      }
    }
    return false;
  };
  const int r = std::max(1, static_cast<int>(std::lround(p.roi_radius)));
  const Rect box = square(rough.x, rough.y, r, region);
  w.smoothed.compute(image, box, p.blur);
  Spot spot = measure_spot(w.smoothed, w.smoothed.area(), p.threshold, p.min_diameter, own);
  if (spot.good() && spot.major > p.max_diameter) spot.status = Status::Failed;
  return spot;
}

Point p4_predicted(Point p1, Point pupil, Point center, const EyeShape& shape, const Purkinje& purkinje) {
  if (!purkinje.valid()) return {kNaN, kNaN};
  // The pupil's and the cornea's center's offsets from the center of rotation, as the image shows
  // them (the eye's axis times their distances), and P1's from the cornea's center (the light's
  // direction, halfway to the camera's).
  const double turn = p4_p1_radius_mm(purkinje, shape) / shape.pupil_distance_mm;
  const double cornea = shape.cornea_offset_mm / shape.pupil_distance_mm;
  const double ax = pupil.x - center.x, ay = pupil.y - center.y;
  const double ox = p1.x - (center.x + cornea * ax), oy = p1.y - (center.y + cornea * ay);
  return {p1.x + turn * ax - purkinje.against_p1 * ox, p1.y + turn * ay - purkinje.against_p1 * oy};
}

Spot find_p4(const EyeImage& image, const Ellipse& pupil, Point p1, const P4Params& p, Workspace& w, Point predicted) {
  Spot failed;
  failed.status = Status::Failed;
  const double A = 0.5 * pupil.major;  // the pupil's semi-axes
  const double B = 0.5 * pupil.minor;
  const double a = A - p.edge_margin;  // the searched part's
  const double b = B - p.edge_margin;
  if (!finite(pupil.center) || !(a > 0) || !(b > 0)) return failed;
  const double theta = std::isfinite(pupil.angle) ? pupil.angle * kRadPerDeg : 0.0;
  const double c = std::cos(theta);
  const double s = std::sin(theta);
  // The pupil's bounding box and a pixel around it: a spot that reaches outside the pupil reaches
  // that far.
  const double ex = std::sqrt(A * A * c * c + B * B * s * s);
  const double ey = std::sqrt(A * A * s * s + B * B * c * c);
  const int x0 = static_cast<int>(std::floor(pupil.center.x - ex)) - 1;
  const int y0 = static_cast<int>(std::floor(pupil.center.y - ey)) - 1;
  const int x1 = static_cast<int>(std::ceil(pupil.center.x + ex)) + 1;
  const int y1 = static_cast<int>(std::ceil(pupil.center.y + ey)) + 1;
  const Rect box = clip(Rect{x0, y0, x1 - x0 + 1, y1 - y0 + 1}, eye_region(image));
  if (box.empty()) return failed;
  w.smoothed.compute(image, box, p.blur);
  const Smoothed& sm = w.smoothed;

  // Each pixel's place. P4 is searched in the pupil shrunk by the edge margin; P1 and the pixels
  // around it are left out, and so are the spots set aside below.
  enum : std::uint8_t { kOutside, kInside, kSearched, kLeftOut, kSeen = 0x80 };
  const bool has_p1 = finite(p1);
  const double exclusion2 = p.p1_exclusion * p.p1_exclusion;
  w.place.resize(static_cast<std::size_t>(box.width) * static_cast<std::size_t>(box.height));
  auto index = [&](int x, int y) {
    return static_cast<std::size_t>(y - box.y) * static_cast<std::size_t>(box.width) + static_cast<std::size_t>(x - box.x);
  };
  bool any_searched = false;
  for (int y = box.y; y < box.y + box.height; ++y) {
    for (int x = box.x; x < box.x + box.width; ++x) {
      const double dx = x - pupil.center.x;
      const double dy = y - pupil.center.y;
      const double u = dx * c + dy * s;
      const double v = -dx * s + dy * c;
      std::uint8_t place = kOutside;
      if (has_p1 && (x - p1.x) * (x - p1.x) + (y - p1.y) * (y - p1.y) <= exclusion2) {
        place = kLeftOut;
      } else if ((u * u) / (a * a) + (v * v) / (b * b) <= 1.0) {
        place = kSearched;
        any_searched = true;
      } else if ((u * u) / (A * A) + (v * v) / (B * B) <= 1.0) {
        place = kInside;
      }
      w.place[index(x, y)] = place;
    }
  }
  if (!any_searched) return failed;
  auto in_mask = [&](int x, int y) { return w.place[index(x, y)] == kSearched; };
  // Where the brightest pixel can be: near where P4 is predicted, else anywhere searched. Only the
  // brightest pixel: P4 is measured on all the pupil's pixels around it, so a P4 near the circle's
  // edge isn't cut.
  const bool near = finite(predicted) && p.search_radius > 0;
  const double near2 = p.search_radius * p.search_radius;
  const Rect look = near ? square(predicted.x, predicted.y, static_cast<int>(std::ceil(p.search_radius)), box) : box;
  if (look.empty()) return failed;
  auto in_look = [&](int x, int y) {
    return !near || (x - predicted.x) * (x - predicted.x) + (y - predicted.y) * (y - predicted.y) <= near2;
  };

  const int r = std::max(1, static_cast<int>(std::lround(p.roi_radius)));
  for (int attempt = 0; attempt < kMaxP4Tries; ++attempt) {
    // Rough position: the brightest pixel left.
    float best = -1;
    int bx = 0, by = 0;
    for (int y = look.y; y < look.y + look.height; ++y) {
      for (int x = look.x; x < look.x + look.width; ++x) {
        const float v = sm.at(x, y);
        if (v > best && in_mask(x, y) && in_look(x, y)) {
          best = v;
          bx = x;
          by = y;
        }
      }
    }
    if (best <= p.background) return failed;  // nothing brighter than the background

    // Its spot: the pixels brighter than the background connected to it (8-connected), P1's left
    // out. P4 is seen through the pupil: a spot that reaches outside it at all is something else
    // (the iris at the pupil's edge, a reflection half on the iris). All of it is set aside. On
    // the smoothed image, so a set-aside spot takes its halo with it; a P4 within about the
    // smoothing of the edge joins it too, and is left out (the edge margin cuts it anyway).
    bool outside = false;
    w.stack.clear();
    w.stack.push_back(static_cast<int>(index(bx, by)));
    w.place[index(bx, by)] |= kSeen;
    for (std::size_t i = 0; i < w.stack.size(); ++i) {
      const int k = w.stack[i];
      const int x = box.x + k % box.width;
      const int y = box.y + k / box.width;
      if ((w.place[static_cast<std::size_t>(k)] & ~kSeen) == kOutside) outside = true;
      for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) {
          const int nx = x + dx, ny = y + dy;
          if (!box.contains(nx, ny)) continue;
          const std::size_t j = index(nx, ny);
          if ((w.place[j] & kSeen) || w.place[j] == kLeftOut || sm.at(nx, ny) <= p.background) continue;
          w.place[j] |= kSeen;
          w.stack.push_back(static_cast<int>(j));
        }
      }
    }
    for (const int k : w.stack) {
      auto& place = w.place[static_cast<std::size_t>(k)];
      place = outside ? std::uint8_t{kLeftOut} : static_cast<std::uint8_t>(place & ~kSeen);
    }
    if (outside) continue;

    Spot spot = measure_spot(sm, square(bx, by, r, box), p.background, p.min_diameter, in_mask);
    if (!spot.good() || p.max_diameter <= 0 || spot.major <= p.max_diameter) return spot;
    // Too wide for P4 (P3): leave it out, with a margin, and look again.
    const double R = 0.5 * spot.major + 2.0;
    const Rect disc = square(spot.x, spot.y, static_cast<int>(std::ceil(R)), box);
    for (int y = disc.y; y < disc.y + disc.height; ++y) {
      for (int x = disc.x; x < disc.x + disc.width; ++x) {
        if ((x - spot.x) * (x - spot.x) + (y - spot.y) * (y - spot.y) <= R * R) w.place[index(x, y)] = kLeftOut;
      }
    }
  }
  return failed;
}

}  // namespace dpi

namespace {

// ---- Settings the DPI stages share (the same declaration from each: the first one wins) ----

Param<int> declare_blur(Settings& s) {
  return Param<int>{s.declare_int("pipeline.dpi.blur", 2, 0, kMaxBlur, "px",
                                  "Smoothing before the thresholds: the radius of a binomial kernel (about a Gaussian "
                                  "of σ = √(radius / 2) px). 0: none.")};
}

// A radius around a point, per eye, drawn around it (P1's and P4's measuring windows): their
// labels say which ("P1 measuring radius"). Where each is looked for is the core's search (glint_search.hpp: "P1 search radius").
EyeParam<double> declare_radius(Settings& s, const std::string& path, const char* label, double def, double min,
                                double max, const char* help, const char* center) {
  ParamDesc d;
  d.path = path;
  d.label = label;
  d.type = ParamType::Double;
  d.default_value = def;
  d.min = min;
  d.max = max;
  d.units = "px";
  d.help = help;
  d.preview = Preview::circle_of(Preview::Size::Radius, center);
  return s.declare_per_eye_param<double>(std::move(d));
}

Param<double> declare_diameter(Settings& s, const std::string& path, const char* label, double def, double max,
                              const char* help) {
  ParamDesc d;
  d.path = path;
  d.label = label;
  d.type = ParamType::Double;
  d.default_value = def;
  d.min = 0;
  d.max = max;
  d.units = "px";
  d.help = help;
  return Param<double>{s.declare(std::move(d))};
}

/// P1's size range (UI-SPEC 13.3), per eye: the narrowest and widest a bright spot can be to be
/// P1. Its previews draw both around P1.
std::pair<EyeParam<double>, EyeParam<double>> declare_p1_size(Settings& s, const std::string& prefix) {
  using Size = Preview::Size;
  auto part = [&](const char* name, const char* label, double def, double min, const char* help, Preview preview) {
    ParamDesc d;
    d.path = prefix + name;
    d.label = label;
    d.type = ParamType::Double;
    d.default_value = def;
    d.min = min;
    d.max = 100;
    d.units = "px";
    d.help = help;
    d.preview = std::move(preview);
    return s.declare_per_eye_param<double>(std::move(d));
  };
  auto smallest = part("min_diameter", "Smallest P1", 5, 0, "A bright spot narrower than this isn't P1 (0: any).",
                       Preview::range({{}, Size::Diameter}, {"max_diameter", Size::Diameter}, "dpi/p1"));
  auto largest = part("max_diameter", "Largest P1", 40, 1,
                      "A bright region or spot wider than this isn't P1: the lid's skin or the sclera, lit by the "
                      "light.",
                      Preview::range({"min_diameter", Size::Diameter}, {{}, Size::Diameter}, "dpi/p1"));
  GroupDesc size;  // one range, drawn as one slider with two handles
  size.path = prefix + "size";
  size.kind = GroupKind::Range;
  size.label = "P1 size";
  size.help = "The narrowest and widest a bright spot can be to be P1.";
  size.parts = {{"min", prefix + "min_diameter"}, {"max", prefix + "max_diameter"}};
  s.declare_group(std::move(size));
  return {smallest, largest};
}

constexpr const char* kCredit = "After Ryan Ressmeyer's OpenIrisDPI (DPI-SPEC).";

// ---- Slot 3: P1, the corneal reflection ----

class GlintP1Stage : public Stage {
 public:
  [[nodiscard]] std::string name() const override { return "glints.p1"; }

  void declare(Declarations& d) override {
    d.describe("P1 (corneal reflection, DPI)", "P1, the light's reflection on the cornea",
               "Finds P1, the bright reflection of the light on the cornea, for a dual Purkinje (DPI) tracker, and "
               "gives it as the eye's glint too. Ryan Ressmeyer's method (OpenIrisDPI).",
               std::string("Rough position: on the smoothed image, the blocks at least as bright as the glint threshold "
                           "(blocks a hundredth of the search circle's diameter wide), in groups of blocks touching or one "
                           "block apart (a lash doesn't cut the lit skin into pieces); groups reaching into the search "
                           "circle and no wider than max_diameter (the lid's skin and the sclera are wider). The search "
                           "is the core's, the same as glints.blob's (glint_search.hpp): search = model: the circle is "
                           "search_radius (mm, turned into pixels by the globe's scale) around where the rig's light nearest "
                           "the eye puts P1 (dpi/p1_predicted: the light's reflection on the cornea, by the law of "
                           "reflection, of the eye in 3D whose pupil shows at the rough center: the eye model's, or before a "
                           "calibration the default eye's, where the head and the slip have put it, GlobeOf and eye_glint; "
                           "none beyond the cornea's edge, or without a light or a camera pose in the rig), else around the "
                           "rough pupil center; search = pupil: around the pupil; search = anywhere (or without a pupil or "
                           "a scale): in the eye's whole region. pick = nearest: P1 is the group nearest the center of those "
                           "with a quarter of the most light there (the group with the most light when the search is around "
                           "the pupil); pick = largest: the group with the most light above the threshold; pick = all: the "
                           "centroid of all of them (Ryan's rule). Then, "
                           "in a square of half-width roi_radius around it, on that group's pixels only (and its "
                           "rim), the centroid and second moments of the smoothed brightness above the threshold. "
                           "Failed when nothing is bright enough in the circle, or the spot's narrowest width is "
                           "below min_diameter or its widest above max_diameter. ") +
                   kCredit);
    Settings& s = d.settings();
    threshold_ = declare_glint_threshold(s);
    search_ = declare_glint_search(s, d.prefix(), "model", "P1", "dpi/p1_predicted");
    blur_ = declare_blur(s);
    roi_ = declare_radius(s, d.prefix() + "roi_radius", "P1 measuring radius", 40, 1, 200,
                          "Where P1 is measured, not where it is looked for (that is the search radius): a square of this half-width around its rough position, larger "
                          "than P1 and its halo.",
                          "dpi/p1");
    std::tie(min_diameter_, max_diameter_) = declare_p1_size(s, d.prefix());
    pick_ = Param<std::string>{s.declare_choice(
        d.prefix() + "pick", "nearest", {"nearest", "largest", "all"},
        "Which of the bright regions in the search is P1. nearest: the one nearest where the search is centered (the model's prediction, or the pupil) of those with "
        "a quarter of the most light there, as largest when the search is around the pupil and the model gave no prediction. largest: the one with the most light "
        "above the glint threshold, so another bright reflection (a saturated P4, a second light, a lit fleck of skin) can't pull it off P1. all: the centroid of "
        "all of them, as Ryan's plugin does.")};
    (void)d.require<out::Image>("The eye's image.");
    approx_ = d.can_use<out::PupilApproxCenter>("Where the pupil is roughly: the eye a light's P1 is predicted on, or "
                                                "where to search; without it, anywhere in the eye's region.");
    head_.declare(d, "Where the eye's globe is, for where the light puts P1 (PLUGINS-SPEC 8.12 part 4).");
    p1_ = d.provide<out::dpi::P1>("Position and size of P1.");
    predicted_ = d.provide<out::dpi::P1Predicted>("Where the rig's light puts P1: where it's searched (rough = lights).");
    glints_ = d.provide<out::Glints>("P1 as the eye's one glint, labeled P1.");
    d.overlay({.kind = OverlayMark::Kind::Spot, .output = "dpi/p1", .field = "p1", .size = "size", .color = 0xA855F7E6u,
               .label = "P1", .missing = "P1 not found"});
    d.overlay({.kind = OverlayMark::Kind::Cross, .output = "dpi/p1_predicted", .field = "position",
               .color = 0xA855F799u});
    // The search around it, drawn as a circle of its diameter.
    d.overlay({.kind = OverlayMark::Kind::Spot, .output = "dpi/p1_predicted", .field = "position", .size = "search",
               .color = 0xA855F766u});
  }

  void process(ViewContext& v) override {
    const int e = index(v.eye());
    dpi::P1Params p;
    p.threshold = v.settings.get(threshold_[e]);
    p.roi_radius = v.settings.get(roi_[e]);
    p.min_diameter = v.settings.get(min_diameter_[e]);
    p.max_diameter = v.settings.get(max_diameter_[e]);
    p.blur = v.settings.get(blur_);
    const std::string& pick = v.settings.get(pick_);
    p.rough = pick == "all" ? dpi::P1Params::Rough::All
              : pick == "largest" ? dpi::P1Params::Rough::Largest
                                  : dpi::P1Params::Rough::Lights;
    // Where to look (the core's search, as glints.blob's): around the glint the eye model puts, else around the pupil, within the size in mm turned into
    // pixels; or the whole region. Where the light puts P1: its reflection on the cornea (eye_glint), none beyond the cornea's cap, or without a light or
    // a camera pose in the rig (then P1 is searched around the pupil, as the largest).
    Point around;  // NaN: anywhere
    if (const auto a = v.get(approx_); a.good()) around = a->center;
    const Point pupil = around;
    const GlintSearch where = glint_search(v, globe_of_, head_, search_, around);
    Point predicted{kNaN, kNaN};
    if (where.kind == GlintSearchKind::Model) predicted = where.predicted;
    if (where.kind != GlintSearchKind::Anywhere) {
      around = where.center;
      p.search_radius = where.radius_px;
      p.predicted_radius = where.radius_px;
    } else {
      around = Point{kNaN, kNaN};
    }
    if (where.prediction == Status::Good) {
      v.set(predicted_, {.position = predicted, .search = 2.0 * where.radius_px}, Status::Good);
    } else {
      v.write(predicted_, where.prediction);
    }
    dpi::Spot spot = dpi::find_p1(v.image, around, p, work_, predicted);
    // The prediction is a first try (as in the core's glint stage): a head that moved since, or a typical eye before a calibration, can put it farther off than
    // the search is wide; with no P1 there, the pupil's neighborhood is looked at, as it is when the model has no prediction.
    if (!spot.good() && where.kind == GlintSearchKind::Model && dpi::finite(pupil)) {
      spot = dpi::find_p1(v.image, pupil, p, work_, Point{kNaN, kNaN});
    }
    auto& g = v.write(glints_, Status::Good);
    if (!spot.good()) {
      v.write(p1_, spot.status);
      g.glints.count = 0;
      return;
    }
    v.set(p1_, {.p1 = {spot.x, spot.y}, .size = spot.size}, Status::Good);
    g.glints.count = 1;
    auto& item = g.glints.items[0];
    item.position = {spot.x, spot.y};
    item.size = spot.size;
    item.source = kNoLabel;
    item.purkinje = 0;  // "P1", the first of the definition's values
  }

 private:
  EyeParam<double> threshold_;
  GlintSearchParams search_;
  Param<int> blur_;
  EyeParam<double> roi_;
  EyeParam<double> min_diameter_;
  EyeParam<double> max_diameter_;
  Param<std::string> pick_;
  In<out::PupilApproxCenter> approx_;
  Out<out::dpi::P1> p1_;
  Out<out::dpi::P1Predicted> predicted_;
  Out<out::Glints> glints_;
  dpi::Workspace work_;
  GlobeInputs head_;
  GlobeOf globe_of_;
};

// ---- Extras: P4, and the DPI signal ----

class DpiP4Stage : public Stage {
 public:
  [[nodiscard]] std::string name() const override { return "dpi.p4"; }

  void declare(Declarations& d) override {
    d.describe("P4 (lens reflection, DPI)", "P4, the reflection on the back of the lens, and P4 − P1",
               "Finds P4, the dim reflection of the light on the back of the lens, inside the pupil, and P4 − P1: the "
               "dual Purkinje (DPI) signal, which follows the eye's rotation and ignores small shifts. Ryan "
               "Ressmeyer's method (OpenIrisDPI).",
               std::string("Where P4 should be (dpi/p4_predicted): from P1, the pupil's center and where the eye's "
                           "globe shows, in an eye of the eye model's shape (dpi::p4_predicted); the globe where the "
                           "eye model has it, or the default eye model's before a calibration (globe_in_view). Inside "
                           "the pupil (its "
                           "ellipse, or a circle of its diameter) shrunk by edge_margin, leaving out p1_exclusion "
                           "around P1, and within search_radius (mm at the eye) of where it should be, or of the pupil, or anywhere in it, as search says: the "
                           "brightest smoothed pixel, then the centroid and second moments of the brightness above "
                           "the pupil threshold in a square of half-width roi_radius around it. Its spot (the "
                           "pixels above the pupil threshold connected to it) must lie inside the pupil: one that "
                           "reaches outside it at all is set aside and the next brightest tried. Failed when the "
                           "spot's narrowest width is below min_diameter, or without P1 (P1 could be taken for P4). "
                           "With max_diameter, a wider spot (P3) is set aside too. ") +
                   kCredit);
    Settings& s = d.settings();
    background_ = declare_pupil_threshold(s);
    blur_ = declare_blur(s);
    roi_ = declare_radius(s, d.prefix() + "roi_radius", "P4 measuring radius", 15, 1, 200,
                          "Where P4 is measured, not where it is looked for (that is the search radius): a square of this half-width around its brightest pixel, larger "
                          "than P4.",
                          "dpi/p4");
    min_diameter_ = declare_diameter(s, d.prefix() + "min_diameter", "Smallest P4", 0.5, 50,
                                     "A spot narrower than this isn't P4 (0: any).");
    max_diameter_ = declare_diameter(
        s, d.prefix() + "max_diameter", "Largest P4", 0, 100,
        "A brighter spot wider than this isn't P4 (P3, the reflection from the front of the lens, is larger): it's "
        "set aside and the next brightest tried. 0: no limit, the brightest is P4 (Ryan's rule).");
    edge_margin_ = Param<double>{
        s.declare_double(d.prefix() + "edge_margin", 3, 0, 50, "px",
                         "P4 is searched this far inside the pupil's edge, so bright iris pixels there don't count.")};
    p1_exclusion_ = Param<double>{s.declare_double(d.prefix() + "p1_exclusion", 40, 0, 200, "px",
                                                   "Pixels this close to P1 are left out, so P1 and its halo aren't "
                                                   "taken for P4.")};
    // The same search as P1's and the glint stage's (PLUGINS-SPEC 8.5.3): where P1 and the pupil put it (model), around the pupil, or the whole pupil, within
    // the size in mm (what 40 px was, at the DPI camera's scale: about 1.2 mm; 1.5 here).
    search_ = declare_glint_search(s, d.prefix(), "model", "P4", "dpi/p4_predicted", 1.5);
    (void)d.require<out::Image>("The eye's image.");
    p1_ = d.require<out::dpi::P1>("What to leave out; without P1, no P4.");
    center_ = d.require<out::PupilCenter>("Where P4 can be: inside the pupil.");
    size_ = d.require<out::PupilSize>("The pupil's extent, when there's no ellipse.");
    ellipse_ = d.can_use<out::PupilEllipse>("The pupil's shape, when a pupil stage gives one.");
    head_.declare(d, "Where the eye's globe is, for where P4 should be (PLUGINS-SPEC 8.12 part 4).");
    p4_ = d.provide<out::dpi::P4>("Position and size of P4.");
    predicted_ = d.provide<out::dpi::P4Predicted>("Where P4 should be, from P1 and the pupil: where it's searched.");
    signal_ = d.provide<out::dpi::P4P1>("P4 minus P1.");
    d.overlay({.kind = OverlayMark::Kind::Spot, .output = "dpi/p4", .field = "p4", .size = "size", .color = 0xFF5FD7FFu,
               .label = "P4"});
    d.overlay({.kind = OverlayMark::Kind::Cross, .output = "dpi/p4_predicted", .field = "position",
               .color = 0xFF5FD799u});
    // The search around it, drawn as a circle of its diameter (as P1's).
    d.overlay({.kind = OverlayMark::Kind::Spot, .output = "dpi/p4_predicted", .field = "position", .size = "search", .color = 0xFF5FD766u});
  }

  void process(ViewContext& v) override {
    const int e = index(v.eye());
    dpi::P4Params p;
    p.background = v.settings.get(background_[e]);
    p.roi_radius = v.settings.get(roi_[e]);
    p.min_diameter = v.settings.get(min_diameter_);
    p.max_diameter = v.settings.get(max_diameter_);
    p.edge_margin = v.settings.get(edge_margin_);
    p.p1_exclusion = v.settings.get(p1_exclusion_);
    p.blur = v.settings.get(blur_);

    const auto p1 = v.get(p1_);
    const auto center = v.get(center_);
    // Where P4 should be, from where the eye's globe shows (an error there moves it only about 0.16
    // times as much).
    Point predicted;
    const GlobeInView& globe = globe_of_(v, head_);
    const Purkinje& purkinje = purkinje_of_(v.settings);
    const bool predicts = p1.good() && center.good() && globe.known && purkinje.valid();
    if (predicts) predicted = dpi::p4_predicted(p1->p1, center->center, globe.image, globe_of_.setup().eye.shape, purkinje);
    // Where to look (the core's search, as P1's): around where P1 and the pupil put it, else around the pupil, within the size in mm turned into pixels; or the whole
    // pupil. P4 is the brightest pixel there.
    const GlintSearch where = search_near(v, globe_of_, head_, search_, center.good() ? center->center : Point{kNaN, kNaN}, predicted);
    const bool anywhere = where.kind == GlintSearchKind::Anywhere;
    p.search_radius = anywhere ? 0.0 : where.radius_px;
    if (predicts) {
      v.set(predicted_, {.position = predicted, .search = anywhere ? kNaN : 2.0 * where.radius_px}, Status::Good);
    } else {
      v.write(predicted_, Status::NotMeasured);
    }
    dpi::Spot spot;
    if (!center.good()) {
      spot.status = center.status() == Status::NotMeasured ? Status::NoPupil : center.status();
    } else if (!p1.good()) {
      spot.status = Status::Failed;  // Ryan's rule: P1 not found could be taken for P4
    } else {
      Ellipse pupil;
      if (const auto el = v.get(ellipse_); el.good()) {
        pupil = el->ellipse;
      } else {
        const auto size = v.get(size_);
        pupil.center = center->center;
        pupil.major = pupil.minor = size.good() ? size->diameter : kNaN;
        pupil.angle = 0;
      }
      spot = dpi::find_p4(v.image, pupil, p1->p1, p, work_, anywhere ? Point{kNaN, kNaN} : where.center);
    }
    if (!spot.good()) {
      v.write(p4_, spot.status);
      v.write(signal_, p1.good() ? spot.status : (p1.status() == Status::NotMeasured ? Status::Failed : p1.status()));
      return;
    }
    v.set(p4_, {.p4 = {spot.x, spot.y}, .size = spot.size}, Status::Good);
    v.set(signal_, {.p4_p1 = {spot.x - p1->p1.x, spot.y - p1->p1.y}}, Status::Good);
  }

 private:
  EyeParam<double> background_;
  Param<int> blur_;
  EyeParam<double> roi_;
  Param<double> min_diameter_;
  Param<double> max_diameter_;
  Param<double> edge_margin_;
  Param<double> p1_exclusion_;
  GlintSearchParams search_;
  In<out::dpi::P1> p1_;
  In<out::PupilCenter> center_;
  In<out::PupilSize> size_;
  In<out::PupilEllipse> ellipse_;
  Out<out::dpi::P4> p4_;
  Out<out::dpi::P4Predicted> predicted_;
  Out<out::dpi::P4P1> signal_;
  dpi::Workspace work_;
  GlobeInputs head_;
  GlobeOf globe_of_;
  dpi::PurkinjeOf purkinje_of_;  // the subject's lens
};

// ---- The eye's center from P1 and P4, for the slip ----

class DpiCenterStage : public Stage {
 public:
  [[nodiscard]] std::string name() const override { return "dpi.center"; }

  void declare(Declarations& d) override {
    d.describe("Eye's center (DPI)", "The eye's center in the image from P1 and P4: the slip",
               "Where the eye's center of rotation is in the image, every frame, from P1 and P4: it moves when the "
               "eye moves against the camera (the head in a chin rest drifting), not when the eye turns. For the slip "
               "with a DPI rig, in place of the Eye's center step: P1 and P4 are sharp, where the pupil's center "
               "drifts slowly with its size.",
               "DPI-SPEC 9. P1 − k (P4 − P1) (dpi::eye_center_from_p1_p4), k the cornea's center's distance from "
               "the center of rotation against P4 − P1's sphere, the eye model's shape (the default eye's before a "
               "calibration): in a typical eye P1 moves 5.7 mm × sin θ as the eye turns and P4 12.2 mm, k = 5.7 / "
               "6.5, so this mix doesn't move. The center's image up to a constant (the light's geometry), as "
               "gaze.dpi keeps where it saw it (center_seen_px). Steady: the median over the window. Not measured "
               "without P1 or P4.");
    const std::string window = d.prefix() + "window";
    (void)d.settings().declare_double(
        window, 2000.0, 0.0, 30000.0, "ms",
        "How far back the steady center looks: the median of the centers over this long. Longer is steadier while "
        "the eye looks around, and follows a slip later. 0: this frame's center. Read when tracking starts.", Live::Idle);
    p1_ = d.require<out::dpi::P1>("P1.");
    p4_ = d.require<out::dpi::P4>("P4.");
    eye_model_ = d.can_use<out::ModelEye>("The eye's shape: its cornea, and P4 − P1's sphere in proportion to its size.");
    d.reads_past_setting(window, "This eye's centers over the window, for the steady one.");
    center_ = d.provide<out::EyeCenter>("The eye's center of rotation in the image, px, this frame's and steady.");
    d.overlay({.kind = OverlayMark::Kind::Cross, .output = "oi/eye/center", .field = "center", .color = 0xF472B6FFu,
               .label = "center"});
  }

  void process(ViewContext& v) override {
    const auto p1 = v.get(p1_);
    const auto p4 = v.get(p4_);
    if (!p1.good() || !p4.good()) {
      v.write(center_, !p1.good() ? (p1 ? p1.status() : Status::NotMeasured) : p4.status());
      return;
    }
    const auto model = v.models.get(eye_model_);
    if (model != decoded_model_) {
      decoded_model_ = model;
      shape_ = EyeShape{};
      const char* key = v.eye() == Eye::Left ? "left" : "right";
      if (ModelEye m; model && model->values.contains(key) && model_eye(model->values[key], m)) shape_ = m.eye.shape;
    }
    const Point center = dpi::eye_center_from_p1_p4(p1->p1, p4->p4, shape_, purkinje_of_(v.settings));
    if (!dpi::finite(center)) {  // the lens gives no P4, or P4 − P1 does not turn with the eye: no center from it
      v.write(center_, Status::NotMeasured);
      return;
    }
    xs_.clear();
    ys_.clear();
    xs_.push_back(center.x);
    ys_.push_back(center.y);
    const Past& past = v.past;
    const int stride = std::max(1, past.count() / kMedianSamples);
    for (int k = 1; k <= past.count(); k += stride) {
      const auto c = past.at(k)->get(center_, v.view);
      if (c.good()) {
        xs_.push_back(c->center.x);
        ys_.push_back(c->center.y);
      }
    }
    v.set(center_, {.center = center, .steady = {median(xs_), median(ys_)}}, Status::Good,
          std::min(p1.header->quality, p4.header->quality));
  }

 private:
  static constexpr int kMedianSamples = 200;  // the steady center's median uses at most this many of the past

  static double median(std::vector<double>& v) {
    const auto mid = v.begin() + static_cast<std::ptrdiff_t>(v.size() / 2);
    std::nth_element(v.begin(), mid, v.end());
    return *mid;
  }

  In<out::dpi::P1> p1_;
  In<out::dpi::P4> p4_;
  ModelIn eye_model_;
  Out<out::EyeCenter> center_;
  std::shared_ptr<const Model> decoded_model_;
  EyeShape shape_;  // the eye model's, or the default's
  dpi::PurkinjeOf purkinje_of_;  // the subject's lens
  std::vector<double> xs_, ys_;
};

}  // namespace

void register_dpi_stages() {
  auto& r = StageRegistry::instance();
  r.add({"glints.p1", "P1 for dual Purkinje (DPI) tracking (Ryan Ressmeyer's method).",
         [] { return std::make_unique<GlintP1Stage>(); }});
  r.add({"dpi.p4", "P4 and P4 − P1 for DPI tracking (Ryan Ressmeyer's method).",
         [] { return std::make_unique<DpiP4Stage>(); }});
  r.add({"dpi.center", "The eye's center from P1 and P4, for the slip (DPI).",
         [] { return std::make_unique<DpiCenterStage>(); }});
}

}  // namespace oi
