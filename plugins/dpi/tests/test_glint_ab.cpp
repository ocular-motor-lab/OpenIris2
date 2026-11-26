// The core's glints.blob and DPI's glints.p1 side by side, on the same frames: do they find and measure the same glint, and which does it better? (The PI,
// 2026-11-25: "is there any reason for P1 not to be replaced by glints?", then "test first".) Hidden: neither runs under ctest; they print what they find.
//   openiris_tests "[.glint_ab]"        rendered eyes, against the renderer's truth: where the glint is, found how often, how far off, how steady
//   openiris_tests "[.glint_ab_real]"   the demo videos (real eyes): stage against stage, and how steady each is where the eye hardly moves
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

#include "openiris/eye_model.hpp"
#include "openiris/outputs.hpp"
#include "openiris/pipeline.hpp"
#include "openiris/plugin_loader.hpp"
#include "openiris/recording.hpp"
#include "openiris/rendered_eye.hpp"
#include "openiris/rig.hpp"
#include "openiris/tracker.hpp"
#include "openiris/video_source.hpp"

using namespace oi;

namespace {

struct Found {
  int count = 0;
  Point glint{kNaN, kNaN};  ///< the first glint
  double size = kNaN;
  Point pupil{kNaN, kNaN};
  std::vector<Point> all;  ///< every glint the stage gave, in its order
  [[nodiscard]] bool ok() const { return count > 0 && std::isfinite(glint.x); }
};

/// One bare eye pipeline (the pupil's approximate center, a glint stage, the pupil), as test_dpi.cpp's Pipeline1 has it.
struct Finder {
  Settings settings;
  std::vector<StagePtr> stages;
  SampleLayoutPtr layout;

  Finder(const std::string& glint_stage, const std::function<void(Settings&)>& configure) {
    load_plugins();
    std::vector<ComponentDeclaration> declared;
    int k = 0;
    {
      Declarations source(settings, "source.test.", "source", k++);
      (void)source.provide<out::Image>();
      declared.push_back(source.take());
    }
    for (const std::string& n : {std::string("pupil.centroid.approx"), glint_stage, std::string("pupil.centroid")}) {
      auto s = StageRegistry::instance().create(n);
      REQUIRE(s);
      Declarations d(settings, "pipeline." + n + ".", n, k++);
      s->declare(d);
      declared.push_back(d.take());
      stages.push_back(std::move(s));
    }
    layout = SampleLayout::build(declared, {Eye::Left, Eye::Right});
    configure(settings);
  }

  Found run(const EyeImage& image) {
    const auto snap = settings.snapshot();
    auto sample = SampleBlock::make(layout);
    const int view = layout->view_of(Eye::Left);
    ViewContext v{image, view, *snap, *sample, sample->info.views[static_cast<std::size_t>(view)]};
    for (auto& s : stages) s->process(v);
    Found f;
    if (const auto g = sample->read<out::Glints>(view); g.good() && g->glints.count >= 1) {
      f.count = g->glints.count;
      f.glint = g->glints.items[0].position;
      f.size = g->glints.items[0].size;
      for (int k = 0; k < g->glints.count; ++k) f.all.push_back(g->glints.items[static_cast<std::size_t>(k)].position);
    }
    if (const auto c = sample->read<out::PupilCenter>(view); c.good()) f.pupil = c->center;
    return f;
  }
};

void set(Settings& s, const std::string& path, double value) {
  const std::string error = s.set(path, value);
  INFO(path << ": " << error);
  REQUIRE(error.empty());
}
void set(Settings& s, const std::string& path, const std::string& value) {
  const std::string error = s.set(path, value);
  INFO(path << ": " << error);
  REQUIRE(error.empty());
}

double percentile(std::vector<double> v, double q) {
  if (v.empty()) return kNaN;
  std::sort(v.begin(), v.end());
  return v[static_cast<std::size_t>(q * static_cast<double>(v.size() - 1))];
}
double mean(const std::vector<double>& v) {
  double s = 0;
  for (const double x : v) s += x;
  return v.empty() ? kNaN : s / static_cast<double>(v.size());
}

/// A scenario: a rendered setup, and each stage's settings as its profile (or a camera's setting of the sizes) has them.
struct Scenario {
  std::string name;
  RenderedEyeParams p;
  double pupil_threshold = 70, glint_threshold = 230;
  double p1_min_diameter = 5, p1_max_diameter = 40, p1_blur = 1, p1_roi_radius = 40;
  double blob_min_area = 2, blob_max_area = 300;
  int blob_count = 2;
};

/// Both finders for a scenario. They look in the same place: around the pupil, 100 px out, in mm by the bare rig's own scale.
struct Pair {
  Finder blob, p1;
  explicit Pair(const Scenario& sc)
      : blob("glints.blob",
             [&](Settings& s) {
               set(s, "pipeline.pupil.threshold", sc.pupil_threshold);
               set(s, "pipeline.glints.threshold", sc.glint_threshold);
               set(s, "pipeline.glints.blob.min_area", sc.blob_min_area);
               set(s, "pipeline.glints.blob.max_area", sc.blob_max_area);
               set(s, "pipeline.glints.blob.max_count", static_cast<double>(sc.blob_count));
               set(s, "pipeline.glints.blob.search", std::string("pupil"));
               set(s, "pipeline.glints.blob.search_radius", 100.0 * scale_of(s));
             }),
        p1("glints.p1", [&](Settings& s) {
          set(s, "pipeline.pupil.threshold", sc.pupil_threshold);
          set(s, "pipeline.glints.threshold", sc.glint_threshold);
          set(s, "pipeline.glints.p1.min_diameter", sc.p1_min_diameter);
          set(s, "pipeline.glints.p1.max_diameter", sc.p1_max_diameter);
          set(s, "pipeline.glints.p1.roi_radius", sc.p1_roi_radius);
          set(s, "pipeline.dpi.blur", sc.p1_blur);
          set(s, "pipeline.glints.p1.search", std::string("pupil"));
          set(s, "pipeline.glints.p1.search_radius", 100.0 * scale_of(s));
        }) {}
  static double scale_of(Settings& s) {
    const auto rig = s.snapshot()->rig_ptr();
    return eye_view(rig->camera(0), 0).mm_per_px;
  }
};

struct Frame1 {
  FrameRef ref;
  RenderedEyeTruth truth;
};

}  // namespace

TEST_CASE("the glint stage and DPI's P1 on the same rendered frames: found, where, how steady", "[.glint_ab]") {
  std::vector<Scenario> scenarios;
  {
    Scenario s;  // the DPI camera as the profile "Synthetic DPI rig (realistic)" has it
    s.name = "DPI camera, one LED (the profile's settings)";
    s.p.setup = RenderedSetup::Dpi;
    s.p.lights = RenderedLights::One;
    s.p.frame_rate = 100;
    for (auto& camera : s.p.cameras) camera.exposure_ms = 0.4;
    s.pupil_threshold = 30;
    s.glint_threshold = 240;
    s.p1_min_diameter = 2;
    s.p1_roi_radius = 15;
    s.blob_max_area = 10000;
    scenarios.push_back(s);
  }
  {
    Scenario s;
    s.name = "goggles, one LED below (P1 on the pupil's lower edge, lit skin)";
    s.p1_max_diameter = 20;  // P1 about 10 px across, patches of lit skin 30
    scenarios.push_back(s);
  }
  {
    Scenario s;
    s.name = "goggles, two LEDs";
    s.p.lights = RenderedLights::Two;
    s.p1_max_diameter = 20;
    scenarios.push_back(s);
  }
  {
    Scenario s;
    s.name = "goggles, ring of LEDs";
    s.p.lights = RenderedLights::Ring;
    s.p1_max_diameter = 20;
    s.blob_count = 4;
    scenarios.push_back(s);
  }
  std::printf("\n%-62s %-6s %7s %7s %7s %7s %7s %7s %7s\n", "scenario", "stage", "frames", "found%", "wrong", "med px", "p95 px", "max px", "n glints");
  std::FILE* rendered_dump = std::getenv("OI_GLINT_AB_RENDERED_OUT") ? std::fopen(std::getenv("OI_GLINT_AB_RENDERED_OUT"), "w") : nullptr;
  for (const Scenario& sc : scenarios) {
    Pair both(sc);
    FramePool pool(1, sc.p.width, sc.p.height);
    struct Tally {
      int frames = 0, found = 0, wrong = 0;
      std::vector<double> err, counts;
    } tally[2];
    for (int i = 0; i < 40; ++i) {
      const int camera = i % 2;
      const Eye eye = rendered_eyes_of(sc.p, camera)[0].eye;
      const double time = 0.25 * i;
      FrameRef ref = pool.acquire();
      Frame& f = *ref.writable();
      f.resize(sc.p.width, sc.p.height);
      f.mutable_info().roi = Rect{0, 0, sc.p.width, sc.p.height};
      const RenderedEyeState state = rendered_eye_state(eye, time, sc.p);
      render_rendered_eye(f, sc.p, camera, state, Rect{0, 0, sc.p.width, sc.p.height}, static_cast<std::uint64_t>(i + 1));
      const RenderedEyeTruth truth = rendered_eye_truth(sc.p, camera, eye, state);
      std::vector<Point> truths;  // each LED's P1 that shows
      for (int k = 0; k < truth.leds; ++k) {
        const PurkinjeImage& pi = truth.purkinje[static_cast<std::size_t>(k)][0];
        if (pi.visible) truths.push_back({pi.x, pi.y});
      }
      if (truths.empty()) continue;
      const EyeImage image{ref.get(), Eye::Left, {}, {}};
      const Found found[2] = {both.blob.run(image), both.p1.run(image)};
      if (rendered_dump) {  // OI_GLINT_AB_RENDERED_OUT=file.tsv: the scenario, the frame, the truth's P1, the blob's glints in order
        std::fprintf(rendered_dump, "%s\t%d\t%.2f\t%.2f", sc.name.substr(0, 12).c_str(), i, truths[0].x, truths[0].y);
        for (const Point& q : found[0].all) std::fprintf(rendered_dump, "\t%.3f\t%.3f", q.x, q.y);
        std::fprintf(rendered_dump, "\n");
      }
      for (int s = 0; s < 2; ++s) {
        Tally& t = tally[s];
        ++t.frames;
        t.counts.push_back(found[s].count);
        if (!found[s].ok()) continue;
        ++t.found;
        double nearest = 1e9;  // to the nearest visible LED's P1
        for (const Point& q : truths) nearest = std::min(nearest, std::hypot(found[s].glint.x - q.x, found[s].glint.y - q.y));
        t.err.push_back(nearest);
        if (nearest > 3.0) ++t.wrong;
      }
    }
    for (int s = 0; s < 2; ++s) {
      const Tally& t = tally[s];
      std::printf("%-62s %-6s %7d %6.0f%% %7d %7.2f %7.2f %7.2f %7.1f\n", s == 0 ? sc.name.c_str() : "", s == 0 ? "blob" : "p1", t.frames,
                  t.frames ? 100.0 * t.found / t.frames : 0.0, t.wrong, percentile(t.err, 0.5), percentile(t.err, 0.95), percentile(t.err, 1.0),
                  mean(t.counts));
    }
  }

  if (rendered_dump) std::fclose(rendered_dump);
  // How steady each is, and whether it sits where the truth does: the same eye state rendered with sixteen noise seeds.
  std::printf("\nrepeatability: one eye state, sixteen noise seeds (px); bias = mean found minus the truth\n");
  std::printf("%-62s %-6s %9s %9s %9s\n", "scenario", "stage", "sd px", "|bias| px", "found%");
  for (const Scenario& sc : {scenarios[0], scenarios[1]}) {
    Pair both(sc);
    FramePool pool(1, sc.p.width, sc.p.height);
    std::vector<double> sd[2], bias[2];
    int tried = 0, found_n[2] = {0, 0};
    for (const double time : {0.3, 1.5, 2.7, 4.2, 5.1}) {
      const Eye eye = rendered_eyes_of(sc.p, 0)[0].eye;
      const RenderedEyeState state = rendered_eye_state(eye, time, sc.p);
      const RenderedEyeTruth truth = rendered_eye_truth(sc.p, 0, eye, state);
      const PurkinjeImage& t1 = truth.purkinje[0][0];
      if (!t1.visible) continue;
      std::vector<double> xs[2], ys[2];
      for (int seed = 1; seed <= 16; ++seed) {
        FrameRef ref = pool.acquire();
        Frame& f = *ref.writable();
        f.resize(sc.p.width, sc.p.height);
        f.mutable_info().roi = Rect{0, 0, sc.p.width, sc.p.height};
        render_rendered_eye(f, sc.p, 0, state, Rect{0, 0, sc.p.width, sc.p.height}, static_cast<std::uint64_t>(100 * seed + 7));
        const EyeImage image{ref.get(), Eye::Left, {}, {}};
        const Found found[2] = {both.blob.run(image), both.p1.run(image)};
        ++tried;
        for (int s = 0; s < 2; ++s) {
          if (!found[s].ok()) continue;
          ++found_n[s];
          xs[s].push_back(found[s].glint.x);
          ys[s].push_back(found[s].glint.y);
        }
      }
      for (int s = 0; s < 2; ++s) {
        if (xs[s].size() < 8) continue;
        auto spread = [](const std::vector<double>& v) {
          const double m = mean(v);
          double q = 0;
          for (const double x : v) q += (x - m) * (x - m);
          return std::sqrt(q / static_cast<double>(v.size() - 1));
        };
        sd[s].push_back(std::hypot(spread(xs[s]), spread(ys[s])));
        bias[s].push_back(std::hypot(mean(xs[s]) - t1.x, mean(ys[s]) - t1.y));
      }
    }
    for (int s = 0; s < 2; ++s) {
      std::printf("%-62s %-6s %9.3f %9.3f %8.0f%%\n", s == 0 ? sc.name.c_str() : "", s == 0 ? "blob" : "p1", mean(sd[s]), mean(bias[s]),
                  tried ? 100.0 * found_n[s] / tried : 0.0);
    }
  }

  // Time per eye image, the same frame.
  {
    const Scenario& sc = scenarios[0];
    Pair both(sc);
    FramePool pool(1, sc.p.width, sc.p.height);
    const Eye eye = rendered_eyes_of(sc.p, 0)[0].eye;
    FrameRef ref = pool.acquire();
    Frame& f = *ref.writable();
    f.resize(sc.p.width, sc.p.height);
    f.mutable_info().roi = Rect{0, 0, sc.p.width, sc.p.height};
    render_rendered_eye(f, sc.p, 0, rendered_eye_state(eye, 0.3, sc.p), Rect{0, 0, sc.p.width, sc.p.height}, 3);
    const EyeImage image{ref.get(), Eye::Left, {}, {}};
    double ms[2] = {0, 0};
    for (int s = 0; s < 2; ++s) {
      Finder& finder = s == 0 ? both.blob : both.p1;
      for (int i = 0; i < 20; ++i) (void)finder.run(image);
      constexpr int kN = 300;
      const auto t0 = std::chrono::steady_clock::now();
      for (int i = 0; i < kN; ++i) (void)finder.run(image);
      ms[s] = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / kN;
    }
    std::printf("\ntime per eye image (the pupil's steps included, %d x %d): blob %.3f ms, p1 %.3f ms\n", sc.p.width, sc.p.height, ms[0], ms[1]);
  }
  SUCCEED();
}

namespace {

/// Both stages through the same frames (`open` puts them in the tracker: videos or a recording), then stage against stage.
void compare_on_frames(const std::string& what, const std::function<void(Tracker&)>& open, const std::function<void(Tracker&)>& configure_blob,
                       const std::function<void(Tracker&)>& configure_p1) {
  std::printf("\n== %s ==\n", what.c_str());
  struct Row {
    std::int64_t frame = 0;
    int eye = 0;
    Found found;
  };
  // The whole video through a pipeline with the given glint stage and settings.
  auto run = [&](const std::string& stage, const std::function<void(Tracker&)>& configure) {
    Tracker t;
    t.commands().invoke("pipeline.set", {{"eye", {"pupil.centroid.approx", stage, "pupil.centroid"}}});
    REQUIRE(t.plugin_problems().empty());
    open(t);
    configure(t);
    std::mutex mu;
    std::vector<Row> rows;
    t.on_sample([&](const SampleRef& s) {
      for (const Eye eye : kEyes) {
        const int view = s->layout().view_of(eye);
        if (view < 0) continue;
        Row r;
        r.frame = s->info.views[static_cast<std::size_t>(view)].frame_number;
        r.eye = index(eye);
        if (const auto g = s->read<out::Glints>(view); g.good() && g->glints.count >= 1) {
          r.found.count = g->glints.count;
          r.found.glint = g->glints.items[0].position;
          r.found.size = g->glints.items[0].size;
        }
        if (const auto c = s->read<out::PupilCenter>(view); c.good()) r.found.pupil = c->center;
        const std::lock_guard lock(mu);
        rows.push_back(r);
      }
    });
    t.start(Pacing::AsFastAsPossible);
    REQUIRE(t.wait_until_finished(300.0));
    t.stop();
    std::sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) { return a.eye != b.eye ? a.eye < b.eye : a.frame < b.frame; });
    return rows;
  };
  const std::vector<Row> blob = run("glints.blob", configure_blob);
  const std::vector<Row> p1 = run("glints.p1", configure_p1);
  REQUIRE(blob.size() == p1.size());
  // OI_GLINT_AB_OUT=file.tsv: every frame's two answers, for a closer look.
  if (const char* out = std::getenv("OI_GLINT_AB_OUT")) {
    if (std::FILE* f = std::fopen(out, "w")) {
      std::fprintf(f, "eye\tframe\tpupil_x\tpupil_y\tblob_n\tblob_x\tblob_y\tblob_size\tp1_n\tp1_x\tp1_y\tp1_size\n");
      for (std::size_t i = 0; i < blob.size(); ++i) {
        const Found& b = blob[i].found;
        const Found& p = p1[i].found;
        std::fprintf(f, "%d\t%lld\t%.3f\t%.3f\t%d\t%.3f\t%.3f\t%.2f\t%d\t%.3f\t%.3f\t%.2f\n", blob[i].eye, static_cast<long long>(blob[i].frame), b.pupil.x, b.pupil.y,
                     b.count, b.glint.x, b.glint.y, b.size, p.count, p.glint.x, p.glint.y, p.size);
      }
      std::fclose(f);
    }
  }
  std::printf("\n%-5s %7s | %-8s %-8s | %-8s %-8s | %-7s %-7s %-7s | steadiness (second differences, robust sd, px)\n", "eye", "frames", "blob", "p1", "both", "agree<1", "med px",
              "p95 px", "max px");
  for (int e = 0; e < 2; ++e) {
    int n = 0, found_blob = 0, found_p1 = 0, both = 0, agree = 0;
    std::vector<double> apart, size_blob, size_p1;
    std::vector<double> d2[2][3];  // [stage][x, y, vector x]
    std::vector<Row> b, p;
    for (std::size_t i = 0; i < blob.size(); ++i) {
      if (blob[i].eye != e) continue;
      b.push_back(blob[i]);
      p.push_back(p1[i]);
    }
    for (std::size_t i = 0; i < b.size(); ++i) {
      ++n;
      const bool fb = b[i].found.ok(), fp = p[i].found.ok();
      found_blob += fb;
      found_p1 += fp;
      if (fb && fp) {
        ++both;
        const double d = std::hypot(b[i].found.glint.x - p[i].found.glint.x, b[i].found.glint.y - p[i].found.glint.y);
        apart.push_back(d);
        agree += d < 1.0;
        size_blob.push_back(b[i].found.size);
        size_p1.push_back(p[i].found.size);
      }
      if (i >= 1 && i + 1 < b.size()) {
        for (int s = 0; s < 2; ++s) {
          const std::vector<Row>& r = s == 0 ? b : p;
          if (!(r[i - 1].found.ok() && r[i].found.ok() && r[i + 1].found.ok())) continue;
          auto second = [&](double a, double c, double d) { return (a - 2 * c + d) / std::sqrt(6.0); };
          d2[s][0].push_back(second(r[i - 1].found.glint.x, r[i].found.glint.x, r[i + 1].found.glint.x));
          d2[s][1].push_back(second(r[i - 1].found.glint.y, r[i].found.glint.y, r[i + 1].found.glint.y));
          d2[s][2].push_back(second(r[i - 1].found.glint.x - r[i - 1].found.pupil.x, r[i].found.glint.x - r[i].found.pupil.x,
                                    r[i + 1].found.glint.x - r[i + 1].found.pupil.x));
        }
      }
    }
    auto robust = [](std::vector<double> v) {  // the median absolute deviation, as a standard deviation
      if (v.empty()) return kNaN;
      const double m = percentile(v, 0.5);
      for (double& x : v) x = std::abs(x - m);
      return 1.4826 * percentile(v, 0.5);
    };
    std::printf("%-5s %7d | %7.0f%% %7.0f%% | %7.0f%% %7.0f%% | %7.2f %7.2f %7.2f | blob x %.3f y %.3f vec %.3f; p1 x %.3f y %.3f vec %.3f\n", e == 0 ? "left" : "right", n,
                100.0 * found_blob / n, 100.0 * found_p1 / n, 100.0 * both / n, both ? 100.0 * agree / both : 0.0, percentile(apart, 0.5), percentile(apart, 0.95),
                percentile(apart, 1.0), robust(d2[0][0]), robust(d2[0][1]), robust(d2[0][2]), robust(d2[1][0]), robust(d2[1][1]), robust(d2[1][2]));
    std::printf("      glint size, median over frames both found: blob %.1f px, p1 %.1f px\n", percentile(size_blob, 0.5), percentile(size_p1, 0.5));
    // The frames they disagree on most, to look at.
    std::vector<std::pair<double, std::int64_t>> worst;
    for (std::size_t i = 0; i < b.size(); ++i) {
      if (b[i].found.ok() != p[i].found.ok()) worst.push_back({1e3, b[i].frame});
      else if (b[i].found.ok()) worst.push_back({std::hypot(b[i].found.glint.x - p[i].found.glint.x, b[i].found.glint.y - p[i].found.glint.y), b[i].frame});
    }
    std::sort(worst.rbegin(), worst.rend());
    std::printf("      disagree most (px; 1000 = one found, one not) at frames:");
    for (std::size_t k = 0; k < std::min<std::size_t>(8, worst.size()); ++k) std::printf(" %lld(%.1f)", static_cast<long long>(worst[k].second), worst[k].first);
    std::printf("\n");
  }
}

}  // namespace

TEST_CASE("the glint stage and DPI's P1 on the demo videos: stage against stage, and how steady", "[.glint_ab_real]") {
  const auto files = find_sample_videos();
  if (!video_files_supported() || files.size() != 2) SKIP("needs OpenCV and the sample videos");
  load_plugins();
  compare_on_frames(
      "the demo videos (real eyes, the goggles' cameras)", [&](Tracker& t) { t.commands().invoke("playback.videos", {{"files", files}, {"loop", false}}); },
      [](Tracker& t) { (void)t.settings().set("pipeline.glints.blob.max_count", 2); },
      [](Tracker& t) {
        // Sizes for these cameras (their glints are a few px; DPI's defaults are 5 to 40).
        (void)t.settings().set("pipeline.glints.p1.min_diameter", 2.0);
        (void)t.settings().set("pipeline.glints.p1.search", std::string("pupil"));
      });
  SUCCEED();
}

// The Varjo XR-4 recording (~/Developer/OpenIris2-recordings, beside the repository): small glints (1 to 3 px), several lights. Its calibration record stayed on
// the Windows computer, so playback refuses it: its raw frames are read directly, every fourth, through two bare pipelines with the recording's own settings.
TEST_CASE("the glint stage and DPI's P1 on the Varjo recording: do they find the same glints?", "[.glint_ab_varjo]") {
  const std::filesystem::path dir = std::filesystem::path(std::getenv("HOME") ? std::getenv("HOME") : "") / "Developer/OpenIris2-recordings/session_20261120-132336";
  if (!std::filesystem::exists(dir)) SKIP("needs the Varjo recording beside the repository");
  load_plugins();
  const Rect regions[2] = {Rect{80, 0, 416, 352}, Rect{144, 48, 416, 304}};
  auto configure_common = [](Settings& s) {
    set(s, "pipeline.pupil.threshold", 40.0);
    set(s, "pipeline.glints.threshold", 230.0);
  };
  Finder blob("glints.blob", [&](Settings& s) {
    configure_common(s);
    set(s, "pipeline.glints.blob.search", std::string("anywhere"));
    set(s, "pipeline.glints.blob.max_count", static_cast<double>(kMaxGlints));
  });
  Finder p1("glints.p1", [&](Settings& s) {
    configure_common(s);
    set(s, "pipeline.glints.p1.min_diameter", 1.0);
    set(s, "pipeline.glints.p1.search", std::string("anywhere"));
  });
  std::printf("\n== the Varjo XR-4 recording (1 to 3 px glints, several lights), every 4th frame: blob lists up to its maximum of glints, p1 gives one ==\n");
  std::printf("%-5s %7s | %-9s %-9s | %-13s %-14s | %-9s\n", "eye", "frames", "blob", "p1", "p1 within 1px", "p1 within 3 px", "mean n blob");
  FramePool pool(1, 640, 480);
  std::FILE* dump = std::getenv("OI_GLINT_AB_OUT") ? std::fopen(std::getenv("OI_GLINT_AB_OUT"), "w") : nullptr;
  for (int e = 0; e < 2; ++e) {
    OividReader reader(dir / (std::string("session_cam") + std::to_string(e) + ".oivid"));
    int n = 0, found_blob = 0, found_p1 = 0, near1 = 0, near3 = 0, first_same = 0, both = 0;
    double count_sum = 0;
    std::vector<double> size_p1, size_blob;
    for (std::size_t i = 0; i < reader.size(); i += 4) {
      FrameRef ref = pool.acquire();
      Frame& f = *ref.writable();
      reader.read(i, f);
      const EyeImage image{ref.get(), Eye::Left, regions[e], {}};
      // The blob's glints, all of them.
      const auto snap = blob.settings.snapshot();
      auto sample = SampleBlock::make(blob.layout);
      const int view = blob.layout->view_of(Eye::Left);
      ViewContext v{image, view, *snap, *sample, sample->info.views[static_cast<std::size_t>(view)]};
      for (auto& st : blob.stages) st->process(v);
      std::vector<Point> blobs;
      if (const auto g = sample->read<out::Glints>(view); g.good()) {
        for (int k = 0; k < g->glints.count; ++k) blobs.push_back(g->glints.items[static_cast<std::size_t>(k)].position);
        if (g->glints.count > 0) size_blob.push_back(g->glints.items[0].size);
      }
      const Found pf = p1.run(image);
      if (dump) {  // OI_GLINT_AB_OUT=file.tsv: eye, frame index, the pupil, p1's glint and size, then the blob's glints
        std::fprintf(dump, "%d\t%zu\t%.2f\t%.2f\t%.2f\t%.2f\t%.2f", e, i, pf.pupil.x, pf.pupil.y, pf.glint.x, pf.glint.y, pf.size);
        for (const Point& q : blobs) std::fprintf(dump, "\t%.2f\t%.2f", q.x, q.y);
        std::fprintf(dump, "\n");
      }
      ++n;
      found_blob += !blobs.empty();
      found_p1 += pf.ok();
      count_sum += static_cast<double>(blobs.size());
      if (pf.ok()) {
        size_p1.push_back(pf.size);
        double nearest = 1e9;
        for (const Point& q : blobs) nearest = std::min(nearest, std::hypot(pf.glint.x - q.x, pf.glint.y - q.y));
        near1 += nearest <= 1.0;
        near3 += nearest <= 3.0;
        if (!blobs.empty()) {
          ++both;
          first_same += std::hypot(pf.glint.x - blobs[0].x, pf.glint.y - blobs[0].y) <= 1.0;
        }
      }
    }
    std::printf("%-5s %7d | %8.0f%% %8.0f%% | %12.0f%% %13.0f%% | %9.1f\n", e == 0 ? "left" : "right", n, 100.0 * found_blob / n, 100.0 * found_p1 / n,
                found_p1 ? 100.0 * near1 / found_p1 : 0.0, found_p1 ? 100.0 * near3 / found_p1 : 0.0, count_sum / n);
    std::printf("      p1's glint is the blob's first (within 1 px) on %.0f%% of the frames both found; sizes: blob %.1f px, p1 %.1f px (median)\n",
                both ? 100.0 * first_same / both : 0.0, percentile(size_blob, 0.5), percentile(size_p1, 0.5));
  }
  if (dump) std::fclose(dump);
  SUCCEED();
}
