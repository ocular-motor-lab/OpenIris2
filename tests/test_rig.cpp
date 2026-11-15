// The rig (PLUGINS-SPEC 8.9): each camera's lens, mirror, place and lights, apart from the
// subject. The pixel size at the eye from the lens; a camera that sees both eyes seen from each; the
// sources that know their geometry give it; kept for each camera on this computer, not in profiles;
// a recording keeps its own.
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
#include "openiris/plugin_catalog.hpp"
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

TEST_CASE("rig: the pixel size at the eye comes from the lens, the pixel and the distance to the pupil") {
  CameraRig r;
  r.focal_length = 8;
  r.pixel_size = 6;  // µm
  r.distance = 70;   // to the eye's center: the pupil is 10.4 mm nearer
  CHECK_THAT(r.mm_per_px(), WithinAbs(0.006 * (70 - 10.4) / 8, 1e-12));
  // A source that knows its images' scale, not its lens.
  CameraRig s;
  s.focal_length = s.focal_length_for(0.0693);
  CHECK_THAT(s.mm_per_px(), WithinAbs(0.0693, 1e-12));
  // The rig's lights read back as written: mm from the point between the eyes.
  std::vector<RigLight> lights;
  REQUIRE(parse_lights("40 -14 -24; 40 46 -24", lights));
  REQUIRE(lights.size() == 2);
  CHECK(lights[1].y == 46);
  CHECK(lights_text(lights) == "40 -14 -24; 40 46 -24");
  CHECK_FALSE(parse_lights("1 2", lights));
}

TEST_CASE("rig: a camera that sees both eyes is seen by each from its own side and distance") {
  // On the midline, 550 mm from the point between the eyes, 15° below: as the rendered eyes' camera
  // for both eyes, a 30 mm lens on 5.5 µm pixels.
  CameraRig r;
  r.distance = 550;
  r.elevation = -15;
  r.focal_length = 30;
  r.pixel_size = 5.5;
  const EyeView left = eye_view(r, 0, true, 63);
  const EyeView right = eye_view(r, 1, true, 63);
  // From the left eye (to the head's left), the camera is to the subject's right; from the right eye, left.
  CHECK(left.camera_place.azimuth > 3);
  CHECK_THAT(right.camera_place.azimuth, WithinAbs(-left.camera_place.azimuth, 1e-9));
  CHECK_THAT(left.distance, WithinAbs(std::sqrt(550.0 * 550.0 + 31.5 * 31.5), 1e-6));
  CHECK_THAT(left.camera_place.elevation, WithinAbs(-14.97, 0.05));
  CHECK_THAT(left.mm_per_px, WithinAbs(0.0055 * (left.distance - 10.4) / 30, 1e-12));
  // A camera on one eye is placed from that eye.
  const EyeView one = eye_view(r, 0, false, 63);
  CHECK(one.distance == 550);
  CHECK(one.camera_place.azimuth == 0);
}

TEST_CASE("rig: sources that know their geometry give it") {
  Tracker t;
  // The synthetic eyes: through a mirror, 150 px per unit sine of a 10.4 mm pupil sphere.
  const CameraRig synthetic = camera_rig(*t.settings().snapshot(), 0);
  CHECK(synthetic.mirror);
  CHECK(synthetic.head_fixed);
  CHECK_THAT(synthetic.mm_per_px(), WithinAbs(10.4 / 150, 1e-9));
  // The rendered goggles: through a hot mirror, 70 mm, 10° below, an 8 mm lens on 6 µm pixels.
  t.load_profile("Realistic synthetic eyes, one camera per eye");
  const CameraRig goggles = camera_rig(*t.settings().snapshot(), 0);
  CHECK(goggles.mirror);
  CHECK(goggles.head_fixed);
  CHECK(goggles.elevation == -10);
  CHECK_THAT(goggles.mm_per_px(), WithinAbs(0.0447, 0.0005));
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
  CHECK_THAT(dpi.mm_per_px(), WithinAbs(0.0255, 0.0005));
  CHECK_FALSE(rig_shared(*t.settings().snapshot()).lights_head_fixed);
}

TEST_CASE("rig: what the cameras share is kept for the rig, and a preview shows what a camera would see") {
  {
    Tracker t;
    t.commands().invoke("settings.set", {{"path", kRigLights}, {"value", "45 30 -20; 45 -30 -20"}});
    std::ifstream in(rigs_file());
    CHECK(Json::parse(in)["rigs"]["synthetic"]["lights"].size() == 2);
  }
  Tracker t;
  CHECK(rig_shared(*t.settings().snapshot()).lights.size() == 2);
  t.commands().invoke("rig.reset");
  CHECK(rig_shared(*t.settings().snapshot()).lights.empty());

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
  t.settings().set("cameras.0.sees", "scene");
  CHECK_THROWS_AS(t.commands().invoke("rig.preview", {{"camera", 0}}), CommandError);
}

TEST_CASE("rig: kept for each camera on this computer; profiles neither save nor reset it") {
  const fs::path dir = temp_folder("rig-profiles");
  {
    Tracker t;
    t.settings().set("profiles.folder", dir.string());
    // An edit by a person (a command: a remote's or an interface's) is kept for that camera.
    t.commands().invoke("settings.set", {{"path", "rig.camera0.distance"}, {"value", 62.0}});
    REQUIRE(fs::exists(rigs_file()));
    std::ifstream in(rigs_file());
    const Json kept = Json::parse(in);
    CHECK(kept["cameras"]["synthetic/0"]["distance"] == 62.0);
    CHECK_FALSE(kept["cameras"].contains("synthetic/1"));
    CHECK(t.unsaved_changes().empty());  // not the profile's
    t.save_profile("Mine", "");
    std::ifstream saved(dir / "Mine.json");
    for (const auto& [path, value] : Json::parse(saved)["settings"].items()) CHECK(path.rfind("rig.", 0) != 0);
  }
  {
    Tracker t;  // another program, the same computer
    CHECK(number(t, "rig.camera0.distance") == 62.0);
    // Listed for the interfaces apart from the models in the store: typed in, here.
    const Json listed = t.calibration_list();
    REQUIRE(listed["given"].size() == 1);
    CHECK(listed["given"][0]["id"] == "oi/model/camera");
    CHECK(listed["given"][0]["source"] == "typed in");
    CHECK(listed["given"][0]["settings"] == "rig.");
    for (const auto& m : listed["models"]) CHECK(m["id"] != "oi/model/camera");
    CHECK(number(t, "rig.camera1.distance") == 50.0);  // the synthetic eyes' own
    t.load_profile("Basic synthetic eyes, 250 Hz, noisy");
    CHECK(number(t, "rig.camera0.distance") == 62.0);
    // A rig number resets to the source's, not the built-in default (UI-SPEC 4, Rig): it's what
    // settings.describe and profile.status give as what reset goes back to.
    CHECK(t.profile_value("rig.camera0.distance") == 50.0);
    CHECK(t.profile_values()["rig.camera0.distance"] == 50.0);
    t.commands().invoke("settings.reset", {{"path", "rig.camera0.distance"}});
    CHECK(number(t, "rig.camera0.distance") == 50.0);
    t.commands().invoke("settings.set", {{"path", "rig.camera0.distance"}, {"value", 62.0}});
    // Forgotten: the source's again.
    t.commands().invoke("rig.reset", {{"camera", 0}});
    CHECK(number(t, "rig.camera0.distance") == 50.0);
    CHECK(t.calibration_list()["given"][0]["source"] == "the source's");
    std::ifstream in(rigs_file());
    CHECK_FALSE(Json::parse(in)["cameras"].contains("synthetic/0"));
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
    t.settings().set("rig.camera0.distance", 58.0);  // for this run only (not kept)
    t.commands().invoke("tracking.start");
    folder = t.commands().invoke("recording.start", {{"name", "r"}}).at("folder").get<std::string>();
    REQUIRE(wait_for([&] { return t.stats().recorder.framesets_written > 30; }, 5.0));
    t.commands().invoke("tracking.stop");
  }
  Tracker t;
  CHECK(number(t, "rig.camera0.distance") == 50.0);
  t.commands().invoke("playback.open", {{"path", folder}});
  CHECK(number(t, "rig.camera0.distance") == 58.0);
  t.close_playback();
  CHECK(number(t, "rig.camera0.distance") == 50.0);
  std::error_code ec;
  fs::remove_all(data, ec);
}

TEST_CASE("rig: the procedures that show targets declare that they read it, for its screen") {
  Tracker t;
  for (const char* id : {"gaze.eye_model", "gaze.pupil"}) {
    const Json p = describe_plugins(id);
    REQUIRE(p.size() == 1);
    for (const auto& proc : p[0]["procedures"]) {
      INFO(id << " " << proc["id"]);
      bool rig = false;
      for (const auto& in : proc["inputs"]) {
        CHECK(in["id"] != "targets");  // the targets are the procedure's own
        rig = rig || in["id"] == "oi/model/camera";
      }
      CHECK(rig);
    }
  }
}
