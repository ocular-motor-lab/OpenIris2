// The fixtures of a release (tests/fixtures/<tag>/, docs/interfaces.md, #63): a file of each format that release's engine
// wrote, kept as it was, which every later build must still open. They are checked in once, at the release, made by
// scripts/make-fixtures.py, and never made again or edited: when a format's version goes up, a folder for the new release is
// added and the old one stays, and the build must still read it (rule 2). Each folder has a manifest.json that says which
// commit and command made it, the hash of every file, and what each file must still say, read when it was made with plain
// Python and not with the readers tested here.
//
// Two kinds of failure, told apart: a file differs from its hash (someone changed a fixture), or a reader no longer opens an
// unchanged file (the format broke: keep a reader for the old version).
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <random>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "openiris/camera_video.hpp"
#include "openiris/engine.hpp"
#include "openiris/eye_population.hpp"
#include "openiris/calibration_file.hpp"
#include "openiris/model_files.hpp"
#include "openiris/playback.hpp"
#include "openiris/recording.hpp"
#include "openiris/tracker.hpp"

using namespace oi;
namespace fs = std::filesystem;

namespace {

const fs::path kFixtures = fs::path(OPENIRIS_SOURCE_DIR) / "tests" / "fixtures";

struct Fixture {
  std::string tag;
  fs::path folder;
  Json manifest;
  [[nodiscard]] const Json& expect() const { return manifest.at("expect"); }
};

Json read_json(const fs::path& file) {
  std::ifstream in(file, std::ios::binary);
  REQUIRE(in);
  return Json::parse(in);
}

std::string read_text(const fs::path& file) {
  std::ifstream in(file, std::ios::binary);
  return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

/// Every release's fixtures, oldest tag first.
std::vector<Fixture> fixtures() {
  std::vector<Fixture> out;
  for (const auto& entry : fs::directory_iterator(kFixtures)) {
    if (!entry.is_directory() || !fs::exists(entry.path() / "manifest.json")) continue;
    out.push_back({entry.path().filename().string(), entry.path(), read_json(entry.path() / "manifest.json")});
  }
  std::sort(out.begin(), out.end(), [](const Fixture& a, const Fixture& b) { return a.tag < b.tag; });
  REQUIRE_FALSE(out.empty());
  return out;
}

/// What to say when a reader fails on a fixture: the file is the release's, so the reader is what changed.
std::string broke(const Fixture& f, const std::string& what) {
  return "The " + what + " of the " + f.tag + " fixture no longer opens. Release " + f.tag +
         " wrote it and a later build must still open it (docs/interfaces.md, rule 2): a format change that breaks it needs a new version "
         "number and a reader that keeps the old one. The fixture is never edited or made again.";
}

fs::path temp_folder(const std::string& name) {
  static std::mt19937_64 rng(std::random_device{}());
  const fs::path p = fs::temp_directory_path() / ("openiris2-test-" + name + "-" + std::to_string(rng()));
  fs::create_directories(p);
  return p;
}

struct Table {
  std::vector<std::string> header;
  std::vector<std::vector<std::string>> rows;
  [[nodiscard]] int column(const std::string& name) const {
    const auto it = std::find(header.begin(), header.end(), name);
    return it == header.end() ? -1 : static_cast<int>(it - header.begin());
  }
};

/// A tab-separated file the way a person reads it (the manual's examples): a header, then rows.
Table read_tsv(const fs::path& file) {
  Table t;
  std::ifstream in(file);
  REQUIRE(in);
  std::string line;
  auto cells = [](const std::string& l) {
    std::vector<std::string> out;
    std::string cell;
    std::istringstream ss(l);
    while (std::getline(ss, cell, '\t')) out.push_back(cell);
    if (!l.empty() && l.back() == '\t') out.emplace_back();
    return out;
  };
  REQUIRE(std::getline(in, line));
  t.header = cells(line);
  while (std::getline(in, line)) t.rows.push_back(cells(line));
  return t;
}

std::set<std::string> as_set(const Json& list) {
  std::set<std::string> out;
  for (const auto& v : list) out.insert(v.get<std::string>());
  return out;
}

int run(const std::string& command) {
#if defined(_WIN32)
  return std::system(("\"" + command + "\"").c_str());  // cmd.exe strips the outer quotes of a line that starts with one
#else
  return std::system(command.c_str());
#endif
}

}  // namespace

TEST_CASE("fixtures: every file is what its release wrote") {
  for (const auto& f : fixtures()) {
    std::set<std::string> listed;
    for (const auto& [name, hash] : f.manifest.at("files").items()) {
      listed.insert(name);
      const fs::path file = f.folder / name;
      INFO(file.string());
      REQUIRE(fs::exists(file));
      const std::string bytes = read_text(file);
      const bool same = sha256_hex(bytes.data(), bytes.size()) == hash.get<std::string>();
      INFO("A fixture is never edited or made again: it is the file release " << f.tag << " wrote, which a later build must still open. "
           "A different hash means the file was changed (or git changed its line endings: tests/fixtures is `-text` in .gitattributes). "
           "Restore it. If a format has to change, give it a new version, add a folder for the new release with scripts/make-fixtures.py, "
           "and keep reading this one (docs/interfaces.md, rule 2).");
      CHECK(same);
    }
    for (const auto& entry : fs::recursive_directory_iterator(f.folder)) {
      if (!entry.is_regular_file()) continue;
      const std::string name = fs::relative(entry.path(), f.folder).generic_string();
      if (name == "manifest.json") continue;
      INFO(name << " is in fixtures/" << f.tag << " but not in its manifest: a fixture folder is never added to");
      CHECK(listed.count(name) == 1);
    }
  }
}

TEST_CASE("fixtures: a recording from each release opens, plays and reprocesses") {
  const fs::path data = temp_folder("fixture-recording");
  for (const auto& f : fixtures()) {
    INFO("fixture " << f.tag);
    const Json& e = f.expect().at("recording");
    const fs::path folder = f.folder / e.at("folder").get<std::string>();
    const std::string name = e.at("name");
    // The camera's frame sets (what the videos and `_frames.tsv` hold) and the samples' rows: a set the live path was still working on
    // when recording started has a frame and no sample, so the first can be one more.
    const std::size_t sets = e.at("frame_sets").get<std::size_t>(), samples_recorded = e.at("samples").get<std::size_t>();

    // The sidecar, and its version first.
    Json side;
    INFO(broke(f, "recording's sidecar"));
    REQUIRE_NOTHROW(side = read_sidecar(folder));
    CHECK(side.at(kRecordingVersionKey) == e.at("version"));
    for (const char* key : kSidecarStableKeys) {
      INFO("the sidecar's key " << key);
      CHECK(side.contains(key));
    }
    CHECK(side.at("calibration_record").at("sha256") == e.at("calibration_sha256"));

    // What the engine reads of it to play it: the video, the frame rows, the calibration record (by its hash) and the marks.
    RecordedSession session;
    REQUIRE_NOTHROW(session = read_recorded_session(folder));
    CHECK(session.name == name);
    CHECK(session.frame_count == static_cast<std::int64_t>(sets));
    CHECK(as_set(Json(session.model_ids())) == as_set(e.at("calibration").at("models")));
    CHECK(session.initial.runs.size() == e.at("calibration").at("runs").size());
    CHECK(session.events.size() == e.at("marks").size());
    const auto frames = read_frames_tsv(folder / (name + "_frames.tsv"));
    CHECK(frames.size() == e.at("cameras").get<std::size_t>());
    std::size_t rows = 0;
    for (const auto& [camera, camera_rows] : frames) rows += camera_rows.size();
    CHECK(rows == e.at("frame_rows").get<std::size_t>());

    // The text files, read the way the manual shows a person: the columns the release promised are still the start of ours (rule 1).
    const Table samples = read_tsv(folder / (name + "_samples.tsv"));
    REQUIRE(samples.rows.size() == samples_recorded);
    REQUIRE(samples.header.size() == e.at("column_count").get<std::size_t>());
    for (std::size_t i = 0; i < kTimingColumns.size(); ++i) CHECK(samples.header[i] == kTimingColumns[i]);
    for (const auto& row : samples.rows) CHECK(row.size() == samples.header.size());
    std::vector<std::string> from_sidecar;
    for (const auto& c : side.at("columns")) from_sidecar.push_back(c.at("name"));
    CHECK(from_sidecar == samples.header);
    for (const auto& column : e.at("stable_columns")) CHECK(samples.column(column.get<std::string>()) >= 0);
    const Table events = read_tsv(folder / (name + "_events.tsv"));
    REQUIRE(events.header.size() <= kEventColumns.size());
    for (std::size_t i = 0; i < events.header.size(); ++i) CHECK(events.header[i] == kEventColumns[i]);
    CHECK(events.rows.size() == e.at("events").get<std::size_t>());
    const Table frames_table = read_tsv(folder / (name + "_frames.tsv"));
    REQUIRE(frames_table.header.size() <= kFrameColumns.size());
    for (std::size_t i = 0; i < frames_table.header.size(); ++i) CHECK(frames_table.header[i] == kFrameColumns[i]);
    std::size_t lines = 0, marks = 0;
    {
      std::ifstream in(folder / (name + "_log.jsonl"));
      std::string line;
      while (std::getline(in, line)) {
        const Json entry = Json::parse(line);
        for (std::size_t i = 0; i < 5; ++i) CHECK(entry.contains(kLogKeys[i]));
        ++lines;
        if (entry.at("category") == "mark") ++marks;
      }
    }
    CHECK(lines == e.at("log_lines").get<std::size_t>());
    CHECK(marks == e.at("marks").size());

    // Played the way the app opens it: its own setup and calibration, then every frame again, as recorded.
    Tracker t;
    t.settings().set("recording.folder", data.string());
    INFO(broke(f, "recording (playback)"));
    REQUIRE_NOTHROW(t.commands().invoke("playback.open", {{"path", folder.string()}}));
    CHECK(t.models().get("oi/eye/model"));
    REQUIRE_NOTHROW(t.commands().invoke("profile.load", {{"name", kAsRecordedProfile}}));
    std::string again;
    INFO(broke(f, "recording (reprocessing)"));
    REQUIRE_NOTHROW(again = t.commands().invoke("processing.run", {{"name", "again"}}).at("folder").get<std::string>());
    REQUIRE(t.wait_until_finished(60.0));
    t.commands().invoke("tracking.stop");
    const Table now = read_tsv(fs::path(again) / "again_samples.tsv");
    REQUIRE(now.rows.size() == sets);
    // Every frame set once, each sample the recording has with its own number and time, and every column the release promised.
    const int number_was = samples.column("frame_number"), number_is = now.column("frame_number");
    const int time_was = samples.column("time"), time_is = now.column("time");
    REQUIRE(number_is >= 0);
    REQUIRE(time_is >= 0);
    std::map<std::string, double> times;
    for (const auto& row : now.rows) times[row[static_cast<std::size_t>(number_is)]] = std::stod(row[static_cast<std::size_t>(time_is)]);
    for (const auto& row : samples.rows) {
      const std::string& set = row[static_cast<std::size_t>(number_was)];
      INFO("frame set " << set);
      REQUIRE(times.count(set) == 1);
      CHECK(std::abs(times[set] - std::stod(row[static_cast<std::size_t>(time_was)])) < 1e-4);
    }
    for (const auto& column : e.at("stable_columns")) {
      INFO("a recording made by this build from the " << f.tag << " recording has the column " << column << " that release promised (rule 1)");
      CHECK(now.column(column.get<std::string>()) >= 0);
    }
    CHECK(read_json(fs::path(again) / "again_samples.json").at(kRecordingVersionKey) == kRecordingVersion);
  }
  std::error_code ec;
  fs::remove_all(data, ec);
}

#ifdef OPENIRIS_TEST_PYTHON
TEST_CASE("fixtures: the Python client reads a recording's sidecar from each release") {
  const fs::path dir = temp_folder("fixture-python");
  const fs::path script = dir / "read_sidecar.py";
  std::ofstream(script) << "import sys\n"
                           "sys.path.insert(0, sys.argv[1])\n"
                           "import openiris2\n"
                           "side = openiris2.read_sidecar(sys.argv[2])\n"
                           "sys.exit(0 if side['openiris2_recording'] == int(sys.argv[3]) else 1)\n";
  for (const auto& f : fixtures()) {
    INFO(broke(f, "recording (as the Python client reads it)"));
    const std::string folder = (f.folder / f.expect().at("recording").at("folder").get<std::string>()).string();
    const std::string cmd = std::string("\"") + OPENIRIS_TEST_PYTHON + "\" -I \"" + script.string() + "\" \"" + OPENIRIS_PYTHON_CLIENT_DIR + "\" \"" +
                            folder + "\" " + std::to_string(f.expect().at("recording").at("version").get<int>());
    CHECK(run(cmd) == 0);
  }
  std::error_code ec;
  fs::remove_all(dir, ec);
}
#endif

TEST_CASE("fixtures: a calibration record from each release reads, checks and loads") {
  for (const auto& f : fixtures()) {
    INFO("fixture " << f.tag);
    const Json& e = f.expect();
    // The recording's own record, and the one `calibration.save` wrote on its own.
    struct Case {
      fs::path file;
      Json expected;
    };
    const fs::path recording = f.folder / e.at("recording").at("folder").get<std::string>();
    const std::vector<Case> cases = {{recording / (e.at("recording").at("name").get<std::string>() + "_calibration.json"), e.at("recording").at("calibration")},
                                     {f.folder / e.at("calibration").at("file").get<std::string>(), e.at("calibration")}};
    for (const auto& c : cases) {
      INFO(c.file.string());
      INFO(broke(f, "calibration record"));
      Json record;
      REQUIRE_NOTHROW(record = read_calibration_record(c.file));
      CHECK(record.at("format") == c.expected.at("format"));
      CHECK(record.at("version") == c.expected.at("version"));
      std::set<std::string> models;
      for (const auto& m : record.at("models")) models.insert(m.at("id"));
      CHECK(models == as_set(c.expected.at("models")));
      REQUIRE(record.at("runs").size() == c.expected.at("runs").size());
      for (std::size_t i = 0; i < c.expected.at("runs").size(); ++i) {
        const Json& want = c.expected.at("runs")[i];
        const Json& run = record.at("runs")[i];
        CHECK(run.at("component") == want.at("component"));
        CHECK(run.at("procedure") == want.at("procedure"));
        CHECK(run.at("targets").size() == want.at("targets").get<std::size_t>());
        CHECK(run.at("frames").at("rows").size() == want.at("rows").get<std::size_t>());
        CHECK(run.at("ok") == want.at("ok"));
      }
      const StoreContents contents = contents_of_record(record);
      CHECK(contents.models.size() == models.size());
      CHECK(contents.runs.size() == c.expected.at("runs").size());

      // As a person loads it: checked against the steps in use, then put in effect with its own steps.
      Tracker t;
      Json checked;
      REQUIRE_NOTHROW(checked = t.commands().invoke("calibration.check", {{"file", c.file.string()}}));
      REQUIRE_NOTHROW(t.commands().invoke("calibration.load", {{"file", c.file.string()}, {"pipeline", "use"}}));
      for (const auto& id : models) CHECK(t.models().get(id));
      for (const auto& r : contents.runs) CHECK(t.models().run(r->id));
      CHECK(t.commands().invoke("calibration.check", {{"file", c.file.string()}}).at("problems").empty());
    }
  }
}

TEST_CASE("fixtures: a profile from each release is listed and loads") {
  for (const auto& f : fixtures()) {
    INFO("fixture " << f.tag);
    const Json& want = f.expect().at("profile");
    const fs::path file = f.folder / want.at("file").get<std::string>();
    const fs::path profiles = temp_folder("fixture-profiles");
    fs::copy_file(file, profiles / file.filename());
    Engine engine;  // the engine declares the channels' settings (remote.*), which a profile keeps
    Tracker& t = engine.tracker();
    t.settings().set("profiles.folder", profiles.string());
    INFO(broke(f, "profile"));
    const Json listed = t.commands().invoke("profile.list");
    const auto it = std::find_if(listed.begin(), listed.end(), [&](const Json& p) { return p.at("name") == want.at("name"); });
    REQUIRE(it != listed.end());
    CHECK((*it).at("built_in") == false);
    Json result;
    REQUIRE_NOTHROW(result = t.commands().invoke("profile.load", {{"name", want.at("name")}}));
    INFO("what loading it said: " << result.at("problems").dump());
    CHECK(result.at("problems").empty());
    for (const auto& [path, value] : want.at("settings").items()) {
      INFO(path);
      CHECK(t.commands().invoke("settings.get", {{"path", path}}) == value);
    }
    std::error_code ec;
    fs::remove_all(profiles, ec);
  }
}

TEST_CASE("fixtures: a settings file from each release loads") {
  for (const auto& f : fixtures()) {
    INFO("fixture " << f.tag);
    const Json& want = f.expect().at("settings");
    const fs::path file = f.folder / "settings.json";
    CHECK(read_json(file).at("openiris2_settings") == want.at("version"));
    Engine engine;
    Tracker& t = engine.tracker();
    INFO(broke(f, "settings file"));
    // A setting a later build no longer has is a warning in `problems`, not a refusal (docs/interfaces.md, rule 1).
    REQUIRE_NOTHROW(t.commands().invoke("settings.load", {{"file", file.string()}}));
    for (const auto& [path, value] : want.at("values").items()) {
      INFO(path);
      CHECK(t.commands().invoke("settings.get", {{"path", path}}) == value);
    }
  }
}

TEST_CASE("fixtures: an eye model database from each release reads") {
  for (const auto& f : fixtures()) {
    INFO("fixture " << f.tag);
    const Json& want = f.expect().at("populations");
    const fs::path file = f.folder / "populations" / "eye-models.json";
    CHECK(read_json(file).at("openiris2_eye_models") == want.at("version"));
    INFO(broke(f, "eye model database"));
    std::vector<EyePopulation> populations;
    REQUIRE_NOTHROW(populations = read_eye_model_database(file));
    std::set<std::string> names;
    for (const auto& p : populations) names.insert(p.name);
    CHECK(names == as_set(want.at("names")));
    // A number as the file has it, to the digits of the file: what the entry means did not change.
    const Json first = read_json(file).at("populations")[0];
    const auto human = std::find_if(populations.begin(), populations.end(), [&](const EyePopulation& p) { return p.name == first.at("name").get<std::string>(); });
    REQUIRE(human != populations.end());
    CHECK(human->radius_mm == first.at("radius").at("mean_mm").get<double>());
    CHECK(human->kappa_h_deg == first.at("kappa_deg").at("h").get<double>());
  }
}

#ifdef OPENIRIS_OUTPUTS_GEN
TEST_CASE("fixtures: output definition files from each release still make their types") {
  // The reader of a definition file is the build's generator (a plugin's `outputs/` folder, the core's docs/outputs).
  const fs::path out = temp_folder("fixture-outputs");
  for (const auto& f : fixtures()) {
    INFO("fixture " << f.tag);
    INFO(broke(f, "output definition files"));
    struct Case {
      std::string folder, flags;
      std::vector<std::string> expected;
    };
    // The plugin's: 0.2 holds the DPI plugin's P4 (since moved into the core); a later release, the smoothing plugin's gaze (make-fixtures.py).
    const bool dpi = fs::exists(f.folder / "outputs" / "plugin" / "dpi");
    const std::vector<Case> cases = {{"core", "", {"struct PupilCenter", "struct Glints", "struct EyeAngles", "Point center;"}},
                                     {"plugin", " --plugin",
                                      dpi ? std::vector<std::string>{"namespace oi::out::dpi", "struct P4", "Point position;", "double level"}
                                          : std::vector<std::string>{"namespace oi::out::smoothing", "struct Gaze", "double window"}}};
    for (const auto& c : cases) {
      const fs::path header = out / (f.tag + "_" + c.folder + ".hpp"), source = out / (f.tag + "_" + c.folder + ".cpp");
      const std::string cmd = std::string("\"") + OPENIRIS_OUTPUTS_GEN + "\" \"" + header.string() + "\" \"" + source.string() + "\" \"fixture.hpp\" fixture_list" +
                              c.flags + " \"" + (f.folder / "outputs" / c.folder).string() + "\"";
      INFO(cmd);
      REQUIRE(run(cmd) == 0);
      const std::string text = read_text(header);
      for (const auto& part : c.expected) {
        INFO(part);
        CHECK(text.find(part) != std::string::npos);
      }
    }
    for (const auto& [file, id] : f.expect().at("outputs").items()) {
      const Json definition = read_json(f.folder / "outputs" / file);
      CHECK(definition.at("id") == id);
    }
  }
  std::error_code ec;
  fs::remove_all(out, ec);
}
#endif
