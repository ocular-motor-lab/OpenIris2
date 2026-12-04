// A targets file (PLUGINS-SPEC 8.8.3, docs/file-formats.md), on its own: what it says about where the target was, frame by frame, and
// what it refuses, each with a message that says what is wrong and where.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <filesystem>
#include <fstream>
#include <random>

#include "openiris/targets_file.hpp"

using namespace oi;
using Catch::Matchers::ContainsSubstring;
namespace fs = std::filesystem;
using Json = nlohmann::json;

namespace {

/// The refusal a text gets: its message, or a failure when it is read.
std::string refused(const std::string& text) {
  try {
    (void)parse_targets_file(text, "t.tsv");
  } catch (const std::runtime_error& e) {
    return e.what();
  }
  FAIL("the file was read");
  return {};
}

const char* kTwoTrials = "frame_number\th\tv\n4\t3.5\t0\n759\t\t\n780\t-2.3\t2.3\n1538\t\t\n";

}  // namespace

TEST_CASE("a targets file: a row holds until the next, empty is no target, and before the first there is none") {
  const TargetsFile f = parse_targets_file(kTwoTrials, "t.tsv");
  REQUIRE(f.rows.size() == 4);
  CHECK(f.name == "t.tsv");
  CHECK_FALSE(f.at(0));
  CHECK_FALSE(f.at(3));
  REQUIRE(f.at(4));
  CHECK(f.at(4)->h == 3.5);
  CHECK(f.at(4)->v == 0.0);
  CHECK(f.at(758)->h == 3.5);  // held to the frame before the next row
  CHECK_FALSE(f.at(759));      // the row that shows none
  CHECK_FALSE(f.at(779));
  CHECK(f.at(780)->h == -2.3);
  CHECK(f.at(780)->v == 2.3);
  CHECK_FALSE(f.at(1538));     // the last row shows none, to the end
  CHECK_FALSE(f.at(100000));
  // Where each row came from, for messages.
  CHECK(f.rows[0].line == 2);
  CHECK(f.rows[3].line == 5);
  // As the calibration record keeps it.
  const Json j = f.to_json();
  CHECK(j["name"] == "t.tsv");
  CHECK(j["rows"].size() == 4);
  CHECK(j["rows"][0] == Json::array({4, 3.5, 0.0}));
  CHECK(j["rows"][1] == Json::array({759, nullptr, nullptr}));
}

TEST_CASE("a targets file is read as people write them: any column order, other columns left, CRLF, a byte order mark, blank lines") {
  const TargetsFile f = parse_targets_file("\xEF\xBB\xBFnote\tv\th\tframe_number\r\nx\t1.5\t-2.5\t10\r\n\r\ny\t\t\t20\r\n", "t.tsv");
  REQUIRE(f.rows.size() == 2);
  CHECK(f.rows[0].frame_number == 10);
  CHECK(f.at(10)->h == -2.5);
  CHECK(f.at(10)->v == 1.5);
  CHECK_FALSE(f.at(20));
  // A row that stops after the frame number has no target, as an empty h and v do.
  const TargetsFile g = parse_targets_file("frame_number\th\tv\n5\t1\t1\n9\n", "t.tsv");
  CHECK_FALSE(g.at(9));
}

TEST_CASE("a targets file that is not one is refused, with where and why") {
  // The header.
  CHECK_THAT(refused(""), ContainsSubstring("t.tsv: the file is empty"));
  CHECK_THAT(refused("frame\th\tv\n1\t1\t1\n"), ContainsSubstring("t.tsv, line 1: the header has no column \"frame_number\""));
  CHECK_THAT(refused("frame_number\th\n1\t1\n"), ContainsSubstring("no column \"v\""));
  // A row's frame.
  CHECK_THAT(refused("frame_number\th\tv\n12.5\t1\t1\n"), ContainsSubstring("line 2: frame_number \"12.5\" is not a whole number of frames"));
  CHECK_THAT(refused("frame_number\th\tv\n-3\t1\t1\n"), ContainsSubstring("frame_number \"-3\" is not a whole number"));
  CHECK_THAT(refused("frame_number\th\tv\nabc\t1\t1\n"), ContainsSubstring("frame_number \"abc\""));
  CHECK_THAT(refused("frame_number\th\tv\n\t1\t1\n"), ContainsSubstring("frame_number \"\""));
  // Its angles.
  CHECK_THAT(refused("frame_number\th\tv\n1\t1\t1\n2\t1,5\t1\n"), ContainsSubstring("line 3: h \"1,5\" is not a number of degrees"));
  CHECK_THAT(refused("frame_number\th\tv\n1\t1\tx\n"), ContainsSubstring("v \"x\" is not a number of degrees"));
  CHECK_THAT(refused("frame_number\th\tv\n1\tnan\t1\n"), ContainsSubstring("h \"nan\" is not a number of degrees"));
  CHECK_THAT(refused("frame_number\th\tv\n1\t350\t1\n"), ContainsSubstring("h \"350\" is more than 90° from straight ahead"));
  CHECK_THAT(refused("frame_number\th\tv\n1\t1\t1\n2\t3\t\n"), ContainsSubstring("line 3: h has a value but v has none"));
  CHECK_THAT(refused("frame_number\th\tv\n1\t\t3\n"), ContainsSubstring("v has a value but h has none"));
  // The rows' order.
  CHECK_THAT(refused("frame_number\th\tv\n10\t1\t1\n10\t\t\n"), ContainsSubstring("line 3: frame 10 is not after frame 10 of line 2: the rows must be in increasing order"));
  CHECK_THAT(refused("frame_number\th\tv\n10\t1\t1\n5\t\t\n"), ContainsSubstring("frame 5 is not after frame 10"));
  // Nothing to calibrate on.
  CHECK_THAT(refused("frame_number\th\tv\n"), ContainsSubstring("a header and no rows"));
  CHECK_THAT(refused("frame_number\th\tv\n1\t\t\n9\t\t\n"), ContainsSubstring("no row gives a target"));
}

TEST_CASE("a targets file's rows are placed on a recording's frame sets by their numbers, as its marks are") {
  // Sets 10, 12, 13, 17, 20 at positions 0 to 4: the recorder dropped sets 11, 14 to 16, 18 and 19.
  const std::vector<std::uint64_t> sets{10, 12, 13, 17, 20};
  const TargetsFile f = parse_targets_file("frame_number\th\tv\n11\t2.5\t-1\n17\t\t\n20\t-2\t3\n", "t.tsv");
  const TargetsFile p = f.by_position(sets);
  REQUIRE(p.rows.size() == 3);
  CHECK(p.name == "t.tsv");
  CHECK(p.rows[0].frame_number == 1);  // set 11 was dropped: the next recorded, set 12 at position 1
  CHECK(p.rows[1].frame_number == 3);
  CHECK(p.rows[2].frame_number == 4);
  CHECK(p.rows[0].line == 2);  // the line it came from is kept
  CHECK_FALSE(p.at(0));
  REQUIRE(p.at(1));
  CHECK(p.at(1)->h == 2.5);
  CHECK(p.at(2)->h == 2.5);
  CHECK_FALSE(p.at(3));
  CHECK(p.at(4)->h == -2.0);
  // Two rows on one position: the later holds (sets 18 and 19 were both dropped, so both are position 4).
  const TargetsFile twice = parse_targets_file("frame_number\th\tv\n18\t1\t1\n19\t3\t3\n", "t.tsv").by_position(sets);
  REQUIRE(twice.rows.size() == 1);
  CHECK(twice.at(4)->h == 3.0);
  // A plain video: the positions are the numbers.
  const TargetsFile plain = parse_targets_file("frame_number\th\tv\n4\t3.5\t0\n", "t.tsv").by_position({0, 1, 2, 3, 4, 5});
  CHECK(plain.rows[0].frame_number == 4);
}

TEST_CASE("a targets file with a row after the file's last frame is refused, the line named") {
  const TargetsFile f = parse_targets_file(kTwoTrials, "t.tsv");
  std::vector<std::uint64_t> sets(1539);
  for (std::size_t i = 0; i < sets.size(); ++i) sets[i] = i;
  CHECK_NOTHROW(f.by_position(sets));  // the last row is frame 1538: the file's last frame
  sets.pop_back();
  try {
    (void)f.by_position(sets);
    FAIL("a row after the last frame was accepted");
  } catch (const std::runtime_error& e) {
    CHECK_THAT(e.what(), ContainsSubstring("t.tsv, line 5: frame 1538 is after the file's last frame (1537)"));
  }
  CHECK_THROWS(f.by_position({}));
}

TEST_CASE("a targets file is read from a path: named by its file name, and a path that isn't there is refused") {
  static std::mt19937_64 rng(std::random_device{}());
  const fs::path folder = fs::temp_directory_path() / ("openiris2-test-targets-" + std::to_string(rng()));
  fs::create_directories(folder);
  const fs::path file = folder / "session-targets.tsv";
  {
    std::ofstream out(file, std::ios::binary);
    out << kTwoTrials;
  }
  const TargetsFile f = read_targets_file(file);
  CHECK(f.name == "session-targets.tsv");
  CHECK(f.rows.size() == 4);
  try {
    (void)read_targets_file(folder / "nowhere.tsv");
    FAIL("a file that is not there was read");
  } catch (const std::runtime_error& e) {
    CHECK_THAT(e.what(), ContainsSubstring("nowhere.tsv can't be opened"));
  }
  std::error_code ec;
  fs::remove_all(folder, ec);
}
