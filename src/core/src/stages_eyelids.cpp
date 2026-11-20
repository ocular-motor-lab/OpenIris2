// The eyelids for infrared cameras (PLUGINS-SPEC 24): eyelids.edges.
//
// Per frame and view, for each lid, a band of columns across the iris, centered on the pupil's
// column (the last reliable pupil when a blink loses it). Lashes run roughly up and down and the
// lid's margin side to side, so a closing along each row removes the lashes and keeps the margin;
// then the band is smoothed sideways. In each column, the candidates for the margin: a rise from the
// iris toward the skin, and a thin dark valley darker than the iris (in infrared the upper margin
// is a dark line along the top of the iris, with the lashes above it). The lid is the arch most
// columns agree on (every triplet of candidates spread across the columns proposes one), the
// innermost of the strong ones; leaving last frame's lid takes at least as much support as
// staying. The first step written on the window of the past (PLUGINS-SPEC 23.3): the last reliable
// pupil, the pupil's usual size and last frame's lids come from the samples before this one. The
// eye's corners are held as the median of where the lids met over 2 s, kept by the step itself
// (where they met isn't a measure); each lid is then given by the corners and its extreme.
//
// On the eye model (PLUGINS-SPEC 24.10), when a calibration fitted it or a person placed it: the
// lids' margins lie on a sphere around the eye's center of rotation, a little bigger than the globe,
// and the eye's corners are two points on it, fixed on the head. Each lid goes from corner to
// corner on that sphere, rising toward its peak as a quarter sine to a power (its fullness), the
// peak over where the eye points (by how much, and offset by how much, found once with the
// fullness: a lid drapes over the cornea), so a lid is one number a frame, the elevation of its
// peak as seen from the eye's center. Each
// candidate gives the lid through it at once; the one most columns agree on wins, as with the
// arches. The corners come with the model when a person placed them; otherwise the step finds them
// (and the sphere's radius) over the first seconds, roughly, as what best explains the free arches
// of many frames, a step of the search a frame; each lid's form the same way.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <vector>

#include "openiris/calibration.hpp"
#include "openiris/eye_model.hpp"
#include "openiris/globe.hpp"
#include "openiris/pipeline.hpp"
#include "openiris/rig.hpp"

namespace oi {

namespace {

constexpr int kColumns = 16;
constexpr int kMaxCandidates = 6;
constexpr double kSpan = 0.45;     // columns across ±0.45 iris radii around the pupil's column
constexpr double kSpanModel = 0.9;  // while the corners are found: ±0.9 iris radii, more of each lid
constexpr double kReach = 1.7;     // each band reaches 1.7 iris radii outward
constexpr double kStart = 0.5;     // from half an iris radius on the far side of the pupil's center
constexpr double kRise = 0.3;      // a rise passes the iris's level plus 0.3 of the way to the skin's
constexpr int kMinAgree = 6;       // columns that must agree on a lid
constexpr double kKeep = 0.75;     // curves within this fraction of the best count compete on place
constexpr int kMaxHypotheses = 6000;
constexpr double kPastMs = 2000;   // the window of the past: the eye's corners over the last 2 s
constexpr int kMedianSamples = 200;  // the past's medians use at most this many samples
// Sizes tuned on the sample videos (an iris radius of about 72 px), scaled with the iris.
constexpr double kRefIris = 72.0;

double median_of(std::vector<double>& v) {
  if (v.empty()) return kNaN;
  const auto mid = v.begin() + static_cast<std::ptrdiff_t>(v.size() / 2);
  std::nth_element(v.begin(), mid, v.end());
  return *mid;
}

/// A lid as an arch in its band's frame: the outward offset from the pupil's center at u px from the
/// pupil's column, s(u) = a + b u + c u².
struct Arch {
  double a = kNaN, b = 0, c = 0;
  [[nodiscard]] bool found() const { return std::isfinite(a); }
  [[nodiscard]] double at(double u) const { return a + b * u + c * u * u; }
};

/// A candidate lid and how many columns agree with it.
struct Hyp {
  Arch arch;
  int agree = 0;
};
double place(const Hyp& h) { return h.arch.a; }  // its outward offset at the pupil's column

/// The pick among candidate lids, by their outward offset at the pupil's column (`place`) and
/// their support: the innermost of the strong ones (whatever lies outward of the margin is lid and
/// lashes), last frame's lid breaking near-ties; leaving last frame's lid takes at least as much
/// support as staying. -1 if none is strong enough.
template <class H>
int choose(const std::vector<H>& hyps, double prev, double stay_px, double slack) {
  int best = 0;
  for (const auto& h : hyps) best = std::max(best, h.agree);
  if (best < kMinAgree) return -1;
  const double keep = std::max<double>(kMinAgree, kKeep * best);
  double inner = std::numeric_limits<double>::infinity();
  for (const auto& h : hyps) {
    if (h.agree >= keep) inner = std::min(inner, place(h));
  }
  int pick = -1;
  for (int i = 0; i < static_cast<int>(hyps.size()); ++i) {
    const auto& h = hyps[static_cast<std::size_t>(i)];
    if (h.agree < keep || place(h) > inner + slack) continue;
    if (pick < 0) {
      pick = i;
      continue;
    }
    const auto& p = hyps[static_cast<std::size_t>(pick)];
    const bool closer = std::isfinite(prev) ? std::abs(place(h) - prev) < std::abs(place(p) - prev) : place(h) < place(p);
    if (closer) pick = i;
  }
  if (pick < 0) return -1;
  if (std::isfinite(prev) && std::abs(place(hyps[static_cast<std::size_t>(pick)]) - prev) > stay_px) {
    int stay = -1;
    for (int i = 0; i < static_cast<int>(hyps.size()); ++i) {
      const auto& h = hyps[static_cast<std::size_t>(i)];
      if (std::abs(place(h) - prev) <= stay_px && (stay < 0 || h.agree > hyps[static_cast<std::size_t>(stay)].agree)) stay = i;
    }
    if (stay >= 0 && hyps[static_cast<std::size_t>(stay)].agree >= kMinAgree &&
        hyps[static_cast<std::size_t>(stay)].agree >= hyps[static_cast<std::size_t>(pick)].agree) {
      pick = stay;
    }
  }
  return pick;
}

// ---- The lids on the eye model (PLUGINS-SPEC 24.10) ----

constexpr double kDeg = 3.14159265358979323846 / 180.0;
// The lids' sphere starts at the cornea's apex (EyeShape::apex_mm, the eye model's): found between
// these shares of it (12 and 16 mm in the typical eye), pulled toward it this much (px² per point and
// mm²).
constexpr double kLidSphereLow = 0.89, kLidSphereHigh = 1.19;
constexpr double kLidSphereWeight = 0.05;
constexpr int kFitFrames = 40;       // frames whose free arches the corners are found from
constexpr int kFitPoints = 8;        // points per lid and frame
constexpr double kFitGap = 0.05;     // s between the frames kept: 2 s of them at least
constexpr int kFitIterations = 400;  // the search's limit
constexpr int kFitTries = 3;         // tries before the free arches stay
constexpr double kFullness = 0.7;    // each lid's fullness until it's found: the rendered eyes'
constexpr double kPeakMin = 0.15, kPeakMax = 0.85;  // where along a lid its peak may be (0, 1: the corners)
constexpr double kPeakOffsetMax = 15.0;  // deg: a lid's peak from where the eye points, at most
constexpr double kPeakFollowMax = 1.0;   // how far a lid's peak follows the eye sideways, at most (1: all the way)
constexpr double kFullnessMin = 0.3, kFullnessMax = 1.2;

struct V3 {
  double x = 0, y = 0, z = 0;
};
V3 operator+(const V3& a, const V3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V3 operator*(double s, const V3& a) { return {s * a.x, s * a.y, s * a.z}; }
double dot(const V3& a, const V3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
double norm(const V3& a) { return std::sqrt(dot(a, a)); }
V3 v3(const Vec3& a) { return {a.x, a.y, a.z}; }
/// A direction's Fick angles (deg; h to the subject's right, v up), head frame (x forward, y left,
/// z up).
void fick_of(const V3& d, double& h, double& v) {
  h = std::atan2(-d.y, d.x) / kDeg;
  v = std::asin(std::clamp(d.z / norm(d), -1.0, 1.0)) / kDeg;
}

/// The eye as its model sees it (PLUGINS-SPEC 8.5): head-frame millimeters from the center of
/// rotation to image pixels, orthographically.
struct ModelView {
  double cx = 0, cy = 0, ppm = 0;  // the center of rotation in the image; px per mm
  V3 right, down, toward;          // the image's axes in the head frame, and toward the camera
  [[nodiscard]] Point image(const V3& p) const { return {cx + ppm * dot(p, right), cy + ppm * dot(p, down)}; }
  /// The point of a sphere of radius `rho` around the center that shows at (x, y), on the side
  /// facing the camera. False beyond the sphere's outline.
  bool onto(double x, double y, double rho, V3& p) const {
    const double a = (x - cx) / ppm, b = (y - cy) / ppm;
    const double q = rho * rho - a * a - b * b;
    if (!(q >= 0)) return false;
    p = a * right + b * down + std::sqrt(q) * toward;
    return true;
  }
};

/// A lid's shape between the corners: its fullness p (1 a sine; below 1 fuller near the corners:
/// the rendered eyes draw theirs with 0.7), found once for each lid, and where along it its peak
/// is this frame, s0 (0 at one corner, 1 at the other): over where the eye points, since the lid
/// drapes over the cornea, plus an offset found once for each lid.
struct LidForm {
  double p = kFullness;
  double s0 = 0.5;
};

/// The lids on the eye model: on a sphere of radius `rho` around the center of rotation, through
/// the eye's corners, a (showing left of b in the image) and b, given by their Fick angles (deg).
/// Along a lid, s goes from 0 at a to 1 at b: its azimuth evenly from corner to corner, and its
/// elevation from the line joining the corners' toward its peak's, m, at s0, rising from each
/// corner as a quarter sine to the power p. m is the lid's one number a frame, the elevation of its
/// peak as seen from the eye's center (deg).
struct LidShape {
  double ha = 0, va = 0, hb = 0, vb = 0, rho = 0;
  [[nodiscard]] double base(double s) const { return va + (vb - va) * s; }
  /// How far toward the peak the lid has risen at s: 0 exactly at both corners, 1 at the peak.
  [[nodiscard]] static double weight(double s, const LidForm& f) {
    const double u = s <= f.s0 ? s / f.s0 : (1.0 - s) / (1.0 - f.s0);
    return std::pow(std::max(0.0, std::sin(0.5 * 3.14159265358979323846 * std::clamp(u, 0.0, 1.0))), f.p);
  }
  [[nodiscard]] V3 point(double s, double m, const LidForm& f) const {
    const double b = base(s);
    return rho * v3(fick_direction(ha + (hb - ha) * s, b + (m - b) * weight(s, f)));
  }
  /// Where along the lid azimuth h is (deg), within the peak's bounds.
  [[nodiscard]] double s_at(double h) const {
    return std::abs(hb - ha) > 1e-6 ? std::clamp((h - ha) / (hb - ha), kPeakMin, kPeakMax) : 0.5;
  }
  /// The lid through the image point (x, y): its peak's elevation m, and how many px the point
  /// moves in the image per degree of m (`sens`; with `exact` false, as if the image showed the
  /// sphere's elevation without foreshortening). False off the sphere, or too near a corner.
  bool through(const ModelView& mv, double x, double y, const LidForm& f, double& m, double& sens, bool exact) const {
    V3 q;
    if (!mv.onto(x, y, rho, q) || !(std::abs(hb - ha) > 1e-6)) return false;
    double h = 0, v = 0;
    fick_of(q, h, v);
    const double s = (h - ha) / (hb - ha);
    if (!(s > 0.03 && s < 0.97)) return false;
    const double w = weight(s, f), b = base(s);
    m = b + (v - b) / w;
    if (exact) {
      const Point i1 = mv.image(q), i2 = mv.image(rho * v3(fick_direction(h, v + 0.05)));
      sens = std::hypot(i2.x - i1.x, i2.y - i1.y) / 0.05 * w;
    } else {
      sens = rho * mv.ppm * kDeg * w;
    }
    return std::isfinite(m) && sens > 0;
  }
  /// Where the lid with middle m shows in image column x: its point there, by Newton's method along
  /// it. False where the column misses it.
  bool y_at(const ModelView& mv, double m, const LidForm& f, double x, double& y) const {
    const double xa = mv.image(point(0, m, f)).x, xb = mv.image(point(1, m, f)).x;
    if (!(xb - xa > 1e-6) || x < xa || x > xb) return false;
    double s = (x - xa) / (xb - xa);
    for (int it = 0; it < 6; ++it) {
      const double f0 = mv.image(point(s, m, f)).x - x;
      if (std::abs(f0) < 0.01) break;
      const double ds = s < 0.5 ? 1e-4 : -1e-4;
      const double d = (mv.image(point(s + ds, m, f)).x - x - f0) / ds;
      if (!(std::abs(d) > 1e-9)) break;
      s = std::clamp(s - f0 / d, 0.0, 1.0);
    }
    y = mv.image(point(s, m, f)).y;
    return true;
  }
  /// The lid in the image from corner a to corner b: n + 1 points, closer together near the
  /// corners, where a full lid turns most.
  void arc(const ModelView& mv, double m, const LidForm& f, int n, Point* out) const {
    for (int i = 0; i <= n; ++i) {
      out[i] = mv.image(point(0.5 - 0.5 * std::cos(3.14159265358979323846 * i / n), m, f));
    }
  }
};

/// A lid on the eye model and how many columns agree with it.
struct GlobeHyp {
  double m = 0;  // its peak's elevation, deg
  double a = 0;  // its outward offset at the pupil's column, px
  int agree = 0;
};
double place(const GlobeHyp& h) { return h.a; }

/// One frame's free arches, kept for fitting the lids' shape: a few points of each lid, px.
struct FitFrame {
  std::array<std::array<Point, kFitPoints>, 2> pts{};
  std::array<int, 2> n{0, 0};
  double h_eye = 0;  // where the eye pointed (its pupil's axis, azimuth, deg)
};

class EyelidsEdgesStage : public Stage {
 public:
  [[nodiscard]] std::string name() const override { return "eyelids.edges"; }

  void declare(Declarations& d) override {
    d.describe("Eyelids (infrared)", "The lids and the eye's opening, for infrared cameras",
               "Where the upper and lower lids are, how open the eye is, and the eye's corners, on infrared eye "
               "cameras, through lashes and blinks, fast enough for every frame at 1000 Hz. The lids must be in the "
               "picture: a window cropped around the pupil leaves them out.",
               "PLUGINS-SPEC 24. Bands of 16 columns across ±0.45 iris radii around the pupil's column; a closing "
               "along each row (wider than a lash) and sideways smoothing; per column the candidates (a rise to the "
               "skin, a dark valley darker than the iris); the arch most columns agree on, within a lid's curvature, "
               "the innermost of the strong ones; leaving last frame's lid needs as much support as staying. Reads "
               "2 s of the past: the last reliable pupil, the pupil's usual size, last frame's lids. The eye's corners "
               "held as the median of where the lids met over 2 s; each lid then the parabola through the corners and "
               "its extreme. Sizes scale with the iris (oi/iris/ellipse, else "
               "2.4 pupil radii).");
    (void)d.require<out::Image>("The eye's image: the lids' edges.");
    pupil_ = d.require<out::PupilCenter>("Where the bands are placed: on the pupil's column.");
    size_ = d.require<out::PupilSize>("The iris's size, 2.4 pupil radii, without an iris step; a pupil much smaller "
                                      "than usual isn't trusted (a lid over it).");
    glints_ = d.can_use<out::Glints>("Glints in the bands are masked.");
    iris_ = d.can_use<out::IrisEllipse>("The iris's size, when a step gives it.");
    opening_ = d.provide<out::EyelidsOpening>("The lids at the pupil's column, and the opening.");
    landmarks_ = d.provide<out::EyelidsLandmarks>(
        "The eye's corners (held as the median of where the lids met over the last 2 s) and the lids' highest and "
        "lowest points: three points give each lid's parabola.");
    outline_ = d.provide<out::EyelidsOutline>("Both lids between the corners, each the parabola through them and its extreme.");
    d.reads_past(kPastMs, "The last reliable pupil (a blink loses it), the pupil's usual size over 2 s, and last "
                          "frame's lids.");
    // The eye model where the globe is now (PLUGINS-SPEC 8.12 part 4).
    head_.declare(d, "With an eye model a calibration fitted or a person placed: each lid on a sphere around the eye, "
                     "through the eye's corners (placed with the model, else found), one number a frame, and in degrees "
                     "(PLUGINS-SPEC 24.10).");
    d.overlay({.kind = OverlayMark::Kind::Outline, .output = "oi/eyelids/outline", .field = "outline", .color = 0xF5A524FFu});
    d.overlay({.kind = OverlayMark::Kind::Cross, .output = "oi/eyelids/landmarks", .field = "inner_corner", .color = 0xF5A524FFu});
    d.overlay({.kind = OverlayMark::Kind::Cross, .output = "oi/eyelids/landmarks", .field = "outer_corner", .color = 0xF5A524FFu});
  }

  void reset() override {
    iris_level_ = kNaN;
    skin_level_ = {kNaN, kNaN};
    last_time_ = kNaN;
    corner_next_ = corner_count_ = 0;
  }

  void process(ViewContext& v) override {
    read_model(v);
    place_model(v);
    if (fit_phase_ == FitPhase::Starting || fit_phase_ == FitPhase::Searching) fit_step();
    const Past& past = v.past;
    // How often the past's medians look: at most kMedianSamples samples.
    const int stride = std::max(1, past.count() / kMedianSamples);

    // The pupil's usual size, over the window: a pupil much smaller is a lid over it (or a wrong one).
    std::vector<double>& diam = scratch_;
    diam.clear();
    const auto size_now = v.get(size_);
    if (size_now.good() && std::isfinite(size_now->diameter)) diam.push_back(size_now->diameter);
    for (int k = 1; k <= past.count(); k += stride) {
      const auto s = past.at(k)->get(size_, v.view);
      if (s.good() && std::isfinite(s->diameter)) diam.push_back(s->diameter);
    }
    const double usual_d = median_of(diam);
    auto reliable = [&](const Output<out::PupilCenter>& c, const Output<out::PupilSize>& s) {
      if (!c.good() || !s.good() || !std::isfinite(s->diameter)) return false;
      const double q = c.header->quality;
      if (std::isfinite(q) && q < 0.5) return false;
      return !std::isfinite(usual_d) || s->diameter >= std::sqrt(0.5) * usual_d;
    };
    // Where the bands go: this frame's pupil, or the last reliable one in the window.
    const auto center_now = v.get(pupil_);
    const bool reliable_now = reliable(center_now, size_now);
    double cx = kNaN, cy = kNaN;
    if (reliable_now) {
      cx = center_now->center.x;
      cy = center_now->center.y;
    } else {
      for (int k = 1; k <= past.count(); ++k) {
        const SampleBlock* b = past.at(k);
        const auto c = b->get(pupil_, v.view);
        if (reliable(c, b->get(size_, v.view))) {
          cx = c->center.x;
          cy = c->center.y;
          break;
        }
      }
    }
    if (!std::isfinite(cx) || !std::isfinite(usual_d)) {
      v.write(opening_, Status::NoPupil);
      return;
    }
    double ri = 2.4 * usual_d / 2.0;
    if (const auto iris = v.get(iris_); iris.good() && std::isfinite(iris->ellipse.major) && iris->ellipse.major > 0) {
      ri = iris->ellipse.major / 2.0;  // full lengths (SPEC 10.4)
    }
    if (!(ri >= 8.0)) {
      v.write(opening_, Status::Failed);
      return;
    }
    const double rp = usual_d / 2.0;
    const double sc = ri / kRefIris;
    const int strip = std::max(3, static_cast<int>(std::lround(5 * sc)) | 1);
    const int close = std::max(3, static_cast<int>(std::lround(9 * sc)) | 1);
    const int smooth = std::max(3, static_cast<int>(std::lround(7 * sc)) | 1);
    const int edge_w = std::max(3, static_cast<int>(std::lround(6 * sc)));
    const double tol = std::max(1.0, 3.0 * sc);
    const double stay_px = std::max(2.0, 6.0 * sc);
    const double slack = std::max(1.5, 4.0 * sc);

    // The pixels: the frame's ROI bounds every read.
    const Frame& f = *v.image.frame;
    const Rect& roi = f.info().roi;
    auto px = [&](int x, int y) {
      x = std::clamp(x, roi.x, roi.x + roi.width - 1);
      y = std::clamp(y, roi.y, roi.y + roi.height - 1);
      return static_cast<float>(v.image.at(x, y));
    };

    // The iris's level, beside the pupil (rarely under a lid), when the pupil is reliable.
    const double t = v.now;
    const double dt = std::isfinite(t) && std::isfinite(last_time_) && t > last_time_ ? t - last_time_
                                                                                       : (v.period > 0 ? v.period : 0.01);
    last_time_ = t;
    const double alpha = std::clamp(dt / 1.0, 0.0, 1.0);  // levels: a running mean over about a second
    if (reliable_now) {
      std::vector<double>& row = scratch_;
      row.clear();
      for (int y = static_cast<int>(cy) - 3; y <= static_cast<int>(cy) + 3; ++y) {
        for (int x = static_cast<int>(cx - 0.8 * ri); x < static_cast<int>(cx - rp - 6); ++x) row.push_back(px(x, y));
        for (int x = static_cast<int>(cx + rp + 6); x < static_cast<int>(cx + 0.8 * ri); ++x) row.push_back(px(x, y));
      }
      if (!row.empty()) {
        const double m = median_of(row);
        iris_level_ = std::isfinite(iris_level_) ? iris_level_ + alpha * (m - iris_level_) : m;
      }
    }

    // One band for both lids: rows from 1.7 iris radii above the pupil to 1.7 below, columns across it.
    std::array<double, kColumns> u{};
    std::array<int, kColumns> xc{};
    for (int k = 0; k < kColumns; ++k) {
      u[static_cast<std::size_t>(k)] = (k - (kColumns - 1) / 2.0) / ((kColumns - 1) / 2.0) * (model_ok_ && fit_phase_ == FitPhase::Collecting ? kSpanModel : kSpan) * ri;
      xc[static_cast<std::size_t>(k)] = static_cast<int>(std::lround(cx + u[static_cast<std::size_t>(k)]));
    }
    // The columns' pixels, and either side what the closing and the smoothing reach (read from the
    // image, so the filters need no padding: each output uses real neighbors).
    const int hc = close / 2, hs = smooth / 2;
    const int xa = xc[0] - strip / 2;                // the first pixel a column averages
    const int xb = xc[kColumns - 1] + strip / 2;     // the last
    const int read0 = xa - 2 * hc - hs;
    const int nr = (xb + 2 * hc + hs) - read0 + 1;   // pixels read per row
    const int y0 = static_cast<int>(std::floor(cy - kReach * ri)) - 1;
    const int y1 = static_cast<int>(std::ceil(cy + kReach * ri)) + 1;
    const int bh = y1 - y0 + 1;
    raw_.resize(static_cast<std::size_t>(nr));
    dil_.resize(static_cast<std::size_t>(nr));
    ero_.resize(static_cast<std::size_t>(nr));
    colmean_.resize(static_cast<std::size_t>(bh * kColumns));
    // Glints: boxes filled with the row's darkest pixel, so they aren't taken for skin.
    std::array<Rect, 8> glints{};
    int n_glints = 0;
    if (const auto g = v.get(glints_); g.good()) {
      for (int i = 0; i < g->glints.count && i < 8; ++i) {
        const auto& gi = g->glints.items[static_cast<std::size_t>(i)];
        if (!std::isfinite(gi.position.x)) continue;
        const int r = static_cast<int>(std::ceil(std::isfinite(gi.size) ? gi.size : 5.0)) + 2;
        glints[static_cast<std::size_t>(n_glints++)] = Rect{static_cast<int>(gi.position.x) - r,
                                                            static_cast<int>(gi.position.y) - r, 2 * r + 1, 2 * r + 1};
      }
    }
    const int rx0 = roi.x, rx1 = roi.x + roi.width - 1;  // the frame's ROI: x is clamped to it
    const bool inside = read0 >= rx0 && read0 + nr - 1 <= rx1;
    std::uint8_t* raw = raw_.data();
    std::uint8_t* dil = dil_.data();
    std::uint8_t* ero = ero_.data();
    const int nd = nr - close + 1;      // after the dilation (its sample i is centered at read0 + i + hc)
    const int ne = nd - close + 1;      // after the erosion (centered at read0 + i + 2 hc)
    const int ns = ne - smooth + 1;     // after the smoothing (centered at read0 + i + 2 hc + hs)
    smooth_sum_.resize(static_cast<std::size_t>(ns));
    for (int r = 0; r < bh; ++r) {
      const int y = std::clamp(y0 + r, roi.y, roi.y + roi.height - 1);
      const std::uint8_t* row = f.row(y - roi.y) - roi.x;  // indexed by sensor x
      if (inside) {
        std::copy(row + read0, row + read0 + nr, raw);
      } else {
        for (int i = 0; i < nr; ++i) raw[i] = row[std::clamp(read0 + i, rx0, rx1)];
      }
      for (int gk = 0; gk < n_glints; ++gk) {
        const Rect& gr = glints[static_cast<std::size_t>(gk)];
        if (y < gr.y || y >= gr.y + gr.height) continue;
        const std::uint8_t dark = *std::min_element(raw, raw + nr);
        for (int x = std::max(gr.x, read0); x < std::min(gr.x + gr.width, read0 + nr); ++x) raw[x - read0] = dark;
      }
      // Lashes out: a closing along the row (the largest of `close` pixels, then the smallest of those).
      std::copy(raw, raw + nd, dil);
      for (int j = 1; j < close; ++j) {
        for (int i = 0; i < nd; ++i) dil[i] = std::max(dil[i], raw[i + j]);
      }
      std::copy(dil, dil + ne, ero);
      for (int j = 1; j < close; ++j) {
        for (int i = 0; i < ne; ++i) ero[i] = std::min(ero[i], dil[i + j]);
      }
      // Smoothed sideways (sums of `smooth` pixels, sm[i] centered at read0 + i + 2 hc + hs), then
      // each column the mean of its strip.
      int* sm = smooth_sum_.data();
      int run = 0;
      for (int i = 0; i < smooth; ++i) run += ero[i];
      for (int i = 0; i < ns; ++i) {
        sm[i] = run;
        if (i + smooth < ne) run += ero[i + smooth] - ero[i];
      }
      float* cm = &colmean_[static_cast<std::size_t>(r * kColumns)];
      for (int k = 0; k < kColumns; ++k) {
        const int first = xc[static_cast<std::size_t>(k)] - strip / 2 - (read0 + 2 * hc + hs);  // into sm
        int sum = 0;
        for (int i = 0; i < strip; ++i) sum += sm[first + i];
        cm[k] = static_cast<float>(sum) / static_cast<float>(strip * smooth);
      }
    }

    // Each lid: its profiles from the pupil outward, its candidates, the arch they agree on (or, on
    // the eye model, the lid through the corners they agree on).
    const int off0 = static_cast<int>(kStart * ri);
    const int len = off0 + static_cast<int>(kReach * ri);
    const bool globe = model_ok_ && shape_ok_;
    const bool collecting = model_ok_ && fit_phase_ == FitPhase::Collecting;
    if (model_ok_) {  // each lid's peak over where the eye points: its pupil's axis, horizontally
      Vec3 axis;
      h_eye_ = eye_pupil_axis(geom_, cx, cy, axis) ? std::atan2(-axis.y, axis.x) * 180.0 / 3.14159265358979323846 : 0.0;
      for (std::size_t i = 0; i < 2; ++i) {
        form_[i] = LidForm{fullness_[i], shape_.s_at(peak_follow_[i] * h_eye_ + peak_offset_[i])};
      }
    }
    std::array<Arch, 2> arches{};
    std::array<double, 2> middle{kNaN, kNaN};  // on the eye model: each lid's peak's elevation
    std::array<double, 2> agreement{0, 0}, free_agreement{0, 0};
    for (int li = 0; li < 2; ++li) {
      const int sgn = li == 0 ? -1 : 1;  // the upper lid is up the image
      prof_.assign(static_cast<std::size_t>(kColumns * len), 0.0f);
      std::vector<double>& vals = scratch_;
      vals.clear();
      const int ycenter = static_cast<int>(std::lround(cy));
      for (int s = 0; s < len; ++s) {
        const int r = std::clamp(ycenter + sgn * (s - off0) - y0, 0, bh - 1);
        const float* cm = &colmean_[static_cast<std::size_t>(r * kColumns)];
        for (int k = 0; k < kColumns; ++k) {
          prof_[static_cast<std::size_t>(k * len + s)] = cm[k];
          if (s % 2 == 0) vals.push_back(cm[k]);
        }
      }
      // Only rows the camera sends count (but its last ones, which repeat beyond): a lid outside the window
      // isn't there to find.
      const int y_lo = roi.y + 1, y_hi = roi.y + roi.height - 2;
      int s_lo = len, s_hi = -1;
      for (int s = 0; s < len; ++s) {
        const int y = ycenter + sgn * (s - off0);
        if (y >= y_lo && y <= y_hi) {
          s_lo = std::min(s_lo, s);
          s_hi = std::max(s_hi, s);
        }
      }
      // The skin's level: in infrared the lid's skin is usually brighter than the iris (high in the
      // band); where it's darker, the lid is found as a fall instead of a rise.
      if (reliable_now && !vals.empty()) {
        const auto at95 = vals.begin() + static_cast<std::ptrdiff_t>(0.95 * static_cast<double>(vals.size() - 1));
        std::nth_element(vals.begin(), at95, vals.end());
        double sk = *at95;
        // The band's outer part (beyond 1.2 iris radii) is lid: when it's darker than the iris, the
        // skin is dark.
        std::vector<double>& outer = scratch2_;
        outer.clear();
        for (int s = std::max(s_lo, off0 + static_cast<int>(1.2 * ri)); s <= s_hi; ++s) {
          for (int k = 0; k < kColumns; ++k) outer.push_back(prof_[static_cast<std::size_t>(k * len + s)]);
        }
        if (!outer.empty() && std::isfinite(iris_level_)) {
          const double om = median_of(outer);
          if (om < iris_level_) sk = om;
        }
        skin_level_[static_cast<std::size_t>(li)] =
            std::isfinite(skin_level_[static_cast<std::size_t>(li)])
                ? skin_level_[static_cast<std::size_t>(li)] + alpha * (sk - skin_level_[static_cast<std::size_t>(li)])
                : sk;
      }
      const double iris_l = iris_level_;
      const double skin_l = skin_level_[static_cast<std::size_t>(li)];
      if (!std::isfinite(iris_l) || !std::isfinite(skin_l) || std::abs(skin_l - iris_l) < 4.0 || s_hi < s_lo) continue;
      const double dir = skin_l > iris_l ? 1.0 : -1.0;  // toward the skin: brighter (a rise) or darker
      const double span = std::abs(skin_l - iris_l);
      const double level = iris_l + dir * kRise * span;
      // The pupil's own edge isn't a lid (a lid over the pupil cuts it inside its circle).
      const double rp_now = reliable_now ? size_now->diameter / 2.0 : rp;
      const double edge_tol = std::max(2.0, 0.1 * rp_now);

      // Candidates per column, as outward offsets (px) from the pupil's center.
      std::array<std::array<double, kMaxCandidates>, kColumns> cand{};
      std::array<int, kColumns> n_cand{};
      for (int k = 0; k < kColumns; ++k) {
        const float* p = &prof_[static_cast<std::size_t>(k * len)];
        int& n = n_cand[static_cast<std::size_t>(k)];
        const double uk = u[static_cast<std::size_t>(k)];
        auto add = [&](double s) {
          const double off = s - off0;
          if (std::abs(std::hypot(uk, off) - rp_now) < edge_tol) return;  // on the pupil's circle
          if (n < kMaxCandidates) cand[static_cast<std::size_t>(k)][static_cast<std::size_t>(n++)] = off;
        };
        const int a = std::max(5, s_lo), b = std::min(len - 5, s_hi);
        for (int s = a; s < b; ++s) {  // past the level toward the skin's, with a real step
          const double prev_v = dir * (p[s - 1] - level), here_v = dir * (p[s] - level);
          if (prev_v < 0 && here_v >= 0 &&
              dir * (p[std::min(len - 1, s + edge_w)] - p[std::max(0, s - edge_w)]) >= 0.25 * span) {
            add(s - 1 + (level - p[s - 1]) / (p[s] - p[s - 1]));
          }
        }
        const double darkest = std::min(iris_l, skin_l);
        for (int s = std::max(edge_w, s_lo); s < std::min(len - edge_w - 1, s_hi); ++s) {  // a thin dark valley
          if (!(p[s] < p[s - 1] && p[s] <= p[s + 1] && p[s] < darkest - 0.1 * span)) continue;
          float lmax = p[s - 1], rmax = p[s + 1];
          for (int i = 1; i <= edge_w; ++i) {
            lmax = std::max(lmax, p[s - i]);
            rmax = std::max(rmax, p[s + i]);
          }
          if (std::min(lmax, rmax) - p[s] < 0.25 * span) continue;
          const double den = p[s - 1] - 2.0 * p[s] + p[s + 1];
          add(s + (den > 0 ? 0.5 * (p[s - 1] - p[s + 1]) / den : 0.0));
        }
      }

      // Last frame's lid (from the window), as an outward offset from this frame's center.
      double prev = kNaN;
      for (int k = 1; k <= std::min(past.count(), 10); ++k) {
        const auto o = past.at(k)->get(opening_, v.view);
        if (!o) break;
        const double y = li == 0 ? o->upper : o->lower;
        if (std::isfinite(y)) {
          prev = sgn * (y - cy);
          break;
        }
      }
      double agree_frac = 0;
      const auto lk = static_cast<std::size_t>(li);
      if (globe) {
        double& m = middle[lk];
        m = globe_consensus(li, sgn, cx, cy, u, cand, n_cand, prev, tol, stay_px, slack, agree_frac);
        if (!std::isfinite(m) || collecting) {
          // The free arch: for fitting the lids' shape, and when too few columns agree with any lid
          // on the model (a real lid isn't exactly its shape), the lid on the model through its
          // point at the pupil's column.
          double free_frac = 0, sens = 0;
          const Arch arch = consensus(u, cand, n_cand, ri, prev, tol, stay_px, slack, free_frac, su_[lk], ss_[lk], n_agree_[lk]);
          free_agreement[lk] = free_frac;
          if (!std::isfinite(m)) {
            agree_frac = free_frac;
            if (!arch.found() || !shape_.through(mv_, cx, cy + sgn * arch.a, form_[lk], m, sens, false)) m = kNaN;
          }
        }
      } else {
        arches[lk] = consensus(u, cand, n_cand, ri, prev, tol, stay_px, slack, agree_frac, su_[lk], ss_[lk], n_agree_[lk]);
        free_agreement[lk] = agree_frac;
      }
      agreement[lk] = agree_frac;
    }

    const double t_now = std::isfinite(v.now) ? v.now : frames_seen_ * (v.period > 0 ? v.period : 0.01);
    ++frames_seen_;
    if (globe) {
      write_globe(v, cx, cy, middle, agreement);
      if (collecting) collect_fit(t_now, cx, cy, free_agreement, reliable_now, Point{kNaN, kNaN}, Point{kNaN, kNaN}, tol);
      return;
    }

    // The outputs.
    const Arch& up = arches[0];
    const Arch& lo = arches[1];
    auto y_upper = [&](double uu) { return cy - up.at(uu); };
    auto y_lower = [&](double uu) { return cy + lo.at(uu); };
    {
      auto& o = v.write(opening_, up.found() && lo.found() ? Status::Good : Status::Failed,
                        std::min(agreement[0], agreement[1]));
      o.upper = up.found() ? y_upper(0) : kNaN;
      o.lower = lo.found() ? y_lower(0) : kNaN;
      o.opening = up.found() && lo.found() ? o.lower - o.upper : kNaN;
      o.upper_deg = o.lower_deg = o.opening_deg = kNaN;  // on the eye model only
    }
    if (!up.found() || !lo.found()) {
      v.write(outline_, Status::Failed);
      v.write(landmarks_, Status::Failed);
      return;
    }
    // Where the lids meet: the corners of this frame's outline.
    const double qa = up.c + lo.c, qb = up.b + lo.b, qc = up.a + lo.a;  // upper meets lower where this is 0
    double ul = kNaN, ur = kNaN;
    if (std::abs(qa) > 1e-12) {
      const double disc = qb * qb - 4 * qa * qc;
      if (disc > 0) {
        const double r1 = (-qb - std::sqrt(disc)) / (2 * qa), r2 = (-qb + std::sqrt(disc)) / (2 * qa);
        ul = std::min(r1, r2);
        ur = std::max(r1, r2);
      }
    }
    const bool corners_now = std::isfinite(ul) && ul < -1.0 * ri && ul > -4.0 * ri && ur > 1.0 * ri && ur < 4.0 * ri;

    // The corners, held: the median of where the lids met over the last 2 s (they're fixed on the
    // head; one frame's estimate wanders). Where they met isn't a measure, so the step keeps those
    // itself (a ring sized once), not the core's window, which holds the samples' outputs.
    if (corner_ring_.empty()) corner_ring_.resize(static_cast<std::size_t>(std::min(20000.0, std::ceil((kPastMs / 1000.0) / std::max(v.period, 1e-4)))) + 16);
    if (corners_now) {
      corner_ring_[corner_next_] = {t_now, Point{cx + ul, y_lower(ul)}, Point{cx + ur, y_lower(ur)}};
      corner_next_ = (corner_next_ + 1) % corner_ring_.size();
      corner_count_ = std::min(corner_count_ + 1, corner_ring_.size());
    }
    std::vector<double>& lx = scratch_;
    std::vector<double>& ly = scratch2_;
    lx.clear();
    ly.clear();
    rx_.clear();
    ry_.clear();
    const std::size_t step_c = std::max<std::size_t>(1, corner_count_ / kMedianSamples);
    for (std::size_t i = 0; i < corner_count_; i += step_c) {
      const CornerSeen& c = corner_ring_[(corner_next_ + corner_ring_.size() - 1 - i) % corner_ring_.size()];
      if (!(t_now - c.t <= kPastMs / 1000.0)) continue;
      lx.push_back(c.left.x);
      ly.push_back(c.left.y);
      rx_.push_back(c.right.x);
      ry_.push_back(c.right.y);
    }
    if (lx.empty()) {
      v.write(outline_, Status::Failed);
      v.write(landmarks_, Status::Failed);
      return;
    }
    const Point left{median_of(lx), median_of(ly)};
    const Point right{median_of(rx_), median_of(ry_)};
    // On an eye model without its corners yet: this frame's arches, kept for finding them.
    if (collecting) collect_fit(t_now, cx, cy, free_agreement, reliable_now, left, right, tol);
    // Each lid's extreme: its parabola's vertex, between the corners.
    auto extreme = [&](const Arch& arch) {
      double uu = arch.c < 0 ? -arch.b / (2 * arch.c) : 0.0;
      return std::clamp(uu, left.x - cx, right.x - cx);
    };
    const double uu_up = extreme(up), uu_lo = extreme(lo);
    const Point upper_ex{cx + uu_up, y_upper(uu_up)};
    const Point lower_ex{cx + uu_lo, y_lower(uu_lo)};
    // Which corner is the inner one: the nasal side, from the eye and whether the camera sees it
    // through a mirror (the rig).
    const bool mirror = v.info.camera >= 0 ? rig_of(v.models, head_.cameras)->camera(v.info.camera).mirror : true;
    const bool nasal_right = (v.eye() == Eye::Left) == mirror;  // left eye: the subject's right, mirrored to the image's right
    {
      auto& lm = v.write(landmarks_, Status::Good, std::min(agreement[0], agreement[1]));
      lm.inner_corner = nasal_right ? right : left;
      lm.outer_corner = nasal_right ? left : right;
      lm.upper_extreme = upper_ex;
      lm.lower_extreme = lower_ex;
    }
    // The outline: each lid the parabola through the corners and its extreme (three points give it,
    // decision 1), from the left corner along the lower lid to the right corner (points 0 to 16) and
    // back along the upper lid (17 to 31). When an extreme sits at a corner, the lid's middle instead.
    auto through = [&](const Point& e, auto y_of) {
      if (std::abs(e.x - left.x) >= 1.0 && std::abs(e.x - right.x) >= 1.0) return e;
      const double um = (left.x + right.x) / 2.0 - cx;
      return Point{cx + um, y_of(um)};
    };
    auto parabola_y = [&](const Point& m, double x) {  // through left, m and right (Lagrange)
      const double x0 = left.x, x1 = m.x, x2 = right.x;
      return left.y * (x - x1) * (x - x2) / ((x0 - x1) * (x0 - x2)) + m.y * (x - x0) * (x - x2) / ((x1 - x0) * (x1 - x2)) +
             right.y * (x - x0) * (x - x1) / ((x2 - x0) * (x2 - x1));
    };
    if (right.x - left.x > 2.0) {
      const Point lm_lo = through(lower_ex, y_lower);
      const Point lm_up = through(upper_ex, y_upper);
      auto& ol = v.write(outline_, Status::Good, std::min(agreement[0], agreement[1]));
      constexpr int kHalf = 16;
      ol.outline.count = 2 * kHalf;
      for (int i = 0; i <= kHalf; ++i) {
        const double x = left.x + (right.x - left.x) * i / kHalf;
        ol.outline.points[static_cast<std::size_t>(i)] = Point{x, parabola_y(lm_lo, x)};
      }
      for (int i = 1; i < kHalf; ++i) {
        const double x = right.x - (right.x - left.x) * i / kHalf;
        ol.outline.points[static_cast<std::size_t>(kHalf + i)] = Point{x, parabola_y(lm_up, x)};
      }
      ol.width = std::hypot(right.x - left.x, right.y - left.y);
      const Point& m1 = ol.outline.points[kHalf / 2];
      const Point& m2 = ol.outline.points[kHalf + kHalf / 2];
      ol.height = std::hypot(m1.x - m2.x, m1.y - m2.y);
    } else {
      v.write(outline_, Status::Failed);
    }
  }

 private:
  /// The arch most columns agree on (see the file's comment). `agree_frac`: the share of columns
  /// that agree with the one chosen; `su`, `ss`, `n_agree`: those columns' places and candidates.
  Arch consensus(const std::array<double, kColumns>& u,
                        const std::array<std::array<double, kMaxCandidates>, kColumns>& cand,
                        const std::array<int, kColumns>& n_cand, double ri, double prev, double tol, double stay_px,
                        double slack, double& agree_frac, std::array<double, kColumns>& su,
                        std::array<double, kColumns>& ss, int& n_agree) {
    agree_frac = 0;
    n_agree = 0;
    const double c_max = 0.02 / ri;                 // an arch (the outward offset largest in the middle)
    const double c_min = -1.0 / (2 * 1.4 * ri);     // no tighter than a circle of 1.4 iris radii
    // Every triplet of candidates from three columns spread across the band, in a fixed order (so
    // live and reprocessed agree), at most kMaxHypotheses of them, evenly. Counted by columns: the
    // candidates themselves are listed only for the triplets evaluated.
    auto n_of = [&](int k) { return static_cast<long>(n_cand[static_cast<std::size_t>(k)]); };
    long total = 0;
    for (int k1 = 0; k1 < kColumns; ++k1) {
      for (int k3 = k1 + kColumns / 2; k3 < kColumns; ++k3) {
        for (int k2 = k1 + 1; k2 < k3; ++k2) total += n_of(k1) * n_of(k2) * n_of(k3);
      }
    }
    if (total == 0) return {};
    const long step = (total + kMaxHypotheses - 1) / kMaxHypotheses;
    std::vector<Hyp>& hyps = hyps_;
    hyps.clear();
    auto agreeing = [&](const Arch& h) {
      int n = 0;
      for (int k = 0; k < kColumns; ++k) {
        const double pred = h.at(u[static_cast<std::size_t>(k)]);
        for (int j = 0; j < n_cand[static_cast<std::size_t>(k)]; ++j) {
          if (std::abs(cand[static_cast<std::size_t>(k)][static_cast<std::size_t>(j)] - pred) <= tol) {
            ++n;
            break;
          }
        }
      }
      return n;
    };
    long index = 0;
    for (int k1 = 0; k1 < kColumns; ++k1) {
      for (int k3 = k1 + kColumns / 2; k3 < kColumns; ++k3) {
        for (int k2 = k1 + 1; k2 < k3; ++k2) {
          const long here = n_of(k1) * n_of(k2) * n_of(k3);
          if (here == 0) continue;
          // Skip this column triplet's candidates in one go when none of them is due.
          const long first_due = (index + step - 1) / step * step;
          if (first_due >= index + here) {
            index += here;
            continue;
          }
          const double x1 = u[static_cast<std::size_t>(k1)], x2 = u[static_cast<std::size_t>(k2)], x3 = u[static_cast<std::size_t>(k3)];
          // The parabola through three points (Lagrange's form, expanded).
          const double d1 = (x1 - x2) * (x1 - x3), d2 = (x2 - x1) * (x2 - x3), d3 = (x3 - x1) * (x3 - x2);
          for (int j1 = 0; j1 < n_of(k1); ++j1) {
            for (int j2 = 0; j2 < n_of(k2); ++j2) {
              for (int j3 = 0; j3 < n_of(k3); ++j3) {
                if (index++ % step != 0) continue;
                const double y1 = cand[static_cast<std::size_t>(k1)][static_cast<std::size_t>(j1)];
                const double y2 = cand[static_cast<std::size_t>(k2)][static_cast<std::size_t>(j2)];
                const double y3 = cand[static_cast<std::size_t>(k3)][static_cast<std::size_t>(j3)];
                Arch h;
                h.c = y1 / d1 + y2 / d2 + y3 / d3;
                h.b = -(y1 * (x2 + x3) / d1 + y2 * (x1 + x3) / d2 + y3 * (x1 + x2) / d3);
                h.a = y1 * x2 * x3 / d1 + y2 * x1 * x3 / d2 + y3 * x1 * x2 / d3;
                if (h.c > c_max || h.c < c_min) continue;
                hyps.push_back({h, agreeing(h)});
              }
            }
          }
        }
      }
    }
    const int pick = choose(hyps, prev, stay_px, slack);
    if (pick < 0) return {};
    // Refined by least squares on the columns that agree, the curvature kept within a lid's.
    const Arch& h = hyps[static_cast<std::size_t>(pick)].arch;
    int& n = n_agree;
    n = 0;
    for (int k = 0; k < kColumns; ++k) {
      const double pred = h.at(u[static_cast<std::size_t>(k)]);
      double bestd = tol + 1, bests = kNaN;
      for (int j = 0; j < n_cand[static_cast<std::size_t>(k)]; ++j) {
        const double d = std::abs(cand[static_cast<std::size_t>(k)][static_cast<std::size_t>(j)] - pred);
        if (d < bestd) {
          bestd = d;
          bests = cand[static_cast<std::size_t>(k)][static_cast<std::size_t>(j)];
        }
      }
      if (bestd <= tol) {
        su[static_cast<std::size_t>(n)] = u[static_cast<std::size_t>(k)];
        ss[static_cast<std::size_t>(n)] = bests;
        ++n;
      }
    }
    agree_frac = static_cast<double>(n) / kColumns;
    Arch out = h;
    if (n >= kMinAgree) {
      // Normal equations for a + b u + c u², then c kept within bounds and a, b refitted.
      double s0 = n, s1 = 0, s2 = 0, s3 = 0, s4 = 0, t0 = 0, t1 = 0, t2 = 0;
      for (int i = 0; i < n; ++i) {
        const double x = su[static_cast<std::size_t>(i)], y = ss[static_cast<std::size_t>(i)];
        s1 += x;
        s2 += x * x;
        s3 += x * x * x;
        s4 += x * x * x * x;
        t0 += y;
        t1 += x * y;
        t2 += x * x * y;
      }
      const double det = s0 * (s2 * s4 - s3 * s3) - s1 * (s1 * s4 - s3 * s2) + s2 * (s1 * s3 - s2 * s2);
      if (std::abs(det) > 1e-12) {
        double c = (s0 * (s2 * t2 - s3 * t1) - s1 * (s1 * t2 - s3 * t0) + t0 * (s1 * s3 - s2 * s2)) / det;
        // Cramer's rule gives c from the third column; clamp it, then a and b for that c.
        c = std::clamp(c, c_min, c_max);
        const double r0 = t0 - c * s2, r1 = t1 - c * s3;  // a s0 + b s1 = r0; a s1 + b s2 = r1
        const double d2 = s0 * s2 - s1 * s1;
        if (std::abs(d2) > 1e-12) {
          out.a = (r0 * s2 - r1 * s1) / d2;
          out.b = (s0 * r1 - s1 * r0) / d2;
          out.c = c;
        }
      }
    }
    return out;
  }

  // ---- On the eye model (PLUGINS-SPEC 24.10) ----

  /// The eye model, when it changes (a pointer compare otherwise): used only when a calibration
  /// fitted it or a person placed it (decision 3), and not on the pupil-to-glint vector, whose
  /// center isn't the eye's in the image. The corners come with it when a person placed them
  /// (decision 7); each lid's form is found over the first seconds either way.
  void read_model(const ViewContext& v) {
    std::shared_ptr<const Model> m = v.models.get(head_.eye_model);
    if (m.get() == model_.get()) return;
    model_ = m;
    model_read_ = model_ok_ = shape_ok_ = false;
    apex_ = EyeShape{}.apex_mm();
    fullness_ = {kFullness, kFullness};
    peak_offset_ = {0.0, 0.0};
    peak_follow_ = {0.5, 0.5};
    fit_phase_ = FitPhase::Collecting;
    fit_frames_.clear();
    fit_last_t_ = -std::numeric_limits<double>::infinity();
    fit_tries_ = 0;
    const char* key = v.eye() == Eye::Left ? "left" : "right";
    if (!m || !m->values.contains(key)) return;
    const nlohmann::json& e = m->values[key];
    auto listed = [&](const char* k) { return e.contains(k) && e[k].is_array() && !e[k].empty(); };
    if (!listed("fitted") && !listed("placed")) return;  // typical values: centered on a guess
    ModelEye me;
    if (!model_eye(e, me) || me.glints) return;
    const EyeGeometry& g = me.geometry;
    const double mm_per_px = me.mm_per_px;
    apex_ = me.shape.apex_mm();
    const EyeCameraAxes ax = eye_camera_axes(g.camera);
    mv_ = ModelView{g.center_x, g.center_y, 1.0 / mm_per_px, v3(ax.right), v3(ax.down), v3(ax.toward)};
    geom_ = g;
    model_geometry_ = g;
    model_mm_per_px_ = mm_per_px;
    model_read_ = true;
    if (!e.contains("lids") || !e["lids"].is_object()) return;
    // Placed by hand: each corner's direction from the eye's center (Fick, deg) and the sphere's
    // radius, as far out as the corners are.
    const nlohmann::json& l = e["lids"];
    const double rho = l.value("radius_mm", kNaN);
    auto corner = [&](const char* k, double& h, double& vv) {
      if (!l.contains(k) || !l[k].is_object()) return false;
      h = l[k].value("h", kNaN);
      vv = l[k].value("v", kNaN);
      return std::isfinite(h) && std::isfinite(vv);
    };
    double hi = 0, vi = 0, ho = 0, vo = 0;
    if (!(rho >= kLidSphereLow * apex_ && rho <= 3 * kLidSphereHigh * apex_) || !corner("inner", hi, vi) ||
        !corner("outer", ho, vo)) {
      return;
    }
    LidShape sh{hi, vi, ho, vo, rho};
    if (mv_.image(sh.point(0, 0, LidForm{})).x > mv_.image(sh.point(1, 0, LidForm{})).x) sh = LidShape{ho, vo, hi, vi, rho};
    shape_ = sh;
    shape_ok_ = true;
  }

  /// The eye model where the globe is this frame (GlobeOf: moved with the head and the slip since
  /// the calibration, and in this view's camera); not used this frame when the globe isn't the
  /// calibration's in this camera.
  void place_model(const ViewContext& v) {
    model_ok_ = false;
    if (!model_read_) return;
    (void)globe_(v, head_);
    double mm_per_px = 0;
    if (!globe_.geometry(model_geometry_, model_mm_per_px_, false, geom_, mm_per_px) || !(mm_per_px > 0)) return;
    const EyeCameraAxes ax = eye_camera_axes(geom_.camera);
    mv_ = ModelView{geom_.center_x, geom_.center_y, 1.0 / mm_per_px, v3(ax.right), v3(ax.down), v3(ax.toward)};
    model_ok_ = true;
  }

  /// The lid on the eye model most columns agree on: each candidate proposes the lid through it (its
  /// peak's elevation), chosen as the arches are; then least squares on that one number, each
  /// column weighted by how far a degree moves it.
  double globe_consensus(int li, int sgn, double cx, double cy, const std::array<double, kColumns>& u,
                         const std::array<std::array<double, kMaxCandidates>, kColumns>& cand,
                         const std::array<int, kColumns>& n_cand, double prev, double tol, double stay_px, double slack,
                         double& agree_frac) {
    agree_frac = 0;
    const LidForm& p = form_[static_cast<std::size_t>(li)];
    std::array<std::array<double, kMaxCandidates>, kColumns> cm{}, cs{};  // each candidate's lid, and px per degree
    std::array<int, kColumns> nc{};
    for (int k = 0; k < kColumns; ++k) {
      const auto kk = static_cast<std::size_t>(k);
      for (int j = 0; j < n_cand[kk]; ++j) {
        double m = 0, sens = 0;
        if (shape_.through(mv_, cx + u[kk], cy + sgn * cand[kk][static_cast<std::size_t>(j)], p, m, sens, true)) {
          cm[kk][static_cast<std::size_t>(nc[kk])] = m;
          cs[kk][static_cast<std::size_t>(nc[kk])] = sens;
          ++nc[kk];
        }
      }
    }
    // Column k's candidate nearest the lid m0, within tol px; -1 if none.
    auto nearest = [&](int k, double m0) {
      const auto kk = static_cast<std::size_t>(k);
      int best = -1;
      double bd = tol;
      for (int j = 0; j < nc[kk]; ++j) {
        const double d = std::abs(cm[kk][static_cast<std::size_t>(j)] - m0) * cs[kk][static_cast<std::size_t>(j)];
        if (d <= bd) {
          bd = d;
          best = j;
        }
      }
      return best;
    };
    std::vector<GlobeHyp>& hyps = globe_hyps_;
    hyps.clear();
    for (int k = 0; k < kColumns; ++k) {
      for (int j = 0; j < nc[static_cast<std::size_t>(k)]; ++j) {
        const double m0 = cm[static_cast<std::size_t>(k)][static_cast<std::size_t>(j)];
        int agree = 0;
        for (int k2 = 0; k2 < kColumns; ++k2) agree += nearest(k2, m0) >= 0 ? 1 : 0;
        double y0 = 0;
        if (agree < kMinAgree || !shape_.y_at(mv_, m0, p, cx, y0)) continue;
        hyps.push_back({m0, sgn * (y0 - cy), agree});
      }
    }
    const int pick = choose(hyps, prev, stay_px, slack);
    if (pick < 0) return kNaN;
    double m = hyps[static_cast<std::size_t>(pick)].m;
    for (int it = 0; it < 2; ++it) {
      double num = 0, den = 0;
      int n = 0;
      for (int k = 0; k < kColumns; ++k) {
        const int j = nearest(k, m);
        if (j < 0) continue;
        const double w = cs[static_cast<std::size_t>(k)][static_cast<std::size_t>(j)];
        num += w * w * cm[static_cast<std::size_t>(k)][static_cast<std::size_t>(j)];
        den += w * w;
        ++n;
      }
      if (!(den > 0)) break;
      m = num / den;
      agree_frac = static_cast<double>(n) / kColumns;
    }
    return m;
  }

  /// The outputs on the eye model: the lids at the pupil's column and in degrees, the corners (fixed),
  /// each lid's extreme, and the outline.
  void write_globe(ViewContext& v, double cx, double cy, const std::array<double, 2>& m,
                   const std::array<double, 2>& agreement) {
    (void)cy;
    double yu = kNaN, yl = kNaN;
    const bool up = std::isfinite(m[0]) && shape_.y_at(mv_, m[0], form_[0], cx, yu);
    const bool lo = std::isfinite(m[1]) && shape_.y_at(mv_, m[1], form_[1], cx, yl);
    const double q = std::min(agreement[0], agreement[1]);
    {
      auto& o = v.write(opening_, up && lo ? Status::Good : Status::Failed, q);
      o.upper = up ? yu : kNaN;
      o.lower = lo ? yl : kNaN;
      o.opening = up && lo ? yl - yu : kNaN;
      o.upper_deg = up ? m[0] : kNaN;
      o.lower_deg = lo ? m[1] : kNaN;
      o.opening_deg = up && lo ? m[0] - m[1] : kNaN;
    }
    if (!up || !lo) {
      v.write(outline_, Status::Failed);
      v.write(landmarks_, Status::Failed);
      return;
    }
    constexpr int kHalf = 16;
    std::array<Point, kHalf + 1> upper{}, lower{};
    shape_.arc(mv_, m[0], form_[0], kHalf, upper.data());
    shape_.arc(mv_, m[1], form_[1], kHalf, lower.data());
    const Point left = upper[0], right = upper[kHalf];
    {
      // The nasal corner: toward the subject's right (Fick h +) for the left eye, left for the right.
      const bool a_nasal = v.eye() == Eye::Left ? shape_.ha > shape_.hb : shape_.ha < shape_.hb;
      auto& lm = v.write(landmarks_, Status::Good, q);
      lm.inner_corner = a_nasal ? left : right;
      lm.outer_corner = a_nasal ? right : left;
      lm.upper_extreme = *std::min_element(upper.begin(), upper.end(), [](const Point& p1, const Point& p2) { return p1.y < p2.y; });
      lm.lower_extreme = *std::max_element(lower.begin(), lower.end(), [](const Point& p1, const Point& p2) { return p1.y < p2.y; });
    }
    // From the left corner along the lower lid to the right corner (points 0 to 16), back along the
    // upper lid (17 to 31).
    auto& ol = v.write(outline_, Status::Good, q);
    ol.outline.count = 2 * kHalf;
    for (int i = 0; i <= kHalf; ++i) ol.outline.points[static_cast<std::size_t>(i)] = lower[static_cast<std::size_t>(i)];
    for (int i = 1; i < kHalf; ++i) ol.outline.points[static_cast<std::size_t>(kHalf + i)] = upper[static_cast<std::size_t>(kHalf - i)];
    ol.width = std::hypot(right.x - left.x, right.y - left.y);
    const Point& m1 = lower[kHalf / 2];
    const Point& m2 = upper[kHalf / 2];
    ol.height = std::hypot(m1.x - m2.x, m1.y - m2.y);
  }

  /// Keeps this frame's free arches for fitting the lids' shape: frames kFitGap apart, both lids
  /// found by half their columns or more, the pupil reliable. With kFitFrames of them, the search
  /// starts: each lid's form, with the corners placed; else the corners and the sphere's radius
  /// too, from where the lids met (the held corners) on a sphere at the cornea's apex.
  void collect_fit(double t, double cx, double cy, const std::array<double, 2>& agreement, bool reliable,
                   const Point& left, const Point& right, double tol) {
    if (!reliable || agreement[0] < 0.5 || agreement[1] < 0.5 || t - fit_last_t_ < kFitGap) return;
    fit_last_t_ = t;
    FitFrame fr;
    for (int li = 0; li < 2; ++li) {
      const int n = n_agree_[static_cast<std::size_t>(li)];
      const int sgn = li == 0 ? -1 : 1;
      const int take = std::min(n, kFitPoints);
      for (int i = 0; i < take; ++i) {
        const int k = take > 1 ? static_cast<int>(std::lround(static_cast<double>(i) * (n - 1) / (take - 1))) : 0;
        fr.pts[static_cast<std::size_t>(li)][static_cast<std::size_t>(i)] =
            Point{cx + su_[static_cast<std::size_t>(li)][static_cast<std::size_t>(k)],
                  cy + sgn * ss_[static_cast<std::size_t>(li)][static_cast<std::size_t>(k)]};
      }
      fr.n[static_cast<std::size_t>(li)] = take;
    }
    fr.h_eye = h_eye_;
    fit_frames_.push_back(fr);
    if (static_cast<int>(fit_frames_.size()) < kFitFrames) return;
    fit_delta_ = 2.0 * tol;
    fit_points_ = 0;
    for (const FitFrame& f : fit_frames_) fit_points_ += f.n[0] + f.n[1];
    std::vector<double> q0, step;
    if (shape_ok_) {
      // The corners placed: each lid's fullness, its peak's offset, and how far its peak follows the eye.
      q0 = {kFullness, kFullness, 0.0, 0.0, 0.5, 0.5};
      step = {0.2, 0.2, 5.0, 5.0, 0.3, 0.3};
      fit_scale_ = {0.005, 0.005, 0.05, 0.05, 0.005, 0.005};
    } else {
      // The start: the held corners taken onto the sphere (inside its outline), or typical corners.
      auto direction = [&](const Point& c, double side, double& h, double& vv) {
        V3 p;
        if (std::isfinite(c.x) && std::isfinite(c.y)) {
          const double a = (c.x - mv_.cx) / mv_.ppm, b = (c.y - mv_.cy) / mv_.ppm;
          const double r = std::hypot(a, b), lim = 0.97 * apex_;
          const double f = r > lim ? lim / r : 1.0;
          if (mv_.onto(mv_.cx + f * a * mv_.ppm, mv_.cy + f * b * mv_.ppm, apex_, p)) {
            fick_of(p, h, vv);
            return;
          }
        }
        // 55° to whichever side shows on this side of the image.
        const bool shows_left = mv_.image(v3(fick_direction(55, 0))).x < mv_.image(v3(fick_direction(-55, 0))).x;
        h = (side < 0) == shows_left ? 55 : -55;
        vv = 0;
      };
      // The fullness stays the typical one: found with the corners too, it trades with where they are.
      q0.assign(5, 0.0);
      direction(left, -1, q0[0], q0[1]);
      direction(right, +1, q0[2], q0[3]);
      q0[4] = apex_;
      step = {4, 4, 4, 4, 1};
      fit_scale_ = {0.05, 0.05, 0.05, 0.05, 0.01};
    }
    const std::size_t dim = q0.size();
    simplex_.assign(dim + 1, q0);
    for (std::size_t i = 1; i <= dim; ++i) simplex_[i][i - 1] += step[i - 1];
    fvals_.assign(dim + 1, 0.0);
    fit_start_ = 0;
    fit_iteration_ = 0;
    fit_phase_ = FitPhase::Starting;
  }

  /// How badly a lid's shape explains the kept arches: each frame's lid placed by its peak's
  /// elevation (the weighted mean of what its points say, then again with Huber's weights), Huber's
  /// cost of the points' distances from it (px, along the sphere).
  [[nodiscard]] double lid_cost(const LidShape& sh, int li, double fullness, double offset, double follow) const {
    const double delta = fit_delta_, miss = 4.0 * delta * delta;
    auto huber = [&](double r) {
      r = std::abs(r);
      return r <= delta ? r * r : 2 * delta * r - delta * delta;
    };
    double cost = 0;
    std::array<double, kFitPoints> ms{}, ws{};
    for (const FitFrame& fr : fit_frames_) {
      const LidForm p{fullness, sh.s_at(follow * fr.h_eye + offset)};
      const int n = fr.n[static_cast<std::size_t>(li)];
      int k = 0;
      for (int i = 0; i < n; ++i) {
        const Point& pt = fr.pts[static_cast<std::size_t>(li)][static_cast<std::size_t>(i)];
        if (sh.through(mv_, pt.x, pt.y, p, ms[static_cast<std::size_t>(k)], ws[static_cast<std::size_t>(k)], false)) ++k;
      }
      cost += (n - k) * miss;
      if (k == 0) continue;
      double m = 0;
      for (int it = 0; it < 3; ++it) {
        double num = 0, den = 0;
        for (int i = 0; i < k; ++i) {
          const double w = ws[static_cast<std::size_t>(i)];
          const double r = it == 0 ? 0.0 : std::abs(ms[static_cast<std::size_t>(i)] - m) * w;
          const double hw = r <= delta ? 1.0 : delta / r;
          num += hw * w * w * ms[static_cast<std::size_t>(i)];
          den += hw * w * w;
        }
        m = num / den;
      }
      for (int i = 0; i < k; ++i) cost += huber((ms[static_cast<std::size_t>(i)] - m) * ws[static_cast<std::size_t>(i)]);
    }
    return cost;
  }

  /// The search's cost at q: with the corners placed, each lid's fullness, its peak's offset from where
  /// the eye points (deg) and how far its peak follows the eye (q: upper's, lower's of each); else
  /// the corners' Fick angles (deg, the left one's first) and the sphere's radius (mm), each lid with
  /// the typical fullness and its peak straight ahead, with a mild pull of the radius toward the
  /// cornea's apex.
  [[nodiscard]] double fit_cost(const std::vector<double>& q) const {
    if (q.size() == 6) {
      for (int i = 0; i < 2; ++i) {
        if (!(q[static_cast<std::size_t>(i)] >= kFullnessMin && q[static_cast<std::size_t>(i)] <= kFullnessMax)) return 1e30;
        if (!(std::abs(q[static_cast<std::size_t>(2 + i)]) <= kPeakOffsetMax)) return 1e30;
        if (!(q[static_cast<std::size_t>(4 + i)] >= 0.0 && q[static_cast<std::size_t>(4 + i)] <= kPeakFollowMax)) return 1e30;
      }
      return lid_cost(shape_, 0, q[0], q[2], q[4]) + lid_cost(shape_, 1, q[1], q[3], q[5]);
    }
    const double rho = q[4];
    if (!(rho >= kLidSphereLow * apex_ && rho <= kLidSphereHigh * apex_)) return 1e30;
    const LidShape sh{q[0], q[1], q[2], q[3], rho};
    const V3 a = sh.point(0, 0, LidForm{}), b = sh.point(1, 0, LidForm{});
    // The left corner shows left of the right one, and both on the side facing the camera.
    if (!(mv_.image(a).x < mv_.image(b).x) || dot(a, mv_.toward) < 0 || dot(b, mv_.toward) < 0) return 1e30;
    const double dr = rho - apex_;
    return lid_cost(sh, 0, kFullness, 0.0, 0.0) + lid_cost(sh, 1, kFullness, 0.0, 0.0) + kLidSphereWeight * fit_points_ * dr * dr;
  }

  /// One step of the search (Nelder and Mead's simplex over fit_cost): a start vertex, or one
  /// iteration (one or two evaluations; more when it shrinks), so no frame waits long. When it
  /// settles: the shape, if the arches fit it within about a pixel or two; else again from new frames.
  void fit_step() {
    const std::size_t dim = simplex_.size() - 1;
    if (fit_phase_ == FitPhase::Starting) {
      fvals_[static_cast<std::size_t>(fit_start_)] = fit_cost(simplex_[static_cast<std::size_t>(fit_start_)]);
      if (static_cast<std::size_t>(++fit_start_) == dim + 1) fit_phase_ = FitPhase::Searching;
      return;
    }
    std::vector<std::size_t> order(dim + 1);
    for (std::size_t i = 0; i <= dim; ++i) order[i] = i;
    std::sort(order.begin(), order.end(), [&](std::size_t i, std::size_t j) { return fvals_[i] < fvals_[j]; });
    const std::size_t ib = order[0], iw = order[dim], is = order[dim - 1];
    std::vector<double> c(dim, 0.0);
    for (std::size_t i = 0; i < dim; ++i) {
      for (std::size_t k = 0; k < dim; ++k) c[k] += simplex_[order[i]][k] / static_cast<double>(dim);
    }
    auto along = [&](double f) {  // c + f (c - worst)
      std::vector<double> x(dim);
      for (std::size_t k = 0; k < dim; ++k) x[k] = c[k] + f * (c[k] - simplex_[iw][k]);
      return x;
    };
    const auto xr = along(1.0);
    const double fr = fit_cost(xr);
    if (fr < fvals_[ib]) {
      const auto xe = along(2.0);
      const double fe = fit_cost(xe);
      simplex_[iw] = fe < fr ? xe : xr;
      fvals_[iw] = std::min(fe, fr);
    } else if (fr < fvals_[is]) {
      simplex_[iw] = xr;
      fvals_[iw] = fr;
    } else {
      const auto xc = fr < fvals_[iw] ? along(0.5) : along(-0.5);
      const double fc = fit_cost(xc);
      if (fc < std::min(fr, fvals_[iw])) {
        simplex_[iw] = xc;
        fvals_[iw] = fc;
      } else {  // shrink toward the best
        for (std::size_t i = 0; i <= dim; ++i) {
          if (i == ib) continue;
          for (std::size_t k = 0; k < dim; ++k) simplex_[i][k] = simplex_[ib][k] + 0.5 * (simplex_[i][k] - simplex_[ib][k]);
          fvals_[i] = fit_cost(simplex_[i]);
        }
      }
    }
    ++fit_iteration_;
    std::size_t best = 0;
    for (std::size_t i = 1; i <= dim; ++i) {
      if (fvals_[i] < fvals_[best]) best = i;
    }
    double spread = 0;  // in units of each parameter's resolution
    for (std::size_t i = 0; i <= dim; ++i) {
      for (std::size_t k = 0; k < dim; ++k) spread = std::max(spread, std::abs(simplex_[i][k] - simplex_[best][k]) / fit_scale_[k]);
    }
    if (spread > 1.0 && fit_iteration_ < kFitIterations) return;
    const auto& q = simplex_[best];
    fit_rms_ = fit_points_ > 0 ? std::sqrt(fvals_[best] / fit_points_) : kNaN;
    const bool good = std::isfinite(fit_rms_) && fit_rms_ <= 0.75 * fit_delta_;
    if (dim == 6) {  // the corners placed: each lid's form found stays, the corners are the person's
      fullness_ = {q[0], q[1]};
      peak_offset_ = {q[2], q[3]};
      peak_follow_ = {q[4], q[5]};
      fit_phase_ = FitPhase::Done;
      return;
    }
    if (good) {
      shape_ = LidShape{q[0], q[1], q[2], q[3], q[4]};
      fullness_ = {kFullness, kFullness};
      peak_offset_ = {0.0, 0.0};
      peak_follow_ = {0.0, 0.0};  // as searched: the peaks straight ahead
      shape_ok_ = true;
      fit_phase_ = FitPhase::Done;
      return;
    }
    // Not explained well enough: again from new frames, a few times, then the free arches stay.
    fit_frames_.clear();
    fit_phase_ = ++fit_tries_ < kFitTries ? FitPhase::Collecting : FitPhase::GaveUp;
  }

  In<out::PupilCenter> pupil_;
  In<out::PupilSize> size_;
  In<out::Glints> glints_;
  In<out::IrisEllipse> iris_;
  Out<out::EyelidsOpening> opening_;
  Out<out::EyelidsLandmarks> landmarks_;
  Out<out::EyelidsOutline> outline_;
  // Small state (SPEC 11.3): where the lids met over the last 2 s (a ring, sized once), and the
  // iris's and the skin's levels, running means over about a second.
  struct CornerSeen {
    double t = kNaN;
    Point left, right;
  };
  std::vector<CornerSeen> corner_ring_;
  std::size_t corner_next_ = 0, corner_count_ = 0;
  double frames_seen_ = 0;
  std::vector<double> rx_, ry_;
  double iris_level_ = kNaN;
  std::array<double, 2> skin_level_{kNaN, kNaN};
  double last_time_ = kNaN;
  // Scratch, reused frame to frame (no allocation once sized).
  std::vector<float> colmean_, prof_;  // each band row's column means; a lid's profiles
  std::vector<std::uint8_t> raw_, dil_, ero_;  // one row: as read, dilated, eroded
  std::vector<int> smooth_sum_;
  std::vector<double> scratch_, scratch2_;
  std::vector<Hyp> hyps_;
  std::vector<GlobeHyp> globe_hyps_;
  std::array<std::array<double, kColumns>, 2> su_{}, ss_{};  // each lid's agreeing columns: place, offset
  std::array<int, 2> n_agree_{0, 0};
  // On the eye model (PLUGINS-SPEC 24.10): the model read, the eye as it sees it, the lids' shape
  // (the corners and the sphere) and each lid's form; while they're being found, the frames
  // kept and the simplex. Kept through a seek (they're of the head, not of the moment); a new model
  // starts again.
  std::shared_ptr<const Model> model_;
  bool model_read_ = false;  // the eye model as calibrated, in model_geometry_
  double apex_ = EyeShape{}.apex_mm();  // the eye model's cornea's apex: where the lids' sphere starts
  bool model_ok_ = false, shape_ok_ = false;  // and placed this frame (place_model)
  EyeGeometry model_geometry_;
  double model_mm_per_px_ = 0;
  GlobeInputs head_;
  GlobeOf globe_;
  ModelView mv_;
  LidShape shape_;
  // Each lid's fullness, its peak's offset from where the eye points (deg) and how far its peak
  // follows the eye, found once; this frame's forms from them, and where the eye points this frame.
  std::array<double, 2> fullness_{kFullness, kFullness}, peak_offset_{0.0, 0.0}, peak_follow_{0.5, 0.5};
  std::array<LidForm, 2> form_{};
  EyeGeometry geom_;
  double h_eye_ = 0;
  enum class FitPhase : std::uint8_t { Collecting, Starting, Searching, Done, GaveUp };
  FitPhase fit_phase_ = FitPhase::Collecting;
  std::vector<FitFrame> fit_frames_;
  double fit_last_t_ = -std::numeric_limits<double>::infinity();
  int fit_tries_ = 0, fit_start_ = 0, fit_iteration_ = 0, fit_points_ = 0;
  double fit_delta_ = 1.0, fit_rms_ = kNaN;
  std::vector<std::vector<double>> simplex_;
  std::vector<double> fvals_, fit_scale_;
};

}  // namespace

void register_eyelid_stages() {
  StageRegistry::instance().add({"eyelids.edges",
                                 "The lids and the eye's opening on infrared cameras: through lashes and blinks, every frame.",
                                 [] { return std::make_unique<EyelidsEdgesStage>(); }});
}

}  // namespace oi
