// openiris2-render: renders frames of the rendered eyes (RENDERED-EYE-SPEC) to image files, prints
// their ground truth, and times the renderer.
//
//   openiris2-render --out DIR [--model "ray traced"|simple] [--setup goggles|headset|desk|dpi] [--lights one|two|ring|coaxial]
//                    [--rig "one per eye"|"one eye"|"both eyes"|"three per eye"|"five cameras"] [--camera N] [--times 0,0.5,1.2] [--gaze h,v] [--width 640] [--height 480] [--overlay]
//                    [--noise 2] [--samples 4] [--threads 0] [--led-power 1] [--exposure MS] [--bench N]
//   openiris2-render --eye-model-figure FILE
//   openiris2-render --portrait FILE [--population NAME]
//
// --portrait writes the Eye model tab's picture of a kind of eye (both eyes from the front, looking at infinity, a light below the camera) as a PGM.
// --eye-model-figure writes the eye model's figure for the documentation (docs/images/eye-model.svg,
// PLUGINS-SPEC 8.5.3) from the code's own numbers (eye_figure.cpp), and nothing else.
//
// Images are PGM (gray), or PPM with --overlay (the truth drawn on them: pupil center blue, as
// seen without the cornea cyan, P1 red, P2 orange, P3 magenta, P4 green, lid margins yellow).
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <sstream>
#include <string>
#include <vector>

#include "eye_figure.hpp"
#include "openiris/eye_population.hpp"
#include "openiris/eye_portrait.hpp"
#include "openiris/frame.hpp"
#include "openiris/rendered_eye.hpp"

using namespace oi;

namespace {

struct Rgb {
  std::uint8_t r, g, b;
};

void usage() {
  std::fprintf(stderr,
               "usage: openiris2-render --out DIR [--model \"ray traced\"|simple] [--setup goggles|headset|desk|dpi] [--lights one|two|ring|coaxial]\n"
               "       [--rig \"one per eye\"|\"one eye\"|\"both eyes\"|\"three per eye\"|\"five cameras\"] [--camera N] [--times 0,0.5] [--gaze h,v] [--width 640] [--height 480] [--overlay] [--noise 2]\n"
               "       [--samples 4] [--threads 0] [--led-power 1] [--exposure MS] [--bench N]\n"
               "       openiris2-render --eye-model-figure FILE   (the eye model's figure, docs/images/eye-model.svg)\n"
               "       openiris2-render --portrait FILE [--population NAME]   (a kind of eye, both eyes from the front, as a PGM)\n");
}

void mark(std::vector<Rgb>& img, int w, int h, double x, double y, Rgb c, int size) {
  if (!std::isfinite(x) || !std::isfinite(y)) return;
  const int cx = static_cast<int>(std::lround(x)), cy = static_cast<int>(std::lround(y));
  for (int d = -size; d <= size; ++d) {
    for (const auto [px, py] : {std::pair{cx + d, cy}, std::pair{cx, cy + d}}) {
      if (px >= 0 && py >= 0 && px < w && py < h) img[static_cast<std::size_t>(py) * w + px] = c;
    }
  }
}

}  // namespace

int main(int argc, char** argv) {
  RenderedEyeParams p;
  std::string out;
  std::vector<double> times{0.0};
  int camera = 0, bench = 0;
  std::string portrait, population = "human";
  bool overlay = false;
  bool still = false;
  double gaze_h = 0, gaze_v = 0;
  double exposure = 0;  // ms; 0: the setup's
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    auto next = [&]() -> std::string {
      if (i + 1 >= argc) {
        usage();
        std::exit(2);
      }
      return argv[++i];
    };
    if (a == "--out") {
      out = next();
    } else if (a == "--eye-model-figure") {
      return write_eye_model_figure(next());
    } else if (a == "--portrait") {
      portrait = next();
    } else if (a == "--population") {
      population = next();
    } else if (a == "--setup") {
      const std::string s = next();
      bool ok = false;
      for (auto v : {RenderedSetup::Goggles, RenderedSetup::Headset, RenderedSetup::Desk, RenderedSetup::Dpi}) {
        if (s == to_string(v)) p.setup = v, ok = true;
      }
      if (!ok) return usage(), 2;
    } else if (a == "--lights") {
      const std::string s = next();
      bool ok = false;
      for (auto v : {RenderedLights::One, RenderedLights::Two, RenderedLights::Ring, RenderedLights::Coaxial}) {
        if (s == to_string(v)) p.lights = v, ok = true;
      }
      if (!ok) return usage(), 2;
    } else if (a == "--model") {
      const std::string s = next();
      bool ok = false;
      for (auto v : {RenderedModel::RayTraced, RenderedModel::Simple}) {
        if (s == to_string(v)) p.model = v, ok = true;
      }
      if (!ok) return usage(), 2;
    } else if (a == "--rig") {
      const std::string s = next();
      bool ok = false;
      for (auto v : {RenderedCameraRig::OnePerEye, RenderedCameraRig::OneEye, RenderedCameraRig::BothEyes,
                     RenderedCameraRig::ThreePerEye, RenderedCameraRig::Five}) {
        if (s == to_string(v)) p.rig = v, ok = true;
      }
      if (!ok) return usage(), 2;
    } else if (a == "--camera") {
      camera = std::clamp(std::atoi(next().c_str()), 0, kRenderedMaxCameras - 1);
    } else if (a == "--times") {
      times.clear();
      std::stringstream ss(next());
      std::string item;
      while (std::getline(ss, item, ',')) times.push_back(std::atof(item.c_str()));
    } else if (a == "--width") {
      p.width = std::atoi(next().c_str());
    } else if (a == "--height") {
      p.height = std::atoi(next().c_str());
    } else if (a == "--noise") {
      p.noise = std::atof(next().c_str());
    } else if (a == "--samples") {
      p.samples = std::atoi(next().c_str());
    } else if (a == "--threads") {
      p.threads = std::atoi(next().c_str());
    } else if (a == "--led-power") {
      p.led_power = std::atof(next().c_str());
    } else if (a == "--exposure") {
      exposure = std::atof(next().c_str());
    } else if (a == "--bench") {
      bench = std::atoi(next().c_str());
    } else if (a == "--gaze") {
      const std::string g = next();
      still = true;
      gaze_h = std::atof(g.c_str());
      gaze_v = std::atof(g.substr(g.find(',') + 1).c_str());
    } else if (a == "--overlay") {
      overlay = true;
    } else {
      usage();
      return 2;
    }
  }
  if (!portrait.empty()) {
    const EyePopulation* kind = EyePopulations::instance().find(population);
    if (!kind) {
      std::fprintf(stderr, "no kind of eye called %s\n", population.c_str());
      return 2;
    }
    const GrayImage image = render_eye_portrait(*kind);
    std::FILE* file = std::fopen(portrait.c_str(), "wb");
    if (!file) return std::perror(portrait.c_str()), 1;
    std::fprintf(file, "P5\n%d %d\n255\n", image.width, image.height);
    std::fwrite(image.pixels.data(), 1, image.pixels.size(), file);
    std::fclose(file);
    return 0;
  }
  if (out.empty() && bench == 0) return usage(), 2;
  if (exposure > 0) {
    for (auto& c : p.cameras) c.exposure_ms = exposure;
  }
  if (!out.empty()) std::filesystem::create_directories(out);

  if (camera >= rendered_camera_count(p)) {
    std::fprintf(stderr, "the %s rig has %d cameras\n", to_string(p.rig), rendered_camera_count(p));
    return 2;
  }
  FramePool pool(1, p.width, p.height);
  const Rect sensor{0, 0, p.width, p.height};
  const Eye eye = rendered_eyes_of(p, camera)[0].eye;
  for (const double t : times) {
    FrameRef ref = pool.acquire();
    Frame& f = *ref.writable();
    f.resize(p.width, p.height);
    const RenderedEyeState s = still ? rendered_eye_looking(eye, t, gaze_h, gaze_v, p) : rendered_eye_state(eye, t, p);
    const auto t0 = std::chrono::steady_clock::now();
    render_rendered_eye(f, p, camera, s, sensor, static_cast<std::uint64_t>(t * 1000));  // both eyes the same
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    std::vector<RenderedEyeTruth> truths;  // each eye the camera sees
    for (const auto& v : rendered_eyes_of(p, camera)) truths.push_back(rendered_eye_truth(p, camera, v.eye, s));
    const RenderedEyeTruth& tr = truths[0];
    std::printf("t=%.3f s  %s/%s/%s camera %d: %.1f ms\n", t, to_string(p.rig), to_string(p.setup), to_string(p.lights),
                camera, ms);
    std::printf("  gaze h %.2f v %.2f torsion %.2f deg, pupil %.2f mm\n", tr.h, tr.v, tr.torsion, tr.pupil_diameter_mm);
    std::printf("  pupil (through the cornea) %.2f, %.2f px; without the cornea %.2f, %.2f px; area %.0f px2; edge visible %.0f%%\n",
                tr.pupil_x, tr.pupil_y, tr.pupil_unrefracted_x, tr.pupil_unrefracted_y, tr.pupil_area,
                100 * tr.pupil_edge_visible);
    std::printf("  iris %.2f, %.2f px, %.1f px wide; lids at %.1f and %.1f px; %.4f mm/px\n", tr.iris_x, tr.iris_y,
                tr.iris_diameter, tr.upper_lid_y, tr.lower_lid_y, tr.mm_per_px);
    for (int j = 0; j < tr.leds; ++j) {
      for (int k = 0; k < 4; ++k) {
        const auto& pi = tr.purkinje[static_cast<std::size_t>(j)][static_cast<std::size_t>(k)];
        std::printf("  LED %d P%d: %s %.2f, %.2f px, reflectance %.4f %%\n", j + 1, k + 1,
                    pi.found ? (pi.visible ? "visible" : "hidden ") : "none   ", pi.x, pi.y, 100 * pi.reflectance);
      }
    }
    if (out.empty()) continue;
    char name[256];
    std::string rig = to_string(p.rig);
    std::replace(rig.begin(), rig.end(), ' ', '-');
    std::snprintf(name, sizeof name, "%s/%s_%s_%s_cam%d_t%.3f.%s", out.c_str(), rig.c_str(), to_string(p.setup),
                  to_string(p.lights), camera, t, overlay ? "ppm" : "pgm");
    std::FILE* file = std::fopen(name, "wb");
    if (!file) {
      std::fprintf(stderr, "can't write %s\n", name);
      return 1;
    }
    std::fprintf(file, "%s\n%d %d\n255\n", overlay ? "P6" : "P5", p.width, p.height);
    if (overlay) {
      std::vector<Rgb> img(static_cast<std::size_t>(p.width) * p.height);
      for (int y = 0; y < p.height; ++y) {
        for (int x = 0; x < p.width; ++x) {
          const std::uint8_t g = f.row(y)[x];
          img[static_cast<std::size_t>(y) * p.width + x] = {g, g, g};
        }
      }
      for (const RenderedEyeTruth& e : truths) {
        mark(img, p.width, p.height, e.pupil_unrefracted_x, e.pupil_unrefracted_y, {0, 220, 255}, 4);
        mark(img, p.width, p.height, e.pupil_x, e.pupil_y, {40, 80, 255}, 6);
        const Rgb colors[4] = {{255, 40, 40}, {255, 150, 0}, {230, 0, 230}, {0, 230, 0}};
        for (int j = 0; j < e.leds; ++j) {
          for (int k = 0; k < 4; ++k) {
            const auto& pi = e.purkinje[static_cast<std::size_t>(j)][static_cast<std::size_t>(k)];
            if (pi.found) mark(img, p.width, p.height, pi.x, pi.y, colors[k], 3);
          }
        }
        mark(img, p.width, p.height, e.pupil_x, e.upper_lid_y, {255, 230, 0}, 5);
        mark(img, p.width, p.height, e.pupil_x, e.lower_lid_y, {255, 230, 0}, 5);
      }
      std::fwrite(img.data(), 3, img.size(), file);
    } else {
      for (int y = 0; y < p.height; ++y) std::fwrite(f.row(y), 1, static_cast<std::size_t>(p.width), file);
    }
    std::fclose(file);
    std::printf("  wrote %s\n", name);
  }
  if (bench > 0) {
    FrameRef ref = pool.acquire();
    Frame& f = *ref.writable();
    f.resize(p.width, p.height);
    render_rendered_eye(f, p, camera, rendered_eye_state(eye, 0.0, p), sensor, 0);  // warm up (the iris)
    const auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < bench; ++i) {
      const double t = i / 60.0;
      render_rendered_eye(f, p, camera, rendered_eye_state(eye, t, p), sensor, static_cast<std::uint64_t>(i));
    }
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / bench;
    std::printf("%d frames %d x %d (%s/%s): %.2f ms per frame, %.0f frames per second\n", bench, p.width, p.height,
                to_string(p.setup), to_string(p.lights), ms, 1000.0 / ms);
  }
  return 0;
}
