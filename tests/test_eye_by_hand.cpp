// The eye model placed by hand (PLUGINS-SPEC 8.8.1) against the rendered eyes' truth: what is drawn
// for placing it against the iris the ray tracer draws, and the gaze a placement gives against the
// line of sight, placed where the truth says the globe is and placed carelessly.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <functional>
#include <random>
#include <string>

#include "openiris/clock.hpp"
#include "openiris/eye_model.hpp"
#include "openiris/rig.hpp"
#include "openiris/tracker.hpp"
#include "openiris/rendered_eye.hpp"

using namespace oi;

namespace {

constexpr double kPi = 3.14159265358979323846;

bool wait_until(const std::function<bool()>& done, double seconds) {
  const double end = now() + seconds;
  while (now() < end) {
    if (done()) return true;
    sleep_until(now() + 0.01);
  }
  return done();
}

/// Where the rendered camera `camera` is, as the calibrations read the rig.
EyeView rendered_view(const RenderedEyeParams& p, int camera, Eye eye) {
  const RenderedRig g = rendered_rig(p, camera);
  CameraRig r;
  r.mirror = g.mirror;
  r.distance = g.distance;
  r.azimuth = g.azimuth;
  r.elevation = g.elevation;
  r.roll = g.roll;
  r.focal_length = g.focal_length;
  r.pixel_size = g.pixel_size;
  return eye_view(r, index(eye), false, p.ipd);
}

/// The model a hand would place on the frame where the eye looks straight ahead, if it put the
/// globe where the truth says it is (moved by `dx` px, its size times `size`): the rig's camera,
/// typical kappa.
EyeGeometry placed_from_truth(const RenderedEyeTruth& straight, const EyeView& view, Eye eye, double dx = 0,
                              double size = 1) {
  EyeGeometry g;
  g.center_x = straight.center_x + dx;
  g.center_y = straight.center_y;
  g.gain = EyePopulation::pupil_distance_mm / (straight.mm_per_px * size);
  g.camera = view.camera_place;
  g.kappa_h = eye == Eye::Left ? EyePopulation::kappa_nasal_deg : -EyePopulation::kappa_nasal_deg;
  return g;
}

}  // namespace

TEST_CASE("rendered eyes: the eye drawn for placing it by hand, and its gaze, against the truth", "[rendered]") {
  RenderedEyeParams p;
  p.motion = 0;
  p.torsion = 0;
  for (const Eye eye : kEyes) {
    const int camera = index(eye);  // one camera per eye: 0 the left, 1 the right
    INFO("eye " << to_string(eye));
    const EyeView view = rendered_view(p, camera, eye);
    const RenderedEyeTruth straight = rendered_eye_truth(p, camera, eye, rendered_eye_looking(eye, 0, 0, 0, p));
    REQUIRE(std::isfinite(straight.center_x));
    REQUIRE(std::isfinite(straight.cornea_x));
    const EyeGeometry g = placed_from_truth(straight, view, eye);
    double worst_gaze = 0, worst_iris = 0, worst_width = 0, straight_width = 0;
    for (double h = -20; h <= 20; h += 10) {
      for (double v = -20; v <= 20; v += 10) {
        const RenderedEyeTruth t = rendered_eye_truth(p, camera, eye, rendered_eye_looking(eye, 0, h, v, p));
        if (!std::isfinite(t.pupil_x) || !std::isfinite(t.iris_x)) continue;
        // The drawn iris, from the globe where it is and the pupil found, against the rendered limbus.
        const EyeDrawing d = eye_drawing(g.center_x, g.center_y, straight.mm_per_px, EyePopulation::pupil_distance_mm,
                                         t.pupil_x, t.pupil_y, 11.7);
        REQUIRE(d.valid);
        const double width = std::abs(2 * std::sqrt(d.limbus_major * d.limbus_minor) - t.iris_diameter) / t.iris_diameter;
        worst_iris = std::max(worst_iris, std::hypot(d.limbus_x - t.iris_x, d.limbus_y - t.iris_y));
        worst_width = std::max(worst_width, width);
        if (h == 0 && v == 0) straight_width = width;
        // The gaze the placement gives, against the line of sight.
        double gh = 0, gv = 0;
        REQUIRE(eye_unproject(g, t.pupil_x, t.pupil_y, gh, gv));
        worst_gaze = std::max(worst_gaze, std::hypot(gh - t.h, gv - t.v));
      }
    }
    // Measured 2026-11-15 (goggles: 70 mm, 10° below, through a mirror), what an orthographic model
    // of a pinhole camera gets wrong when nothing is placed wrong: gaze within 0.74°; the drawn iris's
    // width within 0.4 % looking straight ahead and 8 % at 20° up (30° from the camera's axis), its
    // middle up to 8 px from the limbus's (it sits on the pupil seen through the cornea: the globe
    // doesn't move it).
    WARN("placed from the truth, " << to_string(eye) << ": gaze within " << worst_gaze << "° over ±20°; the drawn iris's width "
                                   << 100 * straight_width << " % off looking straight ahead, " << 100 * worst_width
                                   << " % at worst, its middle within " << worst_iris << " px");
    CHECK(worst_gaze < 1.0);
    CHECK(straight_width < 0.01);
    CHECK(worst_width < 0.10);
    CHECK(worst_iris < 10.0);
  }
}

TEST_CASE("rendered eyes: where placing starts from the glints, against the globe's true center", "[rendered]") {
  // The cornea's center from the glint (P1) and where the light is, the globe 1.2 times the
  // pupil-to-glint vector beyond it (UI-SPEC 5.6's ratio): how far that start is from the true
  // center, for the goggles' one light (off the camera's axis) and a light at the camera.
  for (const RenderedLights lights : {RenderedLights::One, RenderedLights::Coaxial}) {
    RenderedEyeParams p;
    p.motion = 0;
    p.torsion = 0;
    p.lights = lights;
    const RenderedRig rig = rendered_rig(p, 0);
    const EyeView view = rendered_view(p, 0, Eye::Left);
    // Each light from the eye's center, as the rig keeps them (the rendered source's rig_shared()).
    std::vector<Vec3> from_eye;
    for (int k = 0; k < rig.leds; ++k) {
      const auto& l = rig.led[static_cast<std::size_t>(k)];
      const double ch = std::cos(l.azimuth * kPi / 180), sh = std::sin(l.azimuth * kPi / 180);
      const double cv = std::cos(l.elevation * kPi / 180), sv = std::sin(l.elevation * kPi / 180);
      from_eye.push_back({.x = l.distance * cv * ch, .y = -l.distance * cv * sh, .z = l.distance * sv});
    }
    double worst = 0, straight = 0, mm = 0;
    for (double h = -20; h <= 20; h += 10) {
      for (double v = -15; v <= 15; v += 15) {
        const RenderedEyeTruth t = rendered_eye_truth(p, 0, Eye::Left, rendered_eye_looking(Eye::Left, 0, h, v, p));
        std::vector<Point> glints;
        for (int j = 0; j < rig.leds; ++j) {
          const PurkinjeImage& p1 = t.purkinje[static_cast<std::size_t>(j)][0];
          if (p1.visible) glints.push_back({.x = p1.x, .y = p1.y});  // what a tracker finds
        }
        if (glints.empty() || !std::isfinite(t.pupil_x)) continue;
        double cx = 0, cy = 0;
        REQUIRE(globe_from_glints(glints, t.pupil_x, t.pupil_y, from_eye, view.camera_place, view.distance, t.mm_per_px, cx, cy));
        const double off = std::hypot(cx - t.center_x, cy - t.center_y);
        worst = std::max(worst, off);
        if (h == 0 && v == 0) straight = off;
        mm = t.mm_per_px;
      }
    }
    // Measured 2026-11-15: the goggles' one light 0.35 mm looking straight ahead and 0.78 mm over
    // ±20° × ±15°, a light at the camera 0.20 and 0.58 mm (the ratio is a typical eye's; the camera,
    // a pinhole 10° below, seen orthographically past the cornea).
    WARN("lights " << to_string(lights) << ": the globe from the glints within " << straight * mm << " mm of its true center "
                   << "looking straight ahead, " << worst * mm << " mm over ±20° × ±15°");
    CHECK(straight * mm < 0.5);
    CHECK(worst * mm < 1.0);
  }
}

TEST_CASE("rendered eyes: where the lights put P1, against the truth (glints_of_lights)", "[rendered]") {
  // The forward model of globe_from_glints: a typical eye whose pupil and center show where they
  // do, its cornea, and each light's reflection where it faces halfway between the light and the
  // camera. From the true center, and from where the rig says the eye usually is (the camera's
  // pose: the eyes still where the rig puts them); the goggles' one light and a light at the camera.
  for (const RenderedLights lights : {RenderedLights::One, RenderedLights::Coaxial}) {
    RenderedEyeParams p;
    p.motion = 0;
    p.torsion = 0;
    p.lights = lights;
    const RenderedRig rig = rendered_rig(p, 0);
    EyeView view = rendered_view(p, 0, Eye::Left);
    {  // with the sensor's size, the rig gives the camera's pose
      const RenderedRig g = rendered_rig(p, 0);
      CameraRig r;
      r.mirror = g.mirror;
      r.distance = g.distance;
      r.azimuth = g.azimuth;
      r.elevation = g.elevation;
      r.roll = g.roll;
      r.focal_length = g.focal_length;
      r.pixel_size = g.pixel_size;
      r.sensor_width = p.width;
      r.sensor_height = p.height;
      view = eye_view(r, 0, false, p.ipd);
    }
    REQUIRE(view.pose.known);
    Point usual;
    REQUIRE(rig_project(view.pose, view.usual, usual.x, usual.y));
    std::vector<Vec3> from_eye;
    for (int k = 0; k < rig.leds; ++k) {
      const auto& l = rig.led[static_cast<std::size_t>(k)];
      const double ch = std::cos(l.azimuth * kPi / 180), sh = std::sin(l.azimuth * kPi / 180);
      const double cv = std::cos(l.elevation * kPi / 180), sv = std::sin(l.elevation * kPi / 180);
      from_eye.push_back({.x = l.distance * cv * ch, .y = -l.distance * cv * sh, .z = l.distance * sv});
    }
    double worst_true = 0, worst_rig = 0, mm = 0, center_off = 0;
    int n = 0;
    for (double h = -20; h <= 20; h += 10) {
      for (double v = -15; v <= 15; v += 15) {
        const RenderedEyeTruth t = rendered_eye_truth(p, 0, Eye::Left, rendered_eye_looking(Eye::Left, 0, h, v, p));
        if (!std::isfinite(t.pupil_x)) continue;
        const Point pupil{t.pupil_x, t.pupil_y};
        std::vector<Point> from_true, from_rig;
        REQUIRE(glints_of_lights({t.center_x, t.center_y}, pupil, from_eye, view.camera_place, view.distance,
                                 t.mm_per_px, from_true));
        REQUIRE(glints_of_lights(usual, pupil, from_eye, view.camera_place, view.distance, view.mm_per_px, from_rig));
        REQUIRE(from_true.size() == static_cast<std::size_t>(rig.leds));
        center_off = std::max(center_off, std::hypot(usual.x - t.center_x, usual.y - t.center_y) * t.mm_per_px);
        for (int j = 0; j < rig.leds; ++j) {
          const PurkinjeImage& p1 = t.purkinje[static_cast<std::size_t>(j)][0];
          if (!p1.visible) continue;
          const Point& a = from_true[static_cast<std::size_t>(j)];
          const Point& b = from_rig[static_cast<std::size_t>(j)];
          INFO("looking at " << h << ", " << v << ": light " << j);
          REQUIRE(std::isfinite(a.x));
          REQUIRE(std::isfinite(b.x));
          worst_true = std::max(worst_true, std::hypot(a.x - p1.x, a.y - p1.y));
          worst_rig = std::max(worst_rig, std::hypot(b.x - p1.x, b.y - p1.y));
          ++n;
        }
        mm = t.mm_per_px;
      }
    }
    WARN("lights " << to_string(lights) << ": P1 where the lights put it within " << worst_true * mm
                   << " mm of the truth from the true center, " << worst_rig * mm
                   << " mm from the rig's (itself within " << center_off << " mm), over ±20° × ±15° (" << n
                   << " reflections)");
    REQUIRE(n >= 10);
    CHECK(worst_true * mm < 0.5);
    CHECK(worst_rig * mm < 0.8);
  }
}

TEST_CASE("rendered eyes: the eye model placed by hand, through the commands, against the truth", "[rendered]") {
  const std::filesystem::path data =
      std::filesystem::temp_directory_path() / ("openiris2-test-rendered-by-hand-" + std::to_string(std::random_device{}()));
  Tracker t;
  REQUIRE(t.load_profile("Realistic synthetic eyes, one camera per eye").empty());
  auto& set = t.settings();
  REQUIRE(set.set("recording.folder", data.string()).empty());
  REQUIRE(set.set("source.rendered.motion", 0.0).empty());  // still, looking where it's shown
  REQUIRE(set.set("source.rendered.torsion", 0.0).empty());
  for (int c = 0; c < kEyeCount; ++c) t.commands().invoke("rig.reset", {{"camera", c}});
  t.commands().invoke("calibration.set", {{"plugins", Json::array({"gaze.eye_model"})}});
  INFO(Json(t.plugin_problems()).dump());
  REQUIRE(t.plugin_problems().empty());
  t.commands().invoke("tracking.start");
  REQUIRE(wait_until([&] { return t.stats().live_processed > 20; }, 30.0));

  RenderedEyeParams p;
  p.motion = 0;
  p.torsion = 0;
  // The eyes look at a target shown, once 30 frames have come after it (at least 0.6 s): a busy
  // computer renders more slowly than the clock.
  auto look_at = [&](double h, double v) {
    const auto before = t.latest_sample();
    REQUIRE(before);
    const std::uint64_t from = before->info.frame_number + 30;
    const double since = now();
    t.source()->show_target(true, h, v, kFarAway);
    REQUIRE(wait_until([&] {
      const auto s = t.latest_sample();
      return s && s->info.frame_number >= from && now() - since >= 0.6;
    }, 60.0));
  };
  // Placed on a frame where the subject looks at zero, the globe moved by dx px and sized by `size`;
  // then the eyes looking around: the worst error over both eyes.
  auto place_and_look = [&](double dx, double size) {
    look_at(0, 0);
    t.commands().invoke("calibration.start", {{"plugin", "gaze.eye_model"}, {"procedure", "by_hand"}});
    const Json w = t.commands().invoke("calibration.placing");
    REQUIRE(w["images"].size() == 2);
    Json placed = {{"zero", true}};
    for (const Eye eye : kEyes) {
      const RenderedEyeTruth straight = rendered_eye_truth(p, index(eye), eye, rendered_eye_looking(eye, 0, 0, 0, p));
      placed[to_string(eye)] = {{"center", {straight.center_x + dx, straight.center_y}},
                                {"mm_per_px", straight.mm_per_px * size},
                                {"pupil_distance_mm", EyePopulation::pupil_distance_mm},
                                {"kappa_deg", {eye == Eye::Left ? 5.0 : -5.0, 0.0}}};
    }
    t.commands().invoke("calibration.place", {{"placed", placed}});
    const Json st = t.calibration_status();
    INFO(st.dump());
    REQUIRE(st["result"]["ok"] == true);
    double worst = 0;
    for (const auto& [h, v] : std::vector<std::pair<double, double>>{{0, 0}, {15, 0}, {-15, 0}, {0, 12}, {0, -12}, {10, 8}, {-12, -9}}) {
      look_at(h, v);
      const auto s = t.latest_sample();
      REQUIRE(s);
      for (const Eye eye : kEyes) {
        const auto g = s->read<out::GazeAngles>(eye);
        REQUIRE(g.good());
        CHECK(g->basis == gaze_basis::kByHand);
        worst = std::max(worst, std::hypot(g->h - h, g->v - v));
      }
    }
    return worst;
  };
  const double exact = place_and_look(0, 1);
  const double careless_center = place_and_look(5, 1);
  const double careless_size = place_and_look(0, 1.1);
  t.commands().invoke("tracking.stop");
  // Measured 2026-11-15 (the goggles' camera, 0.045 mm per pixel at the pupil): stated in PLUGINS-SPEC
  // 8.8.1's As built.
  WARN("placed by hand with the zero, over ±15°: from the truth within " << exact << "°; the globe 5 px off, "
                                                                         << careless_center << "°; its size 10 % off, "
                                                                         << careless_size << "°");
  CHECK(exact < 1.0);
  CHECK(careless_center > exact);
  CHECK(careless_size > exact);
  std::error_code ec;
  std::filesystem::remove_all(data, ec);
}
