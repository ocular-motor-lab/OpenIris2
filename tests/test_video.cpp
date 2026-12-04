// Video files as a source (needs OpenCV and the sample videos, in this repository's sample-videos).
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

// The sample videos, where the app finds them (find_sample_videos(): this repository's
// sample-videos, or OPENIRIS_SAMPLE_VIDEOS).
bool have_videos() { return video_files_supported() && find_sample_videos().size() == 2; }

std::vector<std::string> files() { return find_sample_videos(); }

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
  REQUIRE_THROWS_AS(t.commands().invoke("playback.videos", {{"files", {"/no/such/video.mp4"}}}), CommandError);
  REQUIRE(t.source()->id() == "oi.cameras.synthetic");
}

TEST_CASE("video: played start to end as fast as possible, every frame pair is tracked", "[slow]") {
  if (!have_videos()) SKIP("needs OpenCV and the sample videos");
  Tracker t;
  t.commands().invoke("playback.videos", {{"files", files()}, {"loop", false}});
  const auto count = t.source()->frame_count();
  REQUIRE(count > 100);
  REQUIRE(t.source()->cameras().size() == 2);
  std::atomic<int> good{0};
  t.on_sample([&](const SampleRef& s) {
    if (s->read<out::PupilCenter>(Eye::Left).good() && s->read<out::PupilCenter>(Eye::Right).good()) good.fetch_add(1);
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
  t.commands().invoke("playback.videos", {{"files", files()}});
  t.start();
  REQUIRE(wait_for([&] { return t.stats().live_processed > 20; }, 5.0));
  t.commands().invoke("playback.pause");
  t.commands().invoke("playback.seek", {{"position", 1000}});
  REQUIRE(wait_for([&] {
    auto s = t.latest_sample();
    return s && s->info.source_position == 1000;
  }, 5.0));
  const auto before = t.stats().live_processed;
  const double x_before = t.latest_sample()->read<out::PupilCenter>(Eye::Left)->center.x;
  std::this_thread::sleep_for(std::chrono::milliseconds(300));
  const auto s = t.latest_sample();
  REQUIRE(s->info.source_position == 1000);
  REQUIRE(s->read<out::PupilCenter>(Eye::Left)->center.x == x_before);  // same frame, same result
  REQUIRE(t.stats().live_processed > before + 3);   // processed again and again
  // A setting change applies to the paused frame.
  t.settings().set("pipeline.pupil.centroid.angles", std::int64_t{16});
  // Limits are generous: they only bound a failure (a busy machine shouldn't look like one).
  REQUIRE(wait_for([&] { return t.latest_sample()->read<out::PupilContour>(Eye::Left)->contour.count == 16; }, 10.0));
  t.commands().invoke("playback.step", {{"frames", 5}});
  REQUIRE(wait_for([&] { return t.latest_sample()->info.source_position == 1005; }, 10.0));
  t.commands().invoke("playback.play");
  REQUIRE(wait_for([&] { return t.latest_sample()->info.source_position > 1010; }, 10.0));
  t.stop();
}

TEST_CASE("sample videos: found, loaded into memory, and looped like a live camera") {
  if (!have_videos()) SKIP("needs OpenCV and the sample videos");
  REQUIRE(find_sample_videos().size() == 2);
  // Played fast, so the loop wraps many times within the test.
  auto src = make_sample_loop_source(files(), 2000.0);
  REQUIRE(src->cameras().size() == 2);
  REQUIRE_FALSE(src->capabilities().seekable);
  src->start(Pacing::AsFastAsPossible);
  FramePool pool(2, 2048, 2048);
  const FrameRef fa = pool.acquire();
  const FrameRef fb = pool.acquire();
  Frame& a = *fa.writable();
  Frame& b = *fb.writable();
  std::int64_t length = 0;
  std::int64_t last_position = -1;
  for (std::uint64_t n = 0; n < 9000; ++n) {
    REQUIRE(src->grab(0, a));
    REQUIRE(src->grab(1, b));
    // Continuous numbering and timestamps across the wrap, cameras in step.
    REQUIRE(a.info().frame_number == n);
    REQUIRE(b.info().frame_number == n);
    REQUIRE(a.info().source_position == b.info().source_position);
    REQUIRE(a.info().hw_timestamp == static_cast<double>(n) / 2000.0);
    if (a.info().source_position < last_position && length == 0) length = static_cast<std::int64_t>(n);
    last_position = a.info().source_position;
  }
  REQUIRE(length > 100);  // it wrapped: the loop restarted at the first frame
}

TEST_CASE("a video file seeks to exactly the frame asked for, as reading on gets to it") {
  if (!have_videos()) SKIP("needs OpenCV and the sample videos");
  // Both eyes' images come from where the seek lands (the PI, 2026-11-17: out of sync when
  // scrolling): a seek must land on the frame itself, not a key frame near it.
  for (const auto& file : files()) {
    INFO(file);
    auto src = make_video_source({file}, false);
    src->start(Pacing::AsFastAsPossible);
    FramePool pool(1, 2048, 2048);
    const FrameRef ref = pool.acquire();
    Frame& f = *ref.writable();
    auto checksum = [&] {
      std::uint64_t h = 1469598103934665603ull;
      for (int y = 0; y < f.height(); ++y) {
        const std::uint8_t* row = f.row(y);
        for (int x = 0; x < f.width(); ++x) h = (h ^ row[x]) * 1099511628211ull;
      }
      return h;
    };
    std::vector<std::uint64_t> in_order;
    for (int i = 0; i < 160; ++i) {
      REQUIRE(src->grab(0, f));
      REQUIRE(f.info().source_position == i);
      in_order.push_back(checksum());
    }
    for (const std::int64_t to : {100, 37, 5, 151, 64, 0, 99}) {
      INFO("seek to " << to);
      src->seek(to);
      REQUIRE(src->grab(0, f));
      REQUIRE(f.info().source_position == to);
      CHECK(checksum() == in_order[static_cast<std::size_t>(to)]);
    }
  }
}

TEST_CASE("sample videos: choosing them only reads their sizes; Start decodes them") {
  if (!have_videos()) SKIP("needs OpenCV and the sample videos");
  // Copies, so the test can take them away once they're chosen.
  const fs::path dir = fs::temp_directory_path() /
                       ("openiris_samples_test_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
  fs::create_directories(dir);
  std::vector<std::string> copies;
  for (const auto& f : files()) {
    const fs::path to = dir / fs::path(f).filename();
    fs::copy_file(f, to);
    copies.push_back(to.string());
  }
  Tracker t;
  t.commands().invoke("source.set", {{"type", "oi.cameras.samples"}, {"files", copies}});
  REQUIRE(t.source()->id() == "oi.cameras.samples");
  // The sizes are known before Start (the Setup tab shows them).
  const auto cams = t.source()->cameras();
  REQUIRE(cams.size() == 2);
  REQUIRE(cams[0].width > 0);
  REQUIRE(cams[0].height > 0);
  REQUIRE(cams[0].frame_rate > 0);
  // Nothing was decoded yet: without the files, Start fails, saying which one is missing.
  fs::remove_all(dir);
  std::string error;
  try {
    t.commands().invoke("tracking.start");
  } catch (const CommandError& e) {
    error = e.what();
  }
  REQUIRE(error.find("can't open video") != std::string::npos);
  REQUIRE(t.state() == State::Idle);
}

TEST_CASE("sample videos: tracked live in real time, past the end of the loop", "[realtime]") {
  if (!have_videos()) SKIP("needs OpenCV and the sample videos");
  Tracker t;
  t.commands().invoke("source.set", {{"type", "oi.cameras.samples"}, {"frame_rate", 1000.0}});
  REQUIRE(t.source()->id() == "oi.cameras.samples");
  std::atomic<int> tracked{0};
  std::atomic<int> samples{0};
  std::atomic<std::uint64_t> last{0};
  t.on_sample([&](const SampleRef& s) {
    ++samples;
    if (s->view_info(Eye::Left)->tracked && s->read<out::PupilCenter>(Eye::Left).good()) ++tracked;
    last = s->view_info(Eye::Left)->frame_number;
  });
  t.commands().invoke("tracking.start");
  // About 4000 frames per loop at 1000 Hz: 5 s goes past the end.
  REQUIRE(wait_for([&] { return last.load() > 4500; }, 15.0));
  t.commands().invoke("tracking.stop");
  const auto stats = t.stats();
  // Both cameras stayed in step past the loop's end: frame sets kept coming (above), which needs
  // their frame numbers to match. A camera thread that a loaded machine holds back for more than
  // 64 frames has the other's frames dropped unpaired (by design, so they don't pile up): a few
  // such, never a camera out of step, which would leave every frame after the loop unpaired.
  INFO("unpaired " << stats.unpaired << " of " << stats.framesets << " frame sets");
  REQUIRE(stats.unpaired * 20 < stats.framesets);
  // Under load the live path may skip samples (by design); most of those it publishes are tracked.
  REQUIRE(samples.load() > 1000);
  REQUIRE(tracked.load() > samples.load() * 9 / 10);
}

TEST_CASE("sample videos: a built-in profile uses them") {
  if (!have_videos()) SKIP("needs OpenCV and the sample videos");
  Tracker t;
  REQUIRE(t.load_profile("Torsion video").empty());
  REQUIRE(t.source()->id() == "oi.cameras.samples");
}

TEST_CASE("sample videos: the first pass finds no pupil in the left eye while the blink has it shut, and finds it either side (D605)") {
  if (!have_videos()) SKIP("needs OpenCV and the sample videos");
  // The sample videos' one blink at 100 Hz: the left eye is shut in frames 3823 to 3829, the right in 3824 to 3828 (frames counted from 0).
  // Before D605 the first pass took the lid's shade or the lashes for the pupil in every one of them (the right eye's: four of five). Of
  // the right eye's five, D605 alone left one, a sliver 19 px across: under the smallest pupil the scale at the eye allows (D606, 21 px).
  Tracker t;
  REQUIRE(t.load_profile("Torsion video").empty());
  t.commands().invoke("playback.videos", {{"files", files()}, {"loop", false}});
  t.start();
  REQUIRE(wait_for([&] { return t.stats().live_processed > 5; }, 10.0));
  t.commands().invoke("playback.pause");
  auto at = [&](std::int64_t position) {
    t.commands().invoke("playback.seek", {{"position", position}});
    REQUIRE(wait_for([&] {
      auto s = t.latest_sample();
      return s && s->info.source_position == position && s->view_info(Eye::Left)->tracked && s->view_info(Eye::Right)->tracked;
    }, 10.0));
    return t.latest_sample();
  };
  for (std::int64_t position = 3823; position <= 3829; ++position) {
    INFO("frame " << position);
    const auto s = at(position);
    CHECK_FALSE(s->read<out::PupilApproxCenter>(Eye::Left).good());
    if (position >= 3824 && position <= 3828) CHECK_FALSE(s->read<out::PupilApproxCenter>(Eye::Right).good());
  }
  for (const std::int64_t position : {3700, 3810, 3820, 3832, 3850, 3900}) {
    INFO("frame " << position);
    const auto s = at(position);
    CHECK(s->read<out::PupilApproxCenter>(Eye::Left).good());
    CHECK(s->read<out::PupilCenter>(Eye::Left).good());
  }
  t.stop();
}

TEST_CASE("sample videos: the smallest pupil the first pass takes follows how far the rig lets the head go in depth, the scale being measured (D606)") {
  if (!have_videos()) SKIP("needs OpenCV and the sample videos");
  // The demo profile's eyes have a measured scale (an eye model calibrated on them, the iris as measured), so the smallest pupil is the
  // population's, by the pixel size at the eye, off by the iris's spread and by the depth the rig allows (rig.head_tolerance.x), three
  // widths of it. The right eye's frame 3829 has a lid half over the pupil: 22.6 px across. At the default 10 mm of depth (about a fifth of
  // the camera's distance) the smallest is 20.8 px across, and it is taken; with the depth held (0) the smallest is 30 px, and it is not.
  Tracker t;
  REQUIRE(t.load_profile("Torsion video").empty());
  t.commands().invoke("playback.videos", {{"files", files()}, {"loop", false}});
  t.start();
  REQUIRE(wait_for([&] { return t.stats().live_processed > 5; }, 10.0));
  t.commands().invoke("playback.pause");
  auto at = [&](std::int64_t position) {
    t.commands().invoke("playback.seek", {{"position", position}});
    REQUIRE(wait_for([&] {
      auto s = t.latest_sample();
      return s && s->info.source_position == position && s->view_info(Eye::Left)->tracked && s->view_info(Eye::Right)->tracked;
    }, 10.0));
    return t.latest_sample();
  };
  CHECK(at(3829)->read<out::PupilApproxCenter>(Eye::Right).good());
  CHECK(at(3822)->read<out::PupilApproxCenter>(Eye::Right).good());  // 43 px: a pupil either way
  t.settings().set("rig.head_tolerance.x", 0.0);
  at(3700);
  CHECK_FALSE(at(3829)->read<out::PupilApproxCenter>(Eye::Right).good());
  CHECK(at(3822)->read<out::PupilApproxCenter>(Eye::Right).good());
  t.stop();
}
