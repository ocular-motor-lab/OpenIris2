// Torsion (PLUGINS-SPEC 8.5, 8.5.1): the eye's rotation about its line of sight, from the iris
// pattern.
//
// "torsion.iris" (per view) samples the iris on rings around the pupil, every degree of angle:
// on the iris plane in the eye's own frame through the eye model when there is one (so the eye's
// rotation and the camera's oblique view are undone), on circles in the image otherwise. It masks
// glints, lashes and lids, removes slow changes along each ring, and finds the shift that best
// matches the reference pattern by normalized cross-correlation. The method is OpenIris's
// (Otero-Millan et al., 2015), written fresh from its description in the spec.
//
// "torsion.reference" (a calibration plugin) is the procedure that sets the reference: one target
// at the center; its model records which frames each eye was collected over, and the torsion step,
// which keeps its last few seconds of patterns, averages those into the reference.
#include <algorithm>
#include <array>
#include <cmath>
#include <ctime>
#include <limits>
#include <vector>

#include "openiris/calibration.hpp"
#include "openiris/clock.hpp"
#include "openiris/eye_model.hpp"
#include "openiris/pipeline.hpp"

namespace oi {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr const char* kReferenceId = "oi/model/torsion_reference";
constexpr int kKept = 160;          // patterns kept for a reference: 3.2 s at one per 20 ms
constexpr double kKeepEvery = 0.02;  // s between kept patterns
constexpr double kInner = 1.25;      // the rings start this many pupil radii out
constexpr double kOuter = 0.85;      // and end at this fraction of the iris's radius
constexpr double kHighPassDeg = 30;  // each ring minus its moving average over this many degrees
constexpr float kNoValue = std::numeric_limits<float>::quiet_NaN();

const char* eye_key(Eye e) { return e == Eye::Left ? "left" : "right"; }

/// Right-hand turns about the head frame's z (up) and y (left) axes, by `a` radians.
Vec3 rotate_z(Vec3 e, double a) {
  const double c = std::cos(a), s = std::sin(a);
  return {c * e.x - s * e.y, s * e.x + c * e.y, e.z};
}
Vec3 rotate_y(Vec3 e, double a) {
  const double c = std::cos(a), s = std::sin(a);
  return {c * e.x + s * e.z, e.y, -s * e.x + c * e.z};
}

/// Where the pattern is sampled: the eye's own frame (through the eye model), or the image.
enum class Sampling : std::uint8_t { EyeModel, Image };
const char* sampling_name(Sampling f) { return f == Sampling::EyeModel ? "eye" : "image"; }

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

class TorsionIrisStage : public Stage {
 public:
  [[nodiscard]] std::string name() const override { return "torsion.iris"; }

  void declare(Declarations& d) override {
    d.describe("Torsion (iris pattern)", "Eye rotation about the line of sight, from the iris",
               "How much each eye rotates about its line of sight, from the pattern of the iris. Needs a reference: "
               "the procedure Set torsion reference (Calibrate tab), looking at the center target. With the eye "
               "model, it's the torsion of the eye's orientation (Fick); without it, the rotation of the iris in the "
               "image, good near the camera's axis.",
               "PLUGINS-SPEC 8.5.1. The iris sampled on rings around the pupil (from 1.25 pupil radii to 85 % of the "
               "iris's radius) every step degrees: on the iris plane in the eye's own frame, turned by the pupil "
               "axis's Fick angles and projected through oi/model/eye (fitted on the pupil), or on circles in the "
               "image. Glints, lashes and each ring's outliers (lids) masked; each ring minus its moving average over "
               "30 degrees; the shift within max_torsion that best matches the reference by normalized "
               "cross-correlation, refined by a parabola. Quality: the peak's correlation. Raw angle in the image's "
               "sense (clockwise as displayed), as oi/torsion/angle is defined.");
    Settings& s = d.settings();
    const std::string& p = d.prefix();
    rings_ = Param<int>{s.declare_int(p + "rings", 8, 2, 32, "",
                                      "Rings of the iris sampled, from the pupil's edge to the limbus. Changing it "
                                      "needs a new reference.",
                                      false)};
    step_ = Param<double>{s.declare_double(p + "step", 1.0, 0.25, 5, "deg",
                                           "Angle between samples around each ring. Changing it needs a new reference.",
                                           false)};
    max_ = Param<double>{s.declare_double(p + "max_torsion", 15, 1, 45, "deg", "The largest torsion looked for.")};
    iris_mm_ = Param<double>{s.declare_double(p + "iris_radius_mm", 5.9, 3, 8, "mm",
                                              "The iris's radius, with the eye model (its scale gives the pixels).")};
    iris_px_ = Param<double>{s.declare_double(p + "iris_radius_px", 0, 0, 1000, "px",
                                              "The iris's radius in the image, without the eye model and without an "
                                              "iris step (0: 2.4 pupil radii).")};
    min_quality_ = Param<double>{s.declare_double(p + "min_quality", 0.3, 0, 1, "",
                                                  "The least correlation with the reference that counts as measured.")};
    d.uses("image", "The eye's image: the iris pattern.");
    pupil_ = d.require<out::PupilCenter>("The center the iris is unwrapped around.");
    size_ = d.can_use<out::PupilSize>("Where the iris starts.");
    iris_ = d.can_use<out::IrisEllipse>("Where the iris ends, without the eye model.");
    d.reads_model("oi/model/eye", "To undo the iris image's distortion by the eye's rotation and the camera.");
    d.reads_model(kReferenceId, "The iris pattern at zero torsion (completed here from the frames its procedure collected).");
    torsion_ = d.provide<out::TorsionAngle>("Torsion relative to the reference, clockwise as displayed.");
    // What it draws on the eye all the time (PLUGINS-SPEC 10): the ring of iris it reads, and a
    // spoke across it turned by the torsion, with the angle at its end.
    d.overlay({.kind = OverlayMark::Kind::Outline, .output = "oi/torsion/angle", .field = "inner", .color = 0xC084FC80u});
    d.overlay({.kind = OverlayMark::Kind::Outline, .output = "oi/torsion/angle", .field = "outer", .color = 0xC084FC80u});
    d.overlay({.kind = OverlayMark::Kind::Line, .output = "oi/torsion/angle", .field = "spoke", .color = 0xC084FCFFu,
               .value = "angle", .missing = "Torsion not measured"});
  }

  void reset() override {
    kept_count_ = 0;
    kept_next_ = 0;
    last_kept_ = -1e300;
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
    // The frame the pattern is sampled in: the reference's, else the eye model's when it can.
    const Sampling want = has_reference_ ? reference_frame_ : (geometry_ok_ ? Sampling::EyeModel : Sampling::Image);
    if (want == Sampling::EyeModel && !geometry_ok_) {
      v.write(torsion_, Status::NotMeasured);  // the reference needs the eye model, gone since
      return;
    }
    const double iris_px = [&] {
      if (const auto ie = v.get(iris_); ie.good() && ie->ellipse.major > 0) return ie->ellipse.major / 2;
      const double set = v.settings.get(iris_px_);
      return set > 0 ? set : (std::isfinite(pupil_r) ? 2.4 * pupil_r : kNaN);
    }();
    if (!sample_pattern(v, want, px, py, pupil_r, iris_px, v.settings.get(iris_mm_))) {
      v.write(torsion_, Status::Failed);
      return;
    }
    keep(v.info.hw_timestamp, want);
    complete_reference(v, eye);

    if (!has_reference_) {
      v.write(torsion_, Status::NotMeasured);
      return;
    }
    double shift = 0, peak = 0;
    const int max_shift = std::max(1, static_cast<int>(std::lround(v.settings.get(max_) / step)));
    const int valid = correlate(max_shift, shift, peak);
    if (valid < 0.3 * static_cast<double>(pattern_.size()) || !(peak >= v.settings.get(min_quality_))) {
      v.write(torsion_, Status::Failed, std::clamp(peak, 0.0, 1.0));
      return;
    }
    // The shift is the torsion in the pattern's frame: clockwise for the subject in the eye's frame,
    // clockwise as displayed in the image's. The output is in the image's sense (SPEC 10.6).
    double angle = shift * (360.0 / angles_n_);
    if (want == Sampling::EyeModel && geometry_.camera.direct_view) angle = -angle;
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
    v.set(torsion_, t, Status::Good, std::clamp(peak, 0.0, 1.0));
  }

 private:
  void resize(int rings, int angles) {
    rings_n_ = rings;
    angles_n_ = angles;
    const auto n = static_cast<std::size_t>(rings) * static_cast<std::size_t>(angles);
    pattern_.assign(n, kNoValue);
    reference_.assign(n, kNoValue);
    raw_.assign(static_cast<std::size_t>(angles), kNoValue);
    scratch_.assign(static_cast<std::size_t>(angles), 0.0f);
    kept_.assign(kKept, Kept{});
    for (auto& k : kept_) k.pattern.assign(n, kNoValue);
    reset();
    has_reference_ = false;
    decoded_reference_.reset();  // decoded again for the new size
  }

  /// The eye model and the reference, decoded when they change (a pointer compare otherwise).
  void read_models(ViewContext& v, Eye eye) {
    if (!v.models) return;
    const auto model = v.models->get("oi/model/eye");
    if (model.get() != decoded_eye_.get()) {
      decoded_eye_ = model;
      geometry_ok_ = false;
      if (model && model->values.contains(eye_key(eye))) {
        bool glints = false;
        geometry_ok_ = eye_geometry_from_model(model->values[eye_key(eye)], geometry_, mm_per_px_, glints) && !glints;
        if (geometry_ok_) axes_ = eye_camera_axes(geometry_.camera);
      }
    }
    const auto ref = v.models->get(kReferenceId);
    if (ref.get() == decoded_reference_.get()) return;
    decoded_reference_ = ref;
    has_reference_ = false;
    pending_ = false;
    if (!ref || !ref->values.contains(eye_key(eye))) return;
    const nlohmann::json& r = ref->values[eye_key(eye)];
    if (r.contains("pattern") && r.value("rings", 0) == rings_n_ && r.value("angles", 0) == angles_n_ &&
        r["pattern"].is_array() && r["pattern"].size() == reference_.size()) {
      for (std::size_t i = 0; i < reference_.size(); ++i) {
        reference_[i] = r["pattern"][i].is_number() ? r["pattern"][i].get<float>() : kNoValue;
      }
      reference_frame_ = r.value("frame", "image") == "eye" ? Sampling::EyeModel : Sampling::Image;
      has_reference_ = true;
    } else if (r.contains("from") && r.contains("to")) {
      pending_ = true;  // collected by the procedure: the patterns are in kept_
      pending_from_ = r.value("from", kNaN);
      pending_to_ = r.value("to", kNaN);
    }
  }

  /// The iris pattern of this frame into pattern_ (rings × angles, NaN where not usable).
  bool sample_pattern(const ViewContext& v, Sampling frame, double px, double py, double pupil_r, double iris_px,
                      double iris_mm) {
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
      // The eye's own left and up at zero torsion, turned as the eye is: the line of sight's Fick
      // rotation (the pupil axis's angles plus kappa, as the model reads gaze), then kappa's turn
      // from the line of sight to the pupil's axis. So the torsion found is about the line of sight,
      // as the eye's orientation has it; turning by the pupil axis's angles alone would leave about
      // kappa times the vertical angle in it.
      const double h = std::atan2(-d.y, d.x) + geometry_.kappa_h * kPi / 180;
      const double vv = std::asin(std::clamp(d.z, -1.0, 1.0)) + geometry_.kappa_v * kPi / 180;
      const auto turn = [&](Vec3 e) {
        e = rotate_y(e, geometry_.kappa_v * kPi / 180);
        e = rotate_z(e, geometry_.kappa_h * kPi / 180);
        e = rotate_y(e, -vv);
        return rotate_z(e, -h);
      };
      const Vec3 w0 = turn({0, 0, 1});
      // Made square to the pupil's measured axis (the model's kappa is an offset, nearly a turn).
      const double k = w0.x * d.x + w0.y * d.y + w0.z * d.z;
      w = {w0.x - k * d.x, w0.y - k * d.y, w0.z - k * d.z};
      const double wn = std::sqrt(w.x * w.x + w.y * w.y + w.z * w.z);
      if (!(wn > 0)) return false;
      w = {w.x / wn, w.y / wn, w.z / wn};
      u = {w.y * d.z - w.z * d.y, w.z * d.x - w.x * d.z, w.x * d.y - w.y * d.x};  // w × d: left, as y = z × x
      outer = kOuter * iris_mm / mm_per_px_ / g;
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
    const double da = 2 * kPi / angles_n_;
    for (int r = 0; r < rings_n_; ++r) {
      const double rho = inner + (outer - inner) * (r + 0.5) / rings_n_;
      for (int i = 0; i < angles_n_; ++i) {
        const Point q = ring_point(rho, i * da);
        raw_[static_cast<std::size_t>(i)] = sample_at(v.image, q.x, q.y);
      }
      filter_ring(&pattern_[static_cast<std::size_t>(r) * static_cast<std::size_t>(angles_n_)]);
    }
    return true;
  }

  /// Where the ring of radius rho meets the angle a, in the image, in the frame last sampled.
  [[nodiscard]] Point ring_point(double rho, double a) const {
    const double cp = std::cos(a), sp = std::sin(a);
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

  /// One ring: glints, lashes and outliers masked; minus its moving average around the ring.
  void filter_ring(float* out) {
    const int n = angles_n_;
    int valid = 0;
    for (int i = 0; i < n; ++i) {
      float& x = raw_[static_cast<std::size_t>(i)];
      if (!(x > 6.0f && x < 235.0f)) x = kNoValue;  // lashes and shadow; glints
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
  }

  /// The best shift (in samples, refined) of this frame's pattern against the reference, and its
  /// correlation. Returns how many samples are valid in this frame.
  int correlate(int max_shift, double& shift, double& peak) {
    max_shift = std::min(max_shift, kMaxShift);
    int valid = 0;
    for (float x : pattern_) valid += std::isfinite(x) ? 1 : 0;
    double best = -2;
    int best_s = 0;
    for (int s = -max_shift; s <= max_shift; ++s) {
      const double c = ncc(s);
      ncc_[static_cast<std::size_t>(s + max_shift)] = c;
      if (c > best) best = c, best_s = s;
    }
    shift = best_s;
    if (best_s > -max_shift && best_s < max_shift) {
      const double a = ncc_[static_cast<std::size_t>(best_s - 1 + max_shift)];
      const double c = ncc_[static_cast<std::size_t>(best_s + 1 + max_shift)];
      const double den = a - 2 * best + c;
      if (den < 0) shift += std::clamp(0.5 * (a - c) / den, -0.5, 0.5);
    }
    peak = best;
    return valid;
  }

  /// Normalized cross-correlation of this frame's pattern with the reference shifted by s samples
  /// (this frame's sample i against the reference's i − s), over the samples valid in both.
  double ncc(int s) const {
    const int n = angles_n_;
    double sc = 0, sr = 0, scc = 0, srr = 0, scr = 0;
    int count = 0;
    for (int r = 0; r < rings_n_; ++r) {
      const float* c = &pattern_[static_cast<std::size_t>(r) * static_cast<std::size_t>(n)];
      const float* ref = &reference_[static_cast<std::size_t>(r) * static_cast<std::size_t>(n)];
      for (int i = 0; i < n; ++i) {
        const float a = c[i], b = ref[((i - s) % n + n) % n];
        if (!std::isfinite(a) || !std::isfinite(b)) continue;
        sc += a, sr += b, scc += a * a, srr += b * b, scr += a * b;
        ++count;
      }
    }
    if (count < 16) return -1;
    const double vc = scc - sc * sc / count, vr = srr - sr * sr / count;
    if (!(vc > 0 && vr > 0)) return -1;
    return (scr - sc * sr / count) / std::sqrt(vc * vr);
  }

  /// Keeps this frame's pattern (at most one per kKeepEvery s), for a reference.
  void keep(double t, Sampling frame) {
    if (!std::isfinite(t) || (kept_count_ > 0 && t - last_kept_ < kKeepEvery && t >= last_kept_)) return;
    Kept& k = kept_[static_cast<std::size_t>(kept_next_)];
    k.t = t;
    k.frame = frame;
    std::copy(pattern_.begin(), pattern_.end(), k.pattern.begin());
    kept_next_ = (kept_next_ + 1) % kKept;
    kept_count_ = std::min(kept_count_ + 1, kKept);
    last_kept_ = t;
  }

  /// A reference collected by its procedure: the mean of the kept patterns of its frames, once the
  /// frames are all here; written into the model (rarely: when a reference is set).
  void complete_reference(ViewContext& v, Eye eye) {
    if (!pending_ || !v.models || !(last_kept_ >= pending_to_)) return;
    pending_ = false;
    int frames = 0;
    Sampling frame = Sampling::Image;
    std::vector<double> sum(pattern_.size(), 0.0);
    std::vector<int> count(pattern_.size(), 0);
    for (int k = 0; k < kept_count_; ++k) {
      const Kept& kp = kept_[static_cast<std::size_t>(k)];
      if (kp.t < pending_from_ || kp.t > pending_to_) continue;
      if (frames == 0) frame = kp.frame;
      if (kp.frame != frame) continue;
      ++frames;
      for (std::size_t i = 0; i < sum.size(); ++i) {
        if (std::isfinite(kp.pattern[i])) sum[i] += kp.pattern[i], ++count[i];
      }
    }
    if (frames < 3) return;  // the frames are gone (too long ago): the procedure must run again
    nlohmann::json pattern = nlohmann::json::array();
    for (std::size_t i = 0; i < sum.size(); ++i) {
      if (count[i] * 2 >= frames) pattern.push_back(sum[i] / count[i]);
      else pattern.push_back(nullptr);
    }
    const nlohmann::json values = {{"rings", rings_n_}, {"angles", angles_n_}, {"frame", sampling_name(frame)},
                                   {"from", pending_from_}, {"to", pending_to_}, {"frames", frames},
                                   {"pattern", std::move(pattern)}};
    const char* key = eye_key(eye);
    v.models->update(kReferenceId, [&](Model& m) {
      m.values[key] = values;
      m.source = "fitted";
      if (m.by.empty()) m.by = "torsion.reference: Set torsion reference";
      if (!std::isfinite(m.fitted_at)) m.fitted_at = now();
    });
  }

  struct Kept {
    double t = kNaN;
    Sampling frame = Sampling::Image;
    std::vector<float> pattern;
  };

  Param<int> rings_;
  Param<double> step_, max_, iris_mm_, iris_px_, min_quality_;
  In<out::PupilCenter> pupil_;
  In<out::PupilSize> size_;
  In<out::IrisEllipse> iris_;
  Out<out::TorsionAngle> torsion_;
  /// The frame last sampled in (sample_pattern), for ring_point: the ring and the spoke drawn.
  struct Ring {
    Sampling frame = Sampling::Image;
    double px = 0, py = 0;
    Vec3 d{}, u{}, w{};
  };
  Ring ring_;
  double ring_inner_ = 0, ring_outer_ = 0;

  int rings_n_ = 0, angles_n_ = 0;
  std::vector<float> pattern_, reference_, raw_, scratch_;
  static constexpr int kMaxShift = 180;          // 45° at 0.25° a sample
  std::array<double, 2 * kMaxShift + 1> ncc_{};  // the correlation at each shift
  std::vector<Kept> kept_;
  int kept_count_ = 0, kept_next_ = 0;
  double last_kept_ = -1e300;

  std::shared_ptr<const Model> decoded_eye_, decoded_reference_;
  bool geometry_ok_ = false;
  EyeGeometry geometry_;
  EyeCameraAxes axes_{};
  double mm_per_px_ = 0;
  bool has_reference_ = false;
  Sampling reference_frame_ = Sampling::Image;
  bool pending_ = false;
  double pending_from_ = kNaN, pending_to_ = kNaN;
};

/// Set torsion reference (PLUGINS-SPEC 8.5.1): one target at the center; the model it fits says
/// which frames each eye was collected over, and the torsion step completes it with the pattern.
class TorsionReference : public CalibrationPlugin {
 public:
  [[nodiscard]] std::string name() const override { return "torsion.reference"; }

  void declare(Declarations& d) override {
    d.describe("Torsion reference", "Sets zero torsion, from one look at the center",
               "Sets what zero torsion is: the subject looks at the center target, and the torsion step keeps the "
               "iris pattern it sees then as the reference. Use it with Torsion (iris pattern).",
               "PLUGINS-SPEC 8.5.1. One target at the center; the model oi/model/torsion_reference first holds the "
               "time span each eye was collected over; the torsion step averages its patterns of those frames into it.");
    Settings& s = d.settings();
    settle_ = Param<double>{s.declare_double(d.prefix() + "settle", 0.6, 0.05, 5, "s",
                                             "After the target appears, time for the eye to get there before collecting.")};
    collect_ = Param<double>{s.declare_double(d.prefix() + "collect", 1.0, 0.1, 10, "s",
                                              "Collected: the reference is the mean of these frames' patterns.")};
    center_ = d.require<out::PupilCenter>("Which eyes were tracked while collecting.");
    d.procedure({"reference",
                 "Set torsion reference",
                 "One look at the center target.",
                 {{"oi/pupil/center", "At the target."}, {"oi/model/camera", "The rig: the screen the center target is on."}},
                 {{kReferenceId, "The frames to take the iris pattern from, per eye; the torsion step adds the pattern."}}});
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

  FitResult fit(const std::string&, const std::vector<TaggedSample>& samples, const ModelStore&,
                const SettingsSnapshot&) override {
    FitResult r;
    Model m;
    m.id = kReferenceId;
    m.source = "fitted";
    m.by = "torsion.reference: Set torsion reference";
    m.fitted_at = now();
    m.values = nlohmann::json::object();
    std::string summary;
    for (Eye e : kEyes) {
      double from = kNaN, to = kNaN;
      int n = 0;
      for (const auto& t : samples) {
        const SampleBlock& b = *t.sample;
        const int view = b.layout().view_of(e);
        if (view < 0 || !b.get(center_, view).good()) continue;
        const double ts = b.info.views[static_cast<std::size_t>(view)].hw_timestamp;
        if (!std::isfinite(ts)) continue;
        from = std::isfinite(from) ? std::min(from, ts) : ts;
        to = std::isfinite(to) ? std::max(to, ts) : ts;
        ++n;
      }
      if (n < 3) continue;
      m.values[eye_key(e)] = {{"from", from}, {"to", to}, {"collected", n}};
      summary += std::string(summary.empty() ? "" : ", ") + eye_key(e) + " eye (" + std::to_string(n) + " frames)";
    }
    if (summary.empty()) {
      r.message = "no eye was tracked at the target";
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
};

}  // namespace

void register_torsion_stages() {
  StageRegistry::instance().add({"torsion.iris", "Torsion from the iris pattern, against a reference looking straight ahead.",
                                 [] { return std::make_unique<TorsionIrisStage>(); }});
  CalibrationRegistry::instance().add({"torsion.reference", "Sets the torsion reference: one look at the center target.",
                                       [] { return std::make_unique<TorsionReference>(); }});
}

}  // namespace oi
