// The Cameras stage (PLUGINS-SPEC 8.14 (d)): a camera calibrated by the iris, and nothing that needs
// the cameras running until they're calibrated.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <functional>
#include <thread>

#include "openiris/cameras.hpp"
#include "openiris/eye_model.hpp"
#include "openiris/eye_places.hpp"
#include "openiris/tracker.hpp"

using namespace oi;
using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

namespace {

bool wait_for(const std::function<bool()>& done, double seconds) {
  const auto end = std::chrono::steady_clock::now() + std::chrono::duration<double>(seconds);
  while (!done() && std::chrono::steady_clock::now() < end) std::this_thread::sleep_for(std::chrono::milliseconds(5));
  return done();
}

}  // namespace

TEST_CASE("by the iris: only the focal length, the iris shown as wide as it was marked") {
  // An iris 170 px across: the camera where the rig has it, 36.5 mm from the front of the eye, gets
  // the focal length that shows the default eye's iris (where a typical head has it, looking into the
  // camera) that wide; nothing else of it changes (the PI, 2026-11-23).
  const Vec3 center{.x = 0.0, .y = -0.5 * kTypicalEyeDistanceMm, .z = 0.0};  // the left eye
  CameraRig was = camera_facing(CameraRig{}, center, 36.5 + EyeShape{}.apex_mm());
  was.mirror = true;
  was.head_fixed = true;
  was.focal_px = 99;  // what was there before: replaced
  was.k1 = 0.3;       // kept, as the lens center
  was.principal_x = 2.0;
  CameraRig rig;
  double distance = 0;
  REQUIRE(camera_by_iris(was, 0, 640, 480, 170.0, kTypicalIrisMm, rig, &distance));
  CHECK(rig.calibration == CameraKnown::Iris);
  CHECK(rig.mirror);
  CHECK(rig.k1 == 0.3);
  CHECK(rig.principal_x == 2.0);
  CHECK(rig.sensor_width == 640);
  CHECK((rig.x == was.x && rig.y == was.y && rig.z == was.z && rig.yaw == was.yaw && rig.pitch == was.pitch && rig.roll == was.roll));
  CHECK_THAT(distance, WithinAbs(36.5, 1e-9));
  Eye3D eye;
  eye.rest_center = center;
  eye.kappa_h = typical_kappa_h_deg(0);
  eye.camera = rig_camera(rig);
  eye.iris_mm = kTypicalIrisMm;
  REQUIRE(eye.camera.lens.known);
  const Vec3 to_camera = eye.camera.position() - eye.rest_center;
  Ellipse limbus;
  REQUIRE(limbus_in_image(eye, eye_orientation(to_camera / norm(to_camera), 0.0), limbus));
  CHECK_THAT(limbus.major, WithinRel(170.0, 1e-9));
  // Nothing to make a camera from.
  CameraRig none;
  CHECK_FALSE(camera_by_iris(was, 0, 640, 480, 0.0, kTypicalIrisMm, none));
  CHECK_FALSE(camera_by_iris(was, 0, 0, 0, 170.0, kTypicalIrisMm, none));
}

TEST_CASE("by the iris: a camera placed below the eye stays there, looking up") {
  // The rig's camera 20° below each eye (a headset's), through a mirror or not: by the iris it stays
  // where it is and points where it points; its iris shows as wide as marked from there.
  for (const bool mirror : {true, false}) {
    for (const int e : {0, 1}) {
      INFO((mirror ? "mirrored, " : "") << "eye " << e);
      const Vec3 center{.x = 0.0, .y = (e == 0 ? -0.5 : 0.5) * kTypicalEyeDistanceMm, .z = 0.0};
      CameraRig was = camera_seen_as(default_camera_rig(e), center, 45, EyeCamera{.azimuth = 0.0, .elevation = -20.0, .roll = 0.0});
      was.mirror = mirror;
      CameraRig rig;
      REQUIRE(camera_by_iris(was, e, 640, 480, 170.0, kTypicalIrisMm, rig));
      CHECK((rig.x == was.x && rig.y == was.y && rig.z == was.z && rig.yaw == was.yaw && rig.pitch == was.pitch && rig.roll == was.roll));
      CHECK(rig.z > 0);  // still below the eye (+z)
      Eye3D eye;
      eye.rest_center = center;
      eye.kappa_h = typical_kappa_h_deg(e);
      eye.camera = rig_camera(rig);
      eye.iris_mm = kTypicalIrisMm;
      const Vec3 to_camera = eye.camera.position() - eye.rest_center;
      Ellipse limbus;
      REQUIRE(limbus_in_image(eye, eye_orientation(to_camera / norm(to_camera), 0.0), limbus));  // looking into it
      CHECK_THAT(limbus.major, WithinRel(170.0, 1e-9));
    }
  }
}

TEST_CASE("the cameras: nothing that needs them runs until they're calibrated; by the iris calibrates them") {
  Tracker t;
  REQUIRE(t.load_profile("Basic synthetic eyes, 1000 Hz").empty());  // the synthetic eyes: their cameras exact (typed), the profile's rig
  t.commands().invoke("calibration.set", {{"steps", Json::array({"gaze.eye_model"})}});
  REQUIRE(t.calibration_list()["rig"]["known"] == true);
  const double exact = camera_rig(*t.settings().snapshot(), 0).focal_px;
  // A camera not calibrated: the cameras aren't known, and the 3D eye model's procedures wait.
  REQUIRE(t.settings().set("rig.camera0.calibration", std::string("none")).empty());
  CHECK(t.calibration_list()["rig"]["known"] == false);
  auto waiting = [&] {
    const Json list = t.calibration_list();  // kept: a range over a temporary's member would dangle
    for (const auto& c : list["calibrations"]) {
      for (const auto& p : c["procedures"]) {
        if (p["ready"] != false || p.value("needs", std::string()).find("cameras aren't calibrated") == std::string::npos) return false;
      }
    }
    return true;
  };
  CHECK(waiting());
  const Json status = t.calibration_list()["cameras"];
  REQUIRE(status.size() == 2);
  CHECK(status[0]["calibration"] == "none");
  CHECK(status[1]["calibration"] == "typed");
  CHECK_THROWS(t.commands().invoke("calibration.start", {{"component", "gaze.eye_model"}, {"procedure", "one_point"}}));
  // By the iris, on the frame shown now: the subject looks into the cameras (the synthetic eyes face
  // them), the iris found on each; the cameras where the rig has them (50 mm to the eye's center).
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 30; }, 5.0));
  const Json held = t.commands().invoke("cameras.iris");
  REQUIRE(held["cameras"].size() == 2);
  Json marked = Json::array();
  for (const auto& c : held["cameras"]) {
    REQUIRE(c["eyes"].size() == 1);
    INFO(c["eyes"][0].dump().substr(0, 200));
    REQUIRE(c["eyes"][0].contains("iris_px"));
    marked.push_back({{"camera", c["camera"]}, {"iris_px", Json::array({c["eyes"][0]["iris_px"]})}});
  }
  const CameraRig placed = camera_rig(*t.settings().snapshot(), 0);
  const Json done = t.commands().invoke("cameras.by_iris", {{"cameras", marked}});
  INFO(done.dump());
  t.commands().invoke("tracking.stop");
  CHECK(done["cameras"][0]["calibration"] == "iris");
  CHECK(done["cameras"][1]["calibration"] == "iris");
  REQUIRE(t.calibration_list()["rig"]["known"] == true);
  CHECK_FALSE(waiting());
  // The synthetic eyes draw the typical iris at their pixel size at the pupil's depth, 0.46 mm
  // farther than the limbus by the iris takes: its focal length 1.2 % short of theirs, give or take
  // the edge found (measured 2026-11-22).
  const double by_iris = camera_rig(*t.settings().snapshot(), 0).focal_px;
  WARN("the synthetic camera's focal length " << exact << " px; by the iris " << by_iris << " px");
  CHECK_THAT(by_iris, WithinRel(exact, 0.03));
  // Only the focal length: the camera where it was.
  const CameraRig after = camera_rig(*t.settings().snapshot(), 0);
  CHECK((after.x == placed.x && after.y == placed.y && after.z == placed.z && after.yaw == placed.yaw &&
         after.pitch == placed.pitch && after.roll == placed.roll));
  // The profile's (PLUGINS-SPEC 8.9): an unsaved change, nothing kept on this computer.
  auto rig_unsaved = [&] {
    const auto changes = t.unsaved_changes();
    return std::any_of(changes.begin(), changes.end(), [](const std::string& p) { return p.rfind("rig.", 0) == 0; });
  };
  const auto changes = t.unsaved_changes();
  CHECK(std::find(changes.begin(), changes.end(), std::string("rig.camera0.focal_px")) != changes.end());
  {
    Tracker again;
    REQUIRE(again.load_profile("Basic synthetic eyes, 1000 Hz").empty());
    CHECK(camera_rig(*again.settings().snapshot(), 0).calibration == CameraKnown::Typed);
  }
  // Back as the profile has it (the synthetic eyes').
  t.commands().invoke("rig.reset", {{"camera", 0}});
  t.commands().invoke("rig.reset", {{"camera", 1}});
  CHECK(camera_rig(*t.settings().snapshot(), 0).calibration == CameraKnown::Typed);
  CHECK_FALSE(rig_unsaved());
}

TEST_CASE("the cameras: a number a person types types the camera in; forgotten, it isn't calibrated") {
  Tracker t;
  REQUIRE(t.load_profile("Basic synthetic eyes, 1000 Hz").empty());  // the synthetic eyes: their cameras exact (typed), the profile's rig
  auto known = [&](int c) { return camera_rig(*t.settings().snapshot(), c).calibration; };
  // Forgotten (Settings, Rig): not calibrated, its numbers kept.
  const double focal = camera_rig(*t.settings().snapshot(), 0).focal_px;
  REQUIRE(t.settings().set("rig.camera0.calibration", std::string("none"), ChangeOrigin::Ui).empty());
  CHECK(known(0) == CameraKnown::None);
  CHECK(camera_rig(*t.settings().snapshot(), 0).focal_px == focal);
  CHECK(t.calibration_list()["rig"]["known"] == false);
  // What's stated, not measured (the mirror, what it's fixed to), leaves it so.
  REQUIRE(t.settings().set("rig.camera0.mirror", false, ChangeOrigin::Ui).empty());
  CHECK(known(0) == CameraKnown::None);
  // A measured number typed (its lens, its pose) types it in, in the same change.
  REQUIRE(t.settings().set("rig.camera0.focal_px", 600.0, ChangeOrigin::Ui).empty());
  CHECK(known(0) == CameraKnown::Typed);
  CHECK(t.calibration_list()["rig"]["known"] == true);
  // A procedure's (code's) numbers say how they're known themselves: nothing brought.
  CameraRig rig = camera_rig(*t.settings().snapshot(), 1);
  rig.calibration = CameraKnown::Iris;
  set_camera_rig(t.settings(), 1, rig, ChangeOrigin::Code);
  REQUIRE(t.settings().set("rig.camera1.yaw", 179.0, ChangeOrigin::Code).empty());
  CHECK(known(1) == CameraKnown::Iris);
  // From a remote client too, several at once.
  REQUIRE(t.settings().set({{"rig.camera1.x", 49.0}, {"rig.camera1.z", 1.0}}, ChangeOrigin::Remote).empty());
  CHECK(known(1) == CameraKnown::Typed);
  t.commands().invoke("rig.reset", {{"camera", 0}});
  t.commands().invoke("rig.reset", {{"camera", 1}});
}
