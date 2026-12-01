// The interface inventory (#62, docs/interfaces.md): what the engine says is stable against what
// docs/interfaces/promised.txt records. "Only grows" (#80) is checked here, not just reviewed:
//
//   - a recorded fact the engine no longer has is a BREAK: restore it, or, for a break the PI
//     wants, follow #80 (a new integer version) and edit promised.txt by hand;
//   - a stable fact the file doesn't have is NEW: record it with
//       OI_UPDATE_GOLDEN=1 build/bin/openiris_tests "interfaces*"
//     which only adds lines, never takes one away;
//   - an input a stable component requires is read the other way (D546): the engine may come to have
//     fewer than the file, never more. One the file doesn't have, of a component it already promises,
//     is a BREAK too, and the update does not record it.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <random>
#include <regex>
#include <set>
#include <sstream>
#include <stdexcept>

#include <nlohmann/json.hpp>

#include "openiris/calibration_file.hpp"
#include "openiris/commands.hpp"
#include "openiris/component_catalog.hpp"
#include "openiris/engine.hpp"
#include "openiris/interfaces.hpp"
#include "openiris/output_store.hpp"
#include "openiris/recording.hpp"
#include "openiris/remote.hpp"
#include "openiris/settings.hpp"
#include "openiris/state.hpp"

using namespace oi;
namespace fs = std::filesystem;

namespace {

const fs::path kPromised = fs::path(OPENIRIS_SOURCE_DIR) / "docs" / "interfaces" / "promised.txt";

std::string read_file(const fs::path& p) {
  std::ifstream in(p, std::ios::binary);
  std::stringstream s;
  s << in.rdbuf();
  return s.str();
}

const InterfaceItem& item_named(const std::vector<InterfaceItem>& items, const std::string& surface, const std::string& name) {
  for (const auto& i : items) {
    if (i.surface == surface && i.name == name) return i;
  }
  FAIL("no " << surface << " " << name);
  throw std::logic_error("unreachable");
}

bool has_fact(const InterfaceItem& item, const std::string& fact) {
  return std::find(item.facts.begin(), item.facts.end(), fact) != item.facts.end();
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
  INFO("BREAKING, an input a promised component has come to require (D546: it promised never to; the update does not record it):"
       << lines_of(diff.new_needs));
  CHECK(diff.new_needs.empty());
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
  CHECK(stable == 28);  // #81's list (19) and the second batch (7) and the third (2); promoting one is a change of this number and of promised.txt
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

TEST_CASE("interfaces: a setting's facts are its name, type, units and choices; its default, range and help may change") {
  const Json settings = Json::array(
      {{{"path", "recording.video_format"}, {"type", "choice"}, {"units", ""}, {"default", "oivid"}, {"choices", {"oivid", "avi"}}, {"mark", "stable"}},
       {{"path", "pipeline.pupil.threshold.left"}, {"base", "pipeline.pupil.threshold"}, {"eye", "left"}, {"type", "int"}, {"units", "gray"},
        {"default", 40}, {"range", {0, 255}}, {"mark", "stable"}},
       {{"path", "pipeline.pupil.threshold.right"}, {"base", "pipeline.pupil.threshold"}, {"eye", "right"}, {"type", "int"}, {"units", "gray"},
        {"default", 40}, {"mark", "stable"}},
       {{"path", "engine.live_spin"}, {"type", "double"}, {"units", "ms"}, {"default", 2.0}, {"mark", "changing"}}});
  const auto items = setting_items(settings);
  REQUIRE(items.size() == 4);  // the two eyes' settings are items of their own here: the engine lists them apart (describe_interfaces folds them)
  const auto& format = item_named(items, "setting", "recording.video_format");
  CHECK(format.area == "recording");
  CHECK(format.mark == Mark::Stable);
  CHECK(format.facts == std::vector<std::string>{"setting  recording.video_format", "setting  recording.video_format  choice  avi",
                                                 "setting  recording.video_format  choice  oivid", "setting  recording.video_format  type  choice"});
  // Per eye: one item under its base path, however it is stored (.left and .right).
  const auto& threshold = item_named(items, "setting", "pipeline.pupil.threshold");
  CHECK(has_fact(threshold, "setting  pipeline.pupil.threshold  per_eye"));
  CHECK(has_fact(threshold, "setting  pipeline.pupil.threshold  units  gray"));
  for (const auto& fact : threshold.facts) CHECK(fact.find("40") == std::string::npos);  // no default, no range
  // Only what is marked stable is promised.
  const std::string promised = promised_facts(items);
  CHECK(promised.find("setting  recording.video_format  choice  avi\n") != std::string::npos);
  CHECK(promised.find("engine.live_spin") == std::string::npos);
  // A choice taken away is a break; one added is new.
  Json fewer = settings;
  fewer[0]["choices"] = Json::array({"avi"});
  CHECK(compare_facts(promised, promised_facts(setting_items(fewer))).broken ==
        std::vector<std::string>{"setting  recording.video_format  choice  oivid"});
  Json more = settings;
  more[0]["choices"].push_back("mkv");
  const FactsDiff grown = compare_facts(promised, promised_facts(setting_items(more)));
  CHECK(grown.broken.empty());
  CHECK(grown.added == std::vector<std::string>{"setting  recording.video_format  choice  mkv"});
}

TEST_CASE("interfaces: a setting's mark is its longest marked prefix, and a component's mark is not its settings'") {
  Settings s;
  CHECK(s.mark_of("recording.folder") == Mark::Changing);  // nothing is promised by accident
  s.mark("recording.", Mark::Stable);
  s.mark("recording.compression_level", Mark::Changing);  // one setting stays changing inside a stable block
  s.declare_bool("recording.raw_video", true, "");
  s.declare_bool("recording.compression_level", true, "");
  CHECK(s.mark_of("recording.raw_video") == Mark::Stable);
  CHECK(s.mark_of("recording.compression_level") == Mark::Changing);
  CHECK(s.mark_of("engine.buffer_seconds") == Mark::Changing);
  s.mark("recording.", Mark::Changing);  // marking again replaces
  CHECK(s.mark_of("recording.raw_video") == Mark::Changing);
  CHECK(s.marks().size() == 2);

  // A component's mark is the component's alone (D546): its settings are settings, each promised by its own address.
  Declarations d(s, "pipeline.pupil.centroid.", "oi.pupil.centroid", 0);
  CHECK(d.declaration().mark == Mark::Changing);
  d.mark(Mark::Stable);
  s.declare_double("pipeline.pupil.centroid.angles", 40, 0, 255, "", "");
  CHECK(d.declaration().mark == Mark::Stable);
  CHECK(s.mark_of("pipeline.pupil.centroid.angles") == Mark::Changing);
  s.mark("pipeline.pupil.centroid.angles", Mark::Stable);
  CHECK(s.mark_of("pipeline.pupil.centroid.angles") == Mark::Stable);
  CHECK(s.mark_of("pipeline.pupil.centroid.harmonics") == Mark::Changing);
}

TEST_CASE("interfaces: a component's facts are its ID, kind and family, the stable outputs it gives and the inputs it requires; a plugin's are not promised") {
  const Json definitions = Json::array({{{"id", "oi/image/eye"}, {"status", "stable"}}, {{"id", "oi/pupil/center"}, {"status", "stable"}},
                                        {{"id", "oi/pupil/ellipse"}, {"status", "proposed"}}, {{"id", "oi/pupil_approx/center"}, {"status", "stable"}},
                                        {{"id", "oi/pupil/shape"}}});
  const Json components = Json::array(
      {{{"id", "oi.pupil.centroid"}, {"kind", "eye_stage"}, {"family", "pupil"}, {"mark", "stable"}, {"plugin", "core"},
        {"inputs", {{{"id", "oi/image/eye"}, {"required", true}}, {{"id", "oi/pupil_approx/center"}, {"required", false}}}},
        {"outputs", {{{"id", "oi/pupil/center"}}, {{"id", "oi/pupil/ellipse"}}, {{"id", "oi/pupil/shape"}}, {{"id", "pupil.found"}}}},
        {"settings", Json::array({1, 2, 3})}},
       {{"id", "webcam.face.mediapipe"}, {"kind", "frame_set_stage"}, {"family", "face"}, {"mark", "stable"}, {"plugin", "webcam"},
        {"inputs", Json::array()}, {"outputs", {{{"id", "mediapipe/face/detection"}}}}},
       // A calibration: its procedures have marks of their own.
       {{"id", "oi.gaze.eye_model"}, {"kind", "calibration"}, {"family", "gaze"}, {"mark", "stable"}, {"plugin", "core"},
        {"inputs", {{{"id", "oi/pupil/center"}, {"required", true}}, {{"id", "oi/pupil/ellipse"}, {"required", false}}}},
        {"outputs", Json::array()},
        {"procedures",
         {{{"id", "grid"}, {"mark", "stable"},
           {"inputs", {{{"id", "oi/pupil/center"}, {"required", true}}, {{"id", "oi/pupil_approx/center"}, {"required", false}}}}},
          {{"id", "movements"}, {"mark", "changing"},
           {"inputs", {{{"id", "oi/pupil/center"}, {"required", true}}, {{"id", "oi/pupil/ellipse"}, {"required", true}}}}},
          {{"id", "by_hand"}, {"inputs", {{{"id", "oi/pupil/center"}, {"required", true}}}}}}}}});
  const auto items = component_items(components, definitions);
  REQUIRE(items.size() == 3);
  const auto& centroid = item_named(items, "component", "oi.pupil.centroid");
  CHECK(centroid.area == "eye_stage");
  CHECK(centroid.mark == Mark::Stable);
  // What it can use (a stable output or not) has no fact, nor has what it gives that is still changing, has no definition
  // here, or is an event.
  CHECK(centroid.facts == std::vector<std::string>{"component  oi.pupil.centroid", "component  oi.pupil.centroid  family  pupil",
                                                   "component  oi.pupil.centroid  kind  eye_stage",
                                                   "component  oi.pupil.centroid  provides  oi/pupil/center",
                                                   "component  oi.pupil.centroid  requires  oi/image/eye"});
  CHECK(centroid.detail == "eye_stage: requires 1 of 2 inputs, gives 4 (1 stable), 3 settings");
  CHECK(item_named(items, "component", "webcam.face.mediapipe").source == "webcam");
  // Stable, but a plugin's: its facts are not the core's to promise.
  const std::string promised = promised_facts(items);
  CHECK(promised.find("oi.pupil.centroid") != std::string::npos);
  CHECK(promised.find("webcam.face.mediapipe") == std::string::npos);

  // An output it gives is promoted: its list of stable outputs grows, and that is new.
  Json later = definitions;
  later[2]["status"] = "stable";
  const FactsDiff promoted = compare_facts(promised, promised_facts(component_items(components, later)));
  CHECK(promoted.broken.empty());
  CHECK(promoted.new_needs.empty());
  CHECK(promoted.added == std::vector<std::string>{"component  oi.pupil.centroid  provides  oi/pupil/ellipse"});
  // It stops giving a stable output: a break.
  Json fewer = components;
  fewer[0]["outputs"].erase(0);
  CHECK(compare_facts(promised, promised_facts(component_items(fewer, definitions))).broken ==
        std::vector<std::string>{"component  oi.pupil.centroid  provides  oi/pupil/center"});

  // A calibration's procedure marked stable: its ID under its component, and each input it needs. What it can do without has
  // no fact, and a procedure that is not marked has none at all (whatever its calibration's mark).
  const auto& eye_model = item_named(items, "component", "oi.gaze.eye_model");
  CHECK(eye_model.facts == std::vector<std::string>{"component  oi.gaze.eye_model", "component  oi.gaze.eye_model  family  gaze",
                                                    "component  oi.gaze.eye_model  kind  calibration",
                                                    "component  oi.gaze.eye_model  procedure  grid",
                                                    "component  oi.gaze.eye_model  procedure  grid  requires  oi/pupil/center",
                                                    "component  oi.gaze.eye_model  requires  oi/pupil/center"});
  CHECK(eye_model.detail == "calibration: requires 1 of 2 inputs, gives 0 (0 stable), 0 settings, 3 procedures (1 stable)");
  // The procedure is promoted after its component: new, with what it needs. Then it comes to need more: a break the update
  // does not record. It stops needing: no break. It is taken away: a break.
  Json unmarked = components;
  unmarked[2]["procedures"][0]["mark"] = "changing";
  const std::string before = promised_facts(component_items(unmarked, definitions));
  CHECK(before.find("procedure") == std::string::npos);
  const FactsDiff marked = compare_facts(before, promised);
  CHECK(marked.new_needs.empty());
  CHECK(marked.added == std::vector<std::string>{"component  oi.gaze.eye_model  procedure  grid",
                                                 "component  oi.gaze.eye_model  procedure  grid  requires  oi/pupil/center"});
  Json needs_more = components;
  needs_more[2]["procedures"][0]["inputs"][1]["required"] = true;
  const std::string more = promised_facts(component_items(needs_more, definitions));
  CHECK(compare_facts(promised, more).new_needs ==
        std::vector<std::string>{"component  oi.gaze.eye_model  procedure  grid  requires  oi/pupil_approx/center"});
  CHECK(merge_facts(promised, more) == promised);
  Json needs_less = components;
  needs_less[2]["procedures"][0]["inputs"][0]["required"] = false;
  CHECK(compare_facts(promised, promised_facts(component_items(needs_less, definitions))).same());
  Json gone = components;
  gone[2]["procedures"].erase(0);
  CHECK(compare_facts(promised, promised_facts(component_items(gone, definitions))).broken ==
        std::vector<std::string>{"component  oi.gaze.eye_model  procedure  grid"});
}

TEST_CASE("interfaces: what a component requires is read the other way: fewer than recorded, never more, and never added by the update") {
  const Json definitions = Json::array({{{"id", "oi/image/eye"}, {"status", "stable"}}, {{"id", "oi/pupil/center"}, {"status", "stable"}}});
  auto torsion = [&](const Json& inputs) {
    return promised_facts(component_items(Json::array({{{"id", "oi.torsion.iris"}, {"kind", "eye_stage"}, {"family", "torsion"}, {"mark", "stable"},
                                                       {"plugin", "core"}, {"inputs", inputs}, {"outputs", Json::array()}}}),
                                         definitions));
  };
  const Json image = {{"id", "oi/image/eye"}, {"required", true}};
  const std::string recorded = "# header\n" + torsion(Json::array({image, {{"id", "oi/pupil/center"}, {"required", true}}}));
  REQUIRE(recorded.find("component  oi.torsion.iris  requires  oi/pupil/center\n") != std::string::npos);

  // It stops requiring an input (it can use it, or does not read it): no break, nothing new, and the file keeps its line.
  for (const Json& inputs : {Json::array({image, {{"id", "oi/pupil/center"}, {"required", false}}}), Json::array({image})}) {
    const std::string fewer = torsion(inputs);
    CHECK(fewer.find("oi/pupil/center") == std::string::npos);
    CHECK(compare_facts(recorded, fewer).same());
    CHECK(merge_facts(recorded, fewer) == recorded);
  }
  // It comes to require one, another input or one it only used: a break of its own kind, which the update does not record.
  const std::string more = torsion(Json::array({image, {{"id", "oi/pupil/center"}, {"required", true}}, {{"id", "oi/glints"}, {"required", true}}}));
  const FactsDiff need = compare_facts(recorded, more);
  CHECK(need.broken.empty());
  CHECK(need.added.empty());
  CHECK(need.new_needs == std::vector<std::string>{"component  oi.torsion.iris  requires  oi/glints"});
  CHECK_FALSE(need.same());
  CHECK(merge_facts(recorded, more) == recorded);
  CHECK(compare_facts(merge_facts(recorded, more), more).new_needs.size() == 1);  // still a break after the update
  // Dropped and required again: the file has the line, so the engine has no more than the file.
  CHECK(compare_facts(recorded, torsion(Json::array({image, {{"id", "oi/pupil/center"}, {"required", true}}}))).same());

  // A component the file does not promise yet: what it requires is new with it, and the update records it.
  const FactsDiff promoted = compare_facts("# header\ncommand  status\n", more);
  CHECK(promoted.new_needs.empty());
  CHECK(promoted.added.size() == 6);  // its ID, family and kind, and the three it requires
  const std::string merged = merge_facts("# header\ncommand  status\n", more);
  CHECK(merged.find("component  oi.torsion.iris  requires  oi/glints\n") != std::string::npos);
  CHECK(compare_facts(merged, more).added.empty());
  CHECK(compare_facts(merged, more).new_needs.empty());
  // Only a component's need goes this way: any other fact that is gone is a break.
  CHECK(compare_facts(recorded, "component  oi.torsion.iris\n").broken ==
        std::vector<std::string>{"component  oi.torsion.iris  family  torsion", "component  oi.torsion.iris  kind  eye_stage"});
}

TEST_CASE("interfaces: a stable component requires only stable outputs, and those of 0.2 promise what D546 lists") {
  Engine engine;
  const Json components = describe_components();
  std::map<std::string, std::string> status;
  for (const auto& d : output_definitions()) status[d.at("id").get<std::string>()] = d.value("status", "draft");
  std::map<std::string, const Json*> stable;
  for (const auto& c : components) {
    if (c.value("mark", "changing") != "stable") continue;
    stable[c.at("id").get<std::string>()] = &c;
    for (const auto& in : c.at("inputs")) {
      INFO(c.at("id").get<std::string>() << " requires " << in.at("id").get<std::string>());
      if (in.at("required").get<bool>()) CHECK(status[in.at("id").get<std::string>()] == "stable");
    }
  }
  // The core's: pupil, glints and torsion (D546, point 4), and the two gaze calibrations (the PI, 2026-11-30).
  std::set<std::string> core;
  for (const auto& [id, c] : stable) {
    if (c->value("plugin", "") == "core") core.insert(id);
  }
  CHECK(core == std::set<std::string>{"oi.gaze.eye_model", "oi.gaze.regression", "oi.glints.blob", "oi.pupil.centroid", "oi.torsion.iris"});
  // No plugin's is: a plugin's own promise is its own. The eye model's calibration with a plugin's signal (dpi.gaze.eye_model)
  // is the core's class, and the regression's base class is SaccadeJS's too (webcam.gaze.embedding): the marks do not reach
  // them.
  for (const auto& c : components) {
    INFO(c.at("id").get<std::string>());
    if (c.value("plugin", "") != "core") CHECK(c.value("mark", "") == "changing");
  }
  // The procedures with a mark of their own: the two by targets of each of the core's gaze calibrations. By hand and from
  // eye movements are changing, and so is every procedure of a plugin's calibration and of a changing one. A stable
  // procedure is its stable calibration's, and what it needs is stable.
  std::set<std::string> procedures;
  for (const auto& c : components) {
    for (const auto& p : c.value("procedures", Json::array())) {
      INFO(c.at("id").get<std::string>() << ", " << p.at("id").get<std::string>());
      if (p.at("mark") != "stable") continue;
      procedures.insert(c.at("id").get<std::string>() + " " + p.at("id").get<std::string>());
      CHECK(c.at("mark") == "stable");
      for (const auto& in : p.at("inputs")) {
        if (in.at("required").get<bool>()) CHECK(status[in.at("id").get<std::string>()] == "stable");
      }
    }
  }
  CHECK(procedures == std::set<std::string>{"oi.gaze.eye_model grid", "oi.gaze.eye_model one_point", "oi.gaze.regression grid",
                                            "oi.gaze.regression one_point"});
  const auto items = describe_interfaces(engine);
  auto facts_after = [&](const std::string& id) {
    std::vector<std::string> out;
    const std::string start = "component  " + id + "  ";
    for (const auto& f : item_named(items, "component", id).facts) {
      if (f.rfind(start, 0) == 0) out.push_back(f.substr(start.size()));
    }
    return out;
  };
  using Facts = std::vector<std::string>;
  CHECK(facts_after("oi.pupil.centroid") ==
        Facts{"family  pupil", "kind  eye_stage", "provides  oi/pupil/center", "provides  oi/pupil/size", "requires  oi/image/eye"});
  CHECK(facts_after("oi.glints.blob") == Facts{"family  glints", "kind  eye_stage", "provides  oi/glints", "requires  oi/image/eye"});
  CHECK(facts_after("oi.torsion.iris") ==
        Facts{"family  torsion", "kind  eye_stage", "provides  oi/torsion/angle", "requires  oi/image/eye", "requires  oi/pupil/center"});
  // A calibration promises the same way: what its every-frame part gives that is stable (its models are drafts), and what
  // the component requires; and its procedures by targets, each with what it needs.
  CHECK(facts_after("oi.gaze.eye_model") ==
        Facts{"family  gaze", "kind  calibration", "procedure  grid", "procedure  grid  requires  oi/pupil/center",
              "procedure  one_point", "procedure  one_point  requires  oi/pupil/center", "provides  oi/eye/angles",
              "provides  oi/eye/orientation", "provides  oi/gaze/conjugate_angles", "provides  oi/gaze/conjugate_screen_point",
              "provides  oi/gaze/screen_point", "provides  oi/gaze/vergence", "requires  oi/pupil/center"});
  // The regression gives both eyes' angles, vergence and point through the code it shares with the eye model's calibration.
  CHECK(facts_after("oi.gaze.regression") ==
        Facts{"family  gaze", "kind  calibration", "procedure  grid", "procedure  grid  requires  oi/pupil/center",
              "procedure  one_point", "procedure  one_point  requires  oi/pupil/center", "provides  oi/eye/angles",
              "provides  oi/gaze/conjugate_angles", "provides  oi/gaze/conjugate_screen_point", "provides  oi/gaze/screen_point",
              "provides  oi/gaze/vergence", "requires  oi/pupil/center"});
  // Torsion's promise is its angle alone (D548): the rings and wedges this method draws are an output of their own, changing.
  CHECK(status["oi/torsion/angle"] == "stable");
  CHECK(status["oi/torsion/rings"] == "draft");
  const auto& angle = item_named(items, "output", "oi/torsion/angle");
  CHECK(angle.facts == Facts{"output  oi/torsion/angle", "output  oi/torsion/angle  field  angle  number  deg",
                             "output  oi/torsion/angle  field  angle  signs  + clockwise", "output  oi/torsion/angle  kind  measure",
                             "output  oi/torsion/angle  scope  view"});
  // The eye's image promises its ID and that it is an image: its depth is what its source gives (D548).
  CHECK(item_named(items, "output", "oi/image/eye").facts == Facts{"output  oi/image/eye", "output  oi/image/eye  kind  image"});
}

TEST_CASE("interfaces: an output's mark is its status, its facts are its fields as defined") {
  const Json definitions = Json::array(
      {{{"id", "oi/pupil/center"}, {"kind", "measure"}, {"scope", "view"}, {"status", "stable"},
        {"fields", {{{"id", "center"}, {"type", "point"}, {"units", "px"}}}}},
       {{"id", "oi/glints"}, {"kind", "measure"}, {"scope", "view"}, {"status", "proposed"},
        {"fields", {{{"id", "glints"},
                     {"type", "list"},
                     {"max", {{"setting", "max_count"}, {"default", 4}, {"capacity", "lights"}}},  // an item per light: the rig's limit
                     {"by_light", {{"setting", "search"}, {"value", "model"}}},
                     {"item", {{{"id", "position"}, {"type", "point"}, {"units", "px"}},
                               {{"id", "purkinje"}, {"type", "label"}, {"values", {"P1", "P2"}}}}}},
                    {{"id", "blobs"}, {"type", "list"}, {"max", {{"setting", "blob_count"}, {"default", 2}, {"capacity", 8}}},
                     {"item", {{{"id", "size"}, {"type", "number"}, {"units", "px²"}}}}}}}},
       {{"id", "oi/head/camera_pose"}, {"kind", "measure"}, {"status", "draft"},
        {"fields", {{{"id", "euler"}, {"type", "euler"}, {"units", "deg"},
                     {"signs", {{"z", "+ right"}, {"y", "+ up"}, {"x", "+ clockwise"}}}, {"axis_names", {{"z", "Yaw"}, {"y", "Pitch"}}}}}}},
       {{"id", "oi/pupil/ellipse"}, {"kind", "measure"}, {"scope", "view"}, {"status", "proposed"},  // units by part
        {"fields", {{{"id", "ellipse"}, {"type", "ellipse"}, {"units", {{"center", "px"}, {"angle", "deg"}}},
                     {"signs", {{"center.x", "+ right"}, {"center.y", "+ down"}, {"major", "none"}, {"minor", "none"}, {"angle", "+ clockwise"}}}}}}},
       {{"id", "dpi/p4"}, {"kind", "measure"}, {"status", "stable"}, {"source", "dpi"}, {"fields", Json::array()}}});
  const auto items = output_items(definitions);
  REQUIRE(items.size() == 5);
  const auto& center = item_named(items, "output", "oi/pupil/center");
  CHECK(center.mark == Mark::Stable);
  CHECK(center.area == "oi");
  CHECK(center.facts == std::vector<std::string>{"output  oi/pupil/center", "output  oi/pupil/center  field  center  point  px",
                                                 "output  oi/pupil/center  kind  measure", "output  oi/pupil/center  scope  view"});
  const auto& glints = item_named(items, "output", "oi/glints");
  CHECK(glints.mark == Mark::Changing);  // proposed
  CHECK(has_fact(glints, "output  oi/glints  field  glints  list"));
  CHECK(has_fact(glints, "output  oi/glints  field  glints  max  lights"));  // the capacity, not the default: the rig's, for a list with an item per light
  CHECK(has_fact(glints, "output  oi/glints  field  glints  max_setting  max_count"));
  CHECK(has_fact(glints, "output  oi/glints  field  glints  by_light_setting  search"));
  CHECK(has_fact(glints, "output  oi/glints  field  glints  by_light_value  model"));
  CHECK(has_fact(glints, "output  oi/glints  field  blobs  max  8"));  // a number for any other list
  CHECK(has_fact(glints, "output  oi/glints  field  blobs.size  number  px²"));
  CHECK(has_fact(glints, "output  oi/glints  field  glints.position  point  px"));  // an item of a list
  CHECK(has_fact(glints, "output  oi/glints  field  glints.purkinje  value  P2"));
  CHECK(item_named(items, "output", "oi/head/camera_pose").mark == Mark::Changing);  // draft
  const auto& head = item_named(items, "output", "oi/head/camera_pose");
  CHECK(has_fact(head, "output  oi/head/camera_pose  field  euler  euler  deg"));
  CHECK(has_fact(head, "output  oi/head/camera_pose  field  euler  signs  z  + right"));  // a sign for each column
  CHECK(has_fact(head, "output  oi/head/camera_pose  field  euler  signs  x  + clockwise"));
  const auto& ellipse = item_named(items, "output", "oi/pupil/ellipse");
  CHECK(has_fact(ellipse, "output  oi/pupil/ellipse  field  ellipse  units  angle  deg"));  // units by part
  CHECK(has_fact(head, "output  oi/head/camera_pose  field  euler  axis  z  Yaw"));
  // Only a stable one of the core's is promised.
  CHECK(promised_facts(items) ==
        "output  oi/pupil/center\noutput  oi/pupil/center  field  center  point  px\n"
        "output  oi/pupil/center  kind  measure\noutput  oi/pupil/center  scope  view\n");
}

TEST_CASE("interfaces: the recording folder's text files promise the key of their one version integer, not its number, and their keys and columns (D535)") {
  const auto items = format_items();
  REQUIRE(items.size() == 6);
  const InterfaceItem& recording = item_named(items, "format", "recording");
  CHECK(recording.surface == "format");
  CHECK(recording.mark == Mark::Stable);
  CHECK(recording.source == "core");
  CHECK(recording.facts == std::vector<std::string>{"format  recording", "format  recording  version_file  _samples.json",
                                                    "format  recording  version_key  openiris2_recording"});
  // The number is not a fact: it goes up for a break (a new integer version, #80) and nothing is lost; the key stays.
  for (const auto& fact : recording.facts) CHECK(fact.find(std::to_string(kRecordingVersion)) == std::string::npos);
  CHECK(promised_facts(items).find("format  recording  version_key  openiris2_recording\n") != std::string::npos);
  // The key is the sidecar's, where the writer puts it.
  CHECK(std::string(kRecordingVersionKey) == "openiris2_recording");
  // The other files promise names (keys, columns by place), never a value or a text.
  CHECK(has_fact(item_named(items, "format", "recording.sidecar"), "format  recording.sidecar  key  calibration_record"));
  CHECK(has_fact(item_named(items, "format", "recording.samples"), "format  recording.samples  timing_column  time"));
  CHECK(has_fact(item_named(items, "format", "recording.events"), "format  recording.events  column  5  type"));
  CHECK(has_fact(item_named(items, "format", "recording.frames"), "format  recording.frames  column  1  camera"));
  CHECK(has_fact(item_named(items, "format", "recording.log"), "format  recording.log  key  category"));
  for (const auto& i : items) CHECK(i.mark == Mark::Stable);
}

TEST_CASE("interfaces: the engine describes all five surfaces, each item once, each with a mark") {
  Engine engine;
  const auto items = describe_interfaces(engine);
  std::set<std::pair<std::string, std::string>> seen;
  std::map<std::string, int> count;
  for (const auto& i : items) {
    CHECK(seen.insert({i.surface, i.name}).second);  // one item per name
    CHECK(!i.facts.empty());
    CHECK(!i.source.empty());
    ++count[i.surface];
  }
  CHECK(count["command"] > 70);
  CHECK(count["setting"] > 200);  // the engine's, every component's and every kind of source's, not only the profile's
  CHECK(count["output"] > 40);
  CHECK(count["component"] >= 10);
  CHECK(count["format"] == 6);
  // Every setting the engine has is an item, a per-eye one under its base path.
  for (const auto& d : engine.tracker().settings().descriptors()) {
    CHECK(seen.count({"setting", d.base.empty() ? d.path : d.base}) == 1);
  }
  // A prefix that was marked matches some setting: a rename can't leave a promise behind (a mark that matched nothing is silent otherwise).
  for (const auto& [prefix, mark] : engine.tracker().settings().marks()) {
    CHECK(std::any_of(items.begin(), items.end(), [&](const InterfaceItem& i) { return i.surface == "setting" && i.name.rfind(prefix, 0) == 0; }));
  }
  // Nothing is promised that the PI hasn't promoted (docs/interfaces.md): 28 commands, 89 settings (the recording's folder, session
  // name, participant, keep-free space and raw video, the pupil's and the glints' thresholds, the profiles' folder, the four remote.*, and
  // the core's standards, D538: the five of the calibrations' grid for the two core calibrations, and the sources' frame rate and each
  // camera's device, window, size, exposure and gain: 13 of the synthetic eyes, 49 of the rendered, 1 of the demo videos, 4 of the webcam), 15 outputs (the pupil's center and size, the
  // glints, the iris's center, the eye's quaternion and angles, the conjugate angles, the vergence, the screen points, and with the components
  // of D546 the eye's image and torsion's angle, and the head's quaternion, angles and position, D565), 5 components (the pupil's centroid, the glints' blob, torsion from the iris, the eye
  // model's calibration and the regression: none of their own settings with them), and the 6
  // formats: the recording's text files (the key of their version, the sidecar's keys, the samples' timing columns, the events', frames' and log's).
  std::map<std::string, int> stable;
  for (const auto& i : items) stable[i.surface] += i.mark == Mark::Stable && i.source == "core" ? 1 : 0;
  CHECK(stable["command"] == 28);
  CHECK(stable["setting"] == 89);
  CHECK(stable["component"] == 5);
  CHECK(stable["output"] == 15);
  CHECK(stable["format"] == 6);
  // The inventory names the stable ones and counts all five surfaces.
  const std::string text = inventory_text(items);
  for (const char* title : {"| Commands |", "| Settings |", "| Outputs |", "| Components |", "| Formats |"}) CHECK(text.find(title) != std::string::npos);
}

// ---- The ledger: docs/interfaces.md, by hand, for what the engine can't describe about itself ----

namespace {

const fs::path kLedger = fs::path(OPENIRIS_SOURCE_DIR) / "docs" / "interfaces.md";

fs::path temp_folder(const std::string& name) {
  static std::mt19937_64 rng(std::random_device{}());
  fs::path p = fs::temp_directory_path() / ("openiris2-test-" + name + "-" + std::to_string(rng()));
  fs::create_directories(p);
  return p;
}

Json read_json(const fs::path& file) {
  std::ifstream in(file);
  return Json::parse(in);
}

/// The cells of a table row ("| a | b |"), trimmed.
std::vector<std::string> cells_of(const std::string& row) {
  std::vector<std::string> cells;
  std::size_t from = row.find('|') + 1;
  while (from < row.size()) {
    const auto to = row.find('|', from);
    if (to == std::string::npos) break;
    std::string cell = row.substr(from, to - from);
    cell.erase(0, cell.find_first_not_of(' '));
    cell.erase(cell.find_last_not_of(' ') + 1);
    cells.push_back(cell);
    from = to + 1;
  }
  return cells;
}

/// How GitHub names a heading's anchor: lower case, without punctuation, spaces as hyphens.
std::string slug_of(const std::string& heading) {
  std::string out;
  for (const char c : heading) {
    if (c == '`') continue;
    if (std::isalnum(static_cast<unsigned char>(c)) != 0) out += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    else if (c == ' ' || c == '-') out += '-';
    else if (c == '_') out += '_';
  }
  return out;
}

bool has_heading(const fs::path& file, const std::string& anchor) {
  std::ifstream in(file);
  std::string line;
  while (std::getline(in, line)) {
    if (line.rfind("#", 0) != 0) continue;
    const auto text = line.find(' ');
    if (text != std::string::npos && slug_of(line.substr(text + 1)) == anchor) return true;
  }
  return false;
}

}  // namespace

TEST_CASE("interfaces: every table of the ledger has its columns, and every mark is stable, changing or gone") {
  const std::string text = read_file(kLedger);
  REQUIRE(!text.empty());
  std::istringstream in(text);
  std::string line;
  int rows = 0;
  bool files_and_channels = false;
  while (std::getline(in, line)) {
    if (line.rfind("## ", 0) == 0) files_and_channels = line == "## Files and channels";
    if (!files_and_channels || line.rfind("| ", 0) != 0) continue;
    const auto cells = cells_of(line);
    if (cells[0] == "Surface" || cells[0].rfind("---", 0) == 0) continue;  // the header and its rule
    ++rows;
    INFO(line);
    REQUIRE(cells.size() == 6);  // surface, version, spec, user doc, mark, fixture
    const std::string mark = cells[4].substr(0, cells[4].find_first_of(" (,"));
    CHECK((mark == "stable" || mark == "changing" || mark == "gone"));
    // What is promised has a user doc: a stable surface without one is not finished (#63).
    if (mark == "stable") CHECK(!cells[3].empty());
  }
  CHECK(rows >= 25);
}

TEST_CASE("interfaces: every link of the ledger leads to a file, and to a heading when it names one") {
  const std::string text = read_file(kLedger);
  const std::regex link(R"(\]\(([^)\s]+)\))");
  int checked = 0;
  for (std::sregex_iterator it(text.begin(), text.end(), link), end; it != end; ++it) {
    const std::string target = (*it)[1];
    if (target.rfind("http", 0) == 0) continue;  // the issues: not checked here
    const std::string path = target.substr(0, target.find('#'));
    INFO("link " << target);
    const fs::path file = kLedger.parent_path() / path;
    REQUIRE(fs::exists(file));
    if (const auto hash = target.find('#'); hash != std::string::npos) CHECK(has_heading(file, target.substr(hash + 1)));
    ++checked;
  }
  CHECK(checked >= 30);
}

TEST_CASE("interfaces: the versions in the ledger are the ones the code writes") {
  const std::string text = read_file(kLedger);
  auto cell = [&](const std::string& expected) {
    INFO("the ledger should say: " << expected);
    CHECK(text.find(expected) != std::string::npos);
  };

  // The remote API: the two integers of remote.hello.
  cell("`api` " + std::to_string(kApiVersion) + " (`remote.hello`)");
  cell("`protocol` " + std::to_string(kProtocolVersion) + " (`remote.hello`");

  const fs::path dir = temp_folder("ledger");
  {
    // The calibration record: what the reader says it reads, of a record of no version.
    const fs::path file = dir / "none_calibration.json";
    std::ofstream(file) << R"({"format": "openiris2-calibration", "version": 0})";
    std::string message;
    try {
      (void)read_calibration_record(file);
    } catch (const std::exception& e) {
      message = e.what();
    }
    std::smatch m;
    REQUIRE(std::regex_search(message, m, std::regex("reads version ([0-9]+)")));
    cell("`openiris2-calibration` " + m[1].str());
  }
  {
    // The recording folder's text files: the integer the sidecar carries (a recording is written in test_playback.cpp).
    cell("`" + std::string(kRecordingVersionKey) + "` " + std::to_string(kRecordingVersion));
  }
  {
    // The profile and the settings file, as saved.
    Engine engine;
    Tracker& t = engine.tracker();
    REQUIRE(t.settings().set("profiles.folder", (dir / "profiles").string()).empty());
    const Json profile = read_json(t.save_profile("Ledger", ""));
    cell("`openiris2_profile` " + std::to_string(profile.at("openiris2_profile").get<int>()));
    const fs::path settings = dir / "settings.json";
    t.commands().invoke("settings.save", {{"file", settings.string()}});
    const Json saved = read_json(settings);
    cell("`openiris2_settings` " + std::to_string(saved.at("openiris2_settings").get<int>()));
  }
  {
    // The raw frame file: its magic and its version, after the first eight bytes.
    const fs::path file = dir / "cam0.oivid";
    {
      OividWriter w(file, OividHeader{0, 64, 48, FrameRole::Eye});
    }
    std::ifstream in(file, std::ios::binary);
    char head[12] = {};
    REQUIRE(in.read(head, sizeof head));
    std::uint32_t version = 0;
    std::memcpy(&version, head + 8, 4);
    cell(std::to_string(version) + " (`" + std::string(head, 8) + "`)");
  }
  {
    // The eye model databases: the integer each file carries.
    int files = 0;
    for (const auto& entry : fs::directory_iterator(fs::path(OPENIRIS_SOURCE_DIR) / "populations")) {
      if (entry.path().extension() != ".json") continue;
      const Json db = read_json(entry.path());
      cell("`openiris2_eye_models` " + std::to_string(db.at("openiris2_eye_models").get<int>()));
      ++files;
    }
    CHECK(files >= 1);
  }
  // Shared memory: the magic the clients check (the writer's is checked with them in test_shm.cpp).
  for (const char* client : {"clients/c/openiris2_shm.h", "clients/python/openiris2.py"}) {
    INFO(client);
    CHECK(read_file(fs::path(OPENIRIS_SOURCE_DIR) / client).find("OISHM002") != std::string::npos);
  }
  cell("2 (`OISHM002`");
  std::error_code ec;
  fs::remove_all(dir, ec);
}

// ---- Replies: settings.describe promises the fields a script needs, not the interface's own ----

TEST_CASE("interfaces: settings.describe promises the fields scripts need, and the ledger names them") {
  Engine engine;
  const Json reply = engine.tracker().commands().invoke("settings.describe");
  REQUIRE(reply.at("settings").is_array());
  REQUIRE(reply["settings"].size() > 100);
  int choices = 0;
  int ranged = 0;
  for (const auto& s : reply["settings"]) {
    INFO(s.value("path", std::string()));
    CHECK(s.at("path").is_string());
    CHECK(s.at("type").is_string());
    CHECK(s.contains("default"));
    CHECK(s.at("units").is_string());  // empty when it has none
    CHECK(s.at("live").is_string());
    if (s.at("type") == "choice") {  // the choices, wherever the type says there are some
      CHECK(s.at("choices").is_array());
      CHECK(!s["choices"].empty());
      ++choices;
    }
    if (s.contains("range")) {  // present when the setting has a range: the two ends
      CHECK(s["range"].is_array());
      CHECK(s["range"].size() == 2);
      ++ranged;
    }
  }
  CHECK(choices > 0);
  CHECK(ranged > 0);

  // The ledger says which fields those are, and that the others are not promised.
  const std::string ledger = read_file(kLedger);
  const std::string marker = "`settings.describe` promises";
  const auto at = ledger.find(marker);
  REQUIRE(at != std::string::npos);
  const std::string sentence = ledger.substr(at, ledger.find("\n\n", at) - at);  // the paragraph
  for (const char* field : {"path", "type", "units", "choices", "default", "range", "live"}) {
    INFO(field);
    CHECK(sentence.find("`" + std::string(field) + "`") != std::string::npos);
  }
}

TEST_CASE("interfaces: a settings file of another version is refused; a bare map of values loads") {
  Engine engine;
  Tracker& t = engine.tracker();
  const fs::path dir = temp_folder("settingsfile");
  const fs::path file = dir / "settings.json";
  t.commands().invoke("settings.save", {{"file", file.string()}});
  Json saved = read_json(file);
  CHECK(saved.at("openiris2_settings") == 1);
  CHECK(t.commands().invoke("settings.load", {{"file", file.string()}}).at("problems").empty());

  // Another version: refused, with the one this build reads.
  Json other = saved;
  other["openiris2_settings"] = 2;
  std::ofstream(file) << other.dump();
  std::string message;
  try {
    t.commands().invoke("settings.load", {{"file", file.string()}});
  } catch (const CommandError& e) {
    message = e.what();
  }
  CHECK(message.find("this build reads version 1") != std::string::npos);

  // A profile's `settings`, as `openiris2-process --settings` takes it: a map of values with no version.
  std::ofstream(file) << saved.at("values").dump();
  CHECK(t.commands().invoke("settings.load", {{"file", file.string()}}).at("problems").empty());
  std::error_code ec;
  fs::remove_all(dir, ec);
}

TEST_CASE("interfaces: MB in a setting's units is 1,048,576 bytes") {
  Engine engine;
  Tracker& t = engine.tracker();
  REQUIRE(t.settings().set("recording.keep_free_mb", std::int64_t{3}).empty());
  const Json check = t.commands().invoke("recording.check");
  CHECK(check.at("keep_free_bytes").get<double>() == 3.0 * 1048576.0);
  const std::string ledger = read_file(kLedger);
  CHECK(ledger.find("`MB` in a setting's units is 1,048,576 bytes") != std::string::npos);
}
