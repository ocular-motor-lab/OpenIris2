#include "openiris/playback.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <set>
#include <stdexcept>

#include "openiris/calibration_file.hpp"
#include "openiris/model_files.hpp"
#include "openiris/profiles.hpp"
#include "openiris/recording.hpp"
#include "openiris/rig.hpp"

namespace oi {

namespace fs = std::filesystem;
using Json = nlohmann::json;

bool is_recorded_session(const fs::path& folder) {
  std::error_code ec;
  if (!fs::is_directory(folder, ec)) return false;
  for (const auto& entry : fs::directory_iterator(folder, ec)) {
    const std::string f = entry.path().filename().string();
    const std::string suffix = "_samples.json";
    if (f.size() > suffix.size() && f.compare(f.size() - suffix.size(), suffix.size(), suffix) == 0) return true;
  }
  return false;
}

FileReaderRegistry& FileReaderRegistry::instance() {
  static FileReaderRegistry registry;
  return registry;
}

std::optional<FileReaderInfo> FileReaderRegistry::reader_for(const fs::path& path) const {
  for (const auto& r : all()) {
    if (r.recognizes && r.recognizes(path)) return r;
  }
  return std::nullopt;
}

bool describes_source(const std::string& path) {
  return path.rfind("eyes.", 0) == 0 || path.rfind("rig.", 0) == 0;
}

namespace {

// The component a model's `by` names: "oi.gaze.eye_model: Start calibration" → "oi.gaze.eye_model".
std::string fitter_of(const Model& m) { return m.by.substr(0, m.by.find(':')); }

}  // namespace

bool parse_event_line(const std::string& line, Event& e) {
  // A line of the session's log (log.hpp): a JSON object with category, message and, on the data's
  // timeline, frame and host_time; data when it has fields.
  const Json j = Json::parse(line, nullptr, false);
  if (!j.is_object() || !j.contains("category") || !j.contains("message")) return false;
  e = Event{};
  e.source = j.value("category", std::string());
  e.message = j.value("message", std::string());
  e.frame_number = j.value("frame", std::uint64_t{0});
  if (j.contains("host_time") && j["host_time"].is_number()) e.host_time = j["host_time"].get<double>();
  if (j.contains("data")) e.data = j["data"];
  return true;
}

std::vector<std::string> RecordedSession::model_fitters() const {
  std::set<std::string> out;
  for (const auto& m : initial.models) {
    if (!m.by.empty()) out.insert(fitter_of(m));
  }
  return {out.begin(), out.end()};
}

std::vector<std::string> RecordedSession::model_ids() const {
  std::set<std::string> out;
  for (const auto& m : initial.models) out.insert(m.id);
  return {out.begin(), out.end()};
}

RecordedSession read_recorded_session(const fs::path& folder) {
  RecordedSession s;
  s.folder = folder;
  std::error_code ec;
  if (!fs::is_directory(folder, ec)) throw std::runtime_error("no folder " + folder.string());
  s.name = session_name(folder);  // throws when it isn't a session
  s.sidecar = read_sidecar(folder);  // its version first: nothing else of the folder is read of a version this build doesn't know

  // Positions in the file are the recorded frame sets; events say their frame set's number: the position.
  {
    fs::path cam0 = folder / (s.name + "_cam0.oivid");
    if (!fs::exists(cam0)) cam0 = folder / (s.name + "_cam0.avi");
    if (!fs::exists(cam0)) {
      throw std::runtime_error("no raw video (.avi or .oivid) in " + folder.string() +
                               ": recorded without it, or as .mkv or .mp4 (those play after openiris2-convert --to avi)");
    }
    s.frame_count = static_cast<std::int64_t>(OividReader(cam0).size());
  }
  // The frame sets' numbers, by position: camera 0's rows of `_frames.tsv` (a row's place is not its set's number: the recorder can
  // drop a set), increasing.
  std::vector<std::uint64_t> sets;
  {
    const auto rows = read_frames_tsv(folder / (s.name + "_frames.tsv"));
    const auto mine = rows.find(0);
    if (mine != rows.end()) {
      for (const auto& r : mine->second) sets.push_back(r.set);
    }
    // A frame in no set (D560) takes the next set's number, the last ones the set before: the numbers stay increasing.
    std::uint64_t next = RecordedFrameRow::kNoSet;
    for (std::size_t i = sets.size(); i-- > 0;) {
      if (sets[i] == RecordedFrameRow::kNoSet) sets[i] = next;
      else next = sets[i];
    }
    std::uint64_t before = 0;
    for (auto& v : sets) {
      if (v == RecordedFrameRow::kNoSet) v = before;
      else before = v;
    }
  }
  // The frame set with that number or the next recorded (an event logged after the last goes with the last).
  auto position_of = [&](std::uint64_t frame) -> std::int64_t {
    if (sets.empty()) return 0;
    const auto it = std::lower_bound(sets.begin(), sets.end(), frame);
    if (it == sets.end()) return static_cast<std::int64_t>(sets.size()) - 1;
    return static_cast<std::int64_t>(it - sets.begin());
  };

  // The calibration record the sidecar names, as it was recorded (its hash).
  {
    const Json named = s.sidecar.value("calibration_record", Json());
    if (!named.is_object() || !named.contains("file") || !named.contains("sha256")) {
      throw std::runtime_error("the session's sidecar names no calibration record (" + s.name + "_calibration.json)");
    }
    const fs::path file = folder / named["file"].get<std::string>();
    std::string text;
    {
      std::ifstream in(file, std::ios::binary);
      if (!in) throw std::runtime_error("the session's calibration record isn't there: " + file.string());
      text.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
    if (sha256_hex(text.data(), text.size()) != named["sha256"].get<std::string>()) {
      throw std::runtime_error(file.filename().string() + " isn't the calibration record this session was recorded with (its hash differs)");
    }
    const Json record = read_calibration_record(file);
    s.initial = contents_of_record(record);
    s.pipeline = record["pipeline"];
    s.calibration = record["calibration"];
  }

  // The marks are replayed at their frames (SPEC 16.2): the rest of the log stays with the original.
  std::ifstream in(folder / (s.name + "_log.jsonl"));
  std::string line;
  while (std::getline(in, line)) {
    Event e;
    if (!parse_event_line(line, e) || e.source != "mark" || e.frame_number == 0) continue;
    s.events.push_back({position_of(e.frame_number), std::move(e)});
  }
  return s;
}

Json as_recorded_profile(const RecordedSession& session, const Json& source) {
  static const char* kNotProcessing[] = {"eyes.", "source.", "recording.", "remote.",
                                         "ui.",      "engine.", "profiles.", "log."};
  const Json& side = session.sidecar;
  Json settings = Json::object();
  if (side.contains("settings") && side["settings"].is_object()) {
    for (const auto& [path, value] : side["settings"].items()) {
      bool skip = false;
      for (const char* p : kNotProcessing) skip = skip || path.rfind(p, 0) == 0;
      skip = skip || is_camera_sees_path(path);  // what each camera saw: the source's
      skip = skip || path == kRigCameras;        // how many cameras it had: the file's, not the processing's
      if (!skip) settings[path] = value;
    }
  }
  Json p = {{"openiris2_profile", kProfileVersion},
            {"name", kAsRecordedProfile},
            {"description", "The steps and settings \"" + session.name + "\" was recorded with."},
            {"source", source},
            {"settings", settings}};
  p["pipeline"] = session.pipeline;
  p["calibration"] = session.calibration;
  if (side.contains("analysis")) p["analysis"] = side["analysis"];
  if (side.contains("record") && side["record"].contains("outputs")) p["record"] = {{"outputs", side["record"]["outputs"]}};
  return p;
}

}  // namespace oi
