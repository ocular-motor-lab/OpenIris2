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
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

#include "openiris/pipeline.hpp"
#include "openiris/rig.hpp"

namespace oi {

namespace {

constexpr int kColumns = 16;
constexpr int kMaxCandidates = 6;
constexpr double kSpan = 0.45;     // columns across ±0.45 iris radii around the pupil's column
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
    d.uses("image", "The eye's image: the lids' edges.");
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
      u[static_cast<std::size_t>(k)] = (k - (kColumns - 1) / 2.0) / ((kColumns - 1) / 2.0) * kSpan * ri;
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

    // Each lid: its profiles from the pupil outward, its candidates, the arch they agree on.
    const int off0 = static_cast<int>(kStart * ri);
    const int len = off0 + static_cast<int>(kReach * ri);
    std::array<Arch, 2> arches{};
    std::array<double, 2> agreement{0, 0};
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
      arches[static_cast<std::size_t>(li)] = consensus(u, cand, n_cand, ri, prev, tol, stay_px, slack, agree_frac);
      agreement[static_cast<std::size_t>(li)] = agree_frac;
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
    const double t_now = std::isfinite(v.now) ? v.now : frames_seen_ * (v.period > 0 ? v.period : 0.01);
    ++frames_seen_;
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
    const bool mirror = v.info.camera >= 0 ? camera_rig(v.settings, v.info.camera).mirror : true;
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
  /// that agree with the one chosen.
  Arch consensus(const std::array<double, kColumns>& u,
                        const std::array<std::array<double, kMaxCandidates>, kColumns>& cand,
                        const std::array<int, kColumns>& n_cand, double ri, double prev, double tol, double stay_px,
                        double slack, double& agree_frac) {
    agree_frac = 0;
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
    int best = 0;
    for (const auto& h : hyps) best = std::max(best, h.agree);
    if (best < kMinAgree) return {};
    const double keep = std::max<double>(kMinAgree, kKeep * best);
    // The innermost strong curve: whatever lies outward of the margin is lid and lashes. Last
    // frame's lid breaks near-ties.
    double inner = std::numeric_limits<double>::infinity();
    for (const auto& h : hyps) {
      if (h.agree >= keep) inner = std::min(inner, h.arch.a);
    }
    int pick = -1;
    for (int i = 0; i < static_cast<int>(hyps.size()); ++i) {
      const auto& h = hyps[static_cast<std::size_t>(i)];
      if (h.agree < keep || h.arch.a > inner + slack) continue;
      if (pick < 0) {
        pick = i;
        continue;
      }
      const auto& p = hyps[static_cast<std::size_t>(pick)];
      const bool closer = std::isfinite(prev) ? std::abs(h.arch.a - prev) < std::abs(p.arch.a - prev) : h.arch.a < p.arch.a;
      if (closer) pick = i;
    }
    if (pick < 0) return {};
    // Leaving last frame's lid takes at least as much support as staying.
    if (std::isfinite(prev) && std::abs(hyps[static_cast<std::size_t>(pick)].arch.a - prev) > stay_px) {
      int stay = -1;
      for (int i = 0; i < static_cast<int>(hyps.size()); ++i) {
        const auto& h = hyps[static_cast<std::size_t>(i)];
        if (std::abs(h.arch.a - prev) <= stay_px && (stay < 0 || h.agree > hyps[static_cast<std::size_t>(stay)].agree)) stay = i;
      }
      if (stay >= 0 && hyps[static_cast<std::size_t>(stay)].agree >= kMinAgree &&
          hyps[static_cast<std::size_t>(stay)].agree >= hyps[static_cast<std::size_t>(pick)].agree) {
        pick = stay;
      }
    }
    // Refined by least squares on the columns that agree, the curvature kept within a lid's.
    const Arch& h = hyps[static_cast<std::size_t>(pick)].arch;
    std::array<double, kColumns> su{}, ss{};
    int n = 0;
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
};

}  // namespace

void register_eyelid_stages() {
  StageRegistry::instance().add({"eyelids.edges",
                                 "The lids and the eye's opening on infrared cameras: through lashes and blinks, every frame.",
                                 [] { return std::make_unique<EyelidsEdgesStage>(); }});
}

}  // namespace oi
