// Video files as a source (needs OpenCV and the sample videos from the OpenIris repository; set
// OI_SAMPLE_VIDEOS to their folder, or they're looked for next to this repository).
#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <thread>

#include "openiris/clock.hpp"
#include "openiris/tracker.hpp"
#include "openiris/video_source.hpp"

using namespace oi;
namespace fs = std::filesystem;

namespace {

fs::path sample_videos() {
  if (const char* env = std::getenv("OI_SAMPLE_VIDEOS")) return env;
  const char* home = std::getenv("HOME");
  return fs::path(home ? home : ".") / "Documents/GitHub/OpenIris/sample-videos";
}

bool have_videos() {
  return video_files_supported() && fs::exists(sample_videos() / "JorgeLeft.mp4") &&
         fs::exists(sample_videos() / "JorgeRight.mp4");
}

std::vector<std::string> files() {
  return {(sample_videos() / "JorgeLeft.mp4").string(), (sample_videos() / "JorgeRight.mp4").string()};
}

bool wait_for(const std::function<bool()>& done, double seconds) {
  const double end = now() + seconds;
  while (now() < end) {
    if (done()) return true;
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  return done();
}

}  // namespace

TEST_CASE("video: a missing file is refused clearly") {
  if (!video_files_supported()) SKIP("built without OpenCV");
  Tracker t;
  REQUIRE_THROWS_AS(t.commands().invoke("source.video", {{"files", {"/no/such/video.mp4"}}}), CommandError);
  REQUIRE(t.source()->name() == "synthetic");
}

TEST_CASE("video: played start to end as fast as possible, every frame pair is tracked") {
  if (!have_videos()) SKIP("needs OpenCV and the sample videos");
  Tracker t;
  t.commands().invoke("source.video", {{"files", files()}, {"loop", false}});
  const auto count = t.source()->frame_count();
  REQUIRE(count > 100);
  REQUIRE(t.source()->cameras().size() == 2);
  std::atomic<int> good{0};
  t.on_sample([&](const Sample& s) {
    if (s.eye(Eye::Left).pupil.good() && s.eye(Eye::Right).pupil.good()) good.fetch_add(1);
  });
  t.start(Pacing::AsFastAsPossible);
  REQUIRE(t.wait_until_finished(60.0));
  const auto st = t.stats();
  t.stop();
  REQUIRE(st.live_processed == static_cast<std::uint64_t>(count));
  REQUIRE(st.unpaired == 0);
  REQUIRE(good.load() > count * 9 / 10);  // the pupil is lost only in blinks
}

TEST_CASE("video: pause holds the frame and keeps re-processing it; seek jumps") {
  if (!have_videos()) SKIP("needs OpenCV and the sample videos");
  Tracker t;
  t.commands().invoke("source.video", {{"files", files()}});
  t.start();
  REQUIRE(wait_for([&] { return t.stats().live_processed > 20; }, 5.0));
  t.commands().invoke("playback.pause");
  t.commands().invoke("playback.seek", {{"position", 1000}});
  REQUIRE(wait_for([&] {
    auto s = t.latest_sample();
    return s && s->source_position == 1000;
  }, 5.0));
  const auto before = t.stats().live_processed;
  const double x_before = t.latest_sample()->eye(Eye::Left).pupil.cx;
  std::this_thread::sleep_for(std::chrono::milliseconds(300));
  const auto s = t.latest_sample();
  REQUIRE(s->source_position == 1000);
  REQUIRE(s->eye(Eye::Left).pupil.cx == x_before);  // same frame, same result
  REQUIRE(t.stats().live_processed > before + 3);   // processed again and again
  // A setting change applies to the paused frame.
  t.settings().set("pipeline.pupil.angles", std::int64_t{16});
  REQUIRE(wait_for([&] { return t.latest_sample()->eye(Eye::Left).pupil.angles == 16; }, 2.0));
  t.commands().invoke("playback.step", {{"frames", 5}});
  REQUIRE(wait_for([&] { return t.latest_sample()->source_position == 1005; }, 3.0));
  t.commands().invoke("playback.play");
  REQUIRE(wait_for([&] { return t.latest_sample()->source_position > 1010; }, 3.0));
  t.stop();
}
