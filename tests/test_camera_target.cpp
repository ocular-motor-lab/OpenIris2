// Calibrating a camera with the printed dot grid (PLUGINS-SPEC 8.14 (d)), as the old OpenIris's
// camera calibration did (its CameraCalibratorTests): the page's grids drawn through a known camera,
// a window of its sensor, below the eye and rolled, a bit out of focus and noisy, and the camera
// recovered.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <chrono>
#include <cmath>
#include <filesystem>
#include <functional>
#include <random>
#include <set>
#include <thread>

#include "openiris/cameras.hpp"
#include "openiris/dot_grid.hpp"
#include "openiris/eye_model.hpp"
#include "openiris/eye_places.hpp"
#include "openiris/measures.hpp"
#include "openiris/tracker.hpp"

namespace fs = std::filesystem;
using namespace oi;
using Catch::Matchers::ContainsSubstring;
using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

namespace {

constexpr int kSensorW = 1440, kSensorH = 1080;
constexpr double kFocal = 1400;  // 20 px/mm at 70 mm
constexpr double kEyeBehind = 10;
constexpr double kDistance = 70;  // the camera from the eye's center

/// The camera for eye `eye`: 70 mm from its center, 15° below straight ahead, rolled 5°; through a
/// mirror or not.
CameraRig true_camera(int eye, bool mirror) {
  CameraRig r;
  r.mirror = mirror;
  r = camera_facing(r, usual_eye_places()[static_cast<std::size_t>(eye)], kDistance, 0.0, -15.0);
  r.roll += 5.0;
  r.focal_px = kFocal;
  r.sensor_width = kSensorW;
  r.sensor_height = kSensorH;
  r.calibration = CameraKnown::Typed;
  return r;
}

struct Window {
  int x = 360, y = 300, width = 720, height = 450;
};

/// What the camera sees of eye `eye`'s grid of `grid`, the page `position` mm forward, its center
/// `kEyeBehind` in front of the eye's center; printed at `scale_x` × `scale_y`: each pixel the mean
/// of 4 × 4 rays to the page, then blurred (σ 1.5 px) and noisy (σ 4 levels).
std::vector<std::uint8_t> render(const CameraRig& rig, const Window& w, const TargetGrid& grid, int eye, double position,
                                 double scale_x = 1, double scale_y = 1, unsigned seed = 1) {
  const Camera cam = rig_camera(rig);
  const Vec3 o = usual_eye_places()[static_cast<std::size_t>(eye)] + Vec3{.x = kEyeBehind + position, .y = 0.0, .z = 0.0};
  const double px = grid.pitch_mm * scale_x, py = grid.pitch_mm * scale_y, r = grid.dot_mm / 2 * (scale_x + scale_y) / 2;
  const int half = grid.dots_per_side / 2;
  std::vector<double> image(static_cast<std::size_t>(w.width) * static_cast<std::size_t>(w.height));
  constexpr int kSuper = 4;
  for (int j = 0; j < w.height; ++j) {
    for (int i = 0; i < w.width; ++i) {
      double sum = 0;
      for (int sj = 0; sj < kSuper; ++sj) {
        for (int si = 0; si < kSuper; ++si) {
          const double x = w.x + i + (si + 0.5) / kSuper - 0.5, y = w.y + j + (sj + 0.5) / kSuper - 0.5;
          const Vec3 d = cam.frame_from_camera.turn(cam.lens.ray(x, y));
          const double t = (o.x - cam.position().x) / d.x;
          const Vec3 p = cam.position() + t * d;
          const double a = p.y - o.y, b = p.z - o.z;
          // The page faces the cameras: its columns (to the right as printed) go to the subject's left (-y), its rows down (+z).
          const int col = static_cast<int>(std::lround(-a / px)), row = static_cast<int>(std::lround(b / py));
          const bool dot = std::abs(col) <= half && std::abs(row) <= half && !grid.missing(eye, col, row) &&
                           std::hypot(a + col * px, b - row * py) < r;
          sum += dot ? 40 : 200;
        }
      }
      image[static_cast<std::size_t>(j) * static_cast<std::size_t>(w.width) + static_cast<std::size_t>(i)] = sum / (kSuper * kSuper);
    }
  }
  // Out of focus a little: a Gaussian, σ 1.5 px, each way.
  std::vector<double> kernel;
  for (int k = -5; k <= 5; ++k) kernel.push_back(std::exp(-k * k / (2 * 1.5 * 1.5)));
  double ks = 0;
  for (const double k : kernel) ks += k;
  for (double& k : kernel) k /= ks;
  auto blur = [&](bool across) {
    std::vector<double> out(image.size());
    for (int j = 0; j < w.height; ++j) {
      for (int i = 0; i < w.width; ++i) {
        double s = 0;
        for (int k = -5; k <= 5; ++k) {
          const int ii = across ? std::clamp(i + k, 0, w.width - 1) : i, jj = across ? j : std::clamp(j + k, 0, w.height - 1);
          s += kernel[static_cast<std::size_t>(k + 5)] * image[static_cast<std::size_t>(jj) * static_cast<std::size_t>(w.width) + static_cast<std::size_t>(ii)];
        }
        out[static_cast<std::size_t>(j) * static_cast<std::size_t>(w.width) + static_cast<std::size_t>(i)] = s;
      }
    }
    image = std::move(out);
  };
  blur(true);
  blur(false);
  std::mt19937 rng(seed);
  std::normal_distribution<double> noise(0.0, 4.0);
  std::vector<std::uint8_t> gray(image.size());
  for (std::size_t k = 0; k < image.size(); ++k) gray[k] = static_cast<std::uint8_t>(std::clamp(std::lround(image[k] + noise(rng)), 0L, 255L));
  return gray;
}

TargetView view(const CameraRig& rig, const TargetGrid& grid, int eye, double position, double sx = 1, double sy = 1, unsigned seed = 1) {
  const Window w;
  const auto gray = render(rig, w, grid, eye, position, sx, sy, seed);
  TargetView v;
  v.position_mm = position;
  REQUIRE(find_dot_grid(gray.data(), w.width, w.height, w.width, w.x, w.y, v.grid));
  return v;
}

/// The angle between two cameras' turns, deg.
double turn_between(const CameraRig& a, const CameraRig& b) {
  const Quaternion d = quaternion_product(quaternion_inverse(rig_from_camera(a).rotation), rig_from_camera(b).rotation);
  return turn_angle(d) / kRadPerDeg;
}

bool wait_for(const std::function<bool()>& done, double seconds) {
  const auto end = std::chrono::steady_clock::now() + std::chrono::duration<double>(seconds);
  while (!done() && std::chrono::steady_clock::now() < end) std::this_thread::sleep_for(std::chrono::milliseconds(5));
  return done();
}

}  // namespace

TEST_CASE("the printed target: the dots found and numbered as printed") {
  const TargetGrid& a = printed_grids()[0];
  const CameraRig rig = true_camera(0, false);
  const TargetView v = view(rig, a, 0, 0.0);
  const DotGridFound& g = v.grid;
  REQUIRE(g.fiducial);
  CHECK_FALSE(g.mirrored);
  CHECK(g.grid == 0);
  CHECK(g.eye == 0);
  // The window sees about 36 × 22 mm of the 30 mm grid.
  CHECK(g.dots.size() > 400);
  std::set<std::array<int, 2>> seen(g.at.begin(), g.at.end());
  CHECK(seen.size() == g.at.size());  // each dot numbered once
  for (const auto& at : g.at) CHECK_FALSE(a.missing(0, at[0], at[1]));
  // The dot left of the center is where the camera shows it.
  const Vec3 o = usual_eye_places()[0] + Vec3{.x = kEyeBehind, .y = 0.0, .z = 0.0};
  double ex = 0, ey = 0;
  REQUIRE(rig_camera(rig).project(o + Vec3{.x = 0.0, .y = a.pitch_mm, .z = 0.0}, ex, ey));  // column -1 is to the subject's right (+y)
  bool found = false;
  for (std::size_t i = 0; i < g.at.size(); ++i) {
    if (g.at[i] != std::array<int, 2>{-1, 0}) continue;
    found = true;
    CHECK_THAT(g.dots[i].x, WithinAbs(ex, 0.2));
    CHECK_THAT(g.dots[i].y, WithinAbs(ey, 0.2));
  }
  CHECK(found);
  // Its JSON, as the commands pass it, reads back the same.
  DotGridFound back;
  REQUIRE(from_json(to_json(g), back));
  CHECK(back.grid == g.grid);
  CHECK(back.eye == g.eye);
  CHECK(back.fiducial);
  CHECK(back.dots.size() == g.dots.size());
  CHECK(back.at == g.at);
}

TEST_CASE("the printed target: which grid of the page, and whose") {
  for (std::size_t n = 0; n < printed_grids().size(); ++n) {
    for (const int eye : {0, 1}) {
      INFO("grid " << printed_grids()[n].name << ", eye " << eye);
      const TargetView v = view(true_camera(eye, false), printed_grids()[n], eye, 0.0);
      CHECK(v.grid.fiducial);
      CHECK(v.grid.grid == static_cast<int>(n));
      CHECK(v.grid.eye == eye);
      CHECK(target_problem(v.grid, false, eye).empty());
    }
  }
}

TEST_CASE("the printed target: the camera recovered from the page moved in steps, the print scaled") {
  // About what a printer does: 1 mm off over the 150 mm rulers, differently each way. Through a mirror
  // or not.
  constexpr double kScaleX = 1.0067, kScaleY = 0.995;
  for (const bool mirror : {false, true}) {
    INFO((mirror ? "through a mirror" : "direct"));
    const CameraRig truth = true_camera(1, mirror);
    std::vector<TargetView> views;
    unsigned seed = 1;
    for (const double z : {-1.5, 0.0, 1.5}) views.push_back(view(truth, printed_grids()[0], 1, z, kScaleX, kScaleY, seed++));
    CHECK(views[0].grid.mirrored == mirror);
    CameraRig was;  // what the rig said before: only the mirror, what it's fixed to, the sensor and lens center kept
    was.mirror = mirror;
    was.sensor_width = kSensorW;
    was.sensor_height = kSensorH;
    TargetOptions options;
    options.ruler_x_mm = kTargetRulerMm * kScaleX;
    options.ruler_y_mm = kTargetRulerMm * kScaleY;
    TargetFit fit;
    std::string why;
    REQUIRE(camera_by_target(was, 1, 720, 450, views, options, fit, why));
    WARN("error " << fit.rms_px << " px; focal " << fit.rig.focal_px << " ± " << fit.focal_spread_px << " px; distance "
                  << fit.distance_mm << " ± " << fit.distance_spread_mm << " mm; azimuth " << fit.azimuth_deg << " ± "
                  << fit.azimuth_spread_deg << "°, elevation " << fit.elevation_deg << " ± " << fit.elevation_spread_deg
                  << "°; head up " << fit.head_up_deg << " ± " << fit.roll_spread_deg << "°; k1 " << fit.rig.k1 << " ± "
                  << fit.k1_spread << "; " << fit.px_per_mm << " px/mm");
    CHECK(fit.distance_measured);
    CHECK(fit.rig.calibration == CameraKnown::Board);
    CHECK(fit.rig.mirror == mirror);
    CHECK(fit.rms_px < 0.3);
    CHECK(fit.view_rms_px.size() == 3);
    CHECK_THAT(fit.rig.focal_px, WithinRel(kFocal, 0.02));
    CHECK(fit.focal_spread_px > 0);
    CHECK(fit.rig.principal_x == 0.0);  // kept
    CHECK(fit.rig.sensor_width == kSensorW);
    CHECK(turn_between(fit.rig, truth) < 0.5);
    CHECK_THAT(fit.distance_mm, WithinAbs(kDistance, 1.5));
    CHECK_THAT(norm(Vec3{.x = fit.rig.x - truth.x, .y = fit.rig.y - truth.y, .z = fit.rig.z - truth.z}), WithinAbs(0.0, 1.5));
    CHECK_THAT(fit.elevation_deg, WithinAbs(-15.0, 0.5));
    CHECK_THAT(fit.azimuth_deg, WithinAbs(0.0, 0.5));
    // At the grid's center (10 mm in front of the eye's center), seen 15° from straight ahead.
    const double truth_px_per_mm = kFocal / (kDistance - kEyeBehind * std::cos(15 * kRadPerDeg));
    CHECK_THAT(fit.px_per_mm, WithinRel(truth_px_per_mm, 0.01));
  }
}

TEST_CASE("the printed target: every view at one position assumes the distance") {
  const CameraRig truth = true_camera(0, false);
  const std::vector<TargetView> views{view(truth, printed_grids()[0], 0, 0.0, 1, 1, 1), view(truth, printed_grids()[0], 0, 0.0, 1, 1, 2)};
  CameraRig was;
  was.mirror = false;
  TargetOptions options;
  options.distance_mm = 60;  // assumed, not the true 60.3 to the page
  TargetFit fit;
  std::string why;
  REQUIRE(camera_by_target(was, 0, kSensorW, kSensorH, views, options, fit, why));
  CHECK_FALSE(fit.distance_measured);
  CHECK(fit.focal_spread_px == 0.0);  // held: assumed
  const double truth_px_per_mm = kFocal / (kDistance - kEyeBehind * std::cos(15 * kRadPerDeg));
  CHECK_THAT(fit.px_per_mm, WithinRel(truth_px_per_mm, 0.02));  // measured all the same
  CHECK(fit.rig.sensor_width == kSensorW);  // the frame's, the rig not saying
}

TEST_CASE("the printed target: swapped cameras, a mirror the rig doesn't say, and mixed grids noticed") {
  const CameraRig left = true_camera(0, false);
  std::string why;
  TargetFit fit;
  CameraRig was;
  was.mirror = false;
  // The camera the source says sees the left eye faces the right one, and sees its grid.
  {
    const std::vector<TargetView> views{view(true_camera(1, false), printed_grids()[0], 1, 0.0)};
    CHECK_FALSE(camera_by_target(was, 0, kSensorW, kSensorH, views, TargetOptions{}, fit, why));
    CHECK_THAT(why, ContainsSubstring("swapped"));
  }
  // The image mirrored, the rig saying it isn't (and the other way).
  {
    const std::vector<TargetView> views{view(true_camera(0, true), printed_grids()[0], 0, 0.0)};
    REQUIRE(views[0].grid.mirrored);
    CHECK(views[0].grid.eye == 0);
    CHECK_FALSE(camera_by_target(was, 0, kSensorW, kSensorH, views, TargetOptions{}, fit, why));
    CHECK_THAT(why, ContainsSubstring("mirrored"));
    CameraRig mirrored = was;
    mirrored.mirror = true;
    const std::vector<TargetView> direct{view(left, printed_grids()[0], 0, 0.0)};
    CHECK_FALSE(camera_by_target(mirrored, 0, kSensorW, kSensorH, direct, TargetOptions{}, fit, why));
    CHECK_THAT(why, ContainsSubstring("Mirror"));
  }
  // A and B in the views of one camera.
  {
    const std::vector<TargetView> views{view(left, printed_grids()[0], 0, 0.0), view(left, printed_grids()[1], 0, 1.0)};
    CHECK_FALSE(camera_by_target(was, 0, kSensorW, kSensorH, views, TargetOptions{}, fit, why));
    CHECK_THAT(why, ContainsSubstring("same grid"));
  }
}

TEST_CASE("the cameras with the printed target: the commands calibrate the cameras, kept and logged") {
  Tracker t;
  REQUIRE(t.load_profile("Basic synthetic eyes, 1000 Hz").empty());  // the synthetic eyes: their cameras exact (typed), the profile's rig
  // The frame held: the synthetic eyes show no grid, so each camera says so.
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 10; }, 5.0));
  const Json held = t.commands().invoke("cameras.target", {{"frames", 3}});
  t.commands().invoke("tracking.stop");
  REQUIRE(held["cameras"].size() == 2);
  CHECK(held["frames"].get<int>() >= 1);
  for (const auto& c : held["cameras"]) {
    CHECK(c.contains("pixels"));
    CHECK(c.value("problem", std::string()) != "");
  }
  // Each camera's views, as cameras.target would give them were the page there: drawn through the
  // synthetic camera itself, grid B (its pixels are larger than the test camera's).
  const Json status = t.calibration_list()["cameras"];
  Json views = Json::array();
  for (const double z : {-1.5, 0.0, 1.5}) {
    Json cams = Json::array();
    for (int c = 0; c < 2; ++c) {
      CameraRig rig = camera_rig(*t.settings().snapshot(), c);
      const int eye = status[static_cast<std::size_t>(c)]["eye"] == "left" ? 0 : 1;
      const Window w{0, 0, rig.sensor_width, rig.sensor_height};
      const auto gray = render(rig, w, printed_grids()[1], eye, z);
      DotGridFound g;
      REQUIRE(find_dot_grid(gray.data(), w.width, w.height, w.width, 0, 0, g));
      INFO("camera " << c << ": " << g.dots.size() << " dots, " << g.pitch_px << " px apart");
      REQUIRE(target_problem(g, rig.mirror, eye).empty());
      cams.push_back({{"camera", c}, {"frames", 1}, {"grid", to_json(g)}});
    }
    views.push_back({{"position_mm", z}, {"cameras", cams}});
  }
  const double exact = camera_rig(*t.settings().snapshot(), 0).focal_px;
  // Calculated: each camera's lens and pose and how well, nothing set.
  const Json fitted = t.commands().invoke("cameras.by_target", {{"views", views}});
  INFO(fitted.dump().substr(0, 600));
  REQUIRE(fitted["results"].size() == 2);
  for (const auto& r : fitted["results"]) {
    CHECK(r.value("error", std::string()).empty());
    CHECK(r["rms_px"].get<double>() < 0.3);
    CHECK_THAT(r["focal_px"].get<double>(), WithinRel(exact, 0.03));
  }
  CHECK(camera_rig(*t.settings().snapshot(), 0).calibration == CameraKnown::Typed);
  // Applied: the rig's settings (the profile's), how they're known, and the log says it.
  const Json applied = t.commands().invoke("cameras.by_target", {{"views", views}, {"apply", true}});
  CHECK(applied["cameras"][0]["calibration"] == "board");
  CHECK(applied["cameras"][1]["calibration"] == "board");
  CHECK_THAT(camera_rig(*t.settings().snapshot(), 0).focal_px, WithinRel(exact, 0.03));
  REQUIRE(t.calibration_list()["rig"]["known"] == true);
  bool logged = false;
  for (const auto& e : t.recent_events()) logged = logged || e.message.find("printed dot grid") != std::string::npos;
  CHECK(logged);
  // The cameras' calibration is a change to the profile in use, like any other (the PI, 2026-11-25): the profile says it has changes not saved, and the
  // calibration is kept by saving the profile, which a fresh tracker loads with the cameras known as they were.
  {
    const Json status = t.commands().invoke("profile.status");
    INFO(status.dump());
    CHECK_FALSE(status["unsaved"].empty());
    const fs::path folder = fs::temp_directory_path() / ("openiris2-test-cameras-" + std::to_string(static_cast<long long>(std::chrono::steady_clock::now().time_since_epoch().count())));
    REQUIRE(t.settings().set("profiles.folder", folder.string()).empty());
    t.save_profile("Cameras by the printed dot grid", "");
    CHECK(t.commands().invoke("profile.status")["unsaved"].empty());
    Tracker again;
    REQUIRE(again.load_profile("Basic synthetic eyes, 1000 Hz").empty());
    CHECK(camera_rig(*again.settings().snapshot(), 0).calibration == CameraKnown::Typed);  // not kept by itself: it is the profile's
    REQUIRE(again.settings().set("profiles.folder", folder.string()).empty());
    for (const auto& problem : again.load_profile("Cameras by the printed dot grid")) UNSCOPED_INFO(problem);
    CHECK(camera_rig(*again.settings().snapshot(), 0).calibration == CameraKnown::Board);
    CHECK(camera_rig(*again.settings().snapshot(), 1).calibration == CameraKnown::Board);
    std::error_code ec;
    fs::remove_all(folder, ec);
  }
  t.commands().invoke("rig.reset", {{"camera", 0}});
  t.commands().invoke("rig.reset", {{"camera", 1}});
}
