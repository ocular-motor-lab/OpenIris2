// A fixed recording of synthetic eyes, processed offline: the samples file and the analysis events
// it gives must not change while the engine moves to the output store (PLUGINS-SPEC 3.10), one
// step at a time. The expected files are in tests/data/golden/.
//
// After a change that is meant to change the results, rewrite them with
//   OI_UPDATE_GOLDEN=1 build/bin/openiris_tests "processing a fixed recording*"
// and review the difference before committing it.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <random>
#include <sstream>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "openiris/recording.hpp"
#include "openiris/synthetic.hpp"
#include "openiris/tracker.hpp"

using namespace oi;
namespace fs = std::filesystem;
using Json = nlohmann::json;

namespace {

const fs::path kGolden = fs::path(OPENIRIS_SOURCE_DIR) / "tests" / "data" / "golden";

// Columns that depend on the machine and the moment, not on the frames.
const std::vector<std::string> kVarying = {"host_time", "latency"};

// The analysis plugins' events: their messages are data. (Core events name folders and times.)
const std::vector<std::string> kAnalysisSources = {"saccades.velocity", "blinks.status"};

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
std::vector<std::vector<std::string>> events_table(const fs::path& file) {
  std::vector<std::vector<std::string>> out = {{"frame_number", "source", "message"}};
  const auto rows = read_tsv(file);
  for (std::size_t i = 1; i < rows.size(); ++i) {
    const auto& r = rows[i];
    if (r.size() < 4) continue;
    if (std::find(kAnalysisSources.begin(), kAnalysisSources.end(), r[2]) == kAnalysisSources.end()) continue;
    out.push_back({r[1], r[2], r[3]});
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
/// simulated saccade at 0.6 s.
fs::path write_fixed_session(const fs::path& data) {
  const fs::path session = data / "golden";
  fs::create_directories(session);
  SyntheticParams sp;
  sp.frame_rate = 500;
  constexpr int kFrames = 200;
  constexpr double kStart = 0.4;
  FramePool pool(2, sp.width, sp.height);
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
      w.write(frame);
    }
    w.close();
  }
  std::ofstream(session / "golden_samples.json")
      << Json{{"source", {{"eyes", {{"left", {{"camera", 0}}}, {"right", {{"camera", 1}}}}}}}}.dump(2);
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
    t.settings().set("recording.folder", data.string());
    out = t.commands().invoke("processing.run", {{"folder", session.string()}, {"name", "proc"}}).at("folder").get<std::string>();
    REQUIRE(t.wait_until_finished(60.0 * time_scale()));
    t.commands().invoke("tracking.stop");
  }
  const auto samples = samples_table(out / "proc_samples.tsv");
  const auto events = events_table(out / "proc_events.tsv");
  REQUIRE(samples.size() == 201);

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
