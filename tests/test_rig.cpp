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
  // The rig's lights read back as written: mm from the point between the eyes.
  std::vector<RigLight> lights;
  REQUIRE(parse_lights("40 14 24; 40 -46 24", lights));
  REQUIRE(lights.size() == 2);
  CHECK(lights[1].y == -46);
  CHECK(lights_text(lights) == "40 14 24; 40 -46 24");
  CHECK_FALSE(parse_lights("1 2", lights));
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

TEST_CASE("rig: sources that know their geometry give it") {
  Tracker t;
  // The synthetic eyes: through a mirror, 150 px per unit sine of a 10.4 mm pupil sphere.
  const CameraRig synthetic = camera_rig(*t.settings().snapshot(), 0);
  CHECK(synthetic.mirror);
  CHECK(synthetic.head_fixed);
  CHECK_THAT(eye_view(synthetic, 0).mm_per_px, WithinAbs(10.4 / 150, 1e-9));  // 50 mm in front of the left eye
  // The rendered goggles: through a hot mirror, 70 mm, 10° below, an 8 mm lens on 6 µm pixels.
  t.load_profile("Realistic synthetic eyes, one camera per eye");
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
  // The DPI camera's bench (the rendered source's DPI setup): facing the eye, on the world.
  t.commands().invoke("settings.set", {{"path", "source.rendered.setup"}, {"value", "dpi"}});
  t.commands().invoke("settings.set", {{"path", "source.rendered.lights"}, {"value", "one"}});
  t.commands().invoke("source.rendered");  // the source again, with that setup's rig
  const CameraRig dpi = camera_rig(*t.settings().snapshot(), 0);
  CHECK_FALSE(dpi.mirror);
  CHECK_FALSE(dpi.head_fixed);
  // At the eye it faces (the nearer).
  const EyeView l = eye_view(dpi, 0), r = eye_view(dpi, 1);
  CHECK_THAT((l.distance < r.distance ? l : r).mm_per_px, WithinAbs(0.0255, 0.0005));
  CHECK_FALSE(rig_shared(*t.settings().snapshot()).lights_head_fixed);
}

TEST_CASE("rig: what the cameras share is the profile's, and a preview shows what a camera would see") {
  {
    Tracker t;
    t.commands().invoke("settings.set", {{"path", kRigLights}, {"value", "45 30 -20; 45 -30 -20"}});
    CHECK(rig_shared(*t.settings().snapshot()).lights.size() == 2);
    const auto changes = t.unsaved_changes();
    CHECK(std::find(changes.begin(), changes.end(), std::string(kRigLights)) != changes.end());
    t.commands().invoke("rig.reset");  // as the profile has it: none
    CHECK(rig_shared(*t.settings().snapshot()).lights.empty());
    t.commands().invoke("settings.set", {{"path", kRigLights}, {"value", "45 30 -20; 45 -30 -20"}});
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

TEST_CASE("rig: the profile's, saved and loaded with it; where a profile gives none, the source's (PLUGINS-SPEC 8.9)") {
  const fs::path dir = temp_folder("rig-profiles");
  {
    Tracker t;
    t.settings().set("profiles.folder", dir.string());
    // An edit by a person (a command: a remote's or an interface's): an unsaved change of the profile.
    t.commands().invoke("settings.set", {{"path", "rig.camera0.x"}, {"value", 62.0}});
    const auto changes = t.unsaved_changes();
    CHECK(std::find(changes.begin(), changes.end(), std::string("rig.camera0.x")) != changes.end());
    // The rig the settings say, in their snapshot; where it came from is listed for the interfaces
    // (PLUGINS-SPEC 8.14): the profile's.
    const Json listed = t.calibration_list();
    CHECK(listed["rig"]["origin"] == "the profile's");
    CHECK_FALSE(listed.contains("given"));
    CHECK(t.settings().snapshot()->rig().camera(0).x == 62.0);
    // Saved with the profile.
    t.save_profile("Mine", "");
    {
      std::ifstream saved(dir / "Mine.json");
      CHECK(Json::parse(saved)["settings"]["rig.camera0.x"] == 62.0);
    }
    // A profile with no rig of its own: the source's.
    t.load_profile("Basic synthetic eyes, 250 Hz, noisy");
    CHECK(number(t, "rig.camera0.x") == 50.0);
    CHECK(t.calibration_list()["rig"]["origin"] == "the source's");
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
    t.settings().set("source.synthetic.frame_rate", 250.0);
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
  t.settings().set("source.synthetic.frame_rate", 250.0);
  t.settings().set("recording.folder", data.string());
  t.commands().invoke("tracking.start");
  // Tracking: the Cameras stage works, and the rig changes.
  CHECK(t.settings().set("rig.camera0.x", 55.0).empty());
  t.commands().invoke("recording.start", {{"name", "locked"}});
  // Recording: the rig's settings are refused, whoever asks, and the cameras aren't calibrated.
  CHECK(t.settings().set("rig.camera0.x", 56.0) == "rig.camera0.x can't change while recording");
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
  CHECK_FALSE(std::any_of(outputs.begin(), outputs.end(), [](const Json& o) { return o["id"] == "oi/model/camera"; }));
  // A part per camera, the lights copied into each.
  t.settings().set(kRigLights, std::string("40 -14 -24; 40 46 -24"));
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
  for (const char* id : {"gaze.eye_model", "gaze.pupil"}) {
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

TEST_CASE("rig: the lights are the rendered setup's that was chosen before tracking started, the desk's after the goggles' and back",
          "[rendered]") {
  // What the cameras share (the lights) can only change while idle. Starting syncs the rig while idle; once it is starting the
  // lights were refused and a changed setup kept the old ones (2026-11-23 to 2026-11-25: the desk's grid was fitted with the goggles'
  // lights, 35 mm from the eye instead of 480, and its slip and gaze followed wrong). Nothing is rendered or waited for here.
  Tracker t;
  REQUIRE(t.load_profile("Realistic synthetic eyes, one camera per eye").empty());
  std::vector<std::vector<RigLight>> seen;
  for (const char* setup : {"goggles", "desk", "goggles"}) {
    INFO(setup);
    t.commands().invoke("settings.set", {{"path", "source.rendered.setup"}, {"value", setup}});
    for (const int camera : {0, 1}) t.commands().invoke("rig.reset", {{"camera", camera}});  // each camera's own pose: not the lights
    t.commands().invoke("tracking.start", {{"pacing", "as_fast_as_possible"}});
    const auto want = t.source()->rig_shared();
    REQUIRE(want);
    REQUIRE_FALSE(want->lights.empty());
    const RigShared got = rig_shared(*t.settings().snapshot());
    REQUIRE(got.lights.size() == want->lights.size());
    for (std::size_t i = 0; i < got.lights.size(); ++i) {
      CHECK_THAT(got.lights[i].x, WithinAbs(want->lights[i].x, 1e-6));
      CHECK_THAT(got.lights[i].y, WithinAbs(want->lights[i].y, 1e-6));
      CHECK_THAT(got.lights[i].z, WithinAbs(want->lights[i].z, 1e-6));
    }
    CHECK(got.lights_head_fixed == want->lights_head_fixed);
    seen.push_back(got.lights);
    t.commands().invoke("tracking.stop");
  }
  // The setups' lights are not the same ones: goggles' at the eyes (about 35 mm), the desk's by its cameras (about 430 mm).
  CHECK(seen[1].front().x > seen[0].front().x + 100.0);
  CHECK(seen[2].front().x == seen[0].front().x);
}

TEST_CASE("rig: the lights change while tracking; a fit on the glints is forgotten when a person changes them, a fit on the pupil is not") {
  Tracker t;
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 20; }, 10.0));
  // Live (the PI, 2026-11-25): two lights where one was, while frames come.
  CHECK(t.settings().set("rig.lights", Value{std::string("35 40 -16; 35 -40 -16")}, ChangeOrigin::Code).empty());
  CHECK(t.settings().snapshot()->rig().shared.lights.size() == 2);
  CHECK(t.settings().set("rig.lights_fixed_to", Value{std::string("world")}, ChangeOrigin::Code).empty());
  CHECK_FALSE(t.settings().snapshot()->rig().shared.lights_head_fixed);
  auto eye_model_with = [&](const char* input) {
    Model m;
    m.id = out::ModelEye::kId;
    m.values = {{"left", {{"input", input}}}, {"right", {{"input", input}}}};
    t.models().set(m);
  };
  // Fitted on the pupil alone: it doesn't depend on the lights.
  eye_model_with("pupil");
  CHECK(t.settings().set("rig.lights", Value{std::string("35 40 -16")}, ChangeOrigin::Ui).empty());
  CHECK(t.models().get(out::ModelEye::kId));
  // Fitted on the pupil-to-glint vector, made with the other lights: forgotten, said in the events.
  eye_model_with("pupil-glint");
  CHECK(t.settings().set("rig.lights", Value{std::string("35 40 -16; 35 -40 -16")}, ChangeOrigin::Ui).empty());
  CHECK_FALSE(t.models().get(out::ModelEye::kId));
  // A source's own change (Code) isn't a person's: nothing is forgotten.
  eye_model_with("pupil-glint");
  CHECK(t.settings().set("rig.lights", Value{std::string("35 40 -16")}, ChangeOrigin::Code).empty());
  CHECK(t.models().get(out::ModelEye::kId));
  t.commands().invoke("tracking.stop");
}

TEST_CASE("settings: a simulator's world is flagged and sectioned, its camera's own controls are not (the Rig keeps them folded)") {
  Tracker t;
  t.commands().invoke("source.rendered");
  const Json described = t.commands().invoke("settings.describe");
  auto find = [&](const std::string& path) {
    for (const auto& s : (described.is_array() ? described : described.at("settings"))) {
      if (s.value("path", "") == path) return s;
    }
    return Json();
  };
  for (const char* world : {"source.rendered.noise", "source.rendered.kappa", "source.rendered.head_x", "source.rendered.setup", "source.rendered.lashes"}) {
    INFO(world);
    const Json s = find(world);
    REQUIRE(s.is_object());
    CHECK(s.value("simulation", false));
    CHECK_FALSE(s.value("section", std::string()).empty());
  }
  CHECK(find("source.rendered.noise")["section"] == "Image");
  CHECK(find("source.rendered.kappa")["section"] == "Subject's eye");
  CHECK(find("source.rendered.lashes")["section"] == "Look");
  for (const char* device : {"source.rendered.camera0.exposure", "source.rendered.camera0.gain", "source.rendered.camera0.roi.x"}) {
    INFO(device);
    const Json s = find(device);
    REQUIRE(s.is_object());
    CHECK_FALSE(s.value("simulation", false));
  }
  // The population is the subject's, one setting: the renderer has none of its own.
  CHECK(find("source.rendered.population").is_null());
  CHECK(find("subject.population").is_object());
}
