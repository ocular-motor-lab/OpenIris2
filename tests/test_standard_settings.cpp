// Standard settings (D538): the core declares what cameras and calibrations share; a component gives its limits.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <memory>
#include <string>

#include "openiris/component_catalog.hpp"
#include "openiris/rendered_eye.hpp"
#include "openiris/settings.hpp"
#include "openiris/source.hpp"
#include "openiris/standard_settings.hpp"
#include "openiris/synthetic.hpp"
#include "openiris/tracker.hpp"
#include "openiris/video_source.hpp"
#include "test_family.hpp"

using namespace oi;

namespace {

ParamDesc find(const Settings& s, const std::string& path) {
  for (const auto& d : s.descriptors()) {
    if (d.path == path) return d;
  }
  FAIL("not declared: " << path);
  return {};
}

bool declared(const Settings& s, const std::string& path) { return s.index_of(path) >= 0; }

/// A source with a serial number of its own, as Spinnaker's: the standards and one extra.
class SerialCameras : public FrameSource {
 public:
  [[nodiscard]] std::vector<CameraInfo> cameras() const override { return {{"A", FrameRole::Eye, 64, 48, 100.0}, {"B", FrameRole::Eye, 64, 48, 100.0}}; }
  [[nodiscard]] std::array<EyeRegion, kEyeCount> eye_mapping() const override { return {EyeRegion{0, {}, {}}, EyeRegion{1, {}, {}}}; }
  void declare_settings(Settings& s) override {
    for (int c = 0; c < 2; ++c) s.declare_text(camera_setting_path(id(), c, "serial"), "", "Serial number.");
  }
  [[nodiscard]] std::optional<CameraControls> camera_controls(int camera) const override {
    if (camera < 0 || camera >= 2) return std::nullopt;
    CameraControls c;
    c.device = IntLimits{0, 9, camera};
    return c;
  }
  bool grab(int, Frame&) override { return false; }
};

}  // namespace

TEST_CASE("a source declares the standards it offers, under the same names, and says so", "[standard-settings]") {
  SECTION("synthetic eyes: a window, exposure and gain for each of two cameras, and a frame rate") {
    Settings s;
    SyntheticEyeSource source;
    declare_source_settings(s, told("oi.cameras.synthetic", source));
    for (int c = 0; c < 2; ++c) {
      const std::string p = "source.cameras.synthetic.camera" + std::to_string(c) + ".";
      CHECK(find(s, p + "roi.x").standard == "camera.roi.x");
      CHECK(find(s, p + "roi.width").standard == "camera.roi.width");
      CHECK(find(s, p + "exposure").standard == "camera.exposure");
      CHECK(find(s, p + "exposure").units == "ms");
      CHECK_FALSE(find(s, p + "exposure").with_image);  // the Rig's (D585); the gain is shown with the image
      CHECK(find(s, p + "gain").units == "dB");
      CHECK_FALSE(find(s, p + "gain").simulation);  // the device's, not the simulated world's
      CHECK(s.mark_of(p + "exposure") == Mark::Stable);
      CHECK_FALSE(declared(s, p + "device"));  // a drawn camera has no device to name
      CHECK_FALSE(declared(s, p + "size.width"));
    }
    CHECK_FALSE(declared(s, "source.cameras.synthetic.camera2.exposure"));
    CHECK(find(s, "source.cameras.synthetic.frame_rate").standard == "source.frame_rate");
    CHECK(find(s, "source.cameras.synthetic.noise").standard.empty());  // an extra
    CHECK(s.mark_of("source.cameras.synthetic.noise") == Mark::Changing);
  }
  SECTION("the rendered eyes: the same names, other limits") {
    Settings synthetic, rendered;
    SyntheticEyeSource a;
    RenderedEyeSource b;
    declare_source_settings(synthetic, told("oi.cameras.synthetic", a));
    declare_source_settings(rendered, told("oi.cameras.rendered", b));
    const auto x = find(synthetic, "source.cameras.synthetic.camera0.exposure");
    const auto y = find(rendered, "source.cameras.rendered.camera0.exposure");
    CHECK(x.standard == y.standard);
    CHECK(x.type == y.type);
    CHECK(x.units == y.units);
    CHECK(declared(rendered, "source.cameras.rendered.camera7.gain"));
  }
  SECTION("a webcam is a camera: a device and a size to ask for, no window, exposure or gain") {
    Settings s;
    load_plugins();
    auto source = SourceRegistry::instance().create("oi.cameras.webcam", Json{{"type", "oi.cameras.webcam"}}, 0);
    REQUIRE(source);
    declare_source_settings(s, *source);
    const auto device = find(s, "source.cameras.webcam.camera0.device");
    CHECK(device.standard == "camera.device");
    CHECK(device.type == ParamType::Int);
    CHECK(device.typed);
    CHECK(find(s, "source.cameras.webcam.camera0.size.width").standard == "camera.size.width");
    CHECK(find(s, "source.cameras.webcam.frame_rate").standard == "source.frame_rate");
    CHECK_FALSE(declared(s, "source.cameras.webcam.camera0.roi.x"));
    CHECK_FALSE(declared(s, "source.cameras.webcam.camera0.exposure"));
    CHECK_FALSE(declared(s, "source.cameras.webcam.camera1.device"));
  }
  SECTION("a range that reaches a standard's special value offers it, in words") {
    Settings s;
    SyntheticEyeSource synthetic;
    declare_source_settings(s, told("oi.cameras.synthetic", synthetic));
    const auto width = find(s, "source.cameras.synthetic.camera0.roi.width");
    REQUIRE(width.named.size() == 1);
    CHECK(width.named[0].words == "whole sensor");
    const auto x = find(s, "source.cameras.synthetic.camera0.roi.x");
    CHECK(x.named.empty());  // it can't center the window: x does not reach -1
  }
}

TEST_CASE("changing a camera's device number clears its serial, which wins when it is not empty", "[standard-settings]") {
  CHECK(serial_path_of_device("source.spinnaker.cameras.camera3.device") == "source.spinnaker.cameras.camera3.serial");
  CHECK(serial_path_of_device("source.cameras.webcam.camera0.device") == "source.cameras.webcam.camera0.serial");
  CHECK(serial_path_of_device("source.cameras.webcam.device").empty());
  CHECK(serial_path_of_device("rig.camera0.device").empty());
  CHECK(serial_path_of_device("source.x.camera0.exposure").empty());

  Tracker t;
  t.use_source(test_source("serialcam", std::make_unique<SerialCameras>()));
  const std::string serial = "source.test.serialcam.camera1.serial", device = "source.test.serialcam.camera1.device";
  REQUIRE(t.settings().set(serial, std::string("S-123")).empty());
  // The source writes the device it found (Code): the serial stays.
  REQUIRE(t.settings().set(device, std::int64_t{0}, ChangeOrigin::Code).empty());
  CHECK(std::get<std::string>(t.settings().snapshot()->value(t.settings().index_of(serial))) == "S-123");
  // A person changes it: the serial goes with it, as one change.
  REQUIRE(t.settings().set(device, std::int64_t{1}, ChangeOrigin::Remote).empty());
  CHECK(std::get<std::string>(t.settings().snapshot()->value(t.settings().index_of(serial))).empty());
}

TEST_CASE("the calibrations' target grid is the core's declaration, with each component's limits", "[standard-settings]") {
  Tracker t;
  const auto all = describe_components("");
  int seen = 0;
  for (const auto& c : all) {
    if (c["kind"] != "calibration") continue;
    const std::string prefix = settings_address("calibration", c["id"].get<std::string>());
    for (const auto& s : c["settings"]) {
      const std::string path = s["path"];
      for (const char* leaf : {"targets", "amplitude", "aspect", "settle", "collect"}) {
        if (path != prefix + leaf) continue;
        ++seen;
        INFO(path);
        CHECK(s["mark"] == "stable");  // what the core declares as common is what it promises
        CHECK(s.value("units", "") == (std::string(leaf) == "amplitude" ? "deg" : std::string(leaf) == "settle" || std::string(leaf) == "collect" ? "s" : ""));
      }
    }
  }
  CHECK(seen >= 10);  // oi.gaze.eye_model and oi.gaze.regression: five each
  // The sixth, `repeats`, came after the five were promised: it is declared beside them with no standard, so it is changing (D546).
  int repeats = 0;
  for (const auto& c : all) {
    if (c["kind"] != "calibration") continue;
    const std::string prefix = settings_address("calibration", c["id"].get<std::string>());
    for (const auto& s : c["settings"]) {
      if (s["path"] != prefix + "repeats") continue;
      ++repeats;
      INFO(s["path"]);
      CHECK(s["mark"] == "changing");
      CHECK(s["default"] == 1);  // one pass: the grid as it was
      CHECK(s["range"] == Json::array({1, 10}));
      CHECK_FALSE(s.contains("standard"));
    }
  }
  CHECK(repeats >= 2);
  for (const auto& c : all) {
    if (c["id"] != "oi.gaze.regression") continue;
    const auto targets = std::find_if(c["settings"].begin(), c["settings"].end(), [](const auto& x) { return x["path"] == "calibration.gaze.regression.targets"; });
    REQUIRE(targets != c["settings"].end());
    CHECK((*targets)["choices"] == nlohmann::json::array({"9", "13"}));  // the counts its map can be fitted on
  }
}

TEST_CASE("a setting named blur is an integer in pixels, wherever it is declared", "[standard-settings]") {
  Tracker t;
  int seen = 0;
  // Every component, the sources too: the rendered eyes' optics have a Gaussian's σ, a decimal number, which is why it is
  // `optics_blur` and not `blur` (the PI, 2026-11-30).
  bool optics = false;
  for (const auto& c : describe_components("")) {
    for (const auto& s : c["settings"]) {
      optics = optics || s["path"] == "source.cameras.rendered.optics_blur";
      const std::string path = s["path"];
      if (path.size() < 5 || path.compare(path.size() - 5, 5, ".blur") != 0) continue;
      ++seen;
      INFO(path);
      CHECK(s["type"] == "int");
      CHECK(s["units"] == "px");
    }
  }
  CHECK(seen >= 2);
  CHECK(optics);
}
