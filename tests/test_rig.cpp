// The rig (PLUGINS-SPEC 8.9): each camera's lens, mirror, place and lights, apart from the
// subject. The pixel size at the eye from the lens; a camera that sees both eyes seen from each; the
// sources that know their geometry give it; kept for each camera on this computer, not in profiles;
// a recording keeps its own.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <random>
#include <thread>

#include <nlohmann/json.hpp>

#include "openiris/eye_model.hpp"
#include "openiris/playback.hpp"
#include "openiris/rig.hpp"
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
  // The lights read back as written.
  std::vector<RigLight> lights;
  REQUIRE(parse_lights("-14 -24 40; 14 -24 40", lights));
  REQUIRE(lights.size() == 2);
  CHECK(lights[1].azimuth == 14);
  CHECK(lights_text(lights) == "-14 -24 40; 14 -24 40");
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
  t.load_profile("Rendered eyes, one camera per eye");
  const CameraRig goggles = camera_rig(*t.settings().snapshot(), 0);
  CHECK(goggles.mirror);
  CHECK(goggles.head_fixed);
  CHECK(goggles.elevation == -10);
  CHECK_THAT(goggles.mm_per_px(), WithinAbs(0.0447, 0.0005));
  CHECK_FALSE(goggles.lights.empty());
  // DPI's bench: facing the eye, on the world.
  t.load_profile("Rendered eyes, DPI");
  const CameraRig dpi = camera_rig(*t.settings().snapshot(), 0);
  CHECK_FALSE(dpi.mirror);
  CHECK_FALSE(dpi.head_fixed);
  CHECK_THAT(dpi.mm_per_px(), WithinAbs(0.0255, 0.0005));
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
    CHECK(number(t, "rig.camera1.distance") == 50.0);  // the synthetic eyes' own
    t.load_profile("Synthetic eyes, 250 Hz, noisy");
    CHECK(number(t, "rig.camera0.distance") == 62.0);
    // Forgotten: the source's again.
    t.commands().invoke("rig.reset", {{"camera", 0}});
    CHECK(number(t, "rig.camera0.distance") == 50.0);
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
  t.commands().invoke("playback.recording", {{"folder", folder}});
  CHECK(number(t, "rig.camera0.distance") == 58.0);
  t.close_playback();
  CHECK(number(t, "rig.camera0.distance") == 50.0);
  std::error_code ec;
  fs::remove_all(data, ec);
}
