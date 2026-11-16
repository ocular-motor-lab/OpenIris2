#include "openiris/playback.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <set>
#include <stdexcept>

#include "openiris/recording.hpp"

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
  return path.rfind("cameras.", 0) == 0 || path.rfind("eyes.", 0) == 0 || path.rfind("rig.", 0) == 0;
}

namespace {

std::vector<std::string> split_tabs(const std::string& line) {
  std::vector<std::string> out;
  std::size_t start = 0;
  while (true) {
    const std::size_t tab = line.find('\t', start);
    out.push_back(line.substr(start, tab == std::string::npos ? std::string::npos : tab - start));
    if (tab == std::string::npos) break;
    start = tab + 1;
  }
  return out;
}

double number(const std::string& s) {
  if (s.empty()) return kNaN;
  char* end = nullptr;
  const double v = std::strtod(s.c_str(), &end);
  return end == s.c_str() ? kNaN : v;
}

// The plugin a model's `by` names: "gaze.eye_model: Calibrate, grid" → "gaze.eye_model".
std::string fitter_of(const Model& m) { return m.by.substr(0, m.by.find(':')); }

}  // namespace

bool parse_event_line(const std::string& line, Event& e) {
  const auto f = split_tabs(line);
  if (f.size() < 6) return false;
  e = Event{};
  e.time = number(f[0]);
  if (std::isnan(e.time)) return false;
  e.happened = number(f[1]);
  if (std::isnan(e.happened)) e.happened = e.time;
  e.frame_number = std::strtoull(f[2].c_str(), nullptr, 10);
  e.source = f[3];
  e.type = f[4];
  e.message = f[5];
  if (f.size() > 6 && !f[6].empty()) {
    e.data = Json::parse(f[6], nullptr, false);
    if (e.data.is_discarded()) e.data = Json();
  }
  return true;
}

bool model_change_of(const Event& e, ModelChange& c) {
  if (e.type != "model" || !e.data.is_object()) return false;
  c.event = e;
  if (e.data.value("all", false)) return true;  // every model reset: no id
  if (!e.data.contains("id")) return false;
  c.id = e.data.value("id", "");
  if (e.data.contains("model") && e.data["model"].is_object()) c.model = Model::from_json(e.data["model"]);
  return true;
}

Json recording_calibration(const fs::path& path) {
  std::error_code ec;
  const fs::path folder = fs::is_directory(path, ec) ? path : path.parent_path();
  if (!fs::is_directory(folder, ec)) throw std::runtime_error("no folder " + folder.string());
  const std::string name = session_name(folder);  // throws when it isn't a session
  Json sidecar;
  {
    std::ifstream in(folder / (name + "_samples.json"));
    sidecar = Json::parse(in, nullptr, false);
    if (!sidecar.is_object()) throw std::runtime_error("the session's sidecar can't be read: " + name + "_samples.json");
  }
  // The models at its start, then each change in order: those in effect at its end.
  std::vector<Model> models;
  auto put = [&](Model m) {
    for (auto& x : models) {
      if (x.id == m.id) {
        x = std::move(m);
        return;
      }
    }
    models.push_back(std::move(m));
  };
  for (const auto& m : sidecar.value("models", Json::array())) {
    Model model = Model::from_json(m);
    if (!model.id.empty()) put(std::move(model));
  }
  std::ifstream in(folder / (name + "_events.tsv"));
  std::string line;
  std::getline(in, line);  // the header
  while (std::getline(in, line)) {
    Event e;
    ModelChange c;
    if (!parse_event_line(line, e) || !model_change_of(e, c)) continue;
    if (c.id.empty()) models.clear();
    else if (c.model) put(std::move(*c.model));
    else std::erase_if(models, [&](const Model& m) { return m.id == c.id; });
  }
  Json list = Json::array();
  for (const auto& m : models) list.push_back(m.to_json());
  return {{"kind", "recording"},
          {"recording", folder.string()},
          {"time", sidecar.value("started", "")},
          {"participant", sidecar.value("settings", Json::object()).value("recording.participant", "")},
          {"pipeline", sidecar.value("pipeline", Json::object())},
          {"calibration", sidecar.value("calibration", Json::array())},
          {"models", list}};
}

std::vector<std::string> RecordedSession::model_fitters() const {
  std::set<std::string> out;
  for (const auto& m : initial_models) {
    if (!m.by.empty()) out.insert(fitter_of(m));
  }
  for (const auto& c : model_changes) {
    if (c.model && !c.model->by.empty()) out.insert(fitter_of(*c.model));
  }
  return {out.begin(), out.end()};
}

std::vector<std::string> RecordedSession::model_ids() const {
  std::set<std::string> out;
  for (const auto& m : initial_models) out.insert(m.id);
  for (const auto& c : model_changes) {
    if (c.model) out.insert(c.model->id);
  }
  return {out.begin(), out.end()};
}

RecordedSession read_recorded_session(const fs::path& folder) {
  RecordedSession s;
  s.folder = folder;
  std::error_code ec;
  if (!fs::is_directory(folder, ec)) throw std::runtime_error("no folder " + folder.string());
  s.name = session_name(folder);  // throws when it isn't a session
  {
    std::ifstream in(folder / (s.name + "_samples.json"));
    s.sidecar = Json::parse(in, nullptr, false);
    if (!s.sidecar.is_object()) throw std::runtime_error("the session's sidecar can't be read: " + s.name + "_samples.json");
  }

  // Positions in the file are camera 0's frames; events say their frame number.
  std::vector<std::uint64_t> numbers;
  {
    const fs::path cam0 = folder / (s.name + "_cam0.oivid");
    if (!fs::exists(cam0)) {
      throw std::runtime_error("no raw video (.oivid) in " + folder.string() +
                               ": recorded without it, or as .mkv or .mp4 (those play after openiris2-convert --to oivid)");
    }
    OividReader reader(cam0);
    numbers.reserve(reader.size());
    for (std::size_t i = 0; i < reader.size(); ++i) numbers.push_back(reader.record(i).info.frame_number);
  }
  s.frame_count = static_cast<std::int64_t>(numbers.size());
  // The first frame with that number or after (an event logged between frames goes with the next).
  auto position_of = [&](std::uint64_t frame) -> std::int64_t {
    if (numbers.empty()) return 0;
    const auto it = std::lower_bound(numbers.begin(), numbers.end(), frame);
    if (it == numbers.end()) return static_cast<std::int64_t>(numbers.size()) - 1;
    return static_cast<std::int64_t>(it - numbers.begin());
  };

  if (s.sidecar.contains("models") && s.sidecar["models"].is_array()) {
    for (const auto& m : s.sidecar["models"]) {
      Model model = Model::from_json(m);
      if (!model.id.empty()) s.initial_models.push_back(std::move(model));
    }
  }

  std::ifstream in(folder / (s.name + "_events.tsv"));
  std::string line;
  std::getline(in, line);  // the header
  while (std::getline(in, line)) {
    Event e;
    if (!parse_event_line(line, e)) continue;
    const std::int64_t pos = position_of(e.frame_number);
    if (e.type == "model") {
      ModelChange c;
      c.position = pos;
      if (model_change_of(e, c)) s.model_changes.push_back(std::move(c));
      continue;
    }
    // Events a plugin found are found again by the processing profile's plugins (SPEC 16.2).
    if (!e.type.empty()) continue;
    s.events.push_back({pos, std::move(e)});
  }
  return s;
}

Json as_recorded_profile(const RecordedSession& session, const Json& source) {
  static const char* kNotProcessing[] = {"cameras.", "eyes.", "source.", "recording.", "remote.",
                                         "ui.",      "engine.", "profiles.", "log."};
  const Json& side = session.sidecar;
  Json settings = Json::object();
  if (side.contains("settings") && side["settings"].is_object()) {
    for (const auto& [path, value] : side["settings"].items()) {
      bool skip = false;
      for (const char* p : kNotProcessing) skip = skip || path.rfind(p, 0) == 0;
      if (!skip) settings[path] = value;
    }
  }
  Json p = {{"openiris2_profile", 1},
            {"name", kAsRecordedProfile},
            {"description", "The steps and settings \"" + session.name + "\" was recorded with."},
            {"source", source},
            {"settings", settings}};
  for (const char* key : {"pipeline", "analysis", "calibration"}) {
    if (side.contains(key)) p[key] = side[key];
  }
  if (side.contains("record") && side["record"].contains("outputs")) p["record"] = {{"outputs", side["record"]["outputs"]}};
  return p;
}

}  // namespace oi
