// The Teledyne cameras' arrangement (spinnaker_plan.hpp), on every computer: which connected
// camera each camera is, the leader, the start order and the USB bandwidth, for one to eight
// cameras. With the Spinnaker SDK, also the source's settings for that many cameras, set up while
// stopped without opening one. How their frames make frame sets is the engine's, tested in
// tests/test_tracker.cpp with five triggered cameras.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <stdexcept>
#include <string>
#include <vector>

#include "../spinnaker_plan.hpp"

#if defined(OPENIRIS_TEST_HAVE_SPINNAKER)
#include <nlohmann/json.hpp>

#include "openiris/plugin_loader.hpp"
#include "openiris/source.hpp"
#include "openiris/tracker.hpp"
#endif

using namespace oi;
using namespace oi::spinnaker;

TEST_CASE("spinnaker: the exposure asked for, and the note where the camera applied something else") {
  // 0 asks for as long as the frame rate allows: the period less 0.5 ms; no exposure is longer than the period less 0.1 ms.
  CHECK(exposure_us_asked(0, 500) == 1500.0);
  CHECK(exposure_us_asked(1.0, 500) == 1000.0);
  CHECK(exposure_us_asked(5.0, 500) == 1900.0);
  // What the camera applied is what it is: no note where it is what was asked, to its steps.
  CHECK(applied_note(1.0, 1.001, 500, 9.0, 9.0).empty());
  CHECK(applied_note(0, 1.5, 500, 9.0, 9.0).empty());           // 0: as long as the rate allows, nothing asked of it
  CHECK(applied_note(1.0, kNaN, 500, 9.0, kNaN).empty());       // it couldn't say: no note made of nothing
  // An exposure longer than the frame rate allows is cut, and it says why.
  CHECK(applied_note(5.0, 1.9, 500, 9.0, 9.0) == "exposure limited by the frame rate");
  // One inside the period that the camera still cut: its own range.
  CHECK(applied_note(0.001, 0.0275, 500, 9.0, 9.0) == "exposure limited to the camera's range");
  CHECK(applied_note(1.0, 1.0, 500, 60.0, 48.0) == "gain limited to the camera's range");
  CHECK(applied_note(5.0, 1.9, 500, 60.0, 48.0) == "exposure limited by the frame rate; gain limited to the camera's range");
}

TEST_CASE("spinnaker: as many cameras as a frame set holds, any of them the leader") {
  REQUIRE(kMaxSpinCameras == kMaxCameras);
  const auto choices = leader_choices();
  REQUIRE(choices.size() == static_cast<std::size_t>(kMaxCameras));
  CHECK(choices.front() == "camera 0");
  CHECK(choices.back() == "camera " + std::to_string(kMaxCameras - 1));
  CHECK(leader_index("camera 0", 5) == 0);
  CHECK(leader_index("camera 4", 5) == 4);
  // One camera triggers nothing: it runs on its own clock, whatever the choice.
  CHECK(leader_index("camera 3", 1) == 0);
  // A leader beyond the cameras used: said, with what to do.
  try {
    (void)leader_index("camera 4", 3);
    FAIL("camera 4 led three cameras");
  } catch (const std::runtime_error& e) {
    const std::string m = e.what();
    CHECK(m.find("camera 4") != std::string::npos);
    CHECK(m.find("0 to 2") != std::string::npos);
  }
  CHECK_THROWS_AS(leader_index("camera 9", 5), std::runtime_error);
}

TEST_CASE("spinnaker: every follower starts before the leader, so all first frames are its first exposure") {
  CHECK(start_order(1, 0) == std::vector<int>{0});
  CHECK(start_order(2, 0) == std::vector<int>{1, 0});
  CHECK(start_order(2, 1) == std::vector<int>{0, 1});
  CHECK(start_order(5, 0) == std::vector<int>{1, 2, 3, 4, 0});
  CHECK(start_order(5, 3) == std::vector<int>{0, 1, 2, 4, 3});
  for (int n = 1; n <= kMaxCameras; ++n) {
    for (int lead = 0; lead < n; ++lead) {
      const auto order = start_order(n, lead);
      REQUIRE(order.size() == static_cast<std::size_t>(n));
      CHECK(order.back() == lead);
      auto sorted = order;
      std::sort(sorted.begin(), sorted.end());
      for (int c = 0; c < n; ++c) CHECK(sorted[static_cast<std::size_t>(c)] == c);  // each camera once
    }
  }
}

TEST_CASE("spinnaker: each camera by its serial when it's connected, else the next one in Spinnaker's order") {
  const std::vector<std::string> connected = {"A", "B", "C", "D", "E"};
  SECTION("no serials: Spinnaker's order") {
    const auto a = assign_cameras({"", "", "", "", ""}, {0, 1, 2, 3, 4}, connected);
    CHECK(a.connected == std::vector<int>{0, 1, 2, 3, 4});
    CHECK(a.notes.empty());
  }
  SECTION("every serial: whatever order Spinnaker lists them in") {
    const auto a = assign_cameras({"E", "C", "A", "D", "B"}, {0, 1, 2, 3, 4}, connected);
    CHECK(a.connected == std::vector<int>{4, 2, 0, 3, 1});
    CHECK(a.notes.empty());
  }
  SECTION("some serials: the others fill in, in order, with the cameras not taken") {
    const auto a = assign_cameras({"", "D", "", "A"}, {0, 1, 2, 3}, connected);
    CHECK(a.connected == std::vector<int>{1, 3, 2, 0});
    CHECK(a.notes.empty());
  }
  SECTION("a serial not connected: said, and the next camera found") {
    const auto a = assign_cameras({"B", "Z", "C"}, {0, 1, 2}, connected);
    CHECK(a.connected == std::vector<int>{1, 0, 2});
    REQUIRE(a.notes.size() == 1);
    CHECK(a.notes[0].find("camera 1") != std::string::npos);
    CHECK(a.notes[0].find("Z") != std::string::npos);
  }
  SECTION("a serial given twice: the first camera's, said for the second") {
    const auto a = assign_cameras({"C", "C", ""}, {0, 1, 2}, connected);
    CHECK(a.connected == std::vector<int>{2, 0, 1});
    REQUIRE(a.notes.size() == 1);
    CHECK(a.notes[0].find("camera 1") != std::string::npos);
  }
  SECTION("no serials: the device numbers choose, so 0 and 1 swap the cameras") {
    const auto a = assign_cameras({"", "", ""}, {1, 0, 2}, connected);
    CHECK(a.connected == std::vector<int>{1, 0, 2});
    CHECK(a.notes.empty());
  }
  SECTION("a serial wins over the device number, and the numbers of the others keep to the cameras not taken") {
    const auto a = assign_cameras({"B", "", ""}, {3, 1, 0}, connected);
    CHECK(a.connected == std::vector<int>{1, 2, 0});  // camera 1 asks for 1, taken by the serial: the next free
    CHECK(a.notes.empty());
  }
  SECTION("a device number beyond the cameras found: the next one") {
    const auto a = assign_cameras({"", ""}, {9, 0}, connected);
    CHECK(a.connected == std::vector<int>{1, 0});
  }
  SECTION("fewer connected than wanted") {
    CHECK_THROWS_AS(assign_cameras({"", "", ""}, {0, 1, 2}, {"A", "B"}), std::runtime_error);
  }
}

TEST_CASE("spinnaker: what the cameras send, per USB link, against what a USB 3 host controller carries") {
  // The Blackfly S BFS-U3-04S2M as used: 720 x 450 Mono8 at 500 Hz.
  const double one = mono8_bytes_per_second(720, 450, 500);
  CHECK(one == 162e6);
  // Two on a controller fit; a third doesn't.
  const auto loads = link_loads({"usb1", "usb1", "usb2", "usb2", "usb2"}, {one, one, one, one, one});
  REQUIRE(loads.size() == 2);
  CHECK(loads[0].link == "usb1");
  CHECK(loads[0].cameras == std::vector<int>{0, 1});
  CHECK(loads[0].bytes_per_second == 2 * one);
  CHECK_FALSE(loads[0].too_much());
  CHECK(loads[1].cameras == std::vector<int>{2, 3, 4});
  CHECK(loads[1].too_much());
  // The five-camera bar spread over three controllers: none too much.
  for (const auto& l : link_loads({"a", "b", "c", "a", "b"}, {one, one, one, one, one})) CHECK_FALSE(l.too_much());
  // Smaller images: more cameras fit on one.
  const double small = mono8_bytes_per_second(320, 240, 500);
  CHECK_FALSE(link_loads({"a", "a", "a", "a"}, {small, small, small, small})[0].too_much());
  // A camera whose link Spinnaker doesn't say is left out.
  const auto partial = link_loads({"a", "", "a"}, {one, one, one});
  REQUIRE(partial.size() == 1);
  CHECK(partial[0].cameras == std::vector<int>{0, 2});
  CHECK(camera_list({3}) == "3");
  CHECK(camera_list({1, 2, 3, 4}) == "1, 2, 3 and 4");
}

#if defined(OPENIRIS_TEST_HAVE_SPINNAKER)
TEST_CASE("spinnaker: up to eight cameras set up while stopped, without opening one") {
  load_plugins();
  Tracker t;
  t.commands().invoke("source.set", {{"type", "spinnaker.cameras"}});
  auto set = [&](const std::string& path, const nlohmann::json& v) {
    t.commands().invoke("settings.set", {{"path", path}, {"value", v}});
  };
  set("rig.cameras", 5);
  const auto cams = t.source()->cameras();
  REQUIRE(cams.size() == 5);
  for (const auto& c : cams) CHECK(c.frame_rate == 500.0);
  // Every camera's own settings, up to the most there can be.
  const auto all = t.settings().to_json();
  for (int c = 0; c < kMaxCameras; ++c) {
    const std::string p = "source.spinnaker.cameras.camera" + std::to_string(c) + ".";
    CHECK(all.contains(p + "serial"));
    CHECK(all.contains(p + "device"));
    CHECK(all.contains(p + "roi.width"));
    CHECK(all.contains(p + "exposure"));
    CHECK(all.contains(p + "gain"));
  }
  CHECK_THROWS(set("rig.cameras", kMaxCameras + 1));
  // Cameras 0 and 1 see the eyes until told otherwise (the rig's declared defaults); the others nothing.
  CHECK(all.at("rig.camera0.sees") == "left eye");
  CHECK(all.at("rig.camera1.sees") == "right eye");
  CHECK(all.at("rig.camera4.sees") == "nothing");
  // A leader beyond the cameras used: Start says so before any camera is touched.
  set("source.spinnaker.cameras.leader", "camera 4");
  set("rig.cameras", 3);
  try {
    t.start();
    FAIL("started three cameras led by camera 4");
  } catch (const std::exception& e) {
    const std::string m = e.what();
    INFO(m);
    CHECK(m.find("camera 4") != std::string::npos);
    CHECK(m.find("choose one of them") != std::string::npos);
  }
  CHECK(t.state() != State::Tracking);
}

TEST_CASE("spinnaker: the five-camera profile gives the rendered bar's six views, each with its pupil sizes") {
  load_plugins();
  Tracker t;
  REQUIRE(t.load_profile("Blackfly cameras, five on a bar").empty());
  REQUIRE(t.source()->cameras().size() == 5);
  // Camera 0 sees both eyes; 1 and 3 the left, 2 and 4 the right: three views of each eye, in
  // camera order, as the rendered five-camera rig's.
  const auto views = t.views();
  REQUIRE(views.size() == 6);
  const std::vector<int> cameras_of_views = {0, 1, 3, 0, 2, 4};
  for (std::size_t v = 0; v < views.size(); ++v) {
    INFO("view " << v);
    CHECK(views[v].camera == cameras_of_views[v]);
    CHECK(views[v].eye == (v < 3 ? Eye::Left : Eye::Right));
  }
  const auto all = t.settings().to_json();
  CHECK(all.at("pipeline.pupil.min_radius.left_2") == 0.75);  // the close-up's, mm (40 px at its 0.0188 mm a pixel)
  CHECK(all.at("pipeline.pupil.min_radius.right_3") == 0.8);  // the side camera's, mm (15 px at its 0.0531 mm a pixel)
  CHECK(all.at("source.spinnaker.cameras.leader") == "camera 0");
}
#endif
