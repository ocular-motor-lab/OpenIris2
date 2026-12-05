// The pupil step on the rendered eyes, whose truth is exact (RENDERED-EYE-SPEC 9): what sensor noise does to it (#119, #120), what the
// iris's dark rim at the pupil's edge does to its size (#121), and what it costs a frame. The functions the step calls, on one eye's
// window of the sensor, the pupil threshold 40 as the realistic profiles set it.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <vector>

#include "openiris/frame.hpp"
#include "openiris/pupil.hpp"
#include "openiris/pupil_shape.hpp"
#include "openiris/rendered_eye.hpp"

using namespace oi;

namespace {

/// One rendered eye (the renderer's defaults: goggles, one LED, a 640 × 480 sensor, the left eye), still, and a window of 400 × 320 px about the
/// pupil looking straight ahead (the realistic profiles' windows are alike).
struct Eye3 {
  RenderedEyeParams p;
  Eye eye = Eye::Left;
  Rect roi;
  FramePool pool{1, 400, 320};
  FrameRef frame{pool.acquire()};
  PupilParams pupil;

  Eye3() {
    p.motion = 0;
    p.torsion = 0;
    p.pupil_variation = 0;
    p.blinks = 0;
    eye = rendered_eyes_of(p, 0).front().eye;
    const RenderedEyeTruth straight = rendered_eye_truth(p, 0, eye, state(0, 0, 0, 4));
    constexpr int kWidth = 400, kHeight = 320;
    roi = Rect{std::clamp(static_cast<int>(std::lround(straight.pupil_x)) - kWidth / 2, 0, p.width - kWidth),
               std::clamp(static_cast<int>(std::lround(straight.pupil_y)) - kHeight / 2, 0, p.height - kHeight), kWidth, kHeight};
    Frame& f = *frame.writable();
    f.resize(roi.width, roi.height);
    f.mutable_info().roi = roi;
    pupil.threshold = 40.0;
  }

  /// The eye looking (h, v) deg with torsion, its pupil `mm` wide, the lids wide open.
  [[nodiscard]] RenderedEyeState state(double h, double v, double torsion, double mm) const {
    RenderedEyeState st = rendered_eye_looking(eye, 0.0, h, v, p);
    st.torsion = torsion;
    st.pupil_diameter = mm;
    st.upper_lid = 30;
    st.lower_lid = -32;
    return st;
  }

  /// What the pupil step measures on a frame of that state with sensor noise `noise` (gray levels) and noise seed `seed`, and the truth.
  struct Seen {
    PupilMeasure m;
    RenderedEyeTruth truth;
    [[nodiscard]] double center_error() const { return std::hypot(m.cx - truth.pupil_x, m.cy - truth.pupil_y); }
    [[nodiscard]] double radius_error() const { return std::sqrt(m.area / kPi) - std::sqrt(truth.pupil_area / kPi); }
  };
  Seen measure(const RenderedEyeState& st, double noise, std::uint64_t seed) {
    Seen s;
    s.truth = rendered_eye_truth(p, 0, eye, st);
    RenderedEyeParams drawn = p;
    drawn.noise = noise;
    render_rendered_eye(*frame.writable(), drawn, 0, st, roi, seed);
    PupilParams pp = pupil;
    pp.max_radius = 0.5 * s.truth.iris_diameter;  // the step's: the iris's radius
    const EyeImage image{frame.get(), eye, roi, {}};
    s.m = refine_pupil(image, approximate_pupil(image, pp), pp);
    return s;
  }
};

/// A gaze for frame `k`: a sequence that covers ±10 deg across, ±8 up and ±5 deg of torsion, the same on every platform.
void gaze_of(int k, double& h, double& v, double& torsion) {
  auto frac = [](double x) { return x - std::floor(x); };
  h = -10 + 20 * frac(0.6180339887498949 * (k + 1));
  v = -8 + 16 * frac(0.7548776662466927 * (k + 1));
  torsion = -5 + 10 * frac(0.5698402909980532 * (k + 1));
}

/// 1.4826 times the median absolute deviation: the noise's scatter, which one gross frame does not move.
double scatter(std::vector<double> v) {
  auto median = [](std::vector<double>& x) {
    std::nth_element(x.begin(), x.begin() + static_cast<std::ptrdiff_t>(x.size() / 2), x.end());
    return x[x.size() / 2];
  };
  const double m = median(v);
  for (double& x : v) x = std::abs(x - m);
  return 1.4826 * median(v);
}

}  // namespace

TEST_CASE("rendered eyes: where the pupil's level is near the threshold, noise does not stop the rays inside it (#119)", "[rendered][pupil]") {
  // A 6 mm pupil at gray level 29.7 under a threshold of 40, sensor noise of 5 gray levels (2 sigma): a ray that stops on the first sample at or above
  // the threshold stops on a speckle inside the pupil about one ray in three, and where half of them did the area was measured on the rays that stopped
  // short: the center up to 14 px off, the size up to 40 % low, one frame in 200 random gazes, most with a quality under 0.5 and some with 0.78 or more.
  // These are such frames (the gazes are the 17 digits of the sequence they came from, the seeds the renderer's noise).
  struct Frame3 {
    int seed;
    double h, v, torsion;
  };
  const std::array<Frame3, 6> frames{{{977, -9.8404887331173061, -7.8062720835313586, -4.5860619274770658},
                                      {1377, -6.5735025501004083, -7.0535633665864239, 0.40160996353262091},
                                      {1804, 2.3291648498402462, -7.6005186647987317, -1.5994148564523907},
                                      {1960, -7.091236947401848, -7.9780866089407807, 0.42766440409713558},
                                      {2578, -0.040679250961289659, -6.2853046747465058, -4.9914932238970788},
                                      {2663, -5.1140835308550638, -7.0023257247276396, 2.2374727062041231}}};
  Eye3 e;
  for (const Frame3& f : frames) {
    const auto seen = e.measure(e.state(f.h, f.v, f.torsion, 6.0), 5.0, 5000 + static_cast<std::uint64_t>(f.seed));
    INFO("frame " << f.seed);
    REQUIRE(seen.m.good());
    CHECK(seen.center_error() < 1.0);
    CHECK(std::abs(seen.radius_error()) < 1.0);
    CHECK(seen.m.quality > 0.8);  // the edge was seen: most of the rays reached it
  }
}

TEST_CASE("rendered eyes: a still eye's scatter from sensor noise alone, the pupil's levels read between pixels (#120)", "[rendered][pupil]") {
  // 300 noise realizations of a 4 mm pupil at noise 2: the scatter of x, y and the size's radius (px). Reading the levels of the pupil and of the iris
  // along the rays at the nearest pixel gave 0.0058, 0.0062 and 0.0041; between pixels, 0.0050, 0.0050 and 0.0036.
  Eye3 e;
  std::vector<double> x, y, r;
  for (int k = 0; k < 300; ++k) {
    const auto seen = e.measure(e.state(0, 0, 0, 4.0), 2.0, 5000 + static_cast<std::uint64_t>(k));
    REQUIRE(seen.m.good());
    x.push_back(seen.m.cx);
    y.push_back(seen.m.cy);
    r.push_back(seen.radius_error());
  }
  const double sx = scatter(x), sy = scatter(y), sr = scatter(r);
  WARN("scatter of x " << sx << ", y " << sy << ", the size's radius " << sr << " px");
  CHECK(sx + sy + sr < 0.0150);  // at the nearest pixel: 0.0161, between pixels: 0.0136
  CHECK(sx < 0.0070);
  CHECK(sy < 0.0070);
  CHECK(sr < 0.0050);
}

TEST_CASE("rendered eyes: the size is the dark region's, which a dark rim at the pupil's edge makes larger than the hole (#121)", "[rendered][pupil]") {
  // The renderer's iris has a pupillary ruff, a dark rim 1 to 3 px wide at the pupil's edge (as many real irises do): the picture's dark region
  // reaches past the hole's rim, and the size, the area of what is dark between the pupil's level and the iris's beyond, reads 0.44 px of radius
  // more at 4 mm. With a flat iris, there is no rim and no difference: the step is unbiased, to 0.01 px, at every size.
  auto mean_radius_error = [](Eye3& e, double mm) {
    double sum = 0;
    constexpr int kFrames = 24;
    for (int k = 0; k < kFrames; ++k) {
      double h, v, t;
      gaze_of(k, h, v, t);
      const auto seen = e.measure(e.state(h, v, t, mm), 2.0, 5000 + static_cast<std::uint64_t>(k));
      REQUIRE(seen.m.good());
      sum += seen.radius_error();
    }
    return sum / kFrames;
  };
  Eye3 flat;
  flat.p.look.iris_contrast = 0.0;
  Eye3 textured;
  for (const double mm : {2.0, 4.0, 6.0}) {
    INFO("pupil " << mm << " mm");
    const double bias_flat = mean_radius_error(flat, mm);
    const double bias_textured = mean_radius_error(textured, mm);
    WARN("pupil " << mm << " mm: the size's radius minus the truth's: flat iris " << bias_flat << " px, the rendered iris " << bias_textured << " px");
    CHECK(std::abs(bias_flat) < 0.02);
    CHECK(bias_textured > 0.25);  // the rim's: 0.50, 0.44 and 0.33 px at 2, 4 and 6 mm
    CHECK(bias_textured < 0.60);
  }
}

TEST_CASE("pupil step: what it costs a frame on rendered eyes, against the frame period at 500 Hz", "[rendered][pupil]") {
  // The first pass, the refinement and the shape's fit of one eye, the least over several rounds of the mean of 8 frames (a loaded computer only
  // ever makes a run slower). A ceiling far above what it takes (0.10 to 0.32 ms on a Mac for a pupil 25 to 97 px in radius) and at a frame at
  // 500 Hz, which two eyes in parallel share with every other step: it says when the step costs ten times what it did, not what it costs.
  Eye3 e;
  constexpr double kPeriodUs = 2000.0;
  constexpr int kFrames = 8;
  for (const double mm : {2.0, 8.0}) {
    FramePool pool(kFrames, e.roi.width, e.roi.height);
    std::vector<FrameRef> frames;
    std::vector<double> iris;  // px across, for the largest pupil the step looks for
    for (int k = 0; k < kFrames; ++k) {
      double h, v, t;
      gaze_of(k, h, v, t);
      const RenderedEyeState st = e.state(h, v, t, mm);
      iris.push_back(rendered_eye_truth(e.p, 0, e.eye, st).iris_diameter);
      FrameRef frame = pool.acquire();
      Frame& f = *frame.writable();
      f.resize(e.roi.width, e.roi.height);
      f.mutable_info().roi = e.roi;
      render_rendered_eye(f, e.p, 0, st, e.roi, 5000 + static_cast<std::uint64_t>(k));
      frames.push_back(std::move(frame));
    }
    double least_us = 1e12;
    double sink = 0;
    for (int round = 0; round < 7; ++round) {
      const auto start = std::chrono::steady_clock::now();
      for (int k = 0; k < kFrames; ++k) {
        PupilParams pp = e.pupil;
        pp.max_radius = 0.5 * iris[static_cast<std::size_t>(k)];
        const EyeImage image{frames[static_cast<std::size_t>(k)].get(), e.eye, e.roi, {}};
        const PupilMeasure m = refine_pupil(image, approximate_pupil(image, pp), pp);
        const PupilShapeFit fit = fit_pupil_shape(m.cx, m.cy, m.radii.data(), m.angles, pp.harmonics, pp.shape_prior);
        sink += m.cx + fit.radius;
      }
      least_us = std::min(least_us, std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count() / kFrames);
    }
    REQUIRE(std::isfinite(sink));
    WARN("pupil " << mm << " mm: " << least_us << " us a frame (the least of 7 rounds of 8 frames; a frame at 500 Hz is " << kPeriodUs << " us)");
    CHECK(least_us < kPeriodUs);
  }
}
