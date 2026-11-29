// Dual Purkinje imaging (docs/spec/DPI-SPEC.md): P4 and the DPI signal P4 − P1 (P1 is the core's glints.blob: the center of the glints' pattern)
// (dpi.p4, in the pupil the core's pupil.centroid finds) and the eye's center from them (dpi.center).
// The method is Ryan Ressmeyer's, from his OpenIrisDPI plugin for OpenIris
// (github.com/ryan-ressmeyer/OpenIrisDPI; Ressmeyer et al., J. Neurosci. Methods 2026, 110693);
// this is a new implementation written from a reading of it, with no code copied. DPI-SPEC 7 says
// what differs and why.
#include "dpi.hpp"
#include "openiris/glint_pattern.hpp"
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
#include "openiris/stats.hpp"

namespace oi {

namespace dpi {

namespace {

/// How many spots P4's search tries (setting aside those reaching outside the pupil, or too wide) before giving up: a pupil has two or three bright patches at most.
constexpr int kMaxP4Tries = 3;

/// P4's centroid is measured on the smoothed image resampled this many times finer than the pixel grid (bicubic): at 1 the grid pulls it toward the pixel centers by
/// 0.03 px (mean; 0.06 worst) on a spot like P4's, noise-free; at 4, 0.003 px (DPI-SPEC 7).
constexpr int kP4Resample = 4;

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

}  // namespace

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
  w.level = kNaN;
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
  double searched_sum = 0;  // the smoothed brightness over the searched pixels, for P4's level
  long searched_count = 0;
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
        searched_sum += sm.at(x, y);
        ++searched_count;
      } else if ((u * u) / (A * A) + (v * v) / (B * B) <= 1.0) {
        place = kInside;
      }
      w.place[index(x, y)] = place;
    }
  }
  if (!any_searched) return failed;
  // P4's level: the average brightness of the pupil pixels it is searched in, plus the setting. Worked out every frame, so it follows the pupil's brightness
  // (the light, the exposure, the gain), not a fixed gray level.
  const double level = searched_sum / static_cast<double>(searched_count) + p.threshold;
  w.level = level;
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
    if (best <= level) return failed;  // nothing (else) brighter than the level

    // Its spot: the pixels brighter than the level connected to it (8-connected), P1's left
    // out. P4 is seen through the pupil: a spot that reaches outside it at all is something else
    // (the iris at the pupil's edge, a reflection half on the iris). All of it is set aside. On
    // the smoothed image, so a set-aside spot takes its halo with it; a P4 within about the
    // smoothing of the edge joins it too, and is left out (the edge margin cuts it anyway).
    bool outside = false;
    int sx0 = bx, sx1 = bx, sy0 = by, sy1 = by;  // where the spot is
    w.stack.clear();
    w.stack.push_back(static_cast<int>(index(bx, by)));
    w.place[index(bx, by)] |= kSeen;
    for (std::size_t i = 0; i < w.stack.size(); ++i) {
      const int k = w.stack[i];
      const int x = box.x + k % box.width;
      const int y = box.y + k / box.width;
      if ((w.place[static_cast<std::size_t>(k)] & ~kSeen) == kOutside) outside = true;
      sx0 = std::min(sx0, x);
      sx1 = std::max(sx1, x);
      sy0 = std::min(sy0, y);
      sy1 = std::max(sy1, y);
      for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) {
          const int nx = x + dx, ny = y + dy;
          if (!box.contains(nx, ny)) continue;
          const std::size_t j = index(nx, ny);
          if ((w.place[j] & kSeen) || w.place[j] == kLeftOut || sm.at(nx, ny) <= level) continue;
          w.place[j] |= kSeen;
          w.stack.push_back(static_cast<int>(j));
        }
      }
    }
    if (outside) {
      for (const int k : w.stack) w.place[static_cast<std::size_t>(k)] = kLeftOut;
      continue;
    }
    // Measured on its own pixels, those of the spot inside the searched part of the pupil (not the edge margin), and the ones next to them: a P3 or a stray bright
    // pixel nearby that isn't joined to it doesn't count, so there is no window to size.
    auto in_spot = [&](int x, int y) {
      if ((w.place[index(x, y)] & ~kSeen) != kSearched) return false;
      for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) {
          if (box.contains(x + dx, y + dy) && (w.place[index(x + dx, y + dy)] & kSeen)) return true;
        }
      }
      return false;
    };
    const Rect around = clip(Rect{sx0 - 1, sy0 - 1, sx1 - sx0 + 3, sy1 - sy0 + 3}, box);
    // Its size, and whether it is wide enough to be P4 (a single hot pixel isn't), on the pixels: a resampled one is as wide as the interpolation makes it. Its position
    // on the image resampled kP4Resample times finer, so its edge is found between pixels, not at their centers, which is what pulls the centroid otherwise.
    Spot spot = measure_spot(sm, around, level, p.min_diameter, in_spot);
    if (spot.good()) {
      const Spot fine = measure_spot(sm, around, level, p.min_diameter, in_spot, kP4Resample);
      if (fine.mass > 0) {
        spot.x = fine.x;
        spot.y = fine.y;
      }
    }
    for (const int k : w.stack) w.place[static_cast<std::size_t>(k)] &= static_cast<std::uint8_t>(~kSeen);
    if (!spot.good()) return spot;
    if (p.max_diameter <= 0 || spot.major <= p.max_diameter) return spot;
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

Param<double> declare_diameter(Settings& s, const std::string& path, const char* label, double def, double max,
                              const char* help) {
  ParamDesc d;
  d.path = path;
  d.label = label;
  d.type = ParamType::Double;
  d.default_value = def;
  d.min = 0;
  d.max = max;
  d.units = "mm";
  d.help = help;
  return Param<double>{s.declare(std::move(d))};
}

constexpr const char* kCredit = "After Ryan Ressmeyer's OpenIrisDPI (DPI-SPEC).";

// ---- Extras: P4, and the DPI signal ----

class DpiP4Stage : public Stage {
 public:
  [[nodiscard]] std::string name() const override { return "dpi.p4"; }

  void declare(Declarations& d) override {
    d.describe("P4 (the lens's reflection)", "P4, the reflection on the back of the lens, and P4 − P1",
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
                           "its level of its spot (the pixels above it connected to it, no others): the level is the "
                           "average of the smoothed pupil pixels searched, worked out every frame, plus the P4 "
                           "threshold, so it follows the pupil's brightness. The spot "
                           "must lie inside the pupil: one that "
                           "reaches outside it at all is set aside and the next brightest tried. Failed when the "
                           "spot's narrowest width is below min_diameter, or without P1 (P1 could be taken for P4). "
                           "With max_diameter, a wider spot (P3) is set aside too. ") +
                   kCredit);
    Settings& s = d.settings();
    ParamDesc t;
    t.path = d.prefix() + "threshold";
    t.label = "P4 threshold";
    t.type = ParamType::Double;
    t.default_value = 20.0;
    t.min = 0;
    t.max = 255;
    t.units = "gray level";
    t.help = "How far above the average brightness of the pupil pixels P4 is searched in a pixel must be to be P4: the pixels brighter than that level, joined to the "
             "brightest, are P4, and its weights are their brightness above it. The average is worked out every frame, so the level follows the pupil's brightness (the "
             "light, the exposure, the gain). The default (20) is what the rendered DPI eyes (a pupil about 10 gray) need; real DPI images haven't been checked.";
    // Watching P4: a magnified window around it, the pixels above its level tinted (where P4 should be when none is found).
    // The pixels left out are shaded: beyond the pupil shrunk by the edge margin, and P1's disk.
    t.preview = Preview::zoom("dpi/p4", "dpi/p4_predicted", "dpi/p4", "level", 0.75)
                    .smoothed_by("pipeline.dpi.blur")
                    .leaving_out("oi/pupil/ellipse", d.prefix() + "edge_margin", "oi/glints", d.prefix() + "p1_exclusion");
    threshold_ = s.declare_per_eye_param<double>(std::move(t));
    blur_ = declare_blur(s);
    // The sizes are in mm at the eye (settings-in-mm), as the globe in view scales them: the pixels they were (0.5, 3 and 40), at the scale the
    // defaults were made at (kSizeDefaultsMmPerPx).
    min_diameter_ = declare_diameter(s, d.prefix() + "min_diameter", "Smallest P4", 0.5 * kSizeDefaultsMmPerPx, 2.5,
                                     "A spot narrower than this isn't P4 (0: any). In mm at the eye.");
    max_diameter_ = declare_diameter(
        s, d.prefix() + "max_diameter", "Largest P4", 0, 5,
        "A brighter spot wider than this isn't P4 (P3, the reflection from the front of the lens, is larger): it's "
        "set aside and the next brightest tried. 0: no limit, the brightest is P4 (Ryan's rule). In mm at the eye.");
    edge_margin_ = Param<double>{
        s.declare_double(d.prefix() + "edge_margin", 3 * kSizeDefaultsMmPerPx, 0, 2.5, "mm",
                         "P4 is searched this far inside the pupil's edge, so bright iris pixels there don't count. In mm at the eye.")};
    p1_exclusion_ = Param<double>{s.declare_double(d.prefix() + "p1_exclusion", 40 * kSizeDefaultsMmPerPx, 0, 10, "mm",
                                                   "Pixels this close to P1 are left out, so P1 and its halo aren't "
                                                   "taken for P4. In mm at the eye.")};
    // The same search as P1's and the glint stage's (PLUGINS-SPEC 8.5.3): where P1 and the pupil put it (model), around the pupil, or the whole pupil, within
    // the size in mm (what 40 px was, at the DPI camera's scale: about 1.2 mm; 1.5 here).
    search_ = declare_glint_search(s, d.prefix(), "model", "P4", "dpi/p4_predicted", 1.5);
    (void)d.require<out::Image>("The eye's image.");
    glints_ = d.require<out::Glints>("The center of the glints' pattern (P1: with one light, its one reflection's center): what to leave out, and where P4 should be; without it, no P4.");
    center_ = d.require<out::PupilCenter>("Where P4 can be: inside the pupil.");
    size_ = d.require<out::PupilSize>("The pupil's extent, when there's no ellipse.");
    ellipse_ = d.can_use<out::PupilEllipse>("The pupil's shape, when a pupil stage gives one.");
    head_.declare(d, "Where the eye's globe is, for where P4 should be (PLUGINS-SPEC 8.12 part 4).");
    p4_ = d.provide<out::dpi::P4>("Position and size (area, px²) of P4, as a glint's.");
    predicted_ = d.provide<out::dpi::P4Predicted>("Where P4 should be, from P1 and the pupil: where it's searched.");
    signal_ = d.provide<out::dpi::P4P1>("P4 minus P1.");
    d.overlay({.kind = OverlayMark::Kind::Spot, .output = "dpi/p4", .field = "position", .size = "size", .color = 0xFF5FD7FFu,
               .label = "P4"});
    d.overlay({.kind = OverlayMark::Kind::Cross, .output = "dpi/p4_predicted", .field = "position",
               .color = 0xFF5FD799u});
    // The search around it, drawn as a circle of its diameter (as P1's).
    d.overlay({.kind = OverlayMark::Kind::Spot, .output = "dpi/p4_predicted", .field = "position", .size = "search", .color = 0xFF5FD766u});
  }

  void process(ViewContext& v) override {
    const int e = index(v.eye());
    dpi::P4Params p;
    p.threshold = v.settings.get(threshold_[e]);
    p.blur = v.settings.get(blur_);

    // P1 is the center of the glints' pattern, from the core's glint step (glints.blob).
    const auto glints = v.get(glints_);
    const Point p1_center = glints.good() ? glints_center(*glints) : Point{kNaN, kNaN};
    const bool p1_found = dpi::finite(p1_center);
    const Point p1_at = p1_center;
    const auto center = v.get(center_);
    // Where P4 should be, from where the eye's globe shows (an error there moves it only about 0.16
    // times as much).
    Point predicted;
    const GlobeInView& globe = globe_of_(v, head_);
    const Purkinje& purkinje = purkinje_of_(v.settings);
    const bool predicts = p1_found && center.good() && globe.known && purkinje.valid();
    if (predicts) predicted = dpi::p4_predicted(p1_at, center->center, globe.image, globe_of_.setup().eye.shape, purkinje);
    // Where to look (the core's search, as P1's): around where P1 and the pupil put it, else around the pupil, within the size in mm turned into pixels; or the whole
    // pupil. P4 is the brightest pixel there.
    const GlintSearch where = search_near(v, globe_of_, head_, search_, center.good() ? center->center : Point{kNaN, kNaN}, predicted);
    const bool anywhere = where.kind == GlintSearchKind::Anywhere;
    p.search_radius = anywhere ? 0.0 : where.radius_px;
    // The sizes are in mm at the eye: in this view's pixels by the globe's scale. With none, no size is a limit.
    p.min_diameter = std::max(0.0, px_at_eye(v.settings.get(min_diameter_), where.mm_per_px));
    p.max_diameter = std::max(0.0, px_at_eye(v.settings.get(max_diameter_), where.mm_per_px));
    p.edge_margin = std::max(0.0, px_at_eye(v.settings.get(edge_margin_), where.mm_per_px));
    p.p1_exclusion = std::max(0.0, px_at_eye(v.settings.get(p1_exclusion_), where.mm_per_px));
    if (predicts) {
      v.set(predicted_, {.position = predicted, .search = anywhere ? kNaN : 2.0 * where.radius_px}, Status::Good);
    } else {
      v.write(predicted_, Status::NotMeasured);
    }
    dpi::Spot spot;
    double level = kNaN;  // P4's level, once worked out: given also when no P4 is found, for the Eyes tab's zoom
    if (!center.good()) {
      spot.status = center.status() == Status::NotMeasured ? Status::NoPupil : center.status();
    } else if (!p1_found) {
      spot.status = Status::Failed;  // Ryan's rule: P1 not found could be taken for P4
    } else {
      Ellipse pupil;
      if (const auto el = v.get(ellipse_); el.good()) {
        pupil = el->ellipse;
      } else {
        const auto size = v.get(size_);
        pupil.center = center->center;
        pupil.major = pupil.minor = size.good() ? equivalent_diameter(size->area) : kNaN;
        pupil.angle = 0;
      }
      spot = dpi::find_p4(v.image, pupil, p1_at, p, work_, anywhere ? Point{kNaN, kNaN} : where.center);
      level = work_.level;
    }
    if (!spot.good()) {
      v.set(p4_, {.position = {kNaN, kNaN}, .size = kNaN, .level = level}, spot.status);
      v.write(signal_, p1_found ? spot.status : (glints.status() == Status::Good || glints.status() == Status::NotMeasured ? Status::Failed : glints.status()));
      return;
    }
    v.set(p4_, {.position = {spot.x, spot.y}, .size = spot.area, .level = level}, Status::Good);  // the area, px²: as a glint's
    v.set(signal_, {.p4_p1 = {spot.x - p1_at.x, spot.y - p1_at.y}}, Status::Good);
  }

 private:
  EyeParam<double> threshold_;
  Param<int> blur_;
  Param<double> min_diameter_;
  Param<double> max_diameter_;
  Param<double> edge_margin_;
  Param<double> p1_exclusion_;
  GlintSearchParams search_;
  In<out::Glints> glints_;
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
        window, 2.0, 0.0, 30.0, "s",
        "How far back the steady center looks: the median of the centers over this long. Longer is steadier while "
        "the eye looks around, and follows a slip later. 0: this frame's center. Read when tracking starts.", Live::Idle);
    glints_ = d.require<out::Glints>("The center of the glints' pattern: P1.");
    p4_ = d.require<out::dpi::P4>("P4.");
    eye_model_ = d.can_use<out::ModelEye>("The eye's shape: its cornea, and P4 − P1's sphere in proportion to its size.");
    d.reads_past_setting(window, "This eye's centers over the window, for the steady one.");
    center_ = d.provide<out::EyeCenter>("The eye's center of rotation in the image, px, this frame's and steady.");
    d.overlay({.kind = OverlayMark::Kind::Cross, .output = "oi/eye/center", .field = "center", .color = 0xF472B6FFu,
               .label = "center"});
  }

  void process(ViewContext& v) override {
    const auto glints = v.get(glints_);
    const auto p4 = v.get(p4_);
    const Point p1_at = glints.good() ? glints_center(*glints) : Point{kNaN, kNaN};
    const bool p1_found = dpi::finite(p1_at);
    if (!p1_found || !p4.good()) {
      v.write(center_, !p1_found ? (glints && !glints.good() ? glints.status() : Status::NotMeasured) : p4.status());
      return;
    }
    const auto model = v.models.get(eye_model_);
    if (model != decoded_model_) {
      decoded_model_ = model;
      shape_ = EyeShape{};
      const char* key = to_string(v.eye());
      if (ModelEye m; model && model->values.contains(key) && model_eye(model->values[key], m)) shape_ = m.eye.shape;
    }
    const Point center = dpi::eye_center_from_p1_p4(p1_at, p4->position, shape_, purkinje_of_(v.settings));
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
    v.set(center_, {.center = center, .steady = {median_in_place(xs_), median_in_place(ys_)}}, Status::Good);
  }

 private:
  static constexpr int kMedianSamples = 200;  // the steady center's median uses at most this many of the past

  In<out::Glints> glints_;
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
  r.add({"dpi.p4", "P4 and P4 − P1 for DPI tracking (Ryan Ressmeyer's method).",
         [] { return std::make_unique<DpiP4Stage>(); }});
  r.add({"dpi.center", "The eye's center from P1 and P4, for the slip (DPI).",
         [] { return std::make_unique<DpiCenterStage>(); }});
}

}  // namespace oi
