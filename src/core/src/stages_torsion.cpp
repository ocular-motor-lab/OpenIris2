// Torsion (PLUGINS-SPEC 8.5, 8.5.1): the eye's rotation about its line of sight, from the iris
// pattern.
//
// "torsion.iris" (per view) samples the iris on rings around the pupil, every degree of angle:
// on the iris plane in the eye's own frame through the eye model when there is one (so the eye's
// rotation and the camera's oblique view are undone), on circles in the image otherwise. It masks
// glints, lashes and lids, keeps only each ring's fine structure, in units of its own spread and
// clipped, and compares it with the reference pattern by normalized cross-correlation: the whole
// iris for the peak, then in wedges, whose own shifts give the torsion with the distortion around
// the iris fitted out. The method grew from OpenIris's (Otero-Millan et al., 2015), written fresh
// from its description in the spec.
//
// It gives the pattern it sampled as an image (oi/torsion/iris_pattern, PLUGINS-SPEC 3.2): the
// numbers it compares, written once into the room the view keeps for it.
//
// "torsion.reference" (a calibration plugin) is the procedure that sets the reference: one target
// at the center; of the frames it collects, it takes for each eye the one with the most iris seen
// and the pupil roundest (the eye looking nearest the camera), its pattern the reference.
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
#include "openiris/pipeline.hpp"

namespace oi {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kInner = 1.25;      // the rings start this many pupil radii out
constexpr double kOuter = 0.85;      // and end at this fraction of the iris's radius
constexpr int kMaxCircles = 8;       // circles averaged across a ring's band, about one a pixel
constexpr double kHighPassDeg = 30;  // each ring minus its moving average over this many degrees
constexpr float kClip = 1.5f;        // each ring's samples clipped at this many of its spreads
constexpr int kWedges = 12;          // the iris in wedges of 30°, all rings in each
constexpr int kHarmonics = 2;        // the distortion around the iris: once around and twice
constexpr double kWedgeWindowDeg = 6;  // a wedge's own peak, this near the whole iris's
constexpr double kRidge = 0.1;       // the harmonics held near zero, relative to the wedges' weight
constexpr double kHuberDeg = 1.5;    // a wedge this far off the fit counts less (Huber)
constexpr double kGlintMargin = 2;   // px around each glint masked, beyond its radius (its halo)
constexpr float kNoValue = std::numeric_limits<float>::quiet_NaN();

const char* eye_key(Eye e) { return e == Eye::Left ? "left" : "right"; }


/// Where the pattern is sampled: the eye's own frame (through the eye model), or the image.
enum class Sampling : std::uint8_t { EyeModel, Image };

/// Bilinear gray level at full-sensor (x, y); NaN outside what the frame holds.
float sample_at(const EyeImage& image, double x, double y) {
  const oi::Frame& f = *image.frame;
  const Rect& roi = f.info().roi;
  const double lx = x - roi.x, ly = y - roi.y;
  if (!(lx >= 0 && ly >= 0 && lx < f.width() - 1 && ly < f.height() - 1)) return kNoValue;
  const int x0 = static_cast<int>(lx), y0 = static_cast<int>(ly);
  const double fx = lx - x0, fy = ly - y0;
  const std::uint8_t* r0 = f.row(y0) + x0;
  const std::uint8_t* r1 = f.row(y0 + 1) + x0;
  return static_cast<float>((1 - fy) * ((1 - fx) * r0[0] + fx * r0[1]) + fy * ((1 - fx) * r1[0] + fx * r1[1]));
}

/// The sums a normalized cross-correlation needs, over some samples.
struct Sums {
  double c = 0, r = 0, cc = 0, rr = 0, cr = 0;
  int n = 0;
  void add(const Sums& o) { c += o.c, r += o.r, cc += o.cc, rr += o.rr, cr += o.cr, n += o.n; }
  [[nodiscard]] double ncc() const {
    if (n < 16) return -1;
    const double vc = cc - c * c / n, vr = rr - r * r / n;
    if (!(vc > 0 && vr > 0)) return -1;
    return (cr - c * r / n) / std::sqrt(vc * vr);
  }
};

class TorsionIrisStage : public Stage {
 public:
  [[nodiscard]] std::string name() const override { return "torsion.iris"; }

  void declare(Declarations& d) override {
    d.describe("Torsion (iris pattern)", "Eye rotation about the line of sight, from the iris",
               "How much each eye rotates about its line of sight, from the pattern of the iris. Needs a reference: "
               "the procedure Set torsion reference (Calibrate tab), looking at the center target. Torsion as the "
               "camera sees it: with the eye model, the iris's distortion undone (good far from the camera's axis), "
               "and the 3D eye model's calibration gives the eye's torsion in the head; without it, the rotation of the "
               "iris in the image, good near the camera's axis.",
               "PLUGINS-SPEC 8.5.1. The iris sampled on rings around the pupil (from 1.25 pupil radii to 85 % of the "
               "iris's radius, each ring the mean of circles across its band) every step degrees: on the iris plane "
               "in the eye's own frame, the eye turned as Listing's law says for its pupil's axis (kappa a turn fixed in it), "
               "projected through oi/model/eye "
               "(fitted on the pupil; the iris as wide as the model was made with, its iris_mm, PLUGINS-SPEC 8.13; "
               "placed where the globe is now, moved with the head and the slip since the calibration, GlobeOf, the "
               "the frame the camera's, the head's as it stood against the camera at the calibration: the eye's torsion "
               "about its line of sight from Listing's law there, which gaze.eye_model turns into the head's), "
               "or on circles in the image (the iris's radius from oi/iris/ellipse, else 2.4 pupil radii). Glints, lashes and each ring's outliers (lids) "
               "masked; each ring minus its moving average over 30 degrees, in units of its spread, clipped at 1.5. "
               "The shift within max_torsion that best matches the reference by normalized cross-correlation over "
               "the whole iris; then each of 12 wedges' own shift near it, and a robust fit of the torsion plus a "
               "distortion once and twice around the iris (the pupil off the iris's center, the oblique view, the "
               "cornea). Quality: the whole iris's peak correlation. Raw angle in the image's sense (clockwise as "
               "displayed), as oi/torsion/angle is defined.");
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
    size_ = d.can_use<out::PupilSize>("Where the iris starts.");
    iris_ = d.can_use<out::IrisEllipse>("Where the iris ends, without the eye model.");
    glints_ = d.can_use<out::Glints>("The reflections on the iris, and their halos, left out.");
    // The eye model where the globe is now (PLUGINS-SPEC 8.12 part 4).
    head_.declare(d, "To undo the iris image's distortion by the eye's rotation and the camera.");
    reference_model_ = d.can_use<out::ModelTorsionReference>(
        "The iris pattern at zero torsion (torsion.reference's: one frame's pattern); without one, torsion isn't "
        "measured.");
    torsion_ = d.provide<out::TorsionAngle>("Torsion relative to the reference, clockwise as displayed.");
    pattern_out_ = d.provide<out::TorsionIrisPattern>("This frame's iris pattern, as compared: what a reference is made of.");
    // What it draws on the eye all the time (PLUGINS-SPEC 10): a spoke across the iris turned by
    // the torsion, without the number (the Monitor has it). The ring of iris it reads (inner,
    // outer) and its wedges with their weights stay in its output, not drawn (the PI, 2026-11-17:
    // just the line), for debug images later. Nothing said on the eye when it isn't measured (the
    // PI, 2026-11-17: no "Torsion not measured" there; the Monitor shows the gap).
    d.overlay({.kind = OverlayMark::Kind::Line, .output = "oi/torsion/angle", .field = "spoke",
               .color = 0xE53935FFu});  // the logo's red, as the pupil's center (the PI)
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
    if (const auto ps = v.get(size_); ps.good() && ps->diameter > 0) pupil_r = ps->diameter / 2;

    read_models(v, eye);
    place_model(v);
    // The frame the pattern is sampled in: the reference's, else the eye model's when it can.
    const Sampling want = has_reference_ ? reference_frame_ : (geometry_ok_ ? Sampling::EyeModel : Sampling::Image);
    if (want == Sampling::EyeModel && !geometry_ok_) {
      v.write(torsion_, Status::NotMeasured);  // the reference needs the eye model, gone since
      return;
    }
    // Without the eye model, the iris's outline from a step that finds it, else 2.4 pupil radii
    // (PLUGINS-SPEC 8.13, decision 3).
    const double iris_px = [&] {
      if (const auto ie = v.get(iris_); ie.good() && ie->ellipse.major > 0) return ie->ellipse.major / 2;
      return std::isfinite(pupil_r) ? 2.4 * pupil_r : kNaN;
    }();
    read_glints(v);
    // The pattern is sampled straight into the image it gives (PLUGINS-SPEC 3.2): angles across,
    // rings down.
    StepImage& image = v.write(pattern_out_);
    image.resize(angles_n_, rings_n_);
    image.flags = want == Sampling::EyeModel ? 1 : 0;
    pattern_ = image.pixels.data();
    if (!sample_pattern(v, want, px, py, pupil_r, iris_px)) {
      v.write(torsion_, Status::Failed);
      return;
    }
    image.status = Status::Good;

    if (!has_reference_) {
      v.write(torsion_, Status::NotMeasured);
      return;
    }
    double shift = 0, peak = 0;
    const int max_shift = std::min(kMaxShift, std::max(1, static_cast<int>(std::lround(v.settings.get(max_) / step))));
    const int valid = correlate(max_shift, step, shift, peak);
    // Not measured: too little iris in common with the reference, too weak a match, or the best
    // match at the end of the range searched (the torsion is beyond it, or nothing matches).
    if (valid < 0.3 * static_cast<double>(rings_n_) * angles_n_ || !(peak >= v.settings.get(min_quality_)) ||
        !(std::abs(shift) < max_shift)) {
      v.write(torsion_, Status::Failed, std::clamp(peak, 0.0, 1.0));
      return;
    }
    // The shift is the torsion in the pattern's frame: clockwise as displayed in the image's; in the
    // eye's, clockwise for the subject about the pupil's axis from Listing's law's orientation, which
    // makes the eye's torsion about its line of sight from Listing's law's there (the camera's frame,
    // PLUGINS-SPEC 8.5.1). The output is in the image's sense (SPEC 10.6).
    double angle = shift * (360.0 / angles_n_);
    if (want == Sampling::EyeModel) {
      const double half = angle * kPi / 360.0;
      const Quaternion about_axis{.w = std::cos(half), .x = std::sin(half), .y = 0.0, .z = 0.0};
      const Quaternion turned = quaternion_product(quaternion_product(pupil_frame_, about_axis),
                                                   quaternion_inverse(kappa_turn(geometry_.kappa_h, geometry_.kappa_v)));
      angle = listing_torsion(turned);
      if (geometry_.camera.direct_view) angle = -angle;
    }
    out::TorsionAngle t{.angle = angle};
    // The ring read, and the spoke turned by the shift in the frame it was read in, so it turns with
    // the iris on the screen whatever the frame's sense.
    auto edge = [&](auto& polygon, double rho) {
      polygon.count = static_cast<std::int32_t>(polygon.points.size());
      for (std::size_t i = 0; i < polygon.points.size(); ++i) {
        polygon.points[i] = ring_point(rho, 2 * kPi * static_cast<double>(i) / static_cast<double>(polygon.points.size()));
      }
    };
    edge(t.inner, ring_inner_);
    edge(t.outer, ring_outer_);
    const double turn = shift * 2 * kPi / angles_n_;
    t.spoke.count = 2;
    t.spoke.points[0] = ring_point(ring_outer_, turn + kPi);
    t.spoke.points[1] = ring_point(ring_outer_, turn);
    // Each wedge at its middle, a dot whose area is its weight in the fit (relative to the most):
    // where the iris told the torsion, and where a lid, lashes or a reflection kept it from it.
    const double most = *std::max_element(wedge_weight_.begin(), wedge_weight_.end());
    t.wedges.count = kWedges;
    t.wedge_size.count = kWedges;
    for (int w = 0; w < kWedges; ++w) {
      const auto wi = static_cast<std::size_t>(w);
      if (!(most > 0 && wedge_weight_[wi] > 0)) continue;  // unset: it didn't count
      const double a = 2 * kPi * (w + 0.5) / kWedges;
      const Point in = ring_point(ring_inner_, a), out = ring_point(ring_outer_, a);
      t.wedges.points[wi] = {(in.x + out.x) / 2, (in.y + out.y) / 2};
      t.wedge_size.values[wi] = static_cast<float>(0.6 * std::hypot(out.x - in.x, out.y - in.y) * std::sqrt(wedge_weight_[wi] / most));
    }
    v.set(torsion_, t, Status::Good, std::clamp(peak, 0.0, 1.0));
  }

 private:
  static constexpr int kMaxShift = 180;  // 45° at 0.25° a sample

  void resize(int rings, int angles) {
    rings_n_ = rings;
    angles_n_ = angles;
    const auto n = static_cast<std::size_t>(rings) * static_cast<std::size_t>(angles);
    const auto a = static_cast<std::size_t>(angles);
    reference_.assign(n, kNoValue);
    raw_.assign(a, kNoValue);
    scratch_.assign(a, 0.0f);
    sum_.assign(a, 0.0f);
    count_.assign(a, 0);
    cos_.resize(a);
    sin_.resize(a);
    for (std::size_t i = 0; i < a; ++i) {
      cos_[i] = std::cos(2 * kPi * static_cast<double>(i) / angles);
      sin_[i] = std::sin(2 * kPi * static_cast<double>(i) / angles);
    }
    has_reference_ = false;
    decoded_reference_.reset();  // decoded again for the new size
  }

  /// The eye model and the reference, decoded when they change (a pointer compare otherwise).
  void read_models(ViewContext& v, Eye eye) {
    const auto model = v.models.get(head_.eye_model);
    if (model.get() != decoded_eye_.get()) {
      decoded_eye_ = model;
      model_ok_ = false;
      if (model && model->values.contains(eye_key(eye))) {
        ModelEye m;
        model_ok_ = model_eye(model->values[eye_key(eye)], m) && !m.glints;
        model_geometry_ = m.geometry;
        model_mm_per_px_ = m.mm_per_px;
        // The limbus from the width the model was made with, not the setting: its scale's (PLUGINS-SPEC 8.13).
        iris_radius_mm_ = model_iris_mm(*model, eye == Eye::Left ? 0 : 1) / 2;
      }
    }
    const auto ref = v.models.get(reference_model_);
    if (ref.get() == decoded_reference_.get()) return;
    decoded_reference_ = ref;
    has_reference_ = false;
    if (!ref || !ref->values.contains(eye_key(eye))) return;
    const nlohmann::json& r = ref->values[eye_key(eye)];
    if (r.contains("pattern") && r.value("rings", 0) == rings_n_ && r.value("angles", 0) == angles_n_ &&
        r["pattern"].is_array() && r["pattern"].size() == reference_.size()) {
      for (std::size_t i = 0; i < reference_.size(); ++i) {
        reference_[i] = r["pattern"][i].is_number() ? r["pattern"][i].get<float>() : kNoValue;
      }
      reference_frame_ = r.value("frame", "image") == "eye" ? Sampling::EyeModel : Sampling::Image;
      has_reference_ = true;
    }
  }

  /// The eye model where the globe is this frame (GlobeOf: moved with the head and the slip since
  /// the calibration, and in this view's camera), to undo the iris image's distortion (the PI,
  /// 2026-11-19: the eye model "for distortion purposes, not for 3d pose"). Its axes in the camera's
  /// frame, the head's as it stood against the camera at the calibration: where the image is sampled
  /// doesn't change, only the frame the eye's orientation is read in, so torsion is the camera's; the
  /// calibration turns it into the head's (gaze.eye_model, PLUGINS-SPEC 8.5.1). Not usable here when
  /// the globe isn't the calibration's in this camera.
  void place_model(const ViewContext& v) {
    geometry_ok_ = false;
    if (!model_ok_) return;
    const GlobeInView& now = globe_(v, head_);
    geometry_ok_ = globe_.geometry(model_geometry_, model_mm_per_px_, false, geometry_, mm_per_px_);
    if (!geometry_ok_) return;
    const EyeCameraAxes in_head = eye_camera_axes(geometry_.camera);
    const Quaternion back = quaternion_inverse(now.camera_moved.rotation);
    axes_ = {rotate(back, in_head.right), rotate(back, in_head.down), rotate(back, in_head.toward)};
  }

  /// This frame's glints, as discs to leave out: each one's radius plus its halo.
  void read_glints(const ViewContext& v) {
    glint_count_ = 0;
    const auto g = v.get(glints_);
    if (!g.good()) return;
    for (std::int32_t i = 0; i < g->glints.count && glint_count_ < static_cast<int>(glint_.size()); ++i) {
      const auto& it = g->glints.items[static_cast<std::size_t>(i)];
      if (!std::isfinite(it.position.x) || !std::isfinite(it.position.y)) continue;
      const double r = (std::isfinite(it.size) ? it.size / 2 : 0.0) + kGlintMargin;
      glint_[static_cast<std::size_t>(glint_count_++)] = {it.position.x, it.position.y, r * r};
    }
  }
  [[nodiscard]] bool on_glint(const Point& q) const {
    for (int i = 0; i < glint_count_; ++i) {
      const Glint& g = glint_[static_cast<std::size_t>(i)];
      if ((q.x - g.x) * (q.x - g.x) + (q.y - g.y) * (q.y - g.y) < g.r2) return true;
    }
    return false;
  }

  /// The iris pattern of this frame into pattern_ (rings × angles, NaN where not usable): the image
  /// it gives.
  bool sample_pattern(const ViewContext& v, Sampling frame, double px, double py, double pupil_r, double iris_px) {
    // Each sample's position in the image.
    double inner = 0, outer = 0;  // ring radii: sphere units (eye model) or px (image)
    Vec3 d{}, u{}, w{};
    if (frame == Sampling::EyeModel) {
      const double g = geometry_.gain;
      const double a = (px - geometry_.center_x) / g, b = (py - geometry_.center_y) / g;
      const double q = 1.0 - a * a - b * b;
      if (!(q > 0)) return false;
      const double c = std::sqrt(q);
      d = {a * axes_.right.x + b * axes_.down.x + c * axes_.toward.x, a * axes_.right.y + b * axes_.down.y + c * axes_.toward.y,
           a * axes_.right.z + b * axes_.down.z + c * axes_.toward.z};
      // The eye turned as Listing's law says for this pupil's axis, kappa a turn fixed in it
      // (PLUGINS-SPEC 8.5): the pupil's own frame, its axis d, its left u and up w, exactly square.
      // The shift found is then a turn about the pupil's axis from Listing's law's orientation.
      const double kh = geometry_.kappa_h, kv = geometry_.kappa_v;
      pupil_frame_ = quaternion_product(eye_orientation(line_of_sight(d, kh, kv, 0.0), 0.0), kappa_turn(kh, kv));
      u = rotate(pupil_frame_, Vec3{0, 1, 0});
      w = rotate(pupil_frame_, Vec3{0, 0, 1});
      outer = kOuter * iris_radius_mm_ / mm_per_px_ / g;
      inner = std::isfinite(pupil_r) ? kInner * pupil_r / g : 0.35 * outer;
    } else {
      if (!std::isfinite(iris_px)) return false;
      outer = kOuter * iris_px;
      inner = std::isfinite(pupil_r) ? kInner * pupil_r : 0.35 * outer;
    }
    if (!(outer > inner)) return false;
    ring_ = {frame, px, py, d, u, w};
    ring_inner_ = inner;
    ring_outer_ = outer;
    // Each ring is the mean of circles across its band, about one a pixel apart, so every pixel of
    // the iris counts (a single circle per ring reads a fraction of them, and their noise).
    const double band_px = (outer - inner) / rings_n_ * (frame == Sampling::EyeModel ? geometry_.gain : 1.0);
    const int circles = std::clamp(static_cast<int>(std::lround(band_px)), 1, kMaxCircles);
    for (int r = 0; r < rings_n_; ++r) {
      std::fill(sum_.begin(), sum_.end(), 0.0f);
      std::fill(count_.begin(), count_.end(), 0);
      for (int c = 0; c < circles; ++c) {
        const double rho = inner + (outer - inner) * (r + (c + 0.5) / circles) / rings_n_;
        for (std::size_t k = 0; k < sum_.size(); ++k) {
          const Point q = ring_point(rho, cos_[k], sin_[k]);
          const float x = sample_at(v.image, q.x, q.y);
          if (x > 6.0f && x < 235.0f && !on_glint(q)) sum_[k] += x, ++count_[k];  // lashes and shadow; glints
        }
      }
      for (std::size_t k = 0; k < raw_.size(); ++k) {
        raw_[k] = count_[k] * 2 > circles ? sum_[k] / static_cast<float>(count_[k]) : kNoValue;
      }
      filter_ring(&pattern_[static_cast<std::size_t>(r) * static_cast<std::size_t>(angles_n_)]);
    }
    return true;
  }

  /// Where the ring of radius rho meets the angle a, in the image, in the frame last sampled.
  [[nodiscard]] Point ring_point(double rho, double a) const { return ring_point(rho, std::cos(a), std::sin(a)); }
  [[nodiscard]] Point ring_point(double rho, double cp, double sp) const {
    if (ring_.frame == Sampling::EyeModel) {
      // On the iris plane, one sphere unit in front of the center, in the eye's frame: the angle
      // from its left toward its up, which a torsion clockwise for the subject increases.
      const Vec3& d = ring_.d;
      const Vec3& u = ring_.u;
      const Vec3& w = ring_.w;
      const Vec3 p{d.x + rho * (cp * u.x + sp * w.x), d.y + rho * (cp * u.y + sp * w.y), d.z + rho * (cp * u.z + sp * w.z)};
      return {geometry_.center_x + geometry_.gain * (p.x * axes_.right.x + p.y * axes_.right.y + p.z * axes_.right.z),
              geometry_.center_y + geometry_.gain * (p.x * axes_.down.x + p.y * axes_.down.y + p.z * axes_.down.z)};
    }
    // In the image: from the right toward down, clockwise as displayed.
    return {ring_.px + rho * cp, ring_.py + rho * sp};
  }

  /// One ring: outliers masked; minus its moving average around the ring; in units of its spread,
  /// clipped.
  void filter_ring(float* out) {
    const int n = angles_n_;
    int valid = 0;
    for (int i = 0; i < n; ++i) {
      const float x = raw_[static_cast<std::size_t>(i)];
      if (std::isfinite(x)) scratch_[static_cast<std::size_t>(valid++)] = x;
    }
    if (valid < n / 4) {
      std::fill(out, out + n, kNoValue);
      return;
    }
    // The ring's median and its median absolute deviation: the lids are outliers.
    auto mid = scratch_.begin() + valid / 2;
    std::nth_element(scratch_.begin(), mid, scratch_.begin() + valid);
    const float median = *mid;
    for (int k = 0; k < valid; ++k) scratch_[static_cast<std::size_t>(k)] = std::abs(scratch_[static_cast<std::size_t>(k)] - median);
    std::nth_element(scratch_.begin(), mid, scratch_.begin() + valid);
    const float limit = std::max(4.0f, 3.5f * 1.4826f * *mid);
    for (int i = 0; i < n; ++i) {
      float& x = raw_[static_cast<std::size_t>(i)];
      if (std::isfinite(x) && std::abs(x - median) > limit) x = kNoValue;
    }
    // Minus the moving average of the valid samples within ±kHighPassDeg / 2, around the circle.
    const int half = std::max(1, static_cast<int>(std::lround(kHighPassDeg / 2 / (360.0 / n))));
    double sum = 0;
    int count = 0;
    for (int k = -half; k <= half; ++k) {
      const float x = raw_[static_cast<std::size_t>((k + n) % n)];
      if (std::isfinite(x)) sum += x, ++count;
    }
    for (int i = 0; i < n; ++i) {
      const float x = raw_[static_cast<std::size_t>(i)];
      out[i] = std::isfinite(x) && count * 3 >= 2 * half ? static_cast<float>(x - sum / count) : kNoValue;
      const float leaving = raw_[static_cast<std::size_t>((i - half + n) % n)];
      const float entering = raw_[static_cast<std::size_t>((i + half + 1) % n)];
      if (std::isfinite(leaving)) sum -= leaving, --count;
      if (std::isfinite(entering)) sum += entering, ++count;
    }
    // In units of the ring's own spread (its median absolute value), clipped: the correlation
    // weighs each sample by its contrast squared, so without it a few strong edges (a lid's margin,
    // a lash, a reflection) outvote the faint texture of the whole iris.
    valid = 0;
    for (int i = 0; i < n; ++i) {
      if (std::isfinite(out[i])) scratch_[static_cast<std::size_t>(valid++)] = std::abs(out[i]);
    }
    if (valid < 16) return;
    mid = scratch_.begin() + valid / 2;
    std::nth_element(scratch_.begin(), mid, scratch_.begin() + valid);
    const float spread = 1.4826f * *mid;
    if (!(spread > 0)) return;
    for (int i = 0; i < n; ++i) {
      if (std::isfinite(out[i])) out[i] = std::clamp(out[i] / spread, -kClip, kClip);
    }
  }

  /// This frame's pattern against the reference: the shift (in samples, refined) and the peak
  /// correlation over the whole iris; then, from each wedge's own shift near that peak, the torsion
  /// with the distortion around the iris fitted out (fit_wedges). Returns the samples the peak's
  /// correlation rests on.
  int correlate(int max_shift, double step, double& shift, double& peak) {
    const int n = angles_n_;
    const int shifts = 2 * max_shift + 1;
    // The sums for each wedge (all rings over 360 / kWedges degrees of this frame) at each shift
    // (this frame's sample i against the reference's i − s).
    wsums_.assign(static_cast<std::size_t>(kWedges * shifts), Sums{});
    for (int r = 0; r < rings_n_; ++r) {
      const float* c = &pattern_[static_cast<std::size_t>(r) * static_cast<std::size_t>(n)];
      const float* ref = &reference_[static_cast<std::size_t>(r) * static_cast<std::size_t>(n)];
      for (int i = 0; i < n; ++i) {
        const float a = c[i];
        if (!std::isfinite(a)) continue;
        Sums* z = &wsums_[static_cast<std::size_t>(i * kWedges / n * shifts)];
        for (int s = -max_shift; s <= max_shift; ++s, ++z) {
          int j = i - s;
          j += j < 0 ? n : (j >= n ? -n : 0);
          const float b = ref[j];
          if (!std::isfinite(b)) continue;
          z->c += a, z->r += b, z->cc += a * a, z->rr += b * b, z->cr += a * b;
          ++z->n;
        }
      }
    }
    // The whole iris: every wedge's sums pooled.
    double best = -2;
    int best_s = 0, valid = 0;
    for (int s = -max_shift; s <= max_shift; ++s) {
      Sums all;
      for (int w = 0; w < kWedges; ++w) all.add(wsums_[at(w, s, max_shift)]);
      const double c = all.ncc();
      ncc_[static_cast<std::size_t>(s + max_shift)] = c;
      if (c > best) best = c, best_s = s, valid = all.n;
    }
    peak = best;
    shift = best_s;
    wedge_weight_.fill(0.0);
    if (best_s <= -max_shift || best_s >= max_shift) return valid;  // at the end of the range
    const double a = ncc_[static_cast<std::size_t>(best_s - 1 + max_shift)];
    const double c = ncc_[static_cast<std::size_t>(best_s + 1 + max_shift)];
    const double den = a - 2 * best + c;
    if (den < 0) shift += std::clamp(0.5 * (a - c) / den, -0.5, 0.5);
    const double tau = fit_wedges(max_shift, best_s, step);
    if (std::isfinite(tau)) shift = tau;
    return valid;
  }
  [[nodiscard]] static std::size_t at(int w, int s, int max_shift) {
    return static_cast<std::size_t>(w * (2 * max_shift + 1) + s + max_shift);
  }

  /// Each wedge's own shift near `center` is the torsion plus a smooth distortion around the iris
  /// (once around: the pupil off the iris's center; twice: the oblique view, the cornea; the eye
  /// model undoes part of it, the image's circles none), plus, for some wedges, an error of their own
  /// (a lid, lashes, a reflection). A robust fit over the wedges of
  ///   s(θ) = τ + Σₖ aₖ cos kθ + bₖ sin kθ,  k = 1, 2
  /// gives the torsion τ: each wedge weighed by its peak's height times its sharpness, the
  /// harmonics held near zero (a ridge) where the wedges can't tell them from τ (the lids hiding the
  /// top and bottom), and wedges far off the fit weighed down (Huber: the lasso's robust form).
  /// NaN when too few wedges have a peak of their own.
  double fit_wedges(int max_shift, int center, double step) {
    constexpr int k = 1 + 2 * kHarmonics;
    const double full = static_cast<double>(rings_n_) * angles_n_ / kWedges;
    const int window = std::max(2, static_cast<int>(std::lround(kWedgeWindowDeg / step)));
    const double huber = kHuberDeg / step;
    std::array<double, kWedges> theta{}, own{}, weight{};
    std::array<double, k> p{};  // τ, a1, b1, a2, b2
    p[0] = center;
    std::array<std::array<double, k>, kWedges> x{};
    for (int w = 0; w < kWedges; ++w) {
      const auto wi = static_cast<std::size_t>(w);
      theta[wi] = 2 * kPi * (w + 0.5) / kWedges;
      x[wi][0] = 1;
      for (int h = 1; h <= kHarmonics; ++h) {
        x[wi][static_cast<std::size_t>(2 * h - 1)] = std::cos(h * theta[wi]);
        x[wi][static_cast<std::size_t>(2 * h)] = std::sin(h * theta[wi]);
      }
    }
    const auto model = [&](std::size_t w) {
      double m = 0;
      for (std::size_t i = 0; i < k; ++i) m += p[i] * x[w][i];
      return m;
    };
    double tau = kNaN;
    // Twice: each wedge's peak near the whole iris's, then near what the first fit says for it.
    for (int pass = 0; pass < 2; ++pass) {
      int rows = 0;
      double total = 0;
      for (int w = 0; w < kWedges; ++w) {
        const auto wi = static_cast<std::size_t>(w);
        const int expect = pass == 0 ? center : static_cast<int>(std::lround(model(wi)));
        const int reach = pass == 0 ? window : 2;
        const int lo = std::max(-max_shift, expect - reach), hi = std::min(max_shift, expect + reach);
        weight[wi] = 0;
        if (lo >= hi) continue;
        int bs = lo;
        for (int s = lo; s <= hi; ++s) {
          if (wsums_[at(w, s, max_shift)].ncc() > wsums_[at(w, bs, max_shift)].ncc()) bs = s;
        }
        const double q = wsums_[at(w, bs, max_shift)].ncc();
        if (bs <= lo || bs >= hi || !(q > 0.1)) continue;  // no peak of its own here
        const double a = wsums_[at(w, bs - 1, max_shift)].ncc(), c = wsums_[at(w, bs + 1, max_shift)].ncc();
        const double den = a - 2 * q + c;
        if (!(den < 0)) continue;
        own[wi] = bs + std::clamp(0.5 * (a - c) / den, -0.5, 0.5);
        weight[wi] = q * -den * std::min(1.0, wsums_[at(w, bs, max_shift)].n / full);
        total += weight[wi];
        ++rows;
      }
      if (rows < k + 2) return tau;
      std::array<double, kWedges> robust{};
      robust.fill(1.0);
      for (int it = 0; it < 6; ++it) {
        // The normal equations, with the ridge on the harmonics; solved by Gauss–Jordan (k = 5).
        std::array<std::array<double, k + 1>, k> m{};
        for (std::size_t w = 0; w < kWedges; ++w) {
          const double wt = weight[w] * robust[w];
          if (!(wt > 0)) continue;
          for (std::size_t i = 0; i < k; ++i) {
            for (std::size_t j = 0; j < k; ++j) m[i][j] += wt * x[w][i] * x[w][j];
            m[i][k] += wt * x[w][i] * own[w];
          }
        }
        for (std::size_t i = 1; i < k; ++i) m[i][i] += kRidge * total;
        for (std::size_t i = 0; i < k; ++i) {
          std::size_t pivot = i;
          for (std::size_t r = i + 1; r < k; ++r) {
            if (std::abs(m[r][i]) > std::abs(m[pivot][i])) pivot = r;
          }
          std::swap(m[i], m[pivot]);
          if (!(std::abs(m[i][i]) > 1e-12)) return tau;
          for (std::size_t r = 0; r < k; ++r) {
            if (r == i) continue;
            const double f = m[r][i] / m[i][i];
            for (std::size_t j = i; j <= k; ++j) m[r][j] -= f * m[i][j];
          }
        }
        for (std::size_t i = 0; i < k; ++i) p[i] = m[i][k] / m[i][i];
        for (std::size_t w = 0; w < kWedges; ++w) {
          const double r = std::abs(own[w] - model(w));
          robust[w] = r > huber ? huber / r : 1.0;
        }
      }
      tau = p[0];
      for (std::size_t w = 0; w < kWedges; ++w) wedge_weight_[w] = weight[w] * robust[w];
    }
    return tau;
  }

  struct Glint {
    double x = 0, y = 0, r2 = 0;
  };

  Param<int> rings_;
  Param<double> step_, max_, min_quality_;
  In<out::PupilCenter> pupil_;
  In<out::PupilSize> size_;
  In<out::IrisEllipse> iris_;
  In<out::Glints> glints_;
  Out<out::TorsionAngle> torsion_;
  ImageOut pattern_out_;
  ModelIn reference_model_;  // torsion.reference's
  /// The frame last sampled in (sample_pattern), for ring_point: the ring and the spoke drawn.
  struct Ring {
    Sampling frame = Sampling::Image;
    double px = 0, py = 0;
    Vec3 d{}, u{}, w{};
  };
  Ring ring_;
  double ring_inner_ = 0, ring_outer_ = 0;
  std::array<Glint, 8> glint_{};
  int glint_count_ = 0;

  int rings_n_ = 0, angles_n_ = 0;
  float* pattern_ = nullptr;  // this frame's, in the image it gives: rings × angles
  std::vector<float> reference_, raw_, scratch_, sum_;
  std::vector<int> count_;
  std::vector<double> cos_, sin_;  // around the ring, at every sample
  std::vector<Sums> wsums_;        // per wedge and shift
  std::array<double, kWedges> wedge_weight_{};  // each wedge's in the fit (0: it didn't count)
  std::array<double, 2 * kMaxShift + 1> ncc_{};  // the whole iris's correlation at each shift

  std::shared_ptr<const Model> decoded_eye_, decoded_reference_;
  bool model_ok_ = false;  // the eye model as calibrated
  EyeGeometry model_geometry_;
  double model_mm_per_px_ = 0;
  GlobeInputs head_;
  GlobeOf globe_;
  bool geometry_ok_ = false;  // and where the globe is this frame
  EyeGeometry geometry_;
  EyeCameraAxes axes_{};
  Quaternion pupil_frame_{.w = 1.0, .x = 0.0, .y = 0.0, .z = 0.0};  // this frame's, as sampled (sample_pattern)
  double mm_per_px_ = 0;
  double iris_radius_mm_ = 0;  // half the width the eye model was made with
  bool has_reference_ = false;
  Sampling reference_frame_ = Sampling::Image;
};

/// Set torsion reference (PLUGINS-SPEC 8.5.1): one target at the center; of the frames collected,
/// each eye's with the most iris seen and the roundest pupil (the eye looking nearest the camera),
/// its iris pattern the reference.
class TorsionReference : public CalibrationPlugin {
 public:
  [[nodiscard]] std::string name() const override { return "torsion.reference"; }

  void declare(Declarations& d) override {
    d.describe("Torsion reference", "Sets zero torsion, from one look at the center",
               "Sets what zero torsion is: the subject looks at the center target, and the iris pattern of the best "
               "frame of each eye becomes the reference: the most iris seen, the eye looking nearest the camera. Use "
               "it with Torsion (iris pattern).",
               "PLUGINS-SPEC 8.5.1. One target at the center. Torsion (iris pattern) gives each frame's pattern "
               "(oi/torsion/iris_pattern); of the frames collected, each eye's with the highest share of the pattern "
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
      m.values[eye_key(e)] = {{"rings", best->height},  {"angles", best->width},   {"frame", best->flags == 1 ? "eye" : "image"},
                              {"camera_frame", best_frame}, {"seen", best_seen}, {"roundness", best_round},
                              {"frames", frames},       {"pattern", std::move(pattern)}};
      char buf[96];
      std::snprintf(buf, sizeof buf, "%s eye (the best of %d frames: %.0f %% of the iris seen)", eye_key(e), frames, 100 * best_seen);
      summary += std::string(summary.empty() ? "" : ", ") + buf;
    }
    if (summary.empty()) {
      r.message = "no iris pattern on the frames collected: is Torsion (iris pattern) in the profile, and the eye tracked?";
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
