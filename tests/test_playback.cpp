// Playback and reprocessing (SPEC 16): videos replacing the cameras, a recording replayed with its
// own setup or reprocessed with other stages, local only.
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <random>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "rig_support.hpp"
#include "openiris/app_folders.hpp"
#include "openiris/clock.hpp"
#include "openiris/model_files.hpp"
#include "openiris/outputs.hpp"
#include "openiris/play_together.hpp"
#include "openiris/playback.hpp"
#include "openiris/recording.hpp"
#include "openiris/simulated_subject.hpp"
#include "openiris/tracker.hpp"
#include "openiris/video_source.hpp"
#include "test_family.hpp"

using namespace oi;
namespace fs = std::filesystem;

namespace {

fs::path temp_folder(const std::string& name) {
  static std::mt19937_64 rng(std::random_device{}());
  fs::path p = fs::temp_directory_path() / ("openiris2-test-" + name + "-" + std::to_string(rng()));
  fs::create_directories(p);
  return p;
}

double time_scale() {
  const char* s = std::getenv("OI_TEST_TIME_SCALE");
  return s ? std::max(1.0, std::atof(s)) : 1.0;
}

bool wait_for(const std::function<bool()>& done, double seconds) {
  const double end = now() + seconds * time_scale();
  while (now() < end) {
    if (done()) return true;
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  return done();
}

void remove_folder(const fs::path& p) {
  std::error_code ec;
  fs::remove_all(p, ec);
}

std::vector<std::string> split(const std::string& line) {
  std::vector<std::string> out;
  std::stringstream ss(line);
  std::string cell;
  while (std::getline(ss, cell, '\t')) out.push_back(cell);
  return out;
}

// A TSV file as rows of cells, keyed by its header.
struct Table {
  std::vector<std::string> header;
  std::vector<std::vector<std::string>> rows;
  [[nodiscard]] int column(const std::string& name) const {
    for (std::size_t i = 0; i < header.size(); ++i) {
      if (header[i] == name) return static_cast<int>(i);
    }
    return -1;
  }
};

Table read_tsv(const fs::path& file) {
  Table t;
  std::ifstream in(file);
  std::string line;
  if (std::getline(in, line)) t.header = split(line);
  while (std::getline(in, line)) t.rows.push_back(split(line));
  return t;
}

Json read_json(const fs::path& file) {
  std::ifstream in(file);
  return Json::parse(in);
}

// A log file's lines, each a JSON object (log.hpp).
std::vector<Json> read_jsonl(const fs::path& file) {
  std::vector<Json> out;
  std::ifstream in(file);
  for (std::string line; std::getline(in, line);) out.push_back(Json::parse(line));
  return out;
}

// A short recording with synthetic eyes: a message, a one-target calibration (a model fitted
// while recording), another message. Returns its folder.
std::string record_session(const fs::path& data) {
  Tracker t;
  test::use_rig_of_source(t);  // the rig is the profile's: this test's source draws with its own
  // The pupil alone: the model it records is the pupil's, so it still gives gaze when a reprocessing takes the glints away.
  t.commands().invoke("pipeline.connect", {{"step", "oi.gaze.eye_model"}, {"input", "oi/glints"}, {"from", nullptr}});
  t.settings().set("source.cameras.synthetic.frame_rate", 250.0);
  t.settings().set("recording.folder", data.string());
  t.settings().set("calibration.gaze.eye_model.settle", 0.1);
  t.settings().set("calibration.gaze.eye_model.collect", 0.2);
  t.commands().invoke("tracking.start");
  // Calibrated first: nothing changes a model while recording (PLUGINS-SPEC 8.7, decision 2).
  t.commands().invoke("calibration.start", {{"component", "oi.gaze.eye_model"}, {"procedure", "one_point"}});
  REQUIRE(wait_for([&] { return t.models().get("oi/eye/model") != nullptr && !t.calibration_status().value("active", true); }, 10.0));
  const std::string folder = t.commands().invoke("recording.start", {{"name", "orig"}}).at("folder").get<std::string>();
  REQUIRE(wait_for([&] { return t.stats().recorder.framesets_written > 60; }, 5.0));
  t.commands().invoke("event.add", {{"message", "stimulus on"}});
  const auto on_at = t.stats().recorder.framesets_written;
  REQUIRE(wait_for([&] { return t.stats().recorder.framesets_written > on_at + 60; }, 5.0));
  t.commands().invoke("event.add", {{"message", "stimulus off"}});
  REQUIRE(wait_for([&] { return t.stats().recorder.framesets_written > on_at + 100; }, 5.0));
  t.commands().invoke("tracking.stop");
  return folder;
}

}  // namespace

TEST_CASE("a recording says how many frames were lost, by cause: in its events and its summary", "[realtime]") {
  const fs::path data = temp_folder("lost");
  Tracker t;
  t.settings().set("source.cameras.synthetic.frame_rate", 250.0);
  t.settings().set("recording.folder", data.string());
  t.commands().invoke("tracking.start");
  const std::string folder = t.commands().invoke("recording.start", {{"name", "lost"}}).at("folder").get<std::string>();
  REQUIRE(wait_for([&] { return t.stats().recorder.framesets_written > 30; }, 5.0));
  // As the core reports them, once a second while frames are being lost.
  Event e;
  e.source = "frames";
  e.message = "frames dropped: test";
  e.data = {{"camera", 3}, {"recording_behind", 5}};
  t.add_event(e);
  e.data = {{"recording_behind", 2}, {"unpaired", 1}};
  t.add_event(e);
  t.commands().invoke("tracking.stop");

  const Json lost = read_json(fs::path(folder) / "lost_samples.json")["summary"]["frames_lost"];
  // At least the reported ones (a slow machine may really lose some on top).
  REQUIRE(lost["camera"].get<std::uint64_t>() >= 3);
  REQUIRE(lost["recording_behind"].get<std::uint64_t>() >= 7);
  REQUIRE(lost["unpaired"].get<std::uint64_t>() >= 1);
  REQUIRE(lost.contains("no_free_frame"));
  REQUIRE(lost["not_recorded"].get<std::uint64_t>() == t.stats().recorder.framesets_dropped);
  int dropped_rows = 0;
  for (const auto& l : read_jsonl(fs::path(folder) / "lost_log.jsonl")) dropped_rows += l["category"] == "frames" ? 1 : 0;
  REQUIRE(dropped_rows >= 2);
  remove_folder(data);
}

TEST_CASE("the disk: its free space and write speed are told, and recording.check says whether a recording fits") {
  const fs::path data = temp_folder("disk-check");
  REQUIRE(disk_free_bytes(data) > 0);
  REQUIRE(disk_free_bytes(data / "not" / "yet") > 0);  // the folder above that exists
  REQUIRE(measure_write_speed(data, std::size_t{8} << 20) > 0);
  REQUIRE(std::distance(fs::directory_iterator(data), fs::directory_iterator()) == 0);  // its file deleted

  Tracker t;
  t.settings().set("recording.folder", data.string());
  Json c = t.commands().invoke("recording.check");
  REQUIRE(c["folder"] == data.string());
  REQUIRE(c["free_bytes"].get<double>() > 0);
  REQUIRE(c["bytes_per_second"].get<double>() > 0);  // the synthetic cameras, over a cautious compression
  REQUIRE(c["seconds_left"].get<double>() > 0);
  REQUIRE(c["level"].is_string());
  // The write speed comes in the background, once.
  REQUIRE(wait_for([&] {
    sleep_until(now() + 1.1);  // past the answer's second
    c = t.commands().invoke("recording.check");
    return !c["measuring_write_speed"].get<bool>();
  }, 30.0));
  REQUIRE(c["write_bytes_per_second"].get<double>() > 0);
  // Keeping more free than the disk has: no recording fits, and it says so.
  t.settings().set("recording.keep_free_mb", std::int64_t{100000000});
  sleep_until(now() + 1.1);
  c = t.commands().invoke("recording.check");
  REQUIRE(c["level"] == "bad");
  REQUIRE(c["seconds_left"].get<double>() == 0);
  REQUIRE(c["problems"][0]["text"].get<std::string>().find("min of recording") != std::string::npos);
  remove_folder(data);
}

TEST_CASE("a recording stops by itself before the disk is full, with its files whole, and tracking goes on", "[realtime]") {
  const fs::path data = temp_folder("disk-full");
  std::string folder;
  {
    Tracker t;
    t.settings().set("source.cameras.synthetic.frame_rate", 250.0);
    t.settings().set("recording.folder", data.string());
    t.commands().invoke("tracking.start");
    folder = t.commands().invoke("recording.start", {{"name", "full"}}).at("folder").get<std::string>();
    REQUIRE(wait_for([&] { return t.stats().recorder.framesets_written > 30; }, 5.0));
    REQUIRE(wait_for([&] { return t.stats().disk_free_bytes > 0; }, 5.0));  // measured once a second while recording
    REQUIRE(wait_for([&] { return t.stats().disk_seconds_left > 0; }, 5.0));  // from the second measure on
    // The disk "nearly full": more must be kept free than there is.
    t.settings().set("recording.keep_free_mb", std::int64_t{100000000});
    REQUIRE(wait_for([&] { return t.state() == State::Tracking; }, 5.0));
    REQUIRE_FALSE(t.stats().recording);
    bool told = false;
    for (const auto& e : t.recent_events()) told = told || (e.source == "disk" && e.message.find("nearly full") != std::string::npos);
    REQUIRE(told);
    // Tracking goes on.
    const auto before = t.stats().framesets;
    REQUIRE(wait_for([&] { return t.stats().framesets > before + 20; }, 5.0));
    t.commands().invoke("tracking.stop");
  }  // the recorder has finished closing
  const Json side = read_json(fs::path(folder) / "full_samples.json");
  REQUIRE(side.contains("summary"));  // written when its files closed
  REQUIRE(side["summary"]["framesets_recorded"].get<std::uint64_t>() > 30);
  bool in_log = false;
  for (const auto& l : read_jsonl(fs::path(folder) / "full_log.jsonl")) in_log = in_log || l["category"] == "disk";
  REQUIRE(in_log);  // in the recording too
  remove_folder(data);
}

TEST_CASE("frames lost are none on a clean run, and the stats say so by cause", "[realtime]") {
  Tracker t;
  t.settings().set("source.cameras.synthetic.frame_rate", 250.0);
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().framesets > 200; }, 5.0));
  const auto s = t.stats();
  t.commands().invoke("tracking.stop");
  REQUIRE(s.lost_no_free_frame.size() == s.camera_gaps.size());
  for (std::size_t c = 0; c < s.camera_gaps.size(); ++c) REQUIRE(s.lost_no_free_frame[c] <= s.camera_gaps[c]);
  REQUIRE(s.lost_recording_behind == 0);  // not recording
}

TEST_CASE("playback: a recording keeps the models it started with, for every frame", "[realtime]") {
  const fs::path data = temp_folder("pb-models");
  const std::string folder = record_session(data);
  const auto session = read_recorded_session(folder);
  // Calibrated before it started: the models are in its calibration record, and none changes while it records.
  REQUIRE_FALSE(session.initial.models.empty());
  bool eye = false;
  for (const auto& m : session.initial.models) {
    if (m.id == "oi/eye/model") {
      eye = true;
      CHECK(m.by.rfind("oi.gaze.eye_model", 0) == 0);
    }
  }
  CHECK(eye);
  CHECK(session.model_fitters() == std::vector<std::string>{"oi.gaze.eye_model"});
  // The messages to replay, at their frames.
  std::set<std::string> messages;
  for (const auto& e : session.events) messages.insert(e.event.message);
  CHECK(messages.count("stimulus on"));
  CHECK(messages.count("stimulus off"));
  remove_folder(data);
}

TEST_CASE("reprocessing a recording with another stage: a complete new session, lined up with the original", "[realtime]") {
  const fs::path data = temp_folder("pb-reprocess");
  const std::string folder = record_session(data);
  const std::string name = session_name(folder);
  const auto original_samples = fs::path(folder) / (name + "_samples.tsv");
  const auto original_size = fs::file_size(original_samples);
  const Json original_side = read_json(fs::path(folder) / (name + "_samples.json"));
  const auto recorded = original_side["summary"]["framesets_recorded"].get<std::uint64_t>();

  Tracker t;
  t.settings().set("recording.folder", data.string());
  // Open it: the recording describes the source; the current profile (default) processes it.
  t.commands().invoke("playback.open", {{"path", folder}});
  REQUIRE(t.playback()["kind"] == "oi.cameras.recording");
  REQUIRE(t.source()->capabilities().seekable);
  // Its model is the recording's: the one it started with.
  CHECK(t.models().get("oi/eye/model"));
  // A different stage: no glints; and a step that gives the eyelids (a new output).
  t.remove_step("oi.glints.blob");
  (void)t.add_step("oi.eyelids.edges");
  REQUIRE(t.plugin_problems().empty());

  const std::string out = t.commands().invoke("processing.run", Json::object()).at("folder").get<std::string>();
  REQUIRE(out != folder);
  REQUIRE(t.playback()["reprocessing"] == true);
  // Reprocessing runs from start to end: no scrolling.
  REQUIRE_THROWS_AS(t.commands().invoke("playback.seek", {{"position", 5}}), CommandError);
  REQUIRE_THROWS_AS(t.commands().invoke("playback.pause"), CommandError);
  REQUIRE(t.wait_until_finished(30.0 * time_scale()));
  // The recording's model is in effect throughout, as it was.
  REQUIRE(t.models().get("oi/eye/model"));
  t.commands().invoke("tracking.stop");
  REQUIRE(t.state() == State::Idle);
  // Afterwards the file plays again, scrollable.
  REQUIRE(t.playback()["reprocessing"] == false);

  // The original is untouched; the new session is complete and lined up with it.
  CHECK(fs::file_size(original_samples) == original_size);
  const Table orig = read_tsv(original_samples);
  const Table again = read_tsv(fs::path(out) / "reprocessed_samples.tsv");
  REQUIRE(again.rows.size() == recorded);  // every recorded frame set, once
  for (const auto& file : fs::directory_iterator(out)) CHECK(file.path().filename().string().find("_cam") == std::string::npos);
  // The recorded frames: camera 0's, in order. The new session's frame set numbers are the recorded sets' places, from 0.
  const Table frames = read_tsv(fs::path(folder) / (name + "_frames.tsv"));
  std::vector<std::vector<std::string>> cam0;
  for (const auto& r : frames.rows) {
    if (r[0] == "0") cam0.push_back(r);
  }
  REQUIRE(cam0.size() == recorded);
  const int fn = again.column("frame_number");
  const int tm = again.column("time");
  REQUIRE(fn >= 0);
  REQUIRE(tm >= 0);
  const std::size_t n = recorded;
  for (std::size_t i = 0; i < n; ++i) CHECK(again.rows[i][static_cast<std::size_t>(fn)] == std::to_string(i));
  // A sample's time (its frame set's) is the original's, set by set: the recording's own zero and times.
  std::map<std::string, std::string> time_then;
  for (const auto& r : orig.rows) time_then[r[static_cast<std::size_t>(orig.column("frame_number"))]] = r[static_cast<std::size_t>(orig.column("time"))];
  std::size_t compared = 0;
  for (const auto& r : again.rows) {
    const auto it = time_then.find(r[static_cast<std::size_t>(fn)]);
    if (it == time_then.end()) continue;  // a frame set the live path skipped
    ++compared;
    CHECK(std::abs(std::stod(r[static_cast<std::size_t>(tm)]) - std::stod(it->second)) < 1e-5);
  }
  CHECK(compared > n / 2);
  // Columns: the glints are gone, the eyelids are new, the pupil is still there.
  CHECK(orig.column("left_glints_1_position_x") >= 0);
  CHECK(again.column("left_glints_1_position_x") < 0);
  CHECK(again.column("left_pupil_center_x") >= 0);
  CHECK(again.column("left_eyelids_opening_upper_deg") >= 0);
  // Calibrated gaze from the first frame: the recorded model applies to every frame.
  const int gaze = again.column("left_eye_angles_h");
  REQUIRE(gaze >= 0);
  CHECK(again.rows.front()[static_cast<std::size_t>(gaze)] != "NaN");
  CHECK(again.rows.back()[static_cast<std::size_t>(gaze)] != "NaN");

  // The sidecar says where it came from and what differs.
  const Json side = read_json(fs::path(out) / "reprocessed_samples.json");
  const Json& from = side["derived_from"];
  CHECK(from["kind"] == "oi.cameras.recording");
  CHECK(from["session"] == name);
  CHECK(from["reprocessing"] == true);
  CHECK(from["recorded_by"] == original_side["software"]["build"]);
  CHECK(from["outputs_not_reproduced"].dump().find("oi/glints") != std::string::npos);
  CHECK(from["outputs_new"].dump().find("oi/eyelids/opening") != std::string::npos);
  CHECK(from["models_from_recording"].dump().find("oi/eye/model") != std::string::npos);
  CHECK(from.contains("note"));  // other stages than the model was fitted on
  // The models it used are its own calibration record's, as the recording's was.
  const Json record = read_calibration_record(fs::path(out) / side["calibration_record"]["file"].get<std::string>());
  CHECK(record["models"].dump().find("oi/eye/model") != std::string::npos);

  // The events: the messages at their original frames.
  const auto orig_log = read_jsonl(fs::path(folder) / (name + "_log.jsonl"));
  const auto new_log = read_jsonl(fs::path(out) / "reprocessed_log.jsonl");
  auto frame_of = [](const std::vector<Json>& lines, const std::string& message) -> std::int64_t {
    for (const auto& l : lines) {
      if (l["category"] == "mark" && l["message"] == message && l.contains("frame")) return l["frame"].get<std::int64_t>();
    }
    return -1;
  };
  for (const char* m : {"stimulus on", "stimulus off"}) {
    INFO(m);
    CHECK(frame_of(orig_log, m) > 0);
    CHECK(frame_of(new_log, m) == frame_of(orig_log, m));
  }
  remove_folder(data);
}

TEST_CASE("replaying a recording as recorded gives its own stages and settings back") {
  const fs::path data = temp_folder("pb-asrec");
  std::string folder;
  {
    Tracker t;
    t.settings().set("source.cameras.synthetic.frame_rate", 250.0);
    t.settings().set("recording.folder", data.string());
    t.remove_step("oi.glints.blob");  // recorded without glints
    t.settings().set("pipeline.pupil.centroid.angles", std::int64_t{16});
    t.commands().invoke("tracking.start");
    folder = t.commands().invoke("recording.start", {{"name", "r"}}).at("folder").get<std::string>();
    REQUIRE(wait_for([&] { return t.stats().recorder.framesets_written > 100; }, 5.0));
    t.commands().invoke("tracking.stop");
  }
  Tracker t;
  t.settings().set("recording.folder", data.string());
  t.settings().set("eyes.left.x", std::int64_t{10});  // the profile's own eye region
  const auto unsaved_before = t.unsaved_changes();
  t.commands().invoke("playback.open", {{"path", folder}});
  // Offered as a profile while the recording is open.
  bool offered = false;
  for (const auto& p : t.profiles()) offered = offered || p.name == kAsRecordedProfile;
  REQUIRE(offered);
  // The recording's eye regions, not the profile's.
  CHECK(t.settings().to_json()["eyes.left.x"] == 0);
  // Its eye regions aren't changes to the profile.
  CHECK(t.unsaved_changes() == unsaved_before);
  t.load_profile(kAsRecordedProfile);
  CHECK(t.current_profile() == kAsRecordedProfile);
  CHECK(t.pipeline_config().value("glints", "") == "");
  CHECK(t.settings().to_json()["pipeline.pupil.centroid.angles"] == 16);
  CHECK(t.playback()["kind"] == "oi.cameras.recording");  // the file still plays
  REQUIRE_THROWS_AS(t.save_profile(kAsRecordedProfile), CommandError);

  const std::string out = t.reprocess({{"name", "same"}});
  REQUIRE(t.wait_until_finished(30.0 * time_scale()));
  t.stop();
  const Table orig = read_tsv(fs::path(folder) / "r_samples.tsv");
  const Table again = read_tsv(fs::path(out) / "same_samples.tsv");
  CHECK(again.header == orig.header);  // the same columns
  CHECK(again.rows.size() >= orig.rows.size());  // and every frame set, even those skipped live

  // Closing gives the profile's cameras and eye region back.
  t.close_playback();
  CHECK(t.playback().is_null());
  CHECK(t.source()->id() == "oi.cameras.synthetic");
  CHECK(t.settings().to_json()["eyes.left.x"] == 10);
  remove_folder(data);
}

TEST_CASE("a recording's text files have the keys and columns they promise (D535)") {
  const fs::path data = temp_folder("pb-promise");
  std::string folder;
  {
    Tracker t;
    t.settings().set("source.cameras.synthetic.frame_rate", 250.0);
    t.settings().set("recording.folder", data.string());
    t.commands().invoke("tracking.start");
    folder = t.commands().invoke("recording.start", {{"name", "p"}}).at("folder").get<std::string>();
    REQUIRE(wait_for([&] { return t.stats().recorder.framesets_written > 60; }, 5.0));
    t.commands().invoke("tracking.stop");
  }
  const Json side = read_json(fs::path(folder) / "p_samples.json");
  for (const char* key : kSidecarStableKeys) {
    INFO(key);
    CHECK(side.contains(key));
  }
  // Each column of the sidecar says its unit and sign, and the samples file has the columns the sidecar lists, the timing ones first.
  for (const auto& c : side.at("columns")) {
    CHECK(c.contains("name"));
    CHECK(c.contains("units"));
    CHECK(c.contains("signs"));
  }
  const Table samples = read_tsv(fs::path(folder) / "p_samples.tsv");
  REQUIRE(samples.header.size() >= kTimingColumns.size());
  for (std::size_t i = 0; i < kTimingColumns.size(); ++i) CHECK(samples.header[i] == kTimingColumns[i]);
  CHECK(samples.header.size() == side.at("columns").size());
  // The events and frames files have their columns, in order, and the log's lines have the first five keys.
  const Table events = read_tsv(fs::path(folder) / "p_events.tsv");
  REQUIRE(events.header.size() == kEventColumns.size());
  for (std::size_t i = 0; i < kEventColumns.size(); ++i) CHECK(events.header[i] == kEventColumns[i]);
  const Table frames = read_tsv(fs::path(folder) / "p_frames.tsv");
  REQUIRE(frames.header.size() == kFrameColumns.size());
  for (std::size_t i = 0; i < kFrameColumns.size(); ++i) CHECK(frames.header[i] == kFrameColumns[i]);
  for (const auto& line : read_jsonl(fs::path(folder) / "p_log.jsonl")) {
    for (std::size_t i = 0; i < 5; ++i) CHECK(line.contains(kLogKeys[i]));
    for (const auto& [key, value] : line.items()) {
      INFO(key);
      CHECK(std::find_if(kLogKeys.begin(), kLogKeys.end(), [&](const char* k) { return key == k; }) != kLogKeys.end());
    }
  }
  remove_folder(data);
}

TEST_CASE("a recording's text files have one version, in the sidecar, and every reader checks it first") {
  const fs::path data = temp_folder("pb-version");
  std::string folder;
  {
    Tracker t;
    t.settings().set("source.cameras.synthetic.frame_rate", 250.0);
    t.settings().set("recording.folder", data.string());
    t.commands().invoke("tracking.start");
    folder = t.commands().invoke("recording.start", {{"name", "v"}}).at("folder").get<std::string>();
    REQUIRE(wait_for([&] { return t.stats().recorder.framesets_written > 60; }, 5.0));
    t.commands().invoke("tracking.stop");
  }
  const fs::path sidecar = fs::path(folder) / "v_samples.json";
  const Json written = read_json(sidecar);

  // Written once, in the sidecar: 1 is the format as the 0.2 conventions have it.
  CHECK(std::string(kRecordingVersionKey) == "openiris2_recording");
  CHECK(kRecordingVersion == 1);
  CHECK(written.at("openiris2_recording") == 1);
  for (const char* other : {"v_samples.tsv", "v_frames.tsv", "v_events.tsv", "v_log.jsonl"}) {
    std::ifstream in(fs::path(folder) / other);
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    INFO(other);
    CHECK(text.find("openiris2_recording") == std::string::npos);
  }
  // The conventions are the version's: 1 is the frame x forward, y right, z down.
  CHECK(written.at("conventions").dump().find("x forward") != std::string::npos);

  auto set_sidecar = [&](const std::function<void(Json&)>& change) {
    Json side = written;
    change(side);
    std::ofstream(sidecar) << side.dump(2);
  };
  // Every reader of the folder, each refusing the same way: a RecordingVersionError, before it reads anything else.
  auto readers_refuse = [&](const std::vector<std::string>& in_message) {
    const std::string video = (fs::path(folder) / "v_cam0.avi").string();
    auto message_of = [&](const std::function<void()>& read) {
      try {
        read();
      } catch (const RecordingVersionError& e) {
        return std::string(e.what());
      }
      return std::string("no error");
    };
    const std::vector<std::pair<std::string, std::function<void()>>> readers = {
        {"read_sidecar", [&] { (void)read_sidecar(folder); }},
        {"read_recorded_session", [&] { (void)read_recorded_session(folder); }},
        {"make_recording_source", [&] { (void)make_recording_source(folder); }},
        {"OividReader (the video in the folder)", [&] { OividReader reader(video); }},
        {"convert_session", [&] { (void)convert_session(folder, ConvertOptions{}); }},
    };
    for (const auto& [name, read] : readers) {
      INFO(name);
      const std::string message = message_of(read);
      for (const auto& part : in_message) CHECK(message.find(part) != std::string::npos);
    }
    // Playback, as the commands have it: the message comes through to the person.
    Tracker t;
    t.settings().set("recording.folder", data.string());
    try {
      t.commands().invoke("playback.open", {{"path", folder}});
      FAIL("playback.open opened it");
    } catch (const CommandError& e) {
      for (const auto& part : in_message) CHECK(std::string(e.what()).find(part) != std::string::npos);
    }
  };

  SECTION("version 1 opens") {
    CHECK_NOTHROW(read_sidecar(folder));
    CHECK_NOTHROW(read_recorded_session(folder));
    CHECK_NOTHROW(make_recording_source(folder));
    Tracker t;
    t.settings().set("recording.folder", data.string());
    CHECK_NOTHROW(t.commands().invoke("playback.open", {{"path", folder}}));
  }
  SECTION("a newer version is refused, with both numbers") {
    set_sidecar([](Json& side) { side["openiris2_recording"] = kRecordingVersion + 1; });
    readers_refuse({"format version " + std::to_string(kRecordingVersion + 1), "newer than the version " + std::to_string(kRecordingVersion),
                    "newer OpenIris 2"});
  }
  SECTION("none, or a value that is no version, is refused too") {
    set_sidecar([](Json& side) { side.erase("openiris2_recording"); });
    readers_refuse({"no \"openiris2_recording\"", "reads recording format version 1"});
    set_sidecar([](Json& side) { side["openiris2_recording"] = "1"; });
    readers_refuse({"\"openiris2_recording\" is \"1\"", "reads recording format version 1"});
    set_sidecar([](Json& side) { side["openiris2_recording"] = 0; });
    readers_refuse({"\"openiris2_recording\" is 0", "reads recording format version 1"});
  }
  remove_folder(data);
}

TEST_CASE("a calibration that can't use the recording's calibration doesn't run", "[realtime]") {
  const fs::path data = temp_folder("pb-compat");
  const std::string folder = record_session(data);  // calibrated with oi.gaze.eye_model
  Tracker t;
  t.commands().invoke("playback.open", {{"path", folder}});
  REQUIRE(t.plugin_problems().empty());
  // oi.gaze.regression makes the gaze angles too, but can't use the recording's eye model.
  t.set_calibration(Json::array({"oi.gaze.regression"}));
  const auto problems = t.plugin_problems();
  REQUIRE(problems.size() == 1);
  CHECK(problems[0].find("oi.gaze.regression makes oi/eye/angles") != std::string::npos);
  CHECK(problems[0].find("use oi.gaze.eye_model") != std::string::npos);
  REQUIRE_THROWS(t.start(Pacing::AsFastAsPossible));
  // Without it (no calibrated gaze, so no saccades: they read it), it runs.
  t.set_calibration(Json::array());
  t.set_analysis(Json::array({"events.blinks.status"}));
  CHECK(t.plugin_problems().empty());
  t.set_analysis(Json::array({"events.saccades.velocity", "events.blinks.status"}));
  remove_folder(data);
}

TEST_CASE("playback replays the recording's events at their frames, again after a jump back, with its models throughout", "[realtime]") {
  const fs::path data = temp_folder("pb-jump");
  const std::string folder = record_session(data);
  const auto session = read_recorded_session(folder);
  std::int64_t on_at = -1;
  for (const auto& e : session.events) {
    if (e.event.message == "stimulus on") on_at = e.position;
  }
  REQUIRE(on_at > 0);

  Tracker t;
  std::atomic<int> seen{0};
  t.on_event([&](const Event& e) {
    if (e.message == "stimulus on") seen.fetch_add(1);
  });
  t.commands().invoke("playback.open", {{"path", folder}, {"loop", false}});
  t.start(Pacing::AsFastAsPossible);
  REQUIRE(t.wait_until_finished(30.0 * time_scale()));
  t.stop();
  CHECK(seen.load() == 1);
  CHECK(t.models().get("oi/eye/model"));
  // Back before the message: the recording's models are still there, for every frame.
  t.commands().invoke("tracking.start");
  t.commands().invoke("playback.pause");
  for (const std::int64_t at : {std::int64_t{2}, on_at + 5}) {
    t.commands().invoke("playback.seek", {{"position", at}});
    REQUIRE(wait_for([&] {
      auto s = t.latest_sample();
      return s && s->info.source_position == at;
    }, 5.0));
    CHECK(t.models().get("oi/eye/model"));
  }
  t.commands().invoke("tracking.stop");
  remove_folder(data);
}

TEST_CASE("a recording's set times are made from its cameras' times and the zero in its sidecar, and playing it, after a seek too, gives them again (D544)",
          "[realtime]") {
  const fs::path data = temp_folder("pb-settime");
  const std::string folder = record_session(data);
  const std::string name = session_name(folder);
  const Json side = read_json(fs::path(folder) / (name + "_samples.json"));
  // The sidecar keeps each camera's raw time at set time 0, and the time of day there.
  const auto& cameras = side["source"]["cameras"];
  REQUIRE(cameras.size() == 2);
  for (const auto& c : cameras) CHECK(c["hw_timestamp_zero"].is_number());
  CHECK(side["time_zero"].is_string());
  CHECK(side.contains("host_time_zero"));

  const Table orig = read_tsv(fs::path(folder) / (name + "_samples.tsv"));
  const Table frames = read_tsv(fs::path(folder) / (name + "_frames.tsv"));
  const int fn = orig.column("frame_number"), tm = orig.column("time");
  REQUIRE(fn >= 0);
  REQUIRE(tm >= 0);
  CHECK(orig.column("hw_timestamp") < 0);  // the cameras' own times are per frame, in the frames file
  CHECK(orig.column("host_time") < 0);
  // The cameras' recorded times, by frame set: a set's frames are the rows whose `set` is its number (a row's place is not its set).
  std::array<std::map<std::uint64_t, double>, 2> raw;
  std::vector<std::uint64_t> set_of;  // camera 0's rows: the set of each position
  for (const auto& r : frames.rows) {
    const auto camera = static_cast<std::size_t>(std::stoi(r[0]));
    const auto set = std::stoull(r[static_cast<std::size_t>(frames.column("set"))]);
    raw[camera][set] = std::stod(r[static_cast<std::size_t>(frames.column("hw_timestamp"))]);
    if (camera == 0) set_of.push_back(set);
  }
  REQUIRE(raw[0].size() == raw[1].size());
  // A row's time is the mean of its set's cameras' times less their zeros.
  std::map<std::size_t, double> time_of;  // by position
  std::map<std::uint64_t, std::size_t> position_of;
  for (std::size_t p = 0; p < set_of.size(); ++p) position_of[set_of[p]] = p;
  for (const auto& r : orig.rows) {
    const auto set = static_cast<std::uint64_t>(std::stoull(r[static_cast<std::size_t>(fn)]));
    REQUIRE(raw[0].count(set) == 1);
    REQUIRE(raw[1].count(set) == 1);
    const double expected = ((raw[0].at(set) - cameras[0]["hw_timestamp_zero"].get<double>()) + (raw[1].at(set) - cameras[1]["hw_timestamp_zero"].get<double>())) / 2;
    CHECK(std::stod(r[static_cast<std::size_t>(tm)]) == Catch::Approx(expected).margin(2e-6));
    time_of[position_of.at(set)] = std::stod(r[static_cast<std::size_t>(tm)]);
  }
  REQUIRE(time_of.size() > 60);

  // Played again, and after a seek: the same set times (the zero is the recording's, not the first set played).
  Tracker t;
  t.commands().invoke("playback.open", {{"path", folder}, {"loop", false}});
  t.commands().invoke("tracking.start");
  t.commands().invoke("playback.pause");
  int checked = 0;
  for (const std::size_t want : {std::size_t{30}, set_of.size() - 5, std::size_t{3}}) {
    auto at = time_of.lower_bound(want);  // this position or the next one that has a row
    REQUIRE(at != time_of.end());
    t.commands().invoke("playback.seek", {{"position", static_cast<std::int64_t>(at->first)}});
    REQUIRE(wait_for([&] {
      auto s = t.latest_sample();
      return s && s->info.source_position == static_cast<std::int64_t>(at->first);
    }, 5.0));
    CHECK(t.latest_sample()->info.time == Catch::Approx(at->second).margin(2e-6));
    ++checked;
  }
  CHECK(checked == 3);
  t.commands().invoke("tracking.stop");
  remove_folder(data);
}

TEST_CASE("a recording in which the recorder dropped a set still joins frames, samples and events by their set, and replays right (D544)",
          "[realtime]") {
  const fs::path data = temp_folder("pb-dropped");
  const std::string folder = record_session(data);
  const std::string name = session_name(folder);
  const fs::path dir = folder;
  const auto original = read_recorded_session(folder);
  std::int64_t on_at = -1;
  for (const auto& e : original.events) {
    if (e.event.message == "stimulus on") on_at = e.position;
  }
  const Table orig_samples = read_tsv(dir / (name + "_samples.tsv"));
  const Table orig_frames = read_tsv(dir / (name + "_frames.tsv"));
  REQUIRE(on_at > 5);
  const std::size_t sets = [&] {
    std::size_t n = 0;
    for (const auto& r : orig_frames.rows) n += r[0] == "0" ? 1 : 0;
    return n;
  }();
  // What a set the recorder dropped leaves: the numbers went on counting, and no rows of it. Set number k is gone, so every set after it
  // is one number higher in the frames' `set`, the samples' and events' `frame_number` and the log's `frame` (its position is the same).
  const std::uint64_t gone = 40;
  REQUIRE(sets > gone + 20);
  auto bump = [&](std::uint64_t number) { return number >= gone ? number + 1 : number; };
  auto rewrite = [&](const fs::path& file, const std::function<std::string(const std::string&)>& line) {
    std::ifstream in(file);
    std::vector<std::string> lines;
    for (std::string l; std::getline(in, l);) lines.push_back(line(l));
    in.close();
    std::ofstream out(file, std::ios::trunc);
    for (const auto& l : lines) out << l << '\n';
  };
  rewrite(dir / (name + "_frames.tsv"), [&](const std::string& l) {
    auto cells = split(l);
    if (cells.size() < 13 || cells[12] == "set") return l;
    cells[12] = std::to_string(bump(std::stoull(cells[12])));
    std::string out;
    for (std::size_t i = 0; i < cells.size(); ++i) out += (i ? "\t" : "") + cells[i];
    return out;
  });
  rewrite(dir / (name + "_samples.tsv"), [&](const std::string& l) {
    if (l.rfind("frame_number", 0) == 0) return l;
    const auto tab = l.find('\t');
    return std::to_string(bump(std::stoull(l.substr(0, tab)))) + l.substr(tab);
  });
  rewrite(dir / (name + "_log.jsonl"), [&](const std::string& l) {
    Json j = Json::parse(l);
    if (j.contains("frame")) j["frame"] = bump(j["frame"].get<std::uint64_t>());
    return j.dump();
  });

  // A recorded event is placed at its set's position, through the frames' `set`: the same place as before, not one on.
  const auto session = read_recorded_session(folder);
  std::int64_t now_at = -1;
  for (const auto& e : session.events) {
    if (e.event.message == "stimulus on") now_at = e.position;
  }
  CHECK(now_at == on_at);

  // Played, and after a seek past the gap: each position's sample is its set's row, found by the number.
  const Table samples = read_tsv(dir / (name + "_samples.tsv"));
  const Table frames = read_tsv(dir / (name + "_frames.tsv"));
  std::vector<std::uint64_t> set_of;  // camera 0's rows: the set of each position
  for (const auto& r : frames.rows) {
    if (r[0] == "0") set_of.push_back(std::stoull(r[static_cast<std::size_t>(frames.column("set"))]));
  }
  REQUIRE(set_of.size() == sets);
  CHECK(set_of[gone - 1] == gone - 1);
  CHECK(set_of[gone] == gone + 1);  // no row of set 40
  std::map<std::uint64_t, double> time_of;
  for (const auto& r : samples.rows) time_of[std::stoull(r[static_cast<std::size_t>(samples.column("frame_number"))])] = std::stod(r[static_cast<std::size_t>(samples.column("time"))]);
  Tracker t;
  t.commands().invoke("playback.open", {{"path", folder}, {"loop", false}});
  t.commands().invoke("tracking.start");
  t.commands().invoke("playback.pause");
  int checked = 0;
  for (const std::size_t want : {static_cast<std::size_t>(gone - 3), static_cast<std::size_t>(gone + 5), sets - 4}) {
    std::size_t p = want;
    while (p < sets && !time_of.count(set_of[p])) ++p;  // a position whose set has a row (the live path skipped some)
    REQUIRE(p < sets);
    t.commands().invoke("playback.seek", {{"position", static_cast<std::int64_t>(p)}});
    REQUIRE(wait_for([&] {
      auto s = t.latest_sample();
      return s && s->info.source_position == static_cast<std::int64_t>(p);
    }, 5.0));
    CHECK(t.latest_sample()->info.time == Catch::Approx(time_of.at(set_of[p])).margin(2e-6));
    ++checked;
  }
  CHECK(checked == 3);
  t.commands().invoke("tracking.stop");
  remove_folder(data);
}

TEST_CASE("the traces follow the file: each row its time in it, a pause adds none, a seek moves it", "[realtime]") {
  const fs::path data = temp_folder("pb-traces");
  const std::string folder = record_session(data);
  Tracker t;
  t.commands().invoke("playback.open", {{"path", folder}, {"loop", false}});
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.trace_since(-1e300, 100000).time.size() > 30; }, 5.0 * time_scale()));
  t.commands().invoke("playback.pause");
  std::this_thread::sleep_for(std::chrono::milliseconds(100));  // the frame in flight lands
  const Traces before = t.trace_since(-1e300, 100000);
  REQUIRE(before.file_t.size() == before.time.size());
  for (double f : before.file_t) REQUIRE(std::isfinite(f));  // live cameras' rows have none
  // A file's time is its camera's: a row's frame time is its time in the file.
  REQUIRE(before.time.size() == before.file_t.size());
  for (std::size_t i = 0; i < before.time.size(); ++i) CHECK(before.time[i] == before.file_t[i]);
  REQUIRE(before.position.size() == before.time.size());
  for (std::size_t i = 1; i < before.file_t.size(); ++i) {
    CHECK(before.file_t[i] > before.file_t[i - 1]);
    CHECK(before.position[i] > before.position[i - 1]);  // each row's frame: where the Monitor breaks its lines
  }
  // Paused, the frame shown is processed again and again: its row takes the numbers, no rows are
  // added, and nothing before it is lost (UI-SPEC 6.1: the Monitor holds still).
  std::this_thread::sleep_for(std::chrono::milliseconds(400));
  const Traces paused = t.trace_since(-1e300, 100000);
  CHECK(paused.time.size() == before.time.size());
  CHECK(paused.file_t.back() == before.file_t.back());
  // A seek back: the newest row is that frame's, earlier in the file.
  t.commands().invoke("playback.seek", {{"position", 2}});
  REQUIRE(wait_for([&] {
    const auto s = t.latest_sample();
    return s && s->info.source_position == 2;
  }, 5.0 * time_scale()));
  REQUIRE(wait_for([&] { return t.trace_since(-1e300, 100000).file_t.back() < before.file_t.back(); }, 2.0));
  // What played before the seek stays (the engine keeps 40 s of the file either side of the frame
  // shown, whenever processed): ahead of the frame shown now, in the file's order, a row a frame.
  const Traces around = t.trace_of_file(0.0, kTraceFileSpanSeconds, 100000);
  REQUIRE(std::isfinite(around.file_now));
  REQUIRE_FALSE(around.file_t.empty());
  CHECK(around.file_t.front() >= around.file_now - 1e-9);
  CHECK(around.file_t.back() >= before.file_t.back() - 1e-9);
  for (std::size_t i = 1; i < around.file_t.size(); ++i) CHECK(around.file_t[i] > around.file_t[i - 1]);
  // The window before it: up to the frame shown.
  const Traces window = t.trace_of_file(5.0, 0.0, 100000);
  REQUIRE_FALSE(window.file_t.empty());
  CHECK(window.file_t.back() == window.file_now);
  t.commands().invoke("tracking.stop");
  remove_folder(data);
}

TEST_CASE("a file's traces around the frame shown: in the file's order, the newest of each frame") {
  // Rows as they arrived: played 0.0 to 0.3, scrolled back to 0.1 and played on (0.1, 0.2 again),
  // then a frame 50 s away the window leaves out. The newest row is the frame shown (0.2).
  const std::vector<double> f = {0.0, 0.1, 0.2, 0.3, 50.0, 0.1, 0.2};
  double now = 0;
  const auto rows = file_window_rows([&](std::size_t i) { return f[i]; }, f.size(), 1.0, 1.0, now);
  CHECK(now == 0.2);
  CHECK(rows == std::vector<std::size_t>{0, 5, 6, 3});  // 0.1 and 0.2 played again: the newest
  const auto before = file_window_rows([&](std::size_t i) { return f[i]; }, f.size(), 0.15, 0.0, now);
  CHECK(before == std::vector<std::size_t>{5, 6});
  const std::vector<double> live = {NAN, NAN};
  CHECK(file_window_rows([&](std::size_t i) { return live[i]; }, live.size(), 1.0, 1.0, now).empty());
  CHECK(std::isnan(now));
}

TEST_CASE("two cameras played from files stay in step through seeks, pauses and starts", "[realtime]") {
  // Many seeks (scrolling), playing then paused; paused and played in turn; stopped and started
  // again: every frame set holds the same position of the file from each camera (the PI,
  // 2026-11-17: "the images of the two eyes are out of sync"). Each split a pair when it came
  // between the two cameras' reads of a frame (SPEC 16.4).
  auto scroll = [](Tracker& t, std::int64_t last) {
    int sets = 0, apart = 0;
    auto look = [&] {
      for (int w = 0; w < 6; ++w) {
        std::this_thread::sleep_for(std::chrono::milliseconds(3));
        const auto frames = t.latest_frames();
        if (frames.size() < 2 || !frames[0] || !frames[1]) continue;
        ++sets;
        if (frames[0]->info().source_position != frames[1]->info().source_position) ++apart;
      }
    };
    // Looking once frame sets come: a video's first read after a seek can take a second or two
    // (the system's decoder, on a busy computer).
    auto start = [&] {
      t.commands().invoke("tracking.start");
      REQUIRE(wait_for([&] {
        const auto frames = t.latest_frames();
        return frames.size() >= 2 && frames[0] && frames[1];
      }, 10.0 * time_scale()));
    };
    start();
    std::mt19937 rng(3);
    std::uniform_int_distribution<std::int64_t> anywhere(0, last);
    for (int k = 0; k < 60; ++k) {
      if (k == 30) t.commands().invoke("playback.pause");
      t.commands().invoke("playback.seek", {{"position", anywhere(rng)}});
      look();
    }
    for (int k = 0; k < 20; ++k) {
      t.commands().invoke(k % 2 == 0 ? "playback.play" : "playback.pause");
      look();
    }
    t.commands().invoke("playback.play");
    for (int k = 0; k < 3; ++k) {
      t.commands().invoke("tracking.stop");
      start();
      look();
    }
    t.commands().invoke("tracking.stop");
    CHECK(sets > 400);
    CHECK(apart == 0);
  };
  SECTION("two videos") {
    const auto files = find_sample_videos();
    if (!video_files_supported() || files.size() < 2) SKIP("needs OpenCV and the sample videos");
    Tracker t;
    t.commands().invoke("playback.videos", {{"files", files}, {"loop", true}});
    scroll(t, 300);
  }
  SECTION("a recording of two cameras") {
    const fs::path data = temp_folder("pb-step");
    const std::string folder = record_session(data);
    {
      Tracker t;
      t.commands().invoke("playback.open", {{"path", folder}, {"loop", true}});
      REQUIRE(t.source()->cameras().size() == 2);
      scroll(t, t.source()->frame_count() - 1);
    }
    remove_folder(data);
  }
}

TEST_CASE("a file's cameras take a seek, a pause and a start at the same frame, whichever reads first") {
  // Each camera is read on its own thread; what its n-th frame shows is decided by n alone.
  PlayTogether play(2, 100.0);
  CHECK(play.next(0).number == 0);
  CHECK(play.next(1).number == 0);
  // A pause between the two cameras' reads of frame 1: frame 1 plays for both, frame 2 holds for
  // both (decided by each camera as it read, camera 0 read on and camera 1 held, a step apart).
  CHECK_FALSE(play.next(0).hold);
  play.set_paused(true);
  CHECK(play.paused());
  CHECK_FALSE(play.next(1).hold);
  CHECK(play.next(0).hold);
  CHECK(play.next(1).hold);
  // A seek, camera 1 a frame behind: camera 1's frame 3 doesn't take it, both cameras' frame 4 does.
  const auto three = play.next(0);
  play.seek(40);
  CHECK_FALSE(three.seek);
  CHECK_FALSE(play.next(1).seek);
  CHECK(play.next(1).seek == 40);
  const auto four = play.next(0);
  CHECK(four.number == 4);
  CHECK(four.seek == 40);
  CHECK(four.hold);
  // Playing again, asked while camera 0 is a frame ahead: camera 1's frame 5 still holds.
  CHECK(play.next(0).hold);
  play.set_paused(false);
  CHECK(play.next(1).hold);
  CHECK_FALSE(play.next(0).hold);
  // Stopped with camera 0 a frame ahead: they start again together, from where the source says.
  play.restart(41, true);
  for (int c : {1, 0}) {
    const auto first = play.next(c);
    CHECK(first.number == 0);
    CHECK(first.seek == 41);
    CHECK_FALSE(first.hold);
  }
  // A seek asked for while stopped, taken by neither: it wins over where the source would go on.
  play.seek(7);
  play.restart(2, true);
  CHECK(play.next(0).seek == 7);
  CHECK(play.next(1).seek == 7);
}

TEST_CASE("a file's cameras: the n-th frame due at the same time for all, a camera behind catching up") {
  // Camera 0 asks first and sets the times, a frame apart at the file's rate; camera 1, held up
  // (here, asking later), gets the same ones, already past: it catches up rather than starting its
  // clock afresh a step behind, which past 64 frames left no frame set made again.
  PlayTogether play(2, 100.0);
  play.restart(0, true);
  std::vector<double> due;
  for (int n = 0; n < 5; ++n) {
    due.push_back(play.due(0));
    (void)play.next(0);
  }
  for (int n = 1; n < 5; ++n) CHECK(due[n] - due[n - 1] == Catch::Approx(0.01));
  for (int n = 0; n < 5; ++n) {
    CHECK(play.due(1) == due[static_cast<std::size_t>(n)]);
    (void)play.next(1);
  }
  // Paused from frame 5: the gap after a held frame is a 30th of a second, for both cameras.
  play.set_paused(true);
  for (int c : {0, 1}) {
    for (int n = 5; n < 7; ++n) {
      (void)play.due(c);
      CHECK(play.next(c).hold);
    }
  }
  CHECK(play.due(1) - play.due(0) == 0.0);
  const double after_held = play.due(0);
  (void)play.next(0);
  CHECK(play.due(0) - after_held == Catch::Approx(1.0 / 30.0));
}

TEST_CASE("videos replace the cameras: one per camera, and the profile stays") {
  Tracker t;
  REQUIRE(t.source()->cameras().size() == 2);
  // One video for two cameras: refused, naming them.
  try {
    t.open_videos({"one.avi"});
    FAIL("one video for two cameras was accepted");
  } catch (const CommandError& e) {
    const std::string why = e.what();
    CHECK(why.find("2 cameras") != std::string::npos);
    CHECK(why.find("camera 0 sees the left eye") != std::string::npos);
    CHECK(why.find("choose 2 videos") != std::string::npos);
  }
  CHECK(t.playback().is_null());
  const auto files = find_sample_videos();
  if (!video_files_supported() || files.size() < 2) SKIP("needs OpenCV and the sample videos");
  t.settings().set("rig.camera1.sees", "nothing");  // the profile's choice, kept by the videos
  const auto unsaved_before = t.unsaved_changes();
  t.commands().invoke("playback.videos", {{"files", files}, {"loop", false}});
  CHECK(t.playback()["kind"] == "oi.cameras.video");
  CHECK(t.source()->id() == "oi.cameras.video");
  CHECK(t.settings().to_json()["rig.camera1.sees"] == "nothing");
  CHECK(t.unsaved_changes() == unsaved_before);  // the profile's source is still the cameras
  // Videos have no profile of their own: the current one runs, and a change to its rig made while they play is the profile's.
  t.settings().set("rig.camera0.focal_px", 777.0);
  CHECK(t.commands().invoke("profile.export").at("profile").at("settings").at("rig.camera0.focal_px") == 777.0);
  const auto unsaved = t.unsaved_changes();
  CHECK(std::find(unsaved.begin(), unsaved.end(), "rig.camera0.focal_px") != unsaved.end());
  t.close_playback();
  CHECK(t.source()->id() == "oi.cameras.synthetic");
  CHECK(t.settings().to_json()["rig.camera1.sees"] == "nothing");
  CHECK(t.settings().to_json()["rig.camera0.focal_px"] == 777.0);  // kept when they close
}

TEST_CASE("a recording with no steps of its own plays under the current profile, and what is changed in the rig is the profile's") {
  // A conversion of other software's files has no pipeline in its calibration record: it has no profile, so the current one runs and keeps
  // the changes made to its rig while the file plays (the PI, 2026-12-03). What the file sets itself (its sidecar's rig keys) stays the file's.
  const fs::path data = temp_folder("pb-noprofile");
  std::string folder;
  {
    Tracker t;
    t.settings().set("source.cameras.synthetic.frame_rate", 250.0);
    t.settings().set("recording.folder", data.string());
    t.commands().invoke("tracking.start");
    folder = t.commands().invoke("recording.start", {{"name", "r"}}).at("folder").get<std::string>();
    REQUIRE(wait_for([&] { return t.stats().recorder.framesets_written > 40; }, 5.0));
    t.commands().invoke("tracking.stop");
  }
  // No steps of its own: the record without its pipeline, the sidecar naming the record as it is now.
  {
    const fs::path record_file = fs::path(folder) / "r_calibration.json";
    const fs::path sidecar_file = fs::path(folder) / "r_samples.json";
    nlohmann::json record, sidecar;
    {
      std::ifstream in(record_file);
      record = nlohmann::json::parse(in);
    }
    {
      std::ifstream in(sidecar_file);
      sidecar = nlohmann::json::parse(in);
    }
    record["pipeline"] = nlohmann::json::object();
    // And its sidecar says only what the files themselves say (as a conversion's does): how many cameras, what each sees, and that the frames
    // are as they are; not the lens, the rig's positions or anything a calibration sets.
    sidecar["settings"] = {{"rig.cameras", 2},          {"rig.camera0.sees", "left eye"}, {"rig.camera1.sees", "right eye"},
                           {"rig.camera0.rotation", "0"}, {"rig.camera1.rotation", "0"},    {"rig.camera0.mirror", false},
                           {"rig.camera1.mirror", false}};
    const std::string text = record.dump(1) + "\n";
    {
      std::ofstream out(record_file, std::ios::binary);
      out << text;
    }
    sidecar["calibration_record"]["sha256"] = sha256_hex(text.data(), text.size());
    std::ofstream out(sidecar_file);
    out << sidecar.dump(1) << "\n";
  }
  Tracker t;
  REQUIRE(t.settings().set("profiles.folder", (data / "profiles").string()).empty());
  t.settings().set("recording.folder", data.string());
  t.settings().set("rig.camera0.focal_px", 500.0);   // the profile's lens, which the file doesn't give
  t.settings().set("rig.camera1.sees", "nothing");   // what the file does give: its cameras
  t.settings().set("eyes.left.x", std::int64_t{10});  // and the eye regions it clears
  const auto unsaved_before = t.unsaved_changes();
  t.commands().invoke("playback.open", {{"path", folder}});
  CHECK(t.playback()["kind"] == "oi.cameras.recording");
  const auto live = t.settings().to_json();
  CHECK(live["rig.camera0.focal_px"] == 500.0);         // the profile's, there to calibrate
  CHECK(live["rig.camera1.sees"] != "nothing");         // the file's cameras
  CHECK(live["eyes.left.x"] == 0);                       // the file's eye regions
  CHECK(t.unsaved_changes() == unsaved_before);         // opening it changes nothing of the profile

  // Calibrated while it plays, by the iris or by hand: the profile's, and shown as unsaved.
  t.settings().set("rig.camera0.focal_px", 777.0);
  const auto unsaved = t.unsaved_changes();
  CHECK(std::find(unsaved.begin(), unsaved.end(), "rig.camera0.focal_px") != unsaved.end());
  const std::string file = t.save_profile("lab");
  {
    std::ifstream in(file);
    const auto saved = nlohmann::json::parse(in);
    CHECK(saved["settings"]["rig.camera0.focal_px"] == 777.0);
    CHECK(saved["settings"]["rig.camera1.sees"] == "nothing");  // the file's cameras are not the profile's
    CHECK(saved["settings"]["eyes.left.x"] == 10);               // nor its eye regions
  }
  // Closing keeps what was changed, and gives the rest back.
  t.close_playback();
  const auto back = t.settings().to_json();
  CHECK(back["rig.camera0.focal_px"] == 777.0);
  CHECK(back["rig.camera1.sees"] == "nothing");
  CHECK(back["eyes.left.x"] == 10);
  remove_folder(data);
}

TEST_CASE("playback and reprocessing are local only") {
  Tracker t;
  const Caller remote{ChangeOrigin::Remote, 3};
  for (const char* name : {"playback.videos", "playback.open", "playback.close", "playback.seek", "processing.run"}) {
    INFO(name);
    try {
      t.commands().invoke(name, {{"path", "/nowhere"}, {"files", Json::array({"a.avi"})}}, remote);
      FAIL("a remote caller ran it");
    } catch (const CommandError& e) {
      CHECK(std::string(e.what()).find("runs only on the engine's computer") != std::string::npos);
    }
  }
  bool listed = false;
  for (const auto& c : t.commands().list()) listed = listed || (c.local_only && c.name == "processing.run");
  CHECK(listed);
  // Not playback: still remote.
  CHECK_NOTHROW(t.commands().invoke("status", Json::object(), remote));
}

namespace {
// A source that gives an output of its own besides its images (PLUGINS-SPEC 9.1), as a headset
// gives the head's pose: the head's yaw is a hundredth of a degree per frame number.
class HeadGivingSource : public FrameSource {
 public:
  [[nodiscard]] std::vector<CameraInfo> cameras() const override {
    return {{"camera A", FrameRole::Eye, 64, 48, 200.0}, {"camera B", FrameRole::Eye, 64, 48, 200.0}};
  }
  [[nodiscard]] std::array<EyeRegion, kEyeCount> eye_mapping() const override {
    EyeRegion left{0, Rect{0, 0, 64, 48}, {}};
    EyeRegion right{1, Rect{0, 0, 64, 48}, {}};
    right.eye = Eye::Right;
    return {left, right};
  }
  void declare(Declarations& d) override { head_ = d.provide<out::HeadTrackerPose>("What the hardware says."); }
  void write(const FrameSet& set, SampleBlock& sample) override {
    if (set.camera_count <= 0 || !set.frames[0]) return;
    auto& o = sample.write(head_, 0, Status::Good);
    o.euler = {.z = 0.01 * static_cast<double>(set.frames[0]->info().frame_number), .y = 0, .x = 0};
    o.quaternion = {1, 0, 0, 0};
  }
  void start(Pacing p) override {
    pacing_ = p;
    stopped_ = false;
    next_ = {0, 0};
    t0_ = now();
  }
  void stop() override { stopped_ = true; }
  bool grab(int camera, Frame& frame) override {
    if (stopped_) return false;
    auto& n = next_[static_cast<std::size_t>(camera)];
    if (pacing_ == Pacing::RealTime) sleep_until(t0_ + static_cast<double>(n) * 0.005);
    frame.resize(64, 48);
    std::fill(frame.mutable_data(), frame.mutable_data() + 64 * 48, std::uint8_t{128});
    auto& info = frame.mutable_info();
    info.camera = camera;
    info.frame_number = n;
    info.hw_timestamp = static_cast<double>(n) * 0.005;
    info.host_timestamp = now();
    info.roi = Rect{0, 0, 64, 48};
    ++n;
    return !stopped_;
  }

 private:
  Out<out::HeadTrackerPose> head_;
  std::atomic<bool> stopped_{false};
  std::array<std::uint64_t, 2> next_{0, 0};
  double t0_ = 0;
};
}  // namespace

TEST_CASE("a source's own outputs: the step \"source\", read by a step, recorded, and given back by the recording", "[realtime]") {
  const fs::path data = temp_folder("pb-source-outputs");
  std::string folder;
  {
    Tracker t;
    t.settings().set("recording.folder", data.string());
    // Every source is a step: it gives the cameras' model (PLUGINS-SPEC 8.14), and this one more.
    CHECK(t.commands().invoke("pipeline.list")["order"][0] == "source");
    t.use_source(test_source("head_giving", std::make_unique<HeadGivingSource>()));
    t.commands().invoke("pipeline.set", {{"frameset", {"oi.head.sensor"}}});
    t.set_analysis(Json::array({"events.blinks.status"}));  // no gaze calibration: no saccades (PLUGINS-SPEC 7)
    INFO(Json(t.plugin_problems()).dump());
    REQUIRE(t.plugin_problems().empty());
    const Json listing = t.commands().invoke("pipeline.list");
    REQUIRE(listing["order"][0] == "source");
    CHECK(listing["steps"]["source"]["list"] == "source");
    CHECK(listing["steps"]["oi.head.sensor"]["inputs"]["oi/head/tracker_pose"]["from"] == "source");
    bool described = false;
    const Json contract = t.commands().invoke("source.describe");
    for (const auto& o : contract["outputs"]) described = described || o["id"] == "oi/head/tracker_pose";
    CHECK(described);
    t.commands().invoke("tracking.start");
    folder = t.commands().invoke("recording.start", {{"name", "given"}}).at("folder").get<std::string>();
    REQUIRE(wait_for([&] { return t.stats().recorder.framesets_written > 100; }, 10.0));
    const auto s = t.latest_sample();
    REQUIRE(s);
    const auto head = s->read<out::HeadTrackerPose>();
    REQUIRE(head.good());
    CHECK(head->euler.z == 0.01 * static_cast<double>(s->info.frame_number));
    t.commands().invoke("tracking.stop");
  }
  const std::string name = session_name(folder);
  const Json side = read_json(fs::path(folder) / (name + "_samples.json"));
  std::vector<std::string> given;
  for (const auto& c : side["columns"]) {
    if (c.value("step", "") == "source") given.push_back(c["name"].get<std::string>());
  }
  REQUIRE_FALSE(given.empty());

  // Reprocessed: the recording gives the head back under the same step, frame by frame.
  Tracker t;
  t.settings().set("recording.folder", data.string());
  t.commands().invoke("playback.open", {{"path", folder}});
  t.commands().invoke("pipeline.set", {{"frameset", {"oi.head.sensor"}}});
  t.set_analysis(Json::array({"events.blinks.status"}));  // no gaze calibration: no saccades (PLUGINS-SPEC 7)
  INFO(Json(t.plugin_problems()).dump());
  REQUIRE(t.plugin_problems().empty());
  REQUIRE(t.commands().invoke("pipeline.list")["steps"]["oi.head.sensor"]["inputs"]["oi/head/tracker_pose"]["from"] == "source");
  const std::string out = t.commands().invoke("processing.run", Json::object()).at("folder").get<std::string>();
  REQUIRE(t.wait_until_finished(30.0 * time_scale()));
  t.commands().invoke("tracking.stop");
  const Table orig = read_tsv(fs::path(folder) / (name + "_samples.tsv"));
  const Table again = read_tsv(fs::path(out) / "reprocessed_samples.tsv");
  const int fn = orig.column("frame_number");
  std::map<std::string, std::size_t> by_frame;
  for (std::size_t i = 0; i < again.rows.size(); ++i) by_frame[again.rows[i][static_cast<std::size_t>(again.column("frame_number"))]] = i;
  int compared = 0;
  for (const auto& row : orig.rows) {
    const auto it = by_frame.find(row[static_cast<std::size_t>(fn)]);
    REQUIRE(it != by_frame.end());
    for (const auto& c : given) {
      INFO(c << " at frame " << row[static_cast<std::size_t>(fn)]);
      REQUIRE(again.column(c) >= 0);
      REQUIRE(again.rows[it->second][static_cast<std::size_t>(again.column(c))] == row[static_cast<std::size_t>(orig.column(c))]);
    }
    ++compared;
  }
  CHECK(compared == static_cast<int>(orig.rows.size()));  // every row (the live path may skip a frame)
  CHECK(compared > 50);

  // Played (not reprocessed), paused and moved: each position gives that frame's head, found by
  // the recorded frame number (in playback the frames are numbered afresh). Positions whose frame
  // has a row: one the live path skipped while recording has none, and gives not measured (SPEC 16.2).
  const Table frames = read_tsv(fs::path(folder) / (name + "_frames.tsv"));
  std::vector<std::string> numbers;  // camera 0's own recorded frame numbers, by position
  std::vector<std::string> set_numbers;  // and each position's frame set (the samples' frame_number): found through `set`, not the place
  for (const auto& r : frames.rows) {
    if (r[0] != "0") continue;
    numbers.push_back(r[static_cast<std::size_t>(frames.column("frame_number"))]);
    set_numbers.push_back(r[static_cast<std::size_t>(frames.column("set"))]);
  }
  REQUIRE(numbers.size() > 60);
  std::set<std::string> with_row;
  for (const auto& row : orig.rows) with_row.insert(row[static_cast<std::size_t>(fn)]);
  auto with_a_row = [&](std::int64_t p) {  // this position or the next one whose frame has a row
    while (static_cast<std::size_t>(p) < numbers.size() && !with_row.count(set_numbers[static_cast<std::size_t>(p)])) ++p;  // a row's frame_number is its set
    REQUIRE(static_cast<std::size_t>(p) < numbers.size());
    return p;
  };
  t.commands().invoke("tracking.start");
  t.commands().invoke("playback.pause");
  for (const std::int64_t position : {with_a_row(57), with_a_row(12), with_a_row(40)}) {
    t.commands().invoke("playback.seek", {{"position", position}});
    REQUIRE(wait_for([&] {
      const auto s = t.latest_sample();
      return s && s->info.source_position == position;
    }, 5.0));
    const auto s = t.latest_sample();
    const auto head = s->read<out::HeadTrackerPose>();
    INFO("position " << position);
    REQUIRE(head.good());
    CHECK(std::abs(head->euler.z - 0.01 * std::stod(numbers[static_cast<std::size_t>(position)])) < 1e-4);  // 4 decimals in the file
  }
  t.commands().invoke("tracking.stop");
  remove_folder(data);
}

namespace {
// The source above, with the live path held on one frame set on request: as a live path slowed
// by a busy computer is still on a frame set when recording starts.
class HoldingSource : public HeadGivingSource {
 public:
  void write(const FrameSet& set, SampleBlock& sample) override {
    if (hold_.load()) {
      held_frame_.store(set.frames[0] ? set.frames[0]->info().frame_number : 0);
      holding_.store(true);
      const double give_up = now() + 10.0;  // never hangs the test
      while (hold_.load() && now() < give_up) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    HeadGivingSource::write(set, sample);
  }
  std::atomic<bool> hold_{false};
  std::atomic<bool> holding_{false};
  std::atomic<std::uint64_t> held_frame_{0};
};
}  // namespace

TEST_CASE("a recording's rows are its own frame sets: one still being processed when recording starts isn't in it", "[realtime]") {
  const fs::path data = temp_folder("pb-in-flight");
  Tracker t;
  t.settings().set("recording.folder", data.string());
  auto owned = test_source("holding", std::make_unique<HoldingSource>());
  HoldingSource& source = *owned;
  t.use_source(std::move(owned));
  REQUIRE(t.plugin_problems().empty());
  t.commands().invoke("tracking.start");
  // The live path takes a frame set (not recorded: no recording yet) and is held on it.
  source.hold_ = true;
  REQUIRE(wait_for([&] { return source.holding_.load(); }, 5.0));
  const std::string folder = t.commands().invoke("recording.start", {{"name", "in_flight"}}).at("folder").get<std::string>();
  REQUIRE(wait_for([&] { return t.stats().recorder.framesets_written > 5; }, 5.0));
  source.hold_ = false;  // its sample comes now, after the recording started
  REQUIRE(wait_for([&] { return t.stats().recorder.samples_written > 50; }, 10.0));
  t.commands().invoke("tracking.stop");

  // Every row is a frame the recording has, so reprocessing makes it again (SPEC 16.5).
  const Table samples = read_tsv(fs::path(folder) / "in_flight_samples.tsv");
  const Table frames = read_tsv(fs::path(folder) / "in_flight_frames.tsv");
  std::set<std::string> recorded;  // camera 0's own frame numbers in it
  std::size_t sets = 0;
  for (const auto& r : frames.rows) {
    if (r[0] == "0") {
      recorded.insert(r[static_cast<std::size_t>(frames.column("frame_number"))]);
      ++sets;
    }
  }
  REQUIRE_FALSE(recorded.count(std::to_string(source.held_frame_.load())));  // its images aren't in it
  const int fn = samples.column("frame_number");
  REQUIRE(fn >= 0);
  REQUIRE(samples.rows.size() > 50);
  for (const auto& r : samples.rows) {
    INFO("the row of frame set " << r[static_cast<std::size_t>(fn)]);
    REQUIRE(std::stoull(r[static_cast<std::size_t>(fn)]) < sets);  // a frame set the recording has
  }
  remove_folder(data);
}

TEST_CASE("one target on a recording, playing or paused, held for every frame, then reprocessed from the playback bar",
          "[realtime]") {
  // SPEC 16.9: one target any time (no target shown: the next frame is the subject looking at the
  // center), then the whole file reprocessed with that calibration. The recording's own steps aside.
  const fs::path data = temp_folder("pb-one");
  const std::string folder = record_session(data);
  const auto session = read_recorded_session(folder);
  REQUIRE(session.frame_count > 10);

  Tracker t;
  t.settings().set("recording.folder", data.string());
  t.settings().set("calibration.gaze.eye_model.settle", 0.1);
  t.settings().set("calibration.gaze.eye_model.collect", 0.2);
  t.commands().invoke("playback.open", {{"path", folder}});
  t.commands().invoke("tracking.start");
  // One target while it plays: the next frame, no target shown.
  t.commands().invoke("calibration.start", {{"component", "oi.gaze.eye_model"}, {"procedure", "one_point"}});
  REQUIRE(wait_for([&] { return !t.calibration_status().value("active", true); }, 10.0));
  CHECK(t.calibration_status()["result"]["samples"] == 1);
  t.commands().invoke("playback.pause");
  // Paused on a frame, the recording's own model in effect: forgotten, as a person does.
  t.commands().invoke("playback.seek", {{"position", 5}});
  REQUIRE(wait_for([&] {
    auto s = t.latest_sample();
    return s && s->info.source_position == 5;
  }, 5.0));
  t.commands().invoke("models.reset", {{"id", "oi/eye/model"}});
  REQUIRE_FALSE(t.models().get("oi/eye/model"));
  // Paused: the frame on screen.
  t.commands().invoke("calibration.start", {{"component", "oi.gaze.eye_model"}, {"procedure", "one_point"}});
  REQUIRE(wait_for([&] { return !t.calibration_status().value("active", true); }, 10.0));
  INFO(t.calibration_status().dump());
  REQUIRE(t.calibration_status()["result"]["ok"] == true);
  CHECK(t.calibration_status()["result"]["samples"] == 1);
  const auto mine = t.models().get("oi/eye/model");
  REQUIRE(mine);
  const double fitted_at = mine->fitted_at;
  // Jumps don't bring the recording's models back over it: it holds for every frame.
  for (const std::int64_t at : {std::int64_t{20}, std::int64_t{2}}) {
    t.commands().invoke("playback.seek", {{"position", at}});
    REQUIRE(wait_for([&] {
      auto s = t.latest_sample();
      return s && s->info.source_position == at;
    }, 5.0));
    const auto now_in_effect = t.models().get("oi/eye/model");
    REQUIRE(now_in_effect);
    CHECK(now_in_effect->fitted_at == fitted_at);
  }
  // Reprocessed while it plays (the playback bar), every frame with this calibration.
  const std::string out = t.commands().invoke("processing.run", {{"name", "again"}}).at("folder").get<std::string>();
  REQUIRE(t.wait_until_finished(60.0 * time_scale()));
  t.commands().invoke("tracking.stop");
  const Json side = read_json(fs::path(out) / "again_samples.json");
  CHECK(side["derived_from"].contains("calibration"));
  const Table again = read_tsv(fs::path(out) / "again_samples.tsv");
  const int gaze = again.column("left_eye_angles_status");
  REQUIRE(gaze >= 0);
  REQUIRE(again.rows.size() > 20);
  CHECK(again.rows.front()[static_cast<std::size_t>(gaze)] == "good");  // from the first frame
  remove_folder(data);
}

TEST_CASE("N targets on a recording's fixations: each target typed in where the subject looked, fitted as the grid",
          "[realtime]") {
  // PLUGINS-SPEC 8.8.3: a recording of the subject looking at a grid's targets one after another,
  // with nothing in it saying which or when, and no calibration in effect. The grid as Start
  // calibration shows it by default (9 targets, 10° out horizontally, 4:3): the targets it suggests.
  const fs::path data = temp_folder("pb-fixations");
  const std::vector<Target> grid = calibration_targets(9, 10.0, aspect_ratio("4:3"));
  const std::vector<std::size_t> order = {0, 1, 3, 5, 7, 2, 4, 6, 8};
  std::string folder;
  {
    Tracker t;
    test::use_rig_of_source(t);  // the rig is the profile's: this test's source draws with its own
    t.settings().set("source.cameras.synthetic.frame_rate", 250.0);
    t.settings().set("recording.folder", data.string());
    const double distance = target_distance(*t.settings().snapshot());
    t.commands().invoke("tracking.start");
    t.source()->subject()->look_at({0, 0}, distance);
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    folder = t.commands().invoke("recording.start", {{"name", "grid"}}).at("folder").get<std::string>();
    for (const std::size_t k : order) {
      t.source()->subject()->look_at({grid[k].h, grid[k].v}, distance);
      std::this_thread::sleep_for(std::chrono::milliseconds(700));
    }
    t.commands().invoke("tracking.stop");
  }
  REQUIRE(read_recorded_session(folder).initial.models.empty());

  Tracker t;
  t.settings().set("recording.folder", data.string());
  t.commands().invoke("playback.open", {{"path", folder}});
  t.commands().invoke("tracking.start");
  t.commands().invoke("playback.pause");
  t.commands().invoke("playback.seek", {{"position", 0}});
  REQUIRE(wait_for([&] {
    auto s = t.latest_sample();
    return s && s->info.source_position == 0;
  }, 5.0));
  // The grid on a file: its frames from the one shown run through, and the fixations found in them.
  const Json started = t.commands().invoke("calibration.start", {{"component", "oi.gaze.eye_model"}, {"procedure", "grid"}});
  CHECK(started["fixations"] == true);
  REQUIRE(wait_for([&] { return t.calibration_status().value("phase", "") == "typing"; }, 60.0 * time_scale()));
  REQUIRE(t.wait_until_finished(10.0 * time_scale()));  // the window's run ends by itself
  t.commands().invoke("tracking.stop");                  // as the app does: what was found waits
  REQUIRE(t.calibration_status()["active"] == true);
  const Json f = t.commands().invoke("calibration.fixations");
  INFO(f.dump().substr(0, 2000));
  // No model in effect: found in the pupil, through an average eye.
  CHECK(f["gaze_from"] == "pupil");
  CHECK(f["window"][0] == 0);
  // Each target a cluster, in the order shown, the grid's target suggested for it.
  Json typed = Json::array();
  std::vector<std::size_t> found;
  for (const auto& c : f["clusters"]) {
    const bool take = c["keep"].get<bool>() && c["target"].is_array();
    typed.push_back(take ? c["target"] : Json());
    if (!take) continue;
    for (std::size_t k = 0; k < grid.size(); ++k) {
      if (c["target"][0] == grid[k].h && c["target"][1] == grid[k].v) found.push_back(k);
    }
  }
  CHECK(found == order);
  CHECK(f["scale"].get<double>() > 0.7);
  CHECK(f["scale"].get<double>() < 1.4);
  // A stale answer is refused, and nothing is lost.
  CHECK_THROWS_AS(t.commands().invoke("calibration.place", {{"placed", {{"targets", typed}, {"version", -1}}}}), CommandError);
  // Fitted as the grid is, tracking or not.
  t.commands().invoke("calibration.place", {{"placed", {{"targets", typed}, {"version", f["version"]}}}});
  const Json st = t.calibration_status();
  INFO(st.dump());
  CHECK(st["active"] == false);
  REQUIRE(st["result"]["ok"] == true);
  const auto eye = t.models().get("oi/eye/model");
  REQUIRE(eye);
  for (const char* e : {"left", "right"}) {
    INFO(e);
    WARN("on fixations, " << e << ": the model's error at the targets " << eye->quality["error_deg"][e].get<double>() << "°");
    CHECK(eye->quality["error_deg"][e].get<double>() < 0.3);  // the model's own (no correction unless chosen)
  }
  CHECK(eye->by.find("on fixations") != std::string::npos);
  // Its run: a grid's, its frames tagged by the targets typed in, and how they were found.
  const std::string run_id = st["result"]["run"].get<std::string>();
  const Json& file = t.models().run(run_id)->head;
  CHECK(file["procedure"] == "grid");
  CHECK(file["targets"].size() == 9);
  CHECK(file["fixations"]["gaze_from"] == "pupil");
  CHECK(file["fixations"]["clusters"].size() == f["clusters"].size());
  // Fitted again from its run, the same.
  const Json refit = t.refit_calibration(run_id, "", Json::object());
  CHECK(refit["ok"] == true);
  remove_folder(data);
}

namespace {

// A recording of the subject looking at each of `sequence` in turn for 700 ms (synthetic eyes at 250 Hz): a mark when each look begins and
// one when the last ends, and the frame sets they were made at (the set's number is what a targets file names).
struct Looks {
  std::string folder;
  std::vector<std::uint64_t> began;  // each look's, in order
  std::uint64_t ended = 0;
};

Looks record_looks(const fs::path& data, const std::vector<Target>& sequence) {
  Looks looks;
  {
    Tracker t;
    test::use_rig_of_source(t);  // the rig is the profile's: this test's source draws with its own
    test::hold_head_still(t.settings());  // the synthetic subject's head does not move between targets: the recording's rig says so
    t.settings().set("source.cameras.synthetic.frame_rate", 250.0);
    t.settings().set("recording.folder", data.string());
    const double distance = target_distance(*t.settings().snapshot());
    t.commands().invoke("tracking.start");
    t.source()->subject()->look_at({0, 0}, distance);
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    looks.folder = t.commands().invoke("recording.start", {{"name", "looks"}}).at("folder").get<std::string>();
    REQUIRE(wait_for([&] { return t.stats().recorder.framesets_written > 20; }, 5.0));  // a mark before the first set is not in the recording
    for (std::size_t k = 0; k < sequence.size(); ++k) {
      t.source()->subject()->look_at({sequence[k].h, sequence[k].v}, distance);
      t.commands().invoke("event.add", {{"message", "look " + std::to_string(k)}});
      std::this_thread::sleep_for(std::chrono::milliseconds(700));
    }
    t.commands().invoke("event.add", {{"message", "looks end"}});
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    t.commands().invoke("tracking.stop");
  }
  for (const auto& e : read_recorded_session(looks.folder).events) {
    if (e.event.message == "looks end") looks.ended = e.event.frame_number;
    if (e.event.message.rfind("look ", 0) == 0) looks.began.push_back(e.event.frame_number);
  }
  REQUIRE(looks.began.size() == sequence.size());
  REQUIRE(looks.ended > looks.began.back());
  return looks;
}

/// What a stimulus program would write for those looks: the target from the frame of its mark, none from the end's.
std::string looks_file(const Looks& looks, const std::vector<Target>& sequence) {
  std::string text = "frame_number\th\tv\n";
  char row[96];
  for (std::size_t k = 0; k < sequence.size(); ++k) {
    std::snprintf(row, sizeof row, "%llu\t%.6f\t%.6f\n", static_cast<unsigned long long>(looks.began[k]), sequence[k].h, sequence[k].v);
    text += row;
  }
  return text + std::to_string(looks.ended) + "\t\t\n";
}

fs::path write_file(const fs::path& folder, const std::string& name, const std::string& text) {
  const fs::path file = folder / name;
  std::ofstream(file, std::ios::binary) << text;
  return file;
}

// A tracker on the recording, tracking and paused as the app leaves a file it has opened; the settle and the collect as the looks allow.
void open_looks(Tracker& t, const fs::path& data, const std::string& folder) {
  t.settings().set("recording.folder", data.string());
  t.settings().set("calibration.gaze.eye_model.settle", 0.25);
  t.settings().set("calibration.gaze.eye_model.collect", 0.45);
  t.commands().invoke("playback.open", {{"path", folder}});
  t.commands().invoke("tracking.start");
  t.commands().invoke("playback.pause");
}

/// The run on the file with `targets_file`, run through and fitted: its result, as the app finds it when the file has played to its end.
Json calibrate_on_file(Tracker& t, const fs::path& targets) {
  const Json started = t.commands().invoke("calibration.start", {{"component", "oi.gaze.eye_model"}, {"procedure", "grid"}, {"targets_file", targets.string()}});
  CHECK(started["targets_file"]["name"] == targets.filename().string());
  // While it runs the status says where the file's targets are and which is in force, for the field to draw (not the grid's own, which the
  // run's count of targets would light by index): each place listed, the one in force one of them or none.
  REQUIRE(wait_for(
      [&] {
        const Json s = t.calibration_status();
        if (s.value("active", false)) {
          INFO(s.dump());
          REQUIRE(s.contains("places"));
          const int n = static_cast<int>(s["places"].size());
          CHECK(n >= 1);
          CHECK(s["place"].get<int>() >= -1);
          CHECK(s["place"].get<int>() < n);
          for (const auto& p : s["places"]) CHECK((p.is_array() && p.size() == 2 && p[0].is_number() && p[1].is_number()));
        }
        return !s.value("active", true);
      },
      60.0 * time_scale()));
  REQUIRE(t.wait_until_finished(10.0 * time_scale()));
  t.commands().invoke("tracking.stop");  // as the app does
  return t.calibration_status();
}

}  // namespace

TEST_CASE("N targets on a recording from a targets file: each collected where the file says the target was, fitted as the grid, as good as live",
          "[realtime]") {
  // PLUGINS-SPEC 8.8.3: the same synthetic eyes and the same truth as the fixations' test, the targets known now: a file of where each was, by frame.
  const fs::path data = temp_folder("pb-targets-file");
  const std::vector<Target> grid = calibration_targets(9, 10.0, aspect_ratio("4:3"));
  const std::vector<std::size_t> order = {0, 1, 3, 5, 7, 2, 4, 6, 8};
  std::vector<Target> sequence;
  for (const std::size_t k : order) sequence.push_back(grid[k]);
  const Looks looks = record_looks(data, sequence);
  const fs::path file = write_file(data, "looks-targets.tsv", looks_file(looks, sequence));

  // Live, the same eyes: the grid as Start calibration shows it, the model's error at the targets.
  std::array<double, 2> live{};
  {
    Tracker t;
    test::use_rig_of_source(t);
    test::hold_head_still(t.settings());  // the synthetic subject's head does not move between targets, as the recording's rig says too
    t.settings().set("source.cameras.synthetic.frame_rate", 250.0);
    t.settings().set("calibration.gaze.eye_model.settle", 0.25);
    t.settings().set("calibration.gaze.eye_model.collect", 0.45);
    t.commands().invoke("tracking.start");
    t.commands().invoke("calibration.start", {{"component", "oi.gaze.eye_model"}, {"procedure", "grid"}});
    REQUIRE(wait_for([&] { return t.models().get("oi/eye/model") != nullptr && !t.calibration_status().value("active", true); }, 60.0 * time_scale()));
    const auto eye = t.models().get("oi/eye/model");
    for (int e = 0; e < 2; ++e) live[static_cast<std::size_t>(e)] = eye->quality["error_deg"][e == 0 ? "left" : "right"].get<double>();
    t.commands().invoke("tracking.stop");
  }

  Tracker t;
  open_looks(t, data, looks.folder);
  const Json st = calibrate_on_file(t, file);
  INFO(st.dump());
  REQUIRE(st["active"] == false);
  REQUIRE(st["result"]["ok"] == true);
  CHECK(st["result"]["targets_file"]["name"] == "looks-targets.tsv");
  CHECK(st["result"]["targets_file"].contains("rows") == false);  // the rows are in the run's record, not in every status
  const auto eye = t.models().get("oi/eye/model");
  REQUIRE(eye);
  for (int e = 0; e < 2; ++e) {
    const char* name = e == 0 ? "left" : "right";
    const double got = eye->quality["error_deg"][name].get<double>();
    INFO(name);
    WARN("on a targets file, " << name << ": the model's error at the targets " << got << "°, live " << live[static_cast<std::size_t>(e)] << "°");
    CHECK(got < 0.3);
    CHECK(got < live[static_cast<std::size_t>(e)] + 0.1);  // as good as live
  }
  CHECK(eye->by.find("on a targets file") != std::string::npos);
  // The error on the targets it was not fitted on, by leaving each out.
  CHECK(eye->quality["estimate"]["estimated"] == true);
  CHECK(eye->quality["estimate"]["method"] == "leave_one_target_out");

  // Its run: the grid's, the targets in the order they were looked at, one pass, and the rows it was given.
  const std::string run_id = st["result"]["run"].get<std::string>();
  const Json& head = t.models().run(run_id)->head;
  CHECK(head["procedure"] == "grid");
  REQUIRE(head["targets"].size() == 9);
  for (std::size_t k = 0; k < 9; ++k) {
    CHECK(head["targets"][k][0].get<double>() == Catch::Approx(sequence[k].h).margin(1e-5));
    CHECK(head["targets"][k][1].get<double>() == Catch::Approx(sequence[k].v).margin(1e-5));
    CHECK(head["target_pass"][k] == 0);
  }
  CHECK(head["fixations"].is_null());
  CHECK(head["targets_file"]["name"] == "looks-targets.tsv");
  REQUIRE(head["targets_file"]["rows"].size() == 10);  // nine looks and the end
  CHECK(head["targets_file"]["rows"][0][0].get<std::uint64_t>() == looks.began[0]);
  CHECK(head["targets_file"]["rows"][9][1].is_null());
  // Each target's frames are those after the settle (0.25 s of the 0.7): a few dozen at 250 Hz, not the whole look.
  CHECK(st["result"]["samples"].get<int>() > 9 * 60);
  CHECK(st["result"]["samples"].get<int>() < 9 * 175);

  // Fitted again from its run alone, the same, and it says so.
  const Json refit = t.refit_calibration(run_id, "", Json::object());
  CHECK(refit["ok"] == true);
  CHECK(refit["models"][0]["by"].get<std::string>().find("on a targets file") != std::string::npos);
  remove_folder(data);
}

TEST_CASE("a targets file that visits places again: each visit a target in the next pass, the error estimated by leaving a pass out", "[realtime]") {
  // The PI (2026-12-01): each pass a complete set of the places, so a pass can be left out of the fit and scored (SPEC 8.8.6).
  const fs::path data = temp_folder("pb-targets-passes");
  const std::vector<Target> grid = calibration_targets(9, 10.0, aspect_ratio("4:3"));
  std::vector<Target> sequence;
  for (int pass = 0; pass < 2; ++pass) {
    for (const std::size_t k : {4, 1, 3, 5, 7}) sequence.push_back(grid[k]);  // the center and the cross
  }
  const Looks looks = record_looks(data, sequence);
  const fs::path file = write_file(data, "passes-targets.tsv", looks_file(looks, sequence));
  Tracker t;
  open_looks(t, data, looks.folder);
  const Json st = calibrate_on_file(t, file);
  INFO(st.dump());
  REQUIRE(st["result"]["ok"] == true);
  const Json& head = t.models().run(st["result"]["run"].get<std::string>())->head;
  REQUIRE(head["targets"].size() == 10);  // ten visits to five places
  CHECK(head["target_pass"] == Json::array({0, 0, 0, 0, 0, 1, 1, 1, 1, 1}));
  CHECK(head["targets"][0] == head["targets"][5]);
  const auto eye = t.models().get("oi/eye/model");
  REQUIRE(eye);
  CHECK(eye->quality["estimate"]["method"] == "leave_one_pass_out");
  CHECK(eye->quality["estimate"]["passes"] == 2);
  remove_folder(data);
}

TEST_CASE("a targets file that can't be used is refused before anything starts, with what is wrong", "[realtime]") {
  const fs::path data = temp_folder("pb-targets-refused");
  const std::string folder = record_session(data);
  Tracker t;
  t.settings().set("recording.folder", data.string());
  t.commands().invoke("playback.open", {{"path", folder}});
  t.commands().invoke("tracking.start");
  t.commands().invoke("playback.pause");
  auto start = [&](const Json& options, const std::string& procedure = "grid", const Caller& caller = Caller{}) {
    Json params = {{"component", "oi.gaze.eye_model"}, {"procedure", procedure}};
    for (const auto& [k, v] : options.items()) params[k] = v;
    return t.commands().invoke("calibration.start", params, caller);
  };
  auto refusal = [&](const Json& options, const std::string& procedure = "grid", const Caller& caller = Caller{}) {
    try {
      start(options, procedure, caller);
    } catch (const CommandError& e) {
      CHECK(t.calibration_status()["active"] == false);  // nothing started, nothing left half done
      return std::string(e.what());
    }
    FAIL("it started");
    return std::string();
  };
  auto file = [&](const std::string& name, const std::string& text) { return write_file(data, name, text).string(); };
  auto has = [](const std::string& said, const char* what) { return said.find(what) != std::string::npos; };

  CHECK(has(refusal({{"targets_file", file("beyond.tsv", "frame_number\th\tv\n3\t5\t0\n9000000\t\t\n")}}), "after the file's last frame"));
  CHECK(has(refusal({{"targets_file", file("backwards.tsv", "frame_number\th\tv\n30\t5\t0\n20\t\t\n")}}), "increasing order of frame"));
  CHECK(has(refusal({{"targets_file", file("half.tsv", "frame_number\th\tv\n3\t5\t\n")}}), "h has a value but v has none"));
  CHECK(has(refusal({{"targets_file", file("none.tsv", "frame_number\th\tv\n3\t\t\n")}}), "no row gives a target"));
  CHECK(has(refusal({{"targets_file", file("empty.tsv", "")}}), "the file is empty"));
  CHECK(has(refusal({{"targets_file", (data / "nowhere.tsv").string()}}), "nowhere.tsv can't be opened"));
  CHECK(has(refusal({{"targets_file", 42}}), "the path of a targets file"));
  CHECK(has(refusal({{"targets_file", ""}}), "the path of a targets file"));
  const std::string good = file("good.tsv", "frame_number\th\tv\n3\t5\t0\n40\t-5\t0\n80\t\t\n");
  // One target is a drift correction or a frame, not a grid: it has no use for a file of targets.
  CHECK(has(refusal({{"targets_file", good}}, "one_point"), "has one target: targets_file is for a grid"));
  // Both eyes see them, or one: not each in turn.
  t.settings().set("calibration.target_eyes", "monocular");
  CHECK(has(refusal({{"targets_file", good}}), "choose binocular, or one eye only"));
  t.settings().set("calibration.target_eyes", "binocular");
  // The file is read on the engine's computer: a program on another does not name a path there (as playback is local only).
  CHECK(has(refusal({{"targets_file", good}}, "grid", Caller{ChangeOrigin::Remote, 3}), "targets_file is read on the engine's computer only"));
  t.commands().invoke("tracking.stop");
  remove_folder(data);
}

TEST_CASE("a calibration loaded while a recording plays holds for every frame: the recording's own models are not put back when tracking starts again", "[realtime]") {
  // The workflow of calibrating on one file and reprocessing the others (SPEC 16.9, D459): without this a loaded calibration is replaced by the
  // recorded one at the next start, which is what a reprocessing is.
  const fs::path data = temp_folder("pb-load-on-file");
  const std::string folder = record_session(data);
  Tracker t;
  t.settings().set("recording.folder", data.string());
  t.commands().invoke("playback.open", {{"path", folder}});
  t.commands().invoke("tracking.start");
  CHECK_FALSE(t.stats().playback_calibrated);
  const fs::path record = fs::path(folder) / (session_name(folder) + "_calibration.json");
  REQUIRE(fs::exists(record));
  t.commands().invoke("calibration.load", {{"file", record.string()}});
  CHECK(t.stats().playback_calibrated);
  REQUIRE(t.models().get("oi/eye/model"));
  CHECK(t.models().get("oi/eye/model")->source == "loaded");
  t.commands().invoke("tracking.stop");
  t.commands().invoke("tracking.start");  // as a reprocessing starts
  REQUIRE(t.models().get("oi/eye/model"));
  CHECK(t.models().get("oi/eye/model")->source == "loaded");  // not the recording's own, back again
  t.commands().invoke("tracking.stop");
  remove_folder(data);
}

TEST_CASE("a targets file whose looks are all within the settle collects nothing: the fit says so, and the models stay as they were", "[realtime]") {
  const fs::path data = temp_folder("pb-targets-short");
  const std::string folder = record_session(data);  // about 160 frames at 250 Hz: 0.64 s
  const fs::path file = write_file(data, "short-targets.tsv", "frame_number\th\tv\n3\t5\t0\n40\t-5\t0\n80\t\t\n");
  Tracker t;
  t.settings().set("recording.folder", data.string());
  t.settings().set("calibration.gaze.eye_model.settle", 5.0);
  t.commands().invoke("playback.open", {{"path", folder}});
  t.commands().invoke("tracking.start");
  t.commands().invoke("playback.pause");
  std::vector<std::string> events;
  t.on_event([&](const Event& e) {
    if (e.message.rfind("targets of the file", 0) == 0) events.push_back(e.message);
  });
  const auto before = t.models().get("oi/eye/model");
  REQUIRE(before);
  const Json before_json = before->to_json();
  const Json st = calibrate_on_file(t, file);
  INFO(st.dump());
  CHECK(st["result"]["ok"] == false);
  CHECK(st["result"]["targets_file"]["name"] == "short-targets.tsv");
  REQUIRE(t.models().get("oi/eye/model"));
  CHECK(t.models().get("oi/eye/model")->to_json() == before_json);  // what the recording had, still in effect
  REQUIRE(events.size() == 1);
  INFO(events[0]);
  CHECK(events[0].find("0 targets, 0 frames; not targets, no frame after the settle of 5 s: (5.00, 0.00), (-5.00, 0.00)") != std::string::npos);
  remove_folder(data);
}

namespace {
// A source that gives the target its stimulus showed besides its images (PLUGINS-SPEC 9.1), as an OMLab demo's file does: (5, 0) from frame
// 100, none from 300, (-5, 0) from 320, none from 520, (0, 4) from 540, none from 740, (5, 0) again from 760, none from 960.
class TargetGivingSource : public HeadGivingSource {
 public:
  void declare(Declarations& d) override {
    HeadGivingSource::declare(d);
    target_ = d.provide<out::Target>("Where the stimulus showed its target.");
  }
  void write(const FrameSet& set, SampleBlock& sample) override {
    HeadGivingSource::write(set, sample);
    if (set.camera_count <= 0 || !set.frames[0]) return;
    const std::uint64_t n = set.frames[0]->info().frame_number;
    Target at;
    if (n >= 100 && n < 300) at = {5, 0};
    else if (n >= 320 && n < 520) at = {-5, 0};
    else if (n >= 540 && n < 740) at = {0, 4};
    else if (n >= 760 && n < 960) at = {5, 0};
    else return;
    auto& o = sample.write(target_, 0, Status::Good);
    o.h = at.h;
    o.v = at.v;
  }

 private:
  Out<out::Target> target_;
};
}  // namespace

TEST_CASE("N targets on a recording that gives its own oi/target: nothing is asked, each look a target, from its frame plus the settle", "[realtime]") {
  // SPEC 16.9, OMLAB-SPEC 5.2. Grey frames: the fit has no eyes to fit, and says so; the targets are what is being read.
  // The targets are in the recording's samples, and a sample is made for each set the live side processes: on a machine so loaded that the
  // live side skips sets, a look has holes (each a gap between two looks), which is what such a file says, not what this test is about.
  // So the recording is made again, up to three times, until the live side skipped none; else the test says it could not be made.
  const fs::path data = temp_folder("pb-targets-given");
  std::string folder;
  bool whole = false;
  for (int attempt = 0; attempt < 3 && !whole; ++attempt) {
    Tracker t;
    t.settings().set("recording.folder", data.string());
    t.use_source(test_source("target_giving", std::make_unique<TargetGivingSource>()));
    for (int c = 0; c < 2; ++c) t.settings().set("rig.camera" + std::to_string(c) + ".calibration", "typed");  // the grid wants the cameras known: the recording says so
    t.commands().invoke("tracking.start");
    folder = t.commands().invoke("recording.start", {{"name", "given" + std::to_string(attempt)}}).at("folder").get<std::string>();
    REQUIRE(wait_for([&] { return t.stats().recorder.framesets_written > 960; }, 20.0));
    whole = t.stats().live_skipped == 0;
    t.commands().invoke("tracking.stop");
  }
  if (!whole) SKIP("the machine was too loaded for the live side to process every set of the recording: its looks have holes");
  Tracker t;
  t.settings().set("recording.folder", data.string());
  t.settings().set("calibration.gaze.eye_model.settle", 0.1);
  t.commands().invoke("playback.open", {{"path", folder}});
  CHECK(t.calibration_list()["file_gives_targets"] == true);
  std::vector<std::string> events;
  t.on_event([&](const Event& e) {
    if (e.message.rfind("targets of the file", 0) == 0) events.push_back(e.message);
  });
  t.commands().invoke("tracking.start");
  t.commands().invoke("playback.pause");
  const Json started = t.commands().invoke("calibration.start", {{"component", "oi.gaze.eye_model"}, {"procedure", "grid"}});
  INFO(started.dump());
  CHECK(started["targets_file"]["output"] == "oi/target");
  REQUIRE(wait_for([&] { return !t.calibration_status().value("active", true); }, 60.0 * time_scale()));
  REQUIRE(t.wait_until_finished(10.0 * time_scale()));
  t.commands().invoke("tracking.stop");
  const Json st = t.calibration_status();
  INFO(st.dump());
  CHECK(st["result"]["targets_file"]["output"] == "oi/target");
  // Four looks, three places, each past its settle (0.1 s at 200 Hz is 20 frames of 200).
  REQUIRE(events.size() == 1);
  INFO(events[0]);
  CHECK(events[0].find("4 targets") != std::string::npos);
  remove_folder(data);
  // A recording that gives none says so.
  CHECK(Tracker{}.calibration_list()["file_gives_targets"] == false);
}

TEST_CASE("one target over a stretch of a recording: every frame of it, the subject looking at the target", "[realtime]") {
  // SPEC 16.9: calibration.start with a window runs those frames through and fits them, tracking or not.
  const fs::path data = temp_folder("pb-stretch");
  const std::string folder = record_session(data);
  Tracker t;
  t.settings().set("recording.folder", data.string());
  t.commands().invoke("playback.open", {{"path", folder}});
  const Json started = t.commands().invoke(
      "calibration.start", {{"component", "oi.gaze.eye_model"}, {"procedure", "one_point"}, {"window", Json::array({20, 59})}});
  CHECK(started["stretch"] == true);
  REQUIRE(wait_for([&] { return !t.calibration_status().value("active", true); }, 30.0 * time_scale()));
  const Json result = t.calibration_status()["result"];
  INFO(result.dump());
  REQUIRE(result["ok"] == true);
  CHECK(result["window"] == Json::array({20, 59}));
  CHECK(result["samples"] == 40);
  REQUIRE(t.wait_until_finished(10.0 * time_scale()));  // the run through the stretch ends by itself
  t.commands().invoke("tracking.stop");
  const RunPtr run = t.models().run(result["run"].get<std::string>());
  REQUIRE(run);
  const Json frames = Json::parse(run->frames);
  CHECK(frames["rows"].size() == 40);
  for (const auto& row : frames["rows"]) CHECK(row[2] == 0);  // each the one target
  // Without a window, one target still takes the next frame; a window needs both ends.
  CHECK_THROWS_AS(t.commands().invoke("calibration.start", {{"component", "oi.gaze.eye_model"}, {"procedure", "one_point"},
                                                           {"window", Json::array({20})}}),
                  CommandError);
  remove_folder(data);
}
