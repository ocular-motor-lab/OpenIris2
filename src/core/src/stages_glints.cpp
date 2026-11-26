// Glint detection (spec 10.3), slot 3: bright reflections near the pupil.
//
// 1. Search a window around where the eye model predicts the glint, else around the approximate pupil, within the same size in mm (glint_search.hpp), or
//    the whole eye region (as the settings say, or without a pupil or a scale).
// 2. Find connected regions of pixels at least as bright as the glint threshold.
// 3. Keep regions of plausible size, measure each one's center weighted by brightness above the
//    local background (sub-pixel), and its size (equivalent diameter of the bright region).
// 4. Keep the ones closest to the pupil, up to the maximum count.
//
// Labels (source, purkinje) stay unknown here: assigning them needs the illuminator geometry.
#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <vector>

#include "openiris/glint_search.hpp"
#include "openiris/pipeline.hpp"
#include "openiris/pupil.hpp"

namespace oi {

EyeParam<double> declare_glint_threshold(Settings& s) {
  ParamDesc t;
  t.path = "pipeline.glints.threshold";
  t.label = "Glint threshold";
  t.type = ParamType::Double;
  t.default_value = 230.0;
  t.min = 1;
  t.max = 255;
  t.units = "gray level";
  t.help = "Pixels at least this bright can be glints.";
  t.preview = Preview::tint_above();  // the pixels it selects
  return s.declare_per_eye_param<double>(std::move(t));
}

namespace {

/// The share of the brightest spot's light a spot needs to be the first glint (P1): P2 to P4 have far
/// less; another light's own reflection may have as little as 5 % on the rendered goggles, and stays
/// a glint, just not the first.
constexpr double kFirstLight = 0.25;

struct Blob {
  double x = 0;
  double y = 0;
  double size = 0;
  double distance = 0;
  double light = 0;  ///< How much light: the brightness above the floor, summed over the spot.
};

class GlintBlobStage : public Stage {
 public:
  [[nodiscard]] std::string name() const override { return "glints.blob"; }

  void declare(Declarations& d) override {
    d.describe("Glints (bright spots)", "The reflections of the lights on the eye",
               "Finds the bright reflections of the lights on the eye, near the pupil.",
               "Bright connected regions reaching into the search radius (mm) around where the eye model puts the reflection of "
               "the rig's light nearest the eye (else around the approximate pupil), seen whole, filtered by area, with sub-pixel "
               "centers, closest to that point first. The first, the one a pupil-to-glint vector uses, is "
               "the closest of the spots with at least a quarter of the brightest's light: the cornea's (P1), not the "
               "lens's (P2 to P4, far dimmer). The same search as DPI's glints.p1.");
    Settings& s = d.settings();
    threshold_ = declare_glint_threshold(s);
    min_area_ = Param<double>{s.declare_double(d.prefix() + "min_area", 2, 1, 1000, "px²",
                                               "Smallest bright region accepted as a glint.")};
    max_area_ = Param<double>{s.declare_double(d.prefix() + "max_area", 300, 1, 10000, "px²",
                                               "Largest bright region accepted as a glint.")};
    GroupDesc size;  // one range (UI-SPEC 13.3)
    size.path = d.prefix() + "area";
    size.kind = GroupKind::Range;
    size.label = "Glint size";
    size.help = "The smallest and largest bright regions accepted as glints.";
    size.parts = {{"min", d.prefix() + "min_area"}, {"max", d.prefix() + "max_area"}};
    s.declare_group(std::move(size));
    max_count_ = Param<int>{s.declare_int(d.prefix() + "max_count", 2, 0, kMaxGlints, "",
                                          "How many glints to keep (the first, then the closest to the pupil).")};
    search_ = declare_glint_search(s, d.prefix(), "pupil", "Glint", "oi/pupil_approx/center");
    (void)d.require<out::Image>("The eye's image.");
    approx_ = d.can_use<out::PupilApproxCenter>("Limits the search to around the pupil; the whole image otherwise.");
    head_.declare(d, "Where the eye's globe is, for where the light puts the glint and for the scale in mm (PLUGINS-SPEC 8.12 part 4).");
    glints_ = d.provide<out::Glints>("Position and size of each glint.");
    d.overlay({.kind = OverlayMark::Kind::Spot, .output = "oi/glints", .field = "glints.position", .size = "glints.size",
               .color = 0xA855F7E6u});  // violet: yellow barely showed on a bright glint (the PI)
  }

  void process(ViewContext& v) override {
    const EyeImage& image = v.image;
    const SettingsSnapshot& s = v.settings;
    GlintsMeasure out;
    const double threshold = s.get(threshold_[index(image.eye)]);
    const double min_area = s.get(min_area_);
    const double max_area = s.get(max_area_);
    const int max_count = s.get(max_count_);
    const Rect region = eye_region(image);

    // Where to look: around where the model puts the glint, else the pupil, within the search size; or the whole region. The model's prediction is a
    // first try: a head that moved since, or a typical eye before a calibration, can put it farther off than the search is wide, and P1 is the very thing
    // the slip and the eye's center are found from, so with no glint there the pupil's neighborhood is looked at too. Distances, for the order the glints come
    // in, are from the pupil (the region's center without one): the first, P1, is the nearest the pupil of the bright ones, as it has always been.
    double cx = region.x + region.width / 2.0;
    double cy = region.y + region.height / 2.0;
    Point pupil{kNaN, kNaN};
    if (const auto a = v.get(approx_); a.good()) {
      pupil = a->center;
      cx = pupil.x;
      cy = pupil.y;
    }
    const GlintSearch where = glint_search(v, globe_of_, head_, search_, pupil);
    auto window_around = [&](Point c, double radius_px) {
      const double radius = std::max(5.0, radius_px);
      const int x0 = std::max(region.x, static_cast<int>(c.x - radius));
      const int y0 = std::max(region.y, static_cast<int>(c.y - radius));
      const int x1 = std::min(region.x + region.width, static_cast<int>(c.x + radius) + 1);
      const int y1 = std::min(region.y + region.height, static_cast<int>(c.y + radius) + 1);
      return Rect{x0, y0, std::max(0, x1 - x0), std::max(0, y1 - y0)};
    };
    // A glint reaching into the circle is seen whole, whichever side of its edge its center is on (a window that ended at the circle cut a glint there and
    // gave the piece inside it, its center on the window's edge: found on the demo videos, where every frame the two finders differed by more than 3 px had the
    // glint 44 px or more from the pupil, the window's size): the window is wider than the circle by the widest glint, and a region counts when any of its
    // pixels is in the circle.
    struct Look {
      Rect window;
      bool circle = false;
      Point center{kNaN, kNaN};
      double radius = 0.0;
    };
    const double widest = 2.0 * std::sqrt(max_area / kPi) + 2.0;
    auto look_around = [&](Point c, double radius_px) {
      const double radius = std::max(5.0, radius_px);
      return Look{.window = window_around(c, radius + widest), .circle = true, .center = c, .radius = radius};
    };
    std::vector<Look> looks;
    if (where.kind == GlintSearchKind::Anywhere) {
      looks.push_back({.window = region});
    } else {
      looks.push_back(look_around(where.center, where.radius_px));
      if (where.kind == GlintSearchKind::Model) looks.push_back(look_around(pupil, where.radius_px));
    }
    if (max_count == 0) {
      out.status = Status::Good;
      write(v, out);
      return;
    }

    std::vector<Blob> blobs;
    for (const Look& look : looks) {
      const Rect& w = look.window;
      if (w.empty()) continue;
      // Connected bright regions (4-connected), by flood fill over the window.
      const auto W = static_cast<std::size_t>(w.width);
      const auto H = static_cast<std::size_t>(w.height);
      labels_.assign(W * H, 0);
      int next_label = 0;
      for (int y = 0; y < w.height; ++y) {
        for (int x = 0; x < w.width; ++x) {
          const std::size_t i = static_cast<std::size_t>(y) * W + static_cast<std::size_t>(x);
          if (labels_[i] || image.at(w.x + x, w.y + y) < threshold) continue;
          ++next_label;
          stack_.clear();
          stack_.push_back({x, y});
          labels_[i] = next_label;
          int area = 0;
          int min_x = x, max_x = x, min_y = y, max_y = y;
          double nearest2 = std::numeric_limits<double>::infinity();  // the region's nearest pixel to the circle's center
          while (!stack_.empty()) {
            const auto [px, py] = stack_.back();
            stack_.pop_back();
            ++area;
            if (look.circle) nearest2 = std::min(nearest2, (w.x + px - look.center.x) * (w.x + px - look.center.x) + (w.y + py - look.center.y) * (w.y + py - look.center.y));
            min_x = std::min(min_x, px);
            max_x = std::max(max_x, px);
            min_y = std::min(min_y, py);
            max_y = std::max(max_y, py);
            constexpr int dx[4] = {1, -1, 0, 0};
            constexpr int dy[4] = {0, 0, 1, -1};
            for (int k = 0; k < 4; ++k) {
              const int nx = px + dx[k];
              const int ny = py + dy[k];
              if (nx < 0 || ny < 0 || nx >= w.width || ny >= w.height) continue;
              const std::size_t j = static_cast<std::size_t>(ny) * W + static_cast<std::size_t>(nx);
              if (labels_[j] || image.at(w.x + nx, w.y + ny) < threshold) continue;
              labels_[j] = next_label;
              stack_.push_back({nx, ny});
            }
          }
          if (area < min_area || area > max_area) continue;
          if (look.circle && nearest2 > look.radius * look.radius) continue;  // not in the circle: not this search's

          // Sub-pixel center: brightness above a level just below the threshold, over the region
          // plus a margin. Only the glint's bright core counts: where the glint fades into its
          // surroundings, the background shows through, and a glint straddling the pupil's edge
          // (dark on one side, iris on the other) would be pulled toward the brighter side.
          const int margin = 2;
          const int bx0 = std::max(0, min_x - margin);
          const int by0 = std::max(0, min_y - margin);
          const int bx1 = std::min(w.width - 1, max_x + margin);
          const int by1 = std::min(w.height - 1, max_y + margin);
          const double floor_level = threshold - 30.0;
          double sw = 0, sx = 0, sy = 0;
          for (int yy = by0; yy <= by1; ++yy) {
            for (int xx = bx0; xx <= bx1; ++xx) {
              const double above = image.at(w.x + xx, w.y + yy) - floor_level;
              if (above <= 0) continue;
              sw += above;
              sx += above * (w.x + xx);
              sy += above * (w.y + yy);
            }
          }
          if (sw <= 0) continue;
          Blob b;
          b.x = sx / sw;
          b.y = sy / sw;
          b.size = 2.0 * std::sqrt(area / kPi);
          b.distance = std::hypot(b.x - cx, b.y - cy);
          b.light = sw;
          blobs.push_back(b);
        }
      }
      if (!blobs.empty()) break;  // found in this one: the prediction's, if the model made one
    }
    // Nearest the pupil first. But the first, what the pupil-to-glint vector and the eye's center
    // use, must be the cornea's (P1): the nearest of the spots with at least kFirstLight of the
    // brightest's light. The lens's reflections (P2 to P4) are far dimmer, and one inside the pupil
    // would be nearest; a bright spot on the lid or the sclera is farther (PLUGINS-SPEC 8.12).
    std::sort(blobs.begin(), blobs.end(), [](const Blob& a, const Blob& b) { return a.distance < b.distance; });
    double brightest = 0;
    for (const auto& b : blobs) brightest = std::max(brightest, b.light);
    const auto first =
        std::find_if(blobs.begin(), blobs.end(), [&](const Blob& b) { return b.light >= kFirstLight * brightest; });
    if (first != blobs.end()) std::rotate(blobs.begin(), first, first + 1);
    out.count = std::min(static_cast<int>(blobs.size()), max_count);
    for (int k = 0; k < out.count; ++k) {
      auto& g = out.items[static_cast<std::size_t>(k)];
      g.x = blobs[static_cast<std::size_t>(k)].x;
      g.y = blobs[static_cast<std::size_t>(k)].y;
      g.size = blobs[static_cast<std::size_t>(k)].size;
    }
    out.status = Status::Good;
    write(v, out);
  }

 private:
  void write(ViewContext& v, const GlintsMeasure& m) {
    auto& g = v.write(glints_, m.status);
    g.glints.count = std::min(m.count, static_cast<int>(g.glints.items.size()));
    for (int k = 0; k < g.glints.count; ++k) {
      const Glint& from = m.items[static_cast<std::size_t>(k)];
      auto& to = g.glints.items[static_cast<std::size_t>(k)];
      to.position = {from.x, from.y};
      to.size = from.size;
      to.source = from.source;
      to.purkinje = from.purkinje > 0 ? from.purkinje - 1 : kNoLabel;  // P1-P4 are values 0-3
    }
  }

  In<out::PupilApproxCenter> approx_;
  GlobeInputs head_;
  GlobeOf globe_of_;
  Out<out::Glints> glints_;
  EyeParam<double> threshold_;
  Param<double> min_area_;
  Param<double> max_area_;
  Param<int> max_count_;
  GlintSearchParams search_;
  // Reused between frames (one stage per eye): no allocation per frame once warmed up.
  std::vector<int> labels_;
  std::vector<std::pair<int, int>> stack_;
};

}  // namespace

void register_glint_stages() {
  StageRegistry::instance().add({"glints.blob", "Bright blobs near the pupil, sub-pixel centers.",
                                 [] { return std::make_unique<GlintBlobStage>(); }});
}

}  // namespace oi
