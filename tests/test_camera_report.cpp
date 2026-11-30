// What each camera actually used and applied (PLUGINS-SPEC 8.15, step 0): every frame carries the exposure and
// gain the camera used (NaN when it can't say, never the setting in its place), a recording keeps them in
// _frames.tsv and plays them back as recorded, and source.describe gives each camera's report of what it applied
// of what was asked.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <mutex>
#include <random>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "openiris/camera_video.hpp"
#include "openiris/clock.hpp"
#include "openiris/recording.hpp"
#include "openiris/rendered_eye.hpp"
#include "openiris/settings.hpp"
#include "openiris/source.hpp"
#include "openiris/synthetic.hpp"
#include "openiris/tracker.hpp"
#include "test_family.hpp"

using namespace oi;
namespace fs = std::filesystem;
using Json = nlohmann::json;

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

bool wait_for(const std::function<bool()>& done, double seconds) {
  const double end = now() + seconds;
  while (now() < end) {
    if (done()) return true;
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  return done();
}

std::vector<std::string> cells_of(const std::string& line) {
  std::vector<std::string> out;
  std::stringstream ss(line);
  std::string cell;
  while (std::getline(ss, cell, '\t')) out.push_back(cell);
  return out;
}

/// A _frames.tsv's header, and each row's cells.
struct Table {
  std::vector<std::string> header;
  std::vector<std::vector<std::string>> rows;
  [[nodiscard]] std::size_t column(const std::string& name) const {
    for (std::size_t i = 0; i < header.size(); ++i) {
      if (header[i] == name) return i;
    }
    FAIL("no column " << name);
    return 0;
  }
};

Table read_table(const fs::path& file) {
  Table t;
  std::ifstream in(file);
  std::string line;
  if (std::getline(in, line)) t.header = cells_of(line);
  while (std::getline(in, line)) t.rows.push_back(cells_of(line));
  return t;
}

/// Two cameras of flat gray that can't say what they used: their frames leave exposure and gain NaN.
class PlainCameras : public FrameSource {
 public:
  [[nodiscard]] std::vector<CameraInfo> cameras() const override {
    return {{"plain A", FrameRole::Eye, 64, 48, 200.0}, {"plain B", FrameRole::Eye, 64, 48, 200.0}};
  }
  [[nodiscard]] std::array<EyeRegion, kEyeCount> eye_mapping() const override {
    EyeRegion left{0, Rect{0, 0, 64, 48}, {}};
    EyeRegion right{1, Rect{0, 0, 64, 48}, {}};
    right.eye = Eye::Right;
    return {left, right};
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
    fill(info);
    ++n;
    return !stopped_;
  }

 protected:
  virtual void fill(FrameInfo&) {}  // exposure and gain stay NaN: it can't say

 private:
  std::atomic<bool> stopped_{false};
  std::array<std::uint64_t, 2> next_{0, 0};
  double t0_ = 0;
};

/// Cameras whose exposure is limited to 2 ms whatever is asked, and that say so: the frames carry what they
/// used, and the report says it, with a note.
class LimitedCameras : public PlainCameras {
 public:
  void ask(double exposure_ms) {
    std::lock_guard lock(mutex_);
    asked_ = exposure_ms;
  }
  [[nodiscard]] std::optional<CameraReport> report(int camera) const override {
    if (camera < 0 || camera > 1) return std::nullopt;
    CameraReport r;
    r.device = "limited camera";
    r.serial = "1234";
    r.sensor_width = 64;
    r.sensor_height = 48;
    r.roi = Rect{0, 0, 64, 48};
    r.exposure_ms = used();
    r.gain_db = 6.0;
    if (used() < asked()) r.note = "exposure limited by the frame rate";
    return r;
  }

 protected:
  void fill(FrameInfo& info) override {
    info.exposure_ms = used();
    info.gain_db = 6.0;
  }

 private:
  double asked() const {
    std::lock_guard lock(mutex_);
    return asked_;
  }
  double used() const { return std::min(asked(), 2.0); }
  mutable std::mutex mutex_;
  double asked_ = 1.0;
};

/// Records `framesets` frame sets of the tracker's source, in a folder of `data` named `name`; its path.
std::string record(Tracker& t, const fs::path& data, const std::string& name, std::uint64_t framesets) {
  t.settings().set("recording.folder", data.string());
  t.settings().set("recording.video_format", "oivid");  // the tests read the frames with OividReader
  t.commands().invoke("tracking.start");
  const std::string folder = t.commands().invoke("recording.start", {{"name", name}}).at("folder").get<std::string>();
  REQUIRE(wait_for([&] { return t.stats().recorder.framesets_written > framesets; }, 10.0));
  t.commands().invoke("recording.stop");
  t.commands().invoke("tracking.stop");
  return folder;
}

/// The frames of a recording playing, paused at `position`.
std::vector<FrameRef> frames_at(Tracker& t, std::int64_t position) {
  t.commands().invoke("playback.seek", {{"position", position}});
  REQUIRE(wait_for([&] {
    const auto s = t.latest_sample();
    return s && s->info.source_position == position;
  }, 5.0));
  return t.latest_frames();
}

}  // namespace

TEST_CASE("a frame starts with no exposure and gain: a camera that can't say leaves them NaN") {
  const FrameInfo info;
  CHECK(std::isnan(info.exposure_ms));
  CHECK(std::isnan(info.gain_db));
  FramePool pool(1, 8, 8);
  {
    FrameRef a = pool.acquire();
    a.writable()->mutable_info().exposure_ms = 3.0;  // a source filled it...
    a.writable()->mutable_info().gain_db = 6.0;
  }
  FrameRef b = pool.acquire();  // ...and the next frame of the pool starts again
  CHECK(std::isnan(b->info().exposure_ms));
  CHECK(std::isnan(b->info().gain_db));
}

TEST_CASE("the simulated cameras give each frame the exposure and gain they simulate") {
  FramePool pool(2, 640, 480);
  SECTION("synthetic eyes") {
    Settings settings;
    SyntheticEyeSource source;
    declare_source_settings(settings, told("oi.cameras.synthetic", source));
    settings.set("source.cameras.synthetic.camera0.exposure", 1.5);
    settings.set("source.cameras.synthetic.camera0.gain", 3.0);
    settings.set("source.cameras.synthetic.camera1.exposure", 2.5);
    settings.set("source.cameras.synthetic.camera1.gain", 6.25);
    source.start(Pacing::AsFastAsPossible);
    for (int camera = 0; camera < 2; ++camera) {
      FrameRef f = pool.acquire();
      REQUIRE(source.grab(camera, *f.writable()));
      CHECK(f->info().exposure_ms == (camera == 0 ? 1.5 : 2.5));
      CHECK(f->info().gain_db == (camera == 0 ? 3.0 : 6.25));
      FrameRef full = pool.acquire();  // the whole sensor, taken to center the ROI, is the same camera
      REQUIRE(source.grab_full_frame(camera, *full.writable()));
      CHECK(full->info().exposure_ms == f->info().exposure_ms);
      CHECK(full->info().gain_db == f->info().gain_db);
    }
  }
  SECTION("rendered eyes") {
    Settings settings;
    RenderedEyeSource source;
    declare_source_settings(settings, told("oi.cameras.rendered", source));
    settings.set("source.cameras.rendered.camera0.exposure", 1.25);
    settings.set("source.cameras.rendered.camera0.gain", 4.5);
    settings.set("source.cameras.rendered.camera1.exposure", 3.0);
    settings.set("source.cameras.rendered.camera1.gain", 1.0);
    source.start(Pacing::AsFastAsPossible);
    for (int camera = 0; camera < 2; ++camera) {
      FrameRef f = pool.acquire();
      REQUIRE(source.grab(camera, *f.writable()));
      CHECK(f->info().exposure_ms == (camera == 0 ? 1.25 : 3.0));
      CHECK(f->info().gain_db == (camera == 0 ? 4.5 : 1.0));
    }
  }
}

TEST_CASE("a recording keeps the exposure and gain of each frame, and plays them back as recorded") {
  const fs::path data = temp_folder("exposure");
  std::string folder;
  {
    Tracker t;
    t.settings().set("source.cameras.synthetic.frame_rate", 200.0);
    t.settings().set("source.cameras.synthetic.camera0.exposure", 1.5);
    t.settings().set("source.cameras.synthetic.camera0.gain", 3.0);
    t.settings().set("source.cameras.synthetic.camera1.exposure", 2.5);
    t.settings().set("source.cameras.synthetic.camera1.gain", 6.25);
    folder = record(t, data, "exp", 40);
  }
  // _frames.tsv: the two columns, after `lines`, with each camera's values on every row.
  const Table frames = read_table(fs::path(folder) / "exp_frames.tsv");
  REQUIRE(frames.header.size() >= 12);
  CHECK(frames.header[9] == "lines");
  CHECK(frames.header[10] == "exposure_ms");
  CHECK(frames.header[11] == "gain_db");
  REQUIRE(frames.rows.size() > 80);
  for (const auto& row : frames.rows) {
    const bool left = row[frames.column("camera")] == "0";
    CHECK(std::stod(row[frames.column("exposure_ms")]) == (left ? 1.5 : 2.5));
    CHECK(std::stod(row[frames.column("gain_db")]) == (left ? 3.0 : 6.25));
  }
  // The reader takes them by name, as recorded.
  const auto read = read_frames_tsv(fs::path(folder) / "exp_frames.tsv");
  REQUIRE(read.at(1).size() > 40);
  CHECK(read.at(1).front().info.exposure_ms == 2.5);
  CHECK(read.at(1).back().info.gain_db == 6.25);

  // Played back: the recorded frames carry them (an .oivid holds the frame, the rest is in _frames.tsv).
  {
    OividReader r(fs::path(folder) / "exp_cam1.oivid");
    REQUIRE(r.size() > 40);
    FramePool pool(1, 720, 540);
    FrameRef f = pool.acquire();
    r.read(r.size() - 1, *f.writable());
    CHECK(f->info().exposure_ms == 2.5);
    CHECK(f->info().gain_db == 6.25);
  }
  Tracker t;
  t.commands().invoke("playback.open", {{"path", folder}});
  t.commands().invoke("tracking.start");
  t.commands().invoke("playback.pause");
  for (const std::int64_t position : {5, 30, 12}) {
    INFO("position " << position);
    const auto frames_there = frames_at(t, position);
    REQUIRE(frames_there.size() == 2);
    CHECK(frames_there[0]->info().exposure_ms == 1.5);
    CHECK(frames_there[0]->info().gain_db == 3.0);
    CHECK(frames_there[1]->info().exposure_ms == 2.5);
    CHECK(frames_there[1]->info().gain_db == 6.25);
  }
  t.commands().invoke("tracking.stop");
  remove_folder(data);
}

TEST_CASE("a source that can't say what its cameras used records NaN, and plays NaN back") {
  const fs::path data = temp_folder("silent");
  std::string folder;
  {
    Tracker t;
    t.use_source(test_source("plain", std::make_unique<PlainCameras>()));
    folder = record(t, data, "plain", 40);
  }
  const Table frames = read_table(fs::path(folder) / "plain_frames.tsv");
  REQUIRE(frames.rows.size() > 80);
  for (const auto& row : frames.rows) {
    CHECK(row[frames.column("exposure_ms")] == "NaN");  // never the setting, nor 0, in its place
    CHECK(row[frames.column("gain_db")] == "NaN");
  }
  const auto read = read_frames_tsv(fs::path(folder) / "plain_frames.tsv");
  CHECK(std::isnan(read.at(0).front().info.exposure_ms));
  CHECK(std::isnan(read.at(0).front().info.gain_db));
  OividReader r(fs::path(folder) / "plain_cam0.oivid");
  REQUIRE(r.size() > 40);
  FramePool pool(1, 64, 48);
  FrameRef f = pool.acquire();
  r.read(3, *f.writable());
  CHECK(std::isnan(f->info().exposure_ms));
  CHECK(std::isnan(f->info().gain_db));
  remove_folder(data);
}

TEST_CASE("_frames.tsv is read by name: a blank or NaN cell is a value the camera couldn't say, and a missing column is refused") {
  const fs::path dir = temp_folder("by-name");
  const std::string rest_header = "source_position\thw_timestamp\thost_time\troi_x\troi_y\tlines\tset";
  const std::string rest = "-1\t0.5\t1.5\t0\t0\t-1\t0";
  {
    std::ofstream out(dir / "x_frames.tsv");
    // The columns in another order, and a blank exposure: read by name.
    out << "camera\tframe_number\tgain_db\texposure_ms\twidth\theight\t" << rest_header << "\n"
        << "0\t7\t4.5\t\t64\t48\t" << rest << "\n"
        << "0\t8\tNaN\t2.25\t64\t48\t" << rest << "\n";
  }
  const auto rows = read_frames_tsv(dir / "x_frames.tsv").at(0);
  REQUIRE(rows.size() == 2);
  CHECK(std::isnan(rows[0].info.exposure_ms));
  CHECK(rows[0].info.gain_db == 4.5);
  CHECK(rows[1].info.exposure_ms == 2.25);
  CHECK(std::isnan(rows[1].info.gain_db));
  {
    // A file without one of the columns is not this format's: refused, naming the column.
    std::ofstream out(dir / "y_frames.tsv");
    out << "camera\tframe_number\twidth\theight\n0\t9\t64\t48\n";
  }
  CHECK_THROWS_WITH(read_frames_tsv(dir / "y_frames.tsv"), Catch::Matchers::ContainsSubstring("has no column source_position"));
  remove_folder(dir);
}

namespace {
/// The camera's report in source.describe, or null when it gives none.
Json describe_report(Tracker& t, int camera) {
  const Json d = t.commands().invoke("source.describe", Json::object());
  const auto& cams = d.at("cameras");
  REQUIRE(cams.size() > static_cast<std::size_t>(camera));
  return cams[static_cast<std::size_t>(camera)].value("report", Json());
}
}  // namespace

TEST_CASE("source.describe gives a camera's report; a source that can't give one has none") {
  SECTION("a camera that says what it applied") {
    Tracker t;
    t.use_source(test_source("plain", std::make_unique<PlainCameras>()));
    CHECK(describe_report(t, 0).is_null());
  }
  SECTION("a request the camera limits reports the value applied, and says why") {
    Tracker t;
    auto owned = test_source("limited", std::make_unique<LimitedCameras>());
    LimitedCameras& source = *owned;
    t.use_source(std::move(owned));
    source.ask(1.0);
    Json r = describe_report(t, 1);
    REQUIRE(r.is_object());
    CHECK(r["device"] == "limited camera");
    CHECK(r["serial"] == "1234");
    CHECK(r["sensor"]["width"] == 64);
    CHECK(r["roi"]["height"] == 48);
    CHECK(r["exposure_ms"] == 1.0);
    CHECK_FALSE(r.contains("note"));  // applied what was asked
    source.ask(5.0);  // more than it takes
    r = describe_report(t, 1);
    CHECK(r["exposure_ms"] == 2.0);
    CHECK(r["gain_db"] == 6.0);
    CHECK(r["note"] == "exposure limited by the frame rate");
    // The frames carry what it used, the same.
    t.commands().invoke("tracking.start");
    REQUIRE(wait_for([&] { return t.latest_frames().size() == 2 && t.latest_frames()[0]; }, 5.0));
    CHECK(t.latest_frames()[0]->info().exposure_ms == 2.0);
    t.commands().invoke("tracking.stop");
  }
  SECTION("the synthetic eyes report their sensor, the exposure and gain they simulate, and what they cut") {
    Tracker t;
    t.settings().set("source.cameras.synthetic.frame_rate", 500.0);  // a period of 2 ms: the exposure fits in it
    t.settings().set("source.cameras.synthetic.camera0.exposure", 1.5);
    t.settings().set("source.cameras.synthetic.camera0.gain", 3.0);
    Json r = describe_report(t, 0);
    REQUIRE(r.is_object());
    CHECK(r["device"] == "synthetic left");
    CHECK(r["sensor"]["width"] == t.source()->cameras()[0].width);
    CHECK(r["exposure_ms"] == 1.5);
    CHECK(r["gain_db"] == 3.0);
    CHECK_FALSE(r.contains("serial"));  // a simulated camera has none
    CHECK_FALSE(r.contains("note"));
    // A window smaller than the camera takes: the sensor limits it, and the report has the window it gave.
    t.settings().set("source.cameras.synthetic.camera0.roi.width", std::int64_t{4});
    t.settings().set("source.cameras.synthetic.camera0.roi.height", std::int64_t{4});
    r = describe_report(t, 0);
    CHECK(r["roi"]["width"] == 16);
    CHECK(r["roi"]["height"] == 16);
    CHECK(r["note"].get<std::string>().find("window cut to fit the sensor") != std::string::npos);
    // An exposure longer than the frame period lowers the frame rate: it says so, and the exposure is as asked.
    t.settings().set("source.cameras.synthetic.camera0.roi.width", std::int64_t{0});
    t.settings().set("source.cameras.synthetic.camera0.roi.height", std::int64_t{0});
    t.settings().set("source.cameras.synthetic.frame_rate", 500.0);
    t.settings().set("source.cameras.synthetic.camera0.exposure", 8.0);
    r = describe_report(t, 0);
    CHECK(r["exposure_ms"] == 8.0);
    CHECK(r["note"].get<std::string>().find("frame rate limited by the exposure") != std::string::npos);
    CHECK(describe_report(t, 1)["note"].get<std::string>().find("frame rate limited") != std::string::npos);  // the rate is shared
  }
  SECTION("the rendered eyes report as the synthetic ones do") {
    Settings settings;
    RenderedEyeSource source;
    declare_source_settings(settings, told("oi.cameras.rendered", source));
    settings.set("source.cameras.rendered.camera0.exposure", 1.25);
    settings.set("source.cameras.rendered.camera0.gain", 4.5);
    const auto r = source.report(0);
    REQUIRE(r);
    CHECK(r->device == "rendered left");
    CHECK(r->exposure_ms == 1.25);
    CHECK(r->gain_db == 4.5);
    CHECK(r->sensor_width == source.cameras()[0].width);
    CHECK(r->note.empty());
    CHECK_FALSE(source.report(source.cameras().size()));
  }
}
