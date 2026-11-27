// The inventory of the external surfaces, made from the engine (#62, docs/interfaces.md): commands,
// settings, outputs and components describe themselves, so the list cannot drift from the code.
//
// Every item has a mark (mark.hpp). What the stable ones promise is written as *facts*, one per
// line, each the smallest thing that can be added or taken away:
//
//   command  tracking.start
//   command  tracking.start  state  idle
//
// docs/interfaces/promised.txt holds the facts of the stable items. tests/test_interfaces.cpp
// compares it with the engine: a fact that is gone is a break (#80), a stable fact the file doesn't
// have yet is new and must be recorded (OI_UPDATE_GOLDEN=1, which only adds).
//
// The full inventory, every item with its mark, is printed on demand by `openiris2-serve --interfaces`.
#pragma once

#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "openiris/mark.hpp"

namespace oi {

class Engine;

/// A command, a setting, an output or a component, and what it promises.
struct InterfaceItem {
  std::string surface;  ///< "command", "setting", "output", "component".
  std::string name;     ///< Its name: tracking.start, recording.folder, oi/pupil/center, pupil.centroid.
  Mark mark = Mark::Changing;
  std::string area;    ///< For the counts: a command's or setting's first path part, an output's library, a component's kind.
  std::string source;  ///< "core", or the plugin that brings it. Only the core's facts are promised here.
  std::vector<std::string> facts;  ///< What it promises if stable, sorted, each starting with surface and name.
};

/// Items from what the commands give: remote.commands' list.
std::vector<InterfaceItem> command_items(const nlohmann::json& commands);

/// The engine's own items (the core's and those of the plugins loaded), in the order surface, name.
std::vector<InterfaceItem> describe_interfaces(Engine& engine);

/// The facts of the core's stable items: sorted, one per line, ending in a newline.
std::string promised_facts(const std::vector<InterfaceItem>& items);

/// The full inventory as Markdown: the counts per surface and per area, then every item with its mark.
std::string inventory_text(const std::vector<InterfaceItem>& items);

/// Recorded facts against the engine's. `broken`: promised and gone. `added`: stable now, not recorded.
struct FactsDiff {
  std::vector<std::string> broken;
  std::vector<std::string> added;
  [[nodiscard]] bool same() const { return broken.empty() && added.empty(); }
};
FactsDiff compare_facts(const std::string& recorded, const std::string& current);

/// Both, sorted: recording only adds (what the update run writes).
std::string merge_facts(const std::string& recorded, const std::string& current);

}  // namespace oi
