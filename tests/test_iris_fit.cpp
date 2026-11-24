// The eye model fitted from the eyes' own movements, by the iris (the PI, 2026-11-21: "using the
// correlation between iris as the loss, and then just do a gradient on the parameters of the
// model"): each eye's globe, where it shows and how big, moved until the iris read through it and
// its cornea (IrisPattern) matches itself best across the frames. No targets, no glints, no lights:
// kappa and the reference direction stay what the eye model says. Hidden: [.sample-eye-models]
// makes the demo videos' eye models with it; [.iris-fit] measures it, on the demo videos and against
// the rendered eyes' truth.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <iomanip>
#include <limits>
#include <map>
#include <mutex>
#include <sstream>
#include <string>
#include <vector>

#include "openiris/calibration_file.hpp"
#include "openiris/clock.hpp"
#include "openiris/eye_model.hpp"
#include "openiris/frame.hpp"
#include "openiris/iris_fit.hpp"
#include "openiris/iris_pattern.hpp"
#include "openiris/prior_fit.hpp"
#include "openiris/rendered_eye.hpp"
#include "openiris/rig.hpp"
#include "openiris/tracker.hpp"
#include "openiris/video_source.hpp"

using namespace oi;

namespace {

/// One eye's frame, as stored: its image (the view's region), the pupil and the glints.
using Stored = IrisFrame;  // the frames as the fit keeps them (openiris/iris_fit.hpp)

/// Torsion measured through given eyes against given references, as the torsion step does.
struct Measure {
  std::array<Eye3D, kEyeCount> eye;
  std::array<std::vector<float>, kEyeCount> reference;
};
struct Row {
  std::uint64_t frame = 0;
  int eye = 0;
  double peak = 0;      // 0: no iris read
  double angle = kNaN;  // NaN: not measured (too little iris, a weak peak, or one at the end of the range)
  double torsion = kNaN;  // the eye's from Listing's law, + clockwise as the subject sees (eye_orientation's)
  double h = kNaN, v = kNaN;  // the line of sight (Fick, deg), from the pupil seen through the cornea
  Vec3 axis{kNaN, kNaN, kNaN};  // the pupil's axis (unit), for lines of sight with other kappas
};

/// An eye's pupil on the frame before, for its speed.
struct LastPupil {
  std::uint64_t frame = ~std::uint64_t{0} - 1;  // none yet
  Point pupil;
};

/// The test's step: stores every tenth frame of each eye (every `every()`-th); or, while measuring,
/// torsion on every frame.
class IrisFrames : public Stage {
 public:
  [[nodiscard]] std::string name() const override { return "test.iris_frames"; }
  void declare(Declarations& d) override {
    d.describe("Iris frames (test)", "Stores eye images", "For tests.", "Eye images, pupils and glints; or torsion.");
    (void)d.require<out::Image>("The eye's image.");
    pupil_ = d.require<out::PupilCenter>("The pupil.");
    edge_ = d.can_use<out::PupilEllipse>("The pupil's edge: its longest axis, as the torsion step reads it.");
    glints_ = d.can_use<out::Glints>("The glints, left out.");
  }
  void process(ViewContext& v) override {
    const std::uint64_t n = v.info.frame_number;
    const auto p = v.get(pupil_);
    if (!p.good() || !v.image.frame) return;
    double pupil_r = kNaN, roundness = kNaN;
    if (const auto el = v.get(edge_); el.good() && el->ellipse.major > 0) {
      pupil_r = el->ellipse.major / 2;
      roundness = el->ellipse.minor / el->ellipse.major;
    }
    std::vector<IrisMask> masks;
    if (const auto g = v.get(glints_); g.good()) {
      for (std::int32_t i = 0; i < g->glints.count; ++i) {
        const auto& it = g->glints.items[static_cast<std::size_t>(i)];
        const double r = (std::isfinite(it.size) ? it.size / 2 : 0.0) + 2;  // the torsion step's halo
        masks.push_back({.x = it.position.x, .y = it.position.y, .r2 = r * r});
      }
    }
    const GrayView f = GrayView::of(*v.image.frame);
    const int e = index(v.eye());
    std::lock_guard lock(mutex_);
    auto& last = last_[static_cast<std::size_t>(e)];
    const double speed = last.frame + 1 == n ? std::hypot(p->center.x - last.pupil.x, p->center.y - last.pupil.y) : kNaN;
    last = {.frame = n, .pupil = p->center};
    if (measure_) {
      Row row{.frame = n, .eye = e};
      if (pattern_.size() != 8 * 360) iris_.resize(8, 360), pattern_.assign(8 * 360, kNaN);
      const Eye3D& eye = measure_->eye[static_cast<std::size_t>(e)];
      if (Vec3 axis; eye_pupil_axis_through_cornea(eye, p->center.x, p->center.y, axis)) row.axis = axis;
      if (iris_.read(eye, f, p->center, pupil_r, masks, pattern_.data())) {
        double shift = 0, peak = 0;
        const int valid = iris_.correlate(pattern_.data(), measure_->reference[static_cast<std::size_t>(e)].data(), 25, 1.0, shift, peak);
        row.peak = std::isfinite(peak) ? std::max(0.0, peak) : 0.0;
        if (valid >= 0.3 * 8 * 360 && peak >= 0.3 && std::abs(shift) < 25) {
          const double half = shift * kPi / 360.0;
          const Quaternion about{.w = std::cos(half), .x = std::sin(half), .y = 0.0, .z = 0.0};
          const Quaternion turned = quaternion_product(quaternion_product(iris_.pupil_frame(), about),
                                                       quaternion_inverse(kappa_turn(eye.kappa_h, eye.kappa_v)));
          row.angle = eye.camera.lens.mirrored ? listing_torsion(turned) : -listing_torsion(turned);
          row.torsion = listing_torsion(turned);
        }
      }
      // The line of sight: the eye turned as Listing's law says and by its torsion as measured (none
      // measured: Listing's alone), kappa fixed in it.
      if (std::isfinite(row.axis.x)) {
        const Vec3 line = line_of_sight(row.axis, eye.kappa_h, eye.kappa_v, std::isfinite(row.torsion) ? row.torsion : 0.0);
        row.h = std::atan2(-line.y, line.x) * kDegPerRad;
        row.v = std::asin(std::clamp(line.z, -1.0, 1.0)) * kDegPerRad;
      }
      rows_.push_back(row);
      return;
    }
    if (n % static_cast<std::uint64_t>(every_) != 0) return;
    auto pixels = std::make_shared<const std::vector<std::uint8_t>>(f.data, f.data + static_cast<std::ptrdiff_t>(f.stride) * f.height);
    GrayView view = f;
    view.data = pixels->data();
    Stored s{.frame = n,
             .pixels = std::move(pixels),
             .view = view,
             .pupil = p->center,
             .pupil_r = pupil_r,
             .masks = std::move(masks),
             .roundness = roundness,
             .speed = speed,
             .time = v.image.frame->info().hw_timestamp};
    store_[static_cast<std::size_t>(e)].push_back(std::move(s));
  }
  static std::array<std::vector<Stored>, kEyeCount> take() {
    std::lock_guard lock(mutex_);
    auto out = std::move(store_);
    store_ = {};
    last_ = {};
    return out;
  }
  static void measure(const Measure* m) {
    std::lock_guard lock(mutex_);
    measure_ = m;
    rows_.clear();
  }
  static std::vector<Row> rows() {
    std::lock_guard lock(mutex_);
    return rows_;
  }
  /// Stores every n-th frame from now on (10 at first).
  static void every(int n) {
    std::lock_guard lock(mutex_);
    every_ = n;
  }
  /// How many frames are stored of each eye.
  static std::array<std::size_t, kEyeCount> stored() {
    std::lock_guard lock(mutex_);
    return {store_[0].size(), store_[1].size()};
  }
  static void add() {
    if (!StageRegistry::instance().create("test.iris_frames")) {
      StageRegistry::instance().add({"test.iris_frames", "", [] { return std::make_unique<IrisFrames>(); }});
    }
  }

 private:
  In<out::PupilCenter> pupil_;
  In<out::PupilEllipse> edge_;
  In<out::Glints> glints_;
  IrisPattern iris_;
  std::vector<float> pattern_;
  static inline std::mutex mutex_;
  static inline std::array<std::vector<Stored>, kEyeCount> store_;
  static inline const Measure* measure_ = nullptr;
  static inline std::vector<Row> rows_;
  static inline int every_ = 10;
  static inline std::array<LastPupil, kEyeCount> last_{};
};








/// The demo videos' frames, stored by the test's step.
std::array<std::vector<Stored>, kEyeCount> demo_frames(const std::vector<std::string>& files) {
  IrisFrames::add();
  (void)IrisFrames::take();
  IrisFrames::measure(nullptr);
  Tracker t;
  (void)t.load_profile("Demo video");
  // No calibration in effect: the pupil step reads the eye model's pixel size (the largest pupil), so
  // the profile's calibration, made from these frames, would shape them.
  t.commands().invoke("models.reset", Json::object());
  t.commands().invoke("calibration.set", {{"steps", Json::array({"gaze.eye_model"})}});
  t.commands().invoke("pipeline.set", {{"eye", {"pupil.centroid.approx", "glints.blob", "pupil.centroid", "test.iris_frames"}}});
  t.commands().invoke("playback.videos", {{"files", files}, {"loop", false}});
  t.start(Pacing::AsFastAsPossible);
  REQUIRE(t.wait_until_finished(300.0));
  t.stop();
  return IrisFrames::take();
}

/// Calibrate by hand on the demo videos (PLUGINS-SPEC 8.8.1), each eye as `placed` says; or, with
/// `placed` null, where Calibrate by hand starts it (from the first glint and the nearest light,
/// the rig's size). The calibration's result, with what was placed and the eye model's values; the
/// calibration is saved to `save_to` when it isn't empty.
Json place_by_hand(Json placed, const std::string& save_to = "") {
  Tracker t;
  (void)t.load_profile("Demo video");
  t.commands().invoke("models.reset", Json::object());
  t.commands().invoke("calibration.set", {{"steps", Json::array({"gaze.eye_model"})}});
  t.start(Pacing::RealTime);  // the profile's own source: the videos, looping, with their rig (0.07 mm a pixel)
  const double until = now() + 30;
  while (t.stats().live_processed < 10 && now() < until) sleep_until(now() + 0.01);
  REQUIRE(t.stats().live_processed >= 10);
  t.commands().invoke("calibration.start", {{"component", "gaze.eye_model"}, {"procedure", "by_hand"}});
  if (placed.is_null()) {
    const Json placing = t.commands().invoke("calibration.placing");
    INFO(placing["placing"].dump());
    placed = Json::object();
    for (const char* key : {"left", "right"}) placed[key] = placing["placing"]["eyes"][key]["start"];
  }
  t.commands().invoke("calibration.place", {{"placed", placed}});
  const Json status = t.calibration_status();
  INFO(status.dump());
  REQUIRE(status["result"]["ok"] == true);
  Json out = status["result"];
  out["placed"] = placed;
  out["eyes"] = t.models().get("oi/model/eye")->values;
  if (!save_to.empty()) t.commands().invoke("calibration.save", {{"file", save_to}});
  t.stop();
  return out;
}

/// The eye whose globe shows at (g.cx, g.cy) with g.f mm a pixel at its pupil, through the camera
/// `base` has (the rig's, never fitted: PLUGINS-SPEC 8.14 (d)): on the camera's ray there, as far as
/// that size says (place_eye's, without the rig's distance weighed in).
Eye3D with_globe(const Eye3D& base, const Globe& g) {
  Eye3D e = base;
  Vec3 ray = base.camera.frame_from_camera.turn(base.camera.lens.ray(g.cx, g.cy));
  ray = ray / norm(ray);
  e.rest_center = base.camera.position() + (g.f * base.camera.lens.f / dot(ray, base.camera.forward()) + base.shape.pupil_distance_mm) * ray;
  return e;
}

/// Where `eye`'s globe shows and its pixel size at its pupil: with_globe's, back.
Globe globe_of(const Eye3D& eye) {
  Globe g;
  const Vec3 to = eye.rest_center - eye.camera.position();
  if (!eye.camera.project(eye.rest_center, g.cx, g.cy)) return g;
  g.f = (norm(to) - eye.shape.pupil_distance_mm) * dot(to / norm(to), eye.camera.forward()) / eye.camera.lens.f;
  return g;
}

struct Fitted {
  std::array<Eye3D, kEyeCount> before;  // the eyes where Calibrate by hand starts them
  std::array<Eye3D, kEyeCount> after;   // the eyes fitted
  std::array<double, kEyeCount> score_before{}, score_after{};
  std::array<std::size_t, kEyeCount> ref{};  // each eye's reference frame, the whole fit's
  Json placed;                          // what a hand would place for the eyes fitted
};

/// Each eye's globe fitted on the demo's frames, from where Calibrate by hand starts it.
Fitted fit_demo(const std::vector<std::string>& files, const std::array<std::vector<Stored>, kEyeCount>& frames) {
  Fitted out;
  const Json start = place_by_hand(Json());
  out.placed = start["placed"];
  const auto refs = iris_reference_frames(frames);
  for (int e = 0; e < kEyeCount; ++e) {
    const char* key = e == 0 ? "left" : "right";
    const auto ei = static_cast<std::size_t>(e);
    REQUIRE(eye_3d_from_model(start["eyes"][key], out.before[ei]));
    const Eye3D& base = out.before[ei];
    const auto& mine = frames[ei];
    REQUIRE(mine.size() > 300);
    const Globe from = globe_of(base);
    REQUIRE(from.f > 0);
    const std::size_t ref = refs[ei];
    REQUIRE(ref < mine.size());
    out.ref[ei] = ref;
    // The globe's size kept within 30 % of where it starts (a plain bound: the iris alone would let it
    // grow until the eye barely turns, a weak optimum).
    auto score = [&](const Globe& g) { return std::abs(std::log(g.f / from.f)) < std::log(1.3) ? iris_mean_correlation(mine, ref, with_globe(base, g)) : 0.0; };
    const Globe fitted = fit_globe(from, score, 45, 5);
    out.after[ei] = with_globe(base, fitted);
    out.score_before[ei] = score(from);
    out.score_after[ei] = score(fitted);
    // As a hand places it: where the globe shows, and the pixel size at its pupil.
    out.placed[key]["center"] = {fitted.cx, fitted.cy};
    out.placed[key]["mm_per_px"] = fitted.f;
  }
  return out;
}

struct Metrics {
  double mean_quality = kNaN, both = kNaN, sd = kNaN;
};

/// Torsion over the whole recording through these eyes, the reference each eye's frame `refs`
/// read through them: from frame 250, the mean correlation over the frames with a pupil (none read:
/// 0), both eyes measured, and left minus right (robust SD).
Metrics torsion_with(const std::vector<std::string>& files, const std::array<std::vector<Stored>, kEyeCount>& frames,
                     const std::array<Eye3D, kEyeCount>& eyes, const std::array<std::size_t, kEyeCount>& refs, const char* label) {
  Measure m{.eye = eyes, .reference = {}};
  for (std::size_t e = 0; e < kEyeCount; ++e) {
    m.reference[e] = iris_reference(frames[e], refs[e], eyes[e]);
    REQUIRE(!m.reference[e].empty());
  }
  IrisFrames::measure(&m);
  {
    Tracker t;
    (void)t.load_profile("Demo video");
    t.commands().invoke("calibration.set", {{"steps", Json::array({"gaze.eye_model"})}});
    t.commands().invoke("pipeline.set", {{"eye", {"pupil.centroid.approx", "glints.blob", "pupil.centroid", "test.iris_frames"}}});
    t.commands().invoke("playback.videos", {{"files", files}, {"loop", false}});
    t.start(Pacing::AsFastAsPossible);
    REQUIRE(t.wait_until_finished(600.0));
    t.stop();
  }
  const auto rows = IrisFrames::rows();
  IrisFrames::measure(nullptr);
  // OI_IRIS_FIT_OUT=prefix writes every frame's, prefix_<label>.tsv, for a closer look.
  if (const char* out = std::getenv("OI_IRIS_FIT_OUT"); out && *out) {
    if (std::FILE* f = std::fopen((std::string(out) + "_" + label + ".tsv").c_str(), "w")) {
      std::fprintf(f, "frame\teye\tpeak\ttorsion\th\tv\tax\tay\taz\tmirrored\n");
      for (const Row& r : rows) {
        std::fprintf(f, "%llu\t%d\t%.4f\t%.4f\t%.3f\t%.3f\t%.6f\t%.6f\t%.6f\t%d\n", static_cast<unsigned long long>(r.frame), r.eye, r.peak,
                     r.angle, r.h, r.v, r.axis.x, r.axis.y, r.axis.z, eyes[static_cast<std::size_t>(r.eye)].camera.lens.mirrored ? 1 : 0);
      }
      std::fclose(f);
    }
  }
  std::map<std::uint64_t, std::array<double, 2>> angle;
  double q = 0;
  int nq = 0;
  for (const Row& r : rows) {
    if (r.frame < 250) continue;
    q += r.peak, ++nq;
    auto& a = angle.try_emplace(r.frame, std::array<double, 2>{kNaN, kNaN}).first->second;
    a[static_cast<std::size_t>(r.eye)] = r.angle;
  }
  Metrics out;
  out.mean_quality = nq > 0 ? q / nq : kNaN;
  std::vector<double> diff;
  for (const auto& [frame, a] : angle) {
    if (std::isfinite(a[0]) && std::isfinite(a[1])) diff.push_back(a[0] - a[1]);
  }
  out.both = angle.empty() ? kNaN : static_cast<double>(diff.size()) / angle.size();
  if (diff.size() > 10) {
    std::sort(diff.begin(), diff.end());
    const double med = diff[diff.size() / 2];
    for (double& d : diff) d = std::abs(d - med);
    std::sort(diff.begin(), diff.end());
    out.sd = 1.4826 * diff[diff.size() / 2];
  }
  return out;
}

/// The two eyes' gaze on the same frames (the subject looks at one place with both), each from its
/// pupil seen through its cornea: left minus right, horizontal and vertical, the median and 5 to 95 %.
std::string agreement(const std::array<std::vector<Stored>, kEyeCount>& frames, const std::array<Eye3D, kEyeCount>& eyes) {
  std::vector<double> dh, dv;
  for (const Stored& l : frames[0]) {
    const auto r = std::find_if(frames[1].begin(), frames[1].end(), [&](const Stored& x) { return x.frame == l.frame; });
    if (r == frames[1].end()) continue;
    std::array<double, 2> h{}, v{};
    bool ok = true;
    for (std::size_t e = 0; e < kEyeCount && ok; ++e) {
      const Stored& st = e == 0 ? l : *r;
      Vec3 axis;
      ok = eye_pupil_axis_through_cornea(eyes[e], st.pupil.x, st.pupil.y, axis);
      if (!ok) break;
      const Vec3 line = line_of_sight(axis, eyes[e].kappa_h, eyes[e].kappa_v, 0.0);
      h[e] = std::atan2(-line.y, line.x) * kDegPerRad;
      v[e] = std::asin(std::clamp(line.z, -1.0, 1.0)) * kDegPerRad;
    }
    if (ok) dh.push_back(h[0] - h[1]), dv.push_back(v[0] - v[1]);
  }
  if (dh.empty()) return "no frame with both eyes";
  auto summary = [](std::vector<double> d) {
    std::sort(d.begin(), d.end());
    char b[96];
    std::snprintf(b, sizeof b, "%+.1f° (%+.1f to %+.1f)", d[d.size() / 2], d[d.size() / 20], d[d.size() * 19 / 20]);
    return std::string(b);
  };
  return "horizontal " + summary(dh) + ", vertical " + summary(dv);
}

// ---- The joint fit: both eyes, rigid in 3D ----
//
// The head's frame is the eyes' own (OpenIris's: from the point between them, y toward the left
// eye): the eyes' centers at (0, ±ipd/2, 0). Each camera is where it is against its eye (its globe
// where it shows in the image and how far in front: EyeInCamera, what the iris measures) and turned
// in the head (its rig's orientation, then a turn the fit finds). Each eye's line of sight: its
// pupil's axis seen through its cornea, the eye turned as Listing's law says and by its torsion as
// measured, kappa fixed in it. Two lines of sight that meet lie in one plane with the line between
// the eyes' centers: their elevations about that line are equal, whatever the distance.

/// An eye as its camera sees it: where its globe's center shows (u, v, px) and how far in front of
/// the camera it is along the camera's axis (z, mm), through the camera's own lens.
struct EyeInCamera {
  double u = 0, v = 0, z = 0;
};

/// A turn by the rotation vector `deg` (deg; head frame: x the roll, y the pitch, z the yaw).
Quaternion turn_by(const Vec3& deg) {
  const double n = norm(deg);
  if (!(n > 1e-12)) return {.w = 1.0, .x = 0.0, .y = 0.0, .z = 0.0};
  const double a = n * kRadPerDeg, s = std::sin(a / 2) / n;
  return {.w = std::cos(a / 2), .x = s * deg.x, .y = s * deg.y, .z = s * deg.z};
}

/// The eye with its center at `center` (head frame), seen through `lens` by a camera turned
/// `rotation` (camera → head) and placed so that its globe is where `g` says.
Eye3D eye_at(const Vec3& center, const Quaternion& rotation, const Intrinsics& lens, const EyeInCamera& g, double kappa_h,
             double kappa_v, double iris_mm) {
  Eye3D e;
  e.rest_center = center;
  e.kappa_h = kappa_h;
  e.kappa_v = kappa_v;
  e.iris_mm = iris_mm;
  e.camera.lens = lens;
  const Vec3 in_camera = g.z * Vec3{.x = (g.u - lens.cx) / (lens.mirrored ? -lens.f : lens.f), .y = (g.v - lens.cy) / lens.f, .z = 1.0};
  e.camera.frame_from_camera = Pose{.rotation = rotation, .translation = center - rotate(rotation, in_camera)};
  return e;
}

using M3 = std::array<std::array<double, 3>, 3>;
bool invert3(const M3& a, M3& out) {
  const double det = a[0][0] * (a[1][1] * a[2][2] - a[1][2] * a[2][1]) - a[0][1] * (a[1][0] * a[2][2] - a[1][2] * a[2][0]) +
                     a[0][2] * (a[1][0] * a[2][1] - a[1][1] * a[2][0]);
  if (!(std::abs(det) > 1e-300)) return false;
  for (int i = 0; i < 3; ++i) {
    for (int j = 0; j < 3; ++j) {
      const int i1 = (j + 1) % 3, i2 = (j + 2) % 3, j1 = (i + 1) % 3, j2 = (i + 2) % 3;
      out[static_cast<std::size_t>(i)][static_cast<std::size_t>(j)] =
          (a[static_cast<std::size_t>(i1)][static_cast<std::size_t>(j1)] * a[static_cast<std::size_t>(i2)][static_cast<std::size_t>(j2)] -
           a[static_cast<std::size_t>(i1)][static_cast<std::size_t>(j2)] * a[static_cast<std::size_t>(i2)][static_cast<std::size_t>(j1)]) / det;
    }
  }
  return true;
}


/// Each stored frame's torsion read through `eye` against the reference (frame `ref` read through it;
/// deg, the eye's from Listing's law, + clockwise as the subject sees); NaN where not measured.
std::vector<double> torsions(const std::vector<Stored>& frames, std::size_t ref, const Eye3D& eye) {
  std::vector<double> out(frames.size(), kNaN);
  const std::vector<float> reference = iris_reference(frames, ref, eye);
  if (reference.empty()) return out;
  IrisPattern iris;
  iris.resize(8, 360);
  std::vector<float> p(iris.size(), kNaN);
  for (std::size_t i = 0; i < frames.size(); ++i) {
    const Stored& s = frames[i];
    if (!iris.read(eye, s.view, s.pupil, s.pupil_r, s.masks, p.data())) continue;
    double shift = 0, peak = 0;
    const int valid = iris.correlate(p.data(), reference.data(), 25, 1.0, shift, peak);
    if (!(valid >= 0.3 * 8 * 360 && peak >= 0.3 && std::abs(shift) < 25)) continue;
    const double half = shift * kPi / 360.0;
    const Quaternion about{.w = std::cos(half), .x = std::sin(half), .y = 0.0, .z = 0.0};
    out[i] = listing_torsion(quaternion_product(quaternion_product(iris.pupil_frame(), about), quaternion_inverse(kappa_turn(eye.kappa_h, eye.kappa_v))));
  }
  return out;
}

/// One eye's globe against its camera by its iris (stage one): the mean correlation's best (the
/// depth kept within 30 % of where it starts, a plain bound), and how far that's known from the
/// frames' own spread: the M-estimator's sandwich, A⁻¹ B A⁻¹ / N, the frames' gradients summed over
/// blocks of 10 stored frames (about a second: neighbors aren't independent).
struct IrisFit {
  EyeInCamera at;
  M3 cov{};
  double score = 0;
  bool known = false;  // the sandwich worked out (the best isn't at the bound)
  std::size_t ref = 0;  // the reference's frame
};
IrisFit iris_fit(const std::vector<Stored>& frames, std::size_t ref, const std::function<Eye3D(const EyeInCamera&)>& eye_of,
                 const EyeInCamera& start, double reach_px) {
  IrisFit out;
  out.ref = ref;
  REQUIRE(out.ref < frames.size());
  auto score = [&](const Globe& g) {
    return std::abs(std::log(g.f / start.z)) < std::log(1.3) ? iris_mean_correlation(frames, out.ref, eye_of({g.cx, g.cy, g.f})) : 0.0;
  };
  const Globe best = fit_globe({start.u, start.v, start.z}, score, reach_px, 5);
  out.at = {best.cx, best.cy, best.f};
  out.score = score(best);
  // The sandwich.
  const std::array<double, 3> step{1.0, 1.0, 0.5};
  auto at = [&](std::array<double, 3> d) { return iris_correlations(frames, out.ref, eye_of({out.at.u + d[0], out.at.v + d[1], out.at.z + d[2]})); };
  const std::size_t n = frames.size();
  const auto c0 = at({0, 0, 0});
  std::array<std::vector<double>, 3> cp, cm;
  for (std::size_t k = 0; k < 3; ++k) {
    std::array<double, 3> d{};
    d[k] = step[k];
    cp[k] = at(d);
    d[k] = -step[k];
    cm[k] = at(d);
  }
  M3 hess{};
  for (std::size_t k = 0; k < 3; ++k) {
    for (std::size_t i = 0; i < n; ++i) hess[k][k] += (cp[k][i] - 2 * c0[i] + cm[k][i]) / (step[k] * step[k]) / static_cast<double>(n);
  }
  for (std::size_t k = 0; k < 3; ++k) {
    for (std::size_t l = k + 1; l < 3; ++l) {
      std::array<double, 3> pp{}, pm{}, mp{}, mm{};
      pp[k] = step[k], pp[l] = step[l];
      pm[k] = step[k], pm[l] = -step[l];
      mp[k] = -step[k], mp[l] = step[l];
      mm[k] = -step[k], mm[l] = -step[l];
      const auto a = at(pp), b = at(pm), c = at(mp), d = at(mm);
      double h = 0;
      for (std::size_t i = 0; i < n; ++i) h += (a[i] - b[i] - c[i] + d[i]) / (4 * step[k] * step[l]) / static_cast<double>(n);
      hess[k][l] = hess[l][k] = h;
    }
  }
  M3 a_mat{}, a_inv{};
  for (std::size_t k = 0; k < 3; ++k) {
    for (std::size_t l = 0; l < 3; ++l) a_mat[k][l] = -hess[k][l];
  }
  if (!invert3(a_mat, a_inv) || !(a_mat[0][0] > 0 && a_mat[1][1] > 0 && a_mat[2][2] > 0)) return out;
  std::vector<std::array<double, 3>> g(n);
  std::array<double, 3> mean{};
  for (std::size_t i = 0; i < n; ++i) {
    for (std::size_t k = 0; k < 3; ++k) g[i][k] = (cp[k][i] - cm[k][i]) / (2 * step[k]), mean[k] += g[i][k] / static_cast<double>(n);
  }
  std::vector<std::size_t> order(n);
  for (std::size_t i = 0; i < n; ++i) order[i] = i;
  std::sort(order.begin(), order.end(), [&](std::size_t x, std::size_t y) { return frames[x].frame < frames[y].frame; });
  M3 b{};
  for (std::size_t start_i = 0; start_i < n; start_i += 10) {
    std::array<double, 3> s{};
    for (std::size_t j = start_i; j < std::min(n, start_i + 10); ++j) {
      for (std::size_t k = 0; k < 3; ++k) s[k] += g[order[j]][k] - mean[k];
    }
    for (std::size_t k = 0; k < 3; ++k) {
      for (std::size_t l = 0; l < 3; ++l) b[k][l] += s[k] * s[l] / static_cast<double>(n);
    }
  }
  for (std::size_t k = 0; k < 3; ++k) {
    for (std::size_t l = 0; l < 3; ++l) {
      double v = 0;
      for (std::size_t p = 0; p < 3; ++p) {
        for (std::size_t q = 0; q < 3; ++q) v += a_inv[k][p] * b[p][q] * a_inv[q][l];
      }
      out.cov[k][l] = v / static_cast<double>(n);
    }
  }
  out.known = std::abs(std::log(out.at.z / start.z)) < std::log(1.3) - 0.01;
  return out;
}

/// What the joint fit is given about the two eyes: their frames (each with its torsion, through
/// the iris's eye), each eye's iris fit, and each camera's rig: its orientation, lens, and how far
/// the rig puts it from its eye.
struct JointInput {
  std::array<const std::vector<Stored>*, kEyeCount> frames{};
  std::array<std::vector<double>, kEyeCount> torsion;
  std::array<IrisFit, kEyeCount> iris;
  std::array<Quaternion, kEyeCount> rig_rotation{};
  std::array<Intrinsics, kEyeCount> lens{};
  std::array<double, kEyeCount> rig_z{};
  double ipd = 63.0;
  double iris_mm = kTypicalIrisMm;
  double turn_width = 10.0;   // deg: how far the rig's orientations are trusted
  double depth_width = 5.0;   // mm: how far the rig's distances are
  // What else is let free (measured, 2026-11-21: each takes up other errors, so held by default):
  // the globes against their iris fits (with the sandwich widened by `globe_floor`: px, px, mm;
  // left free, the lines of sight meet best with the globes so near the camera that the eyes barely
  // turn), the cameras' relative yaw (what the distance looked at sets), and the kappa v difference
  // apart from the cameras' relative pitch (the data can't tell them apart: correlated 0.98).
  bool free_globes = false;
  std::array<double, 3> globe_floor{0.0, 0.0, 0.0};
  bool free_relative_yaw = false;
  bool free_kappa_v_difference = false;
};
struct JointFit {
  std::array<Eye3D, kEyeCount> eye;
  std::vector<PriorParameter> params;
  double disparity_sd = kNaN;  // after the fit (robust)
  int pairs = 0;
  std::string report;
};

JointFit joint_fit(const JointInput& in, const std::array<double, 4>& kappa_start) {
  // The frames both eyes have, their torsion measured.
  std::vector<std::pair<std::size_t, std::size_t>> pairs;
  const auto& left = *in.frames[0];
  const auto& right = *in.frames[1];
  for (std::size_t i = 0; i < left.size(); ++i) {
    for (std::size_t j = 0; j < right.size(); ++j) {
      if (left[i].frame == right[j].frame && std::isfinite(in.torsion[0][i]) && std::isfinite(in.torsion[1][j])) pairs.emplace_back(i, j);
    }
  }
  JointFit out;
  out.pairs = static_cast<int>(pairs.size());
  const char* key[2] = {"left", "right"};
  std::vector<PriorParameter>& p = out.params;
  for (int e = 0; e < 2; ++e) {
    const IrisFit& f = in.iris[static_cast<std::size_t>(e)];
    const double held = in.free_globes ? std::numeric_limits<double>::infinity() : 0.0;  // free: the iris's sandwich their prior
    p.push_back({.name = std::string(key[e]) + " globe u", .value = f.at.u, .width = held, .step = 0.2});
    p.push_back({.name = std::string(key[e]) + " globe v", .value = f.at.v, .width = held, .step = 0.2});
    p.push_back({.name = std::string(key[e]) + " globe z", .value = f.at.z, .mean = in.rig_z[static_cast<std::size_t>(e)],
                 .width = in.free_globes ? in.depth_width : 0.0, .step = 0.05});
  }
  // What the two eyes differ by, free with its prior; what they share held (width 0): the cameras'
  // shared turn is the head's reference direction, and a kappa both eyes share turns both lines of
  // sight alike: neither shows in the lines' meeting, and left free they take up other errors.
  for (const char* axis : {"roll", "pitch", "yaw"}) {
    const bool yaw = std::string(axis) == "yaw";
    p.push_back({.name = std::string("cameras' relative ") + axis, .value = 0.0, .mean = 0.0,
                 .width = yaw && !in.free_relative_yaw ? 0.0 : in.turn_width, .step = 0.02});
  }
  for (const char* axis : {"roll", "pitch", "yaw"}) {
    p.push_back({.name = std::string("cameras' shared ") + axis, .value = 0.0, .mean = 0.0, .width = 0.0, .step = 0.02});
  }
  const double nasal = (kappa_start[0] - kappa_start[2]) / 2, shared_h = (kappa_start[0] + kappa_start[2]) / 2;
  p.push_back({.name = "nasal kappa", .value = nasal, .mean = typical_kappa_h_deg(0), .width = 2.0, .step = 0.02});
  p.push_back({.name = "kappa v difference", .value = kappa_start[1] - kappa_start[3], .mean = 0.0, .width = in.free_kappa_v_difference ? 2.0 : 0.0, .step = 0.02});
  p.push_back({.name = "shared kappa h", .value = shared_h, .mean = 0.0, .width = 0.0, .step = 0.02});
  p.push_back({.name = "shared kappa v", .value = (kappa_start[1] + kappa_start[3]) / 2, .mean = 0.0, .width = 0.0, .step = 0.02});
  // Each eye's iris as a prior on its globe: whitened by its sandwich (L, L Lᵀ = Σ⁻¹).
  std::array<M3, 2> whiten{};
  for (std::size_t e = 0; e < 2; ++e) {
    M3 inv{}, cov = in.iris[e].cov;
    REQUIRE(in.iris[e].known);
    for (std::size_t i = 0; i < 3; ++i) cov[i][i] += in.globe_floor[i] * in.globe_floor[i];
    REQUIRE(invert3(cov, inv));
    // Cholesky of inv (lower), then Lᵀ.
    M3 l{};
    for (std::size_t i = 0; i < 3; ++i) {
      for (std::size_t j = 0; j <= i; ++j) {
        double s = inv[i][j];
        for (std::size_t k = 0; k < j; ++k) s -= l[i][k] * l[j][k];
        l[i][j] = i == j ? std::sqrt(std::max(s, 1e-30)) : s / l[j][j];
      }
    }
    for (std::size_t i = 0; i < 3; ++i) {
      for (std::size_t j = 0; j < 3; ++j) whiten[e][i][j] = l[j][i];
    }
  }
  // x: the globes (0–5), the cameras' relative turn (6–8) and shared turn (9–11), the nasal kappa
  // (12), the kappa v difference (13), the shared kappa h (14) and v (15).
  auto eyes_of = [&](const std::vector<double>& x) {
    std::array<Eye3D, 2> eyes;
    for (std::size_t e = 0; e < 2; ++e) {
      const double side = e == 0 ? 0.5 : -0.5;
      const Vec3 center{.x = 0.0, .y = e == 0 ? in.ipd / 2 : -in.ipd / 2, .z = 0.0};
      const Vec3 turn{x[9] + side * x[6], x[10] + side * x[7], x[11] + side * x[8]};
      const Quaternion rot = quaternion_product(turn_by(turn), in.rig_rotation[e]);
      const double kh = x[14] + (e == 0 ? x[12] : -x[12]), kv = x[15] + side * x[13];
      eyes[e] = eye_at(center, rot, in.lens[e], {x[3 * e], x[3 * e + 1], x[3 * e + 2]}, kh, kv, in.iris_mm);
    }
    return eyes;
  };
  // Each pair's elevations about the line between the eyes' centers (the head's y: the frame is the
  // eyes' own), left minus right, deg.
  auto disparities = [&](const std::vector<double>& x, std::vector<double>& d) {
    const auto eyes = eyes_of(x);
    d.assign(pairs.size(), kNaN);
    int failed = 0;
    for (std::size_t k = 0; k < pairs.size(); ++k) {
      std::array<double, 2> el{};
      bool ok = true;
      for (std::size_t e = 0; e < 2 && ok; ++e) {
        const std::size_t i = e == 0 ? pairs[k].first : pairs[k].second;
        const Stored& s = (*in.frames[e])[i];
        Vec3 axis;
        ok = eye_pupil_axis_through_cornea(eyes[e], s.pupil.x, s.pupil.y, axis);
        if (!ok) break;
        const Vec3 line = line_of_sight(axis, eyes[e].kappa_h, eyes[e].kappa_v, in.torsion[e][i]);
        el[e] = std::atan2(line.z, line.x) * kDegPerRad;
      }
      if (ok) d[k] = el[0] - el[1];
      else ++failed;
    }
    return failed <= static_cast<int>(pairs.size()) / 10;
  };
  double sigma = 0.5;  // deg, the disparities' spread; measured after a first fit
  auto residuals = [&](const std::vector<double>& x, std::vector<double>& r) {
    r.clear();
    for (std::size_t e = 0; e < 2 && in.free_globes; ++e) {
      const IrisFit& f = in.iris[e];
      const std::array<double, 3> dd{x[3 * e] - f.at.u, x[3 * e + 1] - f.at.v, x[3 * e + 2] - f.at.z};
      for (std::size_t i = 0; i < 3; ++i) r.push_back(whiten[e][i][0] * dd[0] + whiten[e][i][1] * dd[1] + whiten[e][i][2] * dd[2]);
    }
    std::vector<double> d;
    if (!disparities(x, d)) return false;
    for (double v : d) {
      const double z = std::isfinite(v) ? v / sigma : 3.0;  // a pair that can't be worked out counts as 3 spreads off
      r.push_back(std::copysign(std::sqrt(2 * (std::sqrt(1 + z * z) - 1)), z));  // soft L1
    }
    return true;
  };
  for (int pass = 0; pass < 2; ++pass) {
    REQUIRE(fit_with_priors(p, residuals, 60));
    std::vector<double> x;
    for (const auto& q : p) x.push_back(q.value);
    std::vector<double> d;
    (void)disparities(x, d);
    std::vector<double> ok;
    for (double v : d) {
      if (std::isfinite(v)) ok.push_back(v);
    }
    std::sort(ok.begin(), ok.end());
    const double med = ok[ok.size() / 2];
    for (double& v : ok) v = std::abs(v - med);
    std::sort(ok.begin(), ok.end());
    out.disparity_sd = 1.4826 * ok[ok.size() / 2];
    sigma = std::max(out.disparity_sd, 0.05);
  }
  std::vector<double> x;
  for (const auto& q : p) x.push_back(q.value);
  out.eye = eyes_of(x);
  // What the data tell apart: the posterior's covariance at the best, (JᵀJ)⁻¹ with the priors'
  // rows (1 / width), for the parameters and their sums and differences between the eyes.
  const std::size_t m = p.size();
  std::vector<double> r0, rp, rm;
  REQUIRE(residuals(x, r0));
  std::vector<std::vector<double>> jac(r0.size() + m, std::vector<double>(m, 0.0));
  for (std::size_t j = 0; j < m; ++j) {
    if (p[j].held()) {  // apart from the rest: its row alone, its entries unread
      jac[r0.size() + j][j] = 1.0;
      continue;
    }
    std::vector<double> xp = x, xm = x;
    xp[j] += p[j].step;
    xm[j] -= p[j].step;
    REQUIRE(residuals(xp, rp));
    REQUIRE(residuals(xm, rm));
    for (std::size_t k = 0; k < r0.size(); ++k) jac[k][j] = (rp[k] - rm[k]) / (2 * p[j].step);
    if (std::isfinite(p[j].width)) jac[r0.size() + j][j] = 1.0 / p[j].width;
  }
  std::vector<double> ata(m * m, 0.0);
  for (const auto& row : jac) {
    for (std::size_t a = 0; a < m; ++a) {
      for (std::size_t b = 0; b < m; ++b) ata[a * m + b] += row[a] * row[b];
    }
  }
  // Invert by Gauss–Jordan.
  std::vector<double> inv(m * m, 0.0);
  for (std::size_t i = 0; i < m; ++i) inv[i * m + i] = 1.0;
  for (std::size_t c = 0; c < m; ++c) {
    std::size_t piv = c;
    for (std::size_t rr = c + 1; rr < m; ++rr) {
      if (std::abs(ata[rr * m + c]) > std::abs(ata[piv * m + c])) piv = rr;
    }
    for (std::size_t k = 0; k < m; ++k) std::swap(ata[c * m + k], ata[piv * m + k]), std::swap(inv[c * m + k], inv[piv * m + k]);
    const double dvd = ata[c * m + c];
    for (std::size_t k = 0; k < m; ++k) ata[c * m + k] /= dvd, inv[c * m + k] /= dvd;
    for (std::size_t rr = 0; rr < m; ++rr) {
      if (rr == c) continue;
      const double f = ata[rr * m + c];
      for (std::size_t k = 0; k < m; ++k) ata[rr * m + k] -= f * ata[c * m + k], inv[rr * m + k] -= f * inv[c * m + k];
    }
  }
  std::string rep;
  char buf[200];
  for (std::size_t j = 0; j < m; ++j) {
    if (p[j].held()) {
      std::snprintf(buf, sizeof buf, "  %-26s %9.3f  held\n", p[j].name.c_str(), p[j].value);
      rep += buf;
      continue;
    }
    const double sd = std::sqrt(std::max(0.0, inv[j * m + j]));
    std::snprintf(buf, sizeof buf, "  %-26s %9.3f  ± %.3f%s\n", p[j].name.c_str(), p[j].value, sd,
                  std::isfinite(p[j].width) ? (" (prior " + std::to_string(p[j].mean).substr(0, 6) + " ± " + std::to_string(p[j].width).substr(0, 4) +
                                               ", from the data " + std::to_string(static_cast<int>(std::lround(100 * std::max(0.0, 1 - sd * sd / (p[j].width * p[j].width)))) ) + " %)").c_str()
                                            : "");
    rep += buf;
  }
  // The vertical: the cameras' relative pitch and the kappa v difference both tilt one line of sight
  // against the other; how far the data tell them apart.
  if (in.free_kappa_v_difference) {
    const std::size_t a = static_cast<std::size_t>(parameter_index(p, "cameras' relative pitch"));
    const std::size_t b = static_cast<std::size_t>(parameter_index(p, "kappa v difference"));
    const double ca = inv[a * m + a], cb = inv[b * m + b], cab = inv[a * m + b];
    std::snprintf(buf, sizeof buf, "  relative pitch and kappa v difference: correlated %.2f; their sum %.3f ± %.3f\n", cab / std::sqrt(ca * cb),
                  p[a].value + p[b].value, std::sqrt(std::max(0.0, ca + cb + 2 * cab)));
    rep += buf;
  }
  std::snprintf(buf, sizeof buf, "  %d frames with both eyes' torsion; the disparities' robust spread after the fit %.3f°\n", out.pairs, out.disparity_sd);
  rep += buf;
  out.report = rep;
  return out;
}


}  // namespace

// The demo videos' eye models: each eye's globe fitted by the iris, from where Calibrate by hand
// starts it, placed by hand there; the eye's corners (by hand, PLUGINS-SPEC 24.10 decision 7): the
// outer ones where the lids meet in the pictures, the inner ones beyond them, where the margins
// converge toward (read by eye). Kappa the typical 5° nasal; no zero: the camera where the profile's
// rig puts it. Makes them again when the videos change; then 1 target, which sets gaze's zero and
// the torsion reference over the steady look ([.demo-calibration]). Hidden: run it by its tag, [.sample-eye-models].
TEST_CASE("the demo videos' eye models, fitted by the iris, made again", "[.sample-eye-models]") {
  const auto files = find_sample_videos();
  if (!video_files_supported() || files.size() != 2) SKIP("needs OpenCV and the sample videos");
  const auto frames = demo_frames(files);
  Fitted f = fit_demo(files, frames);
  f.placed["left"]["corners"] = {{"inner", {390.0, 140.0}}, {"outer", {14.0, 132.0}}};
  f.placed["right"]["corners"] = {{"inner", {-85.0, 125.0}}, {"outer", {285.0, 114.0}}};
  const std::filesystem::path out = std::filesystem::path(files[0]).parent_path() / "JorgeEyeModels.json";
  const Json result = place_by_hand(f.placed, out.string());
  // The eye model, the head model and the torsion reference (by hand's held frame; the demo's own,
  // over the steady look, comes after it, from 1 target: [.demo-calibration]).
  CHECK(read_calibration_record(out)["models"].size() == 3);
  WARN("the demo videos' eye models, fitted by the iris (mean correlation " << f.score_before[0] << " and " << f.score_before[1]
       << " where placing starts, " << f.score_after[0] << " and " << f.score_after[1] << " fitted; the reference frames "
       << frames[0][f.ref[0]].frame << " and " << frames[1][f.ref[1]].frame << "): " << f.placed.dump() << " in " << out.string());
}

TEST_CASE("the eye model fitted by the iris on the demo videos: torsion and the two eyes' gaze", "[.iris-fit]") {
  // Measured 2026-11-21 against the globes as placed from the glints then (a light assumed at the
  // camera): mean correlation 0.51, both eyes measured 63 %, left minus right 0.27°, the eyes' gaze
  // 27° apart horizontally; fitted through the lens alone, without the cornea: 0.57, 83 %, 0.26°,
  // 4.3° apart.
  const auto files = find_sample_videos();
  if (!video_files_supported() || files.size() != 2) SKIP("needs OpenCV and the sample videos");
  const auto frames = demo_frames(files);
  const Fitted f = fit_demo(files, frames);
  const Metrics before = torsion_with(files, frames, f.before, f.ref, "start");
  const Metrics after = torsion_with(files, frames, f.after, f.ref, "fitted");
  WARN("fitted by the iris: mean correlation on the frames stored " << f.score_before[0] << " and " << f.score_before[1]
       << " where placing starts, " << f.score_after[0] << " and " << f.score_after[1] << " fitted\n"
       << "torsion over the recording (frames from 250): mean correlation, both eyes measured, left minus right (robust SD):\n"
       << "  where placing starts: " << before.mean_quality << ", " << 100 * before.both << " %, " << before.sd << "°\n"
       << "  fitted:                " << after.mean_quality << ", " << 100 * after.both << " %, " << after.sd << "°\n"
       << "left minus right gaze on the same frames:\n  where placing starts: " << agreement(frames, f.before)
       << "\n  fitted:                " << agreement(frames, f.after));
  CHECK(after.mean_quality > before.mean_quality);
}

/// Rendered frames through the app's own steps, as the demo's go (the pupil and the glints as
/// they're found, not the truth): the realistic goggles, a camera on each eye, the eyes moving as the
/// renderer moves them (both the same way, about ±21° × ±12°, rolled together by `torsion`'s
/// amplitude), kappa `kappa`; every fifth frame stored, `stored` of each eye. No frame in them is
/// made special (none straight ahead for a reference). The renderer's parameters with them, for the
/// truth: a frame's eyes are `rendered_eye_state` at its `time`.
struct RenderedRun {
  RenderedEyeParams p;
  std::array<std::vector<Stored>, kEyeCount> frames;
};
RenderedRun rendered_run(double kappa, double torsion, int iris_seed, std::size_t stored) {
  IrisFrames::add();
  (void)IrisFrames::take();
  IrisFrames::measure(nullptr);
  IrisFrames::every(5);
  RenderedRun out;
  {
    Tracker t;
    REQUIRE(t.load_profile("Realistic synthetic eyes, one camera per eye").empty());
    auto& set = t.settings();
    REQUIRE(set.set("source.rendered.kappa", kappa).empty());
    REQUIRE(set.set("source.rendered.torsion", torsion).empty());
    REQUIRE(set.set("source.rendered.iris_seed", static_cast<std::int64_t>(iris_seed)).empty());
    t.commands().invoke("calibration.set", {{"steps", Json::array({"gaze.eye_model"})}});
    t.commands().invoke("pipeline.set", {{"eye", {"pupil.centroid.approx", "glints.blob", "pupil.centroid", "test.iris_frames"}}});
    t.commands().invoke("tracking.start", {{"pacing", "as_fast_as_possible"}});
    const double until = now() + 600;
    while (now() < until) {
      const auto n = IrisFrames::stored();
      if (n[0] >= stored && n[1] >= stored) break;
      sleep_until(now() + 0.05);
    }
    t.commands().invoke("tracking.stop");
    const auto* source = dynamic_cast<RenderedEyeSource*>(t.source());
    REQUIRE(source);
    out.p = source->params();
  }
  out.frames = IrisFrames::take();
  IrisFrames::every(10);
  for (auto& eye : out.frames) {
    if (eye.size() > stored) eye.resize(stored);
  }
  return out;
}

TEST_CASE("the eye model fitted by the iris on the rendered eyes, against the truth", "[.iris-fit]") {
  // The left eye of rendered_run (kappa 7.5° nasal, the fit given the typical 5°), the globe fitted
  // from what a setup knows, against where it truly is and how big. Measured 2026-11-21 on frames made
  // for it, the pupil and the glints the truth's and the reference a frame made straight ahead: from
  // a start 20 and 15 px off the truth, within (−2.1, −3.2) px (0.15 mm) and 3 % through the cornea;
  // read straight, without it, (−3.8, −9.9) px; from the median pupil and the rig's pixel size,
  // within (−1.3, −1.7) px and 0.4 %.
  const RenderedRun run = rendered_run(7.5, 2.0, 1, 160);
  const RenderedEyeParams& p = run.p;
  const Eye eye = Eye::Left;
  const int camera = index(eye);
  const EyeView view = eye_view(rendered_camera_rig(p, camera), index(eye));
  REQUIRE(view.rig_camera.lens.known);
  const Camera& cam = view.rig_camera;
  const RenderedEyeTruth straight_ahead = rendered_eye_truth(p, camera, eye, rendered_eye_looking(eye, 0, 0, 0, p));  // where the globe shows
  const std::vector<Stored>& frames = run.frames[static_cast<std::size_t>(camera)];
  REQUIRE(frames.size() > 100);
  // The globe as a hand places it with the rig's lens: its center on the camera's ray through where
  // it shows, as far as its pixel size at the pupil says (the Globe's size). The truth: where it
  // shows, and the pixel size for its true depth.
  Eye3D base;
  base.camera = cam;
  base.kappa_h = typical_kappa_h_deg(camera);  // what a setup assumes, not the truth
  auto with_globe = [&](const Globe& g) {
    Eye3D e = base;
    const Vec3 ray = cam.frame_from_camera.turn(cam.lens.ray(g.cx, g.cy));
    e.rest_center = cam.position() + (g.f * cam.lens.f / dot(ray, cam.forward()) + e.shape.pupil_distance_mm) * ray;
    return e;
  };
  const Vec3 true_ray = cam.frame_from_camera.turn(cam.lens.ray(straight_ahead.center_x, straight_ahead.center_y));
  const double true_distance = dot(view.place - cam.position(), cam.forward()) / dot(true_ray, cam.forward());
  const Globe truth{straight_ahead.center_x, straight_ahead.center_y,
                    (true_distance - base.shape.pupil_distance_mm) * dot(true_ray, cam.forward()) / cam.lens.f};
  // From what a setup knows, not the truth: the globe behind the median pupil, the rig's pixel size.
  std::vector<double> px, py;
  for (const Stored& st : frames) px.push_back(st.pupil.x), py.push_back(st.pupil.y);
  std::sort(px.begin(), px.end());
  std::sort(py.begin(), py.end());
  const Globe start{px[px.size() / 2], py[py.size() / 2], view.mm_per_px};
  const std::size_t ref = iris_reference_frame(frames);
  REQUIRE(ref < frames.size());
  auto score = [&](const Globe& g) { return iris_mean_correlation(frames, ref, with_globe(g)); };
  const Globe fitted = fit_globe(start, score, 45, 4);
  auto describe = [&](const Globe& g) {
    char b[160];
    std::snprintf(b, sizeof b, "off by (%+.1f, %+.1f) px, size %+.1f %%", g.cx - truth.cx, g.cy - truth.cy, 100 * (g.f / truth.f - 1));
    return std::string(b);
  };
  WARN(frames.size() << " rendered frames, the left eye (the reference frame " << frames[ref].frame << ", its pupil's roundness "
                     << frames[ref].roundness << "): the start " << describe(start) << ", mean correlation " << score(start)
                     << "; the truth " << score(truth) << "; fitted " << describe(fitted) << ", " << score(fitted));
  const double mm = truth.f;  // mm per px at the pupil
  CHECK(std::hypot(fitted.cx - truth.cx, fitted.cy - truth.cy) * mm < 0.3);
  CHECK(std::abs(fitted.f / truth.f - 1) < 0.06);
}

/// Two rendered eyes through the app's steps (rendered_run): both rolled together up to ±10°
/// (cycloversion, as a head roll gives), kappa `kappa`; the cameras as rendered, each eye's place,
/// and each stored frame's true torsion (the eye's from Listing's law). The eyes look the same way
/// (far away). Until 2026-11-21 the frames were made for the test, fixating points 40 to 100 cm away
/// within ±15° × ±12°, the first far straight ahead and not rolled (the reference), and the pupils
/// and glints were the truth's.
struct TwoEyes {
  RenderedEyeParams p;
  std::array<Camera, 2> cam;
  std::array<Vec3, 2> place;
  std::array<std::vector<Stored>, 2> frames;
  std::array<std::vector<double>, 2> true_torsion;
};
TwoEyes two_rendered_eyes(double kappa, int iris_seed = 1) {
  RenderedRun run = rendered_run(kappa, 10.0, iris_seed, 160);
  TwoEyes out;
  out.p = run.p;
  out.frames = std::move(run.frames);
  for (const Eye eye : kEyes) {
    const auto e = static_cast<std::size_t>(index(eye));
    const EyeView view = eye_view(rendered_camera_rig(out.p, index(eye)), index(eye));
    REQUIRE(view.rig_camera.lens.known);
    out.cam[e] = view.rig_camera;
    out.place[e] = rendered_subject_eye(out.p, eye);
    for (const Stored& f : out.frames[e]) {
      const RenderedEyeTruth t = rendered_eye_truth(out.p, index(eye), eye, rendered_eye_state(eye, f.time, out.p));
      out.true_torsion[e].push_back(listing_torsion(t.orientation));
    }
  }
  return out;
}

TEST_CASE("the eye model fitted jointly, both eyes rigid in 3D, on the rendered eyes against the truth", "[.iris-fit]") {
  // Two rendered eyes (two_rendered_eyes), kappa 7.5° nasal (away from the 5° prior), none
  // vertical. The fit is given the rig wrong: the left
  // camera turned 2° in roll, 1.5° in pitch and 1° in yaw, the right −1° in roll and 0.5° in yaw.
  // Each globe by its iris from the median pupil at the rig's distance, then the joint fit.
  const TwoEyes two = two_rendered_eyes(7.5);
  const RenderedEyeParams& p = two.p;
  const auto& cam = two.cam;
  const auto& place = two.place;
  const auto& frames = two.frames;
  const auto& true_torsion = two.true_torsion;
  const std::array<Vec3, 2> rig_error{Vec3{.x = 2.0, .y = 1.5, .z = 1.0}, Vec3{.x = -1.0, .y = 0.0, .z = 0.5}};
  REQUIRE(frames[0].size() > 100);
  const auto refs = iris_reference_frames(frames);
  JointInput in;
  std::string truth_report;
  for (std::size_t e = 0; e < 2; ++e) {
    in.frames[e] = &frames[e];
    in.rig_rotation[e] = quaternion_product(turn_by(rig_error[e]), cam[e].frame_from_camera.rotation);
    in.lens[e] = cam[e].lens;
    in.rig_z[e] = dot(place[e] - cam[e].position(), cam[e].forward());
    in.ipd = p.ipd;
    auto eye_of = [&](const EyeInCamera& g) { return eye_at(place[e], in.rig_rotation[e], in.lens[e], g, typical_kappa_h_deg(static_cast<int>(e)), 0.0, kTypicalIrisMm); };
    double u = 0, v = 0;
    REQUIRE(cam[e].project(place[e], u, v));
    const EyeInCamera truth{u, v, in.rig_z[e]};
    // From what a setup knows, not the truth: the globe behind the median pupil, at the rig's distance.
    std::vector<double> px, py;
    for (const Stored& st : frames[e]) px.push_back(st.pupil.x), py.push_back(st.pupil.y);
    std::sort(px.begin(), px.end());
    std::sort(py.begin(), py.end());
    REQUIRE(refs[e] < frames[e].size());
    in.iris[e] = iris_fit(frames[e], refs[e], eye_of, {px[px.size() / 2], py[py.size() / 2], in.rig_z[e]}, 45);
    in.torsion[e] = torsions(frames[e], in.iris[e].ref, eye_of(in.iris[e].at));
    // Torsion is measured from the reference's: against the truth's change since that frame.
    std::vector<double> err;
    for (std::size_t i = 0; i < frames[e].size(); ++i) {
      if (std::isfinite(in.torsion[e][i])) err.push_back(std::abs(in.torsion[e][i] - (true_torsion[e][i] - true_torsion[e][refs[e]])));
    }
    std::sort(err.begin(), err.end());
    char b[300];
    std::snprintf(b, sizeof b, "  %s globe by the iris: off by (%+.2f, %+.2f) px and %+.2f mm deep (± %.2f, %.2f, %.2f by its sandwich); torsion measured on %zu of %zu frames, median error %.3f°\n",
                  e == 0 ? "left" : "right", in.iris[e].at.u - truth.u, in.iris[e].at.v - truth.v, in.iris[e].at.z - truth.z, std::sqrt(in.iris[e].cov[0][0]),
                  std::sqrt(in.iris[e].cov[1][1]), std::sqrt(in.iris[e].cov[2][2]), err.size(), frames[e].size(), err.empty() ? kNaN : err[err.size() / 2]);
    truth_report += b;
  }
  const JointFit fit = joint_fit(in, {typical_kappa_h_deg(0), 0.0, typical_kappa_h_deg(1), 0.0});
  in.free_globes = true;
  in.globe_floor = {3.0, 3.0, 3.0};
  in.free_relative_yaw = true;
  in.free_kappa_v_difference = true;
  const JointFit loose = joint_fit(in, {typical_kappa_h_deg(0), 0.0, typical_kappa_h_deg(1), 0.0});
  WARN("two rendered eyes, " << frames[0].size() << " frames (the reference frame " << frames[0][refs[0]].frame << ", torsion there "
       << true_torsion[0][refs[0]] << "° and " << true_torsion[1][refs[1]] << "°):\n" << truth_report
       << "the truth: nasal kappa 7.5, kappa v difference 0; the cameras' relative turn (the rig's errors undone, left minus right) roll −3, pitch −1.5, yaw −0.5; "
          "shared (held at 0) roll −0.5, pitch −0.75, yaw −0.75\n"
       << "the joint fit (the globes the iris's; free: the nasal kappa, the cameras' relative roll and pitch):\n" << fit.report
       << "the same with the globes free (the sandwich widened by 3 px, 3 px, 3 mm), the relative yaw and the kappa v difference:\n" << loose.report);
  CHECK(fit.disparity_sd < 0.5);
}

TEST_CASE("the eye model fitted jointly, both eyes rigid in 3D, on the demo videos", "[.iris-fit]") {
  // Each camera as the Demo video's rig has it (50 mm in front of its eye, through a mirror: a guess
  // for these goggles, whose cameras are above with mirrors), its focal length the rig's; the lens's
  // center unknown, taken at the image's center (an assumption: a turn of the camera absorbs it).
  // Each globe by its iris from its median pupil at the rig's distance, then the joint fit.
  // OI_IRIS_FIT_OUT=prefix writes every frame of the recording through each, prefix_iris.tsv (each
  // globe by its iris, kappa typical, the cameras the rig's) and prefix_joint.tsv.
  const auto files = find_sample_videos();
  if (!video_files_supported() || files.size() != 2) SKIP("needs OpenCV and the sample videos");
  const auto frames = demo_frames(files);
  const auto refs = iris_reference_frames(frames);
  Tracker t;
  (void)t.load_profile("Demo video");
  const auto settings = t.settings().snapshot();
  JointInput in;
  std::array<Vec3, 2> place;
  std::array<Eye3D, 2> by_iris;
  std::string report;
  for (std::size_t e = 0; e < 2; ++e) {
    const CameraRig rig = camera_rig(*settings, static_cast<int>(e));
    const EyeView view = eye_view(rig, static_cast<int>(e));
    Camera cam = view.rig_camera;
    REQUIRE(cam.lens.f > 0);
    const Stored& any = frames[e].front();
    cam.lens.cx = (any.view.width - 1) / 2.0 + any.view.x0;
    cam.lens.cy = (any.view.height - 1) / 2.0 + any.view.y0;
    cam.lens.known = true;
    place[e] = view.place;
    in.frames[e] = &frames[e];
    in.rig_rotation[e] = cam.frame_from_camera.rotation;
    in.lens[e] = cam.lens;
    in.rig_z[e] = dot(view.place - cam.position(), cam.forward());
    in.ipd = 2 * std::abs(view.place.y);
    auto eye_of = [&](const EyeInCamera& g) { return eye_at(place[e], in.rig_rotation[e], in.lens[e], g, typical_kappa_h_deg(static_cast<int>(e)), 0.0, kTypicalIrisMm); };
    std::vector<double> x, y;
    for (const Stored& s : frames[e]) x.push_back(s.pupil.x), y.push_back(s.pupil.y);
    std::sort(x.begin(), x.end());
    std::sort(y.begin(), y.end());
    in.iris[e] = iris_fit(frames[e], refs[e], eye_of, {x[x.size() / 2], y[y.size() / 2], in.rig_z[e]}, 45);
    by_iris[e] = eye_at({0.0, e == 0 ? in.ipd / 2 : -in.ipd / 2, 0.0}, in.rig_rotation[e], in.lens[e], in.iris[e].at, typical_kappa_h_deg(static_cast<int>(e)), 0.0, kTypicalIrisMm);
    in.torsion[e] = torsions(frames[e], in.iris[e].ref, by_iris[e]);
    const auto measured = std::count_if(in.torsion[e].begin(), in.torsion[e].end(), [](double v) { return std::isfinite(v); });
    char b[320];
    std::snprintf(b, sizeof b, "  %s globe by the iris: at (%.1f, %.1f) px, %.1f mm in front of the camera (the rig: %.1f), ± (%.2f, %.2f, %.2f) by its sandwich%s; mean correlation %.3f; torsion on %td of %zu frames\n",
                  e == 0 ? "left" : "right", in.iris[e].at.u, in.iris[e].at.v, in.iris[e].at.z, in.rig_z[e], std::sqrt(in.iris[e].cov[0][0]),
                  std::sqrt(in.iris[e].cov[1][1]), std::sqrt(in.iris[e].cov[2][2]), in.iris[e].known ? "" : " (at the depth's bound)", in.iris[e].score,
                  measured, frames[e].size());
    report += b;
  }
  const JointFit fit = joint_fit(in, {typical_kappa_h_deg(0), 0.0, typical_kappa_h_deg(1), 0.0});
  const Metrics before = torsion_with(files, frames, by_iris, refs, "iris");
  const Metrics after = torsion_with(files, frames, fit.eye, refs, "joint");
  WARN("the demo videos, " << frames[0].size() << " frames stored an eye:\n" << report
       << "the joint fit (the globes the iris's; free: the nasal kappa, the cameras' relative roll and pitch):\n" << fit.report
       << "torsion over the recording (frames from 250): mean correlation, both eyes measured, left minus right (robust SD):\n"
       << "  each globe by its iris, kappa typical, the rig's cameras: " << before.mean_quality << ", " << 100 * before.both << " %, " << before.sd << "°\n"
       << "  the joint fit:                                           " << after.mean_quality << ", " << 100 * after.both << " %, " << after.sd << "°");
  CHECK(std::isfinite(fit.disparity_sd));
}

TEST_CASE("the distortion around the iris on the demo videos, against references from different frames", "[.iris-fit]") {
  // A diagnostic (PLUGINS-SPEC 8.5.1's open question): the left eye's distortion once around is
  // steady (about 0.6°; 0.75° through the eye models fitted on the earlier rings), the right eye's
  // isn't. Once around is the rings' center off from where it
  // was in the reference, relative to the iris. If the reference frame's own pupil center is off,
  // every frame shows the same once-around term against it and another reference changes it; a
  // pupil off the iris's center alike in every frame doesn't show at all (the reference has it too).
  // Each eye through the Demo video's eye models; references: the stored frames of the steady look
  // (190 to 240, every tenth) and eight spread over the recording; for each, the median of the terms over every
  // tenth frame from 250.
  const auto files = find_sample_videos();
  if (!video_files_supported() || files.size() != 2) SKIP("needs OpenCV and the sample videos");
  const auto frames = demo_frames(files);
  Tracker t;
  (void)t.load_profile("Demo video");
  const Json models = t.models().get("oi/model/eye")->values;
  std::ostringstream report;
  report << std::fixed << std::setprecision(2);
  for (std::size_t e = 0; e < kEyeCount; ++e) {
    const char* key = e == 0 ? "left" : "right";
    Eye3D eye;
    REQUIRE(eye_3d_from_model(models[key], eye));
    const auto& mine = frames[e];
    std::vector<std::size_t> refs;
    for (std::size_t i = 0; i < mine.size(); ++i) {
      if (mine[i].frame >= 190 && mine[i].frame <= 240 && mine[i].frame % 5 == 0) refs.push_back(i);
    }
    for (int k = 1; k <= 8; ++k) refs.push_back(mine.size() * static_cast<std::size_t>(k) / 9);
    IrisPattern iris;
    iris.resize(8, 360);
    std::vector<float> ref(iris.size(), kNaN), p(iris.size(), kNaN);
    report << key << " eye: reference frame: once around (cos, sin) | its size, 25-75 % | twice around's size | torsion | frames\n";
    for (const std::size_t r : refs) {
      const Stored& rs = mine[r];
      if (!iris.read(eye, rs.view, rs.pupil, rs.pupil_r, rs.masks, ref.data())) continue;
      std::vector<double> c1, s1, m1, m2, tau;
      for (const Stored& s : mine) {
        if (s.frame < 250 || s.frame % 10 != 0 || !iris.read(eye, s.view, s.pupil, s.pupil_r, s.masks, p.data())) continue;
        double shift = 0, peak = 0;
        const int valid = iris.correlate(p.data(), ref.data(), 25, 1.0, shift, peak);
        const auto& d = iris.distortion();
        if (!(valid >= 0.3 * 8 * 360 && peak >= 0.3 && std::isfinite(d[0]))) continue;
        c1.push_back(d[0]), s1.push_back(d[1]), m1.push_back(std::hypot(d[0], d[1])), m2.push_back(std::hypot(d[2], d[3]));
        tau.push_back(shift);
      }
      if (c1.size() < 20) continue;
      auto q = [](std::vector<double> v, double f) {
        std::sort(v.begin(), v.end());
        return v[static_cast<std::size_t>(f * static_cast<double>(v.size() - 1))];
      };
      report << "  " << rs.frame << ": (" << q(c1, 0.5) << ", " << q(s1, 0.5) << ") | " << q(m1, 0.5) << ", " << q(m1, 0.25) << "-"
             << q(m1, 0.75) << " | " << q(m2, 0.5) << " | " << q(tau, 0.5) << " | " << c1.size() << "\n";
    }
  }
  WARN(report.str());
}

TEST_CASE("the eye model fitted by the iris on the rendered eyes: what moves the globe off", "[.iris-fit]") {
  // A diagnostic for the joint fit's stage one: on two_rendered_eyes (kappa 7.5° nasal), each
  // globe by its iris from the median pupil at the rig's distance, as the joint fit does, with what
  // the fit assumes wrong taken away one at a time: kappa the typical 5° or the truth's 7.5°, the
  // cameras turned in the head as the rig wrongly says (the joint test's errors) or as they are. And
  // the mean correlation at the fit and at the truth, through the same eye: the fit's higher than the
  // truth's means the loss itself is biased (the model differs from the eyes drawn), the truth's
  // higher means the search stopped short. Then the irises swapped (the left eye drawn with the
  // right's, iris_seed 1001), kappa and the cameras true: whether what's left follows the iris.
  const std::array<Vec3, 2> rig_error{Vec3{.x = 2.0, .y = 1.5, .z = 1.0}, Vec3{.x = -1.0, .y = 0.0, .z = 0.5}};
  std::ostringstream report;
  report << std::fixed << std::setprecision(2);
  for (const int seed : {1, 1001}) {
    const TwoEyes two = two_rendered_eyes(7.5, seed);
    const auto refs = iris_reference_frames(two.frames);
    report << "iris_seed " << seed << " (the left eye's iris; the right's is " << seed + 1000 << "):\n";
    for (std::size_t e = 0; e < 2; ++e) {
      const auto& frames = two.frames[e];
      REQUIRE(frames.size() > 100);
      const Camera& cam = two.cam[e];
      const double rig_z = dot(two.place[e] - cam.position(), cam.forward());
      double u = 0, v = 0;
      REQUIRE(cam.project(two.place[e], u, v));
      const EyeInCamera truth{u, v, rig_z};
      std::vector<double> px, py;
      for (const Stored& st : frames) px.push_back(st.pupil.x), py.push_back(st.pupil.y);
      std::sort(px.begin(), px.end());
      std::sort(py.begin(), py.end());
      const EyeInCamera start{px[px.size() / 2], py[py.size() / 2], rig_z};
      report << (e == 0 ? "left" : "right") << " eye (the start " << start.u - truth.u << ", " << start.v - truth.v
             << " px off): kappa, cameras: off by (u, v) px, z mm | mean correlation at the fit, at the truth\n";
      for (const bool true_kappa : {false, true}) {
        for (const bool true_rig : {false, true}) {
          if (seed != 1 && !(true_kappa && true_rig)) continue;
          const Quaternion rotation = true_rig ? cam.frame_from_camera.rotation
                                               : quaternion_product(turn_by(rig_error[e]), cam.frame_from_camera.rotation);
          const double kappa = true_kappa ? (e == 0 ? 7.5 : -7.5) : typical_kappa_h_deg(static_cast<int>(e));
          auto eye_of = [&](const EyeInCamera& g) { return eye_at(two.place[e], rotation, cam.lens, g, kappa, 0.0, kTypicalIrisMm); };
          const IrisFit fit = iris_fit(frames, refs[e], eye_of, start, 45);
          report << "  " << (true_kappa ? "7.5" : "5.0") << ", " << (true_rig ? "as they are" : "the rig's errors") << ": ("
                 << fit.at.u - truth.u << ", " << fit.at.v - truth.v << "), " << fit.at.z - truth.z << " | " << std::setprecision(4)
                 << iris_mean_correlation(frames, fit.ref, eye_of(fit.at)) << ", " << iris_mean_correlation(frames, fit.ref, eye_of(truth)) << std::setprecision(2)
                 << "\n";
        }
      }
    }
  }
  WARN(report.str());
}

// ---- From eye movements, the procedure (PLUGINS-SPEC 8.8.4) ----

namespace {

bool wait_for(const std::function<bool()>& done, double seconds) {
  const double until = now() + seconds;
  while (!done() && now() < until) sleep_until(now() + 0.02);
  return done();
}

/// Where the eye model's globe shows in its camera's image (px).
bool globe_seen(const Json& eye_values, double& x, double& y) {
  Eye3D e;
  return eye_3d_from_model(eye_values, e) && e.camera.project(e.rest_center, x, y);
}

/// The demo videos playing as two live cameras, nothing calibrated, From eye movements started.
void start_movements_on_demo(Tracker& t) {
  (void)t.load_profile("Demo video");
  t.commands().invoke("models.reset", Json::object());
  t.commands().invoke("calibration.set", {{"steps", Json::array({"gaze.eye_model"})}});
  t.start(Pacing::RealTime);
  REQUIRE(wait_for([&] { return t.stats().live_processed > 10; }, 30));
  const Json list = t.commands().invoke("calibration.list");
  INFO(list.dump());
  bool listed = false;
  for (const auto& c : list["calibrations"]) {
    for (const auto& p : c["procedures"]) listed = listed || (p.value("id", "") == "movements" && p.value("refines", false));
  }
  REQUIRE(listed);
  t.commands().invoke("calibration.start", {{"component", "gaze.eye_model"}, {"procedure", "movements"}});
}

}  // namespace

TEST_CASE("From eye movements on the demo videos: it refines as the frames come, and Use it now makes the eye model by the iris") {
  const auto files = find_sample_videos();
  if (!video_files_supported() || files.size() != 2) SKIP("needs OpenCV and the sample videos");
  Tracker t;
  start_movements_on_demo(t);
  const Json status = t.calibration_status();
  INFO(status.dump());
  CHECK(status["active"] == true);
  CHECK(status["refines"] == true);
  // After its first seconds it fits: the reference moment chosen, each eye drawn on the latest frame.
  REQUIRE(wait_for([&] { return t.refining().value("phase", "") == "fitting"; }, 90));
  const Json r = t.refining();
  CHECK(r["frame"]["images"].size() == 2);
  for (const char* eye : {"left", "right"}) {
    INFO(eye);
    REQUIRE(r["eyes"].contains(eye));
    CHECK(r["eyes"][eye].contains("eye"));
    CHECK(!r["eyes"][eye]["scores"].empty());
  }
  t.commands().invoke("calibration.finish");
  REQUIRE(wait_for([&] { return t.calibration_status()["active"] == false; }, 60));
  const Json result = t.calibration_status()["result"];
  INFO(result.dump());
  REQUIRE(result["ok"] == true);
  CHECK(result["message"].get<std::string>().rfind("placed by the iris", 0) == 0);
  const auto m = t.models().get("oi/model/eye");
  REQUIRE(m);
  CHECK(m->source == "by the iris");
  CHECK(m->values["left"]["placed_by"] == "iris");
  CHECK(m->values["right"]["placed_by"] == "iris");
  t.stop();
}

TEST_CASE("From eye movements: stopped, nothing is fitted") {
  const auto files = find_sample_videos();
  if (!video_files_supported() || files.size() != 2) SKIP("needs OpenCV and the sample videos");
  Tracker t;
  start_movements_on_demo(t);
  REQUIRE(t.calibration_status()["active"] == true);
  sleep_until(now() + 0.5);
  t.commands().invoke("calibration.stop");
  const Json status = t.calibration_status();
  INFO(status.dump());
  CHECK(status["active"] == false);
  CHECK(status["result"]["message"] == "stopped");
  CHECK(!t.models().get("oi/model/eye"));
  CHECK_THROWS(t.refining());
  t.stop();
}

TEST_CASE("From eye movements on the rendered eyes, run to its end, against the truth", "[.iris-fit]") {
  // The realistic rendered eyes as a live camera on each eye, moving as the renderer moves them,
  // kappa 7.5° nasal; the procedure run until it says it's done; each globe against where it truly is.
  Tracker t;
  REQUIRE(t.load_profile("Realistic synthetic eyes, one camera per eye").empty());
  auto& set = t.settings();
  REQUIRE(set.set("source.rendered.kappa", 7.5).empty());
  t.commands().invoke("calibration.set", {{"steps", Json::array({"gaze.eye_model"})}});
  t.commands().invoke("pipeline.set", {{"eye", {"pupil.centroid.approx", "glints.blob", "pupil.centroid"}}});
  t.start(Pacing::RealTime);
  REQUIRE(wait_for([&] { return t.stats().live_processed > 10; }, 60));
  const double started = now();
  t.commands().invoke("calibration.start", {{"component", "gaze.eye_model"}, {"procedure", "movements"}});
  REQUIRE(wait_for([&] { return t.calibration_status()["active"] == false; }, 900));
  const Json result = t.calibration_status()["result"];
  INFO(result.dump());
  REQUIRE(result["ok"] == true);
  const auto* source = dynamic_cast<RenderedEyeSource*>(t.source());
  REQUIRE(source);
  const RenderedEyeParams p = source->params();
  const auto m = t.models().get("oi/model/eye");
  REQUIRE(m);
  std::ostringstream report;
  report << std::fixed << std::setprecision(2) << "From eye movements on the rendered eyes, " << now() - started << " s: "
         << result["message"].get<std::string>() << "\n";
  for (const Eye eye : kEyes) {
    const RenderedEyeTruth truth = rendered_eye_truth(p, index(eye), eye, rendered_eye_looking(eye, 0, 0, 0, p));
    double x = 0, y = 0;
    REQUIRE(globe_seen(m->values[to_string(eye)], x, y));
    report << "  " << to_string(eye) << " globe off by (" << x - truth.center_x << ", " << y - truth.center_y << ") px\n";
    CHECK(std::hypot(x - truth.center_x, y - truth.center_y) < 15);
  }
  WARN(report.str());
  t.stop();
}

TEST_CASE("From eye movements on the demo videos, run to its end", "[.iris-fit]") {
  const auto files = find_sample_videos();
  if (!video_files_supported() || files.size() != 2) SKIP("needs OpenCV and the sample videos");
  Tracker t;
  const double started = now();
  start_movements_on_demo(t);
  REQUIRE(wait_for([&] { return t.calibration_status()["active"] == false; }, 900));
  const Json result = t.calibration_status()["result"];
  INFO(result.dump());
  REQUIRE(result["ok"] == true);
  const auto m = t.models().get("oi/model/eye");
  REQUIRE(m);
  WARN("From eye movements on the demo videos, " << now() - started << " s: " << result["message"].get<std::string>()
                                                 << "\n  quality: " << m->quality.dump());
  t.stop();
}
