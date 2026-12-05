// Reading an EyeLink folder of JPEGs (README.md): which device's it is, the order of its pictures, each one's
// number and time. The EyeLink 3's times are in `index.csv` (milliseconds); the Glasses' are in each file's name
// (microseconds). A folder the engine is asked to open that is neither is refused with what is missing.
#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <set>
#include <stdexcept>

#include <opencv2/core.hpp>
#include <opencv2/imgcodecs.hpp>

#include "eyelink.hpp"
#include "openiris/rig.hpp"
#include "openiris/sample.hpp"

namespace oi::eyelink {

namespace fs = std::filesystem;

namespace {

constexpr DeviceInfo kEyeLink3 = {"eyelink3", "EyeLink 3 eye images", "EyeLink 3 eye cameras", true};
constexpr DeviceInfo kGlasses = {"glasses", "EyeLink Glasses eye images", "EyeLink Glasses eye cameras", false};

std::string lower(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return s;
}
std::string trim(const std::string& s) {
  std::size_t a = 0, b = s.size();
  while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
  while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
  return s.substr(a, b - a);
}

// A name that begins with a dot is the system's, not a picture: the AppleDouble `._0.jpg` that macOS leaves beside every file
// on a USB drive looks like a JPEG and is not one.
bool hidden(const std::string& name) { return !name.empty() && name[0] == '.'; }
bool is_jpeg(const std::string& name) {
  const std::string l = lower(name);
  return l.size() > 4 && (l.compare(l.size() - 4, 4, ".jpg") == 0 || (l.size() > 5 && l.compare(l.size() - 5, 5, ".jpeg") == 0));
}

// Every file of the folder that is not hidden, by name.
std::vector<std::string> list_files(const fs::path& folder) {
  std::vector<std::string> out;
  std::error_code ec;
  for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
    const std::string name = it->path().filename().string();
    if (hidden(name)) continue;
    std::error_code e2;
    if (it->is_regular_file(e2)) out.push_back(name);
  }
  return out;
}

std::string folder_name(const fs::path& folder) {
  const fs::path p = folder.lexically_normal();
  return (p.filename().empty() ? p.parent_path().filename() : p.filename()).string();
}

bool all_digits(const std::string& s) { return !s.empty() && std::all_of(s.begin(), s.end(), [](unsigned char c) { return std::isdigit(c); }); }

bool to_int(const std::string& s, std::int64_t& out) {
  const char* b = s.data();
  const char* e = b + s.size();
  const auto r = std::from_chars(b, e, out);
  return r.ec == std::errc() && r.ptr == e;
}

// --- The EyeLink 3 ---

// The first line of index.csv: "File Name, Time (ms)", whatever the spaces and the case, and a BOM.
bool index_header(std::string line) {
  if (line.size() >= 3 && static_cast<unsigned char>(line[0]) == 0xEF && static_cast<unsigned char>(line[1]) == 0xBB && static_cast<unsigned char>(line[2]) == 0xBF) {
    line.erase(0, 3);
  }
  const std::size_t comma = line.find(',');
  if (comma == std::string::npos) return false;
  return lower(trim(line.substr(0, comma))) == "file name" && lower(trim(line.substr(comma + 1))) == "time (ms)";
}

// "images_261204101208_000": EyeLink's folder for a run of eye images (twelve digits, the time as yymmddHHMMSS, and the segment).
bool images_folder_name(const std::string& name) {
  static const std::string kHead = "images_";
  if (name.size() != kHead.size() + 12 + 1 + 3 || name.compare(0, kHead.size(), kHead) != 0) return false;
  return all_digits(name.substr(kHead.size(), 12)) && name[kHead.size() + 12] == '_' && all_digits(name.substr(kHead.size() + 13));
}

// "<digits>.jpg": the EyeLink 3's name for picture n.
bool numbered_name(const std::string& name, std::int64_t& n) {
  const std::string l = lower(name);
  if (l.size() < 5 || l.compare(l.size() - 4, 4, ".jpg") != 0) return false;
  const std::string stem = l.substr(0, l.size() - 4);
  return all_digits(stem) && stem.size() < 18 && to_int(stem, n);
}

bool is_eyelink3(const fs::path& folder) {
  std::error_code ec;
  if (!fs::is_directory(folder, ec)) return false;
  const fs::path index = folder / "index.csv";
  if (fs::is_regular_file(index, ec)) {
    std::ifstream in(index);
    std::string line;
    return std::getline(in, line) && index_header(line);
  }
  // No index: by EyeLink's own folder name and a first picture.
  return images_folder_name(folder_name(folder)) && fs::is_regular_file(folder / "0.jpg", ec);
}

Recording read_eyelink3(const fs::path& folder) {
  std::error_code ec;
  if (!is_eyelink3(folder)) {
    throw std::runtime_error(folder.string() + ": not EyeLink 3 eye images (a folder with an index.csv headed \"File Name, Time (ms)\" and the pictures 0.jpg, 1.jpg …)");
  }
  Recording rec;
  rec.device = Device::EyeLink3;
  rec.folder = folder;
  rec.name = folder_name(folder);
  const std::vector<std::string> present = list_files(folder);
  const std::set<std::string> names(present.begin(), present.end());
  const fs::path index = folder / "index.csv";
  if (fs::is_regular_file(index, ec)) {
    std::ifstream in(index);
    std::string line;
    std::getline(in, line);  // the header, checked
    int line_no = 1;
    std::set<std::string> listed;
    double previous_time = 0;
    while (std::getline(in, line)) {
      ++line_no;
      if (!line.empty() && line.back() == '\r') line.pop_back();
      if (trim(line).empty()) continue;
      const std::string where = "index.csv line " + std::to_string(line_no) + ": ";
      const std::size_t comma = line.find(',');
      if (comma == std::string::npos || line.find(',', comma + 1) != std::string::npos) throw std::runtime_error(where + "expected a file name and a time in milliseconds, \"" + line + "\"");
      const std::string file = trim(line.substr(0, comma));
      const std::string text = trim(line.substr(comma + 1));
      std::int64_t n = 0;
      if (!numbered_name(file, n)) throw std::runtime_error(where + "\"" + file + "\" is not an EyeLink 3 picture name (0.jpg, 1.jpg …)");
      char* end = nullptr;
      const double ms = std::strtod(text.c_str(), &end);
      if (text.empty() || end != text.c_str() + text.size() || !std::isfinite(ms)) throw std::runtime_error(where + "\"" + text + "\" is not a time in milliseconds");
      if (names.count(file) == 0) throw std::runtime_error(where + file + " is in the index but not in the folder");
      if (!listed.insert(file).second) throw std::runtime_error(where + file + " is in the index twice");
      if (!rec.numbers.empty() && n <= rec.numbers.back()) throw std::runtime_error(where + file + " does not come after the picture before it");
      if (!rec.times.empty() && ms / 1000.0 <= previous_time) {
        throw std::runtime_error(where + "the time of " + file + " (" + text + " ms) is not after the one before it");
      }
      previous_time = ms / 1000.0;
      rec.files.push_back(folder / file);
      rec.numbers.push_back(n);
      rec.times.push_back(previous_time);
    }
    if (rec.files.empty()) throw std::runtime_error("index.csv lists no pictures");
    for (const std::string& name : present) {
      if (is_jpeg(name) && listed.count(name) == 0) {
        throw std::runtime_error(name + " is in the folder but not in index.csv (so it has no time)");
      }
    }
  } else {
    // No times: the pictures 0.jpg to n-1.jpg, placed by a rate the person states.
    std::vector<std::int64_t> found;
    for (const std::string& name : present) {
      if (!is_jpeg(name)) continue;
      std::int64_t n = 0;
      if (!numbered_name(name, n)) throw std::runtime_error(name + " is not an EyeLink 3 picture name (0.jpg, 1.jpg …)");
      found.push_back(n);
    }
    std::sort(found.begin(), found.end());
    if (found.empty()) throw std::runtime_error("no pictures in " + folder.string());
    for (std::size_t i = 0; i < found.size(); ++i) {
      if (found[i] != static_cast<std::int64_t>(i)) throw std::runtime_error("the pictures are numbered 0 to " + std::to_string(found.back()) + " but " + std::to_string(i) + ".jpg is missing");
    }
    for (std::int64_t n : found) {
      rec.files.push_back(folder / (std::to_string(n) + ".jpg"));
      rec.numbers.push_back(n);
    }
  }
  return rec;
}

// --- The Glasses ---

struct GlassesName {
  std::int64_t counter = 0, time = 0, counter2 = 0, time2 = 0;
};

// "sync_<counter>_<time>_<counter>_<time>.jpg": a counter and a time in microseconds, twice.
bool glasses_name(const std::string& name, GlassesName& out) {
  const std::string l = lower(name);
  if (l.size() < 5 || l.compare(0, 5, "sync_") != 0 || l.compare(l.size() - 4, 4, ".jpg") != 0) return false;
  const std::string body = l.substr(5, l.size() - 9);
  std::vector<std::string> parts;
  std::size_t from = 0;
  for (;;) {
    const std::size_t at = body.find('_', from);
    parts.push_back(body.substr(from, at == std::string::npos ? std::string::npos : at - from));
    if (at == std::string::npos) break;
    from = at + 1;
  }
  if (parts.size() != 4) return false;
  for (const auto& p : parts) {
    if (!all_digits(p) || p.size() > 18) return false;
  }
  return to_int(parts[0], out.counter) && to_int(parts[1], out.time) && to_int(parts[2], out.counter2) && to_int(parts[3], out.time2);
}

bool is_glasses(const fs::path& folder) {
  std::error_code ec;
  if (!fs::is_directory(folder, ec)) return false;
  // One picture named like the Glasses' is enough, wherever the system lists it (a stray one is then refused by name, in read_recording):
  // cheap, the first match ends the search.
  for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
    const std::string name = it->path().filename().string();
    if (hidden(name) || !is_jpeg(name)) continue;
    GlassesName n;
    if (glasses_name(name, n)) return true;
  }
  return false;
}

Recording read_glasses(const fs::path& folder) {
  if (!is_glasses(folder)) {
    throw std::runtime_error(folder.string() + ": not EyeLink Glasses eye images (a folder with pictures named sync_<counter>_<time>_<counter>_<time>.jpg)");
  }
  struct Entry {
    GlassesName n;
    std::string file;
  };
  std::vector<Entry> entries;
  for (const std::string& name : list_files(folder)) {
    if (!is_jpeg(name)) continue;
    Entry e;
    if (!glasses_name(name, e.n)) throw std::runtime_error(name + " is not named like the Glasses' pictures (sync_<counter>_<time>_<counter>_<time>.jpg)");
    e.file = name;
    entries.push_back(std::move(e));
  }
  std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) { return a.n.counter < b.n.counter; });
  Recording rec;
  rec.device = Device::Glasses;
  rec.folder = folder;
  rec.name = folder_name(folder);
  for (std::size_t i = 0; i < entries.size(); ++i) {
    const Entry& e = entries[i];
    if (e.n.counter2 != e.n.counter) {
      throw std::runtime_error(e.file + ": the name's two counters differ; this reader gives one camera with one number for each picture");
    }
    if (i > 0 && e.n.counter == entries[i - 1].n.counter) throw std::runtime_error(e.file + ": the counter " + std::to_string(e.n.counter) + " is in two pictures");
    if (i > 0 && e.n.time <= entries[i - 1].n.time) {
      throw std::runtime_error(e.file + ": its time (" + std::to_string(e.n.time) + " µs) is not after the one before it (" + entries[i - 1].file + ")");
    }
    const double apart = std::abs(static_cast<double>(e.n.time2 - e.n.time)) * 1e-6;
    if (apart > kPairTolerance) {
      throw std::runtime_error(e.file + ": the name's two times are " + std::to_string(apart * 1000.0) + " ms apart; this reader gives one time for each picture and takes them as one within " +
                               std::to_string(kPairTolerance * 1000.0) + " ms");
    }
    rec.pair_difference = std::max(rec.pair_difference, apart);
    rec.files.push_back(folder / e.file);
    rec.numbers.push_back(e.n.counter);
    rec.times.push_back(static_cast<double>(e.n.time) * 1e-6);  // the first time; the second is within kPairTolerance of it
  }
  if (rec.files.empty()) throw std::runtime_error("no pictures in " + folder.string());
  return rec;
}

}  // namespace

const DeviceInfo& device_info(Device device) { return device == Device::EyeLink3 ? kEyeLink3 : kGlasses; }

bool is_recording(Device device, const fs::path& folder) { return device == Device::EyeLink3 ? is_eyelink3(folder) : is_glasses(folder); }

Recording read_recording(Device device, const fs::path& folder) {
  Recording rec = device == Device::EyeLink3 ? read_eyelink3(folder) : read_glasses(folder);
  // The pictures' size, from the first (every one is checked against it as it is read).
  const cv::Mat first = cv::imread(rec.files.front().string(), cv::IMREAD_ANYCOLOR);
  if (first.empty()) throw std::runtime_error(rec.files.front().string() + ": can't be read as a picture");
  rec.width = first.cols;
  rec.height = first.rows;
  if (rec.width < 2) throw std::runtime_error(rec.files.front().filename().string() + ": too narrow to hold two eyes side by side");
  return rec;
}

RecordedSession read_session(Device device, const fs::path& folder) {
  const Recording rec = read_recording(device, folder);
  const DeviceInfo& info = device_info(device);
  RecordedSession s;
  s.folder = folder;
  s.name = rec.name;
  // The file's rig (PLUGINS-SPEC 8.15), as far as the files say: one camera that sees both eyes, the left eye on the picture's left half,
  // whether its pictures arrive mirrored (README). The lens, the camera's place and the lights are not in the files: the profile's stay.
  nlohmann::json rig = nlohmann::json::object();
  rig[kRigCameras] = 1;
  rig[camera_sees_path(0)] = "both eyes";
  rig[camera_rig_prefix(0) + "mirror"] = info.mirrored;
  rig[camera_rig_prefix(0) + "rotation"] = "0";
  s.sidecar = {{"settings", std::move(rig)}};
  s.replays_models = false;
  s.frame_count = static_cast<std::int64_t>(rec.files.size());
  if (!rec.timed()) {
    // Said in the session's log, where the rate it was played at is: the times come from the person's rate, not the folder.
    Event e;
    e.host_time = 0;
    e.time = 0;
    e.frame_number = static_cast<std::uint64_t>(rec.numbers.front());
    e.source = "cameras";
    e.message = std::string(info.title) + ": this folder has no frame times; the frames are placed by the frame rate stated in the source's settings";
    s.events.push_back({0, e});
  }
  return s;
}

}  // namespace oi::eyelink
