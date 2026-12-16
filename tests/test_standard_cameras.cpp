// The standard cameras (D610, issue 152): the source is a core one, listed with its settings; the computer's cameras are listed and, where this
// one has a camera and may use it, opened and read for a few frames. A computer with none (or none allowed) skips the part that needs one.
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <stdexcept>

#include "openiris/clock.hpp"
#include "openiris/frame.hpp"
#include "openiris/source.hpp"
#include "openiris/tracker.hpp"
#include "openiris/video_source.hpp"

using namespace oi;

TEST_CASE("the capture clock is a clock like the hardware's: its own epoch, zeroed at the first frame") {
  CHECK(std::string(to_string(CameraClock::Capture)) == "capture");
  CHECK(camera_clock_named("capture") == CameraClock::Capture);
  CHECK(camera_time_zero(CameraClock::Capture, std::nan(""), 1234.5) == 1234.5);
  CHECK(camera_time_zero(CameraClock::Capture, 77.25, 1234.5) == 77.25);
}

TEST_CASE("standard cameras: the source is registered with the standard settings, and infrared") {
  Tracker t;
  const auto source = make_standard_cameras_source(2);
  REQUIRE(source);
  const auto cameras = source->cameras();
  REQUIRE(cameras.size() == 2);
  for (const auto& c : cameras) {
    CHECK(c.clock == CameraClock::Capture);
    CHECK(c.role == FrameRole::Eye);  // infrared is the default: cameras of the eyes, luminance only
    CHECK_FALSE(c.color);
  }
  CHECK_FALSE(source->cameras_triggered_together());
  CHECK(source->camera_controls(0).has_value());
  CHECK(source->camera_controls(1)->device->def == 1);
  CHECK_FALSE(source->camera_controls(8).has_value());
  // The exposure is offered for every slot (0: as long as the frame rate allows); whether a camera has the control is said when it is open
  // (the report's exposure and note), not by what is declared.
  REQUIRE(source->camera_controls(0)->exposure_ms.has_value());
  CHECK(source->camera_controls(0)->exposure_ms->min == 0);
  CHECK_FALSE(source->camera_controls(0)->gain_db.has_value());
}

TEST_CASE("standard cameras: the computer's cameras are listed, and one that opens gives frames on the capture clock", "[camera]") {
  const auto devices = list_standard_cameras();
  INFO(devices.size() << " camera(s) listed");
  if (devices.empty()) SKIP("this computer lists no camera");
  auto source = make_standard_cameras_source(1);
  try {
    source->open();
  } catch (const std::runtime_error& e) {
    SKIP(std::string("the camera can't be used here: ") + e.what());
  }
  source->start(Pacing::RealTime);
  // Frames come from a pool sized for the cameras as the source reports them once opened, as the engine makes it.
  const auto cameras = source->cameras();
  INFO(cameras[0].name << " " << cameras[0].width << " x " << cameras[0].height << " at " << cameras[0].frame_rate << " Hz");
  FramePool pool(2, cameras[0].width, cameras[0].height);
  const FrameRef ref = pool.acquire();
  Frame& frame = *ref.writable();
  double last = -1;
  for (int i = 0; i < 5; ++i) {
    REQUIRE(source->grab(0, frame));
    const auto& info = frame.info();
    CHECK(frame.width() == cameras[0].width);
    CHECK(frame.height() == cameras[0].height);
    CHECK(std::isfinite(info.hw_timestamp));
    CHECK(info.hw_timestamp > last);  // the capture clock moves on
    last = info.hw_timestamp;
    CHECK(info.host_timestamp > 0);
  }
  source->stop();
  source->close();
}

TEST_CASE("standard cameras: an infrared camera's exposure is set within a frame, or its report says why it can't be", "[camera]") {
  if (list_standard_cameras().empty()) SKIP("this computer lists no camera");
  Tracker t;
  REQUIRE(t.load_profile("Standard IR cameras, one camera on one eye").empty());
  try {
    t.commands().invoke("tracking.start");
  } catch (const std::exception& e) {
    SKIP(std::string("the camera can't be used here: ") + e.what());
  }
  const double start = now();
  while (t.stats().live_processed < 5 && now() - start < 10) sleep_until(now() + 0.05);
  const auto report = t.source()->report(0);
  const double rate = t.source()->cameras()[0].frame_rate;
  t.commands().invoke("tracking.stop");
  REQUIRE(report.has_value());
  INFO("exposure " << report->exposure_ms << " ms at " << rate << " Hz; note \"" << report->note << "\"");
  // The profile's exposure is 0: manual, as long as the frame allows. A camera with the control reports the exposure it took, within one frame;
  // one without says why in the note.
  if (std::isfinite(report->exposure_ms)) {
    CHECK(report->exposure_ms > 0);
    CHECK(report->exposure_ms <= 1000.0 / rate * 1.02);
  } else {
    CHECK_FALSE(report->note.empty());
  }
}

TEST_CASE("standard cameras: a profile names the source, and its rig (cameras, what each sees) is the source's", "[camera]") {
  namespace fs = std::filesystem;
  const fs::path folder = fs::temp_directory_path() / ("openiris2-test-standard-" + std::to_string(std::rand()));
  fs::create_directories(folder);
  std::ofstream(folder / "ir.json") << R"({"openiris2_profile": 6, "name": "Standard IR test", "source": {"type": "oi.cameras.standard"},
    "pipeline": {"eye": ["oi.pupil.centroid"]}, "calibration": ["oi.gaze.regression"], "settings": {"rig.cameras": 2}})";
  Tracker t;
  t.settings().set("profiles.folder", folder.string());
  REQUIRE(t.load_profile("Standard IR test").empty());
  auto* source = t.source();
  REQUIRE(source);
  CHECK(source->id() == "oi.cameras.standard");
  const auto cameras = source->cameras();
  REQUIRE(cameras.size() == 2);
  CHECK(cameras[0].role == FrameRole::Eye);
  CHECK(source->eye_mapping()[0].camera == 0);
  CHECK(source->eye_mapping()[1].camera == 1);
  fs::remove_all(folder);
}

TEST_CASE("standard cameras: the IR profiles load, each with the cameras it names", "[camera]") {
  struct Rig {
    const char* name;
    std::size_t cameras;
  };
  for (const Rig& rig : {Rig{"Standard IR cameras, one camera per eye", 2}, Rig{"Standard IR cameras, one camera for both eyes", 1},
                         Rig{"Standard IR cameras, one camera on one eye", 1}}) {
    CAPTURE(rig.name);
    Tracker t;
    REQUIRE(t.load_profile(rig.name).empty());
    REQUIRE(t.plugin_problems().empty());
    auto* source = t.source();
    REQUIRE(source);
    CHECK(source->id() == "oi.cameras.standard");
    CHECK(source->cameras().size() == rig.cameras);
    CHECK(source->cameras()[0].role == FrameRole::Eye);
  }
}

TEST_CASE("standard cameras: a face profile (infrared off) runs the webcam's pipeline on the system's frames, in color", "[camera]") {
  namespace fs = std::filesystem;
  if (list_standard_cameras().empty()) SKIP("this computer lists no camera");
  const fs::path folder = fs::temp_directory_path() / ("openiris2-test-standard-face-" + std::to_string(std::rand()));
  fs::create_directories(folder);
  std::ofstream(folder / "face.json") << R"({"openiris2_profile": 6, "name": "Standard face test", "source": {"type": "oi.cameras.standard"},
    "pipeline": {"frameset": ["webcam.face.mediapipe", "oi.head.sensor", "webcam.eyes.mediapipe"], "eye": ["webcam.iris.mediapipe"]},
    "calibration": ["oi.gaze.regression"],
    "settings": {"rig.cameras": 1, "rig.camera0.sees": "face", "rig.camera0.focal_px": 2000.0, "rig.camera0.x": 600.0, "rig.camera0.yaw": 180.0,
                 "rig.camera0.fixed_to": "world", "source.cameras.standard.infrared": false, "source.cameras.standard.camera0.size.width": 1280,
                 "source.cameras.standard.camera0.size.height": 720}})";
  Tracker t;
  t.settings().set("profiles.folder", folder.string());
  const auto problems = t.load_profile("Standard face test");
  INFO(problems.size() << " problem(s) loading it");
  REQUIRE(problems.empty());
  REQUIRE(t.source()->cameras().size() == 1);
  CHECK(t.source()->cameras()[0].role == FrameRole::Face);
  CHECK(t.source()->cameras()[0].color);
  try {
    t.commands().invoke("tracking.start");
  } catch (const std::exception& e) {
    fs::remove_all(folder);
    SKIP(std::string("the camera can't be used here: ") + e.what());
  }
  const double start = now();
  while (t.stats().live_processed < 20 && now() - start < 20) sleep_until(now() + 0.05);
  t.commands().invoke("tracking.stop");
  CHECK(t.stats().live_processed >= 20);
  fs::remove_all(folder);
}
