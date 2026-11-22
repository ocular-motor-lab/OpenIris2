// Torsion (PLUGINS-SPEC 8.5, 8.5.1): the eye's rotation about its line of sight, from the iris
// pattern.
//
// "torsion.iris" (per view) samples the iris on rings around the pupil, every degree of angle, on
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
// "torsion.reference" (a calibration) is the procedure that sets the reference, with an eye
// model in effect: one target at the center; of the frames it collects, it takes for each eye the
// one with the most iris seen and the pupil roundest (the eye looking nearest the camera), its
// pattern the reference.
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
#include "openiris/globe.hpp"
#include "openiris/head_angles.hpp"
#include "openiris/iris_pattern.hpp"
#include "openiris/pipeline.hpp"

namespace oi {

namespace {

constexpr double kGlintMargin = 2;   // px around each glint masked, beyond its radius (its halo)

const char* eye_key(Eye e) { return e == Eye::Left ? "left" : "right"; }



class TorsionIrisStage : public Stage {
 public:
  [[nodiscard]] std::string name() const override { return "torsion.iris"; }

  void declare(Declarations& d) override {
    d.describe("Torsion (iris pattern)", "Eye rotation about the line of sight, from the iris",
               "How much each eye rotates about its line of sight, beyond what Listing's law gives, from the pattern "
               "of the iris read through the 3D eye model (the iris's distortion undone, good far from the camera's "
               "axis). Needs an eye model and a reference: the procedure Set torsion reference (Calibrate tab), "
               "looking at the center target. In the camera's frame (raw torsion); the 3D eye model's calibration "
               "gives the eye's torsion in the head.",
               "PLUGINS-SPEC 8.5.1. The iris sampled on rings around the pupil, on its tissue (from 15 % to 70 % of the "
               "way from the pupil's edge, oi/pupil/ellipse's longest half-axis, to the iris's root, Daugman's sheet; "
               "each ring the mean of circles across its band) every step degrees: on the real iris's plane in the "
               "eye's own frame (mm), seen through the cornea, the eye turned as Listing's law says for its pupil's "
               "axis (kappa a turn fixed in it), through the camera's lens as oi/model/eye has the eye in 3D (PLUGINS-SPEC 8.5.3: the pupil's axis "
               "where the camera's ray meets its sphere; the iris as wide as the model was made with, its iris_mm, "
               "PLUGINS-SPEC 8.13; the camera where the head and the slip have moved it since the calibration, GlobeOf; "
               "the frame the camera's, the head's as it stood against the camera at the calibration: the eye's torsion "
               "about its line of sight from Listing's law there, which gaze.eye_model turns into the head's). Without "
               "the eye model, not measured. Glints, lashes and each ring's outliers (lids) masked; each ring minus its moving average over 30 degrees, in units of its spread, clipped at 1.5. "
               "The shift within max_torsion that best matches the reference by normalized cross-correlation over "
               "the whole iris; then each of 12 wedges' own shift near it, and a robust fit of the torsion plus a "
               "distortion once and twice around the iris (the pupil off the iris's center, the oblique view, the "
               "cornea). Quality: the whole iris's peak correlation. In the image's sense (clockwise as displayed), as "
               "oi/torsion/angle is defined.");
    Settings& s = d.settings();
    const std::string& p = d.prefix();
    rings_ = Param<int>{s.declare_int(p + "rings", 8, 2, 32, "",
                                      "Rings of the iris sampled, from the pupil's edge to the limbus. Changing it "
                                      "needs a new reference.",
                                      false)};
    step_ = Param<double>{s.declare_double(p + "step", 1.0, 0.25, 5, "deg",
                                           "Angle between samples around each ring. Changing it needs a new reference.",
                                           false)};
    max_ = Param<double>{s.declare_double(
        p + "max_torsion", 25, 1, 45, "deg",
        "The largest torsion looked for, either way: the camera's, so the eye's plus how far the head has rolled before "
        "a camera on the world, or goggles have slipped. Wider costs more, and lets a poor frame match farther off.")};
    min_quality_ = Param<double>{s.declare_double(p + "min_quality", 0.3, 0, 1, "",
                                                  "The least correlation with the reference that counts as measured.")};
    (void)d.require<out::Image>("The eye's image: the iris pattern.");
    pupil_ = d.require<out::PupilCenter>("The center the iris is unwrapped around.");
    edge_ = d.can_use<out::PupilEllipse>(
        "The pupil's edge, where the iris's tissue starts: its longest axis, which the oblique view doesn't shorten; "
        "without it, no torsion.");
    glints_ = d.can_use<out::Glints>("The reflections on the iris, and their halos, left out.");
    // The eye model where the globe is now (PLUGINS-SPEC 8.12 part 4).
    head_.declare(d, "The iris read on the eye, its distortion by the eye's rotation and the camera undone; without "
                     "it, no torsion.");
    reference_model_ = d.can_use<out::ModelTorsionReference>(
        "The iris pattern at zero torsion (torsion.reference's: one frame's pattern); without one, torsion isn't "
        "measured.");
    torsion_ = d.provide<out::TorsionAngle>("Torsion relative to the reference, clockwise as displayed.");
    pattern_out_ = d.provide<out::TorsionIrisPattern>("This frame's iris pattern, as compared: what a reference is made of.");
    // Nothing drawn on the eye (PLUGINS-SPEC 10): the eye model's grids on the sclera and the cornea
    // turn with the torsion (the PI, 2026-11-21: "the red torsion line can go. The cornea and sclera
    // already shows the torsion quite well"); the Monitor has the number. The ring of iris it reads
    // (inner, outer) and its wedges with their weights stay in its output, for debug images.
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
                                      .help = "The reference's pattern (Set torsion reference, from the frame it was "
                                              "taken on), drawn as the pattern now: torsion moves the pattern now "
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
    // Listing's law's there (the camera's frame, PLUGINS-SPEC 8.5.1). The output is in the image's
    // sense (SPEC 10.6).
    const double half = shift * (360.0 / angles_n_) * kPi / 360.0;
    const Quaternion about_axis{.w = std::cos(half), .x = std::sin(half), .y = 0.0, .z = 0.0};
    const Quaternion turned = quaternion_product(quaternion_product(iris_.pupil_frame(), about_axis),
                                                 quaternion_inverse(kappa_turn(eye_.kappa_h, eye_.kappa_v)));
    const double angle = eye_.camera.lens.mirrored ? listing_torsion(turned) : -listing_torsion(turned);
    out::TorsionAngle t{.angle = angle};
    // The ring read.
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
    v.set(torsion_, t, Status::Good, std::clamp(peak, 0.0, 1.0));
  }

 private:
  void resize(int rings, int angles) {
    rings_n_ = rings;
    angles_n_ = angles;
    iris_.resize(rings, angles);
    reference_.assign(iris_.size(), std::numeric_limits<float>::quiet_NaN());
    has_reference_ = false;
    decoded_reference_.reset();  // decoded again for the new size
  }

  /// The reference, decoded when it changes (a pointer compare otherwise). The iris's width is the
  /// one the eye model was made with (its Eye3D's), not the setting: its scale's (PLUGINS-SPEC 8.13).
  void read_models(ViewContext& v, Eye eye) {
    const auto ref = v.models.get(reference_model_);
    if (ref.get() == decoded_reference_.get()) return;
    decoded_reference_ = ref;
    has_reference_ = false;
    if (!ref || !ref->values.contains(eye_key(eye))) return;
    const nlohmann::json& r = ref->values[eye_key(eye)];
    if (r.contains("pattern") && r.value("rings", 0) == rings_n_ && r.value("angles", 0) == angles_n_ &&
        r["pattern"].is_array() && r["pattern"].size() == reference_.size()) {
      for (std::size_t i = 0; i < reference_.size(); ++i) {
        reference_[i] = r["pattern"][i].is_number() ? r["pattern"][i].get<float>() : std::numeric_limits<float>::quiet_NaN();
      }
      has_reference_ = true;
    }
  }

  /// The eye in 3D seen through this view's camera this frame (GlobeOf: moved with the head and the
  /// slip since the calibration; PLUGINS-SPEC 8.5.3), to undo the iris image's distortion (the PI,
  /// 2026-11-19: the eye model "for distortion purposes, not for 3d pose"). In the camera's frame,
  /// the head's as it stood against the camera at the calibration: the camera back where it was, the
  /// eye moved the other way. Where the image is sampled doesn't change, only the frame the eye's
  /// orientation is read in, so torsion is the camera's; the calibration turns it into the head's
  /// (gaze.eye_model, PLUGINS-SPEC 8.5.1). Not usable here when the globe isn't the calibration's in
  /// this camera.
  void place_model(const ViewContext& v) {
    geometry_ok_ = false;
    const GlobeInView& now = globe_(v, head_);
    Eye3D here;
    if (!now.calibrated || !globe_.eye_now(here)) return;
    const Pose back = inverse(now.camera_moved);
    eye_ = here;
    eye_.center = back(here.center);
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
      const double r = (std::isfinite(it.size) ? it.size / 2 : 0.0) + kGlintMargin;
      masks_.push_back({.x = it.position.x, .y = it.position.y, .r2 = r * r});
    }
  }


  Param<int> rings_;
  Param<double> step_, max_, min_quality_;
  In<out::PupilCenter> pupil_;
  In<out::PupilEllipse> edge_;
  In<out::Glints> glints_;
  Out<out::TorsionAngle> torsion_;
  ImageOut pattern_out_;
  DebugImageOut gray_image_, pattern_image_, reference_image_;
  ModelIn reference_model_;  // torsion.reference's
  IrisPattern iris_;
  std::vector<IrisMask> masks_;  // this frame's glints

  int rings_n_ = 0, angles_n_ = 0;
  float* pattern_ = nullptr;  // this frame's, in the image it gives: rings × angles
  std::vector<float> reference_;

  std::shared_ptr<const Model> decoded_reference_;
  GlobeInputs head_;
  GlobeOf globe_;
  bool geometry_ok_ = false;  // and where the globe is this frame
  Eye3D eye_;                 // there, in the camera's frame (place_model)
  bool has_reference_ = false;
};

/// Set torsion reference (PLUGINS-SPEC 8.5.1): one target at the center; of the frames collected,
/// each eye's with the most iris seen and the roundest pupil (the eye looking nearest the camera),
/// its iris pattern the reference.
class TorsionReference : public Calibration {
 public:
  [[nodiscard]] std::string name() const override { return "torsion.reference"; }

  void declare(Declarations& d) override {
    d.describe("Torsion reference", "Sets zero torsion, from one look at the center",
               "Sets what zero torsion is: the subject looks at the center target, and the iris pattern of the best "
               "frame of each eye becomes the reference: the most iris seen, the eye looking nearest the camera. Use "
               "it with Torsion (iris pattern), once the 3D eye model is calibrated (one target, a grid, or by hand): "
               "the iris is read through it.",
               "PLUGINS-SPEC 8.5.1. Needs oi/model/eye in effect. One target at the center. Torsion (iris pattern) "
               "gives each frame's pattern (oi/torsion/iris_pattern, read on the eye through the eye model); of the "
               "frames collected, each eye's with the highest share of the pattern "
               "seen times the pupil's roundness (minor over major axis of oi/pupil/ellipse, 1 without it) is the "
               "reference, its pattern kept in oi/model/torsion_reference.");
    Settings& s = d.settings();
    settle_ = Param<double>{s.declare_double(d.prefix() + "settle", 0.6, 0.05, 5, "s",
                                             "After the target appears, time for the eye to get there before collecting.")};
    collect_ = Param<double>{s.declare_double(d.prefix() + "collect", 1.0, 0.1, 10, "s",
                                              "Collected: the reference is the best of these frames.")};
    center_ = d.require<out::PupilCenter>("Which eyes were tracked while collecting.");
    ellipse_ = d.can_use<out::PupilEllipse>("How round the pupil is: the eye looking nearest the camera.");
    pattern_ = d.require<out::TorsionIrisPattern>("Each eye's iris pattern on the frames collected.");
    reference_ = d.provide<out::ModelTorsionReference>("Each eye's iris pattern at zero torsion: one frame's.");
    d.procedure({"reference",
                 "Set torsion reference",
                 "One look at the center target.",
                 {{"oi/pupil/center", "At the target."},
                  {"oi/torsion/iris_pattern", "On each frame collected."},
                  {"oi/pupil/ellipse", "How round the pupil is.", false}},
                 {{out::ModelTorsionReference::kId, "Each eye's iris pattern at zero torsion: one frame's."}}});
  }

  [[nodiscard]] std::vector<ProcedureInfo> procedures(const SettingsSnapshot& s) const override {
    ProcedureInfo p;
    p.id = "reference";
    p.name = "Set torsion reference";
    p.description = "Look at the center target.";
    p.targets = {Target{0, 0}};
    p.settle_seconds = s.get(settle_);
    p.collect_seconds = s.get(collect_);
    p.needs_model = "oi/model/eye";
    p.needs = "Set torsion reference needs the 3D eye model first (Calibrate: one target, a grid, or by hand): the iris "
              "is read on the eye through it.";
    return {p};
  }

  FitResult fit(const std::string&, const std::vector<TaggedSample>& samples, const Models&,
                const SettingsSnapshot&) override {
    FitResult r;
    Model m;
    m.id = reference_.id();
    m.source = "fitted";
    m.by = "torsion.reference: Set torsion reference";
    m.fitted_at = now();
    m.values = nlohmann::json::object();
    std::string summary;
    for (Eye e : kEyes) {
      const StepImage* best = nullptr;
      double best_score = 0, best_seen = 0, best_round = 0;
      std::uint64_t best_frame = 0;
      int frames = 0;
      for (const auto& t : samples) {
        const SampleBlock& b = *t.sample;
        const int view = b.layout().view_of(e);
        if (view < 0 || !b.get(center_, view).good()) continue;
        const StepImage* image = t.image(pattern_, view);
        if (!image || image->status != Status::Good || image->pixels.empty()) continue;
        ++frames;
        const auto seen_n = std::count_if(image->pixels.begin(), image->pixels.end(), [](float x) { return std::isfinite(x); });
        const double seen = static_cast<double>(seen_n) / static_cast<double>(image->pixels.size());
        double round = 1.0;
        if (const auto el = b.get(ellipse_, view); el.good() && el->ellipse.major > 0 && el->ellipse.minor > 0) {
          round = std::min(1.0, el->ellipse.minor / el->ellipse.major);
        }
        if (seen * round > best_score) {
          best = image;
          best_score = seen * round;
          best_seen = seen;
          best_round = round;
          best_frame = b.info.views[static_cast<std::size_t>(view)].frame_number;
        }
      }
      if (!best) continue;
      nlohmann::json pattern = nlohmann::json::array();
      for (const float x : best->pixels) {
        if (std::isfinite(x)) pattern.push_back(x);
        else pattern.push_back(nullptr);
      }
      m.values[eye_key(e)] = {{"rings", best->height},   {"angles", best->width}, {"camera_frame", best_frame},
                              {"seen", best_seen},        {"roundness", best_round}, {"frames", frames},
                              {"pattern", std::move(pattern)}};
      char buf[96];
      std::snprintf(buf, sizeof buf, "%s eye (the best of %d frames: %.0f %% of the iris seen)", eye_key(e), frames, 100 * best_seen);
      summary += std::string(summary.empty() ? "" : ", ") + buf;
    }
    if (summary.empty()) {
      r.message = "no iris pattern on the frames collected: is Torsion (iris pattern) in the profile, the eye tracked, and the "
                  "eye model in effect?";
      return r;
    }
    r.ok = true;
    r.message = "torsion reference: " + summary;
    r.models.push_back(std::move(m));
    return r;
  }

 private:
  Param<double> settle_, collect_;
  In<out::PupilCenter> center_;
  In<out::PupilEllipse> ellipse_;
  ImageIn pattern_;
  ModelOut reference_;
};

}  // namespace

void register_torsion_stages() {
  StageRegistry::instance().add({"torsion.iris", "Torsion from the iris pattern, against a reference looking straight ahead.",
                                 [] { return std::make_unique<TorsionIrisStage>(); }});
  CalibrationRegistry::instance().add({"torsion.reference", "Sets the torsion reference: one look at the center target.",
                                       [] { return std::make_unique<TorsionReference>(); }});
}

}  // namespace oi
