// Color frames (SPEC 8.1): a step that uses color gets the colors of a color video, in any region
// it asks for; without such a step the frames stay gray and the pool holds no room for color. The
// videos are written here by OpenCV (no ffmpeg needed).
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <mutex>
#include <random>
#include <string>
#include <vector>

#include "openiris/pipeline.hpp"
#include "openiris/tracker.hpp"
#include "openiris/video_source.hpp"

#if defined(OPENIRIS_TEST_HAVE_OPENCV)
#include <opencv2/core.hpp>
#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>
#include <opencv2/videoio.hpp>
#endif

using namespace oi;
namespace fs = std::filesystem;

namespace {

constexpr int kWidth = 160;
constexpr int kHeight = 120;
constexpr int kFrames = 8;

/// Where each quadrant's colors are read: 20 x 20 pixels in its middle, away from the edges
/// between quadrants (JPEG's 16 x 16 blocks there are flat).
Rect probe(int q) { return Rect{(q % 2) * 80 + 30, (q / 2) * 60 + 20, 20, 20}; }

/// What a test step saw: how many frames, how many in color, and each quadrant's mean color and
/// luminance on the last one.
struct Seen {
  int frames = 0;
  int color = 0;
  std::array<std::array<double, 3>, 4> rgb{};
  std::array<double, 4> luminance{};
};
std::mutex seen_mutex;
Seen seen;

/// Reads each quadrant's RGB and luminance. `color`: it uses color (and needs it, if `needs`).
class ColorProbe : public Stage {
 public:
  ColorProbe(bool color, bool needs) : color_(color), needs_(needs) {}
  [[nodiscard]] std::string name() const override {
    return needs_ ? "test.color_needed" : color_ ? "test.color_probe" : "test.gray_probe";
  }
  void declare(Declarations& d) override {
    d.describe("Color probe (tests)", "For tests", "Reads the colors of four regions.", "For tests.");
    (void)d.require<out::Image>("The eye's image.");
    if (color_ && needs_) (void)d.require<out::Color>("The colors of four regions.");
    if (color_ && !needs_) (void)d.can_use<out::Color>("The colors of four regions.");
  }
  void process(ViewContext& v) override {
    std::array<std::uint8_t, 20 * 20 * 3> px{};
    std::lock_guard lock(seen_mutex);
    ++seen.frames;
    if (v.image.color()) ++seen.color;
    for (int q = 0; q < 4; ++q) {
      const Rect r = probe(q);
      v.image.rgb(r, px.data(), 20 * 3);
      std::array<double, 3> sum{};
      for (std::size_t i = 0; i < px.size(); ++i) sum[i % 3] += px[i];
      double lum = 0;
      for (int y = r.y; y < r.y + r.height; ++y) {
        for (int x = r.x; x < r.x + r.width; ++x) lum += v.image.at(x, y);
      }
      for (int k = 0; k < 3; ++k) seen.rgb[static_cast<std::size_t>(q)][static_cast<std::size_t>(k)] = sum[static_cast<std::size_t>(k)] / 400.0;
      seen.luminance[static_cast<std::size_t>(q)] = lum / 400.0;
    }
  }

 private:
  bool color_;
  bool needs_;
};

void register_probes() {
  static const bool registered = [] {
    StageRegistry::instance().add({"test.color_probe", "", [] { return std::make_unique<ColorProbe>(true, false); }});
    StageRegistry::instance().add({"test.color_needed", "", [] { return std::make_unique<ColorProbe>(true, true); }});
    StageRegistry::instance().add({"test.gray_probe", "", [] { return std::make_unique<ColorProbe>(false, false); }});
    return true;
  }();
  (void)registered;
}

/// Plays the video through, with `step` added to the eye steps; what the step saw, and the pool's format.
Seen play(const std::string& file, const std::string& step, PixelFormat& pool_format) {
  {
    std::lock_guard lock(seen_mutex);
    seen = {};
  }
  Tracker t;
  t.use_source(make_video_source({file}, false));  // one camera, the left eye
  REQUIRE(t.settings().set("rig.camera0.mirror", false).empty());  // not behind a mirror: the frames are the video's
  t.add_step(step);
  REQUIRE(t.plugin_problems().empty());
  t.start(Pacing::AsFastAsPossible);
  REQUIRE(t.wait_until_finished(30.0));
  pool_format = t.stats().pool_format;
  t.stop();
  std::lock_guard lock(seen_mutex);
  return seen;
}

}  // namespace

TEST_CASE("a step that needs color can't run on cameras that give only gray") {
  register_probes();
  Tracker t;  // synthetic eyes: gray cameras
  REQUIRE_FALSE(t.source()->cameras().at(0).color);
  t.add_step("test.color_probe");  // can use color: runs on gray frames as well
  REQUIRE(t.plugin_problems().empty());
  t.add_step("test.color_needed");
  bool refused = false;
  for (const auto& p : t.plugin_problems()) refused = refused || p.find("test.color_needed needs color") != std::string::npos;
  REQUIRE(refused);
  REQUIRE_THROWS(t.commands().invoke("tracking.start"));
}

#if defined(OPENIRIS_TEST_HAVE_OPENCV)

TEST_CASE("a step that uses color gets a color video's colors; without one, frames stay gray") {
  if (!video_files_supported()) SKIP("built without OpenCV");
  register_probes();
  // Four quadrants: red, green, blue and a skin tone (BGR, as OpenCV has them).
  const std::array<cv::Scalar, 4> colors{cv::Scalar(40, 40, 220), cv::Scalar(60, 200, 60), cv::Scalar(210, 80, 30),
                                         cv::Scalar(90, 140, 210)};
  cv::Mat image(kHeight, kWidth, CV_8UC3);
  for (int q = 0; q < 4; ++q) image(cv::Rect((q % 2) * 80, (q / 2) * 60, 80, 60)).setTo(colors[static_cast<std::size_t>(q)]);
  const fs::path dir = fs::temp_directory_path() / ("openiris2-test-color-" + std::to_string(std::random_device{}()));
  fs::create_directories(dir);
  // The same frames twice: PNG images numbered in sequence, which OpenCV plays as a video, without
  // loss; and MJPEG in AVI, a codec, whose colors change a little (OpenCV's encoder takes 37 off
  // that red).
  const std::string png = (dir / "quadrants_%03d.png").string();
  const std::string avi = (dir / "quadrants.avi").string();
  {
    cv::VideoWriter writer(avi, cv::CAP_OPENCV_MJPEG, cv::VideoWriter::fourcc('M', 'J', 'P', 'G'), 30.0,
                           cv::Size(kWidth, kHeight), true);
    REQUIRE(writer.isOpened());
    for (int i = 0; i < kFrames; ++i) {
      char name[32];
      std::snprintf(name, sizeof name, "quadrants_%03d.png", i);
      REQUIRE(cv::imwrite((dir / name).string(), image));
      writer.write(image);
    }
  }

  for (const std::string& file : {png, avi}) {
    INFO(file);
    // What OpenCV decodes: what a step should see.
    cv::Mat decoded;
    {
      cv::VideoCapture capture(file);
      REQUIRE(capture.isOpened());
      REQUIRE(capture.read(decoded));
      REQUIRE(decoded.channels() == 3);
      if (file == png) REQUIRE(cv::norm(decoded, image, cv::NORM_INF) == 0);  // exactly what was written
    }
    REQUIRE(make_video_source({file}, false)->cameras().at(0).color);

    PixelFormat pool = PixelFormat::Gray8;
    const Seen color = play(file, "test.color_probe", pool);
    REQUIRE(pool == PixelFormat::Yuv420);
    REQUIRE(color.frames == kFrames);
    REQUIRE(color.color == kFrames);
    for (int q = 0; q < 4; ++q) {
      const Rect r = probe(q);
      const cv::Scalar mean = cv::mean(decoded(cv::Rect(r.x, r.y, r.width, r.height)));
      for (int k = 0; k < 3; ++k) {
        const double got = color.rgb[static_cast<std::size_t>(q)][static_cast<std::size_t>(k)];
        INFO("quadrant " << q << ", channel " << k << ": " << got << ", decoded " << mean[2 - k]);
        REQUIRE(std::abs(got - mean[2 - k]) <= 2.0);  // RGB from BGR, within rounding
      }
    }

    // Without a step that uses color: gray frames in a gray pool, with the same luminance.
    const Seen gray = play(file, "test.gray_probe", pool);
    REQUIRE(pool == PixelFormat::Gray8);
    REQUIRE(gray.frames == kFrames);
    REQUIRE(gray.color == 0);
    for (int q = 0; q < 4; ++q) {
      REQUIRE(gray.luminance[static_cast<std::size_t>(q)] == color.luminance[static_cast<std::size_t>(q)]);
      for (int k = 0; k < 3; ++k) {
        REQUIRE(gray.rgb[static_cast<std::size_t>(q)][static_cast<std::size_t>(k)] == gray.luminance[static_cast<std::size_t>(q)]);
      }
    }
  }
  std::error_code ec;
  fs::remove_all(dir, ec);
}

#endif
