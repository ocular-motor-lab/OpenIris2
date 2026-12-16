// The eye model placed by hand (PLUGINS-SPEC 8.8.1) against the rendered eyes' truth: what is drawn
// for placing it (the live overlay's drawing) against the iris the ray tracer draws, and the gaze a placement gives against the
// line of sight, placed where the truth says the globe is and placed carelessly.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <functional>
#include <random>
#include <string>

#include "rig_support.hpp"
#include "openiris/clock.hpp"
#include "openiris/euler.hpp"
#include "openiris/eye_model.hpp"
#include "openiris/eye_population.hpp"
#include "openiris/rig.hpp"
#include "openiris/simulated_subject.hpp"
#include "openiris/tracker.hpp"
#include "openiris/rendered_eye.hpp"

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

/// Where the rendered camera `camera` is, as the calibrations read the rig.
EyeView rendered_view(const RenderedEyeParams& p, int camera, Eye eye) {
  CameraRig r = rendered_camera_rig(p, camera);
  r.sensor_width = r.sensor_height = 0;  // as the rig reads without the sensor's size
  return eye_view(r, index(eye));
}

/// The model a hand would place on the frame where the eye looks straight ahead, if it put the
/// globe where the truth says it is (moved by `dx` px, its size times `size`): the rig's camera,
/// typical alpha.
EyeGeometry placed_from_truth(const RenderedEyeTruth& straight, const EyeView& view, Eye eye, double dx = 0,
                              double size = 1) {
  EyeGeometry g;
  g.center_x = straight.center_x + dx;
  g.center_y = straight.center_y;
  g.gain = EyeShape{}.pupil_distance_mm / (straight.mm_per_px * size);
  g.camera = view.camera_place;
  g.alpha_h = typical_alpha_h_deg(index(eye));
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
    // What placing by hand draws, the eye model through the camera as the live overlay has it
    // (eye_in_image), placed where the truth says the globe is: the default eye at the rendered eye's
    // center, through the rendered camera.
    Eye3D model;
    model.rest_center = rendered_subject_eye(p, eye);
    model.camera = rig_camera(rendered_camera_rig(p, camera));
    model.alpha_h = typical_alpha_h_deg(index(eye));
    double worst_gaze = 0, worst_iris = 0, worst_width = 0, straight_width = 0;
    int drawn = 0, hidden = 0;  // with an iris drawn; none (the eye turned too far)
    double straight_ratio = 0;  // the drawn iris's width over the rendered limbus's, looking straight ahead
    for (double h = -20; h <= 20; h += 10) {
      for (double v = -20; v <= 20; v += 10) {
        const RenderedEyeTruth t = rendered_eye_truth(p, camera, eye, rendered_eye_looking(eye, 0, h, v, p));
        if (!std::isfinite(t.pupil_x) || !std::isfinite(t.iris_x)) continue;
        // The drawn iris, turned to the rendered eye's optical axis, against the rendered limbus.
        EyeInImage d;
        REQUIRE(eye_in_image(model, eye_orientation(line_of_sight(t.optical_axis, model.alpha_h, 0.0, 0.0), 0.0), d));
        // The gaze the placement gives, against the line of sight.
        double gh = 0, gv = 0;
        REQUIRE(eye_unproject(g, t.pupil_x, t.pupil_y, gh, gv));
        worst_gaze = std::max(worst_gaze, std::hypot(gh - t.h, gv - t.v));
        if (!std::isfinite(d.iris.major)) {
          ++hidden;
          continue;
        }
        ++drawn;
        const double width = std::abs(std::sqrt(d.iris.major * d.iris.minor) - t.iris_diameter) / t.iris_diameter;
        worst_iris = std::max(worst_iris, std::hypot(d.iris.center.x - t.iris_x, d.iris.center.y - t.iris_y));
        worst_width = std::max(worst_width, width);
        if (h == 0 && v == 0) straight_width = width, straight_ratio = std::sqrt(d.iris.major * d.iris.minor) / t.iris_diameter;
      }
    }
    WARN("placed from the truth, " << to_string(eye) << ": gaze within " << worst_gaze << "° over ±20°; the drawn iris's width "
                                   << 100 * straight_width << " % off looking straight ahead, " << 100 * worst_width
                                   << " % at worst (straight ahead " << straight_ratio << " of the limbus), its middle within "
                                   << worst_iris << " px; drawn on " << drawn << " of "
                                   << drawn + hidden << " gazes");
    // The iris drawn is the limbus, white to white, as the rendered eye's truth has it (PLUGINS-SPEC
    // 8.13): measured 2026-11-22 (goggles: 70 mm, 10° below, through a mirror), its width within
    // 0.003 % and its middle within 0.001 px of the rendered limbus's at every gaze. Until then the
    // edge drawn was the one torsion reads to (the limbus over the cornea's magnification, refracted),
    // at 0.935 of the limbus's width: the edge no image shows went.
    CHECK(drawn >= 20);
    CHECK(worst_gaze < 1.0);
    CHECK_THAT(straight_ratio, Catch::Matchers::WithinAbs(1.0, 1e-3));
    CHECK(worst_width < 1e-3);
    CHECK(worst_iris < 0.01);
  }
}

TEST_CASE("rendered eyes: where placing starts from the glints, against the globe's true center", "[rendered]") {
  // The globe where its eye in 3D (the default shape, on the camera's ray at the rig's depth) shows
  // the pupil found and the first glint (P1) where they are (globe_from_glint): how far that start
  // is from the true center, for the goggles' one light (off the camera's axis), a light at the
  // camera and one far to the side.
  for (const RenderedLights lights : {RenderedLights::One, RenderedLights::Coaxial, RenderedLights::Custom}) {
   for (const Eye eye : kEyes) {
    const int camera = index(eye);  // one camera per eye
    INFO(to_string(eye) << " eye, lights " << to_string(lights));
    RenderedEyeParams p;
    p.motion = 0;
    p.torsion = 0;
    p.lights = lights;
    if (lights == RenderedLights::Custom) {  // one light far to the side and below, seen through the mirror
      p.cameras[static_cast<std::size_t>(camera)].leds = 1;
      p.cameras[static_cast<std::size_t>(camera)].led[0] = {.azimuth = 40.0, .elevation = -20.0, .distance = 60.0};
    }
    const RenderedRig rig = rendered_rig(p, camera);
    // The eye as placing puts it: its center on the camera's ray through a point of the image, at
    // the depth where the rig puts the eye (the rendered subject's there), seen through the rig's lens.
    const EyeView view = eye_view(rendered_camera_rig(p, camera), index(eye));
    REQUIRE(view.rig_camera.lens.known);
    const Camera& cam = view.rig_camera;
    const double depth = dot(view.place - cam.position(), cam.forward());
    auto place = [&](const Point& c, Eye3D& out) {
      out = Eye3D{.rest_center = {}, .shape = {}, .alpha_h = 0.0, .alpha_v = 0.0, .camera = cam};
      const Vec3 ray = cam.frame_from_camera.turn(cam.lens.ray(c.x, c.y));
      out.rest_center = cam.position() + (depth / dot(ray, cam.forward())) * ray;
      return true;
    };
    // Each light from the eye's center, as the rig keeps them (`rendered_rig_shared`).
    std::vector<Vec3> from_eye;
    for (int k = 0; k < rig.leds; ++k) {
      const auto& l = rig.led[static_cast<std::size_t>(k)];
      from_eye.push_back(l.distance * direction_of_angles(l.azimuth, l.elevation));
    }
    double worst = 0, straight = 0, mm = 0;
    int refused = 0, tried = 0;  // a start the glint's model can't give: placing starts straight ahead
    for (double h = -20; h <= 20; h += 10) {
      for (double v = -15; v <= 15; v += 15) {
        const RenderedEyeTruth t = rendered_eye_truth(p, camera, eye, rendered_eye_looking(eye, 0, h, v, p));
        // The first glint: the nearest light's reflection (P1), what a tracker finds first.
        const PurkinjeImage& p1 = t.purkinje[0][0];
        if (!p1.visible || !std::isfinite(t.pupil_x)) continue;
        Point c;
        ++tried;
        if (!globe_from_glint({p1.x, p1.y}, {t.pupil_x, t.pupil_y}, &from_eye.front(), place, c)) {
          ++refused;
          continue;
        }
        const double off = std::hypot(c.x - t.center_x, c.y - t.center_y);
        worst = std::max(worst, off);
        if (h == 0 && v == 0) straight = off;
        mm = t.mm_per_px;
      }
    }
    // Measured 2026-11-21: the goggles' one light 0.013 mm looking straight ahead and 0.12 mm over
    // ±20° × ±15°, a light at the camera 0.015 and 0.13 mm, a light far aside (40° right, 20° down)
    // 0.015 and 0.12 mm, each eye (on the eye model through the lens; was 0.35 and 0.78 mm from a
    // typical eye's ratio seen orthographically). Looking far from the light aside, 65° to 74° off
    // the eye's axis, its reflection would be off the model's cornea: no start on 3 and 1 of the
    // 15 frames (placing then starts straight ahead).
    WARN(to_string(eye) << " eye, lights " << to_string(lights) << ": the globe from the first glint within "
                        << straight * mm << " mm of its true center looking straight ahead, " << worst * mm
                        << " mm over ±20° × ±15°, no start on " << refused << " of " << tried << " frames");
    CHECK(straight * mm < 0.05);
    CHECK(worst * mm < 0.3);
    // With the conic cornea (D619) its cap is 44.5° of the normal (48.6° for the sphere): the goggles' light and the one at the camera lose their glint on 1 of the 15
    // frames, the corner of the range, and placing starts straight ahead there too.
    CHECK(refused <= (lights == RenderedLights::Custom ? tried / 3 : 1));
   }
  }
}

TEST_CASE("rendered eyes: where the lights put P1, against the truth (eye_glint)", "[rendered]") {
  // Where the glint stage looks for P1 (PLUGINS-SPEC 8.5.3): the eye in 3D whose pupil shows where it
  // does, and each light's reflection on its cornea by the law of reflection. The eye where the
  // truth puts it, and where the rig says eyes usually are (the subject's head 2 mm off it); the
  // goggles' one light and a light at the camera.
  for (const RenderedLights lights : {RenderedLights::One, RenderedLights::Coaxial}) {
    RenderedEyeParams p;
    p.motion = 0;
    p.torsion = 0;
    p.lights = lights;
    p.head_y = -2.0;  // 2 mm to the left
    const RenderedRig rig = rendered_rig(p, 0);
    const EyeView view = eye_view(rendered_camera_rig(p, 0), 0);  // with the sensor's size: the camera's pose
    REQUIRE(view.rig_camera.lens.known);
    const Eye3D on_rig{.rest_center = view.place, .shape = {}, .alpha_h = 0.0, .alpha_v = 0.0, .camera = view.rig_camera};
    Eye3D truth = on_rig;
    truth.rest_center = rendered_subject_eye(p, Eye::Left);
    std::vector<Vec3> from_eye;
    for (int k = 0; k < rig.leds; ++k) {
      const auto& l = rig.led[static_cast<std::size_t>(k)];
      from_eye.push_back(l.distance * direction_of_angles(l.azimuth, l.elevation));
    }
    // P1 of light `k` on `eye`, its pupil at (px, py); NaN where it doesn't show.
    auto p1_of = [&](const Eye3D& eye, double px, double py, int k) {
      Vec3 axis;
      Point g;
      if (!eye_pupil_axis(eye, px, py, axis) || !eye_glint(eye, axis, eye.rest_center + from_eye[static_cast<std::size_t>(k)], g.x, g.y)) {
        return Point{};
      }
      return g;
    };
    double worst_true = 0, worst_rig = 0, mm = 0;
    int n = 0, beyond = 0;  // beyond: the pupil beyond the rig's eye, which then predicts nothing
    for (double h = -20; h <= 20; h += 10) {
      for (double v = -15; v <= 15; v += 15) {
        const RenderedEyeTruth t = rendered_eye_truth(p, 0, Eye::Left, rendered_eye_looking(Eye::Left, 0, h, v, p));
        if (!std::isfinite(t.pupil_x)) continue;
        for (int j = 0; j < rig.leds; ++j) {
          const PurkinjeImage& p1 = t.purkinje[static_cast<std::size_t>(j)][0];
          if (!p1.visible) continue;
          const Point a = p1_of(truth, t.pupil_x, t.pupil_y, j), b = p1_of(on_rig, t.pupil_x, t.pupil_y, j);
          INFO("looking at " << h << ", " << v << ": light " << j);
          REQUIRE(std::isfinite(a.x));
          worst_true = std::max(worst_true, std::hypot(a.x - p1.x, a.y - p1.y));
          if (std::isfinite(b.x)) {
            worst_rig = std::max(worst_rig, std::hypot(b.x - p1.x, b.y - p1.y));
          } else {
            ++beyond;
          }
          ++n;
        }
        mm = t.mm_per_px;
      }
    }
    WARN("lights " << to_string(lights) << ": P1 by reflection within " << worst_true * mm
                   << " mm of the truth on the true eye, " << worst_rig * mm << " mm on the rig's, "
                   << norm(truth.rest_center - on_rig.rest_center) << " mm off it (" << beyond
                   << " beyond it), over ±20° × ±15° (" << n << " reflections)");
    REQUIRE(n >= 10);
    CHECK(beyond <= n / 10);
    // On the true eye, within the pupil's refraction (the pupil seen through the cornea, read as on
    // its sphere); on the rig's, a reflection moves less than the cornea that makes it: within 0.55 of
    // the eye's misplacement (0.40 and 0.43 of it before the cornea and the lens were aspheric, 0.47 and 0.52
    // after, D619: the reflection on a prolate cornea follows a displaced eye a little less).
    CHECK(worst_true * mm < 0.5);
    CHECK(worst_rig * mm < 0.55 * norm(truth.rest_center - on_rig.rest_center));
  }
}

TEST_CASE("rendered eyes: the eye model placed by hand, through the commands, against the truth", "[rendered]") {
  const std::filesystem::path data =
      std::filesystem::temp_directory_path() / ("openiris2-test-rendered-by-hand-" + std::to_string(std::random_device{}()));
  Tracker t;
  REQUIRE(t.load_profile("Realistic synthetic eyes, one camera per eye").empty());
  auto& set = t.settings();
  REQUIRE(set.set("recording.folder", data.string()).empty());
  REQUIRE(set.set("source.cameras.rendered.motion", 0.0).empty());  // still, looking where it's shown
  REQUIRE(set.set("source.cameras.rendered.torsion", 0.0).empty());
  t.commands().invoke("calibration.set", {{"steps", Json::array({"oi.gaze.eye_model"})}});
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
    t.source()->subject()->look_at({h, v}, kFarAway);
    REQUIRE(wait_until([&] {
      const auto s = t.latest_sample();
      return s && s->info.frame_number >= from && now() - since >= 0.6;
    }, 60.0));
  };
  // Placed on a frame where the subject looks at zero, the globe moved by dx px and sized by `size`;
  // then the eyes looking around: the worst error over both eyes.
  auto place_and_look = [&](double dx, double size) {
    look_at(0, 0);
    t.commands().invoke("calibration.start", {{"component", "oi.gaze.eye_model"}, {"procedure", "by_hand"}});
    const Json w = t.commands().invoke("calibration.placing");
    REQUIRE(w["images"].size() == 2);
    Json placed = {{"zero", true}};
    for (const Eye eye : kEyes) {
      const RenderedEyeTruth straight = rendered_eye_truth(p, index(eye), eye, rendered_eye_looking(eye, 0, 0, 0, p));
      placed[to_string(eye)] = {{"center", {straight.center_x + dx, straight.center_y}},
                                {"mm_per_px", straight.mm_per_px * size},
                                {"shape", eye_shape_json(EyeShape{})},
                                {"alpha_deg", {eye == Eye::Left ? 5.0 : -5.0, 0.0}}};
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
        const auto g = s->read<out::EyeAngles>(eye);
        REQUIRE(g.good());
        CHECK(t.models().get("oi/eye/model")->values[to_string(eye)]["basis"] == "by_hand");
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
  // The eye's depth is the rig's, held (a calibration holds the depth: PLUGINS-SPEC 8.5.3, 8.11), so a size drawn wrong no longer moves the eye
  // along its ray, and gaze, from the pupil through the model's own shape, is as right as with the exact size.
  CHECK(std::abs(careless_size - exact) < 0.05);
  std::error_code ec;
  std::filesystem::remove_all(data, ec);
}

TEST_CASE("rendered eyes: Calibrate by hand starts at the globe in the realistic profile, from what it finds", "[rendered]") {
  // As the app runs it: the profile's rig (its lights both goggles' LEDs, each eye seeing only its
  // own), and the glints the tracker finds (P1 first, other reflections after it). The start, from
  // the first glint and the nearest light, sized by the iris found on the frame (its shape the
  // profile's eye model's), is where the globe is, for both eyes.
  Tracker t;
  REQUIRE(t.load_profile("Realistic synthetic eyes, one camera per eye").empty());
  t.commands().invoke("tracking.start", {{"pacing", "as_fast_as_possible"}});
  REQUIRE(wait_until([&] { return t.stats().live_processed > 60; }, 30.0));  // the steps settled
  t.commands().invoke("calibration.start", {{"component", "oi.gaze.eye_model"}, {"procedure", "by_hand"}});
  const Json w = t.commands().invoke("calibration.placing");
  auto* source = dynamic_cast<RenderedEyeSource*>(t.source());
  REQUIRE(source);
  const RenderedEyeParams p = source->params();
  const auto frame = w["frame"].get<std::uint64_t>();
  for (const Eye eye : kEyes) {
    INFO(to_string(eye) << " eye: " << w["placing"]["eyes"][to_string(eye)].dump());
    const Json& e = w["placing"]["eyes"][to_string(eye)];
    const auto state = source->state(index(eye), eye, frame);
    REQUIRE(state);
    const RenderedEyeTruth truth = rendered_eye_truth(p, index(eye), eye, *state);
    CHECK(e["from"] == "the first glint and the rig's nearest light, sized by the iris");
    CHECK(e["iris_from"] == "found on this frame");
    WARN(to_string(eye) << " eye: the iris found " << e["iris_px"].get<double>() << " px wide straight ahead; on this frame "
                        << truth.iris_diameter << " px (" << e["iris_points"].size() << " steps)");
    const double off = std::hypot(e["start"]["center"][0].get<double>() - truth.center_x,
                                  e["start"]["center"][1].get<double>() - truth.center_y);
    WARN(to_string(eye) << " eye: Calibrate by hand starts " << off * truth.mm_per_px << " mm from the globe's center ("
                        << e["glints"].size() << " glints found)");
    CHECK(off * truth.mm_per_px < 1.0);  // within the glints' model's reach over ±20° (0.8 mm)
  }
  // How the start shows before it's applied (calibration.preview): per eye the eye as Apply would
  // place it and its turn by the frame's pupil, which the interface draws as the eye mark does
  // (eye_in_image): its center where the start put it, the iris drawn.
  Json placed = Json::object();
  for (const Eye eye : kEyes) {
    const Json& start = w["placing"]["eyes"][to_string(eye)]["start"];
    placed[to_string(eye)] = {{"center", start["center"]}, {"mm_per_px", start["mm_per_px"]}, {"shape", start["shape"]},
                              {"alpha_deg", start["alpha_deg"]}};
  }
  const Json shown = t.commands().invoke("calibration.preview", {{"placed", placed}});
  for (const Eye eye : kEyes) {
    const Json& s = shown["eyes"][to_string(eye)];
    INFO(to_string(eye) << " eye: " << s.dump());
    Eye3D placed_eye;
    REQUIRE(s.contains("eye"));
    REQUIRE(eye_3d_from_model(s["eye"], placed_eye));
    REQUIRE(s["orientation"].size() == 4);
    const Quaternion q{.w = s["orientation"][0], .x = s["orientation"][1], .y = s["orientation"][2], .z = s["orientation"][3]};
    EyeInImage drawn;
    REQUIRE(eye_in_image(placed_eye, q, drawn));
    CHECK(std::hypot(drawn.center.x - placed[to_string(eye)]["center"][0].get<double>(),
                     drawn.center.y - placed[to_string(eye)]["center"][1].get<double>()) < 1e-3);
    CHECK(drawn.iris_arcs >= 1);
    CHECK(drawn.iris.major > 0);
  }
  t.commands().invoke("calibration.stop");
  t.commands().invoke("tracking.stop");
}

TEST_CASE("Calibrate by hand: the globe's size is its radius, the cornea's center following; the pixel size cannot size it once the iris's width is set") {
  // The shape: the globe's radius sets the cornea's center (as for a kind of eye), the cornea's radius and the pupil's place behind the limbus as they were.
  const EyeShape typical = EyePopulations::instance().find("le-grand")->shape();
  const double iris_mm = kTypicalIrisMm;
  const double radius = EyeShape::globe_radius_mm(typical.cornea_offset_mm, typical.cornea_radius_mm, iris_mm);
  for (const double factor : {0.94, 1.0, 1.05}) {
    INFO("globe radius times " << factor);
    const EyeShape sized = typical.with_globe_radius(iris_mm, radius * factor);
    CHECK_THAT(EyeShape::globe_radius_mm(sized.cornea_offset_mm, sized.cornea_radius_mm, iris_mm), Catch::Matchers::WithinAbs(radius * factor, 1e-9));
    CHECK(sized.cornea_radius_mm == typical.cornea_radius_mm);
    CHECK_THAT(EyeShape::limbus_depth_mm(sized.cornea_offset_mm, sized.cornea_radius_mm, iris_mm) - sized.pupil_distance_mm,
               Catch::Matchers::WithinAbs(EyeShape::limbus_depth_mm(typical.cornea_offset_mm, typical.cornea_radius_mm, iris_mm) - typical.pupil_distance_mm, 1e-9));
  }
  // No such eye: unchanged (a globe no wider than the iris).
  CHECK(typical.with_globe_radius(iris_mm, 0.5 * iris_mm).cornea_offset_mm == typical.cornea_offset_mm);

  // Through the commands, on a frame held: with the iris's width in the image set, a different pixel size (the eye nearer or farther, as dragging the globe's
  // edge once did) draws the globe as wide as before, its iris at the width set; a shape with another globe radius draws it that much wider.
  Tracker t;
  test::use_rig_of_source(t);  // the rig is the profile's: this test's source draws with its own
  t.commands().invoke("calibration.set", {{"steps", Json::array({"oi.gaze.eye_model"})}});
  t.commands().invoke("pipeline.set", {{"eye", {"oi.pupil_approx.blob", "oi.pupil.centroid"}}});
  t.commands().invoke("tracking.start");
  REQUIRE(wait_until([&] { return t.stats().live_processed > 100; }, 10.0));
  t.commands().invoke("calibration.start", {{"component", "oi.gaze.eye_model"}, {"procedure", "by_hand"}});
  const Json w = t.commands().invoke("calibration.placing");
  const Json& start = w["placing"]["eyes"]["left"]["start"];
  const double mm_per_px = start["mm_per_px"].get<double>();
  auto globe_width = [&](double pixel_size, const Json& shape) {
    Json placed = Json::object();
    placed["left"] = {{"center", start["center"]}, {"mm_per_px", pixel_size}, {"shape", shape}, {"alpha_deg", start["alpha_deg"]}, {"iris_px", iris_mm / mm_per_px}};
    const Json shown = t.commands().invoke("calibration.preview", {{"placed", placed}});
    const Json& s = shown["eyes"]["left"];
    INFO(s.dump());
    Eye3D eye;
    REQUIRE(s.contains("eye"));
    REQUIRE(eye_3d_from_model(s["eye"], eye));
    REQUIRE(s["orientation"].size() == 4);
    const Quaternion q{.w = s["orientation"][0], .x = s["orientation"][1], .y = s["orientation"][2], .z = s["orientation"][3]};
    EyeInImage drawn;
    REQUIRE(eye_in_image(eye, q, drawn));
    return std::pair{drawn.globe.major, drawn.iris.major};
  };
  EyeShape shape;
  REQUIRE(eye_shape_from_json(start["shape"], shape));
  const auto [base_globe, base_iris] = globe_width(mm_per_px, start["shape"]);
  const auto [near_globe, near_iris] = globe_width(mm_per_px / 1.15, start["shape"]);
  const auto [far_globe, far_iris] = globe_width(mm_per_px * 1.15, start["shape"]);
  const double radius_now = EyeShape::globe_radius_mm(shape.cornea_offset_mm, shape.cornea_radius_mm, iris_mm);
  const auto [big_globe, big_iris] = globe_width(mm_per_px, eye_shape_json(shape.with_globe_radius(iris_mm, radius_now * 1.06)));
  const auto [small_globe, small_iris] = globe_width(mm_per_px, eye_shape_json(shape.with_globe_radius(iris_mm, radius_now * 0.94)));
  WARN("globe " << base_globe << " px, iris " << base_iris << "; pixel size nearer: " << near_globe << ", " << near_iris << "; farther: " << far_globe << ", "
       << far_iris << "; globe radius +6%: " << big_globe << ", " << big_iris << "; -6%: " << small_globe << ", " << small_iris);
  // The pixel size does nothing to the globe drawn (what once pinned it); the globe's radius sizes it, the iris staying where the hand set it.
  CHECK_THAT(near_globe, Catch::Matchers::WithinRel(base_globe, 0.005));
  CHECK_THAT(far_globe, Catch::Matchers::WithinRel(base_globe, 0.005));
  CHECK_THAT(big_globe, Catch::Matchers::WithinRel(base_globe * 1.06, 0.02));
  CHECK_THAT(small_globe, Catch::Matchers::WithinRel(base_globe * 0.94, 0.02));
  for (const double iris : {near_iris, far_iris, big_iris, small_iris}) CHECK_THAT(iris, Catch::Matchers::WithinAbs(base_iris, 0.5));
  t.commands().invoke("calibration.stop");
  t.commands().invoke("tracking.stop");
}
