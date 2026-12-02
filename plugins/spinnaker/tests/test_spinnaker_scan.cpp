// The whole sensor of a camera that streams a window (spinnaker_scan.hpp), on every computer: a fake camera with a sensor of known pixels, a
// window that moves in steps and clamps, and a delay (frames on their way keep coming from the old place after a move).
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "../spinnaker_scan.hpp"

using namespace oi::spinnaker;

namespace {

std::uint8_t sensor_pixel(int x, int y) { return static_cast<std::uint8_t>((x * 7 + y * 13 + ((x * y) >> 4)) & 255); }

/// A camera: a sensor, a window `tile_w` × `tile_h` that sits where the last move put it after `delay` more frames, in steps of `x_inc` and
/// `y_inc`, and no farther than the sensor allows.
class FakeCamera : public SensorGrab::Camera {
 public:
  FakeCamera(int sensor_w, int sensor_h, int tile_w, int tile_h, int x_inc, int y_inc, int x, int y, int delay)
      : l_{sensor_w, sensor_h, tile_w, tile_h, x_inc, y_inc, sensor_w - tile_w, sensor_h - tile_h}, x_(x), y_(y), delay_(delay) {}

  ScanLimits limits() override { return l_; }
  std::pair<int, int> place() override { return {x_, y_}; }
  std::pair<int, int> move(int x, int y) override {
    moves.emplace_back(x, y);
    if (refuse) throw std::runtime_error("the camera refused to move its window");
    pending_x_ = std::clamp(x / l_.x_inc * l_.x_inc, 0, l_.x_max);
    pending_y_ = std::clamp(y / l_.y_inc * l_.y_inc, 0, l_.y_max);
    countdown_ = delay_ + 1;  // the frames from before the move, then the first from the new place
    return {pending_x_, pending_y_};
  }

  /// The next frame the camera sends: from where the window is, one frame on.
  bool offer(SensorGrab& grab) {
    if (countdown_ > 0 && --countdown_ == 0) apply();
    std::vector<std::uint8_t> pixels(static_cast<std::size_t>(l_.tile_w) * static_cast<std::size_t>(l_.tile_h));
    for (int r = 0; r < l_.tile_h; ++r) {
      for (int c = 0; c < l_.tile_w; ++c) pixels[static_cast<std::size_t>(r * l_.tile_w + c)] = sensor_pixel(x_ + c, y_ + r);
    }
    const int w = wrong_size ? l_.tile_w - 8 : l_.tile_w;
    return grab.on_frame(*this, x_, y_, w, l_.tile_h, pixels.data(), static_cast<std::size_t>(l_.tile_w));
  }

  [[nodiscard]] std::pair<int, int> window() const { return {x_, y_}; }

  bool refuse = false;
  bool wrong_size = false;
  std::vector<std::pair<int, int>> moves;

 private:
  void apply() {
    x_ = pending_x_;
    y_ = pending_y_;
  }
  ScanLimits l_;
  int x_, y_, delay_;
  int pending_x_ = 0, pending_y_ = 0, countdown_ = 0;
};

/// The picture is the sensor's: every pixel the sensor's own, up to `covered` columns, and white (255, what no tile covered) beyond.
bool is_sensor(const SensorGrab::Picture& p, int w, int h, int covered = -1) {
  if (covered < 0) covered = w;
  if (p.width != w || p.height != h || p.pixels.size() != static_cast<std::size_t>(w) * static_cast<std::size_t>(h)) return false;
  for (int y = 0; y < h; ++y) {
    for (int x = 0; x < w; ++x) {
      const std::uint8_t want = x < covered ? sensor_pixel(x, y) : 255;
      if (p.pixels[static_cast<std::size_t>(y * w + x)] != want) return false;
    }
  }
  return true;
}

/// Frames until the grab says it has nothing more to do (at most `most`).
int run(FakeCamera& camera, SensorGrab& grab, int most = 2000) {
  int frames = 0;
  while (frames < most) {
    ++frames;
    if (camera.offer(grab)) break;
  }
  return frames;
}

}  // namespace

TEST_CASE("spinnaker scan: the places of the window cover the sensor, the last at the edge") {
  CHECK(scan_places(2048, 720, 8, 1328) == std::vector<int>{0, 720, 1328});
  CHECK(scan_places(1536, 450, 2, 1086) == std::vector<int>{0, 450, 900, 1086});
  CHECK(scan_places(640, 640, 8, 0) == std::vector<int>{0});  // the window is the sensor
  CHECK(scan_places(1000, 300, 16, 700) == std::vector<int>{0, 288, 576, 688});  // the step is the window's, down to the camera's step; 700 is not a place
}

TEST_CASE("spinnaker scan: the sensor is the tiles put together, whatever the delay of the window's move") {
  for (const int delay : {0, 1, 3}) {
    INFO("delay " << delay << " frames");
    FakeCamera camera(2048, 1536, 720, 450, 8, 2, 664, 544, delay);
    SensorGrab grab;
    const int frames = run(camera, grab);
    REQUIRE(frames < 2000);
    const SensorGrab::Picture picture = grab.wait(1.0);
    CHECK(is_sensor(picture, 2048, 1536));
    CHECK(camera.moves.back() == std::pair<int, int>{664, 544});  // the window is sent back where it was ...
    for (int i = 0; i <= delay; ++i) (void)camera.offer(grab);
    CHECK(camera.window() == std::pair<int, int>{664, 544});      // ... and gets there after the frames on their way
    CHECK(frames <= 12 * (delay + 2));  // the tiles, each a frame after its delay, and the frame that asked for the first
  }
}

TEST_CASE("spinnaker scan: a camera that snaps the window's place to its steps is read where it really sits") {
  // A window whose size is not a multiple of its step (the farthest place, 1320, is not a place: 1312 is, and 8 columns are left white).
  FakeCamera camera(2048, 1536, 728, 450, 16, 2, 96, 100, 1);
  SensorGrab grab;
  run(camera, grab);
  CHECK(is_sensor(grab.wait(1.0), 2048, 1536, 2040));
}

TEST_CASE("spinnaker scan: a window that is the sensor takes one frame, and no window moves") {
  FakeCamera camera(640, 480, 640, 480, 8, 2, 0, 0, 2);
  SensorGrab grab;
  CHECK(run(camera, grab) == 1);
  CHECK(is_sensor(grab.wait(1.0), 640, 480));
  CHECK(camera.moves.size() == 1);  // only back to where it was: nowhere
}

TEST_CASE("spinnaker scan: a window already at the first tile takes it from the first frame") {
  FakeCamera camera(1000, 500, 500, 500, 2, 2, 0, 0, 0);
  SensorGrab grab;
  run(camera, grab);
  CHECK(is_sensor(grab.wait(1.0), 1000, 500));
  CHECK(camera.moves.front() == std::pair<int, int>{500, 0});  // the first move is to the second tile
}

TEST_CASE("spinnaker scan: a camera that refuses to move its window says so, and the scan stops") {
  FakeCamera camera(2048, 1536, 720, 450, 8, 2, 664, 544, 0);
  camera.refuse = true;
  SensorGrab grab;
  CHECK(run(camera, grab) == 1);
  try {
    (void)grab.wait(1.0);
    FAIL("a picture came from a camera that refused");
  } catch (const std::runtime_error& e) {
    CHECK(std::string(e.what()) == "the camera refused to move its window");
  }
}

TEST_CASE("spinnaker scan: frames of another size than the window's fail the scan with that said") {
  FakeCamera camera(2048, 1536, 720, 450, 8, 2, 0, 0, 0);
  camera.wrong_size = true;
  SensorGrab grab;
  run(camera, grab);
  try {
    (void)grab.wait(1.0);
    FAIL("a picture came from frames of the wrong size");
  } catch (const std::runtime_error& e) {
    CHECK(std::string(e.what()).find("not the window's 720 x 450") != std::string::npos);
  }
}

TEST_CASE("spinnaker scan: a camera that never brings the new place gives up after the time asked, and the window goes back at its next frame") {
  FakeCamera camera(2048, 1536, 720, 450, 8, 2, 664, 544, 1000000);  // frames from the old place for ever
  SensorGrab grab;
  for (int i = 0; i < 20; ++i) CHECK_FALSE(camera.offer(grab));
  try {
    (void)grab.wait(0.05);
    FAIL("a picture came from a window that never moved");
  } catch (const std::runtime_error& e) {
    CHECK(std::string(e.what()).find("did not give the tiles of its sensor") != std::string::npos);
  }
  CHECK(camera.offer(grab));  // the next frame: the scan is dropped
  CHECK(camera.moves.back() == std::pair<int, int>{664, 544});
}

TEST_CASE("spinnaker scan: the thread that asked gets the picture the camera's thread takes") {
  FakeCamera camera(2048, 1536, 720, 450, 8, 2, 664, 544, 2);
  SensorGrab grab;
  std::atomic<bool> done{false};
  std::thread camera_thread([&] {
    while (!done) {
      if (camera.offer(grab)) break;
      std::this_thread::sleep_for(std::chrono::microseconds(200));
    }
  });
  const SensorGrab::Picture picture = grab.wait(10.0);
  done = true;
  camera_thread.join();
  CHECK(is_sensor(picture, 2048, 1536));
}
