// Reading an OMLab Mobile recording's folder (OMLAB-SPEC 1, 3, 4): its data file (ARKit, one row per
// frame), its messages and the demos' targets in them, its metadata, and its video's own table of
// frame times (an MP4's boxes: the times are exact there, where OpenCV only estimates them).
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <numbers>
#include <optional>
#include <stdexcept>

#include "omlab.hpp"
#include "openiris/rig.hpp"
#include "openiris/sample.hpp"

namespace oi::omlab {

namespace fs = std::filesystem;
using Json = nlohmann::json;

namespace {

bool ends_with(const std::string& s, const std::string& suffix) {
  return s.size() >= suffix.size() && s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0;
}

std::string trim(const std::string& s) {
  const auto a = s.find_first_not_of(" \t\r\n");
  if (a == std::string::npos) return {};
  const auto b = s.find_last_not_of(" \t\r\n");
  return s.substr(a, b - a + 1);
}

std::vector<std::string> split_commas(const std::string& line) {
  std::vector<std::string> out;
  std::size_t start = 0;
  while (true) {
    const std::size_t c = line.find(',', start);
    out.push_back(trim(line.substr(start, c == std::string::npos ? std::string::npos : c - start)));
    if (c == std::string::npos) break;
    start = c + 1;
  }
  return out;
}

// A number as Swift writes it ("nan", "-0.0", "1e-05"); NaN when empty or not a number.
double number(const std::string& s) {
  if (s.empty()) return std::nan("");
  char* end = nullptr;
  const double v = std::strtod(s.c_str(), &end);
  return end == s.c_str() ? std::nan("") : v;
}

// The data file: the .txt that isn't the events file, with the app's header.
fs::path find_data_file(const fs::path& folder) {
  std::error_code ec;
  for (const auto& e : fs::directory_iterator(folder, ec)) {
    const std::string f = e.path().filename().string();
    if (!e.is_regular_file(ec) || !ends_with(f, ".txt") || ends_with(f, "_events.txt")) continue;
    std::ifstream in(e.path());
    std::string header;
    std::getline(in, header);
    if (header.rfind("Time, RightEyeX", 0) == 0 || header.rfind("Time,RightEyeX", 0) == 0) return e.path();
  }
  return {};
}

fs::path find_ending(const fs::path& folder, const std::string& suffix) {
  std::error_code ec;
  std::vector<fs::path> found;
  for (const auto& e : fs::directory_iterator(folder, ec)) {
    if (e.is_regular_file(ec) && ends_with(e.path().filename().string(), suffix)) found.push_back(e.path());
  }
  std::sort(found.begin(), found.end());
  return found.empty() ? fs::path() : found.front();
}

// The camera's video: camera_<UUID>.mp4 (camera mode), else any .mp4 (screen mode, refused later).
fs::path find_video(const fs::path& folder) {
  std::error_code ec;
  std::vector<fs::path> camera, other;
  for (const auto& e : fs::directory_iterator(folder, ec)) {
    const std::string f = e.path().filename().string();
    std::string lower = f;
    std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (!e.is_regular_file(ec) || !(ends_with(lower, ".mp4") || ends_with(lower, ".mov"))) continue;
    (f.rfind("camera_", 0) == 0 ? camera : other).push_back(e.path());
  }
  std::sort(camera.begin(), camera.end());
  std::sort(other.begin(), other.end());
  return !camera.empty() ? camera.front() : other.empty() ? fs::path() : other.front();
}

// "key,value,key,value…" from `from` on.
std::vector<std::pair<std::string, std::string>> pairs(const std::vector<std::string>& f, std::size_t from) {
  std::vector<std::pair<std::string, std::string>> out;
  for (std::size_t i = from; i + 1 < f.size(); i += 2) out.emplace_back(f[i], f[i + 1]);
  return out;
}
double get(const std::vector<std::pair<std::string, std::string>>& kv, const std::string& key, double fallback) {
  for (const auto& [k, v] : kv) {
    if (k == key) {
      const double x = number(v);
      return std::isnan(x) ? fallback : x;
    }
  }
  return fallback;
}
bool has(const std::vector<std::pair<std::string, std::string>>& kv, const std::string& key) {
  return std::any_of(kv.begin(), kv.end(), [&](const auto& p) { return p.first == key; });
}

// ---- MP4 / QuickTime boxes: only what the frame times and the rotation need ----

struct Box {
  std::string type;
  std::uint64_t start = 0;  // of its contents
  std::uint64_t end = 0;
};

std::uint32_t be32(const unsigned char* p) {
  return (std::uint32_t{p[0]} << 24) | (std::uint32_t{p[1]} << 16) | (std::uint32_t{p[2]} << 8) | std::uint32_t{p[3]};
}
std::uint64_t be64(const unsigned char* p) { return (std::uint64_t{be32(p)} << 32) | be32(p + 4); }

// The boxes in data[start, end).
std::vector<Box> boxes(const std::vector<unsigned char>& data, std::uint64_t start, std::uint64_t end) {
  std::vector<Box> out;
  std::uint64_t off = start;
  while (off + 8 <= end) {
    std::uint64_t size = be32(&data[off]);
    std::uint64_t header = 8;
    if (size == 1) {
      if (off + 16 > end) break;
      size = be64(&data[off + 8]);
      header = 16;
    } else if (size == 0) {
      size = end - off;
    }
    if (size < header || off + size > end) break;
    out.push_back({std::string(reinterpret_cast<const char*>(&data[off + 4]), 4), off + header, off + size});
    off += size;
  }
  return out;
}

std::optional<Box> child(const std::vector<unsigned char>& data, const Box& parent, const std::string& type) {
  for (const auto& b : boxes(data, parent.start, parent.end)) {
    if (b.type == type) return b;
  }
  return std::nullopt;
}

// The file's moov box, read alone: a video can be large, its index is small.
std::vector<unsigned char> read_moov(const fs::path& file) {
  std::ifstream in(file, std::ios::binary);
  if (!in) throw std::runtime_error("can't read " + file.string());
  in.seekg(0, std::ios::end);
  const std::uint64_t size = static_cast<std::uint64_t>(in.tellg());
  std::uint64_t off = 0;
  unsigned char h[16];
  while (off + 8 <= size) {
    in.seekg(static_cast<std::streamoff>(off));
    in.read(reinterpret_cast<char*>(h), 16);
    std::uint64_t box = be32(h);
    std::uint64_t header = 8;
    if (box == 1) {
      box = be64(h + 8);
      header = 16;
    } else if (box == 0) {
      box = size - off;
    }
    if (box < header || off + box > size) break;
    if (std::string(reinterpret_cast<const char*>(h + 4), 4) == "moov") {
      std::vector<unsigned char> moov(static_cast<std::size_t>(box));
      in.seekg(static_cast<std::streamoff>(off));
      in.read(reinterpret_cast<char*>(moov.data()), static_cast<std::streamsize>(box));
      if (!in) break;
      return moov;
    }
    off += box;
  }
  throw std::runtime_error(file.filename().string() + " isn't a video OpenIris can read (no index, moov): was it finished?");
}

}  // namespace

int Recording::column(const std::string& wanted) const {
  for (std::size_t i = 0; i < columns.size(); ++i) {
    if (columns[i] == wanted) return static_cast<int>(i);
  }
  return -1;
}

double Recording::value(std::size_t row, int col) const {
  if (col < 0 || row >= times.size()) return std::nan("");
  return values[row * columns.size() + static_cast<std::size_t>(col)];
}

bool is_recording(const fs::path& folder) {
  std::error_code ec;
  return fs::is_directory(folder, ec) && !find_data_file(folder).empty();
}

std::vector<Trial> read_trials(const std::vector<std::pair<double, std::string>>& messages, double& distance_cm) {
  std::vector<Trial> trials;
  int open = -1;  // the trial shown now, by index
  auto close_open = [&](double t) {
    if (open >= 0) trials[static_cast<std::size_t>(open)].end = std::min(trials[static_cast<std::size_t>(open)].end, t);
    open = -1;
  };
  for (const auto& [t, message] : messages) {
    const auto f = split_commas(message);
    if (f.empty()) continue;
    if (f[0] == "screen") {
      distance_cm = get(pairs(f, 1), "distancecm", distance_cm);
    } else if (f[0] == "trial end") {
      close_open(t);
    } else if (f[0] == "trial" && f.size() > 2) {
      close_open(t);
      const auto kv = pairs(f, 2);
      Trial tr;
      tr.number = std::atoi(f[1].c_str());
      tr.start = t;
      const double duration = get(kv, "duration", 0);
      if (has(kv, "xdeg") || has(kv, "ydeg")) {
        // Saccades: a still target.
        tr.x_deg = get(kv, "xdeg", 0);
        tr.y_deg = get(kv, "ydeg", 0);
        tr.end = t + duration;
      } else if (has(kv, "pursuitDirection")) {
        tr.pursuit = true;
        tr.x_deg = get(kv, "xDeg", 0);
        tr.y_deg = get(kv, "yDeg", 0);
        tr.direction_deg = get(kv, "pursuitDirection", 0);
        tr.amplitude_deg = get(kv, "amplitudeDeg", 0);
        tr.peak_velocity = get(kv, "peakVel", 0);
        tr.phase_deg = get(kv, "phase", 0);
        tr.init_duration = get(kv, "initDuration", 0);
        tr.end = t + tr.init_duration + duration;
      } else if (has(kv, "speed")) {
        // OKN: a fixation target at the center before the stripes move, then none.
        tr.init_duration = get(kv, "initDuration", 0);
        tr.end = t + tr.init_duration;
        if (tr.init_duration <= 0) continue;
      } else {
        continue;
      }
      trials.push_back(tr);
      open = static_cast<int>(trials.size()) - 1;
    } else if (f[0].rfind("Experiment stopped", 0) == 0 || f[0].rfind("Experiment end", 0) == 0) {
      close_open(t);
    }
  }
  return trials;
}

bool target_at(const std::vector<Trial>& trials, double t, double& h, double& v) {
  // The latest trial started by t, if it's still on.
  const auto it = std::upper_bound(trials.begin(), trials.end(), t, [](double x, const Trial& tr) { return x < tr.start; });
  if (it == trials.begin()) return false;
  const Trial& tr = *std::prev(it);
  if (t >= tr.end) return false;
  double x = tr.x_deg, y = tr.y_deg;
  if (tr.pursuit) {
    // As the app moves it (ExperimentTasks.swift, pursuitTrial).
    const double t1 = std::max(0.0, t - tr.start - tr.init_duration);
    const double f = tr.amplitude_deg == 0 ? 0 : tr.peak_velocity / tr.amplitude_deg / 2 / kPi;
    const double s = std::sin(kTwoPi * f * t1 + tr.phase_deg * kRadPerDeg) * tr.amplitude_deg;
    x += std::cos(tr.direction_deg * kRadPerDeg) * s;
    y += std::sin(tr.direction_deg * kRadPerDeg) * s;
  }
  // The app puts a target at d·tan(x°) across and d·tan(y°) along from the screen's center, each axis on its own, y down. The Fick angles
  // of the line of sight to it (SPEC 9.3: horizontal first, then vertical from there; oi/target is Fick, as the calibration's targets
  // and gaze are): h = x°, and v is y° (up) along the way the target is turned to the side, atan(tan(y°) cos(x°)).
  h = x;
  v = std::atan(std::tan(-y * kRadPerDeg) * std::cos(x * kRadPerDeg)) * kDegPerRad;  // the app's y is down
  return true;
}

Recording read_recording(const fs::path& folder) {
  std::error_code ec;
  if (!fs::is_directory(folder, ec)) throw std::runtime_error("no folder " + folder.string());
  Recording r;
  r.folder = folder;
  r.name = fs::path(folder).filename().string();
  if (r.name.empty()) r.name = fs::path(folder).parent_path().filename().string();
  r.data_file = find_data_file(folder);
  if (r.data_file.empty()) throw std::runtime_error(folder.string() + " isn't an OMLab Mobile recording: it has no data file");
  r.events_file = find_ending(folder, "_events.txt");
  r.info_file = find_ending(folder, "_info.json");
  if (!r.info_file.empty()) {
    std::ifstream in(r.info_file);
    r.info = Json::parse(in, nullptr, false);
    if (!r.info.is_object()) r.info = Json::object();
  }
  const std::string mode = r.info.is_object() ? r.info.value("videoMode", std::string()) : std::string();
  r.video_file = find_video(folder);
  if (r.video_file.empty() || (!mode.empty() && mode != "camera")) {
    throw std::runtime_error("this OMLab Mobile recording has no camera video" +
                             std::string(mode == "screen" ? " (its video is a recording of the screen)" : "") +
                             ": record with OMLab Mobile's Settings, Video: Camera (version 1.1 or later)");
  }
  // The data: one row per ARKit frame; a row cut short (the app stopped mid-write) is left out.
  {
    std::ifstream in(r.data_file);
    std::string line;
    std::getline(in, line);
    r.columns = split_commas(line);
    const std::size_t n = r.columns.size();
    while (std::getline(in, line)) {
      const auto f = split_commas(line);
      if (f.size() != n) continue;
      const double t = number(f[0]);
      if (std::isnan(t) || t <= 0) continue;
      r.times.push_back(t);
      for (const auto& x : f) r.values.push_back(number(x));
    }
  }
  if (r.times.empty()) throw std::runtime_error(r.data_file.filename().string() + " has no data rows");
  // The messages: "Time, Message", split at the first comma (messages have commas).
  if (!r.events_file.empty()) {
    std::ifstream in(r.events_file);
    std::string line;
    std::getline(in, line);
    while (std::getline(in, line)) {
      const auto c = line.find(',');
      if (c == std::string::npos) continue;
      const double t = number(trim(line.substr(0, c)));
      if (std::isnan(t)) continue;
      r.messages.emplace_back(t, trim(line.substr(c + 1)));
    }
    std::stable_sort(r.messages.begin(), r.messages.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
  }
  r.trials = read_trials(r.messages, r.distance_cm);
  return r;
}

VideoTrack read_video_track(const fs::path& file) {
  const std::vector<unsigned char> d = read_moov(file);
  const Box moov{"moov", 8, d.size()};
  for (const auto& trak : boxes(d, moov.start, moov.end)) {
    if (trak.type != "trak") continue;
    const auto mdia = child(d, trak, "mdia");
    if (!mdia) continue;
    const auto hdlr = child(d, *mdia, "hdlr");
    if (!hdlr || hdlr->end - hdlr->start < 12 || std::string(reinterpret_cast<const char*>(&d[hdlr->start + 8]), 4) != "vide") continue;
    VideoTrack v;
    // tkhd: the rotation (its matrix) and the stored size.
    if (const auto tkhd = child(d, trak, "tkhd")) {
      const std::uint64_t o = tkhd->start + 4 + (d[tkhd->start] == 1 ? 32 : 20) + 16;
      if (o + 44 <= tkhd->end) {
        const auto a = static_cast<std::int32_t>(be32(&d[o])), b = static_cast<std::int32_t>(be32(&d[o + 4]));
        const double deg = std::atan2(static_cast<double>(b), static_cast<double>(a)) * kDegPerRad;
        v.rotation = ((static_cast<int>(std::lround(deg / 90)) % 4) + 4) % 4 * 90;
        v.width = static_cast<int>(be32(&d[o + 36]) >> 16);
        v.height = static_cast<int>(be32(&d[o + 40]) >> 16);
      }
    }
    const auto mdhd = child(d, *mdia, "mdhd");
    const auto minf = child(d, *mdia, "minf");
    const auto stbl = minf ? child(d, *minf, "stbl") : std::nullopt;
    const auto stts = stbl ? child(d, *stbl, "stts") : std::nullopt;
    if (!mdhd || !stts) continue;
    const std::uint64_t ts_at = mdhd->start + (d[mdhd->start] == 1 ? 20 : 12);
    if (ts_at + 4 > mdhd->end) continue;
    const double timescale = be32(&d[ts_at]);
    if (timescale <= 0) continue;
    // Decoding times from stts; presentation times add ctts's offsets (frames stored out of order).
    std::vector<std::int64_t> pts;
    {
      const std::uint32_t n = be32(&d[stts->start + 4]);
      std::int64_t t = 0;
      for (std::uint32_t i = 0; i < n && stts->start + 16 + 8ull * i <= stts->end; ++i) {
        const std::uint32_t count = be32(&d[stts->start + 8 + 8ull * i]);
        const std::uint32_t delta = be32(&d[stts->start + 12 + 8ull * i]);
        for (std::uint32_t k = 0; k < count; ++k, t += delta) pts.push_back(t);
      }
    }
    if (const auto ctts = child(d, *stbl, "ctts")) {
      const std::uint32_t n = be32(&d[ctts->start + 4]);
      std::size_t frame = 0;
      for (std::uint32_t i = 0; i < n && ctts->start + 16 + 8ull * i <= ctts->end; ++i) {
        const std::uint32_t count = be32(&d[ctts->start + 8 + 8ull * i]);
        const auto offset = static_cast<std::int32_t>(be32(&d[ctts->start + 12 + 8ull * i]));
        for (std::uint32_t k = 0; k < count && frame < pts.size(); ++k) pts[frame++] += offset;
      }
    }
    std::sort(pts.begin(), pts.end());
    if (pts.empty()) continue;
    for (const auto p : pts) v.times.push_back(static_cast<double>(p - pts.front()) / timescale);
    return v;
  }
  throw std::runtime_error(file.filename().string() + " has no video track");
}

std::vector<int> match_rows(const std::vector<double>& frame_times, const std::vector<double>& row_times, double first,
                            double tolerance, double& offset) {
  std::vector<int> rows(frame_times.size(), -1);
  if (frame_times.empty() || row_times.empty()) {
    offset = first;
    return rows;
  }
  auto nearest = [&](double t) {
    const auto it = std::lower_bound(row_times.begin(), row_times.end(), t);
    int best = -1;
    double gap = tolerance;
    for (auto j : {it, it == row_times.begin() ? it : std::prev(it)}) {
      if (j == row_times.end()) continue;
      const double g = std::abs(*j - t);
      if (g <= gap) {
        gap = g;
        best = static_cast<int>(j - row_times.begin());
      }
    }
    return best;
  };
  // How well an offset fits: the first frames that fall on a row.
  const std::size_t probe = std::min<std::size_t>(frame_times.size(), 600);
  auto score = [&](double off) {
    std::size_t n = 0;
    for (std::size_t i = 0; i < probe; ++i) n += nearest(frame_times[i] + off) >= 0 ? 1 : 0;
    return n;
  };
  offset = std::isfinite(first) && first > 0 ? first : row_times.front();
  std::size_t best = score(offset);
  if (best < probe) {
    // The first picture was dropped, or the metadata is missing: try each early row as the first.
    for (std::size_t k = 0; k < std::min<std::size_t>(row_times.size(), 600) && best < probe; ++k) {
      const double off = row_times[k] - frame_times.front();
      const std::size_t s = score(off);
      if (s > best) {
        best = s;
        offset = off;
      }
    }
  }
  for (std::size_t i = 0; i < frame_times.size(); ++i) rows[i] = nearest(frame_times[i] + offset);
  return rows;
}

RecordedSession read_session(const fs::path& folder) {
  const Recording r = read_recording(folder);
  const VideoTrack v = read_video_track(r.video_file);
  double offset = 0;
  const double first = r.info.is_object() ? r.info.value("firstFrameTimestamp", 0.0) : 0.0;
  const std::vector<int> rows = match_rows(v.times, r.times, first, 0.002, offset);
  RecordedSession s;
  s.folder = folder;
  s.name = r.name;
  // The file's rig (PLUGINS-SPEC 8.15), given in the session's settings as a recording's sidecar gives its own: the phone's one camera,
  // which sees the face, placed as a camera that sees both eyes is by default.
  Json rig = camera_rig_values(0, default_camera_rig(-1));
  rig[kRigCameras] = 1;
  rig[camera_sees_path(0)] = "face";
  s.sidecar = {{"settings", std::move(rig)}};
  s.replays_models = false;
  s.frame_count = static_cast<std::int64_t>(v.times.size());
  // Each message at the first frame at or after it (one before the first frame: at the first).
  for (const auto& [t, message] : r.messages) {
    const auto it = std::lower_bound(v.times.begin(), v.times.end(), t - offset - 1e-6);
    std::int64_t pos = it - v.times.begin();
    if (pos >= s.frame_count) pos = s.frame_count - 1;
    if (pos < 0) continue;
    Event e;
    e.host_time = t;
    e.time = t;
    const int row = rows[static_cast<std::size_t>(pos)];
    e.frame_number = row >= 0 ? static_cast<std::uint64_t>(row) : static_cast<std::uint64_t>(pos);
    e.source = "mark";  // what the app said happened, as a stimulus program's marks are
    e.data = {{"from", "OMLab Mobile"}};
    e.message = message;
    s.events.push_back({pos, e});
  }
  return s;
}

}  // namespace oi::omlab
