// The interface inventory (#62, docs/interfaces.md): what the engine says is stable against what
// docs/interfaces/promised.txt records. "Only grows" (#80) is checked here, not just reviewed:
//
//   - a recorded fact the engine no longer has is a BREAK: restore it, or, for a break the PI
//     wants, follow #80 (a new integer version) and edit promised.txt by hand;
//   - a stable fact the file doesn't have is NEW: record it with
//       OI_UPDATE_GOLDEN=1 build/bin/openiris_tests "interfaces*"
//     which only adds lines, never takes one away.
#include <catch2/catch_test_macros.hpp>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>

#include <nlohmann/json.hpp>

#include "openiris/commands.hpp"
#include "openiris/engine.hpp"
#include "openiris/interfaces.hpp"
#include "openiris/remote.hpp"
#include "openiris/state.hpp"

using namespace oi;
namespace fs = std::filesystem;
using Json = nlohmann::json;

namespace {

const fs::path kPromised = fs::path(OPENIRIS_SOURCE_DIR) / "docs" / "interfaces" / "promised.txt";

std::string read_file(const fs::path& p) {
  std::ifstream in(p, std::ios::binary);
  std::stringstream s;
  s << in.rdbuf();
  return s.str();
}

std::string lines_of(const std::vector<std::string>& v) {
  std::string out;
  for (const auto& s : v) out += "\n    " + s;
  return out;
}

}  // namespace

TEST_CASE("interfaces: what is promised only grows") {
  Engine engine;
  const std::string current = promised_facts(describe_interfaces(engine));
  const std::string recorded = read_file(kPromised);

  if (std::getenv("OI_UPDATE_GOLDEN")) {
    std::ofstream(kPromised, std::ios::binary) << merge_facts(recorded, current);
  }
  const FactsDiff diff = compare_facts(read_file(kPromised), current);
  INFO("BREAKING, promised in docs/interfaces/promised.txt and gone (restore it, or follow #80: a new integer version):"
       << lines_of(diff.broken));
  CHECK(diff.broken.empty());
  INFO("NEW, stable now and not recorded (OI_UPDATE_GOLDEN=1 records it; it only adds):" << lines_of(diff.added));
  CHECK(diff.added.empty());
}

TEST_CASE("interfaces: every command says whether it is stable; only the scripts' API is") {
  Engine engine;
  const Json list = describe_commands(engine.tracker().commands());
  REQUIRE(list.size() > 70);
  int stable = 0;
  for (const auto& c : list) {
    REQUIRE(c.contains("mark"));
    const std::string mark = c["mark"];
    CHECK((mark == "stable" || mark == "changing"));
    if (mark == "stable") ++stable;
  }
  CHECK(stable == 19);  // #81's list; promoting one is a change of this number and of promised.txt
  // Playback runs only on the engine's computer: not a command of a connection.
  for (const auto& c : list) CHECK(c["name"] != "playback.open");
}

TEST_CASE("interfaces: a name in a command list that is no command throws") {
  StateMachine states;
  CommandRegistry reg(states);
  reg.add({"a.one", "", StateSet::all(), [](const Json&) { return Json::object(); }});
  CHECK_NOTHROW(reg.set_stable({"a.one"}));
  CHECK_NOTHROW(reg.set_queries({"a.one"}));
  CHECK_NOTHROW(reg.set_local_only({"a.one"}));
  CHECK_THROWS_AS(reg.set_stable({"a.two"}), std::invalid_argument);
  CHECK_THROWS_AS(reg.set_queries({"a.one", "a.two"}), std::invalid_argument);
  CHECK_THROWS_AS(reg.set_local_only({"a.two"}), std::invalid_argument);
}

TEST_CASE("interfaces: a command added again under a promised name stays stable") {
  StateMachine states;
  CommandRegistry reg(states);
  reg.add({"status", "first", StateSet::all(), [](const Json&) { return Json::object(); }});
  reg.add({"other", "", StateSet::all(), [](const Json&) { return Json::object(); }});
  reg.set_stable({"status"});
  reg.add({"status", "second", StateSet::all(), [](const Json&) { return Json::object(); }});
  for (const auto& c : reg.list()) CHECK((c.mark == Mark::Stable) == (c.name == "status"));
}

TEST_CASE("interfaces: a stable command's facts are its name, its states and whether it is a query") {
  const Json commands = Json::array({{{"name", "tracking.start"}, {"help", ""}, {"allowed", "idle, error"}, {"query", false}, {"mark", "stable"}},
                                     {{"name", "status"}, {"help", ""}, {"allowed", "idle"}, {"query", true}, {"mark", "stable"}},
                                     {{"name", "calibration.placing"}, {"help", ""}, {"allowed", "idle"}, {"query", true}, {"mark", "changing"}}});
  const auto items = command_items(commands);
  REQUIRE(items.size() == 3);
  CHECK(items[0].area == "tracking");
  CHECK(items[0].facts == std::vector<std::string>{"command  tracking.start", "command  tracking.start  state  error",
                                                   "command  tracking.start  state  idle"});
  CHECK(items[1].facts == std::vector<std::string>{"command  status", "command  status  query", "command  status  state  idle"});
  // Only the stable ones are promised.
  CHECK(promised_facts(items) ==
        "command  status\ncommand  status  query\ncommand  status  state  idle\n"
        "command  tracking.start\ncommand  tracking.start  state  error\ncommand  tracking.start  state  idle\n");
}

TEST_CASE("interfaces: a fact that is gone is a break, one that is new is recorded and nothing is ever taken away") {
  const std::string recorded = "# header\ncommand  a\ncommand  a  state  idle\n";
  // Growth: a state is added.
  const std::string grown = "command  a\ncommand  a  state  idle\ncommand  a  state  tracking\n";
  const FactsDiff grow = compare_facts(recorded, grown);
  CHECK(grow.broken.empty());
  CHECK(grow.added == std::vector<std::string>{"command  a  state  tracking"});
  // A break: the command is renamed (the old facts are gone, the new ones are new).
  const std::string renamed = "command  b\ncommand  b  state  idle\n";
  const FactsDiff rename = compare_facts(recorded, renamed);
  CHECK(rename.broken == std::vector<std::string>{"command  a", "command  a  state  idle"});
  CHECK(rename.added.size() == 2);
  // The update adds what is new, keeps the header, and keeps what was promised even when it is gone.
  CHECK(merge_facts(recorded, grown) == "# header\ncommand  a\ncommand  a  state  idle\ncommand  a  state  tracking\n");
  CHECK(merge_facts(recorded, renamed) ==
        "# header\ncommand  a\ncommand  a  state  idle\ncommand  b\ncommand  b  state  idle\n");
  CHECK(compare_facts(merge_facts(recorded, renamed), renamed).broken.size() == 2);
}

TEST_CASE("interfaces: the inventory counts what is stable and what is changing") {
  const auto items = command_items(Json::array({{{"name", "tracking.start"}, {"allowed", "idle"}, {"mark", "stable"}},
                                                {{"name", "tracking.stop"}, {"allowed", "idle"}, {"mark", "changing"}}}));
  const std::string text = inventory_text(items);
  CHECK(text.find("| Commands | 2 | 1 | 1 |") != std::string::npos);
  CHECK(text.find("- **stable** `tracking.start`") != std::string::npos);
  CHECK(text.find("- `tracking.stop`") != std::string::npos);
}
