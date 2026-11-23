// The Cameras stage (PLUGINS-SPEC 8.14 (d)): a camera calibrated by the iris, and nothing that needs
// the cameras running until they're calibrated.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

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

TEST_CASE("by the iris: the camera made shows that iris as wide as it was marked") {
  // An iris 170 px across, the front of the eye 36.5 mm from the camera: the camera made from them,
  // and the default eye where a typical head has it, looking into the camera, through it.
  CameraRig was;
  was.mirror = true;
  was.head_fixed = true;
  was.focal_px = 99;  // what was there before: none of it kept but the mirror and what it's fixed to
  was.k1 = 0.3;
  CameraRig rig;
  REQUIRE(camera_by_iris(was, 0, 640, 480, 170.0, kTypicalIrisMm, 36.5, {kNaN, kNaN}, rig));
  CHECK(rig.calibration == CameraKnown::Iris);
  CHECK(rig.mirror);
  CHECK(rig.k1 == 0.0);
  CHECK(rig.sensor_width == 640);
  CHECK(rig.principal_x == 0.0);
  Eye3D eye;
  eye.center = {.x = 0.0, .y = 0.5 * kTypicalEyeDistanceMm, .z = 0.0};
  eye.kappa_h = typical_kappa_h_deg(0);
  eye.camera = rig_camera(rig);
  eye.iris_mm = kTypicalIrisMm;
  REQUIRE(eye.camera.lens.known);
  const Vec3 to_camera = eye.camera.position() - eye.center;
  CHECK_THAT(norm(to_camera), WithinAbs(36.5 + EyeShape{}.apex_mm(), 1e-9));
  Ellipse limbus;
  REQUIRE(limbus_in_image(eye, eye_orientation(to_camera / norm(to_camera), 0.0), limbus));
  CHECK_THAT(limbus.major, WithinRel(170.0, 1e-9));
  CHECK_THAT(limbus.minor / limbus.major, WithinAbs(1.0, 0.01));  // round but for kappa (5°: 0.994): looking into it
  // Nothing to make a camera from.
  CameraRig none;
  CHECK_FALSE(camera_by_iris(was, 0, 640, 480, 0.0, kTypicalIrisMm, 36.5, {kNaN, kNaN}, none));
  CHECK_FALSE(camera_by_iris(was, 0, 0, 0, 170.0, kTypicalIrisMm, 36.5, {kNaN, kNaN}, none));
}

TEST_CASE("by the iris: the camera turned so the pupil shows where it was found") {
  // The pupil found off the image's center: the camera made turns so the default eye, its kappa
  // typical, looking into it, shows its pupil there; through a mirror or not, each eye, its iris as
  // wide as marked.
  for (const bool mirror : {true, false}) {
    for (const int e : {0, 1}) {
      INFO((mirror ? "mirrored, " : "") << "eye " << e);
      CameraRig was;
      was.mirror = mirror;
      const Point found{392.0, 201.5};
      CameraRig rig;
      REQUIRE(camera_by_iris(was, e, 640, 480, 170.0, kTypicalIrisMm, 36.5, found, rig));
      Eye3D eye;
      eye.center = {.x = 0.0, .y = (e == 0 ? 0.5 : -0.5) * kTypicalEyeDistanceMm, .z = 0.0};
      eye.kappa_h = typical_kappa_h_deg(e);
      eye.camera = rig_camera(rig);
      eye.iris_mm = kTypicalIrisMm;
      const Vec3 to_camera = eye.camera.position() - eye.center;
      CHECK_THAT(norm(to_camera), WithinAbs(36.5 + EyeShape{}.apex_mm(), 1e-9));  // still where it was put
      double x = 0, y = 0;
      REQUIRE(eye_project(eye, to_camera / norm(to_camera), 0.0, x, y));
      CHECK_THAT(x, WithinAbs(found.x, 1e-6));
      CHECK_THAT(y, WithinAbs(found.y, 1e-6));
      Ellipse limbus;
      REQUIRE(limbus_in_image(eye, eye_orientation(to_camera / norm(to_camera), 0.0), limbus));  // looking into it
      CHECK_THAT(limbus.major, WithinRel(170.0, 1e-9));  // as wide as marked where it was found
    }
  }
}

TEST_CASE("the cameras: nothing that needs them runs until they're calibrated; by the iris calibrates them") {
  Tracker t;  // the synthetic eyes: their cameras exact (typed)
  t.commands().invoke("calibration.set", {{"steps", Json::array({"gaze.eye_model"})}});
  REQUIRE(t.models().get("oi/model/camera"));
  const double exact = camera_rig(*t.settings().snapshot(), 0).focal_px;
  // A camera not calibrated: no cameras' model, and the 3D eye model's procedures wait.
  REQUIRE(t.settings().set("rig.camera0.calibration", std::string("none")).empty());
  CHECK_FALSE(t.models().get("oi/model/camera"));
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
  // them), the iris found on each, the front of the eye 36.5 mm away (the synthetic camera's 50 mm
  // to the eye's center).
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
  const Json done = t.commands().invoke("cameras.by_iris", {{"distance_mm", 36.5}, {"cameras", marked}});
  INFO(done.dump());
  t.commands().invoke("tracking.stop");
  CHECK(done["cameras"][0]["calibration"] == "iris");
  CHECK(done["cameras"][1]["calibration"] == "iris");
  REQUIRE(t.models().get("oi/model/camera"));
  CHECK_FALSE(waiting());
  // The synthetic eyes draw the typical iris at their pixel size at the pupil's depth, 0.46 mm
  // farther than the limbus by the iris takes: its focal length 1.2 % short of theirs, give or take
  // the edge found (measured 2026-11-22).
  const double by_iris = camera_rig(*t.settings().snapshot(), 0).focal_px;
  WARN("the synthetic camera's focal length " << exact << " px; by the iris " << by_iris << " px");
  CHECK_THAT(by_iris, WithinRel(exact, 0.03));
  // Kept on this computer: a tracker started again has it.
  {
    Tracker again;
    CHECK(camera_rig(*again.settings().snapshot(), 0).calibration == CameraKnown::Iris);
  }
  t.commands().invoke("rig.reset", {{"camera", 0}});
  t.commands().invoke("rig.reset", {{"camera", 1}});
  CHECK(camera_rig(*t.settings().snapshot(), 0).calibration == CameraKnown::Typed);
}

TEST_CASE("the cameras: a number a person types types the camera in; forgotten, it isn't calibrated") {
  Tracker t;  // the synthetic eyes: their cameras exact (typed)
  auto known = [&](int c) { return camera_rig(*t.settings().snapshot(), c).calibration; };
  // Forgotten (Settings, Rig): not calibrated, its numbers kept.
  const double focal = camera_rig(*t.settings().snapshot(), 0).focal_px;
  REQUIRE(t.settings().set("rig.camera0.calibration", std::string("none"), ChangeOrigin::Ui).empty());
  CHECK(known(0) == CameraKnown::None);
  CHECK(camera_rig(*t.settings().snapshot(), 0).focal_px == focal);
  CHECK_FALSE(t.models().get("oi/model/camera"));
  // What's stated, not measured (the mirror, what it's fixed to), leaves it so.
  REQUIRE(t.settings().set("rig.camera0.mirror", false, ChangeOrigin::Ui).empty());
  CHECK(known(0) == CameraKnown::None);
  // A measured number typed (its lens, its pose) types it in, in the same change.
  REQUIRE(t.settings().set("rig.camera0.focal_px", 600.0, ChangeOrigin::Ui).empty());
  CHECK(known(0) == CameraKnown::Typed);
  CHECK(t.models().get("oi/model/camera"));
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
