// The omlab plugin (OMLAB-SPEC): an OMLab Mobile recording read and played in place of the cameras.
// The data folder holds a recording made for the test in the app's format (tests/data/README.md):
// ARKit's frames k = 0 to 12 at 60 Hz but the ninth (k = 8, no row and no picture), so 12 data rows;
// 11 pictures (the phone dropped k = 5's), stored turned as a phone held upright stores them, each
// a different gray with a white corner; and a demo's two targets.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <functional>
#include <random>
#include <sstream>
#include <thread>

#include "omlab.hpp"
#include "openiris/calibration.hpp"
#include "openiris/clock.hpp"
#include "openiris/frame.hpp"
#include "openiris/playback.hpp"
#include "openiris/plugin_loader.hpp"
#include "openiris/tracker.hpp"
#include "test_family.hpp"

using namespace oi;
namespace fs = std::filesystem;
using Catch::Matchers::WithinAbs;

namespace {

const fs::path kFolder = fs::path(OPENIRIS_SOURCE_DIR) / "plugins" / "omlab" / "tests" / "data" / "omlab_demo_2026-11-11_120000";
// Each frame's ARKit frame (k) and data row: no picture for k = 5 (row 5), no row for k = 8.
const std::vector<int> kFrames = {0, 1, 2, 3, 4, 6, 7, 9, 10, 11, 12};
const std::vector<int> kRows = {0, 1, 2, 3, 4, 6, 7, 8, 9, 10, 11};

// A frame from the source, through a pool as the engine does it.
struct Grabbed {
  FrameInfo info;
  int width = 0, height = 0;
  std::vector<std::uint8_t> pixels;
  [[nodiscard]] int at(int x, int y) const { return pixels[static_cast<std::size_t>(y * width + x)]; }
};

Grabbed grab(FrameSource& s) {
  FramePool pool(1, 64, 96);
  FrameRef f = pool.acquire();
  REQUIRE(f);
  REQUIRE(s.grab(0, *f.writable()));
  Grabbed g;
  g.info = f->info();
  g.width = f->width();
  g.height = f->height();
  for (int y = 0; y < f->height(); ++y) g.pixels.insert(g.pixels.end(), f->row(y), f->row(y) + f->width());
  return g;
}

// The gray each frame was made with: 20 + 16 k, in video's range (16 to 235), stretched to 0 to 255
// when it's read.
int gray_of(int k) { return static_cast<int>(std::lround((20 + 16 * k - 16) * 255.0 / 219.0)); }

// A webcam network's numbers for the tests: the reference tracker's gaze itself, so a map taught
// by it is known (the identity), and it can be checked without a face in the frames.
class EmbeddingFromReference : public FrameSetStage {
 public:
  void declare(Declarations& d) override {
    d.describe("Embedding from the reference (tests)", "For tests",
               "The reference tracker's gaze as a network's numbers.", "For tests.");
    reference_ = d.require<out::EyeReference>();
    embedding_ = d.provide<out::EyesEmbedding>();
  }
  void reset() override {}
  void process(FrameSetContext& c) override {
    SampleBlock& s = c.sample;
    const auto l = s.get(reference_, 0), r = s.get(reference_, 1);
    if (!l.good() || !r.good() || !std::isfinite(l->h) || !std::isfinite(r->h)) return;
    auto& e = s.write(embedding_, 0, Status::Good, 1.0);
    e.values.count = 2;
    e.values.values[0] = (l->h + r->h) / 2;  // both eyes' mean, as the taught map's target is
    e.values.values[1] = (l->v + r->v) / 2;
  }

 private:
  In<out::EyeReference> reference_;
  Out<out::EyesEmbedding> embedding_;
};

fs::path temp_folder(const std::string& name) {
  static std::mt19937_64 rng(std::random_device{}());
  fs::path p = fs::temp_directory_path() / ("openiris2-test-" + name + "-" + std::to_string(rng()));
  fs::create_directories(p);
  return p;
}

std::vector<std::string> split_tabs(const std::string& line) {
  std::vector<std::string> out;
  std::stringstream ss(line);
  std::string cell;
  while (std::getline(ss, cell, '\t')) out.push_back(cell);
  return out;
}

}  // namespace

TEST_CASE("omlab: reads the app's folder: rows, messages, targets") {
  REQUIRE(omlab::is_recording(kFolder));
  CHECK_FALSE(omlab::is_recording(kFolder.parent_path()));
  const omlab::Recording r = omlab::read_recording(kFolder);
  CHECK(r.columns.size() == 91);
  CHECK(r.times.size() == 12);  // the row cut short is left out
  CHECK(r.messages.size() == 7);
  CHECK(r.distance_cm == 40.0);
  CHECK(r.video_file.filename() == "camera_TEST.mp4");
  CHECK(r.value(3, r.column("LeftEyeX")) == -3.0);
  REQUIRE(r.trials.size() == 2);
  CHECK_FALSE(r.trials[0].pursuit);
  CHECK(r.trials[1].pursuit);
  // Saccades: a still target, y down in the app, up here.
  double h = 0, v = 0;
  CHECK_FALSE(omlab::target_at(r.trials, 1000.04, h, v));
  REQUIRE(omlab::target_at(r.trials, 1000.06, h, v));
  // The app's 5° across and 3° up are tan-based, each axis on its own: the Fick angles of that line are h 5° and v atan(tan 3° cos 5°).
  CHECK(h == 5.0);
  CHECK_THAT(v, WithinAbs(std::atan(std::tan(3.0 * kRadPerDeg) * std::cos(5.0 * kRadPerDeg)) * kDegPerRad, 1e-12));
  CHECK(v < 3.0);  // not the 3° it is on the screen's own axis
  // Pursuit: 10° at 1 Hz, from its peak (phase 90°), to the right; the experiment's end ends it.
  REQUIRE(omlab::target_at(r.trials, 1000.099 + 0.25, h, v) == false);
  REQUIRE(omlab::target_at(r.trials, 1000.099 + 0.05, h, v));
  CHECK_THAT(h, WithinAbs(10.0 * std::cos(kTwoPi * 0.05), 1e-9));
  CHECK_THAT(v, WithinAbs(0.0, 1e-12));
  CHECK_FALSE(omlab::target_at(r.trials, 1000.175, h, v));
  // Off the axes the two differ (0.1° at 10° across and 7.5° up): the target is at the Fick angles of the line to it.
  const std::vector<omlab::Trial> far = {{.number = 1, .start = 0.0, .end = 1.0, .x_deg = 10.0, .y_deg = -7.5}};
  REQUIRE(omlab::target_at(far, 0.5, h, v));
  CHECK_THAT(h, WithinAbs(10.0, 1e-12));
  CHECK_THAT(v, WithinAbs(7.388, 1e-3));
  const Vec3 line = fick_direction(h, v);  // the line to the screen point (d tan 10° across, d tan 7.5° up): its right and up over its forward
  CHECK_THAT(line.y / line.x, WithinAbs(std::tan(10.0 * kRadPerDeg), 1e-9));
  CHECK_THAT(-line.z / line.x, WithinAbs(std::tan(7.5 * kRadPerDeg), 1e-9));
}

TEST_CASE("omlab: the video's frame times and rotation from its own tables") {
  const omlab::VideoTrack v = omlab::read_video_track(kFolder / "camera_TEST.mp4");
  CHECK(v.width == 96);
  CHECK(v.height == 64);
  CHECK(v.rotation == 90);  // as an iPhone held upright stores it
  REQUIRE(v.times.size() == 11);
  CHECK(v.times[0] == 0.0);
  CHECK_THAT(v.times[4], WithinAbs(4 / 60.0, 1e-9));
  CHECK_THAT(v.times[5], WithinAbs(6 / 60.0, 1e-9));  // after the dropped picture
}

TEST_CASE("omlab: frames find their rows by time, even without the first picture") {
  const omlab::Recording r = omlab::read_recording(kFolder);
  const omlab::VideoTrack v = omlab::read_video_track(kFolder / "camera_TEST.mp4");
  double offset = 0;
  CHECK(omlab::match_rows(v.times, r.times, 1000.0, 0.002, offset) == kRows);
  CHECK(offset == 1000.0);
  // No metadata: the first row.
  CHECK(omlab::match_rows(v.times, r.times, 0.0, 0.002, offset) == kRows);
  // The phone dropped the first picture: the video's times start at what was the second frame, and
  // the metadata's first time is a frame early: ARKit's gap at k = 8 shows it.
  std::vector<double> later(v.times.begin() + 1, v.times.end());
  for (double& t : later) t -= v.times[1];
  const auto rows = omlab::match_rows(later, r.times, 1000.0, 0.002, offset);
  CHECK(rows == std::vector<int>(kRows.begin() + 1, kRows.end()));
  CHECK_THAT(offset, WithinAbs(1000.0 + 1 / 60.0, 1e-9));
}

TEST_CASE("omlab: ARKit's eye angles as OpenIris's: right and up positive") {
  // ARKit's face x points to the subject's left: an eye turned to the subject's right has x < 0.
  double h = 0, v = 0;
  omlab::arkit_eye_angles(-7.0, 2.0, h, v);
  CHECK(h == 7.0);
  CHECK(v == 2.0);
}

TEST_CASE("omlab: what the engine replays: frames and the app's messages at their frames") {
  const RecordedSession s = omlab::read_session(kFolder);
  CHECK(s.name == "omlab_demo_2026-11-11_120000");
  CHECK(s.frame_count == 11);
  CHECK_FALSE(s.replays_models);
  REQUIRE(s.events.size() == 7);
  std::vector<std::int64_t> positions;
  for (const auto& e : s.events) positions.push_back(e.position);
  CHECK(positions == std::vector<std::int64_t>{0, 0, 0, 3, 5, 5, 9});
  CHECK(s.events[3].event.message.rfind("trial,1,", 0) == 0);
  CHECK(s.events[3].event.source == "mark");  // as a stimulus program's marks are
  CHECK(s.events[3].event.data["from"] == "OMLab Mobile");
  CHECK(s.events[3].event.time == 1000.049);
  CHECK(s.events[4].event.frame_number == 6);  // the data row of the frame it's at
}

TEST_CASE("omlab: the source: upright frames on ARKit's clock, numbered by their rows, seekable") {
  FrameSourcePtr s = omlab::make_source(kFolder, false, true);
  const auto cams = s->cameras();
  REQUIRE(cams.size() == 1);
  CHECK(cams[0].role == FrameRole::Face);
  CHECK(cams[0].width == 64);  // upright: the stored 96 x 64 turned a quarter
  CHECK(cams[0].height == 96);
  CHECK_THAT(cams[0].frame_rate, WithinAbs(10 / 0.2, 1e-6));
  CHECK(s->capabilities().seekable);
  CHECK(s->frame_count() == 11);
  s->start(Pacing::AsFastAsPossible);
  for (int pos = 0; pos < 11; ++pos) {
    const Grabbed g = grab(*s);
    INFO("position " << pos);
    CHECK(g.width == 64);
    CHECK(g.height == 96);
    CHECK(g.info.source_position == pos);
    CHECK(g.info.frame_number == static_cast<std::uint64_t>(kRows[static_cast<std::size_t>(pos)]));
    CHECK_THAT(g.info.hw_timestamp, WithinAbs(1000.0 + kFrames[static_cast<std::size_t>(pos)] / 60.0, 1e-9));
    CHECK(g.info.host_timestamp == g.info.hw_timestamp);
    // Its own gray in the middle, the white corner turned to the top right (a quarter clockwise).
    CHECK(std::abs(g.at(32, 60) - gray_of(kFrames[static_cast<std::size_t>(pos)])) <= 4);
    CHECK(g.at(60, 3) > 235);
    CHECK(g.at(3, 3) < 235);
    CHECK(g.at(3, 92) < 235);
  }
  s->stop();
  s->start(Pacing::AsFastAsPossible);
  // Seeking lands on the frame asked for (by time: by number would land off in a variable rate).
  for (const std::int64_t pos : {7, 2, 9, 0, 5}) {
    s->seek(pos);
    const Grabbed g = grab(*s);
    INFO("seek " << pos);
    CHECK(g.info.source_position == pos);
    CHECK(std::abs(g.at(32, 60) - gray_of(kFrames[static_cast<std::size_t>(pos)])) <= 4);
  }
  // Paused: the same frame again and again.
  s->seek(4);
  s->set_paused(true);
  const Grabbed a = grab(*s);
  const Grabbed b = grab(*s);
  CHECK(a.info.source_position == 4);
  CHECK(b.info.source_position == 4);
  CHECK(a.pixels == b.pixels);
  s->stop();
}

TEST_CASE("omlab: opened in place of the cameras and reprocessed, with the app's data in the samples", "[realtime]") {
  const fs::path data = temp_folder("omlab");
  Tracker t;
  REQUIRE(t.settings().set("recording.folder", data.string()).empty());
  t.set_steps({{"frameset", Json::array()}, {"eye", Json::array()}, {"calibration", Json::array()}, {"analysis", Json::array()}});
  t.commands().invoke("playback.open", {{"path", kFolder.string()}});
  const Json pb = t.playback();
  CHECK(pb["kind"] == "omlab.cameras");
  CHECK(pb["title"] == "OMLab Mobile recording");
  CHECK(pb["session"] == "omlab_demo_2026-11-11_120000");
  CHECK(t.stats().playback_title == "OMLab Mobile recording");
  // Its own steps and settings: an OpenIris recording's only.
  CHECK_THROWS_AS(t.commands().invoke("playback.open", {{"path", kFolder.string()}, {"as_recorded", true}}), CommandError);
  {
    INFO(Json(t.plugin_problems()).dump());
    REQUIRE(t.plugin_problems().empty());
    const Json listing = t.commands().invoke("pipeline.list");
    REQUIRE(listing["order"][0] == "source");
    CHECK(listing["steps"]["source"]["component"] == "omlab.cameras");
  }
  const std::string out = t.commands().invoke("processing.run", {{"name", "omlab"}}).at("folder").get<std::string>();
  REQUIRE(t.wait_until_finished(30.0));
  t.commands().invoke("tracking.stop");

  // One sample per frame, numbered by its data row, on ARKit's clock, with the app's data.
  std::ifstream in(fs::path(out) / "omlab_samples.tsv");
  std::string line;
  REQUIRE(std::getline(in, line));
  const auto header = split_tabs(line);
  auto column = [&](const std::string& name) {
    for (std::size_t i = 0; i < header.size(); ++i) {
      if (header[i] == name) return static_cast<int>(i);
    }
    return -1;
  };
  INFO(line);
  const int fn = column("frame_number"), lh = column("left_eye_reference_h"), h = column("right_eye_reference_h"),
            th = column("target_h"), tv = column("target_v"), blink = column("omlab_face_blend_shapes_left_blink");
  REQUIRE(fn >= 0);
  REQUIRE(lh >= 0);
  REQUIRE(h >= 0);
  REQUIRE(th >= 0);
  REQUIRE(tv >= 0);
  REQUIRE(blink >= 0);
  std::vector<std::vector<std::string>> rows;
  while (std::getline(in, line)) rows.push_back(split_tabs(line));
  REQUIRE(rows.size() == 11);
  for (std::size_t i = 0; i < rows.size(); ++i) {
    const int row = kRows[i];
    INFO("sample " << i << ", row " << row);
    CHECK(rows[i][static_cast<std::size_t>(fn)] == std::to_string(i));  // the frame set's number: a frame the camera lost takes none
    if (row < 11) {
      CHECK(std::stod(rows[i][static_cast<std::size_t>(lh)]) == row);           // h = -LeftEyeX
      CHECK(std::stod(rows[i][static_cast<std::size_t>(h)]) == row + 1.0);      // the right eye's own
      CHECK_THAT(std::stod(rows[i][static_cast<std::size_t>(blink)]), WithinAbs(0.01 * row, 1e-6));
    } else {
      CHECK(rows[i][static_cast<std::size_t>(lh)] == "NaN");  // ARKit lost the eyes: not measured
    }
  }
  CHECK(std::stod(rows[3][static_cast<std::size_t>(th)]) == 5.0);
  // The app's 3° up on the screen's own axis, 5° across: Fick, written to 6 decimals.
  CHECK_THAT(std::stod(rows[3][static_cast<std::size_t>(tv)]),
             WithinAbs(std::atan(std::tan(3.0 * kRadPerDeg) * std::cos(5.0 * kRadPerDeg)) * kDegPerRad, 1e-5));
  CHECK(rows[0][static_cast<std::size_t>(th)] == "NaN");  // no target yet
  // The sidecar says where it came from.
  std::ifstream side_in(fs::path(out) / "omlab_samples.json");
  const Json side = Json::parse(side_in);
  CHECK(side["derived_from"]["kind"] == "omlab.cameras");
  CHECK(side["derived_from"]["title"] == "OMLab Mobile recording");
  // The app's messages, with their times.
  std::ifstream events(fs::path(out) / "omlab_log.jsonl");
  std::string all((std::istreambuf_iterator<char>(events)), std::istreambuf_iterator<char>());
  CHECK(all.find("trial,1,duration,0.05,xdeg,5") != std::string::npos);
  CHECK(all.find("OMLab Mobile") != std::string::npos);
  t.commands().invoke("playback.close");
  std::error_code ec;
  fs::remove_all(data, ec);
}

TEST_CASE("omlab: calibrated on the reference tracker (ARKit), then reprocessed with it", "[realtime]") {
  // SaccadeJS's regression taught by ARKit's gaze in the file (OMLAB-SPEC 5.1): the whole file once,
  // as fast as possible, nothing recorded; then every frame's gaze from that map, labelled "taught".
  load_plugins();  // the saccadejs plugin's calibration
  if (!CalibrationRegistry::instance().create("webcam.gaze.embedding")) SKIP("the saccadejs plugin isn't built here");
  declare_test_family();
  FrameSetStageRegistry::instance().add({"test", "embedding_from_reference", "test", [] { return std::make_unique<EmbeddingFromReference>(); }});
  const fs::path data = temp_folder("omlab-teach");
  Tracker t;
  REQUIRE(t.settings().set("recording.folder", data.string()).empty());
  t.set_steps({{"frameset", Json::array({"oi.test.embedding_from_reference"})},
               {"eye", Json::array()},
               {"calibration", Json::array({"webcam.gaze.embedding"})},
               {"analysis", Json::array()}});
  // The test's reference moves a degree a frame: every frame counts, none left out for its speed.
  REQUIRE(t.settings().set("calibration.webcam.gaze.embedding.reference_speed", 0.0).empty());
  // Not before a file that gives a reference tracker's gaze is open.
  CHECK_THROWS_AS(t.commands().invoke("calibration.start", {{"component", "webcam.gaze.embedding"}, {"procedure", "reference"}}),
                  CommandError);
  t.commands().invoke("playback.open", {{"path", kFolder.string()}});
  {
    const Json list = t.commands().invoke("calibration.list");
    INFO(list.dump());
    REQUIRE(list["calibrations"][0]["procedures"].size() == 3);
    const Json& taught = list["calibrations"][0]["procedures"][2];
    CHECK(taught["id"] == "reference");
    CHECK(taught["reference"] == "oi/eye/reference");
    CHECK(taught["ready"] == true);
    CHECK(taught["targets"].empty());
  }
  // Runs the file itself, tracking or not.
  t.commands().invoke("calibration.start", {{"component", "webcam.gaze.embedding"}, {"procedure", "reference"}});
  CHECK(t.stats().teaching);
  REQUIRE(t.wait_until_finished(30.0));
  t.commands().invoke("tracking.stop");
  CHECK_FALSE(t.stats().teaching);
  const Json result = t.calibration_status()["result"];
  INFO(result.dump());
  REQUIRE(result["ok"] == true);
  CHECK(result["samples"] == 11);  // every frame of the file
  CHECK(std::string(result["message"]).find("from the reference on left-out stretches (10 of 11 frames)") != std::string::npos);
  const auto model = t.models().get("oi/gaze/embedding_model");
  REQUIRE(model);
  CHECK(model->values["basis"] == "taught");  // fitted to the reference's gaze, not to targets: said once, in the record
  CHECK(model->values["taught"]["by"] == "oi/eye/reference");
  CHECK(model->values["taught"]["frames"]["both"]["frames"] == 10);  // the last frame has no reference
  CHECK(model->quality["both_left_out_deg"].get<double>() < 0.5);
  // The reference's own range, both eyes' gaze: at its farthest (10 + 11) / 2.
  const Json range_h = model->values["groups"]["both"]["range_deg"]["h"];
  REQUIRE(range_h.size() == 2);
  CHECK(std::max(std::abs(range_h[0].get<double>()), std::abs(range_h[1].get<double>())) == 10.5);
  // No session recorded: only the calibration's file (PLUGINS-SPEC 8.7).
  for (const auto& e : fs::directory_iterator(data)) CHECK(e.path().filename() == "calibrations");

  // Reprocessed with it: the reference's gaze back.
  const std::string out = t.commands().invoke("processing.run", {{"name", "taught"}}).at("folder").get<std::string>();
  REQUIRE(t.wait_until_finished(30.0));
  t.commands().invoke("tracking.stop");
  std::ifstream in(fs::path(out) / "taught_samples.tsv");
  std::string line;
  REQUIRE(std::getline(in, line));
  const auto header = split_tabs(line);
  auto column = [&](const std::string& name) {
    for (std::size_t i = 0; i < header.size(); ++i) {
      if (header[i] == name) return static_cast<int>(i);
    }
    return -1;
  };
  const int gh = column("gaze_conjugate_angles_h"),
            rh = column("left_eye_reference_h"), rr = column("right_eye_reference_h");
  REQUIRE(gh >= 0);
  CHECK(column("gaze_conjugate_angles_basis") < 0);  // not a column: the model says it once
  REQUIRE(rh >= 0);
  REQUIRE(rr >= 0);
  int compared = 0;
  while (std::getline(in, line)) {
    const auto row = split_tabs(line);
    if (row[static_cast<std::size_t>(rh)] == "NaN") continue;
    INFO(line);
    // The reference's both-eyes gaze: the mean of the two eyes'.
    const double reference = (std::stod(row[static_cast<std::size_t>(rh)]) + std::stod(row[static_cast<std::size_t>(rr)])) / 2;
    CHECK_THAT(std::stod(row[static_cast<std::size_t>(gh)]), WithinAbs(reference, 0.5));
    ++compared;
  }
  CHECK(compared == 10);
  t.commands().invoke("playback.close");
  std::error_code ec;
  fs::remove_all(data, ec);
}
