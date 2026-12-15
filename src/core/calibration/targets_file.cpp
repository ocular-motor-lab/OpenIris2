#include "openiris/targets_file.hpp"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <map>
#include <sstream>
#include <stdexcept>

namespace oi {

namespace {

/// The most a Fick angle can be from straight ahead: a typo (350 for 3.5) is refused, not fitted.
constexpr double kMostDeg = 90.0;

std::string trimmed(const std::string& s) {
  const auto a = s.find_first_not_of(" \t\r");
  if (a == std::string::npos) return {};
  return s.substr(a, s.find_last_not_of(" \t\r") - a + 1);
}

std::vector<std::string> cells_of(const std::string& line) {
  std::vector<std::string> cells;
  std::size_t from = 0;
  for (;;) {
    const auto tab = line.find('\t', from);
    cells.push_back(trimmed(line.substr(from, tab == std::string::npos ? std::string::npos : tab - from)));
    if (tab == std::string::npos) return cells;
    from = tab + 1;
  }
}

std::string quoted(const std::string& s) { return "\"" + s + "\""; }

}  // namespace

std::optional<Target> TargetsFile::at(std::uint64_t frame_number) const {
  const auto after = std::upper_bound(rows.begin(), rows.end(), frame_number,
                                      [](std::uint64_t n, const Row& r) { return n < r.frame_number; });
  if (after == rows.begin()) return std::nullopt;
  return std::prev(after)->at;
}

TargetsFile TargetsFile::by_position(const std::vector<std::uint64_t>& sets) const {
  if (sets.empty()) throw std::runtime_error(name + ": the file has no frames");
  TargetsFile out;
  out.name = name;
  for (const Row& r : rows) {
    if (r.frame_number > sets.back()) {
      throw std::runtime_error(name + (r.line > 0 ? ", line " + std::to_string(r.line) : std::string()) + ": frame " + std::to_string(r.frame_number) +
                               " is after the file's last frame (" + std::to_string(sets.back()) + "): is this the targets file of this recording?");
    }
    Row at_position = r;
    at_position.frame_number = static_cast<std::uint64_t>(std::lower_bound(sets.begin(), sets.end(), r.frame_number) - sets.begin());
    if (!out.rows.empty() && out.rows.back().frame_number == at_position.frame_number) out.rows.back() = at_position;
    else out.rows.push_back(at_position);
  }
  return out;
}

nlohmann::json TargetsFile::to_json() const {
  nlohmann::json out = nlohmann::json::array();
  for (const Row& r : rows) {
    out.push_back(r.at ? nlohmann::json::array({r.frame_number, r.at->h, r.at->v})
                       : nlohmann::json::array({r.frame_number, nullptr, nullptr}));
  }
  return {{"name", name}, {"rows", std::move(out)}};
}

TargetsFile parse_targets_file(const std::string& text, const std::string& name) {
  TargetsFile file;
  file.name = name;
  std::istringstream in(text);
  std::string line;
  std::size_t number = 0;
  auto fail = [&](const std::string& what) -> void {
    throw std::runtime_error(name + (number > 0 ? ", line " + std::to_string(number) : std::string()) + ": " + what);
  };
  if (!std::getline(in, line)) fail("the file is empty: it needs a header (frame_number, h and v, separated by tabs) and the rows");
  number = 1;
  if (line.rfind("\xEF\xBB\xBF", 0) == 0) line.erase(0, 3);  // a byte order mark an editor wrote
  std::map<std::string, std::size_t> column;
  const std::vector<std::string> header = cells_of(line);
  for (std::size_t i = 0; i < header.size(); ++i) column.emplace(header[i], i);
  for (const char* wanted : {"frame_number", "h", "v"}) {
    if (!column.count(wanted)) {
      fail(std::string("the header has no column ") + quoted(wanted) + ": it needs frame_number, h and v, separated by tabs (it has " +
           quoted(trimmed(line)) + ")");
    }
  }
  while (std::getline(in, line)) {
    ++number;
    if (trimmed(line).empty()) continue;
    const std::vector<std::string> cells = cells_of(line);
    auto cell = [&](const char* which) { return column[which] < cells.size() ? cells[column[which]] : std::string(); };
    TargetsFile::Row row;
    row.line = number;
    const std::string frame = cell("frame_number");
    char* end = nullptr;
    errno = 0;
    const unsigned long long n = std::strtoull(frame.c_str(), &end, 10);
    if (frame.empty() || end == frame.c_str() || *end != '\0' || errno != 0 || frame[0] == '-' || frame[0] == '+') {
      fail("frame_number " + quoted(frame) + " is not a whole number of frames, 0 or more");
    }
    row.frame_number = n;
    auto degrees = [&](const char* which, const std::string& s) {
      char* stop = nullptr;
      const double d = std::strtod(s.c_str(), &stop);
      if (stop == s.c_str() || *stop != '\0' || !std::isfinite(d)) fail(std::string(which) + " " + quoted(s) + " is not a number of degrees");
      if (std::abs(d) > kMostDeg) fail(std::string(which) + " " + quoted(s) + " is more than " + std::to_string(static_cast<int>(kMostDeg)) + "° from straight ahead");
      return d;
    };
    const std::string h = cell("h"), v = cell("v");
    if (h.empty() != v.empty()) fail(std::string(h.empty() ? "v has a value but h has none" : "h has a value but v has none") + ": give both, or neither for no target");
    if (!h.empty()) row.at = Target{degrees("h", h), degrees("v", v)};
    if (!file.rows.empty() && row.frame_number <= file.rows.back().frame_number) {
      fail("frame " + std::to_string(row.frame_number) + " is not after frame " + std::to_string(file.rows.back().frame_number) + " of line " +
           std::to_string(file.rows.back().line) + ": the rows must be in increasing order of frame");
    }
    file.rows.push_back(row);
  }
  number = 0;
  if (file.rows.empty()) fail("the file has a header and no rows");
  if (std::none_of(file.rows.begin(), file.rows.end(), [](const TargetsFile::Row& r) { return r.at.has_value(); })) {
    fail("no row gives a target: every h and v is empty");
  }
  return file;
}

TargetsFile read_targets_file(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) throw std::runtime_error(path.string() + " can't be opened");
  std::ostringstream text;
  text << in.rdbuf();
  return parse_targets_file(text.str(), path.filename().string());
}

}  // namespace oi
