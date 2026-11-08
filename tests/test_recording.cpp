#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <random>
#include <set>
#include <sstream>

#include "openiris/recording.hpp"
#include "openiris/synthetic.hpp"

using namespace oi;
namespace fs = std::filesystem;

namespace {

void remove_folder(const fs::path& p) {
  std::error_code ec;
  fs::remove_all(p, ec);  // a reader still open on Windows mustn't fail the test
}

fs::path temp_folder(const std::string& name) {
  static std::mt19937_64 rng(std::random_device{}());
  fs::path p = fs::temp_directory_path() / ("openiris2-test-" + name + "-" + std::to_string(rng()));
  fs::create_directories(p);
  return p;
}

}  // namespace

TEST_CASE("frame files round-trip losslessly with their info") {
  const fs::path dir = temp_folder("oivid");
  const fs::path file = dir / "cam0.oivid";
  FramePool pool(2, 64, 48);
  SyntheticParams p;
  p.width = 64;
  p.height = 48;
  p.pupil_radius = 8;
  {
    OividWriter w(file, OividHeader{0, 64, 48, FrameRole::Eye});
    for (int i = 0; i < 5; ++i) {
      FrameRef f = pool.acquire();
      f.writable()->resize(64, 48);
      render_synthetic_eye(*f.writable(), synthetic_truth(Eye::Left, i * 0.01, p), 2.0, static_cast<std::uint64_t>(i));
      auto& info = f.writable()->mutable_info();
      info.frame_number = 100 + static_cast<std::uint64_t>(i);
      info.hw_timestamp = i * 0.001;
      info.roi = Rect{10, 20, 64, 48};
      w.write(*f);
    }
  }
  {
  OividReader r(file);
  REQUIRE(r.size() == 5);
  REQUIRE(r.header().max_width == 64);
  FrameRef a = pool.acquire();
  FrameRef b = pool.acquire();
  r.read(3, *a.writable());
  REQUIRE(a->info().frame_number == 103);
  REQUIRE(a->info().roi == Rect{10, 20, 64, 48});
  // Same pixels as a fresh render of frame 3.
  b.writable()->resize(64, 48);
  render_synthetic_eye(*b.writable(), synthetic_truth(Eye::Left, 3 * 0.01, p), 2.0, 3);
  for (int y = 0; y < 48; ++y)
    for (int x = 0; x < 64; ++x) REQUIRE(a->at(x, y) == b->at(x, y));
  }
  remove_folder(dir);
}

TEST_CASE("a frame file cut short by a crash still reads up to the last complete frame") {
  const fs::path dir = temp_folder("crash");
  const fs::path file = dir / "cam0.oivid";
  FramePool pool(1, 32, 32);
  {
    OividWriter w(file, OividHeader{0, 32, 32, FrameRole::Eye});
    for (int i = 0; i < 3; ++i) {
      FrameRef f = pool.acquire();
      f.writable()->resize(32, 32);
      for (int y = 0; y < 32; ++y)
        for (int x = 0; x < 32; ++x) f.writable()->mutable_row(y)[x] = static_cast<std::uint8_t>(x * y + i);
      w.write(*f);
    }
  }
  fs::resize_file(file, fs::file_size(file) - 5);  // the last frame is now incomplete
  {
    OividReader r(file);
    REQUIRE(r.size() == 2);
  }
  remove_folder(dir);
}

TEST_CASE("every sample row has one value per column") {
  Sample s;
  s.frame_number = 7;
  s.eyes[0].tracked = true;
  s.eyes[0].pupil.status = Status::Good;
  s.eyes[0].pupil.cx = 1.5;
  std::string row;
  format_sample_row(s, row);
  std::size_t tabs = 0;
  for (char c : row) tabs += c == '\t' ? 1 : 0;
  REQUIRE(tabs + 1 == sample_columns().size());
  REQUIRE(row.rfind("7\t", 0) == 0);
  REQUIRE(row.find("NaN") != std::string::npos);
}

TEST_CASE("column names are unique") {
  std::set<std::string> names;
  for (const auto& c : sample_columns()) REQUIRE(names.insert(c.name).second);
}
