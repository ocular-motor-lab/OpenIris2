// Glint detection (spec 10.3), slot 3: the bright reflections of the lights near the pupil; DPI's P1 too (the PI, 2026-11-25: one detector).
//
// 1. Where to look (glint_search.hpp): round where the eye model predicts the glint of each of the rig's lights that reaches this eye (lights_reaching: the eye is
//    within the light's beam; a light that doesn't is not looked for), else round the approximate pupil, within the same size in mm, or the whole eye region (as the
//    settings say, or without a pupil or a scale).
// 2. The bright regions there (glint_find.hpp, Ryan Ressmeyer's P1 method): the smoothed image's bright blocks, grouped a lash apart, those reaching into the
//    search no wider than the widest glint.
// 3. Which are the glints: with the prediction for several lights, the lights' glints together (glint_pattern.hpp): the arrangement laid on the regions, one shift
//    for the whole pattern, each region that fits put in its light's slot (slot k is light k). Otherwise the first glint by `pick`: the
//    nearest where the search is centered (of those with a quarter of the most light), the largest, or all of them (the centroid, Ryan's rule).
// 4. Each glint measured on its own region's pixels (centroid and second moments), its size the area of the second moments' ellipse in px² of the frame; then,
//    where no light is known, the other bright regions, nearest the pupil first, up to the lights that reach the eye (else `max_count`): what the masks of torsion
//    and the lids read.
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>
#include <span>
#include <vector>

#include "openiris/glint_find.hpp"
#include "openiris/glint_pattern.hpp"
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
  s.mark(t.path, Mark::Stable);  // promised (#62, docs/interfaces.md): its name, type and units only grow
  return s.declare_per_eye_param<double>(std::move(t));
}

namespace {

bool known(const Point& p) { return std::isfinite(p.x) && std::isfinite(p.y); }

class GlintBlobStage : public Stage {
 public:
  [[nodiscard]] std::string name() const override { return "glints.blob"; }

  void declare(Declarations& d) override {
    d.describe("Glints (P1, the cornea's reflection)", "The reflections of the lights on the eye, P1 for DPI",
               "Finds the bright reflections of the lights on the eye, near the pupil: the corneal reflections (P1), for the pupil-to-glint vector, the slip, and DPI.",
               "Ryan Ressmeyer's P1 method (OpenIrisDPI), for every glint: the image smoothed, its bright blocks grouped into regions a lash apart, those reaching "
               "into the search radius (mm) around where the eye model puts the reflection of each of the rig's lights (else around the approximate pupil) and no wider "
               "than the widest glint (the lid's skin and the sclera are wider) kept, each glint measured on its own region's pixels by centroid and second moments. "
               "With the model's prediction (search = model) the lights' glints are found together: the model's arrangement of the lights that reach the eye (the eye is within "
               "their beam) is laid on the regions, the whole pattern shifted as far as the eye or the head is from where the model has it (a head that moved since moves "
               "every glint the same); each region that fits is the glint of its light, in the slot of its light's number, and a light with none has no glint. A light that "
               "does not reach the eye is not looked for and has no column. Where the model can't place the lights, or none of them is found, the bright regions follow by "
               "nearness to the pupil, one for each light that reaches the eye. "
               "Otherwise the first glint is chosen by pick: the nearest where the search is centered (the model's prediction, or the pupil) of the regions with a quarter "
               "of the most light there, the largest, or all of them (their centroid, as Ryan's plugin does). The pattern's center, for a step that wants one point, "
               "is the mean of the labeled glints, else the first (with one light, its one reflection's center).");
    Settings& s = d.settings();
    threshold_ = declare_glint_threshold(s);
    blur_ = Param<int>{s.declare_int(d.prefix() + "blur", 0, 0, kMaxBlur, "px",
                                     "Smoothing before the threshold: the radius of a binomial kernel (about a Gaussian of σ = √(radius / 2) px). 0: none (a small glint is a few pixels; smoothing "
                                     "takes its peak below the threshold). Ryan's plugin smooths by 2, as DPI's real rig does.")};
    std::tie(min_diameter_, max_diameter_) = declare_glint_size(s, d.prefix());
    max_count_ = Param<int>{s.declare_int(d.prefix() + "max_count", 2, 0, kMaxLights, "",
                                          "How many glints to keep when no light is known (the first, then the closest to the pupil): with search = model and lights "
                                          "in the rig that reach the eye, the glints are those lights', however many, and this does not apply. 1: P1 alone, as DPI "
                                          "needs it. 0: none.")};
    pick_ = Param<std::string>{s.declare_choice(
        d.prefix() + "pick", "nearest", {"nearest", "largest", "all"},
        "Which of the bright regions in the search is the first glint (when the lights' glints are not found together by the model's arrangement). nearest: the one "
        "nearest where the search is centered (the model's prediction, or the pupil) of those with a quarter of the most light there. largest: the one with the most "
        "light above the glint threshold, so another bright reflection (a saturated P4, a second light, a lit fleck of skin) can't pull it off P1. all: the centroid of "
        "all of them, as Ryan's plugin does.")};
    search_ = declare_glint_search(s, d.prefix(), "pupil", "Glint", kGlintSearchCenter);
    (void)d.require<out::Image>("The eye's image.");
    approx_ = d.can_use<out::PupilApproxCenter>("Limits the search to around the pupil; the whole image otherwise.");
    head_.declare(d, "Where the eye's globe is, for where the lights put the glints and for the scale in mm (PLUGINS-SPEC 8.12 part 4).");
    glints_ = d.provide<out::Glints>("Position and area of each glint: with the model's arrangement (search = model), slot k is light k, for the lights that reach the eye (NaN when its glint isn't found); else the bright spots nearest the pupil first.");
    // Each glint a ring its size; the ones the model's arrangement fits, and the first, labeled P1 (the others are bright spots the masks read).
    d.overlay({.kind = OverlayMark::Kind::Spot, .output = "oi/glints", .field = "glints.position", .size = "glints.size",
               .color = 0xA855F7E6u, .missing = "No glint"});  // violet: yellow barely showed on a bright glint (the PI)
    // Where the eye model puts each light's glint, and the search round it: the marks P4 draws for where it should be and its search (dpi.p4), the same alphas, from no
    // output (the interface works them out, as it does the eye model's).
    d.overlay({.kind = OverlayMark::Kind::Lights, .output = "oi/glints", .field = "glints.position", .color = 0xA855F799u, .model = "oi/model/eye",
               .radius = d.prefix() + "search_radius", .mode = d.prefix() + "search"});
  }

  void process(ViewContext& v) override {
    const EyeImage& image = v.image;
    const SettingsSnapshot& s = v.settings;
    const int e = index(image.eye);
    GlintsMeasure out;
    GlintFindParams p;
    p.threshold = s.get(threshold_[e]);
    p.blur = s.get(blur_);
    const int max_count = s.get(max_count_);
    const std::string& pick = s.get(pick_);
    // The lights that reach this eye: where the model's arrangement is laid, and the glints' slots (slot k is light k). With none, or when the model is not the search,
    // no light is known: the bright spots by nearness fill the slots from the first, up to max_count.
    const std::span<const int> reaching = reaching_(s.rig_ptr(), e);
    const bool lights_known = s.get(search_.mode) == "model" && !reaching.empty();
    if (max_count == 0) {
      out.status = Status::Good;
      write(v, out);
      return;
    }

    Point pupil{kNaN, kNaN};
    if (const auto a = v.get(approx_); a.good()) pupil = a->center;
    // Where to look: around where the model puts each light's glint, else the pupil, within the search size; or the whole region. The model's prediction is a first
    // try: a head that moved since, or a typical eye before a calibration, can put it farther off than the search is wide, and P1 is the very thing the slip and the
    // eye's center are found from, so with no glint there the pupil's neighborhood is looked at too.
    const GlintSearch where = glint_search(v, globe_of_, head_, search_, pupil, reaching);
    // The glint's size range is in mm at the eye, as the globe in view scales it: in pixels of this view's image. With no scale there is no limit.
    p.min_diameter = std::max(0.0, px_at_eye(s.get(min_diameter_[e]), where.mm_per_px));
    p.max_diameter = px_at_eye(s.get(max_diameter_[e]), where.mm_per_px);
    if (!(p.max_diameter > 0)) p.max_diameter = std::hypot(image.frame->width(), image.frame->height());  // no limit: the frame's diagonal
    std::array<Point, kMaxLights> circles{};
    int n_circles = 0;
    bool by_pattern = false;
    if (where.kind == GlintSearchKind::Model && where.lights > 0) {
      for (int k = 0; k < where.lights; ++k) {
        if (known(where.pattern[static_cast<std::size_t>(k)])) circles[static_cast<std::size_t>(n_circles++)] = where.pattern[static_cast<std::size_t>(k)];
      }
      by_pattern = n_circles > 0;
    } else if (where.kind != GlintSearchKind::Anywhere) {
      circles[0] = where.center;
      n_circles = 1;
    }
    const std::span<const Point> look(circles.data(), static_cast<std::size_t>(n_circles));
    std::vector<GlintRegion> regions = finder_.find(image, look, where.radius_px, p);
    bool from_pattern = by_pattern;
    if (regions.empty() && where.kind == GlintSearchKind::Model && known(pupil)) {
      const Point around[1] = {pupil};
      regions = finder_.find(image, around, where.radius_px, p);
      from_pattern = false;
    }
    if (regions.empty()) {
      out.status = Status::Good;
      write(v, out);
      return;
    }
    // Measured as it comes: each glint's position in the smoothed image's own pixels (the frame's), in slot `slot` (a light's number when the lights are known;
    // slots before it that no glint was put in stay NaN: they aren't packed).
    auto add = [&](const GlintSpot& spot, int slot) {
      if (!spot.good() || slot >= kMaxLights) return false;
      Glint& g = out.items[static_cast<std::size_t>(slot)];
      g.x = spot.x;
      g.y = spot.y;
      g.size = spot.area;  // px² of the frame: the image measured is the frame's own pixels
      out.count = std::max(out.count, slot + 1);
      return true;
    };
    std::vector<bool> used(regions.size(), false);
    auto measure_region = [&](std::size_t i) {
      const int label[1] = {regions[i].label};
      return finder_.measure(label, p);
    };
    // The lights' glints together, when the model placed several and the regions came from round those places: the arrangement laid on the bright regions.
    int placed = 0, only_light = 0;  // the lights the model has a place for, and which one when there is just one
    for (int k = 0; k < where.lights; ++k) {
      if (!known(where.pattern[static_cast<std::size_t>(k)])) continue;
      ++placed;
      only_light = k;
    }
    bool labeled = false;
    if (from_pattern && placed >= 2) {
      std::vector<PatternSpot> spots;
      spots.reserve(regions.size());
      for (const GlintRegion& r : regions) spots.push_back({.at = r.at, .light = r.light, .size = r.size_px});
      const PatternMatch match = match_pattern(std::span<const Point>(where.pattern.data(), static_cast<std::size_t>(where.lights)), spots, std::max(5.0, where.radius_px));
      if (match.matched > 0) {
        for (int k = 0; k < where.lights; ++k) {
          const int j = match.spot_of_light[static_cast<std::size_t>(k)];
          if (j < 0) continue;
          if (add(measure_region(static_cast<std::size_t>(j)), k)) {  // slot k is light k
            used[static_cast<std::size_t>(j)] = true;
            labeled = true;
          }
        }
      }
    }
    if (labeled) {  // the lights' glints, and only them: a bright spot that fits no light isn't a glint
      out.status = Status::Good;
      write(v, out);
      return;
    }
    // The slots the bright spots by nearness fill, in order: the lights that reach the eye when they are known (the frame's model could not tell them apart: the
    // glints stand in their columns, claiming no light), else the first max_count.
    const int room = lights_known ? static_cast<int>(reaching.size()) : std::min(kMaxLights, max_count);
    auto slot_at = [&](int i) { return lights_known ? reaching[static_cast<std::size_t>(i)] : i; };
    // One light the model places: its glint is that light's, whichever of the rig's. No light known, or none of the arrangement's matched: the first glint is
    // the nearest bright spot, in the first slot, and claims no light.
    const int first_slot = from_pattern && placed == 1 ? only_light : slot_at(0);
    int first = -1;  // the region of the first glint
    int filled = 0;  // the slots of the order filled so far
    {
      // The first glint, by pick: the region nearest where the search is centered of those with a quarter of the most light there (the largest when nothing says
      // where), the one with the most light, or every region's centroid as one glint.
      const Point center = where.kind == GlintSearchKind::Anywhere ? Point{kNaN, kNaN} : where.center;
      first = choose_glint(regions, center, pick == "largest" ? GlintPick::Largest : GlintPick::Nearest);
      if (pick == "all") {
        std::vector<int> labels;
        for (const GlintRegion& r : regions) labels.push_back(r.label);
        if (add(finder_.measure(labels, p), first_slot)) filled = 1;
        std::fill(used.begin(), used.end(), true);
      } else if (first >= 0 && add(measure_region(static_cast<std::size_t>(first)), first_slot)) {  // the first glint
        used[static_cast<std::size_t>(first)] = true;
        filled = 1;
      }
    }
    // The other bright regions after it, no light known: nearest the pupil first (the region's center without one), as many as there is room for.
    if (from_pattern && placed == 1) {  // the one light's glint is all there is
      out.status = Status::Good;
      write(v, out);
      return;
    }
    const Point from = known(pupil) ? pupil : Point{kNaN, kNaN};
    std::vector<std::size_t> others;
    for (std::size_t i = 0; i < regions.size(); ++i) {
      if (!used[i]) others.push_back(i);
    }
    std::sort(others.begin(), others.end(), [&](std::size_t a, std::size_t b) {
      const auto off = [&](std::size_t i) { return known(from) ? std::hypot(regions[i].at.x - from.x, regions[i].at.y - from.y) : -regions[i].light; };
      return off(a) < off(b);
    });
    for (const std::size_t i : others) {
      if (filled >= room) break;
      if (add(measure_region(i), slot_at(filled))) ++filled;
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
    }
  }

  /// The glints' size range (UI-SPEC 13.3), per eye: the narrowest and widest a bright spot can be to be a glint. Its previews draw both round the first glint.
  static std::pair<EyeParam<double>, EyeParam<double>> declare_glint_size(Settings& s, const std::string& prefix) {
    using Size = Preview::Size;
    auto part = [&](const char* name, const char* label, double def, double min, double max, const char* help, Preview preview) {
      ParamDesc d;
      d.path = prefix + name;
      d.label = label;
      d.type = ParamType::Double;
      d.default_value = def;
      d.min = min;
      d.max = max;
      d.units = "mm";
      d.help = help;
      d.preview = std::move(preview);
      return s.declare_per_eye_param<double>(std::move(d));
    };
    // In mm at the eye (settings-in-mm): the sizes the pixels were, 1.5 and 40 px, at the scale the defaults were made at (kSizeDefaultsMmPerPx).
    auto smallest = part("min_diameter", "Smallest glint", 1.5 * kSizeDefaultsMmPerPx, 0, 5, "A bright spot narrower than this isn't a glint (0: any): its narrowest width, not its area (the recorded size is the area, in px² of the frame). In mm at the eye, as the globe in view scales them (the head's pose, the calibration's and the slip's).",
                         Preview::range({{}, Size::Diameter}, {"max_diameter", Size::Diameter}, "oi/glints"));
    auto largest = part("max_diameter", "Largest glint", 40 * kSizeDefaultsMmPerPx, 0.05, 5,
                        "A bright region or spot wider than this isn't a glint: the lid's skin or the sclera, lit by the light. Its widest width, not its area. Regions a lash apart count as one. In mm at the eye, as the globe in view scales them.",
                        Preview::range({"min_diameter", Size::Diameter}, {{}, Size::Diameter}, "oi/glints"));
    GroupDesc size;  // one range, drawn as one slider with two handles
    size.path = prefix + "size";
    size.kind = GroupKind::Range;
    size.label = "Glint size";
    size.help = "The narrowest and widest a bright spot can be to be a glint.";
    size.parts = {{"min", prefix + "min_diameter"}, {"max", prefix + "max_diameter"}};
    s.declare_group(std::move(size));
    return {smallest, largest};
  }

  In<out::PupilApproxCenter> approx_;
  GlobeInputs head_;
  GlobeOf globe_of_;
  Out<out::Glints> glints_;
  EyeParam<double> threshold_, min_diameter_, max_diameter_;
  Param<int> blur_, max_count_;
  Param<std::string> pick_;
  GlintSearchParams search_;
  LightsReaching reaching_;  // the rig's lights that reach this eye: worked out again only when the rig changes
  GlintFinder finder_;  // reused between frames (one stage per eye): no allocation per frame once warmed up
};

}  // namespace

void register_glint_stages() {
  StageRegistry::instance().add({"glints.blob", "The glints: the bright reflections of the lights on the eye (P1), found with Ryan Ressmeyer's method.",
                                 [] { return std::make_unique<GlintBlobStage>(); }});
}

}  // namespace oi
