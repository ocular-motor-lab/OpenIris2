// The rig (PLUGINS-SPEC 8.9): each camera's lens, mirror, place and lights, apart from the
// subject. The pixel size at the eye from the lens; a camera that sees both eyes seen from each; the
// sources that know their geometry give it; the profile's, saved and loaded with it; a recording
// keeps its own.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <random>
#include <thread>

#include <nlohmann/json.hpp>

#include "openiris/eye_model.hpp"
#include "openiris/eye_model_fit.hpp"
#include "openiris/eye_places.hpp"
#include "openiris/playback.hpp"
#include "openiris/component_catalog.hpp"
#include "openiris/rig.hpp"
#include "openiris/sample_codec.hpp"
#include "openiris/tracker.hpp"

using namespace oi;
using Catch::Matchers::WithinAbs;
using Json = nlohmann::json;
namespace fs = std::filesystem;

namespace {

fs::path temp_folder(const std::string& name) {
  static std::mt19937_64 rng(std::random_device{}());
  fs::path p = fs::temp_directory_path() / ("openiris2-test-" + name + "-" + std::to_string(rng()));
  fs::create_directories(p);
  return p;
}

bool wait_for(const std::function<bool()>& done, double seconds) {
  const auto end = std::chrono::steady_clock::now() + std::chrono::duration<double>(seconds);
  while (std::chrono::steady_clock::now() < end) {
    if (done()) return true;
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  return done();
}

double number(Tracker& t, const std::string& path) { return t.settings().to_json().at(path).get<double>(); }

}  // namespace

TEST_CASE("rig: the pixel size at the eye comes from the focal length in pixels and the distance to the pupil") {
  CameraRig r;
  r.focal_px = 8 / 6e-3;  // an 8 mm lens on 6 µm pixels
  // 70 mm to the eye's center, the pupil nearer by the eye's pupil distance: a pinhole's scale there.
  CHECK_THAT(r.mm_per_px(70 - 10.4), WithinAbs(0.006 * (70 - 10.4) / 8, 1e-12));
  CHECK_THAT(eye_view(r, Vec3{.x = 0, .y = 0, .z = 0}).mm_per_px, WithinAbs(r.mm_per_px(50 - EyeShape{}.pupil_distance_mm), 1e-12));
  // A source that knows its images' scale.
  CameraRig s;
  s.focal_px = CameraRig::focal_px_for(0.0693, 40);
  CHECK_THAT(s.mm_per_px(40), WithinAbs(0.0693, 1e-12));
  CHECK_THAT(eye_view(default_camera_rig(0, 0.07), 0).mm_per_px, WithinAbs(0.07, 1e-12));
  // The rig's lights read back as written: mm from the point between the eyes, where each points (yaw and pitch, as a camera's) and its beam; a rig has
  // as many as rig.lights says, and the settings of the others count for nothing.
  Settings lit;
  declare_rig_shared(lit);
  const std::vector<RigLight> two = {RigLight{.x = 40, .y = 14, .z = 24, .yaw = 165, .pitch = -20, .beam = 37},
                                     RigLight{.x = 40, .y = -46, .z = 24, .yaw = -165, .pitch = -20, .beam = 30}};
  CHECK(lit.load_json(rig_lights_values(two), ChangeOrigin::Code).empty());
  CHECK(rig_shared(*lit.snapshot()).lights == two);
  CHECK_FALSE(lit.set(light_rig_prefix(2) + "beam", Value{90.0}, ChangeOrigin::Code).empty());  // a beam of 1 to 89 degrees
  CHECK_FALSE(lit.set(light_rig_prefix(2) + "beam", Value{0.0}, ChangeOrigin::Code).empty());
  CHECK_FALSE(lit.set(kRigLights, Value{std::int64_t{kMaxLights + 1}}, ChangeOrigin::Code).empty());  // the room the glints have
  CHECK(lit.set(kRigLights, Value{std::int64_t{1}}, ChangeOrigin::Code).empty());
  CHECK(rig_shared(*lit.snapshot()).lights == std::vector<RigLight>{two[0]});
  CHECK(rig_lights(rig_lights_values(two)) == two);
  CHECK(is_light_rig_path("rig.light1.x"));
  CHECK_FALSE(is_light_rig_path("rig.lights"));
  CHECK_FALSE(is_camera_rig_path("rig.light1.x"));
}

TEST_CASE("rig: the screen's distance is kept from the eyes' centers and shown from the cornea's tip: 600 mm by default") {
  // The head's frame and the math are built on the centers of rotation; what can be measured is the cornea's tip, 13.5 mm in front of the typical eye's.
  CHECK(typical_cornea_tip_mm() == EyeShape{}.apex_mm());
  CHECK_THAT(typical_cornea_tip_mm(), Catch::Matchers::WithinAbs(13.5, 1e-9));
  CHECK_THAT(kDefaultDisplayDistanceMm - typical_cornea_tip_mm(), Catch::Matchers::WithinAbs(600.0, 1e-9));
  Settings s;
  declare_rig_shared(s);
  for (int c = 0; c < 2; ++c) declare_camera_rig(s, c);
  const int i = s.index_of(kRigScreenDistance);
  REQUIRE(i >= 0);
  const auto descriptors = s.descriptors();
  const ParamDesc& d = descriptors[static_cast<std::size_t>(i)];
  CHECK_THAT(d.shown_offset, Catch::Matchers::WithinAbs(typical_cornea_tip_mm(), 1e-12));
  CHECK(std::get<double>(d.default_value) == kDefaultDisplayDistanceMm);
  // The cameras' and the lights' x are shown from the same point, so the numbers on the cards agree with the drawing's axes.
  for (int c = 0; c < 2; ++c) {
    const int ix = s.index_of(camera_rig_prefix(c) + "x");
    REQUIRE(ix >= 0);
    CHECK_THAT(descriptors[static_cast<std::size_t>(ix)].shown_offset, Catch::Matchers::WithinAbs(typical_cornea_tip_mm(), 1e-12));
    const int iy = s.index_of(camera_rig_prefix(c) + "y");
    REQUIRE(iy >= 0);
    CHECK(descriptors[static_cast<std::size_t>(iy)].shown_offset == 0.0);  // only the forward one
  }
  // The declaration says so to every client, and reads back the same.
  const nlohmann::json j = describe(d);
  CHECK_THAT(j.at("shown_offset").get<double>(), Catch::Matchers::WithinAbs(typical_cornea_tip_mm(), 1e-12));
  CHECK_THAT(param_from_json(j).shown_offset, Catch::Matchers::WithinAbs(typical_cornea_tip_mm(), 1e-12));
}

TEST_CASE("rig: a light points as a camera does, and a light added by hand is aimed at the nearer eye") {
  // Yaw 180 and pitch 0 face the subject: toward -x; yaw + turns to the subject's right (+y), pitch + up (-z).
  RigLight l;
  CHECK_THAT(light_axis(l).x, WithinAbs(-1, 1e-12));
  l.yaw = 90;
  CHECK_THAT(light_axis(l).y, WithinAbs(1, 1e-12));
  l.yaw = 180;
  l.pitch = 30;
  CHECK_THAT(light_axis(l).z, WithinAbs(-0.5, 1e-12));
  // Aimed at a point: its axis passes through it.
  const Vec3 target{.x = 0, .y = -31.5, .z = 0};
  const RigLight aimed = light_aimed_at(40, -46, 24, target);
  const Vec3 axis = light_axis(aimed);
  const double dx = target.x - 40, dy = target.y + 46, dz = target.z - 24, n = std::sqrt(dx * dx + dy * dy + dz * dz);
  CHECK_THAT(axis.x, WithinAbs(dx / n, 1e-9));
  CHECK_THAT(axis.y, WithinAbs(dy / n, 1e-9));
  CHECK_THAT(axis.z, WithinAbs(dz / n, 1e-9));
  CHECK(aimed.beam == kDefaultLightBeamDeg);
  // One added by hand: at the nearer of the eyes' usual pupils (the left eye is at -y).
  for (const double y : {-40.0, 40.0}) {
    const RigLight added = light_aimed_at_nearest_eye(35, y, 16);
    const Vec3 eye = aim_place(y < 0 ? AimAt::LeftEye : AimAt::RightEye);
    const Vec3 a = light_axis(added);
    const double ex = eye.x - 35, ey = eye.y - y, ez = eye.z - 16, en = std::sqrt(ex * ex + ey * ey + ez * ez);
    CHECK_THAT(a.x, WithinAbs(ex / en, 1e-9));
    CHECK_THAT(a.y, WithinAbs(ey / en, 1e-9));
    CHECK_THAT(a.z, WithinAbs(ez / en, 1e-9));
  }
}

TEST_CASE("rig: a light reaches an eye when the eye is within its beam; an eye's lights are those, in the rig's order") {
  // One light aimed at each eye from in front of it, and one aimed at the point between the eyes from far away.
  const std::vector<RigLight> lights = {light_aimed_at(40, -40, 10, aim_place(AimAt::LeftEye)), light_aimed_at(40, 40, 10, aim_place(AimAt::RightEye)),
                                        light_aimed_at(300, 0, 80, aim_place(AimAt::Between))};
  CHECK(light_angle_to(lights[0], aim_place(AimAt::LeftEye)) < 1e-6);  // aimed at it
  CHECK(light_angle_to(lights[0], aim_place(AimAt::RightEye)) > 45.0);
  CHECK(lights_reaching(lights, 0) == std::vector<int>{0, 2});  // the left eye: its own light and the far one; the right eye's light is outside its beam
  CHECK(lights_reaching(lights, 1) == std::vector<int>{1, 2});
  // The beam is the edge: the angle where the intensity is half.
  std::vector<RigLight> edge = {lights[0]};
  const double angle = light_angle_to(edge[0], usual_eye_places()[1]);  // the eye's center, where the rig expects it
  edge[0].beam = angle - 0.1;
  CHECK(lights_reaching(edge, 1).empty());
  edge[0].beam = angle + 0.1;
  CHECK(lights_reaching(edge, 1) == std::vector<int>{0});
  // None, and the numbers are the lights' own, not their order among those that reach: the first light of the right eye above is light 1.
  CHECK(lights_reaching({}, 0).empty());
  CHECK(lights_reaching(lights, 1).front() == 1);
}

TEST_CASE("rig: what predicts an eye's glints (the fit, the calibrations) takes the lights that reach that eye, the set the glint step looks for (D531)") {
  const std::vector<RigLight> lights = {light_aimed_at(40, -40, 10, aim_place(AimAt::LeftEye)), light_aimed_at(40, 40, 10, aim_place(AimAt::RightEye)),
                                        light_aimed_at(300, 0, 80, aim_place(AimAt::Between))};
  // The lights themselves, in the rig's order, are those lights_reaching numbers.
  for (const int eye : {0, 1}) {
    const std::vector<int> numbers = lights_reaching(lights, eye);
    const std::vector<RigLight> own = reaching_lights(lights, eye);
    REQUIRE(own.size() == numbers.size());
    for (std::size_t n = 0; n < own.size(); ++n) CHECK(own[n] == lights[static_cast<std::size_t>(numbers[n])]);
  }
  CHECK(reaching_lights({}, 0).empty());
  // The fit's lights for an eye: the right eye's light is not one of the left eye's.
  Rig rig;
  rig.cameras.resize(1);
  rig.shared.lights = lights;
  rig.cameras[0].lights = lights;
  EyeView view = eye_view(rig.camera(0), 0);
  view.camera = 0;
  EyeView right_view = eye_view(rig.camera(0), 1);
  right_view.camera = 0;
  const Pose head;
  const std::vector<Vec3> left = eye_fit::lights_for(rig, 0, view, head, view.rig_camera);
  const std::vector<Vec3> right = eye_fit::lights_for(rig, 1, right_view, head, view.rig_camera);
  CHECK(left.size() == 2);   // lights 1 and 3
  CHECK(right.size() == 2);  // lights 2 and 3
  CHECK_THAT(left[0].y, WithinAbs(-40, 1e-9));
  CHECK_THAT(right[0].y, WithinAbs(40, 1e-9));
  // No light reaches the eye: a light at the camera, as with no lights.
  rig.cameras[0].lights = {lights[1]};
  rig.shared.lights = {lights[1]};
  CHECK(eye_fit::lights_for(rig, 0, view, head, view.rig_camera).size() == 1);
}

TEST_CASE("rig: a rig has at most kMaxLights lights, the room the glints have, each declared like a camera's pose") {
  Settings s;
  declare_rig_shared(s);
  const auto last = light_rig_prefix(kMaxLights);
  CHECK(s.index_of(last + "beam") >= 0);
  CHECK(s.index_of(light_rig_prefix(kMaxLights + 1) + "x") < 0);
  CHECK(s.index_of(light_rig_prefix(0) + "x") < 0);  // numbered from 1, as the glints' columns are
  // The same declared parts as a camera's pose: a place of x, y, z and angles of yaw, pitch, with the place pointing at the angles (the interface's Aim row).
  const auto descriptors = s.descriptors();
  const ParamDesc& x = descriptors[static_cast<std::size_t>(s.index_of(light_rig_prefix(1) + "x"))];
  REQUIRE(x.group);
  CHECK(x.group->kind == GroupKind::Place);
  CHECK(x.group->aim == light_rig_prefix(1) + "angles");
  const ParamDesc& yaw = descriptors[static_cast<std::size_t>(s.index_of(light_rig_prefix(1) + "yaw"))];
  REQUIRE(yaw.group);
  CHECK(yaw.group->kind == GroupKind::Angles);
  CHECK(yaw.group->path == x.group->aim);
  declare_camera_rig(s, 0);
  const auto with_camera = s.descriptors();  // a copy: Settings gives them by value
  const ParamDesc& cx = with_camera[static_cast<std::size_t>(s.index_of(camera_rig_prefix(0) + "x"))];
  REQUIRE(cx.group);
  CHECK(cx.group->kind == GroupKind::Place);
  CHECK(cx.group->aim == camera_rig_prefix(0) + "angles");
  CHECK(cx.shown_offset == x.shown_offset);  // both are shown from the same point
}

TEST_CASE("rig: the interface's aim options are angles: what they fill in, and which one stored angles read as") {
  const Vec3 at{.x = 40, .y = -46, .z = 24};
  // Each option is the yaw and pitch that point from the place at the typical head's left eye, right eye, or the point between the eyes.
  const EyePlaces usual = usual_eye_places();
  CHECK(aim_place(AimAt::LeftEye).y == usual[0].y);
  CHECK(aim_place(AimAt::RightEye).y == usual[1].y);
  CHECK(aim_place(AimAt::Between).x == EyeShape{}.pupil_distance_mm);  // the pupils', as a camera facing an eye aims
  CHECK(aim_place(AimAt::LeftEye).x == EyeShape{}.pupil_distance_mm);
  for (const AimAt target : {AimAt::LeftEye, AimAt::RightEye, AimAt::Between}) {
    const AimAngles a = aim_angles(at, aim_place(target));
    // What is stored is these two numbers, and reading them back finds the option, also when they were written rounded or a turn apart.
    CHECK(aim_target_of(at, a.yaw, a.pitch) == target);
    CHECK(aim_target_of(at, std::round(a.yaw * 100) / 100, std::round(a.pitch * 100) / 100) == target);
    CHECK(aim_target_of(at, a.yaw - 360, a.pitch) == target);
  }
  // Another angle is a custom one, and so is the same angle from another place (moving the light changes what it points at).
  const AimAngles left = aim_angles(at, aim_place(AimAt::LeftEye));
  CHECK_FALSE(aim_target_of(at, left.yaw + 3, left.pitch).has_value());
  CHECK_FALSE(aim_target_of({.x = 40, .y = 0, .z = 24}, left.yaw, left.pitch).has_value());
  // Nearer: a light on the left of the head is at the left eye, one on the right at the right eye.
  CHECK(nearer_eye({.x = 35, .y = -40, .z = 16}) == AimAt::LeftEye);
  CHECK(nearer_eye({.x = 35, .y = 40, .z = 16}) == AimAt::RightEye);
  // A camera facing an eye (camera_facing, what a camera starts as) reads as that option, and its aim is the same computation.
  for (const int eye : {0, 1, 2}) {
    const CameraRig r = default_camera_rig(eye);
    const AimAt want = eye == 0 ? AimAt::LeftEye : eye == 1 ? AimAt::RightEye : AimAt::Between;
    CHECK(aim_target_of({.x = r.x, .y = r.y, .z = r.z}, r.yaw, r.pitch) == want);
  }
  const CameraRig below = camera_facing(CameraRig{}, usual_eye_places()[0], 70, 20, -15);
  CHECK(aim_target_of({.x = below.x, .y = below.y, .z = below.z}, below.yaw, below.pitch) == AimAt::LeftEye);
  CHECK(aim_target_of({.x = CameraRig{}.x, .y = CameraRig{}.y, .z = CameraRig{}.z}, CameraRig{}.yaw, CameraRig{}.pitch) == AimAt::Between);
  // Facing the target from where it is: the angles a camera has with no direction (180 and 0).
  const AimAngles here = aim_angles(aim_place(AimAt::Between), aim_place(AimAt::Between));
  CHECK(here.yaw == 180);
  CHECK(here.pitch == 0);
}

TEST_CASE("rig: a camera's pose, seen from each eye: its own side and distance (PLUGINS-SPEC 8.14)") {
  // On the midline, 550 mm from the point between the eyes, 15° below, facing it: as the rendered
  // eyes' camera for both eyes, a 30 mm lens on 5.5 µm pixels.
  CameraRig r = camera_facing(CameraRig{}, Vec3{.x = 0, .y = 0, .z = 0}, 550, 0, -15);
  r.focal_px = 30 / 5.5e-3;
  CHECK_THAT(r.x, WithinAbs(550 * std::cos(15 * kRadPerDeg), 1e-9));
  CHECK_THAT(r.z, WithinAbs(550 * std::sin(15 * kRadPerDeg), 1e-9));  // 15° below: +z
  CHECK_THAT(std::abs(r.yaw), WithinAbs(180, 1e-9));  // facing the subject
  CHECK(r.pitch > 0);  // looking up at the eyes
  const EyeView left = eye_view(r, 0);
  const EyeView right = eye_view(r, 1);
  // From the left eye (to the head's left), the camera is to the subject's right; from the right eye, left.
  CHECK(left.camera_place.azimuth > 3);
  CHECK_THAT(right.camera_place.azimuth, WithinAbs(-left.camera_place.azimuth, 1e-9));
  CHECK_THAT(left.distance, WithinAbs(std::sqrt(550.0 * 550.0 + 31.5 * 31.5), 1e-6));
  CHECK_THAT(left.camera_place.elevation, WithinAbs(-14.97, 0.05));
  CHECK_THAT(left.mm_per_px, WithinAbs(0.0055 * (left.distance - 10.4) / 30, 1e-12));
  // A camera facing the left eye, 550 mm in front of it: the shift in its pose.
  const CameraRig on_left = camera_facing(r, Vec3{.x = 0, .y = -31.5, .z = 0}, 550, 0, -15);
  CHECK_THAT(on_left.y, WithinAbs(-31.5, 1e-9));
  const EyeView one = eye_view(on_left, 0);
  CHECK_THAT(one.distance, WithinAbs(550, 1e-9));
  CHECK_THAT(one.camera_place.azimuth, WithinAbs(0, 1e-9));
  CHECK_THAT(one.camera_place.elevation, WithinAbs(-15, 1e-9));
}

TEST_CASE("rig: the built-in profiles carry the geometry of their camera type") {
  Tracker t;
  // The synthetic eyes: through a mirror, 150 px per unit sine of a 10.4 mm pupil sphere.
  REQUIRE(t.load_profile("Basic synthetic eyes, 1000 Hz").empty());
  const CameraRig synthetic = camera_rig(*t.settings().snapshot(), 0);
  CHECK(synthetic.mirror);
  CHECK(synthetic.head_fixed);
  CHECK_THAT(eye_view(synthetic, 0).mm_per_px, WithinAbs(10.4 / 150, 1e-9));  // 50 mm in front of the left eye
  // The rendered goggles: through a hot mirror, 70 mm, 10° below, an 8 mm lens on 6 µm pixels.
  REQUIRE(t.load_profile("Realistic synthetic eyes, one camera per eye").empty());
  const CameraRig goggles = camera_rig(*t.settings().snapshot(), 0);
  CHECK(goggles.mirror);
  CHECK(goggles.head_fixed);
  CHECK_THAT(eye_view(goggles, 0).camera_place.elevation, WithinAbs(-10, 1e-9));
  CHECK_THAT(eye_view(goggles, 0).mm_per_px, WithinAbs(0.0447, 0.0005));
  // Its lights are the rig's: one LED by each eye's camera, head-fixed, in front of the eyes.
  const RigShared lights = rig_shared(*t.settings().snapshot());
  REQUIRE(lights.lights.size() == 2);
  CHECK(lights.lights_head_fixed);
  for (const auto& l : lights.lights) CHECK(l.x > 20);
  CHECK(lights.lights[0].y * lights.lights[1].y < 0);  // one by each eye
  // The DPI camera's bench (the DPI plugin's rendered profile): facing the eye, on the world.
  REQUIRE(t.load_profile("Synthetic DPI rig (realistic)").empty());
  const CameraRig dpi = camera_rig(*t.settings().snapshot(), 0);
  CHECK_FALSE(dpi.mirror);
  CHECK_FALSE(dpi.head_fixed);
  // At the eye it faces (the nearer).
  const EyeView l = eye_view(dpi, 0), r = eye_view(dpi, 1);
  CHECK_THAT((l.distance < r.distance ? l : r).mm_per_px, WithinAbs(0.0255, 0.0005));
  CHECK_FALSE(rig_shared(*t.settings().snapshot()).lights_head_fixed);
}

TEST_CASE("rig: what the cameras share is the profile's, and a preview shows what a camera would see") {
  const std::vector<RigLight> two_lights = {RigLight{.x = 45, .y = 30, .z = -20}, RigLight{.x = 45, .y = -30, .z = -20}};
  {
    Tracker t;
    CHECK(t.settings().load_json(rig_lights_values(two_lights), ChangeOrigin::Ui).empty());
    CHECK(rig_shared(*t.settings().snapshot()).lights.size() == 2);
    const auto changes = t.unsaved_changes();
    CHECK(std::find(changes.begin(), changes.end(), std::string(kRigLights)) != changes.end());
    t.commands().invoke("rig.reset");  // as the profile has it: none
    CHECK(rig_shared(*t.settings().snapshot()).lights.empty());
    CHECK(t.settings().load_json(rig_lights_values(two_lights), ChangeOrigin::Ui).empty());
  }
  Tracker t;
  CHECK(rig_shared(*t.settings().snapshot()).lights.empty());  // nothing kept on this computer

  // The rendered goggles' camera on the left eye, drawn with the rig as it is: Le Grand's eye, its
  // dark pupil, the sclera bright.
  t.load_profile("Realistic synthetic eyes, one camera per eye");
  const Json preview = t.commands().invoke("rig.preview", {{"camera", 0}, {"width", 160}});
  const int w = preview["width"].get<int>(), h = preview["height"].get<int>();
  CHECK(w == 160);
  CHECK(h == 120);  // the sensor's 4:3
  const auto pixels = base64_decode(preview["pixels"].get<std::string>());
  REQUIRE(pixels.size() == static_cast<std::size_t>(w * h));
  const auto [lo, hi] = std::minmax_element(pixels.begin(), pixels.end());
  CHECK(*lo < 50);   // the pupil
  CHECK(*hi > 150);  // the sclera, a glint
  CHECK(preview["by"] == "Realistic synthetic eyes");
  // A camera that sees no eye has nothing to draw.
  t.settings().set("rig.camera0.sees", "scene");
  CHECK_THROWS_AS(t.commands().invoke("rig.preview", {{"camera", 0}}), CommandError);
}

TEST_CASE("rig: the profile's, saved and loaded with it; where a profile gives none, the declared default (PLUGINS-SPEC 8.15)") {
  const fs::path dir = temp_folder("rig-profiles");
  {
    Tracker t;
    t.settings().set("profiles.folder", dir.string());
    // An edit by a person (a command: a remote's or an interface's): an unsaved change of the profile.
    t.commands().invoke("settings.set", {{"path", "rig.camera0.x"}, {"value", 62.0}});
    const auto changes = t.unsaved_changes();
    CHECK(std::find(changes.begin(), changes.end(), std::string("rig.camera0.x")) != changes.end());
    // The rig the settings say, in their snapshot; whether every camera is known is listed for the interfaces (PLUGINS-SPEC 8.14).
    const Json listed = t.calibration_list();
    CHECK(listed["rig"].contains("known"));
    CHECK_FALSE(listed["rig"].contains("origin"));
    CHECK_FALSE(listed.contains("given"));
    CHECK(t.settings().snapshot()->rig().camera(0).x == 62.0);
    // Saved with the profile.
    t.save_profile("Mine", "");
    {
      std::ifstream saved(dir / "Mine.json");
      CHECK(Json::parse(saved)["settings"]["rig.camera0.x"] == 62.0);
    }
    // A profile with no value for it: the declared default.
    t.load_profile("Basic synthetic eyes, 250 Hz, noisy");
    CHECK(number(t, "rig.camera0.x") == 50.0);
    // Loaded with it.
    t.load_profile("Mine");
    CHECK(number(t, "rig.camera0.x") == 62.0);
    CHECK(number(t, "rig.camera1.x") == 50.0);  // the synthetic eyes' own, as saved
    // What reset goes back to is the profile's (UI-SPEC 4, Rig): settings.describe and
    // profile.status give it.
    t.commands().invoke("settings.set", {{"path", "rig.camera0.x"}, {"value", 70.0}});
    CHECK(t.profile_value("rig.camera0.x") == 62.0);
    CHECK(t.profile_values()["rig.camera0.x"] == 62.0);
    t.commands().invoke("settings.reset", {{"path", "rig.camera0.x"}});
    CHECK(number(t, "rig.camera0.x") == 62.0);
    t.commands().invoke("settings.set", {{"path", "rig.camera0.x"}, {"value", 70.0}});
    t.commands().invoke("rig.reset", {{"camera", 0}});
    CHECK(number(t, "rig.camera0.x") == 62.0);
  }
  {
    Tracker t;  // another program, the same computer: nothing kept on it
    CHECK(number(t, "rig.camera0.x") == 50.0);
  }
  std::error_code ec;
  fs::remove_all(dir, ec);
}

TEST_CASE("rig: a recording plays with the rig it was recorded with, and the cameras' comes back") {
  const fs::path data = temp_folder("rig-recording");
  std::string folder;
  {
    Tracker t;
    t.settings().set("source.cameras.synthetic.frame_rate", 250.0);
    t.settings().set("recording.folder", data.string());
    t.settings().set("rig.camera0.x", 58.0);  // for this run only (not kept)
    t.commands().invoke("tracking.start");
    folder = t.commands().invoke("recording.start", {{"name", "r"}}).at("folder").get<std::string>();
    REQUIRE(wait_for([&] { return t.stats().recorder.framesets_written > 30; }, 5.0));
    t.commands().invoke("tracking.stop");
  }
  Tracker t;
  CHECK(number(t, "rig.camera0.x") == 50.0);
  t.commands().invoke("playback.open", {{"path", folder}});
  CHECK(number(t, "rig.camera0.x") == 58.0);
  t.close_playback();
  CHECK(number(t, "rig.camera0.x") == 50.0);
  std::error_code ec;
  fs::remove_all(data, ec);
}

TEST_CASE("rig: the cameras don't change while recording, and do while tracking (PLUGINS-SPEC 8.7, decision 2)") {
  const fs::path data = temp_folder("rig-locked");
  Tracker t;
  t.settings().set("source.cameras.synthetic.frame_rate", 250.0);
  t.settings().set("recording.folder", data.string());
  t.commands().invoke("tracking.start");
  // Tracking: the Cameras stage works, and the rig changes.
  CHECK(t.settings().set("rig.camera0.x", 55.0).empty());
  t.commands().invoke("recording.start", {{"name", "locked"}});
  // Recording: the rig's settings are refused, whoever asks, and the cameras aren't calibrated.
  CHECK(t.settings().set("rig.camera0.x", 56.0) == "rig.camera0.x can't change while recording or calibrating");
  CHECK_FALSE(t.settings().set("rig.screen.distance", 700.0).empty());
  CHECK_THROWS_AS(t.commands().invoke("cameras.by_iris", {{"cameras", Json::array()}}), CommandError);
  CHECK_THROWS_AS(t.commands().invoke("cameras.by_target", {{"views", Json::array()}}), CommandError);
  CHECK(number(t, "rig.camera0.x") == 55.0);
  t.commands().invoke("recording.stop");
  CHECK(t.settings().set("rig.camera0.x", 56.0).empty());
  t.commands().invoke("tracking.stop");
  std::error_code ec;
  fs::remove_all(data, ec);
}

TEST_CASE("rig: the settings' snapshot holds the rig, decoded again only when a rig setting changes (PLUGINS-SPEC 8.14)") {
  Tracker t;
  REQUIRE(t.load_profile("Basic synthetic eyes, 250 Hz, noisy").empty());
  // No source output and no input to connect: steps read the rig from the snapshot.
  const Json outputs = t.source_contract()["outputs"];
  CHECK_FALSE(std::any_of(outputs.begin(), outputs.end(), [](const Json& o) {
    const OutputDef* def = OutputCatalog::instance().find(o["id"].get<std::string>());
    return def != nullptr && def->kind == OutputKind::Model;  // no model of the cameras
  }));
  // A part per camera, the lights copied into each.
  REQUIRE(t.settings().load_json(rig_lights_values({RigLight{.x = 40, .y = -14, .z = -24}, RigLight{.x = 40, .y = 46, .z = -24}}), ChangeOrigin::Code).empty());
  const auto first = t.settings().snapshot();
  const Rig& rig = first->rig();
  REQUIRE(rig.cameras.size() == 2);
  for (const auto& c : rig.cameras) {
    REQUIRE(c.lights.size() == 2);
    CHECK(c.lights[1].y == 46.0);
  }
  CHECK(rig.shared.lights.size() == 2);
  // The same rig in the next snapshot while no rig setting changes.
  t.settings().set("recording.participant", std::string("P01"));
  const auto second = t.settings().snapshot();
  CHECK(second->version() > first->version());
  CHECK(second->rig_ptr() == first->rig_ptr());
  // Made again when a camera's setting changes.
  t.settings().set("rig.camera1.x", 55.0);
  const auto third = t.settings().snapshot();
  CHECK(third->rig_ptr() != first->rig_ptr());
  CHECK(third->rig().camera(1).x == 55.0);
  CHECK(third->rig().camera(0).x == rig.camera(0).x);
  // Not a model: clearing the calibration leaves the rig as it is.
  t.commands().invoke("models.reset", Json::object());
  CHECK(t.settings().snapshot()->rig_ptr() == third->rig_ptr());
}

TEST_CASE("rig: the calibrations that show targets declare that they read the rig, and wait for the cameras to be known") {
  Tracker t;
  for (const char* id : {"oi.gaze.eye_model", "oi.gaze.regression"}) {
    const Json p = describe_components(id);
    REQUIRE(p.size() == 1);
    INFO(id);
    REQUIRE(p[0].contains("rig"));
    CHECK_FALSE(p[0]["rig"]["note"].get<std::string>().empty());
    CHECK(p[0]["rig"]["needs_known"] == true);  // its procedures wait until every camera says how it's known
    for (const auto& proc : p[0]["procedures"]) {
      for (const auto& in : proc["inputs"]) CHECK(in["id"] != "targets");  // the targets are the procedure's own
    }
  }
}

TEST_CASE("rig: a camera's mounting rotation is a setting, kept by the rig, and shown with the camera's image") {
  oi::Settings s;
  oi::declare_camera_rig(s, 0);
  oi::CameraRig r;
  CHECK(r.rotation == 0);
  r.rotation = 270;
  oi::set_camera_rig(s, 0, r, oi::ChangeOrigin::Code);
  CHECK(oi::camera_rig(*s.snapshot(), 0).rotation == 270);
  CHECK(s.set(oi::camera_rig_prefix(0) + "rotation", oi::Value{std::string("45")}) != "");  // only the four mountings
  const auto& d = s.snapshot()->desc(s.index_of(oi::camera_rig_prefix(0) + "rotation"));
  CHECK(d.with_image);
  CHECK(s.snapshot()->desc(s.index_of(oi::camera_rig_prefix(0) + "mirror")).with_image);
  CHECK_FALSE(s.snapshot()->desc(s.index_of(oi::camera_rig_prefix(0) + "roll")).with_image);  // the calibration's, not the mounting's
  oi::CameraRig back;
  REQUIRE(oi::from_json(oi::to_json(r), back));
  CHECK(back.rotation == 270);
  nlohmann::json bad = oi::to_json(r);
  bad["rotation"] = 45;
  CHECK_FALSE(oi::from_json(bad, back));
}

TEST_CASE("rig: the lights change while tracking; a fit on the glints is forgotten when a person changes them, a fit on the pupil is not") {
  Tracker t;
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 20; }, 10.0));
  // Live (the PI, 2026-11-25): two lights where one was, while frames come.
  const std::vector<RigLight> pair = {RigLight{.x = 35, .y = 40, .z = -16}, RigLight{.x = 35, .y = -40, .z = -16}};
  CHECK(t.settings().load_json(rig_lights_values(pair), ChangeOrigin::Code).empty());
  CHECK(t.settings().snapshot()->rig().shared.lights.size() == 2);
  CHECK(t.settings().set("rig.lights_fixed_to", Value{std::string("world")}, ChangeOrigin::Code).empty());
  CHECK_FALSE(t.settings().snapshot()->rig().shared.lights_head_fixed);
  auto eye_model_with = [&](const char* input) {
    Model m;
    m.id = out::EyeModel::kId;
    m.values = {{"left", {{"input", input}}}, {"right", {{"input", input}}}};
    t.models().set(m);
  };
  // Fitted on the pupil alone: it doesn't depend on the lights.
  eye_model_with("pupil");
  CHECK(t.settings().load_json(rig_lights_values({pair[0]}), ChangeOrigin::Ui).empty());
  CHECK(t.models().get(out::EyeModel::kId));
  // Fitted on the pupil-to-glint vector, made with the other lights: forgotten, said in the events.
  eye_model_with("pupil-glint");
  CHECK(t.settings().load_json(rig_lights_values(pair), ChangeOrigin::Ui).empty());
  CHECK_FALSE(t.models().get(out::EyeModel::kId));
  // A source's own change (Code) isn't a person's: nothing is forgotten.
  eye_model_with("pupil-glint");
  CHECK(t.settings().load_json(rig_lights_values({pair[0]}), ChangeOrigin::Code).empty());
  CHECK(t.models().get(out::EyeModel::kId));
  t.commands().invoke("tracking.stop");
}

TEST_CASE("settings: a simulator's world is flagged and sectioned, its camera's own controls are not (the Rig keeps them folded)") {
  Tracker t;
  t.commands().invoke("source.set", {{"type", "oi.cameras.rendered"}});
  const Json described = t.commands().invoke("settings.describe");
  auto find = [&](const std::string& path) {
    for (const auto& s : (described.is_array() ? described : described.at("settings"))) {
      if (s.value("path", "") == path) return s;
    }
    return Json();
  };
  for (const char* world : {"source.cameras.rendered.noise", "source.cameras.rendered.kappa", "source.cameras.rendered.head_x", "source.cameras.rendered.ipd", "source.cameras.rendered.lashes"}) {
    INFO(world);
    const Json s = find(world);
    REQUIRE(s.is_object());
    CHECK(s.value("simulation", false));
    CHECK_FALSE(s.value("section", std::string()).empty());
  }
  CHECK(find("source.cameras.rendered.noise")["section"] == "Image");
  CHECK(find("source.cameras.rendered.kappa")["section"] == "Subject's eye");
  CHECK(find("source.cameras.rendered.lashes")["section"] == "Look");
  for (const char* device : {"source.cameras.rendered.camera0.exposure", "source.cameras.rendered.camera0.gain", "source.cameras.rendered.camera0.roi.x"}) {
    INFO(device);
    const Json s = find(device);
    REQUIRE(s.is_object());
    CHECK_FALSE(s.value("simulation", false));
  }
  // The population is the subject's, one setting: the renderer has none of its own.
  CHECK(find("source.cameras.rendered.population").is_null());
  CHECK(find("subject.population").is_object());
}

TEST_CASE("a camera's Aim: the eye chosen is on its optical axis, whatever its roll, and the angles read back as the choice") {
  // Two cameras on the sides of the face, as a FLIR system has them (yaw about 180 faces the subject), one rolled.
  const double places[2][4] = {{70, -60, 25, 0}, {70, 60, 25, 30}};  // x, y, z, roll
  for (const auto& p : places) {
    for (const AimAt target : {AimAt::LeftEye, AimAt::RightEye, AimAt::Between}) {
      const Vec3 from{.x = p[0], .y = p[1], .z = p[2]};
      const AimAngles a = aim_angles(from, aim_place(target));
      CameraRig rig;
      rig.x = p[0], rig.y = p[1], rig.z = p[2];
      rig.yaw = a.yaw, rig.pitch = a.pitch, rig.roll = p[3];
      CHECK(aim_target_of(from, a.yaw, a.pitch) == target);
      // In the camera's frame (x right, y down, z forward) the place is straight ahead: on the principal point, in front.
      const Vec3 in_camera = inverse(rig_from_camera(rig))(aim_place(target));
      CHECK_THAT(in_camera.x, WithinAbs(0.0, 1e-6));
      CHECK_THAT(in_camera.y, WithinAbs(0.0, 1e-6));
      CHECK(in_camera.z > 0);
    }
  }
  // Which is which: the left eye is the subject's, at -y, from either side.
  CHECK(aim_target_of({.x = 70, .y = -60, .z = 25}, aim_angles({.x = 70, .y = -60, .z = 25}, aim_place(AimAt::LeftEye)).yaw,
                      aim_angles({.x = 70, .y = -60, .z = 25}, aim_place(AimAt::LeftEye)).pitch) == AimAt::LeftEye);
}
