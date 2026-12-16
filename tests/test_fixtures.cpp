// The fixtures of a release (tests/fixtures/<tag>/, docs/interfaces.md, #63): a file of each format that release's engine
// wrote, kept as it was, which every later build must still open. They are checked in once, at the release, made by
// scripts/make-fixtures.py, and never made again or edited: when a format's version goes up, a folder for the new release is
// added and the old one stays, and the build must still read it (rule 2). Each folder has a manifest.json that says which
// commit and command made it, the hash of every file, and what each file must still say, read when it was made with plain
// Python and not with the readers tested here.
//
// Two kinds of failure, told apart: a file differs from its hash (someone changed a fixture), or a reader no longer opens an
// unchanged file (the format broke: keep a reader for the old version).
//
// Not opened since D626: the 0.2 recording, calibration record and eye model database. The record and the database are marked
// `changing` (docs/interfaces.md), a recording is opened with its record, and the two went up a version without a reader for the
// old one; the files stay in tests/fixtures/0.2 as they were.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <random>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "openiris/engine.hpp"
#include "openiris/model_files.hpp"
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
