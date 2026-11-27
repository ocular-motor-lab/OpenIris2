// How many cameras the rig has, and its templates (PLUGINS-SPEC 8.15, step 1): rig.cameras is the rig's, the profile's; every
// camera's settings are declared; a source is made with the count, as a value; one camera is added at the end and the last is
// removed, with nothing renumbered; a type's templates give the rig an arrangement, once, as a person's edit.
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
  t.use_source(std::make_unique<SyntheticEyeSource>(SyntheticParams{}, 1));
  CHECK(rig_cameras(t) == 1);
}

TEST_CASE("rig count: a camera added is the last and takes the type's default placement; the last is removed; nothing is renumbered") {
  Tracker t;
  set_cameras(t, 1);
  const CameraRig offered = *SyntheticEyeSource(SyntheticParams{}, 2).camera_rig(1);
  t.commands().invoke("settings.set", {{"path", "rig.camera0.x"}, {"value", 77.0}});
  t.commands().invoke("settings.set", {{"path", "rig.camera0.sees"}, {"value", "right eye"}});
  set_cameras(t, 2);
  CHECK(number(t, "rig.camera0.x") == 77.0);  // the camera there was keeps its rig and what it sees
  CHECK(text(t, "rig.camera0.sees") == "right eye");
  CHECK(camera_rig(*t.settings().snapshot(), 1) == offered);  // the new one, the source's default for it
  // Removed, and added again: it starts from the default again, not from what was typed in it.
  t.commands().invoke("settings.set", {{"path", "rig.camera1.x"}, {"value", 99.0}});
  set_cameras(t, 1);
  CHECK(rig_cameras(t) == 1);
  CHECK(number(t, "rig.camera0.x") == 77.0);
  set_cameras(t, 2);
  CHECK(camera_rig(*t.settings().snapshot(), 1) == offered);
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

TEST_CASE("rig count: the rig's count and the source's are the same at Start; the rendered eyes still draw their own arrangement and refuse a rig of another") {
  {
    Tracker t;
    // rig.cameras changed without making the source again (not through the command): Start refuses, and says so.
    REQUIRE(t.settings().set("rig.cameras", std::int64_t{1}, ChangeOrigin::Code).empty());
    CHECK_THROWS_WITH(t.commands().invoke("tracking.start"), ContainsSubstring("the rig has 1 camera and the source 2"));
  }
  Tracker t;
  REQUIRE(t.load_profile("Realistic synthetic eyes, one camera per eye").empty());
  set_cameras(t, 3);
  CHECK_THROWS_WITH(t.commands().invoke("tracking.start"),
                    ContainsSubstring("the rig has 3 cameras, the simulated setup 'one per eye' has 2: start from its template or change the setup"));
  CHECK(t.state() != State::Tracking);
  // The setup that draws what the rig has: five cameras.
  REQUIRE(t.load_profile("Simple synthetic eyes, five cameras, 500 Hz").empty());
  CHECK(rig_cameras(t) == 5);
  t.commands().invoke("tracking.start");
  t.commands().invoke("tracking.stop");
}

TEST_CASE("rig templates: the camera type's arrangements, applied once, as a person's edit; never a device's setting") {
  Tracker t;
  const Json listed = t.commands().invoke("rig.templates");
  CHECK(listed.at("type") == "synthetic");
  CHECK(listed.at("title") == "Basic synthetic eyes");
  CHECK(listed.at("min_cameras") == 1);
  CHECK(listed.at("max_cameras") == 2);
  REQUIRE(listed.at("templates").size() == 2);
  CHECK(listed.at("templates")[0].at("name") == "One per eye");
  CHECK(listed.at("templates")[0].at("default") == true);
  CHECK(listed.at("templates")[0].at("cameras") == 2);
  CHECK(listed.at("templates")[1].at("name") == "Left eye only");
  CHECK(listed.at("templates")[1].at("default") == false);

  t.settings().set("source.synthetic.noise", 7.0);
  t.commands().invoke("settings.set", {{"path", "rig.camera0.x"}, {"value", 80.0}});
  const Json before_device = [&] {
    Json out = Json::object();
    for (const auto& [path, v] : t.settings().to_json().items()) {
      if (path.rfind("source.", 0) == 0) out[path] = v;
    }
    return out;
  }();
  const Json applied = t.commands().invoke("rig.template", {{"name", "Left eye only"}});
  CHECK(applied.at("cameras") == 1);
  CHECK(rig_cameras(t) == 1);
  CHECK(source_cameras(t) == 1);
  CHECK(text(t, "rig.camera0.sees") == "left eye");
  CHECK(number(t, "rig.camera0.x") == 50.0);  // its placement, not the 80 typed
  const Json applied2 = t.commands().invoke("rig.template", {{"name", "One per eye"}});
  CHECK(applied2.at("cameras") == 2);
  CHECK(rig_cameras(t) == 2);
  CHECK(text(t, "rig.camera1.sees") == "right eye");
  const SyntheticEyeSource synthetic;
  for (int c = 0; c < 2; ++c) CHECK(camera_rig(*t.settings().snapshot(), c) == *synthetic.camera_rig(c));
  // The device's settings are the source's: untouched.
  for (const auto& [path, v] : before_device.items()) CHECK(t.settings().to_json().at(path) == v);
  CHECK(number(t, "source.synthetic.noise") == 7.0);
  // The synthetic eyes' templates carry their eye population.
  CHECK(text(t, "subject.population") == "le-grand");
  // A name it doesn't have says which it has.
  CHECK_THROWS_WITH(t.commands().invoke("rig.template", {{"name", "Nine cameras"}}), ContainsSubstring("\"One per eye\", \"Left eye only\""));
  // Not while tracking.
  t.commands().invoke("tracking.start");
  CHECK_THROWS(t.commands().invoke("rig.template", {{"name", "One per eye"}}));
  t.commands().invoke("tracking.stop");
}

TEST_CASE("rig templates: the rendered eyes' setups, each with its cameras, the first the default; a template is what the source gave") {
  Tracker t;
  REQUIRE(t.load_profile("Realistic synthetic eyes, one camera per eye").empty());
  const Json listed = t.commands().invoke("rig.templates");
  CHECK(listed.at("title") == "Realistic synthetic eyes");
  CHECK(listed.at("max_cameras") == kRenderedMaxCameras);
  REQUIRE(listed.at("templates").size() == 17);
  CHECK(listed.at("templates")[0].at("name") == "Goggles, one per eye");
  CHECK(listed.at("templates")[0].at("default") == true);
  CHECK(listed.at("templates")[16].at("name") == "Five cameras on a bar");
  CHECK(listed.at("templates")[16].at("cameras") == 5);
  // The goggles with one camera per eye: the cameras and lights the rendered source gives for them.
  t.commands().invoke("rig.template", {{"name", "Goggles, one per eye"}});
  const RenderedEyeSource source;
  for (int c = 0; c < 2; ++c) CHECK(camera_rig(*t.settings().snapshot(), c) == *source.camera_rig(c));
  CHECK(rig_shared(*t.settings().snapshot()).lights == source.rig_shared()->lights);
  CHECK(text(t, "rig.camera0.sees") == "left eye");
  // The bar: five cameras, the lights on the world; the renderer still draws its own arrangement, so it refuses to start with them.
  t.commands().invoke("rig.template", {{"name", "Five cameras on a bar"}});
  CHECK(rig_cameras(t) == 5);
  CHECK(text(t, "rig.camera0.sees") == "both eyes");
  CHECK(text(t, "rig.lights_fixed_to") == "world");
  CHECK_THROWS_WITH(t.commands().invoke("tracking.start"), ContainsSubstring("start from its template or change the setup"));
}

TEST_CASE("rig count: a file plays with its own cameras, their count comes with it and goes with it") {
  const fs::path data = temp_folder("rig-count-recording");
  std::string folder;
  {
    Tracker t;
    t.settings().set("source.synthetic.frame_rate", 250.0);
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
  // Its cameras are the file's: the count can't be changed, and no template is its own (a recording's rig is its sidecar's).
  CHECK_THROWS_WITH(set_cameras(t, 2), ContainsSubstring("a file is playing"));
  const Json listed = t.commands().invoke("rig.templates");
  CHECK(listed.at("min_cameras") == 1);
  CHECK(listed.at("max_cameras") == 1);
  CHECK(listed.at("templates").empty());
  t.close_playback();
  CHECK(rig_cameras(t) == 2);  // the profile's count
  CHECK(source_cameras(t) == 2);
  std::error_code ec;
  fs::remove_all(data, ec);
}

TEST_CASE("profile.new: a profile from scratch, the camera type and its default template, no steps, nothing of the setup in use") {
  const fs::path dir = temp_folder("rig-new-profile");
  Tracker t;
  t.settings().set("profiles.folder", dir.string());
  // What the profile in use has, and a new profile does not carry over.
  REQUIRE(t.load_profile("Realistic synthetic eyes, five cameras").empty());
  t.commands().invoke("settings.set", {{"path", "rig.camera0.x"}, {"value", 90.0}});
  t.commands().invoke("settings.set", {{"path", "source.rendered.noise"}, {"value", 9.0}});

  const Json made = t.commands().invoke("profile.new", {{"name", "From scratch"}, {"type", "synthetic"}});
  CHECK(fs::path(made.at("file").get<std::string>()).filename() == "From scratch.json");
  CHECK(t.current_profile() == "From scratch");
  CHECK(t.unsaved_changes().empty());  // saved: it is what is in use
  CHECK(text(t, "rig.camera0.sees") == "left eye");
  CHECK(rig_cameras(t) == 2);
  CHECK(number(t, "rig.camera0.x") == 50.0);  // the type's default template's, not the 90 of the profile that was in use
  CHECK(camera_rig(*t.settings().snapshot(), 1) == *SyntheticEyeSource().camera_rig(1));
  CHECK(number(t, "source.synthetic.noise") == 2.0);  // a default
  const Json steps = t.commands().invoke("pipeline.list");
  CHECK(steps.at("order").size() == 1);  // the source alone
  {
    std::ifstream in(dir / "From scratch.json");
    const Json saved = Json::parse(in);
    CHECK(saved.at("source").at("type") == "synthetic");
    CHECK(saved.at("settings").at("rig.cameras") == 2);
    CHECK(saved.at("pipeline").at("eye").empty());
  }
  // It starts, and loads again as it was saved.
  t.commands().invoke("tracking.start");
  t.commands().invoke("tracking.stop");
  REQUIRE(t.load_profile("Basic synthetic eyes, 250 Hz, noisy").empty());
  REQUIRE(t.load_profile("From scratch").empty());
  CHECK(rig_cameras(t) == 2);

  // A camera type with another default: the rendered eyes' (goggles, one per eye), through its own source.
  t.commands().invoke("profile.new", {{"name", "Rendered from scratch"}, {"type", "rendered"}});
  CHECK(t.source()->name() == "rendered");
  CHECK(rig_cameras(t) == 2);
  const RenderedEyeSource rendered;
  CHECK(camera_rig(*t.settings().snapshot(), 0) == *rendered.camera_rig(0));

  // Refused, with the reason, and nothing changes.
  CHECK_THROWS_WITH(t.commands().invoke("profile.new", {{"name", "From scratch"}, {"type", "synthetic"}}), ContainsSubstring("already exists"));
  CHECK_THROWS_WITH(t.commands().invoke("profile.new", {{"name", "Demo video"}, {"type", "synthetic"}}), ContainsSubstring("built-in"));
  CHECK_THROWS_WITH(t.commands().invoke("profile.new", {{"name", "Videos"}, {"type", "video"}}), ContainsSubstring("no camera type \"video\""));
  CHECK_THROWS_WITH(t.commands().invoke("profile.new", {{"name", "Nothing"}, {"type", "nonesuch"}}), ContainsSubstring("no camera type \"nonesuch\""));
  CHECK_THROWS_WITH(t.commands().invoke("profile.new", {{"name", "a/b"}, {"type", "synthetic"}}), ContainsSubstring("can't be empty or contain"));
  CHECK(t.current_profile() == "Rendered from scratch");
  std::error_code ec;
  fs::remove_all(dir, ec);
}
