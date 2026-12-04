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
  Frame frame;
  double last = -1;
  for (int i = 0; i < 5; ++i) {
    REQUIRE(source->grab(0, frame));
    const auto& info = frame.info();
    CHECK(frame.width() > 0);
    CHECK(frame.height() > 0);
    CHECK(std::isfinite(info.hw_timestamp));
    CHECK(info.hw_timestamp > last);  // the capture clock moves on
    last = info.hw_timestamp;
    CHECK(info.host_timestamp > 0);
  }
  source->stop();
  source->close();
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
