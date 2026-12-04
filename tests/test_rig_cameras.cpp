// How many cameras the rig has (PLUGINS-SPEC 8.15, step 1): rig.cameras is the rig's, the profile's; every
// camera's settings are declared; a source is made with the count, as a value; one camera is added at the end and the last is
// removed, with nothing renumbered; a new profile starts from a camera type.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>

#include <nlohmann/json.hpp>

#include "openiris/commands.hpp"
#include "openiris/frameset.hpp"
#include "openiris/rendered_eye.hpp"
#include "openiris/rig.hpp"
#include "openiris/synthetic.hpp"
#include "openiris/tracker.hpp"
#include "test_family.hpp"

using namespace oi;
using Catch::Matchers::ContainsSubstring;
using Json = nlohmann::json;
namespace fs = std::filesystem;

namespace {

fs::path temp_folder(const std::string& name) {
  static std::mt19937_64 rng(std::random_device{}());
  fs::path p = fs::temp_directory_path() / ("openiris2-test-" + name + "-" + std::to_string(rng()));
  fs::create_directories(p);
  return p;
}

void set_cameras(Tracker& t, int n) { t.commands().invoke("settings.set", {{"path", "rig.cameras"}, {"value", n}}); }
int rig_cameras(Tracker& t) { return static_cast<int>(t.settings().snapshot()->rig().cameras.size()); }
int source_cameras(Tracker& t) { return static_cast<int>(t.source()->cameras().size()); }
double number(Tracker& t, const std::string& path) { return t.settings().to_json().at(path).get<double>(); }
std::string text(Tracker& t, const std::string& path) { return t.settings().to_json().at(path).get<std::string>(); }

}  // namespace

TEST_CASE("rig count: rig.cameras is a setting, every camera's settings are declared, and the rig counts the setting") {
  Tracker t;
  const Json all = t.settings().to_json();
  for (int c = 0; c < kMaxCameras; ++c) CHECK(all.contains(camera_rig_prefix(c) + "x"));
  CHECK(all.at("rig.cameras") == 2);  // the synthetic eyes, the default source
  CHECK(rig_cameras(t) == 2);         // not the declared entries, which are eight
  // The range is the setting's: 1 to kMaxCameras, idle only.
  CHECK_FALSE(t.settings().set("rig.cameras", std::int64_t{kMaxCameras + 1}, ChangeOrigin::Code).empty());
  CHECK_FALSE(t.settings().set("rig.cameras", std::int64_t{0}, ChangeOrigin::Code).empty());
  // JSON sorts rig.camera0.* before rig.cameras: a profile's cameras set before the count do not matter.
  const auto problems = t.settings().load_json({{"rig.camera0.x", 61.0}, {"rig.camera1.x", 62.0}, {"rig.camera2.x", 63.0}, {"rig.cameras", 3}}, ChangeOrigin::Profile);
  CHECK(problems.empty());
  CHECK(rig_cameras(t) == 3);
  CHECK(t.settings().snapshot()->rig().camera(2).x == 63.0);
  // A camera's rig path is a camera's, rig.cameras is not.
  CHECK(is_camera_rig_path("rig.camera3.yaw"));
  CHECK_FALSE(is_camera_rig_path("rig.cameras"));
  CHECK_FALSE(is_camera_rig_path("rig.lights"));
}

TEST_CASE("rig count: the source is made with the count, and a type that can't have it refuses, with the reason") {
  Tracker t;
  CHECK(source_cameras(t) == 2);
  set_cameras(t, 1);
  CHECK(source_cameras(t) == 1);
  CHECK(rig_cameras(t) == 1);
  CHECK(t.source()->eye_mapping()[1].camera == -1);  // camera 0 draws the left eye: the right eye has none
  set_cameras(t, 2);
  CHECK(source_cameras(t) == 2);
  // The synthetic eyes have two cameras at most: the refusal says so, and nothing changed.
  CHECK_THROWS_WITH(set_cameras(t, 3), ContainsSubstring("at most 2 cameras"));
  CHECK(rig_cameras(t) == 2);
  CHECK(source_cameras(t) == 2);
  CHECK_THROWS_WITH(set_cameras(t, kMaxCameras + 1), ContainsSubstring("1 to 8"));
  // Not while tracking.
  t.commands().invoke("tracking.start");
  CHECK_THROWS(set_cameras(t, 1));
  t.commands().invoke("tracking.stop");
  // A source an object gives (a test's, a file's): the rig's count follows it.
  t.use_source(told("oi.cameras.synthetic", std::make_unique<SyntheticEyeSource>(SyntheticParams{}, 1)));
  CHECK(rig_cameras(t) == 1);
}

TEST_CASE("rig count: a camera added is the last and takes the declared default; the last is removed; nothing is renumbered") {
  Tracker t;
  set_cameras(t, 1);
  const CameraRig declared = default_camera_rig(SyntheticEyeSource(SyntheticParams{}, 2).eye_seen_by(1));
  t.commands().invoke("settings.set", {{"path", "rig.camera0.x"}, {"value", 77.0}});
  t.commands().invoke("settings.set", {{"path", "rig.camera0.sees"}, {"value", "right eye"}});
  set_cameras(t, 2);
  CHECK(number(t, "rig.camera0.x") == 77.0);  // the camera there was keeps its rig and what it sees
  CHECK(text(t, "rig.camera0.sees") == "right eye");
  CHECK(camera_rig(*t.settings().snapshot(), 1) == declared);  // the new one, the declared default for its eye
  // Removed, and added again: it starts from the default again, not from what was typed in it.
  t.commands().invoke("settings.set", {{"path", "rig.camera1.x"}, {"value", 99.0}});
  set_cameras(t, 1);
  CHECK(rig_cameras(t) == 1);
  CHECK(number(t, "rig.camera0.x") == 77.0);
  set_cameras(t, 2);
  CHECK(camera_rig(*t.settings().snapshot(), 1) == declared);
  CHECK(number(t, "rig.camera0.x") == 77.0);
}

TEST_CASE("rig count: a profile's count is given to the factory, a profile that gives none has its type's, and a bad one changes nothing") {
  const fs::path dir = temp_folder("rig-count-profiles");
  Tracker t;
  t.settings().set("profiles.folder", dir.string());
  // The rendered eyes draw their own arrangement for now: a profile that gives no count has the arrangement's.
  REQUIRE(t.load_profile("Realistic synthetic eyes, one camera on one eye").empty());
  CHECK(rig_cameras(t) == 1);
  CHECK(source_cameras(t) == 1);
  REQUIRE(t.load_profile("Realistic synthetic eyes, five cameras").empty());
  CHECK(rig_cameras(t) == 5);
  // Saved with the profile, and not kept through the next one.
  REQUIRE(t.load_profile("Basic synthetic eyes, 250 Hz, noisy").empty());
  CHECK(rig_cameras(t) == 2);
  set_cameras(t, 1);
  t.save_profile("One camera", "");
  {
    std::ifstream saved(dir / "One camera.json");
    CHECK(Json::parse(saved)["settings"]["rig.cameras"] == 1);
  }
  REQUIRE(t.load_profile("Realistic synthetic eyes, three cameras per eye").empty());
  CHECK(rig_cameras(t) == 6);
  REQUIRE(t.load_profile("One camera").empty());
  CHECK(rig_cameras(t) == 1);
  CHECK(source_cameras(t) == 1);
  REQUIRE(t.load_profile("Basic synthetic eyes, 1000 Hz").empty());
  CHECK(rig_cameras(t) == 2);  // the profile gives none: its type's own, not the last profile's
  // A profile asking the synthetic eyes for three cameras doesn't load, and the setup is as it was.
  {
    Json p;
    {
      std::ifstream in(dir / "One camera.json");
      p = Json::parse(in);
    }
    p["name"] = "Too many";
    p["settings"]["rig.cameras"] = 3;
    std::ofstream out(dir / "Too many.json");
    out << p.dump(2);
  }
  REQUIRE(t.load_profile("Basic synthetic eyes, 250 Hz, noisy").empty());
  CHECK_THROWS_WITH(t.load_profile("Too many"), ContainsSubstring("at most 2 cameras"));
  CHECK(t.current_profile() == "Basic synthetic eyes, 250 Hz, noisy");
  CHECK(rig_cameras(t) == 2);
  CHECK(source_cameras(t) == 2);
  std::error_code ec;
  fs::remove_all(dir, ec);
}

TEST_CASE("rig count: the rig's count and the source's are the same at Start; the rendered eyes draw the rig's cameras, however many") {
  {
    Tracker t;
    // rig.cameras changed without making the source again (not through the command): Start refuses, and says so.
    REQUIRE(t.settings().set("rig.cameras", std::int64_t{1}, ChangeOrigin::Code).empty());
    CHECK_THROWS_WITH(t.commands().invoke("tracking.start"), ContainsSubstring("the rig has 1 camera and the source 2"));
  }
  Tracker t;
  REQUIRE(t.load_profile("Realistic synthetic eyes, one camera per eye").empty());
  set_cameras(t, 3);  // the rendered eyes are made with the rig's count and draw it: three cameras
  t.commands().invoke("tracking.start");
  CHECK(source_cameras(t) == 3);
  t.commands().invoke("tracking.stop");
  set_cameras(t, 8);  // as many as a rig has
  t.commands().invoke("tracking.start");
  CHECK(source_cameras(t) == 8);
  t.commands().invoke("tracking.stop");
  // A profile with five cameras.
  REQUIRE(t.load_profile("Simple synthetic eyes, five cameras, 500 Hz").empty());
  CHECK(rig_cameras(t) == 5);
  t.commands().invoke("tracking.start");
  t.commands().invoke("tracking.stop");
}

TEST_CASE("rig count: the camera type and its limits are in source.describe, the file's while one plays") {
  Tracker t;
  const Json type = t.commands().invoke("source.describe").at("camera_type");
  CHECK(type.at("type") == "oi.cameras.synthetic");
  CHECK(type.at("title") == "Basic synthetic eyes");
  CHECK(type.at("min_cameras") == 1);
  CHECK(type.at("max_cameras") == 2);
  REQUIRE(t.load_profile("Realistic synthetic eyes, one camera per eye").empty());
  const Json rendered = t.commands().invoke("source.describe").at("camera_type");
  CHECK(rendered.at("title") == "Realistic synthetic eyes");
  CHECK(rendered.at("max_cameras") == kRenderedMaxCameras);
  // The synthetic eyes' two cameras, and the right eye's when it is the one that stays.
  REQUIRE(t.load_profile("Basic synthetic eyes, 250 Hz, noisy").empty());
  CHECK(text(t, "rig.camera0.sees") == "left eye");
  CHECK(text(t, "rig.camera1.sees") == "right eye");
  {
    const auto cams = SyntheticEyeSource().cameras();  // the profile's own rig values are the synthetic eyes' camera
    CHECK(camera_rig(*t.settings().snapshot(), 1) == synthetic_camera_rig(1, cams[1].width, cams[1].height));
  }
  set_cameras(t, 1);
  CHECK(text(t, "rig.camera0.sees") == "left eye");
}

TEST_CASE("rig count: a file plays with its own cameras, their count comes with it and goes with it") {
  const fs::path data = temp_folder("rig-count-recording");
  std::string folder;
  {
    Tracker t;
    t.settings().set("source.cameras.synthetic.frame_rate", 250.0);
    t.settings().set("recording.folder", data.string());
    set_cameras(t, 1);
    t.commands().invoke("tracking.start");
    folder = t.commands().invoke("recording.start", {{"name", "one"}}).at("folder").get<std::string>();
    for (int i = 0; i < 200 && t.stats().recorder.framesets_written < 20; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(25));
    t.commands().invoke("tracking.stop");
  }
  Tracker t;
  REQUIRE(rig_cameras(t) == 2);
  t.commands().invoke("playback.open", {{"path", folder}});
  CHECK(rig_cameras(t) == 1);
  CHECK(source_cameras(t) == 1);
  // Its cameras are the file's: the count can't be changed.
  CHECK_THROWS_WITH(set_cameras(t, 2), ContainsSubstring("a file is playing"));
  const Json type = t.commands().invoke("source.describe").at("camera_type");
  CHECK(type.at("title") == "OpenIris recording");
  CHECK(type.at("min_cameras") == 1);
  CHECK(type.at("max_cameras") == 1);
  t.close_playback();
  CHECK(rig_cameras(t) == 2);  // the profile's count
  CHECK(source_cameras(t) == 2);
  std::error_code ec;
  fs::remove_all(data, ec);
}

TEST_CASE("profile.new: a profile from scratch, the camera type and the rig it gives, no steps, nothing of the setup in use") {
  const fs::path dir = temp_folder("rig-new-profile");
  Tracker t;
  t.settings().set("profiles.folder", dir.string());
  // What the profile in use has, and a new profile does not carry over.
  REQUIRE(t.load_profile("Realistic synthetic eyes, five cameras").empty());
  t.commands().invoke("settings.set", {{"path", "rig.camera0.x"}, {"value", 90.0}});
  t.commands().invoke("settings.set", {{"path", "source.cameras.rendered.noise"}, {"value", 9.0}});

  const Json made = t.commands().invoke("profile.new", {{"name", "From scratch"}, {"type", "oi.cameras.synthetic"}});
  CHECK(fs::path(made.at("file").get<std::string>()).filename() == "From scratch.json");
  CHECK(t.current_profile() == "From scratch");
  CHECK(t.unsaved_changes().empty());  // saved: it is what is in use
  CHECK(text(t, "rig.camera0.sees") == "left eye");
  CHECK(rig_cameras(t) == 2);
  CHECK(number(t, "rig.camera0.x") == 50.0);  // the declared default, not the 90 of the profile that was in use
  CHECK(camera_rig(*t.settings().snapshot(), 1) == default_camera_rig(1));
  CHECK(number(t, "source.cameras.synthetic.noise") == 2.0);  // a default
  const Json steps = t.commands().invoke("pipeline.list");
  CHECK(steps.at("order").size() == 1);  // the source alone
  {
    std::ifstream in(dir / "From scratch.json");
    const Json saved = Json::parse(in);
    CHECK(saved.at("source").at("type") == "oi.cameras.synthetic");
    CHECK(saved.at("settings").at("rig.cameras") == 2);
    CHECK(saved.at("pipeline").at("eye").empty());
  }
  // It starts, and loads again as it was saved.
  t.commands().invoke("tracking.start");
  t.commands().invoke("tracking.stop");
  REQUIRE(t.load_profile("Basic synthetic eyes, 250 Hz, noisy").empty());
  REQUIRE(t.load_profile("From scratch").empty());
  CHECK(rig_cameras(t) == 2);

  // The rendered eyes: the same declared default, with what each camera sees from its own source.
  t.commands().invoke("profile.new", {{"name", "Rendered from scratch"}, {"type", "oi.cameras.rendered"}});
  CHECK(t.source()->id() == "oi.cameras.rendered");
  CHECK(rig_cameras(t) == 2);
  CHECK(camera_rig(*t.settings().snapshot(), 0) == default_camera_rig(t.source()->eye_seen_by(0)));
  CHECK(rig_shared(*t.settings().snapshot()).lights.empty());  // no lights until the profile gives them

  // Refused, with the reason, and nothing changes.
  CHECK_THROWS_WITH(t.commands().invoke("profile.new", {{"name", "From scratch"}, {"type", "oi.cameras.synthetic"}}), ContainsSubstring("already exists"));
  CHECK_THROWS_WITH(t.commands().invoke("profile.new", {{"name", "Torsion video"}, {"type", "oi.cameras.synthetic"}}), ContainsSubstring("built-in"));
  CHECK_THROWS_WITH(t.commands().invoke("profile.new", {{"name", "Videos"}, {"type", "oi.cameras.video"}}), ContainsSubstring("no camera type \"oi.cameras.video\""));
  CHECK_THROWS_WITH(t.commands().invoke("profile.new", {{"name", "Nothing"}, {"type", "nonesuch"}}), ContainsSubstring("no camera type \"nonesuch\""));
  CHECK_THROWS_WITH(t.commands().invoke("profile.new", {{"name", "a/b"}, {"type", "oi.cameras.synthetic"}}), ContainsSubstring("can't be empty or contain"));
  CHECK(t.current_profile() == "Rendered from scratch");
  std::error_code ec;
  fs::remove_all(dir, ec);
}
