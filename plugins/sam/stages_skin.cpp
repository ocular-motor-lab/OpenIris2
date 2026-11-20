// head.skin: how the head moved in the image, from the skin around each eye, for close-ups of the
// eyes where no face is found (gaze.iris then takes the head's movement out of the iris's).
//
// Per view: the first frame (after tracking starts or a seek) gives the reference, the view's
// region without the ellipse in its middle, where the eye's opening is (the eye moves there; the
// lids, the brow and the cheek around it move with the head). Each later frame, the similarity
// (shift, roll, scale) that carries that skin onto the frame (sam::SkinPatch, in skin.cpp), from
// the last frame's.
#include <cmath>
#include <string>

#include "openiris/outputs.hpp"
#include "openiris/pipeline.hpp"
#include "sam.hpp"
#include "sam/outputs.hpp"  // the plugin's own outputs (PLUGINS-SPEC 18.10)
#include "sam_plugin.hpp"

namespace oi {

class HeadSkinStage : public Stage {
 public:
  [[nodiscard]] std::string name() const override { return "head.skin"; }

  void declare(Declarations& d) override {
    d.describe("Head, from the skin around the eye", "Head movement from the skin around each eye (close-ups)",
               "How the head moved in the image (or the camera), from the skin around each eye: for close-ups of the "
               "eyes, where there's no face to say where the head is. The eye's region without its middle, where the "
               "eye's opening is, is followed from the first frame on; gaze from the iris (gaze.iris) then takes the "
               "head's movement out of the eye's. Set each eye's region around the eye, the eye in its middle, with "
               "some skin around it.",
               "Per view, the reference is the first frame after tracking starts or a seek: the view's region (a "
               "rectangle set for the camera, or a face stage's corners' bounding box) without the ellipse centered "
               "in it, opening_width of its width across and opening_height of its height. Each frame, the "
               "similarity carrying it onto the frame: Lucas-Kanade, inverse compositional (Baker and Matthews "
               "2004), at four scales (OpenCV's pyrDown, each smoothed by a Gaussian of one pixel), the image's gain "
               "and offset fitted at each step, Tukey's weights at 4.685 robust standard deviations; started from "
               "the last frame where it was found, and, when that fails or matches below 0.8, also from the best "
               "of the shifts by up to 64 pixels at the coarsest scale (the better match wins). A region set for "
               "the camera that changes takes a new reference. Gives where the region's center went, the "
               "roll and the scale (sam/skin), with the correlation of the aligned pixels as the quality.");
    Settings& s = d.settings();
    const std::string& p = d.prefix();
    opening_w_ = Param<double>{s.declare_double(p + "opening_width", 0.8, 0.0, 1.0, "of the region",
                                                "How wide the eye's opening is, left out of the skin followed: a "
                                                "fraction of the region's width (0: nothing left out).")};
    opening_h_ = Param<double>{s.declare_double(p + "opening_height", 0.56, 0.0, 1.0, "of the region",
                                                "How tall the eye's opening is, left out of the skin followed: a "
                                                "fraction of the region's height.")};
    GroupDesc opening;  // one size (UI-SPEC 13.3)
    opening.path = p + "opening";
    opening.kind = GroupKind::Size;
    opening.label = "Eye opening";
    opening.help = "How big the eye's opening is, left out of the skin followed: fractions of the region's width and height.";
    opening.parts = {{"width", p + "opening_width"}, {"height", p + "opening_height"}};
    s.declare_group(std::move(opening));
    min_match_ = Param<double>{s.declare_double(p + "min_match", 0.5, 0.0, 1.0, "",
                                                "How alike the skin must be to the first frame's, once aligned (the "
                                                "correlation of their pixels), to count as found.")};
    (void)d.require<out::Image>("The eye's image: its region (a rectangle, or the four corners a face stage gives) and the "
                    "frame around it.");
    skin_ = d.provide<out::sam::Skin>("Where the skin around the eye went since the first frame: shift, roll, scale.");
  }

  void reset() override { patch_ = sam::SkinPatch{}; }

  void process(ViewContext& v) override {
    const EyeImage& image = v.image;
    if (!image.frame || image.region.empty()) {
      v.write(skin_, Status::NotMeasured);
      return;
    }
    const Frame& f = *image.frame;
    const Rect& roi = f.info().roi;
    const Rect& g = image.region;
    // A rectangle set for the camera that changed: the skin to follow is another.
    const bool moved = !image.corners.set && (g.x != region_.x || g.y != region_.y || g.width != region_.width ||
                                              g.height != region_.height);
    if (!patch_.ready() || moved) {
      // The frame's pixels start at its ROI.
      const double x0 = g.x - roi.x, y0 = g.y - roi.y;
      const sam::Box box{x0, y0, x0 + g.width - 1, y0 + g.height - 1};
      region_ = g;
      if (!patch_.set(f.data(), f.width(), f.height(), f.stride(), box, v.settings.get(opening_w_),
                      v.settings.get(opening_h_))) {
        v.write(skin_, Status::Failed);
        return;
      }
      last_ = {};
    }
    sam::Similarity s = last_;
    double match = 0.0;
    if (!patch_.find(f.data(), f.width(), f.height(), f.stride(), s, match) || match < v.settings.get(min_match_)) {
      v.write(skin_, Status::Failed, match);
      return;
    }
    last_ = s;
    const sam::Pt c = patch_.center();
    v.set(skin_,
          {.center = {c.x + s.tx + roi.x, c.y + s.ty + roi.y},
           .roll = s.roll() * 180.0 / 3.14159265358979323846,
           .scale = s.scale()},
          Status::Good, match);
  }

 private:
  Param<double> opening_w_, opening_h_, min_match_;
  Out<out::sam::Skin> skin_;
  sam::SkinPatch patch_;
  sam::Similarity last_;
  Rect region_;
};

void register_skin_stage() {
  StageRegistry::instance().add({"head.skin",
                                 "How the head moved in the image, from the skin around each eye: for close-ups of "
                                 "the eyes, with no face.",
                                 [] { return std::make_unique<HeadSkinStage>(); }});
}

}  // namespace oi
