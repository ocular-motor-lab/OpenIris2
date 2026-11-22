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
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "openiris/calibration_file.hpp"
#include "openiris/clock.hpp"
#include "openiris/eye_model.hpp"
#include "openiris/frame.hpp"
#include "openiris/iris_pattern.hpp"
#include "openiris/rendered_eye.hpp"
#include "openiris/rig.hpp"
#include "openiris/tracker.hpp"
#include "openiris/video_source.hpp"

using namespace oi;

namespace {

/// One eye's frame, as stored: its image (the view's region), the pupil and the glints.
struct Stored {
  std::uint64_t frame = 0;
  std::vector<std::uint8_t> pixels;
  GrayView view;
  Point pupil;
  double pupil_r = kNaN;
  std::vector<IrisMask> masks;
};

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
  double h = kNaN, v = kNaN;  // the line of sight (Fick, deg), from the pupil seen through the cornea
  Vec3 axis{kNaN, kNaN, kNaN};  // the pupil's axis (unit), for lines of sight with other kappas
};

/// The test's step: stores every tenth frame of each eye and every frame of the steady look (190 to
/// 240); or, while measuring, torsion on every frame.
class IrisFrames : public Stage {
 public:
  [[nodiscard]] std::string name() const override { return "test.iris_frames"; }
  void declare(Declarations& d) override {
    d.describe("Iris frames (test)", "Stores eye images", "For tests.", "Eye images, pupils and glints; or torsion.");
    (void)d.require<out::Image>("The eye's image.");
    pupil_ = d.require<out::PupilCenter>("The pupil.");
    size_ = d.can_use<out::PupilSize>("The pupil's size.");
    glints_ = d.can_use<out::Glints>("The glints, left out.");
  }
  void process(ViewContext& v) override {
    const std::uint64_t n = v.info.frame_number;
    const auto p = v.get(pupil_);
    if (!p.good() || !v.image.frame) return;
    double pupil_r = kNaN;
    if (const auto ps = v.get(size_); ps.good() && ps->diameter > 0) pupil_r = ps->diameter / 2;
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
    if (measure_) {
      Row row{.frame = n, .eye = e};
      if (pattern_.size() != 8 * 360) iris_.resize(8, 360), pattern_.assign(8 * 360, kNaN);
      const Eye3D& eye = measure_->eye[static_cast<std::size_t>(e)];
      if (Vec3 axis; eye_pupil_axis_through_cornea(eye, p->center.x, p->center.y, axis)) {
        row.axis = axis;
        const Vec3 line = line_of_sight(axis, eye.kappa_h, eye.kappa_v, 0.0);
        row.h = std::atan2(-line.y, line.x) * kDegPerRad;
        row.v = std::asin(std::clamp(line.z, -1.0, 1.0)) * kDegPerRad;
      }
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
        }
      }
      rows_.push_back(row);
      return;
    }
    if (n % 10 != 0 && !(n >= 190 && n <= 240)) return;
    Stored s{.frame = n, .pixels = {}, .view = f, .pupil = p->center, .pupil_r = pupil_r, .masks = std::move(masks)};
    s.pixels.assign(f.data, f.data + static_cast<std::ptrdiff_t>(f.stride) * f.height);
    store_[static_cast<std::size_t>(e)].push_back(std::move(s));
  }
  static std::array<std::vector<Stored>, kEyeCount> take() {
    std::lock_guard lock(mutex_);
    auto out = std::move(store_);
    store_ = {};
    for (auto& eye : out) {
      for (auto& s : eye) s.view.data = s.pixels.data();
    }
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
  static void add() {
    if (!StageRegistry::instance().create("test.iris_frames")) {
      StageRegistry::instance().add({"test.iris_frames", "", [] { return std::make_unique<IrisFrames>(); }});
    }
  }

 private:
  In<out::PupilCenter> pupil_;
  In<out::PupilSize> size_;
  In<out::Glints> glints_;
  IrisPattern iris_;
  std::vector<float> pattern_;
  static inline std::mutex mutex_;
  static inline std::array<std::vector<Stored>, kEyeCount> store_;
  static inline const Measure* measure_ = nullptr;
  static inline std::vector<Row> rows_;
};

/// The steady look's best frame read through `eye` (the most iris seen): the reference.
std::vector<float> reference_of(const std::vector<Stored>& frames, const Eye3D& eye) {
  IrisPattern iris;
  iris.resize(8, 360);
  std::vector<float> p(iris.size(), kNaN), best;
  double best_seen = 0;
  for (const Stored& s : frames) {
    if (s.frame < 190 || s.frame > 240 || !iris.read(eye, s.view, s.pupil, s.pupil_r, s.masks, p.data())) continue;
    const double seen = static_cast<double>(std::count_if(p.begin(), p.end(), [](float x) { return std::isfinite(x); })) / p.size();
    if (seen > best_seen) best_seen = seen, best = p;
  }
  return best;
}

/// The loss: the iris read through the eye on every frame stored, against the reference; the mean
/// peak correlation (a frame not read counts 0).
double mean_correlation(const std::vector<Stored>& frames, const Eye3D& eye) {
  const std::vector<float> reference = reference_of(frames, eye);
  if (reference.empty()) return 0;
  IrisPattern iris;
  iris.resize(8, 360);
  std::vector<float> p(iris.size(), kNaN);
  double sum = 0;
  for (const Stored& s : frames) {
    if (!iris.read(eye, s.view, s.pupil, s.pupil_r, s.masks, p.data())) continue;
    double shift = 0, peak = 0;
    (void)iris.correlate(p.data(), reference.data(), 25, 1.0, shift, peak);
    if (std::isfinite(peak) && peak > 0) sum += peak;
  }
  return sum / static_cast<double>(frames.size());
}

/// The globe as the fit moves it: where it shows (x, y, px) and its size (a positive number; how it
/// makes the eye is the caller's).
struct Globe {
  double cx = 0, cy = 0, f = 0;
};

/// Nelder–Mead on the globe (where it shows, px; its size as a log), maximizing `score`.
Globe nelder_mead(const Globe& start, const std::function<double(const Globe&)>& score, double step_px, double step_f, int evals) {
  using P = std::array<double, 3>;
  auto globe = [&](const P& p) { return Globe{p[0], p[1], start.f * std::exp(p[2])}; };
  std::array<P, 4> s{P{start.cx, start.cy, 0}, P{start.cx + step_px, start.cy, 0}, P{start.cx, start.cy + step_px, 0},
                     P{start.cx, start.cy, step_f}};
  std::array<double, 4> v{};
  for (std::size_t i = 0; i < 4; ++i) v[i] = -score(globe(s[i]));
  int used = 4;
  while (used < evals) {
    std::array<std::size_t, 4> o{0, 1, 2, 3};
    std::sort(o.begin(), o.end(), [&](std::size_t a, std::size_t b) { return v[a] < v[b]; });
    const P worst = s[o[3]];
    P c{};
    for (std::size_t k = 0; k < 3; ++k) {
      for (std::size_t j = 0; j < 3; ++j) c[j] += s[o[k]][j] / 3;
    }
    auto along = [&](double t) {
      P p{};
      for (std::size_t j = 0; j < 3; ++j) p[j] = c[j] + t * (worst[j] - c[j]);
      return p;
    };
    const P r = along(-1);
    const double vr = -score(globe(r));
    ++used;
    if (vr < v[o[0]]) {
      const P e = along(-2);
      const double ve = -score(globe(e));
      ++used;
      s[o[3]] = ve < vr ? e : r;
      v[o[3]] = std::min(ve, vr);
    } else if (vr < v[o[2]]) {
      s[o[3]] = r;
      v[o[3]] = vr;
    } else {
      const P k = along(0.5);
      const double vk = -score(globe(k));
      ++used;
      if (vk < v[o[3]]) {
        s[o[3]] = k;
        v[o[3]] = vk;
      } else {  // shrink toward the best
        for (std::size_t i = 1; i < 4; ++i) {
          for (std::size_t j = 0; j < 3; ++j) s[o[i]][j] = 0.5 * (s[o[i]][j] + s[o[0]][j]);
          v[o[i]] = -score(globe(s[o[i]]));
          ++used;
        }
      }
    }
  }
  return globe(s[static_cast<std::size_t>(std::min_element(v.begin(), v.end()) - v.begin())]);
}

/// The fit: a coarse look around the start first (the correlation falls off within some 20 to 30
/// px), then Nelder–Mead from the best.
Globe fit_globe(const Globe& start, const std::function<double(const Globe&)>& score, double reach_px, double step_px) {
  Globe best = start;
  double best_score = score(start);
  for (double dx = -reach_px; dx <= reach_px; dx += 15) {
    for (double dy = -reach_px; dy <= reach_px; dy += 15) {
      for (double sf : {0.85, 1.0, 1.15}) {
        const Globe g{start.cx + dx, start.cy + dy, start.f * sf};
        if (const double v = score(g); v > best_score) best_score = v, best = g;
      }
    }
  }
  return nelder_mead(best, score, step_px, 0.04, 80);
}

/// The demo videos' frames, stored by the test's step.
std::array<std::vector<Stored>, kEyeCount> demo_frames(const std::vector<std::string>& files) {
  IrisFrames::add();
  (void)IrisFrames::take();
  IrisFrames::measure(nullptr);
  Tracker t;
  (void)t.load_profile("Demo video");
  t.commands().invoke("calibration.set", {{"plugins", Json::array({"gaze.eye_model"})}});
  t.commands().invoke("pipeline.set", {{"eye", {"pupil.centroid.approx", "glints.blob", "pupil.centroid", "test.iris_frames"}}});
  t.commands().invoke("playback.videos", {{"files", files}, {"loop", false}});
  t.start(Pacing::AsFastAsPossible);
  REQUIRE(t.wait_until_finished(300.0));
  t.stop();
  return IrisFrames::take();
}

/// Calibrate by hand on the demo videos (PLUGINS-SPEC 8.8.1), each eye as `placed` says; or, with
/// `placed` null, where Calibrate by hand starts it (from the first glint and the nearest light,
/// the rig's size). The calibration's result (its run's file), with what was placed and the eye
/// model's values.
Json place_by_hand(Json placed) {
  Tracker t;
  (void)t.load_profile("Demo video");
  t.commands().invoke("models.reset", Json::object());
  t.commands().invoke("calibration.set", {{"plugins", Json::array({"gaze.eye_model"})}});
  t.start(Pacing::RealTime);  // the profile's own source: the videos, looping, with their rig (0.07 mm a pixel)
  const double until = now() + 30;
  while (t.stats().live_processed < 10 && now() < until) sleep_until(now() + 0.01);
  REQUIRE(t.stats().live_processed >= 10);
  t.commands().invoke("calibration.start", {{"plugin", "gaze.eye_model"}, {"procedure", "by_hand"}});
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
  t.stop();
  return out;
}

/// The demo's rig gives no lens, so a placement's lens is its own: its center where the globe
/// shows, its focal length what makes the globe's size at the rig's depth (place_eye). The globe
/// moves as that lens does.
Eye3D with_lens(const Eye3D& base, const Globe& g) {
  Eye3D e = base;
  e.camera.lens.cx = g.cx;
  e.camera.lens.cy = g.cy;
  e.camera.lens.f = g.f;
  return e;
}

struct Fitted {
  std::array<Eye3D, kEyeCount> before;  // the eyes where Calibrate by hand starts them
  std::array<Eye3D, kEyeCount> after;   // the eyes fitted
  std::array<double, kEyeCount> score_before{}, score_after{};
  Json placed;                          // what a hand would place for the eyes fitted
};

/// Each eye's globe fitted on the demo's frames, from where Calibrate by hand starts it.
Fitted fit_demo(const std::vector<std::string>& files, const std::array<std::vector<Stored>, kEyeCount>& frames) {
  Fitted out;
  const Json start = place_by_hand(Json());
  out.placed = start["placed"];
  for (int e = 0; e < kEyeCount; ++e) {
    const char* key = e == 0 ? "left" : "right";
    const auto ei = static_cast<std::size_t>(e);
    REQUIRE(eye_3d_from_model(start["eyes"][key], out.before[ei]));
    const Eye3D& base = out.before[ei];
    const auto& mine = frames[ei];
    REQUIRE(mine.size() > 300);
    const Globe from{base.camera.lens.cx, base.camera.lens.cy, base.camera.lens.f};
    // The globe's size kept within 30 % of where it starts (a plain bound: the iris alone would let it
    // grow until the eye barely turns, a weak optimum).
    auto score = [&](const Globe& g) { return std::abs(std::log(g.f / from.f)) < std::log(1.3) ? mean_correlation(mine, with_lens(base, g)) : 0.0; };
    const Globe fitted = fit_globe(from, score, 45, 5);
    out.after[ei] = with_lens(base, fitted);
    out.score_before[ei] = score(from);
    out.score_after[ei] = score(fitted);
    // As a hand places it: where the globe shows, and the pixel size at its pupil, its depth the
    // rig's (the eye on the lens's axis).
    const double depth = dot(base.center - base.camera.position(), base.camera.forward());
    out.placed[key]["center"] = {fitted.cx, fitted.cy};
    out.placed[key]["mm_per_px"] = (depth - base.shape.pupil_distance_mm) / fitted.f;
  }
  return out;
}

struct Metrics {
  double mean_quality = kNaN, both = kNaN, sd = kNaN;
};

/// Torsion over the whole recording through these eyes, the reference the steady look's best frame
/// read through them: from frame 250, the mean correlation over the frames with a pupil (none read:
/// 0), both eyes measured, and left minus right (robust SD).
Metrics torsion_with(const std::vector<std::string>& files, const std::array<std::vector<Stored>, kEyeCount>& frames,
                     const std::array<Eye3D, kEyeCount>& eyes, const char* label) {
  Measure m{.eye = eyes, .reference = {}};
  for (std::size_t e = 0; e < kEyeCount; ++e) {
    m.reference[e] = reference_of(frames[e], eyes[e]);
    REQUIRE(!m.reference[e].empty());
  }
  IrisFrames::measure(&m);
  {
    Tracker t;
    (void)t.load_profile("Demo video");
    t.commands().invoke("calibration.set", {{"plugins", Json::array({"gaze.eye_model"})}});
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

}  // namespace

// The demo videos' eye models: each eye's globe fitted by the iris, from where Calibrate by hand
// starts it, placed by hand there; the eye's corners (by hand, PLUGINS-SPEC 24.10 decision 7): the
// outer ones where the lids meet in the pictures, the inner ones beyond them, where the margins
// converge toward (read by eye). Kappa the typical 5° nasal; no zero: the camera where the profile's
// rig puts it. Makes them again when the videos change; then the torsion reference, read through
// them ([.demo-calibration]). Hidden: run it by its tag, [.sample-eye-models].
TEST_CASE("the demo videos' eye models, fitted by the iris, made again", "[.sample-eye-models]") {
  const auto files = find_sample_videos();
  if (!video_files_supported() || files.size() != 2) SKIP("needs OpenCV and the sample videos");
  const auto frames = demo_frames(files);
  Fitted f = fit_demo(files, frames);
  f.placed["left"]["corners"] = {{"inner", {390.0, 140.0}}, {"outer", {14.0, 132.0}}};
  f.placed["right"]["corners"] = {{"inner", {-85.0, 125.0}}, {"outer", {285.0, 114.0}}};
  const Json result = place_by_hand(f.placed);
  const std::filesystem::path run = result["file"].get<std::string>();
  CHECK(read_calibration_file(run)["models"].size() == 2);  // the eye model and the head model
  const std::filesystem::path out = std::filesystem::path(files[0]).parent_path() / "JorgeEyeModels.json";
  std::filesystem::copy_file(run, out, std::filesystem::copy_options::overwrite_existing);
  WARN("the demo videos' eye models, fitted by the iris (mean correlation " << f.score_before[0] << " and " << f.score_before[1]
       << " where placing starts, " << f.score_after[0] << " and " << f.score_after[1] << " fitted): " << f.placed.dump()
       << " in " << out.string());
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
  const Metrics before = torsion_with(files, frames, f.before, "start");
  const Metrics after = torsion_with(files, frames, f.after, "fitted");
  WARN("fitted by the iris: mean correlation on the frames stored " << f.score_before[0] << " and " << f.score_before[1]
       << " where placing starts, " << f.score_after[0] << " and " << f.score_after[1] << " fitted\n"
       << "torsion over the recording (frames from 250): mean correlation, both eyes measured, left minus right (robust SD):\n"
       << "  where placing starts: " << before.mean_quality << ", " << 100 * before.both << " %, " << before.sd << "°\n"
       << "  fitted:                " << after.mean_quality << ", " << 100 * after.both << " %, " << after.sd << "°\n"
       << "left minus right gaze on the same frames:\n  where placing starts: " << agreement(frames, f.before)
       << "\n  fitted:                " << agreement(frames, f.after));
  CHECK(after.mean_quality > before.mean_quality);
}

TEST_CASE("the eye model fitted by the iris on the rendered eyes, against the truth", "[.iris-fit]") {
  // Frames of the realistic rendered eyes (a ray-traced cornea), the eye looking at random places
  // within ±20° × ±15°, the pupil and the glints from the truth; the globe fitted from a wrong
  // start, against where it truly is and how big. Measured 2026-11-21: within (−2.1, −3.2) px
  // (0.15 mm) and 3 % of the truth through the cornea; read straight, without it, (−3.8, −9.9) px.
  RenderedEyeParams p;
  p.motion = 0;
  p.torsion = 0;
  const Eye eye = Eye::Left;
  const int camera = index(eye);
  const EyeView view = eye_view(rendered_camera_rig(p, camera), index(eye));
  REQUIRE(view.rig_camera.lens.known);
  const Camera& cam = view.rig_camera;
  const RenderedEyeTruth straight_ahead = rendered_eye_truth(p, camera, eye, rendered_eye_looking(eye, 0, 0, 0, p));
  const Rect roi{static_cast<int>(straight_ahead.pupil_x) - 200, static_cast<int>(straight_ahead.pupil_y) - 160, 400, 320};
  FramePool pool(1, roi.width, roi.height);
  std::vector<Stored> frames;
  std::uint64_t seed = 7;
  auto uniform = [&] {
    seed = seed * 6364136223846793005ULL + 1442695040888963407ULL;
    return static_cast<double>(seed >> 11) / 9007199254740992.0 * 2 - 1;
  };
  for (int i = 0; i < 160; ++i) {
    const double h = i == 0 ? 0 : 20 * uniform(), v = i == 0 ? 0 : 15 * uniform();
    const RenderedEyeState s = rendered_eye_looking(eye, 0, h, v, p);
    const RenderedEyeTruth t = rendered_eye_truth(p, camera, eye, s);
    if (!std::isfinite(t.pupil_x) || t.pupil_edge_visible < 0.9) continue;
    FrameRef ref = pool.acquire();
    Frame& f = *ref.writable();
    f.resize(roi.width, roi.height);
    render_rendered_eye(f, p, camera, s, roi, static_cast<std::uint64_t>(i + 1));
    Stored st;
    st.frame = i == 0 ? 200 : 1000 + static_cast<std::uint64_t>(i);  // the first, straight ahead, the reference
    st.pupil = {t.pupil_x, t.pupil_y};
    st.pupil_r = std::sqrt(t.pupil_area / kPi);
    for (int l = 0; l < t.leds; ++l) {
      for (const auto& pk : t.purkinje[static_cast<std::size_t>(l)]) {
        if (pk.visible) st.masks.push_back({.x = pk.x, .y = pk.y, .r2 = 36.0});
      }
    }
    st.pixels.resize(static_cast<std::size_t>(roi.width) * roi.height);
    for (int y = 0; y < roi.height; ++y) std::copy(f.row(y), f.row(y) + roi.width, st.pixels.begin() + static_cast<std::ptrdiff_t>(y) * roi.width);
    st.view = {.data = nullptr, .width = roi.width, .height = roi.height, .stride = roi.width, .x0 = roi.x, .y0 = roi.y};
    frames.push_back(std::move(st));
  }
  for (auto& s : frames) s.view.data = s.pixels.data();
  REQUIRE(frames.size() > 100);
  // The globe as a hand places it with the rig's lens: its center on the camera's ray through where
  // it shows, as far as its pixel size at the pupil says (the Globe's size). The truth: where it
  // shows, and the pixel size for its true depth.
  Eye3D base;
  base.camera = cam;
  base.kappa_h = p.kappa;  // the left eye's nasal is to its right: +
  auto with_globe = [&](const Globe& g) {
    Eye3D e = base;
    const Vec3 ray = cam.frame_from_camera.turn(cam.lens.ray(g.cx, g.cy));
    e.center = cam.position() + (g.f * cam.lens.f / dot(ray, cam.forward()) + e.shape.pupil_distance_mm) * ray;
    return e;
  };
  const Vec3 true_ray = cam.frame_from_camera.turn(cam.lens.ray(straight_ahead.center_x, straight_ahead.center_y));
  const double true_distance = dot(view.place - cam.position(), cam.forward()) / dot(true_ray, cam.forward());
  const Globe truth{straight_ahead.center_x, straight_ahead.center_y,
                    (true_distance - base.shape.pupil_distance_mm) * dot(true_ray, cam.forward()) / cam.lens.f};
  auto score = [&](const Globe& g) { return mean_correlation(frames, with_globe(g)); };
  const Globe start{truth.cx + 20, truth.cy - 15, truth.f * 1.12};
  const Globe fitted = fit_globe(start, score, 30, 4);
  auto describe = [&](const Globe& g) {
    char b[160];
    std::snprintf(b, sizeof b, "off by (%+.1f, %+.1f) px, size %+.1f %%", g.cx - truth.cx, g.cy - truth.cy, 100 * (g.f / truth.f - 1));
    return std::string(b);
  };
  WARN(frames.size() << " rendered frames, the left eye: the start " << describe(start) << ", mean correlation " << score(start)
                     << "; the truth " << score(truth) << "; fitted " << describe(fitted) << ", " << score(fitted));
  const double mm = truth.f;  // mm per px at the pupil
  CHECK(std::hypot(fitted.cx - truth.cx, fitted.cy - truth.cy) * mm < 0.3);
  CHECK(std::abs(fitted.f / truth.f - 1) < 0.06);
}
