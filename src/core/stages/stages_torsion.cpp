// Torsion (PLUGINS-SPEC 8.5, 8.5.1): the eye's rotation about its line of sight, from the iris
// pattern.
//
// "oi.torsion.iris" (per view) samples the iris on rings around the pupil, every degree of angle, on
// the iris plane in the eye's own frame through the eye model (so the eye's rotation and the
// camera's oblique view are undone): without an eye model there's no torsion. It masks
// glints, lashes and lids, keeps only each ring's fine structure, in units of its own spread and
// clipped, and compares it with the reference pattern by normalized cross-correlation: the whole
// iris for the peak, then in wedges, whose own shifts give the torsion with the distortion around
// the iris fitted out. The method grew from OpenIris's (Otero-Millan et al., 2015), written fresh
// from its description in the spec.
//
// It gives the pattern it sampled as an image (oi/torsion/iris_pattern, PLUGINS-SPEC 3.2): the
// numbers it compares, written once into the room the view keeps for it. In debug mode it draws the
// iris as it reads it (debug images, PLUGINS-SPEC 10), only while someone looks.
//
// Its reference (oi/torsion/reference) is the 3D eye model's calibration's: each of its
// procedures keeps a frame (the iris, the pupil, the glints) and the pattern read on it through the
// eye model it fits; this step reads the frame again when the eye model in effect is another.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <limits>
#include <vector>

#include "openiris/calibration.hpp"
#include "openiris/clock.hpp"
#include "openiris/eye_model.hpp"
#include "openiris/glint_pattern.hpp"
#include "openiris/globe.hpp"
#include "openiris/euler.hpp"
#include "openiris/iris_pattern.hpp"
#include "openiris/pipeline.hpp"
#include "openiris/sample_codec.hpp"

namespace oi {

namespace {

constexpr double kGlintMargin = 2;   // px around each glint masked, beyond its radius (its halo)




class TorsionIrisStage : public Stage {
 public:
  void declare(Declarations& d) override {
    d.describe("Torsion (iris pattern)", "Eye rotation about the line of sight, from the iris",
               "How much each eye rotates about its line of sight, beyond what Listing's law gives, from the pattern "
               "of the iris read through the 3D eye model (the iris's distortion undone, good far from the camera's "
               "axis). Needs the 3D eye model and its reference, which its procedures set (Calibrate tab): its zero is "
               "the frame they took, kept current when the eye model changes. In the camera's frame (raw torsion); "
               "the 3D eye model's calibration gives the eye's torsion in the head.",
               "PLUGINS-SPEC 8.5.1. The iris sampled on rings around the pupil, on its tissue (from 15 % to 70 % of the "
               "way from the pupil's edge, oi/pupil/ellipse's longest half-axis, to the iris's root, Daugman's sheet; "
               "each ring the mean of circles across its band) every step degrees: on the real iris's plane in the "
               "eye's own frame (mm), seen through the cornea, the eye turned as Listing's law says for its pupil's "
               "axis (kappa a turn fixed in it), through the camera's lens as oi/eye/model has the eye in 3D (PLUGINS-SPEC 8.5.3: the pupil's axis "
               "where the camera's ray meets its sphere; the iris as wide as the model was made with, its iris_mm, "
               "PLUGINS-SPEC 8.13; the camera where the head and the slip have moved it since the calibration, GlobeOf; "
               "the frame the camera's, the head's as it stood against the camera at the calibration: the eye's torsion "
               "about its line of sight from Listing's law there, which oi.gaze.eye_model turns into the head's). Without "
               "the eye model, not measured. Glints, lashes and each ring's outliers (lids) masked; each ring minus its moving average over 30 degrees, in units of its spread, clipped at 1.5. "
               "The shift within max_torsion that best matches the reference by normalized cross-correlation over "
               "the whole iris; then each of 12 wedges' own shift near it, and a robust fit of the torsion plus a "
               "distortion once and twice around the iris (the pupil off the iris's center, the oblique view, the "
               "cornea). Quality: the whole iris's peak correlation. Positive clockwise as the subject sees (the top of "
               "the eye toward the subject's right shoulder), as oi/torsion/angle is defined. The reference (oi/torsion/reference) is the 3D eye model's "
               "calibration's: a frame (the iris, the pupil, the glints) and its pattern read through the eye model "
               "fitted with it; the pattern is used while that eye model is in effect at this step's rings and step, "
               "else the frame is read again, once, through the eye model in effect.");
    Settings& s = d.settings();
    const std::string& p = d.prefix();
    rings_ = Param<int>{s.declare_int(p + "rings", 8, 2, 32, "",
                                      "Rings of the iris sampled, from the pupil's edge to the limbus.", Live::Idle)};
    step_ = Param<double>{s.declare_double(p + "step", 1.0, 0.25, 5, "deg",
                                           "Angle between samples around each ring.", Live::Idle)};
    max_ = Param<double>{s.declare_double(
        p + "max_torsion", 25, 1, 45, "deg",
        "The largest torsion looked for, either way: the camera's, so the eye's plus how far the head has rolled before "
        "a camera on the world, or goggles have slipped. Wider costs more, and lets a poor frame match farther off.")};
    min_quality_ = Param<double>{s.declare_double(p + "min_quality", 0.3, 0, 1, "",
                                                  "The least correlation with the reference that counts as measured.")};
    // Promised (D546): its ID, the stable outputs it gives, and that it will never require more than it does here.
    d.mark(Mark::Stable);
    (void)d.require<out::ImageEye>("The eye's image: the iris pattern.");
    pupil_ = d.require<out::PupilCenter>("The center the iris is unwrapped around.");
    edge_ = d.can_use<out::PupilEllipse>(
        "The pupil's edge, where the iris's tissue starts: its longest axis, which the oblique view doesn't shorten; "
        "without it, no torsion.");
    glints_ = d.can_use<out::Glints>("The reflections on the iris, and their halos, left out.");
    // The eye model where the globe is now (PLUGINS-SPEC 8.12 part 4).
    head_.declare(d, "The iris read on the eye, its distortion by the eye's rotation and the camera undone; without "
                     "it, no torsion.");
    reference_model_ = d.can_use<out::TorsionReference>(
        "The iris at zero torsion (the 3D eye model's calibration's: a frame and its pattern); without one, torsion "
        "isn't measured.");
    torsion_ = d.provide<out::TorsionAngle>("Torsion relative to the reference, clockwise as the subject sees.");
    rings_out_ = d.provide<out::TorsionRings>("The ring of iris it read and the wedges the torsion was fitted from, with their weights: on the frames where the torsion is measured.");
    pattern_out_ = d.provide<out::TorsionIrisPattern>("This frame's iris pattern, as compared: what a reference is made of.");
    // Nothing drawn on the eye (PLUGINS-SPEC 10): the eye model's grids on the sclera and the cornea
    // turn with the torsion (the PI, 2026-11-21: "the red torsion line can go. The cornea and sclera
    // already shows the torsion quite well"); the Monitor has the number. The ring of iris it reads
    // (inner, outer) and its wedges with their weights are an output of their own (oi/torsion/rings,
    // D548: this method's, where oi/torsion/angle is any method's), for debug images.
    // Debug images (PLUGINS-SPEC 10): the iris as it reads it, made only while debug mode is on and
    // one is open in the Debug tab (the PI, 2026-11-21: "a debug image to see the undistorted iris").
    constexpr const char* kAcross =
        "Across, the angle around the pupil, from its left (0°) toward its up (90°), its right (180°) and its down "
        "(270°); down, the rings from the pupil's side to the iris's root. On the real iris's plane, the cornea's "
        "bending and the eye's rotation undone (the 3D eye model), in its true proportions at the middle of the band.";
    gray_image_ = d.debug_image({.id = "gray",
                                 .title = "The iris now, gray",
                                 .help = std::string("The iris unwrapped as torsion reads it on this frame: each ring's gray "
                                                     "levels, before filtering, from the darkest to the brightest; not "
                                                     "seen (lids, lashes, glints, beyond the image) in color. ") + kAcross,
                                 .black = 0.0f,
                                 .white = 255.0f,
                                 .stretch = true});
    pattern_image_ = d.debug_image({.id = "pattern",
                                    .title = "The iris now, as compared",
                                    .help = std::string("The same, as the correlation compares it: each ring minus its "
                                                        "moving average over 30°, in units of its spread, clipped (black "
                                                        "and white); a ring's outliers left out. ") + kAcross,
                                    .black = -IrisPattern::kClip,
                                    .white = IrisPattern::kClip});
    reference_image_ = d.debug_image({.id = "reference",
                                      .title = "The reference, as compared",
                                      .help = "The reference's pattern (the frame the 3D eye model's procedure took, "
                                              "read through the eye model in effect), drawn as the pattern now: torsion moves the pattern now "
                                              "sideways against it, a column for each step of angle. What the eye model "
                                              "misses shows as features that don't line up the same way all around.",
                                      .black = -IrisPattern::kClip,
                                      .white = IrisPattern::kClip});
  }

  void process(ViewContext& v) override {
    const int rings = v.settings.get(rings_);
    const double step = v.settings.get(step_);
    const int angles = std::max(8, static_cast<int>(std::lround(360.0 / step)));
    if (rings != rings_n_ || angles != angles_n_) resize(rings, angles);
    const Eye eye = v.eye();

    const auto pupil = v.get(pupil_);
    if (!pupil.good() || !v.image.frame) {
      v.write(torsion_, pupil ? pupil.status() : Status::NotMeasured);
      return;
    }
    const double px = pupil->center.x, py = pupil->center.y;
    double pupil_r = kNaN;
    if (const auto el = v.get(edge_); el.good() && el->ellipse.major > 0) pupil_r = el->ellipse.major / 2;

    read_models(v, eye);
    place_model(v);
    if (!geometry_ok_) {
      v.write(torsion_, Status::NotMeasured);  // the iris is read through the eye model (PLUGINS-SPEC 8.5.1)
      return;
    }
    read_glints(v);
    // The pattern is read straight into the image it gives (PLUGINS-SPEC 3.2): angles across, rings
    // down.
    StepImage& image = v.write(pattern_out_);
    image.resize(angles_n_, rings_n_);
    pattern_ = image.pixels.data();
    DebugImage* gray = v.debug(gray_image_);  // only while someone looks (PLUGINS-SPEC 10)
    if (gray) gray->resize(angles_n_, rings_n_);
    if (!iris_.read(eye_, GrayView::of(*v.image.frame), {px, py}, pupil_r, masks_, pattern_, gray ? gray->pixels.data() : nullptr)) {
      v.write(torsion_, Status::Failed);
      return;
    }
    image.status = Status::Good;
    show_debug(v, gray);

    if (!has_reference_) {
      v.write(torsion_, Status::NotMeasured);
      return;
    }
    double shift = 0, peak = 0;
    const int max_shift = std::min(IrisPattern::kMaxShift, std::max(1, static_cast<int>(std::lround(v.settings.get(max_) / step))));
    const int valid = iris_.correlate(pattern_, reference_.data(), max_shift, step, shift, peak);
    // Not measured: too little iris in common with the reference, too weak a match, or the best
    // match at the end of the range searched (the torsion is beyond it, or nothing matches).
    if (valid < 0.3 * static_cast<double>(rings_n_) * angles_n_ || !(peak >= v.settings.get(min_quality_)) ||
        !(std::abs(shift) < max_shift)) {
      v.write(torsion_, Status::Failed, std::clamp(peak, 0.0, 1.0));
      return;
    }
    // The shift is the torsion in the eye's frame, clockwise for the subject about the pupil's axis
    // from Listing's law's orientation, which makes the eye's torsion about its line of sight from
    // Listing's law's there (the camera's frame, PLUGINS-SPEC 8.5.1). The output has that sense, the
    // one every torsion has (SPEC 10.6): + clockwise as the subject sees.
    const double half = shift * (360.0 / angles_n_) * kPi / 360.0;
    const Quaternion about_axis{.w = std::cos(half), .x = std::sin(half), .y = 0.0, .z = 0.0};
    const Quaternion turned = quaternion_product(quaternion_product(iris_.pupil_frame(), about_axis),
                                                 quaternion_inverse(kappa_turn(eye_.kappa_h, eye_.kappa_v)));
    v.set(torsion_, out::TorsionAngle{.angle = listing_torsion(turned)}, Status::Good, std::clamp(peak, 0.0, 1.0));
    // The ring read.
    out::TorsionRings t;
    auto edge = [&](auto& polygon, double rho) {
      polygon.count = static_cast<std::int32_t>(polygon.points.size());
      for (std::size_t i = 0; i < polygon.points.size(); ++i) {
        polygon.points[i] = iris_.ring_point(rho, kTwoPi * static_cast<double>(i) / static_cast<double>(polygon.points.size()));
      }
    };
    edge(t.inner, iris_.inner());
    edge(t.outer, iris_.outer());
    // Each wedge at its middle, a dot whose area is its weight in the fit (relative to the most):
    // where the iris told the torsion, and where a lid, lashes or a reflection kept it from it.
    const auto& weight = iris_.wedge_weights();
    const double most = *std::max_element(weight.begin(), weight.end());
    constexpr int kWedges = IrisPattern::kWedges;
    t.wedges.count = kWedges;
    t.wedge_size.count = kWedges;
    for (int w = 0; w < kWedges; ++w) {
      const auto wi = static_cast<std::size_t>(w);
      if (!(most > 0 && weight[wi] > 0)) continue;  // unset: it didn't count
      const double a = kTwoPi * (w + 0.5) / kWedges;
      const Point in = iris_.ring_point(iris_.inner(), a), out = iris_.ring_point(iris_.outer(), a);
      t.wedges.points[wi] = {(in.x + out.x) / 2, (in.y + out.y) / 2};
      t.wedge_size.values[wi] = static_cast<float>(0.6 * std::hypot(out.x - in.x, out.y - in.y) * std::sqrt(weight[wi] / most));
    }
    v.set(rings_out_, t, Status::Good);
  }

 private:
  void resize(int rings, int angles) {
    rings_n_ = rings;
    angles_n_ = angles;
    iris_.resize(rings, angles);
    reference_.assign(iris_.size(), std::numeric_limits<float>::quiet_NaN());
    has_reference_ = false;
    decoded_reference_.reset();  // read again for the new size
    decoded_eye_model_.reset();
  }

  /// The reference (PLUGINS-SPEC 8.5.1), kept current: when it or the eye model changes (a pointer
  /// compare otherwise), the pattern stored with it if it was read through this very eye model (both
  /// fitted in one run) at this step's rings and step; else its frame (the iris, the pupil and the
  /// glints kept with it) read again through the eye model in effect, once. The iris's width is the
  /// one the eye model was made with (its Eye3D's), not the setting: its scale's (PLUGINS-SPEC 8.13).
  void read_models(ViewContext& v, Eye eye) {
    const auto ref = v.models.get(reference_model_);
    const auto eye_model = v.models.get(head_.eye_model);
    if (ref.get() == decoded_reference_.get() && eye_model.get() == decoded_eye_model_.get()) return;
    decoded_reference_ = ref;
    decoded_eye_model_ = eye_model;
    has_reference_ = false;
    reread_ = false;
    if (!ref || !eye_model || !ref->values.contains(eye_key(index(eye)))) return;
    const nlohmann::json& r = ref->values[eye_key(index(eye))];
    const bool same_eye_model = eye_model->fitted_at == ref->fitted_at && eye_model->by == ref->by;
    if (same_eye_model && r.value("rings", 0) == rings_n_ && r.value("angles", 0) == angles_n_ && r.contains("pattern") &&
        r["pattern"].is_array() && r["pattern"].size() == reference_.size()) {
      for (std::size_t i = 0; i < reference_.size(); ++i) {
        reference_[i] = r["pattern"][i].is_number() ? r["pattern"][i].get<float>() : std::numeric_limits<float>::quiet_NaN();
      }
      has_reference_ = true;
      return;
    }
    // Its frame, read through the eye model in effect as it was calibrated.
    Eye3D calibrated;
    const nlohmann::json image = r.value("image", nlohmann::json());
    const nlohmann::json roi = image.value("roi", nlohmann::json());
    const nlohmann::json pupil = r.value("pupil", nlohmann::json());
    if (!eye_model->values.contains(eye_key(index(eye))) || !eye_3d_from_model(eye_model->values[eye_key(index(eye))], calibrated) ||
        !roi.is_array() || roi.size() != 4 || !pupil.is_array() || pupil.size() != 2) {
      return;
    }
    const std::vector<std::uint8_t> gray = base64_decode(image.value("pixels", std::string()));
    const int width = image.value("width", 0), height = image.value("height", 0);
    if (width <= 0 || height <= 0 || gray.size() != static_cast<std::size_t>(width) * static_cast<std::size_t>(height)) return;
    std::vector<IrisMask> masks;
    for (const auto& m : r.value("masks", nlohmann::json::array())) {
      if (m.is_array() && m.size() == 3) masks.push_back({.x = m[0].get<double>(), .y = m[1].get<double>(), .r2 = m[2].get<double>()});
    }
    const GrayView view{.data = gray.data(), .width = width, .height = height, .stride = width,
                        .x0 = roi[0].get<int>(), .y0 = roi[1].get<int>()};
    has_reference_ = iris_.read(calibrated, view, {pupil[0].get<double>(), pupil[1].get<double>()}, r.value("pupil_r", kNaN), masks,
                                reference_.data());
    reread_ = has_reference_;
  }

  /// The eye in 3D seen through this view's camera this frame (GlobeOf: moved with the head and the
  /// slip since the calibration; PLUGINS-SPEC 8.5.3), to undo the iris image's distortion (the PI,
  /// 2026-11-19: the eye model "for distortion purposes, not for 3d pose"). In the camera's frame,
  /// the head's as it stood against the camera at the calibration: the camera back where it was, the
  /// eye moved the other way. Where the image is sampled doesn't change, only the frame the eye's
  /// orientation is read in, so torsion is the camera's; the calibration turns it into the head's
  /// (oi.gaze.eye_model, PLUGINS-SPEC 8.5.1). Not usable here when the globe isn't the calibration's in
  /// this camera.
  void place_model(const ViewContext& v) {
    geometry_ok_ = false;
    const GlobeInView& now = globe_(v, head_);
    Eye3D here;
    if (!now.calibrated || !globe_.eye_now(here)) return;
    const Pose back = inverse(now.camera_moved);
    eye_ = here;
    eye_.rest_center = back(here.rest_center);
    eye_.camera = here.camera.in(back);
    geometry_ok_ = true;
  }

  /// The debug images that are looked at (PLUGINS-SPEC 10), once the iris is read: the gray (read
  /// with it), the pattern and the reference, each row as tall as a ring's band is wide on the iris
  /// against a column's width at the band's middle.
  void show_debug(const ViewContext& v, DebugImage* gray) {
    const double mid = (iris_.inner() + iris_.outer()) / 2;
    const auto row_height = static_cast<float>(((iris_.outer() - iris_.inner()) / rings_n_) / (kTwoPi * mid / angles_n_));
    auto show = [&](DebugImage* d, const float* from) {
      if (!d) return;
      d->resize(angles_n_, rings_n_);
      if (from) std::copy(from, from + iris_.size(), d->pixels.begin());
      d->row_height = row_height;
      d->made = true;
    };
    show(gray, nullptr);  // read with the pattern
    show(v.debug(pattern_image_), pattern_);
    if (has_reference_) show(v.debug(reference_image_), reference_.data());
  }

  /// This frame's glints, as discs to leave out: each one's radius plus its halo.
  void read_glints(const ViewContext& v) {
    masks_.clear();  // keeps its room: no allocation once it has held this many
    const auto g = v.get(glints_);
    if (!g.good()) return;
    for (std::int32_t i = 0; i < g->glints.count; ++i) {
      const auto& it = g->glints.items[static_cast<std::size_t>(i)];
      if (!std::isfinite(it.position.x) || !std::isfinite(it.position.y)) continue;
      const double r = glint_radius(it.size) + kGlintMargin;
      masks_.push_back({.x = it.position.x, .y = it.position.y, .r2 = r * r});
    }
  }


  Param<int> rings_;
  Param<double> step_, max_, min_quality_;
  In<out::PupilCenter> pupil_;
  In<out::PupilEllipse> edge_;
  In<out::Glints> glints_;
  Out<out::TorsionAngle> torsion_;
  Out<out::TorsionRings> rings_out_;
  ImageOut pattern_out_;
  DebugImageOut gray_image_, pattern_image_, reference_image_;
  ModelIn reference_model_;  // the 3D eye model's calibration's
  IrisPattern iris_;
  std::vector<IrisMask> masks_;  // this frame's glints

  int rings_n_ = 0, angles_n_ = 0;
  float* pattern_ = nullptr;  // this frame's, in the image it gives: rings × angles
  std::vector<float> reference_;

  std::shared_ptr<const Model> decoded_reference_, decoded_eye_model_;
  bool reread_ = false;  // the reference's frame read again through the eye model in effect
  GlobeInputs head_;
  GlobeOf globe_;
  bool geometry_ok_ = false;  // and where the globe is this frame
  Eye3D eye_;                 // there, in the camera's frame (place_model)
  bool has_reference_ = false;
};

}  // namespace

void register_torsion_stages() {
  StageRegistry::instance().add({"torsion", "iris", "Torsion from the iris pattern, against a reference looking straight ahead.",
                                 [] { return std::make_unique<TorsionIrisStage>(); }});
}

}  // namespace oi
