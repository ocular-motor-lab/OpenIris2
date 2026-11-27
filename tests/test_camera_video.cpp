// Camera videos in standard formats (spec 15.4): recording straight to FFV1 .mkv or H.264 .mp4,
// and converting a session's videos between .oivid, .mkv and .mp4 (openiris2-convert). Needs the
// ffmpeg program: skipped without it.
#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <random>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include <nlohmann/json.hpp>

#include "openiris/camera_video.hpp"
#include "openiris/output_store.hpp"
#include "openiris/recording.hpp"
#include "openiris/synthetic.hpp"
#include "openiris/tracker.hpp"

using namespace oi;
namespace fs = std::filesystem;

namespace {

fs::path temp_folder(const std::string& name) {
  static std::mt19937_64 rng(std::random_device{}());
  fs::path p = fs::temp_directory_path() / ("openiris2-test-" + name + "-" + std::to_string(rng()));
  fs::create_directories(p);
  return p;
}

void remove_folder(const fs::path& p) {
  std::error_code ec;
  fs::remove_all(p, ec);
}

// A short recording of two cameras with an odd size (H.264 needs an even one), a dropped frame
// (the numbers jump after frame 19) and one smaller frame (the ROI changed for frame 30).
constexpr int kFrames = 60;
constexpr int kWidth = 161;
constexpr int kHeight = 121;

SyntheticParams params() {
  SyntheticParams p;
  p.width = kWidth;
  p.height = kHeight;
  p.pupil_radius = 15;
  p.frame_rate = 500;
  return p;
}

std::uint64_t number_of(int i) { return 1000 + static_cast<std::uint64_t>(i) + (i >= 20 ? 1 : 0); }
int width_of(int i) { return i == 30 ? 150 : kWidth; }
int height_of(int i) { return i == 30 ? 110 : kHeight; }
double hw_time_of(int i) { return 10.0 + 0.002 * static_cast<double>(number_of(i) - 1000); }

/// Camera `cam`'s frame i, as recorded.
void render(Frame& f, int cam, int i) {
  f.resize(width_of(i), height_of(i));
  render_synthetic_eye(f, synthetic_truth(cam == 0 ? Eye::Left : Eye::Right, i * 0.002, params()), 2.0,
                       static_cast<std::uint64_t>(7919 * cam + i));
  auto& info = f.mutable_info();
  info.camera = cam;
  info.frame_number = number_of(i);
  info.hw_timestamp = hw_time_of(i);
  info.host_timestamp = 50.0 + hw_time_of(i);
  info.roi = Rect{0, 0, width_of(i), height_of(i)};
}

/// Records the frames above into <data>/session, its videos in `format`.
fs::path record(const fs::path& data, VideoFormat format, const fs::path& ffmpeg = {}) {
  SyntheticEyeSource source(params());
  RecorderConfig cfg;
  cfg.folder = data / "session";
  cfg.name = "test";
  cfg.video_format = format;
  cfg.ffmpeg = ffmpeg;
  cfg.layout = SampleLayout::build({}, {Eye::Left, Eye::Right});
  cfg.queue_frames = kFrames;
  FramePool pool(2 * kFrames + 2, kWidth, kHeight);  // every frame stays queued until written
  Recorder rec(cfg, source, nlohmann::json::object(), nlohmann::json::object());
  for (int i = 0; i < kFrames; ++i) {
    FrameSet set;
    set.sequence = static_cast<std::uint64_t>(i);
    set.camera_count = 2;
    for (int c = 0; c < 2; ++c) {
      FrameRef f = pool.acquire();
      render(*f.writable(), c, i);
      set.frames[static_cast<std::size_t>(c)] = f;
    }
    rec.push(set);
  }
  rec.close();
  REQUIRE(rec.stats().framesets_dropped == 0);
  return cfg.folder;
}

nlohmann::json sidecar(const fs::path& folder) {
  std::ifstream in(folder / "test_samples.json");
  return nlohmann::json::parse(in);
}

/// The frame numbers of camera `cam`'s rows in _frames.tsv, in order.
std::vector<std::uint64_t> frame_rows(const fs::path& folder, int cam) {
  std::ifstream in(folder / "test_frames.tsv");
  std::string line;
  std::getline(in, line);  // header: camera, frame_number, …
  std::vector<std::uint64_t> out;
  while (std::getline(in, line)) {
    std::stringstream ss(line);
    int c = 0;
    std::uint64_t n = 0;
    ss >> c >> n;
    if (c == cam) out.push_back(n);
  }
  return out;
}

/// Reads a camera's video back and compares each frame with what was recorded: the same pixels
/// for a lossless video (and black padding), close ones for H.264. Returns the frame count.
int check_video(const fs::path& file, int cam, bool lossless) {
  FfmpegReader r(file);
  FramePool pool(1, kWidth, kHeight);
  FrameRef expected = pool.acquire();
  int i = 0;
  double sum = 0.0;
  double pixels = 0.0;
  while (r.next()) {
    REQUIRE(i < kFrames);
    render(*expected.writable(), cam, i);
    REQUIRE(r.width() == (lossless ? kWidth : kWidth + 1));
    REQUIRE(r.height() == (lossless ? kHeight : kHeight + 1));
    int differ = 0;
    int padding = 0;
    for (int y = 0; y < kHeight; ++y) {
      for (int x = 0; x < kWidth; ++x) {
        const int got = r.pixels()[static_cast<std::size_t>(y) * static_cast<std::size_t>(r.width()) + static_cast<std::size_t>(x)];
        if (x < width_of(i) && y < height_of(i)) {
          const int want = expected->at(x, y);
          differ += got != want ? 1 : 0;
          sum += std::abs(got - want);
          pixels += 1.0;
        } else {
          padding += got != 0 ? 1 : 0;
        }
      }
    }
    if (lossless) {
      INFO("frame " << i);
      REQUIRE(differ == 0);
      REQUIRE(padding == 0);
    }
    ++i;
  }
  if (!lossless) REQUIRE(sum / pixels < 3.0);  // gray levels
  return i;
}

bool have_ffmpeg() { return !find_ffmpeg().empty(); }

}  // namespace

TEST_CASE("video formats by name") {
  REQUIRE(parse_video_format("mkv") == VideoFormat::Mkv);
  REQUIRE(parse_video_format(".mp4") == VideoFormat::Mp4);
  REQUIRE(parse_video_format("ffv1") == VideoFormat::Mkv);
  REQUIRE(parse_video_format("oivid") == VideoFormat::Oivid);
  REQUIRE(parse_video_format("avi") == VideoFormat::Avi);
  REQUIRE(std::string(video_extension(VideoFormat::Avi)) == ".avi");
  REQUIRE(is_lossless(VideoFormat::Avi));
  REQUIRE_FALSE(parse_video_format("mov"));
  REQUIRE(std::string(video_extension(VideoFormat::Mkv)) == ".mkv");
  REQUIRE(is_lossless(VideoFormat::Mkv));
  REQUIRE_FALSE(is_lossless(VideoFormat::Mp4));
}

TEST_CASE("a recording converts to FFV1 with every pixel and to H.264 with every frame") {
  if (!have_ffmpeg()) SKIP("no ffmpeg");
  const fs::path data = temp_folder("convert");
  const fs::path folder = record(data, VideoFormat::Oivid);

  ConvertOptions o;
  o.to = {VideoFormat::Mkv, VideoFormat::Mp4};
  o.verify = true;
  const auto done = convert_session(folder, o);
  REQUIRE(done.size() == 4);  // two cameras, two formats
  for (const auto& d : done) {
    REQUIRE_FALSE(d.skipped);
    REQUIRE(d.verified);
    REQUIRE(d.from == VideoFormat::Oivid);
    REQUIRE(d.frames == kFrames);
  }
  for (int cam = 0; cam < 2; ++cam) {
    const std::string stem = "test_cam" + std::to_string(cam);
    REQUIRE(check_video(folder / (stem + ".mkv"), cam, true) == kFrames);
    REQUIRE(check_video(folder / (stem + ".mp4"), cam, false) == kFrames);
    // Frame i of the video is the camera's i-th row in _frames.tsv.
    const auto rows = frame_rows(folder, cam);
    REQUIRE(rows.size() == static_cast<std::size_t>(kFrames));
    for (int i = 0; i < kFrames; ++i) REQUIRE(rows[static_cast<std::size_t>(i)] == number_of(i));
    REQUIRE(fs::exists(folder / (stem + ".oivid")));  // the original is kept
    REQUIRE_FALSE(fs::exists(folder / (stem + ".mkv.part")));
  }

  // Again: what exists is kept, unless asked to overwrite.
  for (const auto& d : convert_session(folder, o)) REQUIRE(d.skipped);
  o.overwrite = true;
  o.to = {VideoFormat::Mkv};
  o.verify = false;
  for (const auto& d : convert_session(folder, o)) REQUIRE_FALSE(d.skipped);
  remove_folder(data);
}

TEST_CASE("recording straight to FFV1 keeps every pixel, and converts back to .oivid to be tracked again") {
  if (!have_ffmpeg()) SKIP("no ffmpeg");
  const fs::path data = temp_folder("record-mkv");
  const fs::path folder = record(data, VideoFormat::Mkv);
  REQUIRE_FALSE(fs::exists(folder / "test_cam0.oivid"));
  const auto side = sidecar(folder);
  REQUIRE(side["files"]["raw_video_format"].get<std::string>().find("FFV1") != std::string::npos);
  REQUIRE_FALSE(side["summary"].contains("video_errors"));
  for (int cam = 0; cam < 2; ++cam) {
    REQUIRE(check_video(folder / ("test_cam" + std::to_string(cam) + ".mkv"), cam, true) == kFrames);
  }

  // Back to OpenIris's frame files: the pixels and, from _frames.tsv, each frame's number, time and size.
  ConvertOptions o;
  o.to = {VideoFormat::Oivid};
  o.verify = true;
  const auto done = convert_session(folder, o);
  REQUIRE(done.size() == 2);
  FramePool pool(2, kWidth, kHeight);
  FrameRef got = pool.acquire();
  FrameRef want = pool.acquire();
  for (int cam = 0; cam < 2; ++cam) {
    REQUIRE(done[static_cast<std::size_t>(cam)].from == VideoFormat::Mkv);
    OividReader r(folder / ("test_cam" + std::to_string(cam) + ".oivid"));
    REQUIRE(r.size() == static_cast<std::size_t>(kFrames));
    for (int i = 0; i < kFrames; ++i) {
      r.read(static_cast<std::size_t>(i), *got.writable());
      render(*want.writable(), cam, i);
      REQUIRE(got->info().frame_number == number_of(i));
      REQUIRE(std::abs(got->info().hw_timestamp - hw_time_of(i)) < 1e-6);
      REQUIRE(got->width() == width_of(i));
      REQUIRE(got->height() == height_of(i));
      int differ = 0;
      for (int y = 0; y < got->height(); ++y)
        for (int x = 0; x < got->width(); ++x) differ += got->at(x, y) != want->at(x, y) ? 1 : 0;
      REQUIRE(differ == 0);
    }
  }
  // OpenIris plays it back.
  REQUIRE(make_recording_source(folder, false)->frame_count() == kFrames);
  remove_folder(data);
}

TEST_CASE("recording straight to H.264 keeps every frame") {
  if (!have_ffmpeg()) SKIP("no ffmpeg");
  const fs::path data = temp_folder("record-mp4");
  const fs::path folder = record(data, VideoFormat::Mp4);
  REQUIRE_FALSE(sidecar(folder)["summary"].contains("video_errors"));
  for (int cam = 0; cam < 2; ++cam) {
    REQUIRE(check_video(folder / ("test_cam" + std::to_string(cam) + ".mp4"), cam, false) == kFrames);
  }
  remove_folder(data);
}

TEST_CASE("recording to a standard video without a working ffmpeg fails clearly") {
  const fs::path data = temp_folder("no-ffmpeg");
  // None where it was said to be: recording doesn't start.
  REQUIRE_THROWS_AS(record(data, VideoFormat::Mkv, data / "no-such-ffmpeg"), std::runtime_error);
#ifndef _WIN32
  // One that stops at once: the recording goes on (samples, timing) and its summary says what
  // happened to the video.
  if (fs::exists("/usr/bin/false")) {
    const fs::path folder = record(data / "stops", VideoFormat::Mkv, "/usr/bin/false");
    const auto side = sidecar(folder);
    REQUIRE(side["summary"]["video_errors"].size() == 2);
    REQUIRE(frame_rows(folder, 0).size() == static_cast<std::size_t>(kFrames));
  }
#endif
  remove_folder(data);
}

// ---- Uncompressed AVI: written by OpenIris itself, no ffmpeg ----

namespace {

/// Camera `cam`'s frames above, written with AviWriter in parts of about `part_bytes`.
void write_avi(const fs::path& file, int cam, int frames, std::uint64_t part_bytes) {
  AviWriter::Options o;
  o.width = kWidth;
  o.height = kHeight;
  o.frame_rate = 500;
  o.part_bytes = part_bytes;
  AviWriter w(file, o);
  FramePool pool(1, kWidth, kHeight);
  for (int i = 0; i < frames; ++i) {
    FrameRef f = pool.acquire();
    render(*f.writable(), cam, i);
    w.write(*f);
  }
  w.close();
  REQUIRE(w.error().empty());
  REQUIRE(w.frames() == static_cast<std::uint64_t>(frames));
}

/// Reads an AVI with AviReader and compares every frame with what was written.
void check_avi(const fs::path& file, int cam, int frames) {
  AviReader r(file);
  REQUIRE(r.size() == static_cast<std::size_t>(frames));
  REQUIRE(r.width() == kWidth);
  REQUIRE(r.height() == kHeight);
  REQUIRE(std::abs(r.frame_rate() - 500.0) < 1e-9);
  FramePool pool(1, kWidth, kHeight);
  FrameRef expected = pool.acquire();
  std::vector<std::uint8_t> got(static_cast<std::size_t>(kWidth) * kHeight);
  // Backwards, to read out of order.
  for (int i = frames - 1; i >= 0; --i) {
    render(*expected.writable(), cam, i);
    r.read(static_cast<std::size_t>(i), got.data());
    int differ = 0;
    for (int y = 0; y < kHeight; ++y) {
      for (int x = 0; x < kWidth; ++x) {
        const int g = got[static_cast<std::size_t>(y) * kWidth + static_cast<std::size_t>(x)];
        const int want = x < width_of(i) && y < height_of(i) ? expected->at(x, y) : 0;
        differ += g != want ? 1 : 0;
      }
    }
    INFO("frame " << i);
    REQUIRE(differ == 0);
  }
}

}  // namespace

TEST_CASE("uncompressed AVI: every frame back exactly, in OpenDML parts, and after a crash") {
  const fs::path data = temp_folder("avi");
  const std::size_t frame_bytes = 8 + 164 * kHeight;  // rows padded to 4 bytes
  SECTION("one part") {
    write_avi(data / "one.avi", 0, kFrames, 1ull << 30);
    check_avi(data / "one.avi", 0, kFrames);
    REQUIRE(fs::file_size(data / "one.avi") > static_cast<std::uintmax_t>(kFrames) * frame_bytes);
    if (have_ffmpeg()) REQUIRE(check_video(data / "one.avi", 0, true) == kFrames);
  }
  SECTION("many parts") {
    // About 7 frames a part: 9 parts.
    write_avi(data / "parts.avi", 1, kFrames, 7 * frame_bytes + 1000);
    check_avi(data / "parts.avi", 1, kFrames);
    // Other readers find the frames of every part (they'd stop at the first without OpenDML).
    if (have_ffmpeg()) REQUIRE(check_video(data / "parts.avi", 1, true) == kFrames);
  }
  SECTION("cut short") {
    // A crash while recording: the file ends in the middle of a frame of the last part, whose index
    // was never written. The frames before it are all there.
    write_avi(data / "whole.avi", 0, kFrames, 7 * frame_bytes + 1000);
    const auto size = fs::file_size(data / "whole.avi");
    std::vector<char> bytes(static_cast<std::size_t>(size));
    {
      std::ifstream in(data / "whole.avi", std::ios::binary);
      in.read(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    }
    // The last part (RIFF 'AVIX'): its frames, then its index (ix00, 32 bytes and 8 a frame).
    auto u32 = [&](std::size_t at) {
      return static_cast<std::uint32_t>(static_cast<std::uint8_t>(bytes[at])) |
             static_cast<std::uint32_t>(static_cast<std::uint8_t>(bytes[at + 1])) << 8 |
             static_cast<std::uint32_t>(static_cast<std::uint8_t>(bytes[at + 2])) << 16 |
             static_cast<std::uint32_t>(static_cast<std::uint8_t>(bytes[at + 3])) << 24;
    };
    std::size_t riff = 0;
    int parts = 0;
    while (riff + 8 + u32(riff + 4) < bytes.size()) {
      riff += 8 + u32(riff + 4);
      ++parts;
    }
    REQUIRE(parts >= 3);
    REQUIRE(std::string(bytes.data() + riff, 8).substr(0, 4) == "RIFF");
    REQUIRE(std::string(bytes.data() + riff + 8, 4) == "AVIX");
    const std::size_t in_last = (u32(riff + 4) - 4 - 12 - 32) / (frame_bytes + 8);
    REQUIRE(in_last >= 2);
    // Cut half way through the last part's second frame; its sizes not written yet (0).
    const std::size_t keep = riff + 24 + frame_bytes + frame_bytes / 2;
    for (std::size_t k = 4; k < 8; ++k) bytes[riff + k] = 0;
    for (std::size_t k = 16; k < 20; ++k) bytes[riff + k] = 0;
    {
      std::ofstream out(data / "cut.avi", std::ios::binary);
      out.write(bytes.data(), static_cast<std::streamsize>(keep));
    }
    check_avi(data / "cut.avi", 0, kFrames - static_cast<int>(in_last) + 1);
  }
  SECTION("one frame") {
    write_avi(data / "single.avi", 0, 1, 1ull << 30);
    check_avi(data / "single.avi", 0, 1);
  }
  remove_folder(data);
}

TEST_CASE("recording to uncompressed AVI: lossless, played back with its timing, converted without ffmpeg") {
  const fs::path data = temp_folder("record-avi");
  const fs::path folder = record(data, VideoFormat::Avi);
  REQUIRE_FALSE(sidecar(folder)["summary"].contains("video_errors"));
  REQUIRE(sidecar(folder)["files"]["raw_video_format"].get<std::string>().find(".avi") != std::string::npos);
  FramePool pool(2, kWidth, kHeight);
  FrameRef expected = pool.acquire();
  FrameRef got = pool.acquire();
  for (int cam = 0; cam < 2; ++cam) {
    const fs::path file = folder / ("test_cam" + std::to_string(cam) + ".avi");
    REQUIRE(fs::exists(file));
    // OpenIris reads it as it reads an .oivid: each frame's number, times and size from _frames.tsv.
    OividReader r(file);
    REQUIRE(r.size() == static_cast<std::size_t>(kFrames));
    REQUIRE(r.header().camera == cam);
    REQUIRE(r.header().max_width == kWidth);
    for (int i = 0; i < kFrames; ++i) {
      const auto& rec = r.record(static_cast<std::size_t>(i));
      REQUIRE(rec.info.frame_number == number_of(i));
      REQUIRE(std::abs(rec.info.hw_timestamp - hw_time_of(i)) < 1e-6);
      REQUIRE(rec.width == width_of(i));
      REQUIRE(rec.height == height_of(i));
      render(*expected.writable(), cam, i);
      r.read(static_cast<std::size_t>(i), *got.writable());
      REQUIRE(got->width() == width_of(i));
      REQUIRE(got->info().frame_number == number_of(i));
      int differ = 0;
      for (int y = 0; y < got->height(); ++y) {
        for (int x = 0; x < got->width(); ++x) differ += got->at(x, y) != expected->at(x, y) ? 1 : 0;
      }
      INFO("camera " << cam << " frame " << i);
      REQUIRE(differ == 0);
    }
    if (have_ffmpeg()) REQUIRE(check_video(file, cam, true) == kFrames);
  }
  // The session plays back: a recording source over the AVIs.
  {
    auto source = make_recording_source(folder, false, false);
    REQUIRE(source->cameras().size() == 2);
  }
  // To .oivid, and back to .avi, without ffmpeg; every pixel checked.
  ConvertOptions o;
  o.to = {VideoFormat::Oivid};
  o.verify = true;
  o.ffmpeg = data / "no-ffmpeg-needed";
  auto done = convert_session(folder, o);
  REQUIRE(done.size() == 2);
  REQUIRE(done[0].from == VideoFormat::Avi);
  REQUIRE(done[0].verified);
  REQUIRE(done[0].frames == static_cast<std::uint64_t>(kFrames));
  fs::remove(folder / "test_cam0.avi");
  fs::remove(folder / "test_cam1.avi");
  o.to = {VideoFormat::Avi};
  done = convert_session(folder, o);
  REQUIRE(done[1].from == VideoFormat::Oivid);
  REQUIRE(done[1].verified);
  remove_folder(data);
}

TEST_CASE("a recording that names no video format writes uncompressed AVI") {
  CHECK(RecorderConfig{}.video_format == VideoFormat::Avi);
  Tracker t;
  CHECK(t.settings().to_json()["recording.video_format"] == "avi");
  const fs::path data = temp_folder("default-format");
  t.settings().set("recording.folder", data.string());
  t.commands().invoke("tracking.start");
  const std::string folder = t.commands().invoke("recording.start", {{"name", "d"}}).at("folder").get<std::string>();
  for (int i = 0; i < 400 && t.stats().recorder.framesets_written < 20; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
  t.commands().invoke("recording.stop");
  t.commands().invoke("tracking.stop");
  CHECK(fs::exists(fs::path(folder) / "d_cam0.avi"));
  CHECK_FALSE(fs::exists(fs::path(folder) / "d_cam0.oivid"));
  std::ifstream in(fs::path(folder) / "d_samples.json");
  CHECK(nlohmann::json::parse(in)["files"]["raw_video_format"].get<std::string>().find(".avi") != std::string::npos);
  remove_folder(data);
}
