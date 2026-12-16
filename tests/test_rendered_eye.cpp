// The rendered eyes (RENDERED-EYE-SPEC), in the core: repeatable frames, and the measured pupil,
// glints and torsion against the ray tracer's ground truth.
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <functional>
#include <sstream>
#include <fstream>
#include <filesystem>
#include <numbers>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "openiris/clock.hpp"
#include "openiris/eye_model.hpp"
#include "openiris/euler.hpp"
#include "openiris/eye_population.hpp"
#include "openiris/playback.hpp"
#include "openiris/pupil.hpp"
#include "openiris/rendered_eye.hpp"
#include "openiris/settings.hpp"
#include "openiris/source.hpp"
#include "openiris/tracker.hpp"
#include "rendered_support.hpp"
#include "rig_support.hpp"
#include "test_family.hpp"

using namespace oi;

namespace {


bool wait_until(const std::function<bool()>& done, double seconds) {
  const double end = now() + seconds;
  while (now() < end) {
    if (done()) return true;
    sleep_until(now() + 0.01);
  }
  return done();
}

/// Waits until `count` (frames tracked, frame sets written) reaches `n`, however slowly they come:
/// gives up only when it hasn't grown for `stalled` seconds. A busy computer renders the eyes
/// slowly, six cameras' worth most slowly, so a deadline would fail a slow run, not only a stuck one.
///
/// The tests below that wait this way track as fast as possible, not in real time: on a busy
/// computer each rendered camera then falls behind the clock on its own and skips to a different
/// frame, and a frame set needs every camera's frame of the same number, so six cameras in real
/// time can stop making frame sets at all. These tests check views, settings and recordings, not
/// the pace.
bool wait_for_count(const std::function<std::uint64_t()>& count, std::uint64_t n, double stalled = 30.0) {
  std::uint64_t last = count();
  double grew = now();
  while (last < n) {
    if (now() - grew > stalled) return false;
    sleep_until(now() + 0.01);
    if (const std::uint64_t c = count(); c != last) {
      last = c;
      grew = now();
    }
  }
  return true;
}

struct Image {
  FramePool pool{1, 2048, 2048};
  FrameRef frame;
};

void render(Image& img, const RenderedEyeParams& p, const RenderedEyeState& s, int camera = 0, std::uint64_t seed = 1,
            Rect roi = {}) {
  if (roi.empty()) roi = Rect{0, 0, p.width, p.height};
  img.frame.reset();
  img.frame = img.pool.acquire();
  Frame& f = *img.frame.writable();
  f.resize(roi.width, roi.height);
  f.mutable_info().roi = roi;
  render_rendered_eye(f, p, camera, s, roi, seed);
}

std::vector<std::uint8_t> pixels(const Frame& f) {
  std::vector<std::uint8_t> v;
  for (int y = 0; y < f.height(); ++y) v.insert(v.end(), f.row(y), f.row(y) + f.width());
  return v;
}

/// An eye still at (h, v), with torsion and a pupil diameter, lids wide open.
RenderedEyeState looking(double h, double v, double torsion = 0, double pupil = 4.0, bool listing = true) {
  RenderedEyeState s;
  s.h = h;
  s.v = v;
  s.torsion = torsion;
  s.listing = listing;
  s.pupil_diameter = pupil;
  s.upper_lid = 30;
  s.lower_lid = -32;
  return s;
}

/// The pipeline's pupil, the first pass (oi.pupil_approx.blob) then the refined pupil
/// (oi.pupil.centroid), with the settings a user would choose for this eye: the largest pupil radius a
/// bit above this one, and the eye's region around the iris. (Some setups see skin as dark as the
/// pupil, and wider, far from the LED: the region leaves it out.)
PupilMeasure measure_pupil(const Frame& f, const RenderedEyeTruth& t) {
  PupilParams pp;
  pp.max_radius = 1.35 * std::sqrt(t.pupil_area / kPi) + 4;
  const double half = 0.5 * t.iris_diameter;
  const Rect roi = f.info().roi;
  const int x0 = std::max(static_cast<int>(t.iris_x - half), roi.x), y0 = std::max(static_cast<int>(t.iris_y - half), roi.y);
  const int x1 = std::min(static_cast<int>(t.iris_x + half), roi.x + roi.width);
  const int y1 = std::min(static_cast<int>(t.iris_y + half), roi.y + roi.height);
  const EyeImage e{&f, Eye::Left, Rect{x0, y0, x1 - x0, y1 - y0}, {}};
  return refine_pupil(e, approximate_pupil(e, pp), pp);
}

/// The centroid of every pixel darker than the threshold on a coarse grid: how the first pass
/// worked before it was a blob detector.
bool plain_dark_centroid(const Frame& f, double threshold, double& cx, double& cy) {
  const Rect roi = f.info().roi;
  double sx = 0, sy = 0, n = 0;
  for (int y = 0; y < f.height(); y += 4) {
    for (int x = 0; x < f.width(); x += 4) {
      if (f.at(x, y) < threshold) sx += x + roi.x, sy += y + roi.y, n += 1;
    }
  }
  if (n == 0) return false;
  cx = sx / n;
  cy = sy / n;
  return true;
}

/// The truth of a frame the tracker's rendered source made, from the frame's view: its time is
/// the time the eye was rendered at. (The tracker's source comes from the plugin's module, a copy of
/// this code apart from the one linked into the tests: the truth is computed again, not asked of it.)
RenderedEyeTruth truth_of(const ViewInfo& vi, const RenderedEyeParams& p) {
  const Eye eye = vi.camera == 0 ? Eye::Left : Eye::Right;
  return rendered_eye_truth(p, vi.camera, rendered_eye_state(eye, vi.hw_timestamp, p));
}

/// Whether a P1 touches the pupil's edge: the pupil stage then can't see the edge under it.
bool glint_on_edge(const RenderedEyeTruth& t) {
  const double r = std::sqrt(t.pupil_area / kPi);
  for (int j = 0; j < t.leds; ++j) {
    const PurkinjeImage& g = t.purkinje[static_cast<std::size_t>(j)][0];
    if (g.visible && std::abs(std::hypot(g.x - t.pupil_x, g.y - t.pupil_y) - r) < 7) return true;
  }
  return false;
}

/// The centroid of brightness above `level` in a square around (x, y): how the P4 stages measure
/// P1 (above the glint threshold) and P4 (above the pupil's level).
bool spot_centroid(const Frame& f, double x, double y, int half, double level, double& cx, double& cy) {
  const Rect roi = f.info().roi;
  double sw = 0, sx = 0, sy = 0;
  for (int yy = static_cast<int>(y) - half; yy <= static_cast<int>(y) + half; ++yy) {
    for (int xx = static_cast<int>(x) - half; xx <= static_cast<int>(x) + half; ++xx) {
      const int lx = xx - roi.x, ly = yy - roi.y;
      if (lx < 0 || ly < 0 || lx >= f.width() || ly >= f.height()) continue;
      const double w = f.at(lx, ly) - level;
      if (w <= 0) continue;
      sw += w;
      sx += w * xx;
      sy += w * yy;
    }
  }
  if (sw <= 0) return false;
  cx = sx / sw;
  cy = sy / sw;
  return true;
}

/// The iris's pattern around (cx, cy), between two radii, as a function of the angle (1/4°).
std::vector<double> iris_profile(const Frame& f, double cx, double cy, double r0, double r1) {
  constexpr int kAngles = 1440;
  std::vector<double> prof(kAngles, 0.0);
  for (int a = 0; a < kAngles; ++a) {
    const double th = kTwoPi * a / kAngles;
    double sum = 0;
    for (int k = 0; k < 24; ++k) {
      const double r = r0 + (r1 - r0) * (k + 0.5) / 24;
      const double x = cx + r * std::cos(th), y = cy + r * std::sin(th);
      const int x0 = static_cast<int>(std::floor(x)), y0 = static_cast<int>(std::floor(y));
      const double fx = x - x0, fy = y - y0;
      const double v = (1 - fy) * ((1 - fx) * f.at(x0, y0) + fx * f.at(x0 + 1, y0)) + fy * ((1 - fx) * f.at(x0, y0 + 1) + fx * f.at(x0 + 1, y0 + 1));
      sum += v;
    }
    prof[static_cast<std::size_t>(a)] = sum / 24;
  }
  // Remove the mean, so the correlation sees the pattern, not the brightness.
  double mean = 0;
  for (double v : prof) mean += v;
  mean /= kAngles;
  for (double& v : prof) v -= mean;
  return prof;
}

/// The rotation (deg, image convention: clockwise as displayed) that takes `ref` to `cur`.
double rotation(const std::vector<double>& ref, const std::vector<double>& cur) {
  const int n = static_cast<int>(ref.size());
  auto corr = [&](int shift) {
    double s = 0;
    for (int i = 0; i < n; ++i) s += ref[static_cast<std::size_t>(i)] * cur[static_cast<std::size_t>((i + shift + n) % n)];
    return s;
  };
  int best = 0;
  double best_c = -1e300;
  for (int s = -80; s <= 80; ++s) {  // ±20°
    const double c = corr(s);
    if (c > best_c) {
      best_c = c;
      best = s;
    }
  }
  const double cm = corr(best - 1), c0 = corr(best), cp = corr(best + 1);
  const double sub = 0.5 * (cm - cp) / (cm - 2 * c0 + cp);
  return (best + sub) * 360.0 / n;
}

}  // namespace

TEST_CASE("rendered eyes: a frame is the same byte for byte, twice and with any number of threads", "[rendered]") {
  RenderedEyeParams p;
  const RenderedEyeState s = rendered_eye_state(Eye::Left, 0.8, p);
  Image a, b, c;
  render(a, p, s, 0, 42);
  render(b, p, s, 0, 42);
  p.threads = 1;
  render(c, p, s, 0, 42);
  REQUIRE(pixels(*a.frame) == pixels(*b.frame));
  REQUIRE(pixels(*a.frame) == pixels(*c.frame));
  // Another noise seed changes only the noise.
  p.threads = 0;
  Image d;
  render(d, p, s, 0, 43);
  REQUIRE(pixels(*a.frame) != pixels(*d.frame));
}

TEST_CASE("rendered eyes: a region of interest is that part of the sensor", "[rendered]") {
  RenderedEyeParams p;
  p.noise = 0;
  const RenderedEyeState s = rendered_eye_state(Eye::Right, 0.3, p);
  Image full, part;
  render(full, p, s, 1);
  const Rect roi{200, 150, 240, 180};
  render(part, p, s, 1, 1, roi);
  int differ = 0;
  for (int y = 3; y < roi.height - 3; ++y) {
    for (int x = 3; x < roi.width - 3; ++x) differ += part.frame->at(x, y) != full.frame->at(x + roi.x, y + roi.y);
  }
  REQUIRE(differ == 0);  // away from the region's edge, where the blur and the edge test see less
}

TEST_CASE("rendered eyes: what the camera sees of the head is kept from frame to frame, and follows every change of the head", "[rendered]") {
  RenderedEyeParams p;
  p.noise = 0;
  const RenderedEyeState wide = looking(2, -1), narrow = [] {
    RenderedEyeState s = looking(-3, 4);
    s.upper_lid = 6;  // the lids half closed: the margins moved a long way
    s.lower_lid = -8;
    return s;
  }();
  Image a, b, roi, rolled, back, brighter;
  render(a, p, wide);  // the head's map is made here, with these lids
  render(b, p, narrow);
  // A region the map has not been made for (made fresh, with these lids) is the same part of the picture as the frame that used the kept map.
  const Rect region{120, 80, 400, 330};
  render(roi, p, narrow, 0, 1, region);
  int differ = 0;
  for (int y = 3; y < region.height - 3; ++y) {
    for (int x = 3; x < region.width - 3; ++x) differ += roi.frame->at(x, y) != b.frame->at(x + region.x, y + region.y);
  }
  REQUIRE(differ == 0);
  REQUIRE(pixels(*a.frame) != pixels(*b.frame));
  // A change of the head (a roll, the lights' power) makes another picture of the skin, and the old head's picture comes back with it.
  RenderedEyeParams q = p;
  q.head_roll = 9;
  render(rolled, q, narrow);
  REQUIRE(pixels(*rolled.frame) != pixels(*b.frame));
  q = p;
  q.led_power = 1.6;
  render(brighter, q, narrow);
  REQUIRE(pixels(*brighter.frame) != pixels(*b.frame));
  render(back, p, narrow);
  REQUIRE(pixels(*back.frame) == pixels(*b.frame));
}

TEST_CASE("rendered eyes: the measured pupil is the pupil seen through the cornea", "[rendered]") {
  RenderedEyeParams p;
  Image img;
  for (const double noise : {0.0, 2.0}) {
    p.noise = noise;
    double worst = 0, worst_glint = 0, refraction_min = 1e9, refraction_max = 0;
    for (const auto [h, v] : {std::pair{0.0, 0.0}, {15.0, 0.0}, {-15.0, 0.0}, {0.0, 12.0}, {0.0, -12.0}, {12.0, 10.0}, {-12.0, -8.0},
                              {8.0, -5.0}, {-6.0, 6.0}}) {
      const RenderedEyeState s = looking(h, v);
      const RenderedEyeTruth t = rendered_eye_truth(p, 0, s);
      INFO("gaze " << h << ", " << v << " deg, noise " << noise);
      REQUIRE(t.pupil_edge_visible == 1.0);
      render(img, p, s);
      const PupilMeasure m = measure_pupil(*img.frame, t);
      REQUIRE(m.good());
      const double err = std::hypot(m.cx - t.pupil_x, m.cy - t.pupil_y);
      const double refraction = std::hypot(t.pupil_x - t.pupil_unrefracted_x, t.pupil_y - t.pupil_unrefracted_y);
      const double err_unrefracted = std::hypot(m.cx - t.pupil_unrefracted_x, m.cy - t.pupil_unrefracted_y);
      INFO("error " << err << " px; refraction moved the pupil " << refraction << " px; error against the straight projection "
                    << err_unrefracted << " px; area " << m.area << " vs " << t.pupil_area);
      const bool glint = glint_on_edge(t);
      INFO((glint ? "P1 on the pupil's edge" : "P1 away from the pupil's edge"));
      REQUIRE(err < (glint ? 1.5 : 0.4));
      REQUIRE(std::abs(m.area - t.pupil_area) / t.pupil_area < 0.03);
      if (!glint) REQUIRE(err < refraction / 5);  // the test can tell the refracted pupil from the real one
      (glint ? worst_glint : worst) = std::max(glint ? worst_glint : worst, err);
      refraction_min = std::min(refraction_min, refraction);
      refraction_max = std::max(refraction_max, refraction);
    }
    WARN("noise " << noise << ": pupil within " << worst << " px of the truth through the cornea (" << worst_glint
                  << " px with P1 on its edge); the cornea moved it " << refraction_min << " to " << refraction_max << " px ("
                  << refraction_min * 0.045 << " to " << refraction_max * 0.045 << " mm)");
  }
}

TEST_CASE("rendered eyes: the pupil's first pass finds the pupil on the whole sensor, past the lashes", "[rendered]") {
  // The whole 640 x 480 sensor, with the default settings: the lashes, the lid's crease and the eye's
  // shaded corners are as dark as the pupil, and pull a plain centroid of dark pixels far away.
  RenderedEyeParams p;
  Image img;
  int compared = 0;
  double worst_first = 0, worst_refined = 0, nearest_plain = 1e9;
  for (int camera = 0; camera < 2; ++camera) {
    const Eye eye = camera == 0 ? Eye::Left : Eye::Right;
    for (const auto [h, v] : {std::pair{0.0, 0.0}, {-12.0, 6.0}, {12.0, -6.0}, {6.0, 12.0}, {-6.0, -12.0}, {15.0, 10.0}}) {
      const RenderedEyeState s = rendered_eye_looking(eye, 0.0, h, v, p);  // the lids follow the gaze
      render(img, p, s, camera);
      const RenderedEyeTruth t = rendered_eye_truth(p, camera, s);
      if (t.pupil_edge_visible < 1.0) continue;
      const Frame& f = *img.frame;
      const EyeImage e{&f, eye, f.info().roi, {}};
      const PupilParams pp;  // the defaults
      const double r = std::sqrt(t.pupil_area / kPi);
      INFO("camera " << camera << ", gaze " << h << ", " << v);
      double px = 0, py = 0;
      REQUIRE(plain_dark_centroid(f, pp.threshold, px, py));
      nearest_plain = std::min(nearest_plain, std::hypot(px - t.pupil_x, py - t.pupil_y));
      const PupilMeasure first = approximate_pupil(e, pp);
      REQUIRE(first.good());
      const double err_first = std::hypot(first.cx - t.pupil_x, first.cy - t.pupil_y);
      REQUIRE(err_first < 0.1 * r);  // within a tenth of the pupil's radius (the grid is 4 px)
      REQUIRE(std::abs(first.area / t.pupil_area - 1) < 0.15);
      const PupilMeasure m = refine_pupil(e, first, pp);
      REQUIRE(m.good());
      const double err = std::hypot(m.cx - t.pupil_x, m.cy - t.pupil_y);
      REQUIRE(err < 0.75);
      worst_first = std::max(worst_first, err_first);
      worst_refined = std::max(worst_refined, err);
      ++compared;
    }
  }
  REQUIRE(compared >= 10);
  REQUIRE(nearest_plain > 30);  // what lashes do to a plain centroid: the test has them in view
  WARN("whole sensor, lashes in view: first pass within " << worst_first << " px of the pupil, refined within "
       << worst_refined << " px (a plain dark-pixel centroid: " << nearest_plain << " px or more)");
}

TEST_CASE("rendered eyes: the pupil's first pass finds no pupil under a closed lid, in the eye's region, and the pupil while it shows (D605)", "[rendered]") {
  // The upper lid sweeping from wide open to shut, four gazes, in a region round the iris (the setting a user gives to leave out what
  // is dark far from the eye: Center eyes). Before D605 a closing lid's lashes and shade, always a dark blob in the region, were taken
  // for the pupil in 10 of the 33 frames where it was hidden.
  RenderedEyeParams p;
  Image img;
  // The smallest pupil the pupil step takes for this eye, as it sets it (D595): the kind of eye's smallest, as the cornea shows it, halved,
  // and halved again for a scale that may be off by 2.
  const EyePopulation& kind = EyePopulations::instance().human();
  const double smallest_mm = 0.25 * cornea_magnification(kind.shape()) * kind.mm(kind.pupil_min);
  int hidden = 0, open = 0, hidden_taken = 0, open_lost = 0, whole_taken = 0;
  double worst = 0;
  for (const auto [h, v] : {std::pair{0.0, 0.0}, {-12.0, 6.0}, {12.0, -6.0}, {6.0, 12.0}}) {
    for (double up = 30; up >= -30; up -= 3) {
      RenderedEyeState s = rendered_eye_looking(Eye::Left, 0.0, h, v, p);
      s.upper_lid = up;
      s.lower_lid = -32;
      s.pupil_diameter = 4.0;
      const RenderedEyeTruth t = rendered_eye_truth(p, 0, Eye::Left, s);
      if (t.pupil_edge_visible > 0.15 && t.pupil_edge_visible < 0.9) continue;  // part of it shows: either answer is fair
      render(img, p, s);
      const Frame& f = *img.frame;
      const double half = 0.5 * t.iris_diameter;
      const int x0 = std::max(static_cast<int>(t.iris_x - half), 0), y0 = std::max(static_cast<int>(t.iris_y - half), 0);
      const int x1 = std::min(static_cast<int>(t.iris_x + half), f.width()), y1 = std::min(static_cast<int>(t.iris_y + half), f.height());
      const EyeImage e{&f, Eye::Left, Rect{x0, y0, x1 - x0, y1 - y0}, {}};
      PupilParams pp;
      pp.min_radius = smallest_mm / t.mm_per_px;
      const PupilMeasure first = approximate_pupil(e, pp);
      INFO("gaze " << h << ", " << v << ", upper lid " << up << ", the pupil shows " << t.pupil_edge_visible);
      if (t.pupil_edge_visible <= 0.15) {
        ++hidden;
        hidden_taken += first.good() ? 1 : 0;
        INFO("mm/px " << t.mm_per_px << ", first pass at " << first.cx << ", " << first.cy << " diameter " << first.diameter << " px, the pupil at " << t.pupil_x << ", " << t.pupil_y << " diameter " << 2 * std::sqrt(t.pupil_area / kPi));
        CHECK_FALSE(first.good());
        whole_taken += approximate_pupil(EyeImage{&f, Eye::Left, f.info().roi, {}}, pp).good() ? 1 : 0;
      } else {
        ++open;
        if (!first.good()) {
          ++open_lost;
        } else {
          worst = std::max(worst, std::hypot(first.cx - t.pupil_x, first.cy - t.pupil_y));
        }
      }
    }
  }
  REQUIRE(hidden >= 20);
  REQUIRE(open >= 20);
  CHECK(open_lost == 0);
  CHECK(worst < 1.0);
  WARN("a closing lid, in the iris's box: a pupil taken in " << hidden_taken << " of " << hidden << " frames with it hidden, lost in " << open_lost
       << " of " << open << " with it open, within " << worst << " px of it; on the whole sensor, the eye's shaded corner is taken in "
       << whole_taken << " of the hidden (an eye region leaves it out)");
}

TEST_CASE("rendered eyes: P1 and P4 measured as the P4 stages do match the truth", "[rendered]") {
  RenderedEyeParams p;
  Image img;
  for (const double noise : {0.0, 2.0}) {
    p.noise = noise;
    double worst1 = 0, worst4 = 0, span = 0;
    double p41_min = 1e9, p41_max = -1e9;
    for (const auto [h, v] : {std::pair{0.0, 0.0}, {5.0, 0.0}, {-5.0, 0.0}, {0.0, 4.0}, {0.0, -4.0}, {4.0, 3.0}}) {
      const RenderedEyeState s = looking(h, v, 0, 5.0);
      const RenderedEyeTruth t = rendered_eye_truth(p, 0, s);
      INFO("gaze " << h << ", " << v << " deg, noise " << noise);
      const PurkinjeImage& t1 = t.purkinje[0][0];
      const PurkinjeImage& t4 = t.purkinje[0][3];
      REQUIRE(t1.visible);
      REQUIRE(t4.visible);
      render(img, p, s);
      double x1, y1, x4, y4;
      REQUIRE(spot_centroid(*img.frame, t1.x, t1.y, 10, 250, x1, y1));  // the saturated spot
      REQUIRE(spot_centroid(*img.frame, t4.x, t4.y, 5, 60, x4, y4));    // above the pupil's level
      const double e1 = std::hypot(x1 - t1.x, y1 - t1.y), e4 = std::hypot(x4 - t4.x, y4 - t4.y);
      INFO("P1 error " << e1 << " px, P4 error " << e4 << " px");
      REQUIRE(e1 < 0.3);
      REQUIRE(e4 < 0.3);
      worst1 = std::max(worst1, e1);
      worst4 = std::max(worst4, e4);
      p41_min = std::min(p41_min, t4.x - t1.x);
      p41_max = std::max(p41_max, t4.x - t1.x);
    }
    span = p41_max - p41_min;
    WARN("noise " << noise << ": P1 within " << worst1 << " px, P4 within " << worst4 << " px of the truth; P4 - P1 spans "
                  << span << " px horizontally over 10 deg");
  }
}

TEST_CASE("rendered eyes: P2, P3 and P4 are as dim, against P1, as their surfaces' small index steps make them", "[rendered]") {
  // The Fresnel reflectance at normal incidence, and what each reflection keeps of the light on the
  // way in and out. The lens reflects at its cortex (1.386), not with the uniform lens's 1.42.
  auto fresnel = [](double a, double b) { return (a - b) * (a - b) / ((a + b) * (a + b)); };
  const double r1 = fresnel(1.0, 1.3771), r2 = fresnel(1.3771, 1.3374), r3 = fresnel(1.3374, 1.386), r4 = fresnel(1.386, 1.336);
  const double t1 = (1 - r1) * (1 - r1), t2 = (1 - r2) * (1 - r2), t3 = (1 - r3) * (1 - r3);
  const double expected[4] = {r1, t1 * r2, t1 * t2 * r3, t1 * t2 * t3 * r4};
  RenderedEyeParams p;
  p.setup = RenderedSetup::Dpi;
  p.noise = 0;
  const RenderedEyeState s = rendered_eye_looking(Eye::Left, 0, -8, -3, p);  // all four in the pupil
  const RenderedEyeTruth t = rendered_eye_truth(p, 0, s);
  for (int k = 0; k < 4; ++k) {
    const PurkinjeImage& pi = t.purkinje[0][static_cast<std::size_t>(k)];
    INFO("P" << k + 1 << ": reflectance " << pi.reflectance << ", expected " << expected[k]);
    REQUIRE(pi.visible);
    REQUIRE(std::abs(pi.reflectance / expected[k] - 1) < 0.03);  // the light comes in about 8° off normal
  }
  const double p1_over_p4 = t.purkinje[0][0].reflectance / t.purkinje[0][3].reflectance;
  REQUIRE(p1_over_p4 > 70);   // "about 100 times dimmer" on real eyes
  REQUIRE(p1_over_p4 < 90);
  REQUIRE(t.purkinje[0][1].reflectance < 0.7 * t.purkinje[0][3].reflectance);  // P2 the dimmest

  // And the image: P1 unsaturated at a low LED power, P3 and P4 at a higher one; their brightness
  // above the pupil's (all three are seen in it), per unit of power, in the reflectances' ratios.
  Image dim, bright;
  RenderedEyeParams lo = p, hi = p;
  lo.led_power = 0.008;
  hi.led_power = 0.5;
  render(dim, lo, s);
  render(bright, hi, s);
  const double pupil_r = std::sqrt(t.pupil_area / kPi);
  auto above = [&](const Frame& f, const PurkinjeImage& pi) {
    const int x = static_cast<int>(std::lround(pi.x)), y = static_cast<int>(std::lround(pi.y));
    double peak = 0;
    for (int yy = y - 3; yy <= y + 3; ++yy)
      for (int xx = x - 3; xx <= x + 3; ++xx) peak = std::max(peak, static_cast<double>(f.at(xx, yy)));
    std::vector<double> pupil;
    for (int yy = static_cast<int>(t.pupil_y - pupil_r); yy <= static_cast<int>(t.pupil_y + pupil_r); yy += 2) {
      for (int xx = static_cast<int>(t.pupil_x - pupil_r); xx <= static_cast<int>(t.pupil_x + pupil_r); xx += 2) {
        if (std::hypot(xx - t.pupil_x, yy - t.pupil_y) < 0.8 * pupil_r) pupil.push_back(f.at(xx, yy));
      }
    }
    std::nth_element(pupil.begin(), pupil.begin() + static_cast<std::ptrdiff_t>(pupil.size() / 2), pupil.end());
    return peak - pupil[pupil.size() / 2];
  };
  const double p1 = above(*dim.frame, t.purkinje[0][0]) / lo.led_power;
  REQUIRE(above(*dim.frame, t.purkinje[0][0]) < 250);  // not saturated
  std::string image;
  for (const int k : {2, 3}) {
    const PurkinjeImage& pi = t.purkinje[0][static_cast<std::size_t>(k)];
    const double ratio = above(*bright.frame, pi) / hi.led_power / p1;
    image += " P" + std::to_string(k + 1) + " " + std::to_string(ratio / (pi.reflectance / t.purkinje[0][0].reflectance));
    INFO("P" << k + 1 << " / P1 in the image " << ratio << ", reflectances " << pi.reflectance / t.purkinje[0][0].reflectance);
    REQUIRE(std::abs(ratio / (pi.reflectance / t.purkinje[0][0].reflectance) - 1) < 0.1);
  }
  WARN("P1 reflects " << 100 * t.purkinje[0][0].reflectance << " %; P2, P3 and P4 are " << t.purkinje[0][0].reflectance / t.purkinje[0][1].reflectance
       << ", " << t.purkinje[0][0].reflectance / t.purkinje[0][2].reflectance << " and " << p1_over_p4
       << " times dimmer; in the image, measured / expected:" << image);
}

TEST_CASE("rendered eyes: a P3 behind the iris is found, and hidden", "[rendered]") {
  // Looking straight at the dpi camera, P3 falls on the pupil's edge: its center is behind the iris,
  // part of its disc shows.
  RenderedEyeParams p;
  p.setup = RenderedSetup::Dpi;
  const RenderedEyeTruth t = rendered_eye_truth(p, 0, rendered_eye_looking(Eye::Left, 0, 0, 0, p));
  const PurkinjeImage& p3 = t.purkinje[0][2];
  REQUIRE(p3.found);
  REQUIRE_FALSE(p3.visible);
  const double r = std::sqrt(t.pupil_area / kPi);
  // At the edge: within 0.9 px of it with the lens's front a sphere, 9.0 px (0.18 of the pupil's radius) with its conic (D619, Q -3.13: the surface flattens away from the axis).
  REQUIRE(std::abs(std::hypot(p3.x - t.pupil_x, p3.y - t.pupil_y) - r) < 12);
  REQUIRE(p3.reflectance > 0);
}

TEST_CASE("rendered eyes: P4 - P1 follows the eye's rotation", "[rendered]") {
  // Dual Purkinje imaging: P1 and P4 move by different amounts when the eye turns.
  RenderedEyeParams p;
  const RenderedEyeTruth a = rendered_eye_truth(p, 0, looking(-3, 0, 0, 5.0));
  const RenderedEyeTruth b = rendered_eye_truth(p, 0, looking(3, 0, 0, 5.0));
  const double d1 = b.purkinje[0][0].x - a.purkinje[0][0].x;
  const double d4 = b.purkinje[0][3].x - a.purkinje[0][3].x;
  const double dp = b.pupil_x - a.pupil_x;
  INFO("over 6 deg: P1 moves " << d1 << " px, P4 " << d4 << " px, the pupil " << dp << " px");
  // The picture as the pipeline sees it is a camera facing the eye's: the eye turning to the subject's right moves everything left in the image.
  REQUIRE(dp < 0);
  REQUIRE(d1 < 0);
  REQUIRE(d4 < d1);  // P4 moves almost as much as the pupil, P1 about half as much
  REQUIRE(std::abs(d4 - d1) > 10);
}

TEST_CASE("rendered eyes: torsion turns the iris pattern by the true angle", "[rendered]") {
  RenderedEyeParams p;
  p.noise = 2;
  Image ref, cur;
  for (const double torsion : {5.0, -3.0}) {
    const RenderedEyeState s0 = looking(0, 0, 0.0, 4.0, false);
    const RenderedEyeState s1 = looking(0, 0, torsion, 4.0, false);
    const RenderedEyeTruth t0 = rendered_eye_truth(p, 0, s0), t1 = rendered_eye_truth(p, 0, s1);
    REQUIRE(std::abs(t1.torsion - torsion) < 1e-9);
    render(ref, p, s0, 0, 1);
    render(cur, p, s1, 0, 2);
    const double rp = std::sqrt(t0.pupil_area / kPi);
    const auto a = iris_profile(*ref.frame, t0.pupil_x, t0.pupil_y, 1.3 * rp, 2.1 * rp);
    const auto b = iris_profile(*cur.frame, t1.pupil_x, t1.pupil_y, 1.3 * rp, 2.1 * rp);
    const double measured = rotation(a, b);
    // Seen by a camera facing the eye, the subject's clockwise is counterclockwise in the image.
    INFO("torsion " << torsion << " deg, measured " << measured << " deg in the image");
    REQUIRE(std::abs(measured + torsion) < 0.15);
    WARN("torsion " << torsion << " deg: the iris pattern turned " << measured << " deg in the image");
  }
}

TEST_CASE("rendered eyes: every camera setup and light preset renders an eye with its reflections", "[rendered]") {
  Image img;
  for (const auto setup : {RenderedSetup::Goggles, RenderedSetup::Headset, RenderedSetup::Desk, RenderedSetup::Dpi}) {
    for (const auto lights : {RenderedLights::One, RenderedLights::Two, RenderedLights::Ring, RenderedLights::Coaxial}) {
      RenderedEyeParams full;
      full.setup = setup;
      full.lights = lights;
      INFO(to_string(setup) << " / " << to_string(lights));
      const RenderedEyeState s = looking(0, 0);
      const RenderedEyeTruth t = rendered_eye_truth(full, 0, s);
      REQUIRE(std::isfinite(t.pupil_x));
      REQUIRE(t.pupil_x > 0);
      REQUIRE(t.pupil_x < 640);
      REQUIRE(t.leds == (lights == RenderedLights::Two ? 2 : lights == RenderedLights::Ring ? 4 : 1));
      for (int j = 0; j < t.leds; ++j) REQUIRE(t.purkinje[static_cast<std::size_t>(j)][0].found);  // P1 of every LED
      render(img, full, s);
      const PupilMeasure m = measure_pupil(*img.frame, t);
      if (lights == RenderedLights::Coaxial) {
        // A bright pupil: brighter than the iris, so a dark-pupil tracker doesn't find it there.
        const int x = static_cast<int>(std::lround(t.pupil_x)), y = static_cast<int>(std::lround(t.pupil_y));
        REQUIRE(img.frame->at(x + 8, y) > 150);
      } else {
        REQUIRE(m.good());
        // Several glints on or in the pupil (two, a ring) pull the pupil stage more than one.
        const double err = std::hypot(m.cx - t.pupil_x, m.cy - t.pupil_y);
        REQUIRE(err < (lights == RenderedLights::One ? 1.5 : 6.0));
        if (err > 0.5) WARN(to_string(setup) << " / " << to_string(lights) << ": pupil " << err << " px from the truth");
      }
    }
  }
}

TEST_CASE("rendered eyes: the source gives frames, their truth, and its settings", "[rendered]") {
  Settings settings;
  RenderedEyeSource source;
  declare_source_settings(settings, told("oi.cameras.rendered", source));
  settings.set("source.cameras.rendered.noise", 0.0);
  settings.set("source.cameras.rendered.camera1.roi.x", std::int64_t{160});
  settings.set("source.cameras.rendered.camera1.roi.y", std::int64_t{120});
  settings.set("source.cameras.rendered.camera1.roi.width", std::int64_t{320});
  settings.set("source.cameras.rendered.camera1.roi.height", std::int64_t{240});
  REQUIRE(source.cameras().size() == 2);
  REQUIRE(source.cameras()[0].width == 640);
  source.start(Pacing::AsFastAsPossible);
  FramePool pool(2, 640, 480);
  for (int camera = 0; camera < 2; ++camera) {
    FrameRef ref = pool.acquire();
    Frame& f = *ref.writable();
    REQUIRE(source.grab(camera, f));
    REQUIRE(f.info().camera == camera);
    REQUIRE(f.width() == (camera == 0 ? 640 : 320));
    const auto truth = source.truth(camera, f.info().frame_number);
    REQUIRE(truth);
    const PupilMeasure m = measure_pupil(f, *truth);
    REQUIRE(m.good());
    // Full-sensor coordinates, with a ROI too (within the error of a glint on the pupil's edge).
    REQUIRE(std::hypot(m.cx - truth->pupil_x, m.cy - truth->pupil_y) < 1.5);
  }
  REQUIRE_FALSE(source.truth(0, 999999));
  // The arrangement a source draws is a value it is given: a rendered setup in its params (the tools', the tests'), or the rig at Start.
  RenderedEyeParams bench;
  bench.setup = RenderedSetup::Dpi;
  RenderedEyeSource dpi_source(bench);
  dpi_source.start(Pacing::AsFastAsPossible);
  FrameRef ref = pool.acquire();
  REQUIRE(dpi_source.grab(0, *ref.writable()));
  const auto dpi = dpi_source.truth(0, ref->info().frame_number);
  REQUIRE(dpi);
  REQUIRE(dpi->mm_per_px < 0.03);  // high magnification
}

TEST_CASE("rendered eyes: in real time a rig's cameras lose the same frames when the computer is slow", "[rendered]") {
  // Six cameras at 100 Hz, each taken more slowly than the frame period and the 50 ms buffer (the
  // computer busy elsewhere), each at its own pace. They lose frames, but as cameras triggered
  // together do: the same frames, so whatever frame one camera keeps, the others have too, and
  // the frame sets stay complete.
  Settings settings;
  RenderedEyeParams six;
  six.rig = RenderedCameraRig::ThreePerEye;
  constexpr int cameras = 6;
  REQUIRE(rendered_camera_count(six) == cameras);
  RenderedEyeSource source(six);
  declare_source_settings(settings, told("oi.cameras.rendered", source));
  settings.set("source.cameras.rendered.frame_rate", 100.0);
  for (int c = 0; c < cameras; ++c) {  // tiny images: the time is the host's, not the renderer's
    const std::string roi = "source.cameras.rendered.camera" + std::to_string(c) + ".roi.";
    settings.set(roi + "x", std::int64_t{300});
    settings.set(roi + "y", std::int64_t{220});
    settings.set(roi + "width", std::int64_t{32});
    settings.set(roi + "height", std::int64_t{32});
  }
  REQUIRE(source.cameras().size() == static_cast<std::size_t>(cameras));
  source.start(Pacing::RealTime);
  struct Got {
    std::uint64_t number;
    double time;
  };
  std::array<std::vector<Got>, cameras> got;
  std::vector<std::thread> threads;
  const double end = now() + 2.0;
  for (int c = 0; c < cameras; ++c) {
    threads.emplace_back([&, c] {
      FramePool pool(1, 32, 32);
      while (now() < end) {
        FrameRef ref = pool.acquire();
        if (!source.grab(c, *ref.writable())) break;
        got[static_cast<std::size_t>(c)].push_back({ref->info().frame_number, ref->info().hw_timestamp});
        sleep_until(now() + 0.06 + 0.005 * c);
      }
    });
  }
  for (auto& t : threads) t.join();
  source.stop();
  // Each camera's frames come in order, each at its number's time (the truth is computed from it).
  std::uint64_t last_common = ~0ull;
  for (const auto& g : got) {
    REQUIRE(g.size() >= 10);
    for (std::size_t i = 0; i < g.size(); ++i) {
      if (i > 0) REQUIRE(g[i].number > g[i - 1].number);
      REQUIRE(std::abs(g[i].time - static_cast<double>(g[i].number) / 100.0) < 1e-9);
    }
    REQUIRE(2 * g.size() < g.back().number);  // it lost frames: it couldn't keep up
    last_common = std::min(last_common, g.back().number);
  }
  // Up to the last frame every camera reached (they stop at different moments): the frames any
  // camera kept, and those every camera kept.
  std::vector<std::uint64_t> any, every;
  for (const auto& g : got) {
    for (const auto& f : g) {
      if (f.number <= last_common) any.push_back(f.number);
    }
  }
  std::sort(any.begin(), any.end());
  any.erase(std::unique(any.begin(), any.end()), any.end());
  for (const std::uint64_t n : any) {
    const bool all = std::all_of(got.begin(), got.end(), [&](const auto& g) {
      return std::any_of(g.begin(), g.end(), [&](const Got& f) { return f.number == n; });
    });
    if (all) every.push_back(n);
  }
  INFO("frames kept by any camera " << any.size() << ", by every camera " << every.size() << ", up to frame " << last_common);
  REQUIRE(every.size() >= 10);
  REQUIRE(static_cast<double>(every.size()) >= 0.9 * static_cast<double>(any.size()));
}

TEST_CASE("rendered eyes: the tracker tracks them with their profile, against the truth", "[rendered]") {
  Tracker t;
  REQUIRE(t.load_profile("Realistic synthetic eyes, one camera per eye").empty());
  t.commands().invoke("tracking.start");
  const double start = now();
  while (t.stats().live_processed < 30 && now() - start < 30) sleep_until(now() + 0.05);
  REQUIRE(t.stats().live_processed >= 30);
  REQUIRE(SourceRegistry::instance().plugin_of("oi.cameras.rendered") == "core");  // the core's
  const RenderedEyeParams p;  // the profile changes only the frame rate and the ROIs
  int compared = 0;
  double worst = 0;
  for (int k = 0; k < 10; ++k) {
    const auto s = t.latest_sample();
    REQUIRE(s);
    for (const Eye eye : kEyes) {
      const auto c = s->read<out::PupilCenter>(eye);
      const int view = s->layout().view_of(eye);
      REQUIRE(view >= 0);
      const ViewInfo& vi = s->info.views[static_cast<std::size_t>(view)];
      const auto truth = std::optional<RenderedEyeTruth>(truth_of(vi, p));
      if (truth->pupil_edge_visible < 1.0) continue;  // a blink, or a lash over the edge
      REQUIRE(c.good());
      const double err = std::hypot(c->center.x - truth->pupil_x, c->center.y - truth->pupil_y);
      INFO(to_string(eye) << " eye, frame " << vi.frame_number << ": " << err << " px from the truth");
      REQUIRE(err < 1.5);  // the whole pipeline, glints on the pupil's edge included
      worst = std::max(worst, err);
      ++compared;
    }
    sleep_until(now() + 0.1);
  }
  t.commands().invoke("tracking.stop");
  REQUIRE(compared >= 10);
  WARN("the tracker's pupil (default pipeline, rendered-eyes profile) within " << worst << " px of the truth");
}

namespace {

/// The five rigs (RENDERED-EYE-SPEC 6.1), each with its profile, drawn by `model`: the views the
/// tracker makes, and the pupil in each against the truth for that camera and eye.
void track_every_rig(RenderedModel model) {
  struct Case {
    const char* profile;
    RenderedCameraRig rig;
    std::vector<std::pair<int, Eye>> views;  // camera and eye, in the tracker's order
  };
  const std::vector<Case> cases = {
      {"Realistic synthetic eyes, one camera per eye", RenderedCameraRig::OnePerEye, {{0, Eye::Left}, {1, Eye::Right}}},
      {"Realistic synthetic eyes, one camera on one eye", RenderedCameraRig::OneEye, {{0, Eye::Right}}},
      {"Realistic synthetic eyes, one camera for both eyes", RenderedCameraRig::BothEyes, {{0, Eye::Left}, {0, Eye::Right}}},
      {"Realistic synthetic eyes, three cameras per eye", RenderedCameraRig::ThreePerEye,
       {{0, Eye::Left}, {1, Eye::Left}, {2, Eye::Left}, {3, Eye::Right}, {4, Eye::Right}, {5, Eye::Right}}},
      // Five cameras, six views: the middle camera gives each eye a view.
      {"Realistic synthetic eyes, five cameras", RenderedCameraRig::Five,
       {{0, Eye::Left}, {1, Eye::Left}, {3, Eye::Left}, {0, Eye::Right}, {2, Eye::Right}, {4, Eye::Right}}},
  };
  for (const Case& k : cases) {
    INFO(k.profile);
    Tracker t;
    const auto problems = t.load_profile(k.profile);
    for (const auto& problem : problems) UNSCOPED_INFO(problem);
    REQUIRE(problems.empty());
    t.settings().set("source.cameras.rendered.model", std::string(to_string(model)));
    RenderedEyeParams p;  // as the profile has it: the rig, and the sensor of the camera for both eyes
    p.model = model;
    p.rig = k.rig;
    if (k.rig == RenderedCameraRig::BothEyes) p.width = 1280, p.height = 480;
    REQUIRE(static_cast<int>(t.source_contract()["cameras"].size()) == rendered_camera_count(p));
    // Laid out for the profile's views as soon as it's loaded, before tracking starts.
    REQUIRE(t.commands().invoke("samples.layout")["layout"]["views"].size() == k.views.size());
    t.commands().invoke("tracking.start", {{"pacing", "as_fast_as_possible"}});
    REQUIRE(wait_for_count([&] { return t.stats().live_processed; }, 20));
    int compared = 0;
    double worst = 0;
    for (int n = 0; n < 6; ++n) {
      const auto s = t.latest_sample();
      REQUIRE(s);
      REQUIRE(s->layout().view_count() == static_cast<int>(k.views.size()));
      for (int v = 0; v < s->layout().view_count(); ++v) {
        const Eye eye = s->layout().view_eye(v);
        const ViewInfo& vi = s->info.views[static_cast<std::size_t>(v)];
        REQUIRE(vi.camera == k.views[static_cast<std::size_t>(v)].first);
        REQUIRE(eye == k.views[static_cast<std::size_t>(v)].second);
        if (rendered_eyes_of(p, vi.camera).size() > 1) {
          // Each eye in its half: the left eye on the right.
          REQUIRE(vi.region.x == (eye == Eye::Left ? p.width / 2 : 0));
          REQUIRE(vi.region.width == p.width / 2);
        }
        const RenderedEyeTruth truth = rendered_eye_truth(p, vi.camera, eye, rendered_eye_state(eye, vi.hw_timestamp, p));
        if (truth.pupil_edge_visible < 1.0) continue;  // a blink, or a lash over the edge
        const auto c = s->read<out::PupilCenter>(v);
        REQUIRE(c.good());
        const double err = std::hypot(c->center.x - truth.pupil_x, c->center.y - truth.pupil_y);
        INFO("view " << v << ", camera " << vi.camera << ", " << to_string(eye) << " eye: " << err << " px from the truth"
                     << " (found " << c->center.x << ", " << c->center.y << "; truth " << truth.pupil_x << ", " << truth.pupil_y
                     << "; region " << vi.region.x << "," << vi.region.y << " " << vi.region.width << "x" << vi.region.height
                     << "; t " << vi.hw_timestamp << ")");
        REQUIRE(err < 1.5);
        worst = std::max(worst, err);
        ++compared;
      }
      sleep_until(now() + 0.1);
    }
    t.commands().invoke("tracking.stop");
    REQUIRE(compared >= 3 * static_cast<int>(k.views.size()));
    WARN(k.profile << ", " << to_string(model) << ": every view's pupil within " << worst << " px of the truth");
  }
}

}  // namespace

TEST_CASE("rendered eyes: every rig's profile tracks each view against the truth", "[rendered]") {
  track_every_rig(RenderedModel::RayTraced);
}

TEST_CASE("rendered eyes, simple: every rig's profile tracks each view against the truth", "[rendered]") {
  track_every_rig(RenderedModel::Simple);
}

TEST_CASE("rendered eyes: the five cameras stand on a bar below the eyes and share one LED, above the middle one", "[rendered]") {
  RenderedEyeParams p;
  p.rig = RenderedCameraRig::Five;
  const RenderedEyeSource source(p);
  REQUIRE(source.cameras().size() == 5);
  // The bar: 500 mm from the eyes and 15° below them.
  const double forward = 500 * std::cos(15 * kRadPerDeg), below = 500 * std::sin(15 * kRadPerDeg);
  // Every camera's LED, placed from the eye it sees or the point between the eyes, is one light:
  // on the midline, 50 mm above the bar (in tenths of a mm).
  const RigShared shared = rendered_rig_shared(p);
  REQUIRE(shared.lights.size() == 1);
  CHECK(shared.lights[0].x == std::round(forward * 10) / 10);
  CHECK(shared.lights[0].y == 0.0);
  CHECK(shared.lights[0].z == std::round((below - 50) * 10) / 10);  // z is down: the bar is `below` down, the LED 50 mm up from it
  CHECK(shared.lights[0].beam == kDefaultLightBeamDeg);
  CHECK_FALSE(shared.lights_head_fixed);
  for (int c = 0; c < 5; ++c) {
    INFO("camera " << c);
    const CameraRig rig = rendered_camera_rig(p, c);
    CHECK_FALSE(rig.head_fixed);
    CHECK_FALSE(rig.mirror);
    // On the bar, seen from the eye (or the point between the eyes).
    CHECK(std::abs(rig.x - forward) < 1e-9);
    CHECK(std::abs(rig.z - below) < 1e-9);
  }
  // Six views: the middle camera gives each eye a half; the others one eye each.
  const auto views = source.views();
  REQUIRE(views.size() == 6);
  int middle = 0;
  for (const auto& v : views) middle += v.camera == 0 ? 1 : 0;
  CHECK(middle == 2);
}

namespace {
/// A still, noiseless subject on the profile's rendered eyes, so what a camera sees is its geometry alone.
void still_noiseless(Tracker& t) {
  for (const char* off : {"source.cameras.rendered.motion", "source.cameras.rendered.torsion", "source.cameras.rendered.noise", "source.cameras.rendered.pupil_variation"}) {
    REQUIRE(t.settings().set(off, 0.0).empty());
  }
  REQUIRE(t.settings().set("source.cameras.rendered.frame_rate", 30.0).empty());
}
double truth_x(Tracker& t, RenderedEyeSource& source, int camera, Eye eye) {
  const auto sample = t.latest_sample();
  REQUIRE(sample);
  const auto truth = source.truth(camera, eye, sample->info.frame_number);
  REQUIRE(truth);
  return truth->pupil_x;
}
}  // namespace

TEST_CASE("rendered eyes: the cameras are the rig's as of Start; changing the rig while tracking never moves what a camera sees", "[rendered]") {
  Tracker t;
  REQUIRE(t.load_profile("Realistic synthetic eyes, one camera per eye").empty());
  still_noiseless(t);
  t.commands().invoke("tracking.start", {{"pacing", "as_fast_as_possible"}});
  REQUIRE(wait_until([&] { return t.stats().live_processed > 5; }, 60.0));
  auto* source = dynamic_cast<RenderedEyeSource*>(t.source());
  REQUIRE(source);
  const double seen = truth_x(t, *source, 0, Eye::Left);
  REQUIRE(std::isfinite(seen));
  // The rig moves (the engine's belief: a camera calibration, a person typing): the camera's pictures don't.
  const double was = t.settings().to_json().at("rig.camera0.x").get<double>();
  REQUIRE(t.settings().set("rig.camera0.x", was + 25.0).empty());
  const std::uint64_t from = t.latest_sample()->info.frame_number + 5;
  REQUIRE(wait_until([&] { return t.latest_sample()->info.frame_number >= from; }, 60.0));
  CHECK(t.settings().to_json().at("rig.camera0.x").get<double>() == was + 25.0);
  CHECK_THAT(truth_x(t, *source, 0, Eye::Left), Catch::Matchers::WithinAbs(seen, 1e-9));
  t.commands().invoke("tracking.stop");
  // The next Start hands the rig as it is then: the camera is where the rig says.
  t.commands().invoke("tracking.start", {{"pacing", "as_fast_as_possible"}});
  REQUIRE(wait_until([&] { return t.stats().live_processed > 5; }, 60.0));
  CHECK(std::abs(truth_x(t, *source, 0, Eye::Left) - seen) > 1.0);
  t.commands().invoke("tracking.stop");
}

TEST_CASE("rendered eyes: a camera mounted turned delivers a turned frame, and the pipeline still finds the pupil where the truth is", "[rendered]") {
  for (const char* rotation : {"0", "90", "180", "270"}) {
    INFO("rotation " << rotation);
    Tracker t;
    REQUIRE(t.load_profile("Realistic synthetic eyes, one camera per eye").empty());
    still_noiseless(t);
    REQUIRE(t.settings().set("rig.camera0.rotation", std::string(rotation)).empty());
    t.commands().invoke("tracking.start", {{"pacing", "as_fast_as_possible"}});
    REQUIRE(wait_until([&] { return t.stats().live_processed > 5; }, 60.0));
    auto* source = dynamic_cast<RenderedEyeSource*>(t.source());
    REQUIRE(source);
    const auto s = t.latest_sample();
    REQUIRE(s);
    const auto truth = source->truth(0, Eye::Left, s->info.frame_number);
    REQUIRE(truth);
    const auto c = s->read<out::PupilCenter>(0);
    REQUIRE(c.good());
    // The picture the pipeline sees is the turned-back one: 90 and 270 make it taller than wide.
    const bool quarter = std::string(rotation) == "90" || std::string(rotation) == "270";
    const ViewInfo& vi = s->info.views[0];
    CHECK((vi.region.height > vi.region.width) == quarter);
    CHECK(std::hypot(c->center.x - truth->pupil_x, c->center.y - truth->pupil_y) < 1.5);
    t.commands().invoke("tracking.stop");
  }
}

TEST_CASE("rendered eyes: every camera draws every light of the rig, at its own sensor, and a camera that sees no eye shows the noise on black", "[rendered]") {
  Tracker t;
  REQUIRE(t.load_profile("Realistic synthetic eyes, one camera per eye").empty());
  still_noiseless(t);
  const int lights = static_cast<int>(t.settings().snapshot()->rig().shared.lights.size());
  REQUIRE(lights == 2);  // one by each eye's camera: each camera drew its own one
  // Camera 1: its own, smaller sensor, and it sees something else than an eye.
  REQUIRE(t.settings().set("rig.camera1.sensor_width", std::int64_t{320}).empty());
  REQUIRE(t.settings().set("rig.camera1.sensor_height", std::int64_t{240}).empty());
  REQUIRE(t.settings().set("rig.camera1.sees", std::string("scene")).empty());
  t.commands().invoke("tracking.start", {{"pacing", "as_fast_as_possible"}});
  REQUIRE(wait_until([&] { return t.stats().live_processed > 3; }, 60.0));
  t.commands().invoke("tracking.stop");
  auto* source = dynamic_cast<RenderedEyeSource*>(t.source());
  REQUIRE(source);
  const auto cameras = source->cameras();
  REQUIRE(cameras.size() == 2);
  CHECK(cameras[0].width == 640);
  CHECK(cameras[1].width == 320);
  CHECK(cameras[1].height == 240);
  FramePool pool(2, 640, 480);
  FrameRef seen = pool.acquire(), none = pool.acquire();
  REQUIRE(source->grab_full_frame(0, *seen.writable()));
  REQUIRE(source->grab_full_frame(1, *none.writable()));
  CHECK(none->width() == 320);
  CHECK(none->height() == 240);
  int brightest = 0;
  for (int y = 0; y < none->height(); ++y) {
    for (int x = 0; x < none->width(); ++x) brightest = std::max<int>(brightest, none->at(x, y));
  }
  CHECK(brightest == 0);  // no noise, nothing to see
  // Camera 0 has both lights' reflections in its truth.
  const auto truth = rendered_eye_truth(source->params(), 0, Eye::Left, rendered_eye_looking(Eye::Left, 0.0, 0.0, 0.0, source->params()));
  CHECK(truth.leds == lights);
  CHECK(truth.purkinje[0][0].found);
  CHECK(truth.purkinje[1][0].found);
}

TEST_CASE("rendered eyes: a camera added to the rig is drawn at the next Start; more lights than it draws are refused", "[rendered]") {
  Tracker t;
  REQUIRE(t.load_profile("Realistic synthetic eyes, one camera per eye").empty());
  still_noiseless(t);
  t.commands().invoke("settings.set", {{"path", "rig.cameras"}, {"value", 3}});
  REQUIRE(t.settings().set("rig.camera2.sees", std::string("left eye")).empty());
  t.commands().invoke("tracking.start", {{"pacing", "as_fast_as_possible"}});
  REQUIRE(wait_until([&] { return t.stats().live_processed > 3; }, 60.0));
  auto* source = dynamic_cast<RenderedEyeSource*>(t.source());
  REQUIRE(source);
  CHECK(source->cameras().size() == 3);
  CHECK(t.latest_sample()->layout().view_count() == 3);  // camera 2 is a view of the left eye
  CHECK(std::isfinite(truth_x(t, *source, 2, Eye::Left)));
  t.commands().invoke("tracking.stop");
  std::vector<RigLight> many;
  for (int k = 0; k < kRenderedMaxLights + 1; ++k) many.push_back(RigLight{.x = 40.0 + k, .y = 20, .z = -10});
  REQUIRE(t.settings().load_json(rig_lights_values(many), ChangeOrigin::Code).empty());
  try {
    t.commands().invoke("tracking.start");
    FAIL("started with more lights than the rendered eyes draw");
  } catch (const std::exception& e) {
    CHECK(std::string(e.what()).find("at most " + std::to_string(kRenderedMaxLights)) != std::string::npos);
  }
  CHECK(t.state() != State::Tracking);
}

TEST_CASE("rendered eyes: a copied profile keeps the rig, and the copy's cameras draw it", "[rendered]") {
  namespace fs = std::filesystem;
  const fs::path dir = fs::temp_directory_path() / ("openiris2-test-copy-rig-" + std::to_string(static_cast<long long>(now() * 1e6)));
  fs::create_directories(dir);
  Json lights, first_light, cameras;
  {
    Tracker t;
    REQUIRE(t.settings().set("profiles.folder", dir.string()).empty());
    REQUIRE(t.load_profile("Simple synthetic eyes, five cameras, 500 Hz").empty());
    t.save_profile("Copy of the bar", "");  // what Copy does: the profile in use, under a name of its own
    lights = t.settings().to_json().at("rig.lights");
    first_light = t.settings().to_json().at("rig.light1.x");
    cameras = t.settings().to_json().at("rig.cameras");
  }
  Tracker t;
  REQUIRE(t.settings().set("profiles.folder", dir.string()).empty());
  REQUIRE(t.load_profile("Copy of the bar").empty());
  CHECK(t.settings().to_json().at("rig.cameras") == cameras);
  CHECK(t.settings().to_json().at("rig.cameras") == 5);
  CHECK(t.settings().to_json().at("rig.lights") == lights);
  CHECK(t.settings().to_json().at("rig.light1.x") == first_light);
  CHECK(t.settings().to_json().at("rig.camera0.sees") == "both eyes");
  still_noiseless(t);
  t.commands().invoke("tracking.start", {{"pacing", "as_fast_as_possible"}});
  REQUIRE(wait_until([&] { return t.stats().live_processed > 3; }, 60.0));
  auto* source = dynamic_cast<RenderedEyeSource*>(t.source());
  REQUIRE(source);
  CHECK(source->cameras().size() == 5);
  CHECK(t.latest_sample()->layout().view_count() == 6);  // the bar's six views
  CHECK(std::isfinite(truth_x(t, *source, 0, Eye::Left)));
  t.commands().invoke("tracking.stop");
  std::error_code ec;
  fs::remove_all(dir, ec);
}

TEST_CASE("rendered eyes: changing the rig by hand changes the cameras and what each sees", "[rendered]") {
  Tracker t;
  REQUIRE(t.load_profile("Realistic synthetic eyes, one camera per eye").empty());
  auto sees = [&](int c) {
    const int i = t.settings().index_of(camera_sees_path(c));
    REQUIRE(i >= 0);
    return std::get<std::string>(t.settings().snapshot()->value(i));
  };
  auto views_when_tracking = [&] {
    t.commands().invoke("tracking.start");
    REQUIRE(wait_until([&] { return static_cast<bool>(t.latest_sample()); }, 20.0));
    const int n = t.latest_sample()->layout().view_count();
    t.commands().invoke("tracking.stop");
    return n;
  };
  // The rendered eyes draw the rig's cameras (PLUGINS-SPEC 8.15): how many, and what each sees, are the rig's, set by hand.
  auto arrange = [&](int cameras, const std::vector<const char*>& sees_each) {
    t.commands().invoke("settings.set", {{"path", "rig.cameras"}, {"value", cameras}});
    for (std::size_t c = 0; c < sees_each.size(); ++c) {
      REQUIRE(t.settings().set(camera_sees_path(static_cast<int>(c)), std::string(sees_each[c])).empty());
    }
  };
  REQUIRE(sees(1) == "right eye");
  // Six cameras: camera1 is the left eye's second, camera2 to camera5 are new.
  arrange(6, {"left eye", "left eye", "left eye", "right eye", "right eye", "right eye"});
  REQUIRE(views_when_tracking() == 6);
  REQUIRE(sees(1) == "left eye");
  REQUIRE(sees(5) == "right eye");
  // A choice of the user's stays: camera 4 sees nothing.
  REQUIRE(t.settings().set("rig.camera4.sees", std::string("nothing")).empty());
  REQUIRE(views_when_tracking() == 5);
  REQUIRE(sees(4) == "nothing");
  // Back to one per eye.
  arrange(2, {"left eye", "right eye"});
  REQUIRE(views_when_tracking() == 2);
  REQUIRE(sees(1) == "right eye");
  // The camera for both eyes: one camera, both views on it.
  arrange(1, {"both eyes"});
  REQUIRE(views_when_tracking() == 2);
  REQUIRE(sees(0) == "both eyes");
}

TEST_CASE("rendered eyes: six cameras recorded, then reprocessed with their six views", "[rendered]") {
  namespace fs = std::filesystem;
  const fs::path data = fs::temp_directory_path() / ("openiris2-test-rig6-" + std::to_string(static_cast<long long>(now() * 1e6)));
  fs::create_directories(data);
  auto header = [](const fs::path& file) {
    std::ifstream in(file);
    std::string line;
    std::getline(in, line);
    std::vector<std::string> cells;
    std::stringstream ss(line);
    for (std::string cell; std::getline(ss, cell, '\t');) cells.push_back(cell);
    return cells;
  };
  auto has = [](const std::vector<std::string>& h, const std::string& name) {
    return std::find(h.begin(), h.end(), name) != h.end();
  };
  std::string folder;
  {
    Tracker t;
    REQUIRE(t.load_profile("Realistic synthetic eyes, three cameras per eye").empty());
    t.settings().set("recording.folder", data.string());
    t.commands().invoke("tracking.start", {{"pacing", "as_fast_as_possible"}});
    folder = t.commands().invoke("recording.start", {{"name", "six"}}).at("folder").get<std::string>();
    const bool written = wait_for_count([&] { return t.stats().recorder.framesets_written; }, 21);
    INFO("written " << t.stats().recorder.framesets_written << ", processed " << t.stats().live_processed << ", unpaired "
                    << t.stats().unpaired);
    REQUIRE(written);
    t.commands().invoke("tracking.stop");
  }
  // Each eye's first view keeps the plain names; its others are numbered (PLUGINS-SPEC 19.4).
  const auto orig = header(fs::path(folder) / "six_samples.tsv");
  REQUIRE(has(orig, "left_pupil_center_x"));
  REQUIRE(has(orig, "left_2_pupil_center_x"));
  REQUIRE(has(orig, "left_3_pupil_center_x"));
  REQUIRE(has(orig, "right_3_pupil_center_x"));
  REQUIRE_FALSE(has(orig, "left_4_pupil_center_x"));
  // Replayed as recorded: the six videos stand in for the cameras, with the same six views.
  Tracker t;
  t.settings().set("recording.folder", data.string());
  t.commands().invoke("playback.open", {{"path", folder}});
  REQUIRE(t.load_profile(kAsRecordedProfile).empty());
  const std::string out = t.reprocess({{"name", "again"}});
  REQUIRE(t.wait_until_finished(60.0));
  t.stop();
  CHECK(header(fs::path(out) / "again_samples.tsv") == orig);
  t.close_playback();
  std::error_code ec;
  fs::remove_all(data, ec);
}

TEST_CASE("rendered eyes: each camera on an eye has its own subject settings", "[rendered]") {
  Tracker t;
  REQUIRE(t.load_profile("Realistic synthetic eyes, three cameras per eye").empty());
  auto& set = t.settings();
  auto value = [&](const std::string& path) {
    const int i = set.index_of(path);
    REQUIRE(i >= 0);
    return std::get<double>(set.snapshot()->value(i));
  };
  // Each eye's other cameras have their own, starting as its first camera's (the profile's 40).
  for (const char* view : {".left", ".left_2", ".left_3", ".right", ".right_2", ".right_3"}) {
    REQUIRE(value(std::string("pipeline.pupil.threshold") + view) == 40.0);
  }
  REQUIRE(set.index_of("pipeline.pupil.threshold.left_4") < 0);
  // The setting itself sets every eye and camera.
  REQUIRE(set.set("pipeline.pupil.threshold", 55.0).empty());
  REQUIRE(value("pipeline.pupil.threshold.right_3") == 55.0);
  // The left eye's second camera alone finds no pupil: nothing is darker than 0.
  REQUIRE(set.set("pipeline.pupil.threshold.left_2", 0.0).empty());
  t.commands().invoke("tracking.start", {{"pacing", "as_fast_as_possible"}});
  REQUIRE(wait_for_count([&] { return t.stats().live_processed; }, 10));
  const auto s = t.latest_sample();
  t.commands().invoke("tracking.stop");
  REQUIRE(s);
  REQUIRE(s->layout().view_count() == 6);
  for (int v = 0; v < 6; ++v) {
    INFO("view " << v);
    CHECK(s->read<out::PupilCenter>(v).good() == (v != 1));
  }
  // A profile keeps them: saved, and loaded where no view but each eye's first is declared yet,
  // each camera has its own back (declared with the views, once the profile's rig has made them).
  namespace fs = std::filesystem;
  const fs::path dir = fs::temp_directory_path() / ("openiris2-test-views-" + std::to_string(static_cast<long long>(now() * 1e6)));
  REQUIRE(set.set("profiles.folder", dir.string()).empty());
  t.save_profile("Six cameras, one without a pupil", "");
  {
    Tracker fresh;
    REQUIRE(fresh.settings().set("profiles.folder", dir.string()).empty());
    REQUIRE(fresh.settings().index_of("pipeline.pupil.threshold.left_2") < 0);
    const auto problems = fresh.load_profile("Six cameras, one without a pupil");
    for (const auto& problem : problems) UNSCOPED_INFO(problem);
    REQUIRE(problems.empty());
    const auto again = fresh.settings().to_json();
    REQUIRE(again["pipeline.pupil.threshold.left_2"] == 0.0);
    REQUIRE(again["pipeline.pupil.threshold.right_3"] == 55.0);
  }
  std::error_code ec;
  fs::remove_all(dir, ec);
}

namespace {
/// The lids' margins (deg, RenderedEyeParams), and how far each frame's torsion may be from the
/// truth (deg); per_frame_limit NaN: checked by the caller on the errors returned.
struct TorsionCase {
  double motion = 1.0, amplitude = 3.0;
  double upper_lid = RenderedEyeParams{}.upper_lid, lower_lid = RenderedEyeParams{}.lower_lid;
  double per_frame_limit = 0.5;
  /// How many errors to collect (both eyes', about 40 a second): 80 cover about 2 s of the eyes'
  /// movements, which a percentile of them follows from run to run.
  int frames = 80;
  /// After the reference, the goggles slip: the head 2 mm to the left, 1.5 mm down and rolled 2°
  /// (right ear down) against their cameras. Followed: with the slip estimator (oi.head.slip) in the
  /// pipeline, so the eye model torsion reads is placed where the globe is now.
  bool slip = false;
  bool follow = true;
  double roll = 2.0;  ///< deg: how far the goggles roll when they slip
  /// The whole sensor rather than a window about each eye: when the eyes move far in the image.
  bool whole_sensor = false;
  /// After a slip: where the torsion step's own errors go, against the truth in the camera's frame.
  std::vector<double>* camera_errors = nullptr;
};

/// Rendered eyes tracked with oi.torsion.iris after one target (the eye model and the torsion reference), then the eyes moving: each
/// frame's torsion against the truth (both + clockwise as the subject sees: the angle is compared as it is, with
/// no sign turned), the torsion step's, or after a slip the eye orientation's. Returns the errors of
/// the frames compared, the pupil's edge all in view.
std::vector<double> torsion_against_truth(const TorsionCase& c) {
  Tracker t;
  REQUIRE(t.load_profile("Realistic synthetic eyes, one camera per eye").empty());
  auto& set = t.settings();
  REQUIRE(set.set("source.cameras.rendered.motion", 0.0).empty());   // still, looking straight ahead
  REQUIRE(set.set("source.cameras.rendered.torsion", 0.0).empty());  // and no torsion, for the reference
  REQUIRE(set.set("source.cameras.rendered.upper_lid", c.upper_lid).empty());
  REQUIRE(set.set("source.cameras.rendered.lower_lid", c.lower_lid).empty());
  t.commands().invoke("pipeline.set", {{"eye", {"oi.pupil_approx.blob", "oi.glints.blob", "oi.pupil.centroid", "oi.torsion.iris"}}});
  // Half the profile's frame rate: half the rendering; errors are taken 50 ms apart either way.
  REQUIRE(set.set("source.cameras.rendered.frame_rate", 30.0).empty());
  if (c.slip) {
    // The eyes move in the images when the goggles slip: a window about each.
    for (const int cam : {0, 1}) {
      if (c.whole_sensor) {
        const RenderedEyeParams sensor;
        const std::string roi = "source.cameras.rendered.camera" + std::to_string(cam) + ".roi.";
        REQUIRE(set.set(roi + "x", std::int64_t{0}).empty());
        REQUIRE(set.set(roi + "y", std::int64_t{0}).empty());
        REQUIRE(set.set(roi + "width", static_cast<std::int64_t>(sensor.width)).empty());
        REQUIRE(set.set(roi + "height", static_cast<std::int64_t>(sensor.height)).empty());
      } else {
        REQUIRE(oi::test::window_about_eye(t, RenderedEyeParams{}, cam));
      }
    }
    if (c.follow) {
      (void)t.add_step("oi.head.slip");  // the slip estimator, before the eyes, from the frames before (PLUGINS-SPEC 8.12 part 4)
      REQUIRE(set.set("pipeline.head.slip.window", 1.0).empty());  // the steady center over 1 s: waited for below
    }
  }
  t.commands().invoke("calibration.set", {{"steps", Json::array({"oi.gaze.eye_model"})}});
  INFO(Json(t.plugin_problems()).dump());
  REQUIRE(t.plugin_problems().empty());
  // As fast as the frames render, in their own time (tests/rendered_support.hpp).
  t.commands().invoke("tracking.start", {{"pacing", "as_fast_as_possible"}});
  REQUIRE(wait_until([&] { return t.stats().live_processed > 30; }, 20.0));
  auto run = [&](const char* plugin, const char* procedure) {
    t.commands().invoke("calibration.start", {{"component", plugin}, {"procedure", procedure}});
    REQUIRE(wait_until([&] { return t.calibration_status()["active"] == false; }, 30.0));
    INFO(t.calibration_status()["result"].dump());
    REQUIRE(t.calibration_status()["result"]["ok"] == true);
  };
  run("oi.gaze.eye_model", "one_point");  // the eye model, and with it the torsion reference (none yet)
  REQUIRE(wait_until([&] {
    const auto m = t.models().get("oi/torsion/reference");
    return m && m->values.contains("left") && m->values["left"].contains("pattern") && m->values.contains("right") &&
           m->values["right"].contains("pattern");
  }, 10.0));
  if (c.slip) {
    REQUIRE(oi::test::wait_frame_time(t, 1.3));  // the eye's steady center, where it was calibrated
    REQUIRE(set.set("source.cameras.rendered.head_y", -2.0).empty());  // 2 mm left
    REQUIRE(set.set("source.cameras.rendered.head_z", 1.5).empty());   // 1.5 mm down
    REQUIRE(set.set("source.cameras.rendered.head_roll", c.roll).empty());
    if (c.follow) REQUIRE(set.set("pipeline.head.slip.range", 5.0).empty());
    REQUIRE(oi::test::wait_frame_time(t, 1.3));  // and where it has moved
  }
  REQUIRE(set.set("source.cameras.rendered.motion", c.motion).empty());
  REQUIRE(set.set("source.cameras.rendered.torsion", c.amplitude).empty());
  // Frames already rendered (or rendering) have the old eye: only the ones after these count, with
  // a margin for the frames in flight.
  std::array<std::uint64_t, kEyeCount> from{};
  if (const auto s0 = t.latest_sample()) {
    for (const Eye eye : kEyes) {
      const int view = s0->layout().view_of(eye);
      if (view >= 0) from[static_cast<std::size_t>(eye)] = s0->info.views[static_cast<std::size_t>(view)].frame_number + 10;
    }
  }
  RenderedEyeParams p;
  p.motion = c.motion;
  p.torsion = c.amplitude;
  if (c.slip) {
    p.head_y = -2.0;
    p.head_z = 1.5;
    p.head_roll = c.roll;
  }
  p.upper_lid = c.upper_lid;
  p.lower_lid = c.lower_lid;
  std::vector<double> errors;
  std::array<bool, kEyeCount> ring_checked{};
  int vergence_seen = 0;
  const double end = now() + 60.0;
  while (now() < end && static_cast<int>(errors.size()) < c.frames) {
    if (!oi::test::wait_frame_time(t, 0.05)) break;  // 50 ms of the eyes' movements apart
    const auto s = t.latest_sample();
    if (!s) continue;
    for (const Eye eye : kEyes) {
      const int view = s->layout().view_of(eye);
      const ViewInfo& vi = s->info.views[static_cast<std::size_t>(view)];
      if (vi.frame_number <= from[static_cast<std::size_t>(eye)]) continue;
      const RenderedEyeTruth truth = rendered_eye_truth(p, vi.camera, eye, rendered_eye_state(eye, vi.hw_timestamp, p));
      const auto m = s->read<out::TorsionAngle>(view);
      if (truth.pupil_edge_visible < 1.0 || !m.good()) continue;
      if (!ring_checked[static_cast<std::size_t>(eye)]) {
        // The ring's outer edge (PLUGINS-SPEC 8.5.1): on the iris's tissue, 70 % of the way from the
        // pupil's edge (the real pupil, the truth's) to the iris's root (the width the eye model was
        // made with, PLUGINS-SPEC 8.13), on the real iris's plane (smaller by the cornea's
        // magnification looking straight on), where the model's cornea shows it with the eye looking
        // at the camera; seen obliquely it's an ellipse whose longest half-axis is about that: within
        // 3 % (the step's own pupil size, measured, moves it by 0.3 of its error).
        const Json ev = t.models().get("oi/eye/model")->values[to_string(eye)];
        ModelEye read;
        REQUIRE(model_eye(ev, read));
        const Eye3D& me = read.eye;
        const Vec3 facing = unit(me.camera.position() - me.rest_center);
        const Vec3 across = unit(cross(facing, Vec3{.x = 0.0, .y = 0.0, .z = 1.0}));
        const Vec3 plane = me.rest_center + real_pupil_distance_mm(me.shape) * facing;
        const double root = me.iris_mm / 2 / cornea_magnification(me.shape);
        const double pupil = truth.pupil_diameter_mm / 2;
        const double rho = pupil + 0.7 * (root - pupil);
        double x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        REQUIRE(me.camera.project(plane, x0, y0));
        REQUIRE(me.camera.project(plane + rho * across, x1, y1));
        REQUIRE(eye_show_through_cornea(me, facing, plane, x0, y0));
        REQUIRE(eye_show_through_cornea(me, facing, plane + rho * across, x1, y1));
        const double expected = std::hypot(x1 - x0, y1 - y0);
        // The ring is an output of its own (oi/torsion/rings), given on the frames where the torsion is measured.
        const auto rings = s->read<out::TorsionRings>(view);
        REQUIRE(rings.good());
        double cx = 0, cy = 0;
        const int n = rings->outer.count;
        for (int i = 0; i < n; ++i) {
          cx += rings->outer.points[static_cast<std::size_t>(i)].x / n;
          cy += rings->outer.points[static_cast<std::size_t>(i)].y / n;
        }
        double longest = 0;
        for (int i = 0; i < n; ++i) {
          const auto& q = rings->outer.points[static_cast<std::size_t>(i)];
          longest = std::max(longest, std::hypot(q.x - cx, q.y - cy));
        }
        INFO(to_string(eye) << " eye: the ring's outer edge " << longest << " px, the model's " << expected << " px");
        CHECK_THAT(longest, Catch::Matchers::WithinRel(expected, 0.03));
        ring_checked[static_cast<std::size_t>(eye)] = true;
      }
      if (c.slip && c.camera_errors) {
        // The torsion step's own against the truth in the camera's frame (the head as it stood
        // against the goggles at the calibration, before it rolled: right-hand about forward): the
        // eye's torsion from Listing's law there.
        const double half = c.roll * kPi / 360.0;
        const Quaternion rolled{.w = std::cos(half), .x = std::sin(half), .y = 0.0, .z = 0.0};
        c.camera_errors->push_back(std::abs(m->angle - listing_torsion(quaternion_product(rolled, truth.orientation))));
      }
      // The torsion step's is the camera's (PLUGINS-SPEC 8.5.1): once the goggles have slipped and
      // rolled against the head, the eye's in the head is the eye orientation's (the calibration
      // turns the camera's into the head's), in the same sense: + clockwise as the subject sees.
      // The torsion step's is the eye's torsion from Listing's law (PLUGINS-SPEC 8.5.1), as the
      // rendered eye's own is.
      double measured = m->angle;
      double true_torsion = listing_torsion(truth.orientation);
      if (c.slip) {
        const auto o = s->read<out::EyeAngles>(eye);
        if (!o.good()) continue;
        measured = o->t;
        // Torsion is measured here, so the angles' torsion is a number, and the Listing torsion is the quaternion's.
        const auto q = s->read<out::EyeOrientation>(eye);
        REQUIRE(q.good());
        CHECK_THAT(o->listing_torsion, Catch::Matchers::WithinAbs(listing_torsion(q->quaternion), 1e-9));
        true_torsion = truth.torsion;  // the eye orientation's Fick torsion, in the head
      }
      const double err = std::abs(measured - true_torsion);
      INFO(to_string(eye) << " eye at (" << truth.h << ", " << truth.v << "): " << measured << " measured, " << true_torsion
                          << " true, quality " << m.header->quality);
      if (std::isfinite(c.per_frame_limit)) CHECK(err < c.per_frame_limit);
      errors.push_back(err);
    }
    // With the eye model, torsion is the third angle of each eye's orientation, and the two eyes'
    // (turning together here) give a torsional vergence near zero.
    {
      const auto o = s->read<out::EyeAngles>(Eye::Left);
      const auto v = s->read<out::GazeVergence>();
      if (o.good() && v.good() && std::isfinite(v->t)) {
        if (std::isfinite(c.per_frame_limit)) CHECK(std::abs(v->t) < c.per_frame_limit);
        ++vergence_seen;
      }
    }
  }
  t.commands().invoke("tracking.stop");
  CHECK(vergence_seen > 10);
  CHECK((ring_checked[0] && ring_checked[1]));
  return errors;
}

/// The median and the 95th percentile of some errors, and the worst.
std::array<double, 3> error_summary(std::vector<double> e) {
  if (e.empty()) return {kNaN, kNaN, kNaN};
  std::sort(e.begin(), e.end());
  return {e[e.size() / 2], e[std::min(e.size() - 1, e.size() * 95 / 100)], e.back()};
}
}  // namespace

TEST_CASE("rendered eyes: torsion from the iris, against the truth", "[rendered]") {
  // The sign of oi/torsion/angle (tests/test_conventions.cpp sends it here): each frame's angle is compared, as it is,
  // with the rendered eye's own torsion, + clockwise as the subject sees, within 0.5 deg while that torsion goes to
  // ±4 deg. So the angle has that sense, and its definition states it in the eye's angles' word.
  const OutputDef* angle = OutputCatalog::instance().find("oi/torsion/angle");
  REQUIRE(angle);
  REQUIRE(angle->fields.size() == 1);
  CHECK(angle->fields.front().signs.at("") == "+ clockwise");
  const OutputDef* eye_angles = OutputCatalog::instance().find("oi/eye/angles");
  REQUIRE(eye_angles);
  for (const FieldDef& f : eye_angles->fields) {
    if (f.id == "t" || f.id == "listing_torsion") CHECK(f.signs.at("") == angle->fields.front().signs.at(""));
  }
  // Looking straight ahead.
  const auto still = error_summary(torsion_against_truth({.motion = 0.0, .amplitude = 4.0}));
  REQUIRE(std::isfinite(still[2]));
  WARN("torsion, eyes straight ahead: within " << still[2] << " deg of the truth");
  // Moving, the eye model undoing the iris's distortion.
  const auto moving = error_summary(torsion_against_truth({.motion = 1.0, .amplitude = 3.0}));
  REQUIRE(std::isfinite(moving[2]));
  WARN("torsion, eyes moving: within " << moving[2] << " deg of the truth");
}

TEST_CASE("rendered eyes: torsion when the goggles roll far, the eyes away from the cameras' axis", "[rendered]") {
  // The goggles slip and roll 8°, the eyes moving twice as far (up to 40° off center). The torsion
  // step's is the camera's (the roll in it), and the eye orientation's the head's: the eye's
  // orientation turned in 3D by how the camera has turned in the head since the calibration
  // (PLUGINS-SPEC 8.5.1). Measured 2026-11-20, the iris sampled through the lens (8.5.3): the
  // camera's within 0.06° of the truth in the camera's frame (median; 0.14° at the 95th percentile;
  // without a slip 0.02° and 0.07°); the head's within 0.27° (0.49°), what oi.head.slip makes of the roll
  // (about 7.65° of 8°) being most of it. Orthographic until then: 0.07° (0.48°), 0.05° (0.12°) and
  // 0.33° (0.71°). Read through the cornea (2026-11-21): 0.05° (0.14°), 0.02° (0.05°) and 0.24°
  // (0.53°); on the iris's tissue (8.5.1, the same day): 0.05° (0.13°), 0.02° (0.05°) and 0.24°
  // (0.53°).
  std::vector<double> camera;
  // The eyes off the cameras' axis move far in the images when the goggles roll 8°: the whole sensor.
  const auto head = error_summary(torsion_against_truth({.motion = 2.0, .amplitude = 3.0,
                                                         .per_frame_limit = kNaN, .slip = true, .follow = true,
                                                         .roll = 8.0, .whole_sensor = true, .camera_errors = &camera}));
  REQUIRE(camera.size() >= 40);
  const auto cam = error_summary(camera);
  WARN("torsion after the goggles rolled 8°, the eyes moving twice as far, median / 95th percentile / worst: the "
       "camera's " << cam[0] << " / " << cam[1] << " / " << cam[2] << " deg; the head's " << head[0] << " / " << head[1]
       << " / " << head[2] << " deg");
  CHECK(cam[0] < 0.15);
  CHECK(cam[1] < 0.65);
  CHECK(head[0] < 0.5);
  CHECK(head[1] < 0.9);
}

TEST_CASE("rendered eyes: torsion when the goggles slip, the eye model placed where the globe is now", "[rendered]") {
  // After the reference, the goggles slip: the head 2 mm left, 1.5 mm down and rolled 2° against their
  // cameras (PLUGINS-SPEC 8.12 part 4), the eye's center 37 px off in the image, the camera 2° away
  // and rolled 2° as seen from the globe. With the slip followed (oi.head.slip), torsion's eye model is
  // where the globe is now, in the camera's frame: the torsion step gives the camera's, and the eye
  // model's every-frame step the head's, the eye's orientation turned by how the camera has turned
  // in the head (PLUGINS-SPEC 8.5.1). Without, the model stays where it was
  // calibrated: the iris is read on the wrong sphere and the roll as torsion. Measured
  // 2026-11-19, the head's torsion from the calibration (the eye's orientation turned in 3D):
  // followed, a median of 0.17° and a 95th percentile of 0.24°; not followed, 3.7° and 6.0°. With
  // the iris read through the cornea (2026-11-21): followed 0.07° and 0.16°, not followed 3.8° and
  // 6.3°; on the iris's tissue (the same day), the same.
  const auto followed = error_summary(torsion_against_truth(
      {.motion = 1.0, .amplitude = 3.0, .per_frame_limit = kNaN, .slip = true, .follow = true}));
  const auto not_followed = error_summary(torsion_against_truth(
      {.motion = 1.0, .amplitude = 3.0, .per_frame_limit = kNaN, .slip = true, .follow = false}));
  REQUIRE(std::isfinite(followed[0]));
  REQUIRE(std::isfinite(not_followed[0]));
  WARN("torsion after the goggles slipped, median / 95th percentile / worst: followed " << followed[0] << " / "
       << followed[1] << " / " << followed[2] << " deg; not followed " << not_followed[0] << " / " << not_followed[1]
       << " / " << not_followed[2] << " deg");
  CHECK(followed[0] < 0.25);
  CHECK(followed[1] < 0.4);
  CHECK(not_followed[0] > 1.0);
}

TEST_CASE("rendered eyes: torsion with the lids over the iris, the eyes far from the camera's axis", "[rendered]") {
  // The lids, still in the head, cover the iris's top and bottom (lashes over it) while the iris
  // turns; the eyes up to about 25 deg away, where the cornea bends the iris's image most. The
  // reference is taken at the center target 60 cm away, each eye turned 3 deg inward toward it
  // (PLUGINS-SPEC 8.12). Over 8 s of the eyes' movements (about 220 errors: 80, about 2 s, gave a
  // 95th percentile from 0.26 to 0.48 from run to run): a median of 0.09 to 0.10 deg and a 95th
  // percentile of 0.40 to 0.43 (2026-11-21, four runs), now that the profile's window shows the
  // upper lid and its lashes over the iris's top (it cut them off, with the iris's top, at 0.07 to
  // 0.08 and 0.24 to 0.26); the worst, a few frames with the lids over most of the iris, 1.5 to 1.6.
  // Read through the cornea (2026-11-21): a median of 0.05 and a 95th percentile of 0.35; on the
  // iris's tissue (the same day, one run each), 0.05 and 0.39 with the pupil's size from its area,
  // 0.05 and 0.29 from its ellipse's longest axis, which the oblique view doesn't shorten.
  const auto e = torsion_against_truth(
      {.motion = 2.0, .amplitude = 8.0, .upper_lid = 9, .lower_lid = -15, .per_frame_limit = kNaN,
       .frames = 320});
  REQUIRE(e.size() >= 160);
  const auto s = error_summary(e);
  CHECK(s[0] < 0.12);
  CHECK(s[1] < 0.55);  // 0.43 before the cornea was aspheric (D619: the pupil and iris seen through a conic cornea by the model's one surface), 0.49 to 0.50 after
  WARN("torsion, lids over the iris, eyes far off axis: median " << s[0] << ", 95th percentile " << s[1] << ", worst "
                                                                 << s[2] << " deg from the truth (" << e.size() << " frames)");
}

TEST_CASE("rendered eyes: camera.center_roi finds the eye on the whole sensor, past the lashes", "[rendered]") {
  Tracker t;
  REQUIRE(t.load_profile("Realistic synthetic eyes, one camera per eye").empty());
  auto& set = t.settings();
  set.set("source.cameras.rendered.motion", 0.0);  // a still eye
  // A small ROI in the top left corner, on the lashes: the pupil is outside it.
  for (const auto& [k, v] : {std::pair{"x", 0}, {"y", 0}, {"width", 200}, {"height", 150}}) {
    REQUIRE(set.set(std::string("source.cameras.rendered.camera0.roi.") + k, std::int64_t{v}).empty());
  }
  t.commands().invoke("tracking.start");
  REQUIRE(wait_until([&] { return static_cast<bool>(t.latest_sample()); }, 10.0));
  const Json r = t.commands().invoke("camera.center_roi", {{"camera", 0}});
  REQUIRE(r["from"] == "full-sensor frame");
  RenderedEyeParams p;
  p.motion = 0;
  // The ROI is in the sensor's axes; the views and the truth are of the frames as corrected (the camera is behind a mirror: flipped).
  const int sensor_width = t.source()->cameras().at(0).width;
  const bool flipped = t.camera_mirror(0);
  const int region_x = flipped ? sensor_width - r["x"].get<int>() - r["width"].get<int>() : r["x"].get<int>();
  // The eye is tracked in the new ROI, and the ROI's middle is on the pupil.
  std::optional<RenderedEyeTruth> truth;
  REQUIRE(wait_until([&] {
    const auto s = t.latest_sample();
    if (!s || !s->read<out::PupilCenter>(Eye::Left).good()) return false;
    const ViewInfo& vi = s->info.views[static_cast<std::size_t>(s->layout().view_of(Eye::Left))];
    if (vi.region.x != region_x || vi.region.y != r["y"].get<int>()) return false;
    truth = truth_of(vi, p);
    return true;
  }, 10.0));
  t.commands().invoke("tracking.stop");
  INFO("ROI " << r.dump() << ", pupil at " << truth->pupil_x << ", " << truth->pupil_y);
  REQUIRE(std::abs(region_x + 100 - truth->pupil_x) < 4);
  REQUIRE(std::abs(r["y"].get<int>() + 75 - truth->pupil_y) < 4);
}

namespace {

/// The brightness a camera setting gives the picture, over the default (0.8 ms, 0 dB): the levels scale with it, the sensor's noise doesn't (gain's does).
double brightness(const RenderedEyeParams& p) { return p.cameras[0].exposure_ms / 0.8 * std::pow(10.0, p.cameras[0].gain_db / 20.0); }

}  // namespace

TEST_CASE("rendered eyes: find_pupil takes the level from the picture, on every setup, light, brightness and lash", "[rendered]") {
  // Goggles, headset and DPI, one light and two (a second glint on the pupil), the picture 4 times darker and 4 times brighter than the
  // default (the exposure, and the gain: 12 dB), ordinary lashes and mascara. No threshold is given, and the pupil is found within the
  // first pass's own accuracy of the truth, as where the threshold is right.
  Image img;
  struct Brightness {
    double exposure_ms, gain_db;
  };
  double worst_error = 0, worst_area = 0, worst_reference = 0;
  int cases = 0, agreed = 0;
  for (const auto setup : {RenderedSetup::Goggles, RenderedSetup::Headset, RenderedSetup::Dpi}) {
    for (const auto lights : {RenderedLights::One, RenderedLights::Two}) {
      for (const bool mascara : {false, true}) {
        for (const Brightness b : {Brightness{0.2, 0}, Brightness{0.8, 0}, Brightness{0.8, 12}, Brightness{3.2, 0}}) {
          RenderedEyeParams p;
          p.setup = setup;
          p.lights = lights;
          p.mascara = mascara;
          p.cameras[0].exposure_ms = b.exposure_ms;
          p.cameras[0].gain_db = b.gain_db;
          INFO(to_string(setup) << ", " << to_string(lights) << ", " << (mascara ? "mascara" : "lashes") << ", exposure " << b.exposure_ms
                               << " ms, gain " << b.gain_db << " dB");
          const RenderedEyeState s = rendered_eye_looking(Eye::Left, 0, 0, 0, p);
          const RenderedEyeTruth t = rendered_eye_truth(p, 0, s);
          render(img, p, s);
          const Frame& f = *img.frame;
          // No size is given: the finder takes them from the picture's width, as it takes the level from the picture.
          PupilParams pp;
          const EyeImage e{&f, Eye::Left, f.info().roi, {}};
          const PupilFound found = find_pupil(e, pp);
          ++cases;
          REQUIRE(found.measure.good());
          CHECK(found.why.empty());
          const double error = std::hypot(found.measure.cx - t.pupil_x, found.measure.cy - t.pupil_y);
          const double area = std::abs(found.measure.area / t.pupil_area - 1);
          worst_error = std::max(worst_error, error);
          worst_area = std::max(worst_area, area);
          CHECK(error < 1.5);
          CHECK(area < 0.2);
          CHECK(found.level_low < found.level);
          CHECK(found.level < found.level_high);
          // Where the threshold the profile has (40 at the default brightness) is the right one, the same pupil.
          PupilParams right = pp;
          right.threshold = 40 * brightness(p);
          const PupilMeasure reference = approximate_pupil(e, right);
          if (reference.good() && std::hypot(reference.cx - t.pupil_x, reference.cy - t.pupil_y) < 1.5) {
            ++agreed;
            const double apart = std::hypot(found.measure.cx - reference.cx, found.measure.cy - reference.cy);
            worst_reference = std::max(worst_reference, apart);
            CHECK(apart < 2.0);
          }
        }
      }
    }
  }
  WARN(cases << " pictures: the pupil's center within " << worst_error << " px of the truth at worst, its area within " << 100 * worst_area
                << " %; against the first pass at the right threshold (" << agreed << " of them had one): within " << worst_reference << " px");
}

TEST_CASE("rendered eyes: find_pupil finds nothing in a closed eye, a bright pupil, or the wrong frame, and says why", "[rendered]") {
  Image img;
  {
    RenderedEyeParams p;
    RenderedEyeState s = rendered_eye_looking(Eye::Left, 0, 0, 0, p);
    s.upper_lid = -25;  // the lids meet below the pupil
    s.lower_lid = -25;
    render(img, p, s);
    PupilParams pp;
    const EyeImage e{img.frame.get(), Eye::Left, img.frame->info().roi, {}};
    const PupilFound found = find_pupil(e, pp);
    INFO("closed eye: " << found.why << "; found " << found.measure.cx << ", " << found.measure.cy << " area " << found.measure.area);
    CHECK_FALSE(found.measure.good());
    CHECK_FALSE(found.why.empty());
  }
  {
    RenderedEyeParams p;
    p.lights = RenderedLights::Coaxial;  // the pupil is the brightest thing in the eye
    const RenderedEyeState s = rendered_eye_looking(Eye::Left, 0, 0, 0, p);
    render(img, p, s);
    PupilParams pp;
    const EyeImage e{img.frame.get(), Eye::Left, img.frame->info().roi, {}};
    const PupilFound found = find_pupil(e, pp);
    INFO("bright pupil: " << found.why << "; found " << found.measure.cx << ", " << found.measure.cy << " area " << found.measure.area);
    CHECK_FALSE(found.measure.good());
    CHECK_FALSE(found.why.empty());
  }
  {
    // The corner of the sensor, on lashes: some of the picture, no pupil in it.
    RenderedEyeParams p;
    const RenderedEyeState s = rendered_eye_looking(Eye::Left, 0, 0, 0, p);
    render(img, p, s, 0, 1, Rect{0, 0, 200, 150});
    PupilParams pp;
    const EyeImage e{img.frame.get(), Eye::Left, img.frame->info().roi, {}};
    const PupilFound found = find_pupil(e, pp);
    INFO("a corner of the sensor: " << found.why << "; found " << found.measure.cx << ", " << found.measure.cy);
    CHECK_FALSE(found.measure.good());
    CHECK_FALSE(found.why.empty());
  }
}

namespace {

/// What camera.center_roi did on camera 0 of a still rendered eye with `where`'s setup, lights and lashes, a window about the eye (it's in the
/// frame the pipeline has) or a small one in the corner (it's not), the pupil step's threshold as given and the camera's exposure and gain.
struct CenterRun {
  Json result;
  std::string error;      ///< What the command refused with, if it did.
  double truth_x = kNaN;  ///< The pupil's place on the sensor, in its own axes (a camera behind a mirror has the picture flipped).
  double truth_y = kNaN;
  /// With `measure`: the left eye's pupil threshold after pupil.measure_threshold, and the first pass at that threshold on the frame the
  /// pipeline has, against the pupil's place in that frame's axes (the ones the pipeline sees, the mirror undone).
  double threshold_after = kNaN;
  PupilMeasure first_pass;
  PupilMeasure by_hand;  ///< The same first pass at the threshold a person would set for this brightness (40 at the default).
  double frame_truth_x = kNaN;
  double frame_truth_y = kNaN;
  /// The ROI's middle (pixel centers) against the pupil's place.
  [[nodiscard]] double off_x() const { return result["x"].get<int>() + 0.5 * (result["width"].get<int>() - 1) - truth_x; }
  [[nodiscard]] double off_y() const { return result["y"].get<int>() + 0.5 * (result["height"].get<int>() - 1) - truth_y; }
};

struct CenterCase {
  RenderedEyeParams where;
  bool in_roi = false;
  double threshold = 40;
  double exposure_ms = 0.8;
  double gain_db = 0;
  double upper_lid = kNaN;  ///< Set: the lids as given (a closed eye).
  double lower_lid = kNaN;
  bool measure = false;  ///< Run pupil.measure_threshold on the left eye's threshold, not camera.center_roi.
};

CenterRun run_center(CenterCase c) {
  Tracker t;
  REQUIRE(t.load_profile("Realistic synthetic eyes, one camera per eye").empty());
  c.where.motion = 0;
  c.where.cameras[0].exposure_ms = c.exposure_ms;
  c.where.cameras[0].gain_db = c.gain_db;
  test::use_rig_of(t, RenderedEyeSource(c.where));
  auto& set = t.settings();
  set.set("source.cameras.rendered.motion", 0.0);  // a still eye
  set.set("source.cameras.rendered.mascara", c.where.mascara);
  set.set("source.cameras.rendered.camera0.exposure", c.exposure_ms);
  set.set("source.cameras.rendered.camera0.gain", c.gain_db);
  REQUIRE(set.set("pipeline.pupil.threshold", c.threshold).empty());
  if (std::isfinite(c.upper_lid)) set.set("source.cameras.rendered.upper_lid", c.upper_lid);
  if (std::isfinite(c.lower_lid)) set.set("source.cameras.rendered.lower_lid", c.lower_lid);
  if (c.in_roi) {
    REQUIRE(test::window_about_eye(t, c.where, 0));
  } else {  // a small window in the top left corner, on the lashes: the pupil is outside it
    for (const auto& [k, v] : {std::pair{"x", 0}, {"y", 0}, {"width", 200}, {"height", 150}}) {
      REQUIRE(set.set(std::string("source.cameras.rendered.camera0.roi.") + k, std::int64_t{v}).empty());
    }
  }
  t.commands().invoke("tracking.start");
  REQUIRE(wait_until([&] { return static_cast<bool>(t.latest_sample()); }, 20.0));
  CenterRun run;
  const RenderedEyeTruth truth = rendered_eye_truth(c.where, 0, rendered_eye_state(Eye::Left, 0, c.where));
  const int sensor_width = t.source()->cameras().at(0).width;
  run.truth_x = t.camera_mirror(0) ? sensor_width - 1 - truth.pupil_x : truth.pupil_x;
  run.truth_y = truth.pupil_y;
  try {
    run.result = c.measure ? t.commands().invoke("pupil.measure_threshold", {{"setting", "pipeline.pupil.threshold.left"}})
                           : t.commands().invoke("camera.center_roi", {{"camera", 0}});
  } catch (const CommandError& e) {
    run.error = e.what();
  }
  if (c.measure) {
    auto& snapshot_set = t.settings();
    run.threshold_after = std::get<double>(snapshot_set.snapshot()->value(snapshot_set.index_of("pipeline.pupil.threshold.left")));
    const auto frames = t.latest_frames();
    if (!frames.empty() && frames[0]) {
      PupilParams pp;
      pp.threshold = run.threshold_after;
      run.first_pass = approximate_pupil(EyeImage{frames[0].get(), Eye::Left, frames[0]->info().roi, {}}, pp);
      pp.threshold = 40 * c.exposure_ms / 0.8 * std::pow(10.0, c.gain_db / 20.0);
      run.by_hand = approximate_pupil(EyeImage{frames[0].get(), Eye::Left, frames[0]->info().roi, {}}, pp);
      run.frame_truth_x = truth.pupil_x;
      run.frame_truth_y = truth.pupil_y;
    }
  }
  t.commands().invoke("tracking.stop");
  return run;
}

}  // namespace

TEST_CASE("rendered eyes: camera.center_roi finds the eye whatever the pupil step's threshold", "[rendered]") {
  // The threshold the pupil step tracks with (the profile's: 40) far too low and far too high, with the eye in the frame the pipeline has (its
  // window) and not (the whole sensor): the same ROI, on the pupil.
  for (const bool in_roi : {true, false}) {
    std::vector<CenterRun> runs;
    for (const double threshold : {5.0, 40.0, 250.0}) {
      CenterCase c;
      c.in_roi = in_roi;
      c.threshold = threshold;
      runs.push_back(run_center(c));
      const CenterRun& r = runs.back();
      INFO((in_roi ? "eye in the ROI" : "eye outside the ROI") << ", threshold " << threshold << ": " << r.result.dump() << r.error);
      REQUIRE(r.error.empty());
      CHECK(r.result["from"] == (in_roi ? "ROI frame" : "full-sensor frame"));
      CHECK(r.result.contains("level"));
      CHECK(std::abs(r.off_x()) < 3.0);
      CHECK(std::abs(r.off_y()) < 3.0);
    }
    // The same place at every threshold, a pixel or two from the right one's.
    for (const CenterRun& r : runs) {
      CHECK(std::abs(r.result["x"].get<int>() - runs[1].result["x"].get<int>()) <= 1);
      CHECK(std::abs(r.result["y"].get<int>() - runs[1].result["y"].get<int>()) <= 1);
    }
  }
}

TEST_CASE("rendered eyes: camera.center_roi finds the eye after the exposure and the gain changed far up and down", "[rendered]") {
  struct Brightness {
    double exposure_ms, gain_db;
  };
  for (const bool in_roi : {true, false}) {
    for (const Brightness b : {Brightness{0.2, 0}, Brightness{3.2, 0}, Brightness{0.8, 12}}) {
      CenterCase c;
      c.in_roi = in_roi;
      c.exposure_ms = b.exposure_ms;
      c.gain_db = b.gain_db;  // the threshold stays the profile's, 40
      const CenterRun r = run_center(c);
      INFO((in_roi ? "eye in the ROI" : "eye outside the ROI") << ", exposure " << b.exposure_ms << " ms, gain " << b.gain_db << " dB: "
                                                                 << r.result.dump() << r.error);
      REQUIRE(r.error.empty());
      CHECK(std::abs(r.off_x()) < 3.0);
      CHECK(std::abs(r.off_y()) < 3.0);
    }
  }
}

TEST_CASE("rendered eyes: camera.center_roi on the headset and the DPI rig, two lights, mascara", "[rendered]") {
  for (const auto setup : {RenderedSetup::Headset, RenderedSetup::Dpi}) {
    for (const auto lights : {RenderedLights::One, RenderedLights::Two}) {
      CenterCase c;
      c.where.setup = setup;
      c.where.lights = lights;
      c.where.mascara = true;
      const CenterRun r = run_center(c);
      INFO(to_string(setup) << ", " << to_string(lights) << ", mascara: " << r.result.dump() << r.error);
      REQUIRE(r.error.empty());
      CHECK(r.result["from"] == "full-sensor frame");
      CHECK(std::abs(r.off_x()) < 3.0);
      CHECK(std::abs(r.off_y()) < 3.0);
    }
  }
}

TEST_CASE("rendered eyes: pupil.measure_threshold writes a threshold the first pass finds the pupil at, whatever the one it had", "[rendered]") {
  // From a threshold far too low and far too high, on the goggles, the headset and the DPI rig, one light and two, at the default brightness, a
  // quarter of it and four times it: the value written is the answer's, inside the range the same pupil holds over, and the first pass at it
  // is on the pupil wherever the first pass at the threshold a person would set (40 at the default brightness) is: in a picture where it is not
  // (another dark disc is wider than the pupil at that level) the threshold does not help either way, and the count says how often.
  int cases = 0, by_hand = 0, found = 0;
  struct Brightness {
    double exposure_ms, gain_db;
  };
  for (const auto setup : {RenderedSetup::Goggles, RenderedSetup::Headset, RenderedSetup::Dpi}) {
    for (const auto lights : {RenderedLights::One, RenderedLights::Two}) {
      for (const Brightness b : {Brightness{0.2, 0}, Brightness{0.8, 0}, Brightness{3.2, 0}}) {
        for (const double before : {5.0, 250.0}) {
          CenterCase c;
          c.measure = true;
          c.in_roi = true;
          c.where.setup = setup;
          c.where.lights = lights;
          c.threshold = before;
          c.exposure_ms = b.exposure_ms;
          c.gain_db = b.gain_db;
          const CenterRun r = run_center(c);
          INFO(to_string(setup) << ", " << to_string(lights) << ", exposure " << b.exposure_ms << " ms, from " << before << ": " << r.result.dump()
                                << r.error);
          REQUIRE(r.error.empty());
          CHECK(r.threshold_after == r.result["value"].get<double>());
          CHECK(r.threshold_after >= r.result["level_low"].get<double>());
          CHECK(r.threshold_after <= r.result["level_high"].get<double>());
          ++cases;
          const auto on_pupil = [&](const PupilMeasure& m) {
            return m.good() && std::hypot(m.cx - r.frame_truth_x, m.cy - r.frame_truth_y) < 2.0;
          };
          by_hand += on_pupil(r.by_hand);
          found += on_pupil(r.first_pass);
          if (on_pupil(r.by_hand)) CHECK(on_pupil(r.first_pass));
        }
      }
    }
  }
  WARN(cases << " cases: the first pass at the measured threshold is on the pupil in " << found << ", at the one a person would set in " << by_hand);
}

TEST_CASE("rendered eyes: pupil.measure_threshold without a setting sets both eyes at once", "[rendered]") {
  // One camera on each eye, both thresholds far too low: the one command, with no setting, measures them together; each written value is the
  // answer's, inside the range its pupil holds over; the glint threshold, moved, goes back to its default by its own command, with no picture read.
  Tracker t;
  REQUIRE(t.load_profile("Realistic synthetic eyes, one camera per eye").empty());
  RenderedEyeParams where;
  where.motion = 0;
  test::use_rig_of(t, RenderedEyeSource(where));
  auto& set = t.settings();
  const auto value_of = [&](const std::string& path) { return std::get<double>(set.snapshot()->value(set.index_of(path))); };
  set.set("source.cameras.rendered.motion", 0.0);
  REQUIRE(set.set("pipeline.pupil.threshold.left", 5.0).empty());
  REQUIRE(set.set("pipeline.pupil.threshold.right", 5.0).empty());
  REQUIRE(set.set("pipeline.glints.threshold.left", 100.0).empty());
  REQUIRE(set.set("pipeline.glints.threshold.right", 100.0).empty());
  t.commands().invoke("tracking.start");
  REQUIRE(wait_until([&] { return static_cast<bool>(t.latest_sample()); }, 20.0));
  const Json r = t.commands().invoke("pupil.measure_threshold");
  const Json g = t.commands().invoke("glints.reset_threshold");
  t.commands().invoke("tracking.stop");
  INFO(r.dump() << g.dump());
  REQUIRE(r["settings"].size() == 2);
  for (const Json& one : r["settings"]) {
    INFO(one.dump());
    REQUIRE(one.contains("value"));
    CHECK(value_of(one["setting"].get<std::string>()) == one["value"].get<double>());
    CHECK(one["value"].get<double>() >= one["level_low"].get<double>());
    CHECK(one["value"].get<double>() <= one["level_high"].get<double>());
    CHECK(one["value"].get<double>() > 5.0);
  }
  CHECK(r["settings"][0]["eye"] != r["settings"][1]["eye"]);
  const auto declared = [&](const std::string& path) { return std::get<double>(set.descriptors()[set.index_of(path)].default_value); };
  CHECK(value_of("pipeline.glints.threshold.left") == declared("pipeline.glints.threshold.left"));
  CHECK(value_of("pipeline.glints.threshold.right") == declared("pipeline.glints.threshold.right"));
}

TEST_CASE("rendered eyes: pupil.measure_threshold on a closed eye says why, and writes nothing", "[rendered]") {
  CenterCase c;
  c.measure = true;
  c.in_roi = true;
  c.threshold = 77;
  c.upper_lid = -20;  // the lids meet below the pupil
  c.lower_lid = -20;
  const CenterRun r = run_center(c);
  INFO(r.result.dump() << r.error);
  REQUIRE_FALSE(r.error.empty());
  CHECK(r.error.find("can't find the pupil (") != std::string::npos);
  CHECK(r.threshold_after == 77.0);
}

TEST_CASE("rendered eyes: camera.center_roi on a closed eye says why it can't center, and moves nothing", "[rendered]") {
  CenterCase c;
  c.upper_lid = -20;  // the lids meet below the pupil
  c.lower_lid = -20;
  const CenterRun r = run_center(c);
  INFO(r.result.dump() << r.error);
  REQUIRE_FALSE(r.error.empty());
  CHECK(r.error.find("can't find the eye (") != std::string::npos);
  CHECK(r.error.find("full-sensor frame") != std::string::npos);
}

TEST_CASE("rendered eyes: time per frame at 640 x 480", "[rendered]") {
  RenderedEyeParams p;
  Image img;
  render(img, p, rendered_eye_state(Eye::Left, 0, p));  // the iris is made once
  constexpr int kFrames = 20;
  const auto t0 = std::chrono::steady_clock::now();
  for (int i = 0; i < kFrames; ++i) render(img, p, rendered_eye_state(Eye::Left, i / 60.0, p), 0, static_cast<std::uint64_t>(i));
  const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / kFrames;
  WARN("rendering 640 x 480: " << ms << " ms per frame on all cores (" << 1000.0 / ms << " frames per second, one camera)");
  REQUIRE(ms < 1000);  // generous: shared CI machines are slow; the number is the report
}

TEST_CASE("rendered eyes, simple: P1 and P4 are where the truth puts them, and the pupil is drawn straight", "[rendered]") {
  RenderedEyeParams p;
  p.model = RenderedModel::Simple;
  Image img;
  for (const auto [h, v] : {std::pair{0.0, 0.0}, {5.0, 0.0}, {-5.0, 0.0}, {0.0, 4.0}, {0.0, -4.0}, {4.0, 3.0}}) {
    const RenderedEyeState s = looking(h, v, 0, 5.0);
    const RenderedEyeTruth t = rendered_eye_truth(p, 0, s);
    INFO("gaze " << h << ", " << v << " deg");
    // Without the cornea the pupil is drawn, and its truth is, projected straight.
    REQUIRE(t.pupil_x == t.pupil_unrefracted_x);
    REQUIRE(t.pupil_y == t.pupil_unrefracted_y);
    const PurkinjeImage& t1 = t.purkinje[0][0];
    const PurkinjeImage& t4 = t.purkinje[0][3];
    REQUIRE(t1.visible);
    REQUIRE(t4.visible);
    render(img, p, s);
    const PupilMeasure m = measure_pupil(*img.frame, t);
    REQUIRE(m.good());
    double x1, y1, x4, y4;
    REQUIRE(spot_centroid(*img.frame, t1.x, t1.y, 10, 250, x1, y1));
    REQUIRE(spot_centroid(*img.frame, t4.x, t4.y, 5, 60, x4, y4));
    const double e1 = std::hypot(x1 - t1.x, y1 - t1.y), e4 = std::hypot(x4 - t4.x, y4 - t4.y);
    const double ep = std::hypot(m.cx - t.pupil_x, m.cy - t.pupil_y);
    INFO("P1 error " << e1 << " px, P4 error " << e4 << " px, pupil error " << ep << " px");
    REQUIRE(e1 < 0.3);
    REQUIRE(e4 < 0.3);
    REQUIRE(ep < (glint_on_edge(t) ? 1.5 : 0.4));
  }
}

TEST_CASE("rendered eyes, simple: time per frame, the five cameras' at 640 x 480 and at 720 x 450", "[rendered]") {
  // Each camera is drawn on its own thread, as the source does: the time of one camera's frame on one
  // core, and what a 500 Hz frame set of five costs.
  for (const auto [width, height] : {std::pair{640, 480}, {720, 450}}) {
    RenderedEyeParams p;
    p.model = RenderedModel::Simple;
    p.rig = RenderedCameraRig::Five;
    p.width = width;
    p.height = height;
    Image img;
    double total_ms = 0;
    std::string each;
    for (int camera = 0; camera < rendered_camera_count(p); ++camera) {
      const Eye eye = rendered_eyes_of(p, camera).front().eye;
      render(img, p, rendered_eye_state(eye, 0, p), camera);  // the iris is made once
      constexpr int kFrames = 200;
      const auto t0 = std::chrono::steady_clock::now();
      for (int i = 0; i < kFrames; ++i) {
        const double t = i / 500.0;
        const std::array<RenderedEyeState, kEyeCount> states{rendered_eye_state(Eye::Left, t, p), rendered_eye_state(Eye::Right, t, p)};
        img.frame.reset();
        img.frame = img.pool.acquire();
        Frame& f = *img.frame.writable();
        f.resize(width, height);
        render_rendered_camera(f, p, camera, states, Rect{0, 0, width, height}, static_cast<std::uint64_t>(i));
      }
      const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / kFrames;
      total_ms += ms;
      each += (camera ? ", " : "") + std::to_string(ms);
    }
    WARN("simple, five cameras at " << width << " x " << height << ": " << each << " ms per frame on one core each; "
                                    << total_ms * 500 / 1000 << " cores for 500 frame sets a second");
    REQUIRE(total_ms < 50);  // generous: a shared machine is slow; the numbers are the report
  }
}

TEST_CASE("rendered eyes: the le-grand population draws the same eye as the default surfaces", "[rendered]") {
  const EyePopulation* le_grand = EyePopulations::instance().find("le-grand");
  REQUIRE(le_grand != nullptr);
  RenderedEyeParams a;
  a.noise = 0;
  RenderedEyeParams b = a;
  b.geometry = EyeSurfaces::from_population(*le_grand);
  const RenderedEyeState s = looking(8, -4);
  Image ia, ib;
  render(ia, a, s);
  render(ib, b, s);
  const auto pa = pixels(*ia.frame), pb = pixels(*ib.frame);
  REQUIRE(pa.size() == pb.size());
  std::size_t differ = 0;
  for (std::size_t i = 0; i < pa.size(); ++i) differ += std::abs(static_cast<int>(pa[i]) - static_cast<int>(pb[i])) > 8;
  INFO(differ << " of " << pa.size() << " pixels differ by more than 8 gray levels");
  REQUIRE(differ < pa.size() / 1000);  // the entry's digits and the posterior cornea's rule move a ring by a few hundredths of a millimeter
}

TEST_CASE("rendered eyes: every kind of eye shows its pupil, measured within 2 px of the truth, at its scaled rig", "[rendered]") {
  const auto names = EyePopulations::instance().names();
  REQUIRE(names.size() >= 2);
  Image img;
  for (const std::string& name : names) {
    CAPTURE(name);
    const EyePopulation& pop = *EyePopulations::instance().find(name);
    RenderedEyeParams p;
    p.population = name;
    p.geometry = EyeSurfaces::from_population(pop);
    p.alpha = pop.alpha_h_deg;
    p.noise = 2.0;
    // The goggles' rig at the eye's scale: the same image of a smaller or larger eye (SPECIES-SPEC 4), the camera facing the pupil.
    const double scale = p.geometry.s;
    const Eye eye = rendered_eyes_of(p, 0).front().eye;
    const double temporal = eye == Eye::Right ? 1.0 : -1.0;
    p.setup = RenderedSetup::Custom;
    p.cameras[0].mirror = true;
    p.cameras[0].distance = 70.0 * scale;
    p.cameras[0].azimuth = temporal * pop.alpha_h_deg;
    p.cameras[0].elevation = -10.0;
    p.cameras[0].focal_length = 8.0;
    p.cameras[0].pixel_size = 6.0;
    p.led_radius = 1.5 * scale;
    const double diameter = std::sqrt(pop.mm(pop.pupil_min) * pop.mm(pop.pupil_max));  // the geometric middle of its range (the human's 4 mm)
    const RenderedEyeState s = looking(0, 0, 0, diameter);
    const RenderedEyeTruth t = rendered_eye_truth(p, 0, s);
    INFO("scale " << scale << ", pupil " << diameter << " mm");
    REQUIRE(std::isfinite(t.pupil_x));
    REQUIRE(t.pupil_area > 100);
    REQUIRE(std::isfinite(t.iris_diameter));
    REQUIRE(t.pupil_edge_visible > 0.9);
    render(img, p, s);
    const PupilMeasure m = measure_pupil(*img.frame, t);
    REQUIRE(m.good());
    INFO("measured (" << m.cx << ", " << m.cy << ") against the truth (" << t.pupil_x << ", " << t.pupil_y << ")");
    REQUIRE(std::hypot(m.cx - t.pupil_x, m.cy - t.pupil_y) < 2.0);
  }
}

TEST_CASE("rendered eyes: a look darkens the sclera, dims and flattens the iris, and takes the lashes away, and the default is the human's", "[rendered]") {
  RenderedEyeParams human;
  human.noise = 0;
  const RenderedEyeState s = looking(0, 0);
  const RenderedEyeTruth t = rendered_eye_truth(human, 0, s);
  REQUIRE(t.pupil_edge_visible == 1.0);
  Image img;
  render(img, human, s);
  const auto base = pixels(*img.frame);
  const int w = img.frame->width(), h = img.frame->height();
  const double iris_radius = 0.5 * t.iris_diameter;
  // The pixels at distances from the pupil's center between `r0` and `r1` iris radii, within 25 deg of the horizontal on either side (the lids cover the
  // iris and the sclera above and below, a glint is a few pixels): sorted, so the median and the interquartile range (a spread a glint does not move) read them.
  auto sector = [&](const std::vector<std::uint8_t>& px, double r0, double r1) {
    std::vector<double> v;
    for (int y = 0; y < h; ++y) {
      for (int x = 0; x < w; ++x) {
        const double dx = x - t.pupil_x, dy = y - t.pupil_y, r = std::hypot(dx, dy) / iris_radius;
        if (r < r0 || r > r1 || std::abs(std::atan2(std::abs(dy), std::abs(dx))) > 25.0 * kPi / 180.0) continue;
        v.push_back(px[static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)]);
      }
    }
    std::sort(v.begin(), v.end());
    REQUIRE(v.size() > 500);
    return std::pair{v[v.size() / 2], (v[v.size() * 3 / 4] - v[v.size() / 4]) / 1.349};
  };
  const auto [iris0, spread0] = sector(base, 0.62, 0.85);
  const auto [sclera0, unused] = sector(base, 1.1, 1.4);
  REQUIRE(spread0 > 3.0);  // the human's iris has a pattern
  {  // A dimmer iris: its gray levels scale.
    RenderedEyeParams p = human;
    p.look.iris_albedo = 0.5;
    render(img, p, s);
    const auto [median, spread] = sector(pixels(*img.frame), 0.62, 0.85);
    CHECK(median == Catch::Approx(0.5 * iris0).epsilon(0.08));
    CHECK(spread == Catch::Approx(0.5 * spread0).epsilon(0.15));
  }
  {  // A flat iris: no contrast about its mean, the same brightness.
    RenderedEyeParams p = human;
    p.look.iris_contrast = 0.0;
    render(img, p, s);
    const auto [median, spread] = sector(pixels(*img.frame), 0.62, 0.85);
    CHECK(spread < 0.5 * spread0);
    CHECK(median == Catch::Approx(iris0).epsilon(0.15));
  }
  {  // A darker sclera: the sclera beside the iris is as bright times the albedo's ratio (0.37 over 0.74).
    RenderedEyeParams p = human;
    p.look.sclera_albedo = 0.37;
    render(img, p, s);
    const auto [median, spread] = sector(pixels(*img.frame), 1.1, 1.4);
    CHECK(median == Catch::Approx(0.5 * sclera0).epsilon(0.1));
  }
  {  // No lashes: the picture is the one drawn without lashes at all; and with them it is another.
    RenderedEyeParams none = human;
    none.look.upper_lashes = 0;
    none.look.lower_lashes = 0;
    RenderedEyeParams off = human;
    off.lashes = false;
    Image a, b;
    render(a, none, s);
    render(b, off, s);
    CHECK(pixels(*a.frame) == pixels(*b.frame));
    CHECK(pixels(*a.frame) != base);
  }
}

TEST_CASE("rig.preview: the preview is what the app shows later, the mirror's flip already undone: a camera's mirror leaves it alone", "[rendered][rig]") {
  RigPreviewRequest q;
  q.camera = default_camera_rig(0);
  q.camera.mirror = false;
  q.camera.focal_px = 400;
  q.left = true;
  q.width = 160;
  q.height = 120;
  const RigPreviewImage plain = rendered_rig_preview(q);
  q.camera.mirror = true;
  const RigPreviewImage behind_mirror = rendered_rig_preview(q);
  REQUIRE(plain.width == 160);
  REQUIRE(behind_mirror.width == 160);
  CHECK(plain.pixels == behind_mirror.pixels);
}

TEST_CASE("rig.preview: a camera aimed at the left eye, from its side, shows the pupil in the middle of the picture", "[rendered][rig]") {
  RigPreviewRequest q;
  q.camera = default_camera_rig(0);
  q.camera.mirror = false;
  q.camera.focal_px = 400;
  q.camera.x = 70, q.camera.y = -60, q.camera.z = 25;
  q.left = true;
  q.width = 160;
  q.height = 120;
  auto pupil_of = [&](AimAt target) {
    const AimAngles a = aim_angles({.x = q.camera.x, .y = q.camera.y, .z = q.camera.z}, aim_place(target));
    q.camera.yaw = a.yaw;
    q.camera.pitch = a.pitch;
    const RigPreviewImage img = rendered_rig_preview(q);
    double sx = 0, sy = 0, n = 0;
    for (int r = 0; r < img.height; ++r) {
      for (int c = 0; c < img.width; ++c) {
        if (img.pixels[static_cast<std::size_t>(r * img.width + c)] < 40) sx += c, sy += r, n += 1;
      }
    }
    return std::array<double, 3>{n > 0 ? sx / n : -1.0, n > 0 ? sy / n : -1.0, n};
  };
  const auto at_it = pupil_of(AimAt::LeftEye);
  INFO(at_it[0] << ", " << at_it[1] << " from " << at_it[2] << " dark pixels");
  REQUIRE(at_it[2] > 20);
  CHECK(std::abs(at_it[0] - 80) < 6);
  CHECK(std::abs(at_it[1] - 60) < 6);
}
