// A fixed recording of synthetic eyes, processed offline: the samples file and the analysis events
// it gives must not change while the engine moves to the output store (PLUGINS-SPEC 3.10), one
// step at a time. The expected files are in tests/data/golden/.
//
// After a change that is meant to change the results, rewrite them with
//   OI_UPDATE_GOLDEN=1 build/bin/openiris_tests "processing a fixed recording*"
// and review the difference before committing it.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <atomic>
#include <functional>
#include <thread>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <random>
#include <sstream>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "rig_support.hpp"
#include "openiris/analysis.hpp"
#include "openiris/calibration.hpp"
#include "openiris/calibration_file.hpp"
#include "openiris/clock.hpp"
#include "openiris/eye_model.hpp"
#include "openiris/model_files.hpp"
#include "openiris/recording.hpp"
#include "openiris/rig.hpp"
#include "openiris/synthetic.hpp"
#include "openiris/tracker.hpp"
#include "test_family.hpp"

using namespace oi;
namespace fs = std::filesystem;

namespace {

const fs::path kGolden = fs::path(OPENIRIS_SOURCE_DIR) / "tests" / "data" / "golden";

// Columns that depend on the machine and the moment, not on the frames.
const std::vector<std::string> kVarying = {"latency"};

// The analysis components' events: their messages are data. (Core events name folders and times.)
const std::vector<std::string> kAnalysisSources = {"events.saccades.velocity", "events.blinks.status"};

double time_scale() {
  const char* s = std::getenv("OI_TEST_TIME_SCALE");
  return s ? std::max(1.0, std::atof(s)) : 1.0;
}

std::vector<std::string> split(const std::string& line) {
  std::vector<std::string> out;
  std::string cell;
  std::istringstream in(line);
  while (std::getline(in, cell, '\t')) out.push_back(cell);
  if (!line.empty() && line.back() == '\t') out.emplace_back();
  return out;
}

std::string join(const std::vector<std::string>& cells) {
  std::string out;
  for (std::size_t i = 0; i < cells.size(); ++i) {
    if (i > 0) out += '\t';
    out += cells[i];
  }
  return out;
}

std::vector<std::vector<std::string>> read_tsv(const fs::path& p) {
  std::vector<std::vector<std::string>> rows;
  std::ifstream in(p);
  std::string line;
  while (std::getline(in, line)) rows.push_back(split(line));
  return rows;
}

void write_tsv(const fs::path& p, const std::vector<std::vector<std::string>>& rows) {
  fs::create_directories(p.parent_path());
  std::ofstream out(p, std::ios::binary);
  for (const auto& r : rows) out << join(r) << '\n';
}

/// The samples file without the columns that vary from run to run.
std::vector<std::vector<std::string>> samples_table(const fs::path& file) {
  auto rows = read_tsv(file);
  REQUIRE_FALSE(rows.empty());
  std::vector<bool> keep;
  for (const auto& name : rows[0]) keep.push_back(std::find(kVarying.begin(), kVarying.end(), name) == kVarying.end());
  for (auto& r : rows) {
    std::vector<std::string> kept;
    for (std::size_t i = 0; i < r.size() && i < keep.size(); ++i) {
      if (keep[i]) kept.push_back(r[i]);
    }
    r = std::move(kept);
  }
  return rows;
}

/// The analysis events: frame number, source and message (not the host time).
/// The analysis events: frame number, source, and "type {fields}" (not the host times). Read by
/// column name: the events file has a type and data columns since 2026-11-09.
std::vector<std::vector<std::string>> events_table(const fs::path& file) {
  std::vector<std::vector<std::string>> out = {{"frame_number", "source", "message"}};
  const auto rows = read_tsv(file);
  REQUIRE_FALSE(rows.empty());
  auto col = [&](const std::string& name) {
    const auto it = std::find(rows[0].begin(), rows[0].end(), name);
    REQUIRE(it != rows[0].end());
    return static_cast<std::size_t>(it - rows[0].begin());
  };
  const std::size_t frame = col("frame_number"), source = col("source"), type = col("type"), data = col("data");
  for (std::size_t i = 1; i < rows.size(); ++i) {
    const auto& r = rows[i];
    if (r.size() <= data) continue;
    if (std::find(kAnalysisSources.begin(), kAnalysisSources.end(), r[source]) == kAnalysisSources.end()) continue;
    out.push_back({r[frame], r[source], r[type] + " " + r[data]});
  }
  return out;
}

bool number(const std::string& s, double& v) {
  if (s.empty()) return false;
  char* end = nullptr;
  v = std::strtod(s.c_str(), &end);
  return end == s.c_str() + s.size();
}

// Numbers may differ in their last printed digit between compilers and processors (fused
// multiply-add); anything more is a change.
bool close(double a, double b) {
  if (std::isnan(a) || std::isnan(b)) return std::isnan(a) && std::isnan(b);
  return std::abs(a - b) <= 2e-3 + 1e-6 * std::max(std::abs(a), std::abs(b));
}

bool same_json(const Json& a, const Json& b) {
  if (a.is_number() && b.is_number()) return close(a.get<double>(), b.get<double>());
  if (a.type() != b.type()) return false;
  if (a.is_object()) {
    if (a.size() != b.size()) return false;
    for (auto it = a.begin(); it != a.end(); ++it) {
      if (!b.contains(it.key()) || !same_json(it.value(), b.at(it.key()))) return false;
    }
    return true;
  }
  if (a.is_array()) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
      if (!same_json(a[i], b[i])) return false;
    }
    return true;
  }
  return a == b;
}

// An event message is "type {json}".
bool same_message(const std::string& a, const std::string& b) {
  const auto sa = a.find(' ');
  const auto sb = b.find(' ');
  if (sa == std::string::npos || sb == std::string::npos) return a == b;
  if (a.substr(0, sa) != b.substr(0, sb)) return false;
  const Json ja = Json::parse(a.substr(sa + 1), nullptr, false);
  const Json jb = Json::parse(b.substr(sb + 1), nullptr, false);
  if (ja.is_discarded() || jb.is_discarded()) return a == b;
  return same_json(ja, jb);
}

bool same_cell(const std::string& a, const std::string& b) {
  if (a == b) return true;
  double x, y;
  if (number(a, x) && number(b, y)) return close(x, y);
  return same_message(a, b);
}

/// Compares tables cell by cell, listing the first differences.
void require_same(const std::string& what, const std::vector<std::vector<std::string>>& expected,
                  const std::vector<std::vector<std::string>>& got) {
  std::vector<std::string> differences;
  if (expected.empty() || got.empty() || expected[0] != got[0]) {
    differences.push_back("columns differ:\n  expected " + (expected.empty() ? "" : join(expected[0])) + "\n  got      " +
                          (got.empty() ? "" : join(got[0])));
  } else {
    if (expected.size() != got.size()) {
      differences.push_back("rows: expected " + std::to_string(expected.size() - 1) + ", got " + std::to_string(got.size() - 1));
    }
    for (std::size_t r = 1; r < std::min(expected.size(), got.size()) && differences.size() < 12; ++r) {
      for (std::size_t c = 0; c < expected[0].size() && differences.size() < 12; ++c) {
        const std::string& e = c < expected[r].size() ? expected[r][c] : std::string("(missing)");
        const std::string& g = c < got[r].size() ? got[r][c] : std::string("(missing)");
        if (!same_cell(e, g)) differences.push_back("row " + std::to_string(r) + ", " + expected[0][c] + ": expected " + e + ", got " + g);
      }
    }
  }
  if (!differences.empty()) {
    std::string message = what + " changed (rewrite with OI_UPDATE_GOLDEN=1 if that's intended):";
    for (const auto& d : differences) message += "\n  " + d;
    FAIL(message);
  }
}

/// A session of synthetic eyes written frame by frame at fixed times, so it's the same on every
/// run (live synthetic eyes follow the clock): 200 frames at 500 Hz from 0.4 s, with the
/// simulated saccade at 0.6 s, and an eye model in effect.
fs::path write_fixed_session(const fs::path& data) {
  const fs::path session = data / "golden";
  fs::create_directories(session);
  SyntheticParams sp;
  sp.frame_rate = 500;
  constexpr int kFrames = 200;
  constexpr double kStart = 0.4;
  FramePool pool(2, sp.width, sp.height);
  // Its _frames.tsv, as the recorder writes it: a row per camera per frame, the frame set each belongs to the last column.
  std::ofstream frames_tsv(session / "golden_frames.tsv");
  for (std::size_t i = 0; i < kFrameColumns.size(); ++i) frames_tsv << (i ? "\t" : "") << kFrameColumns[i];
  frames_tsv << '\n';
  for (int c = 0; c < 2; ++c) {
    OividWriter w(session / ("golden_cam" + std::to_string(c) + ".oivid"), OividHeader{c, sp.width, sp.height, FrameRole::Eye});
    const Rect roi = synthetic_roi(sp, c);
    for (int i = 0; i < kFrames; ++i) {
      FrameRef f = pool.acquire();
      Frame& frame = *f.writable();
      frame.resize(roi.width, roi.height);
      const double t = kStart + i / sp.frame_rate;
      render_synthetic_eye(frame, synthetic_truth(c == 0 ? Eye::Left : Eye::Right, t, sp), sp.noise,
                           static_cast<std::uint64_t>(2 * i + c), roi, 0.8, 0.0);
      FrameInfo& info = frame.mutable_info();
      info.camera = c;
      info.role = FrameRole::Eye;
      info.frame_number = static_cast<std::uint64_t>(i + 1);
      info.hw_timestamp = t;
      info.host_timestamp = t;
      info.roi = roi;
      frame.correct(0, true, sp.width, sp.height);  // the camera is behind a mirror (the rig's): a recording stores the frames corrected
      w.write(frame);
      frames_tsv << c << '\t' << info.frame_number << "\t-1\t" << t << '\t' << t << '\t' << roi.x << '\t' << roi.y << '\t' << roi.width
                 << '\t' << roi.height << "\t-1\tNaN\tNaN\t" << i << '\n';
    }
    w.close();
  }
  // A 3D eye model in effect, as if recorded, so the session has gaze and saccades (they read both
  // eyes' gaze, PLUGINS-SPEC 7): each eye a typical one where a typical head's is, seen as the
  // synthetic eyes are (50 mm away, 150 px per unit sine at the pupil), its lens
  // centered where they put the pupil looking straight ahead; no alpha.
  Json eye = {{"drift", Json::array()}};
  for (Eye e : kEyes) {
    double x = 0, y = 0;
    synthetic_gaze_position(e, 0, 0, sp, x, y);
    x = sp.width - 1 - x;  // as the frames are stored: flipped back
    Eye3D m;
    m.rest_center = usual_eye_places()[static_cast<std::size_t>(index(e))];
    CameraRig rig = default_camera_rig(index(e), EyeShape{}.pupil_distance_mm / 150.0);
    rig.sensor_width = sp.width;
    rig.sensor_height = sp.height;
    m.camera = rig_camera(rig);
    double px = 0, py = 0;
    REQUIRE(eye_project(m, fick_direction(0, 0), 0.0, px, py));
    m.camera.lens.cx += x - px;
    m.camera.lens.cy += y - py;
    const Vec3 at = m.camera.position();
    const Quaternion& q = m.camera.frame_from_camera.rotation;
    eye[to_string(e)] = {{"input", "pupil"},
                         {"center_mm", {m.rest_center.x, m.rest_center.y, m.rest_center.z}},
                         {"vertical_to_horizontal_ratio", 1.0},
                         {"primary_pitch_deg", 0.0},
                         {"pupil_distance_mm", 10.4},
                         {"cornea_offset_mm", 5.7},
                         {"cornea_radius_mm", 7.8},
                         {"iris_mm", 11.7},
                         {"camera",
                          {{"position_mm", {at.x, at.y, at.z}},
                           {"rotation", {q.w, q.x, q.y, q.z}},
                           {"focal_px", m.camera.lens.f},
                           {"center_px", {m.camera.lens.cx, m.camera.lens.cy}}}},
                         {"lights_mm", Json::array({{at.x, at.y, at.z}})},
                         {"alpha_deg", {{"h", 0.0}, {"v", 0.0}}},
                         {"fitted", Json::array({"center"})}};
  }
  Model model;
  model.id = "oi/eye/model";
  model.source = "loaded";
  model.by = "oi.gaze.eye_model";
  model.values = eye;
  // Its calibration record, named in the sidecar with its hash (PLUGINS-SPEC 8.7).
  const std::string record = calibration_record_text(Json::object(), Json::array(), StoreContents{{model}, {}});
  std::ofstream(session / "golden_calibration.json", std::ios::binary) << record;
  std::ofstream(session / "golden_samples.json")
      << Json{{kRecordingVersionKey, kRecordingVersion},
              {"source", {{"cameras", Json::array({{{"clock", "simulated"}, {"hw_timestamp_zero", 0.0}},  // what each hw_timestamp measures, and its time at 0
                                           {{"clock", "simulated"}, {"hw_timestamp_zero", 0.0}}})},
                          {"eyes", {{"left", {{"camera", 0}}}, {"right", {{"camera", 1}}}}}}},
              {"settings", {{"rig.camera0.mirror", true}, {"rig.camera1.mirror", true}}},  // recorded behind a mirror: played back with no flip
              {"calibration_record", {{"file", "golden_calibration.json"}, {"sha256", sha256_hex(record.data(), record.size())}}}}
             .dump(2);
  return session;
}

}  // namespace

TEST_CASE("processing a fixed recording gives the same samples and events as before") {
  static std::mt19937_64 rng(std::random_device{}());
  const fs::path data = fs::temp_directory_path() / ("openiris2-test-golden-" + std::to_string(rng()));
  const fs::path session = write_fixed_session(data);

  fs::path out;
  {
    Tracker t;
    test::use_rig_of_source(t);  // the rig is the profile's: this test's source draws with its own
    t.settings().set("recording.folder", data.string());
    // The synthetic eyes' smooth movement reaches about 70°/s: above the default (30°/s), below
    // their saccades.
    t.settings().set("analysis.events.saccades.velocity.threshold", 100.0);
    out = t.commands().invoke("processing.run", {{"path", session.string()}, {"name", "proc"}}).at("folder").get<std::string>();
    REQUIRE(t.wait_until_finished(60.0 * time_scale()));
    t.commands().invoke("tracking.stop");
  }
  const auto samples = samples_table(out / "proc_samples.tsv");
  const auto events = events_table(out / "proc_events.tsv");
  REQUIRE(samples.size() == 201);
  // What the pipeline found is in the events file, not in the session's log.
  {
    std::ifstream log(out / "proc_log.jsonl");
    const std::string text((std::istreambuf_iterator<char>(log)), std::istreambuf_iterator<char>());
    REQUIRE(text.find("saccade_start") == std::string::npos);
  }
  // An event's frame_number finds its sample's row, and a saccade's start is dated back to its onset: it happened (its `time`, in the
  // set time) before the sample that decided it.
  {
    const auto rows = read_tsv(out / "proc_events.tsv");
    REQUIRE(rows[0] == std::vector<std::string>{"host_time", "time", "frame_number", "source", "type", "message", "data"});
    const auto sample_rows = read_tsv(out / "proc_samples.tsv");
    REQUIRE(sample_rows[0][0] == "frame_number");
    REQUIRE(sample_rows[0][1] == "time");
    int starts = 0;
    for (std::size_t i = 1; i < rows.size(); ++i) {
      const std::size_t set = std::stoull(rows[i][2]);
      REQUIRE(set + 1 < sample_rows.size());
      REQUIRE(sample_rows[set + 1][0] == rows[i][2]);  // every set was processed: row `set` of the samples is that frame set
      REQUIRE(std::stod(rows[i][1]) <= std::stod(sample_rows[set + 1][1]) + 1e-9);  // an event is no later than the sample it was found on
      if (rows[i][4] != "saccade_start") continue;
      ++starts;
      REQUIRE(std::stod(rows[i][1]) < std::stod(sample_rows[set + 1][1]));
      REQUIRE(Json::parse(rows[i][6])["eye"] == "both");
    }
    REQUIRE(starts == 1);  // the saccade at 0.6 s, of both eyes' gaze
  }

  if (std::getenv("OI_UPDATE_GOLDEN")) {
    write_tsv(kGolden / "samples.tsv", samples);
    write_tsv(kGolden / "events.tsv", events);
    WARN("rewrote " << kGolden.string());
  } else {
    REQUIRE(fs::exists(kGolden / "samples.tsv"));
    require_same("the samples file", read_tsv(kGolden / "samples.tsv"), samples);
    require_same("the analysis events", read_tsv(kGolden / "events.tsv"), events);
  }
  std::error_code ec;
  fs::remove_all(data, ec);
}

namespace {
// Counts its resets and the samples marked as a jump (tests).
std::atomic<int> resets{0};
std::atomic<int> jumps_seen{0};
class CountResets : public Analysis {
 public:
  void declare(Declarations& d) override { d.describe("Count resets (tests)", "For tests", "Counts.", "Counts resets and jumps."); }
  void reset() override { ++resets; }
  void process(const SampleBlock& s, const SettingsSnapshot&, std::vector<AnalysisEvent>&) override {
    if (s.info.discontinuity) ++jumps_seen;
  }
};
}  // namespace

TEST_CASE("a seek is a jump in the samples: the sample says so, and steps start afresh") {
  static const bool added = [] {
    declare_test_family();
    AnalysisRegistry::instance().add({"test", "count_resets", "Counts resets (tests).", [] { return std::make_unique<CountResets>(); }});
    return true;
  }();
  (void)added;
  static std::mt19937_64 rng(std::random_device{}());
  const fs::path data = fs::temp_directory_path() / ("openiris2-test-jump-" + std::to_string(rng()));
  const fs::path session = write_fixed_session(data);
  {
    Tracker t;
    t.set_analysis(Json::array({"oi.test.count_resets"}));
    std::atomic<std::int64_t> position{-1};
    t.on_sample([&](const SampleRef& s) { position = s->info.source_position; });
    t.commands().invoke("playback.open", {{"path", session.string()}, {"loop", false}});
    resets = 0;
    jumps_seen = 0;
    t.commands().invoke("tracking.start");
    t.commands().invoke("playback.pause");
    auto wait = [&](const std::function<bool()>& done) {
      const double end = now() + 10.0 * time_scale();
      while (!done() && now() < end) std::this_thread::sleep_for(std::chrono::milliseconds(2));
      return done();
    };
    REQUIRE(resets == 1);  // when tracking started
    // A seek is a jump: the analysis components are reset when its sample reaches them.
    t.commands().invoke("playback.seek", {{"position", 150}});  // far from where it paused
    REQUIRE(wait([&] { return position == 150 && jumps_seen >= 1; }));
    const int jumps = jumps_seen;
    const int reset_count = resets;
    REQUIRE(reset_count == 1 + jumps);
    // A step to the next frame isn't.
    t.commands().invoke("playback.step", {{"frames", 1}});
    REQUIRE(wait([&] { return position == 151; }));
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    REQUIRE(jumps_seen == jumps);
    // A step back is.
    t.commands().invoke("playback.step", {{"frames", -10}});
    REQUIRE(wait([&] { return position == 141 && jumps_seen > jumps; }));
    REQUIRE(resets == 1 + jumps_seen);
    t.commands().invoke("tracking.stop");
  }
  std::error_code ec;
  fs::remove_all(data, ec);
}
