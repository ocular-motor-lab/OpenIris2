// The eyelink plugin (README.md): EyeLink eye images, folders of JPEGs, read and played in place of the cameras.
// Every folder here is made by the test, tiny and synthetic (64 x 24, two "eyes" of 32 x 24): the left half gray 70, the
// right half gray 190 (so the halves can be told and a flip seen), and a block at x 8 to 15, y 8 to 15 whose gray is
// 20 + 12 k for the k-th picture (so the picture can be told). The vendors' own recordings are not in the repository.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <random>
#include <sstream>

#include <opencv2/core.hpp>
#include <opencv2/imgcodecs.hpp>

#include "eyelink.hpp"
#include "openiris/clock.hpp"
#include "openiris/frame.hpp"
#include "openiris/playback.hpp"
#include "openiris/plugin_loader.hpp"
#include "openiris/tracker.hpp"

using namespace oi;
using namespace oi::eyelink;
namespace fs = std::filesystem;
using Catch::Matchers::ContainsSubstring;
using Catch::Matchers::WithinAbs;

namespace {

constexpr int kWidth = 64, kHeight = 24;

fs::path temp_folder(const std::string& name) {
  static std::mt19937_64 rng(std::random_device{}());
  fs::path p = fs::temp_directory_path() / ("openiris2-test-" + name + "-" + std::to_string(rng()));
  fs::create_directories(p);
  return p;
}

// Picture k, as a JPEG: gray (one channel) or color (three, all equal).
void write_picture(const fs::path& path, int k, bool color, int width = kWidth, int height = kHeight) {
  cv::Mat m(height, width, CV_8UC1, cv::Scalar(70));
  m(cv::Rect(width / 2, 0, width - width / 2, height)).setTo(190);
  m(cv::Rect(8, 8, 8, 8)).setTo(20 + 12 * k);
  cv::Mat out = m;
  if (color) {
    const cv::Mat channels[] = {m, m, m};
    cv::merge(channels, 3, out);
  }
  REQUIRE(cv::imwrite(path.string(), out, {cv::IMWRITE_JPEG_QUALITY, 100}));
}

void write_text(const fs::path& path, const std::string& text) { std::ofstream(path, std::ios::binary) << text; }

// What the macOS leaves beside every file of a USB drive: looks like a picture, is not one.
void write_apple_double(const fs::path& folder, const std::string& of) { write_text(folder / ("._" + of), "not a picture"); }

struct El3Picture {
  int number;
  double ms;
};

// An EyeLink 3 folder: <number>.jpg for each picture (color), and index.csv with their times.
fs::path make_eyelink3(const fs::path& parent, const std::string& name, const std::vector<El3Picture>& pictures, bool with_index = true) {
  const fs::path folder = parent / name;
  fs::create_directories(folder);
  std::string index = "File Name, Time (ms)\n";
  int k = 0;
  for (const auto& p : pictures) {
    write_picture(folder / (std::to_string(p.number) + ".jpg"), k++, true);
    std::ostringstream line;
    line << p.number << ".jpg, " << p.ms << "\n";
    index += line.str();
  }
  if (with_index) write_text(folder / "index.csv", index);
  return folder;
}

struct GlassesPicture {
  std::int64_t counter;
  std::int64_t us;
  std::int64_t second_counter;  // the name's second counter, and its second time (a microsecond after the first)
  std::int64_t second_us;
};

GlassesPicture glasses(std::int64_t counter, std::int64_t us) { return {counter, us, counter, us + 1}; }

// A Glasses folder: sync_<counter>_<time>_<counter>_<time>.jpg for each picture (gray).
fs::path make_glasses(const fs::path& parent, const std::string& name, const std::vector<GlassesPicture>& pictures) {
  const fs::path folder = parent / name;
  fs::create_directories(folder);
  int k = 0;
  for (const auto& p : pictures) {
    write_picture(folder / ("sync_" + std::to_string(p.counter) + "_" + std::to_string(p.us) + "_" + std::to_string(p.second_counter) + "_" +
                            std::to_string(p.second_us) + ".jpg"),
                  k++, false);
  }
  return folder;
}

// The EyeLink 3's, with a picture lost between the 4th and the 6th (number 4): numbers 0 1 2 3 5 6, 2 ms apart (4 ms across the loss).
const std::vector<El3Picture> kEl3 = {{0, 1500}, {1, 1502}, {2, 1504}, {3, 1506}, {5, 1510}, {6, 1512}};
const std::vector<double> kEl3Times = {1.500, 1.502, 1.504, 1.506, 1.510, 1.512};
const std::vector<std::int64_t> kEl3Numbers = {0, 1, 2, 3, 5, 6};
// The Glasses', at 250 Hz, with a picture lost (counter 103).
const std::vector<std::int64_t> kGlassesCounters = {100, 101, 102, 104, 105};
const std::vector<std::int64_t> kGlassesUs = {5000000, 5004000, 5008000, 5016000, 5020000};

std::vector<GlassesPicture> glasses_pictures() {
  std::vector<GlassesPicture> out;
  for (std::size_t i = 0; i < kGlassesCounters.size(); ++i) out.push_back(glasses(kGlassesCounters[i], kGlassesUs[i]));
  return out;
}

// A frame from the source, through a pool as the engine does it.
struct Grabbed {
  FrameInfo info;
  int width = 0, height = 0;
  std::vector<std::uint8_t> pixels;
  [[nodiscard]] int at(int x, int y) const { return pixels[static_cast<std::size_t>(y * width + x)]; }
};

bool try_grab(FrameSource& s, Grabbed& g) {
  FramePool pool(1, 64, 96);
  FrameRef f = pool.acquire();
  REQUIRE(f);
  if (!s.grab(0, *f.writable())) return false;
  g.info = f->info();
  g.width = f->width();
  g.height = f->height();
  g.pixels.clear();
  for (int y = 0; y < f->height(); ++y) g.pixels.insert(g.pixels.end(), f->row(y), f->row(y) + f->width());
  return true;
}

Grabbed grab(FrameSource& s) {
  Grabbed g;
  REQUIRE(try_grab(s, g));
  return g;
}

// Picture k's gray where it is known: the left half, the right half, the block.
void check_picture(const Grabbed& g, int k) {
  INFO("picture " << k);
  REQUIRE(g.width == kWidth);
  REQUIRE(g.height == kHeight);
  CHECK(std::abs(g.at(3, 3) - 70) <= 4);                  // the left half stays on the left: the engine's flip is not the source's
  CHECK(std::abs(g.at(48, 12) - 190) <= 4);               // the right half
  CHECK(std::abs(g.at(11, 11) - (20 + 12 * k)) <= 4);     // the block, at its own place
}

std::vector<std::string> split_tabs(const std::string& line) {
  std::vector<std::string> out;
  std::stringstream ss(line);
  std::string cell;
  while (std::getline(ss, cell, '\t')) out.push_back(cell);
  return out;
}

struct Table {
  std::vector<std::string> header;
  std::vector<std::vector<std::string>> rows;
  [[nodiscard]] int column(const std::string& name) const {
    for (std::size_t i = 0; i < header.size(); ++i) {
      if (header[i] == name) return static_cast<int>(i);
    }
    return -1;
  }
  [[nodiscard]] double number(std::size_t row, const std::string& name) const {
    const int c = column(name);
    REQUIRE(c >= 0);
    return std::stod(rows[row][static_cast<std::size_t>(c)]);
  }
};

Table read_table(const fs::path& path) {
  Table t;
  std::ifstream in(path);
  REQUIRE(in.good());
  std::string line;
  REQUIRE(std::getline(in, line));
  t.header = split_tabs(line);
  while (std::getline(in, line)) t.rows.push_back(split_tabs(line));
  return t;
}

// Removes a folder when the test is over.
struct Cleanup {
  fs::path path;
  ~Cleanup() {
    std::error_code ec;
    fs::remove_all(path, ec);
  }
};

}  // namespace

TEST_CASE("eyelink: an EyeLink 3 folder is read: each picture in order with its own number and time") {
  const Cleanup c{temp_folder("eyelink3")};
  const fs::path folder = make_eyelink3(c.path, "images_261204101208_000", kEl3);
  write_apple_double(folder, "0.jpg");  // the drive's own files are not pictures
  write_apple_double(folder, "index.csv");
  CHECK(is_recording(Device::EyeLink3, folder));
  CHECK_FALSE(is_recording(Device::Glasses, folder));
  const Recording r = read_recording(Device::EyeLink3, folder);
  CHECK(r.device == Device::EyeLink3);
  CHECK(r.name == "images_261204101208_000");
  CHECK(r.timed());
  CHECK(r.width == kWidth);
  CHECK(r.height == kHeight);
  CHECK(r.numbers == kEl3Numbers);
  REQUIRE(r.files.size() == 6);
  REQUIRE(r.times.size() == 6);
  for (std::size_t i = 0; i < 6; ++i) {
    CHECK(r.files[i].filename().string() == std::to_string(kEl3Numbers[i]) + ".jpg");
    CHECK_THAT(r.times[i], WithinAbs(kEl3Times[i], 1e-9));  // the index's milliseconds, in seconds
  }
}

TEST_CASE("eyelink: an EyeLink 3 index is read as written: spaces, case, a BOM, Windows line ends") {
  const Cleanup c{temp_folder("eyelink3-index")};
  const fs::path folder = make_eyelink3(c.path, "run", {{0, 10}, {1, 12}, {2, 14}}, false);
  write_text(folder / "index.csv", "\xEF\xBB\xBF" "file name,time (MS)\r\n0.jpg,10\r\n 1.jpg , 12.5 \r\n\r\n2.jpg,14\r\n");
  CHECK(is_recording(Device::EyeLink3, folder));
  const Recording r = read_recording(Device::EyeLink3, folder);
  REQUIRE(r.times.size() == 3);
  CHECK_THAT(r.times[1], WithinAbs(0.0125, 1e-9));
}

TEST_CASE("eyelink: a Glasses folder is read: the counter is the number, the file name's time is the time") {
  const Cleanup c{temp_folder("glasses")};
  const fs::path folder = make_glasses(c.path, "glasses_run", glasses_pictures());
  write_apple_double(folder, "sync_100_5000000_100_5000001.jpg");
  CHECK(is_recording(Device::Glasses, folder));
  CHECK_FALSE(is_recording(Device::EyeLink3, folder));
  const Recording r = read_recording(Device::Glasses, folder);
  CHECK(r.device == Device::Glasses);
  CHECK(r.timed());
  CHECK(r.width == kWidth);
  CHECK(r.numbers == kGlassesCounters);
  REQUIRE(r.times.size() == 5);
  for (std::size_t i = 0; i < 5; ++i) CHECK_THAT(r.times[i], WithinAbs(static_cast<double>(kGlassesUs[i]) * 1e-6, 1e-12));
  CHECK_THAT(r.pair_difference, WithinAbs(1e-6, 1e-12));  // what the name's two times differ by is kept, to be said
}

TEST_CASE("eyelink: what is not an EyeLink folder is not claimed") {
  const Cleanup c{temp_folder("not-eyelink")};
  const fs::path empty = c.path / "empty";
  fs::create_directories(empty);
  const fs::path other = c.path / "other";
  fs::create_directories(other);
  write_picture(other / "frame0001.jpg", 0, true);
  const fs::path header = make_eyelink3(c.path, "other_header", {{0, 1}, {1, 2}});
  write_text(header / "index.csv", "frame, seconds\n0.jpg, 1\n");
  const fs::path file = c.path / "a.txt";
  write_text(file, "text");
  for (const fs::path& p : {empty, other, header, file, c.path / "missing"}) {
    INFO(p.string());
    for (const Device d : {Device::EyeLink3, Device::Glasses}) {
      CHECK_FALSE(is_recording(d, p));
      CHECK_THROWS_AS(read_recording(d, p), std::runtime_error);
    }
  }
  // Named like EyeLink's folder but with the other device's pictures, or the other way round: not the one the reader is for.
  const fs::path g = make_glasses(c.path, "images_261204101208_000", glasses_pictures());
  CHECK(is_recording(Device::Glasses, g));
  CHECK_FALSE(is_recording(Device::EyeLink3, g));
}

TEST_CASE("eyelink: an EyeLink 3 folder with no index has no times, and is told by EyeLink's own folder name") {
  const Cleanup c{temp_folder("eyelink3-untimed")};
  const fs::path folder = make_eyelink3(c.path, "images_261204101208_000", {{0, 0}, {1, 0}, {2, 0}, {3, 0}}, false);
  CHECK(is_recording(Device::EyeLink3, folder));
  const Recording r = read_recording(Device::EyeLink3, folder);
  CHECK_FALSE(r.timed());
  CHECK(r.numbers == std::vector<std::int64_t>{0, 1, 2, 3});
  const RecordedSession s = read_session(Device::EyeLink3, folder);
  CHECK(s.frame_count == 4);
  // Said where the session is: its frames are placed by a rate, not by times the folder holds.
  REQUIRE(s.events.size() == 1);
  CHECK(s.events[0].position == 0);
  CHECK_THAT(s.events[0].event.message, ContainsSubstring("no frame times"));
  // Another name: pictures numbered like them are not enough.
  const fs::path renamed = make_eyelink3(c.path, "my_pictures", {{0, 0}, {1, 0}}, false);
  CHECK_FALSE(is_recording(Device::EyeLink3, renamed));
  // A picture missing from the numbers is said.
  const fs::path gap = make_eyelink3(c.path, "images_261204101209_000", {{0, 0}, {1, 0}, {3, 0}}, false);
  CHECK_THROWS_WITH(read_recording(Device::EyeLink3, gap), ContainsSubstring("2.jpg is missing"));
}

TEST_CASE("eyelink: an EyeLink 3 index that does not fit the folder is refused, naming the line") {
  const Cleanup c{temp_folder("eyelink3-refused")};
  auto folder = [&](const std::string& name, const std::string& index_lines, int pictures = 3) {
    const fs::path f = make_eyelink3(c.path, name, [&] {
      std::vector<El3Picture> v;
      for (int i = 0; i < pictures; ++i) v.push_back({i, 10.0 * i});
      return v;
    }());
    write_text(f / "index.csv", "File Name, Time (ms)\n" + index_lines);
    return f;
  };
  CHECK_THROWS_WITH(read_recording(Device::EyeLink3, folder("missing", "0.jpg, 0\n1.jpg, 10\n2.jpg, 20\n7.jpg, 70\n")),
                    ContainsSubstring("line 5: 7.jpg is in the index but not in the folder"));
  CHECK_THROWS_WITH(read_recording(Device::EyeLink3, folder("unlisted", "0.jpg, 0\n1.jpg, 10\n")), ContainsSubstring("2.jpg is in the folder but not in index.csv"));
  CHECK_THROWS_WITH(read_recording(Device::EyeLink3, folder("time", "0.jpg, 0\n1.jpg, 10\n2.jpg, 10\n")),
                    ContainsSubstring("line 4: the time of 2.jpg (10 ms) is not after the one before it"));
  CHECK_THROWS_WITH(read_recording(Device::EyeLink3, folder("number", "0.jpg, 0\n2.jpg, 10\n1.jpg, 20\n")), ContainsSubstring("line 4: 1.jpg does not come after"));
  CHECK_THROWS_WITH(read_recording(Device::EyeLink3, folder("twice", "0.jpg, 0\n1.jpg, 10\n1.jpg, 20\n2.jpg, 30\n")), ContainsSubstring("1.jpg is in the index twice"));
  CHECK_THROWS_WITH(read_recording(Device::EyeLink3, folder("text", "0.jpg, 0\n1.jpg, soon\n2.jpg, 20\n")), ContainsSubstring("\"soon\" is not a time in milliseconds"));
  CHECK_THROWS_WITH(read_recording(Device::EyeLink3, folder("name", "0.jpg, 0\nleft.jpg, 10\n2.jpg, 20\n")), ContainsSubstring("\"left.jpg\" is not an EyeLink 3 picture name"));
  CHECK_THROWS_WITH(read_recording(Device::EyeLink3, folder("cells", "0.jpg, 0\n1.jpg\n2.jpg, 20\n")), ContainsSubstring("line 3: expected a file name and a time"));
  CHECK_THROWS_WITH(read_recording(Device::EyeLink3, folder("none", "", 0)), ContainsSubstring("index.csv lists no pictures"));
}

TEST_CASE("eyelink: Glasses names that do not make one picture each are refused, naming the file") {
  const Cleanup c{temp_folder("glasses-refused")};
  auto folder = [&](const std::string& name, std::vector<GlassesPicture> pictures) { return make_glasses(c.path, name, pictures); };
  CHECK_THROWS_WITH(read_recording(Device::Glasses, folder("counters", {glasses(1, 1000), {2, 2000, 3, 2001}})), ContainsSubstring("the name's two counters differ"));
  CHECK_THROWS_WITH(read_recording(Device::Glasses, folder("apart", {glasses(1, 1000), {2, 2000, 2, 7000}})), ContainsSubstring("5.000000 ms apart"));
  CHECK_THROWS_WITH(read_recording(Device::Glasses, folder("time", {glasses(1, 2000), glasses(2, 1000)})), ContainsSubstring("is not after the one before it"));
  CHECK_THROWS_WITH(read_recording(Device::Glasses, folder("twice", {glasses(1, 1000), {1, 2000, 1, 2001}})), ContainsSubstring("the counter 1 is in two pictures"));
  const fs::path stray = folder("stray", {glasses(1, 1000), glasses(2, 2000)});
  write_picture(stray / "snapshot.jpg", 0, false);
  CHECK_THROWS_WITH(read_recording(Device::Glasses, stray), ContainsSubstring("snapshot.jpg is not named like the Glasses' pictures"));
}

TEST_CASE("eyelink: what the engine replays: the folder's name, its count, and the rig the pictures say") {
  const Cleanup c{temp_folder("eyelink-session")};
  const fs::path el3 = make_eyelink3(c.path, "images_261204101208_000", kEl3);
  const fs::path gl = make_glasses(c.path, "glasses_run", glasses_pictures());
  for (const Device d : {Device::EyeLink3, Device::Glasses}) {
    const RecordedSession s = read_session(d, d == Device::EyeLink3 ? el3 : gl);
    INFO(device_info(d).method);
    CHECK_FALSE(s.replays_models);
    CHECK(s.events.empty());  // the folder has times: nothing to say
    const Json rig = s.sidecar.at("settings");
    CHECK(rig.at("rig.cameras") == 1);
    CHECK(rig.at("rig.camera0.sees") == "both eyes");
    CHECK(rig.at("rig.camera0.rotation") == "0");
    CHECK(rig.at("rig.camera0.mirror") == (d == Device::EyeLink3));  // the EyeLink 3's pictures arrive mirrored, the Glasses' do not
    CHECK(rig.size() == 4);  // the lens, the camera's place and the lights are not in the files: the profile's stay
  }
  CHECK(read_session(Device::EyeLink3, el3).name == "images_261204101208_000");
  CHECK(read_session(Device::EyeLink3, el3).frame_count == 6);
  CHECK(read_session(Device::Glasses, gl).frame_count == 5);
}

TEST_CASE("eyelink: the EyeLink 3 source: the pictures whole and in gray, on the device's clock, by its numbers, seekable") {
  const Cleanup c{temp_folder("eyelink3-source")};
  const fs::path folder = make_eyelink3(c.path, "images_261204101208_000", kEl3);
  FrameSourcePtr s = make_source(Device::EyeLink3, folder, false, true);
  const auto cams = s->cameras();
  REQUIRE(cams.size() == 1);
  CHECK(cams[0].role == FrameRole::Eye);
  CHECK(cams[0].width == kWidth);
  CHECK(cams[0].height == kHeight);
  CHECK(cams[0].clock == CameraClock::Hardware);
  CHECK_THAT(cams[0].frame_rate, WithinAbs(5 / 0.012, 1e-6));  // from the times: 6 pictures over 12 ms
  CHECK_FALSE(cams[0].color);
  CHECK(s->capabilities().seekable);
  CHECK(s->capabilities().hardware_timestamps);
  CHECK(s->frame_count() == 6);
  CHECK_FALSE(s->frame_rate_limits().has_value());  // the folder has its times: no rate to state
  // One camera that sees both eyes: the left eye on the picture's left half, as the file's own halves are (before the engine's flip).
  const auto regions = s->eye_mapping();
  CHECK(regions[0].camera == 0);
  CHECK(regions[0].region.x == 0);
  CHECK(regions[0].region.width == kWidth / 2);
  CHECK(regions[0].region.height == kHeight);
  CHECK(regions[1].camera == 0);
  CHECK(regions[1].region.x == kWidth / 2);
  CHECK(regions[1].region.width == kWidth / 2);

  s->start(Pacing::AsFastAsPossible);
  for (int pos = 0; pos < 6; ++pos) {
    const Grabbed g = grab(*s);
    INFO("position " << pos);
    check_picture(g, pos);
    CHECK(g.info.source_position == pos);
    CHECK(g.info.frame_number == static_cast<std::uint64_t>(kEl3Numbers[static_cast<std::size_t>(pos)]));  // reprocessing: the device's own number
    CHECK_THAT(g.info.hw_timestamp, WithinAbs(kEl3Times[static_cast<std::size_t>(pos)], 1e-9));
    CHECK(g.info.host_timestamp == g.info.hw_timestamp);
  }
  Grabbed end;
  CHECK_FALSE(try_grab(*s, end));  // the end: not looping
  s->stop();

  s->start(Pacing::AsFastAsPossible);
  for (const std::int64_t pos : {4, 1, 5, 0, 3}) {
    s->seek(pos);
    const Grabbed g = grab(*s);
    INFO("seek " << pos);
    CHECK(g.info.source_position == pos);
    check_picture(g, static_cast<int>(pos));
  }
  // Paused: the same picture again and again.
  s->seek(2);
  s->set_paused(true);
  CHECK(s->paused());
  const Grabbed a = grab(*s);
  const Grabbed b = grab(*s);
  CHECK(a.info.source_position == 2);
  CHECK(b.info.source_position == 2);
  CHECK(a.pixels == b.pixels);
  s->set_paused(false);
  s->stop();

  // Not reprocessing: numbered as delivered, from 0, and on the host's clock for the host's time.
  FrameSourcePtr live = make_source(Device::EyeLink3, folder, false, false);
  live->start(Pacing::AsFastAsPossible);
  for (int pos = 0; pos < 6; ++pos) {
    const Grabbed g = grab(*live);
    CHECK(g.info.frame_number == static_cast<std::uint64_t>(pos));
    CHECK_THAT(g.info.hw_timestamp, WithinAbs(kEl3Times[static_cast<std::size_t>(pos)], 1e-9));  // the device's time stays the time
  }
  live->stop();

  // Looping: after the last, the first again.
  FrameSourcePtr loop = make_source(Device::EyeLink3, folder, true, true);
  loop->start(Pacing::AsFastAsPossible);
  for (int i = 0; i < 8; ++i) CHECK(grab(*loop).info.source_position == i % 6);
  loop->stop();
}

TEST_CASE("eyelink: the Glasses source: gray pictures on the device's clock, by its counters") {
  const Cleanup c{temp_folder("glasses-source")};
  const fs::path folder = make_glasses(c.path, "glasses_run", glasses_pictures());
  FrameSourcePtr s = make_source(Device::Glasses, folder, false, true);
  const auto cams = s->cameras();
  REQUIRE(cams.size() == 1);
  CHECK(cams[0].clock == CameraClock::Hardware);
  CHECK_THAT(cams[0].frame_rate, WithinAbs(4 / 0.020, 1e-6));
  s->start(Pacing::AsFastAsPossible);
  for (int pos = 0; pos < 5; ++pos) {
    const Grabbed g = grab(*s);
    INFO("position " << pos);
    check_picture(g, pos);
    CHECK(g.info.frame_number == static_cast<std::uint64_t>(kGlassesCounters[static_cast<std::size_t>(pos)]));
    CHECK_THAT(g.info.hw_timestamp, WithinAbs(static_cast<double>(kGlassesUs[static_cast<std::size_t>(pos)]) * 1e-6, 1e-12));
  }
  s->stop();
}

TEST_CASE("eyelink: a picture that is not the first's size stops the source, saying which") {
  const Cleanup c{temp_folder("eyelink3-size")};
  const fs::path folder = make_eyelink3(c.path, "run", {{0, 0}, {1, 2}, {2, 4}});
  write_picture(folder / "2.jpg", 2, true, 48);  // not 64 wide
  FrameSourcePtr s = make_source(Device::EyeLink3, folder, false, true);
  s->start(Pacing::AsFastAsPossible);
  grab(*s);
  grab(*s);
  Grabbed g;
  CHECK_THROWS_WITH(try_grab(*s, g), ContainsSubstring("2.jpg: a picture of 48 x 24"));
  s->stop();
}

TEST_CASE("eyelink: opened in place of the cameras and reprocessed: each device's own reader, rig and times in the samples") {
  load_plugins();
  const Cleanup c{temp_folder("eyelink-engine")};
  const fs::path el3 = make_eyelink3(c.path, "images_261204101208_000", kEl3);
  const fs::path gl = make_glasses(c.path, "glasses_run", glasses_pictures());
  const fs::path data = c.path / "sessions";
  fs::create_directories(data);
  for (const Device d : {Device::EyeLink3, Device::Glasses}) {
    INFO(device_info(d).method);
    const fs::path folder = d == Device::EyeLink3 ? el3 : gl;
    const std::string kind = std::string("eyelink.cameras.") + device_info(d).method;
    Tracker t;
    REQUIRE(t.settings().set("recording.folder", data.string()).empty());
    t.set_steps({{"frameset", Json::array()}, {"eye", Json::array()}, {"calibration", Json::array()}, {"analysis", Json::array()}});
    const Json profile_mirror = t.commands().invoke("settings.get", {{"path", "rig.camera0.mirror"}});
    t.commands().invoke("playback.open", {{"path", folder.string()}});
    const Json pb = t.playback();
    CHECK(pb["kind"] == kind);
    CHECK(pb["title"] == device_info(d).title);
    CHECK(pb["session"] == folder.filename().string());
    CHECK(t.plugin_problems().empty());
    // The file's rig is the session's while it is open: the EyeLink 3's mirror, the Glasses' none.
    CHECK(t.commands().invoke("settings.get", {{"path", "rig.cameras"}}) == 1);
    CHECK(t.commands().invoke("settings.get", {{"path", "rig.camera0.sees"}}) == "both eyes");
    CHECK(t.commands().invoke("settings.get", {{"path", "rig.camera0.mirror"}}) == (d == Device::EyeLink3));
    const std::string name = std::string("again_") + device_info(d).method;
    const std::string out = t.commands().invoke("processing.run", {{"name", name}}).at("folder").get<std::string>();
    REQUIRE(t.wait_until_finished(30.0));
    t.commands().invoke("tracking.stop");

    // One sample per picture, numbered as the engine numbers its frame sets (0, 1, 2 …), on the device's own clock from the first.
    const Table samples = read_table(fs::path(out) / (name + "_samples.tsv"));
    const auto& numbers = d == Device::EyeLink3 ? kEl3Numbers : kGlassesCounters;
    const std::vector<double> times = [&] {
      std::vector<double> v;
      for (std::size_t i = 0; i < numbers.size(); ++i) {
        v.push_back(d == Device::EyeLink3 ? kEl3Times[i] : static_cast<double>(kGlassesUs[i]) * 1e-6);
      }
      return v;
    }();
    REQUIRE(samples.rows.size() == numbers.size());
    for (std::size_t i = 0; i < numbers.size(); ++i) {
      INFO("sample " << i);
      CHECK(samples.number(i, "frame_number") == static_cast<double>(i));
      CHECK_THAT(samples.number(i, "time"), WithinAbs(times[i] - times[0], 1e-6));
    }
    // The device's own numbers reach the engine: the one picture the device lost (EyeLink 3 number 4, Glasses counter 103) is said as lost
    // by the camera, in the session's log, not hidden by the sets' own numbering.
    std::ifstream log_in(fs::path(out) / (name + "_log.jsonl"));
    const std::string log((std::istreambuf_iterator<char>(log_in)), std::istreambuf_iterator<char>());
    CHECK(log.find("1 lost by the cameras") != std::string::npos);
    std::ifstream side_in(fs::path(out) / (name + "_samples.json"));
    const Json side = Json::parse(side_in);
    CHECK(side["derived_from"]["kind"] == kind);
    CHECK(side["derived_from"]["title"] == device_info(d).title);
    // Closed: the profile's own rig again.
    t.commands().invoke("playback.close");
    CHECK(t.commands().invoke("settings.get", {{"path", "rig.camera0.mirror"}}) == profile_mirror);
  }
}

TEST_CASE("eyelink: a folder with no times starts only with a frame rate stated, and the frames follow it") {
  load_plugins();
  const Cleanup c{temp_folder("eyelink-untimed-engine")};
  const fs::path folder = make_eyelink3(c.path, "images_261204101208_000", {{0, 0}, {1, 0}, {2, 0}, {3, 0}}, false);
  const fs::path data = c.path / "sessions";
  fs::create_directories(data);
  Tracker t;
  REQUIRE(t.settings().set("recording.folder", data.string()).empty());
  t.set_steps({{"frameset", Json::array()}, {"eye", Json::array()}, {"calibration", Json::array()}, {"analysis", Json::array()}});
  t.commands().invoke("playback.open", {{"path", folder.string()}});
  const std::string rate = "source.eyelink.cameras.eyelink3.frame_rate";
  CHECK(t.commands().invoke("settings.get", {{"path", rate}}) == 0);  // none stated
  // Not started: no rate was given, and the message says which setting to set.
  try {
    t.commands().invoke("processing.run", {{"name", "none"}});
    t.wait_until_finished(5.0);
    FAIL("a folder with no times started with no rate stated");
  } catch (const std::exception& e) {
    CHECK_THAT(std::string(e.what()), ContainsSubstring("frame_rate"));
  }
  REQUIRE(t.settings().set(rate, 400.0).empty());
  const std::string out = t.commands().invoke("processing.run", {{"name", "stated"}}).at("folder").get<std::string>();
  REQUIRE(t.wait_until_finished(30.0));
  t.commands().invoke("tracking.stop");
  const Table samples = read_table(fs::path(out) / "stated_samples.tsv");
  REQUIRE(samples.rows.size() == 4);
  for (std::size_t i = 0; i < 4; ++i) CHECK_THAT(samples.number(i, "time"), WithinAbs(static_cast<double>(i) / 400.0, 1e-6));
  // The session's log says the times are the person's, not the camera's.
  std::ifstream log(fs::path(out) / "stated_log.jsonl");
  const std::string text((std::istreambuf_iterator<char>(log)), std::istreambuf_iterator<char>());
  CHECK(text.find("no frame times") != std::string::npos);
  t.commands().invoke("playback.close");
}

TEST_CASE("eyelink: its profiles are the plugin's, on the standard cameras, with the device's own picture size and the same scale at the eye") {
  load_plugins();
  const Cleanup c{temp_folder("eyelink-profiles")};
  const fs::path data = c.path / "sessions";
  fs::create_directories(data);
  struct Profile {
    const char* name;
    Device device;
    int width, height;
    double rate;  // the device's own rate, Hz
  };
  for (const Profile& p : {Profile{"EyeLink 3", Device::EyeLink3, 1024, 384, 500.0}, Profile{"EyeLink Glasses", Device::Glasses, 640, 240, 250.0}}) {
    INFO(p.name);
    Tracker t;
    REQUIRE(t.settings().set("recording.folder", data.string()).empty());
    REQUIRE(t.load_profile(p.name).empty());
    REQUIRE(t.plugin_problems().empty());
    // Listed under the plugin that brings it, and no plugin's component is in it: a profile can't name a file reader, so the
    // source is the cameras that stand in for the file (the standard ones, as the Standard IR profiles).
    bool listed = false;
    for (const auto& listing : t.commands().invoke("profile.list")) {
      if (listing["name"] == p.name) {
        listed = true;
        CHECK(listing.value("plugin", "") == "eyelink");
        CHECK(listing.value("video_only", false));  // the pictures exist only as saved files: Start is refused (D617)
      }
    }
    CHECK(listed);
    CHECK(t.commands().invoke("profile.status").at("video_only").get<bool>());
    CHECK_THROWS_WITH(t.commands().invoke("tracking.start", {{"pacing", "real_time"}}), ContainsSubstring("can only play files"));
    CHECK(t.state() == State::Idle);
    REQUIRE(t.source());
    CHECK(t.source()->id() == "oi.cameras.standard");
    const auto get = [&](const char* path) { return t.commands().invoke("settings.get", {{"path", path}}); };
    // The rig's sensor is the device's picture; its rate the device's; one camera that sees both eyes.
    CHECK(get("rig.camera0.sensor_width") == p.width);
    CHECK(get("rig.camera0.sensor_height") == p.height);
    CHECK(get("source.cameras.standard.camera0.size.width") == p.width);
    CHECK(get("source.cameras.standard.camera0.size.height") == p.height);
    CHECK_THAT(get("source.cameras.standard.frame_rate").get<double>(), WithinAbs(p.rate, 1e-9));
    CHECK(get("rig.cameras") == 1);
    CHECK(get("rig.camera0.sees") == "both eyes");
    CHECK(get("rig.camera0.mirror") == (p.device == Device::EyeLink3));  // the device's, as its reader sets it on opening a folder (below)
    CHECK(get("rig.lights") == 0);
    // The scale at the eye, from the camera's distance and its lens, is the one the README states (0.094 mm per pixel, the iris's
    // 11.7 mm over its 125 px in the examples): the same for both devices, whatever the distance.
    const double x = get("rig.camera0.x").get<double>(), y = get("rig.camera0.y").get<double>(), z = get("rig.camera0.z").get<double>();
    const double mm_per_pixel = std::sqrt(x * x + y * y + z * z) / get("rig.camera0.focal_px").get<double>();
    CHECK_THAT(mm_per_pixel, WithinAbs(0.094, 0.001));

    // A folder of pictures at the device's size, opened with the profile in use: the file's rig (mirror) comes, the profile's lens stays,
    // and the pictures are the sensor's size. Processing it runs the profile's own steps.
    const fs::path folder = c.path / (std::string("pictures_") + device_info(p.device).method);
    fs::create_directories(folder);
    std::string index = "File Name, Time (ms)\n";
    for (int k = 0; k < 6; ++k) {
      if (p.device == Device::EyeLink3) {
        write_picture(folder / (std::to_string(k) + ".jpg"), k, true, p.width, p.height);
        index += std::to_string(k) + ".jpg, " + std::to_string(2 * k) + "\n";
      } else {
        const std::int64_t us = 4000 * k;
        write_picture(folder / ("sync_" + std::to_string(k) + "_" + std::to_string(us) + "_" + std::to_string(k) + "_" + std::to_string(us) + ".jpg"),
                      k, false, p.width, p.height);
      }
    }
    if (p.device == Device::EyeLink3) write_text(folder / "index.csv", index);
    const Json focal = get("rig.camera0.focal_px");
    t.commands().invoke("playback.open", {{"path", folder.string()}});
    REQUIRE(t.source());
    CHECK(t.source()->cameras()[0].width == p.width);
    CHECK(t.source()->cameras()[0].height == p.height);
    CHECK(get("rig.camera0.sensor_width") == p.width);  // the profile's, the same as the pictures
    CHECK(get("rig.camera0.focal_px") == focal);        // the files hold no lens: the profile's stays
    CHECK(get("rig.camera0.mirror") == (p.device == Device::EyeLink3));  // what the file says: the profile's agrees
    CHECK(t.current_profile() == p.name);
    const std::string name = std::string("again_") + device_info(p.device).method;
    const std::string out = t.commands().invoke("processing.run", {{"name", name}}).at("folder").get<std::string>();
    REQUIRE(t.wait_until_finished(60.0));
    t.commands().invoke("tracking.stop");
    const Table samples = read_table(fs::path(out) / (name + "_samples.tsv"));
    CHECK(samples.rows.size() == 6);
    t.commands().invoke("playback.close");
    CHECK(get("rig.camera0.mirror") == (p.device == Device::EyeLink3));  // the profile's own again
    CHECK(get("rig.camera0.focal_px") == focal);
  }
}
