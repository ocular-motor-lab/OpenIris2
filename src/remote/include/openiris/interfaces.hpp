// The inventory of the external surfaces, made from the engine (#62, docs/interfaces.md): commands,
// settings, outputs and components describe themselves, so the list cannot drift from the code. A fifth,
// the formats, holds what a file format promises that the engine knows (the recording's version key).
//
// Every item has a mark (mark.hpp). What the stable ones promise is written as *facts*, one per
// line, each the smallest thing that can be added or taken away:
//
//   command  tracking.start
//   command  tracking.start  state  idle
//
// docs/interfaces/promised.txt holds the facts of the stable items. tests/test_interfaces.cpp
// compares it with the engine: a fact that is gone is a break (#80), a stable fact the file doesn't
// have yet is new and must be recorded (OI_UPDATE_GOLDEN=1, which only adds). One fact is read the
// other way (D546): an input a stable component requires. The engine may come to have fewer of those
// than the file, never more.
//
// The full inventory, every item with its mark, is printed on demand by `openiris2-serve --interfaces`.
#pragma once

#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "openiris/mark.hpp"

namespace oi {

class Engine;

/// A command, a setting, an output, a component or a file format, and what it promises.
struct InterfaceItem {
  std::string surface;  ///< "command", "setting", "output", "component", "format".
  std::string name;     ///< Its name: tracking.start, recording.folder, oi/pupil/center, oi.pupil.centroid.
  Mark mark = Mark::Changing;
  std::string area;    ///< For the counts: a command's or setting's first path part, an output's library, a component's kind.
  std::string source;  ///< "core", or the plugin that brings it. Only the core's facts are promised here.
  std::string detail;  ///< For the inventory, a few words: a setting's type and units, an output's status, a command's help.
  std::vector<std::string> facts;  ///< What it promises if stable, sorted, each starting with surface and name.
};

/// Items from what the commands give: remote.commands' list.
std::vector<InterfaceItem> command_items(const nlohmann::json& commands);

/// Items from what the settings give, as `settings.describe` lists them (path, type, units, choices, `mark`, and `base` for a
/// per-eye setting, which is then one item under its base path) or a component's settings in components.describe (`per_eye`).
/// An entry may name its plugin in `source`.
std::vector<InterfaceItem> setting_items(const nlohmann::json& settings);

/// Items from what components.describe gives, and the output definitions (outputs.describe's) that say which outputs are stable.
/// A component's facts (D546): its ID, kind and family, `provides` for each stable output it gives and `requires` for each input
/// it requires. What it reads when it is there, and what it gives that is still changing, are not facts. For each of its
/// procedures marked stable (a calibration's), `procedure <ID>` and `procedure <ID> requires <output>` for each input the
/// procedure needs. Its `mark`, and `plugin` as the source. Its settings are items of their own (setting_items).
std::vector<InterfaceItem> component_items(const nlohmann::json& components, const nlohmann::json& definitions);

/// Items from what outputs.describe gives: the definition files as written. The mark is the file's `status`: stable is stable,
/// draft and proposed are changing. Its facts are its ID, kind and scope, and each field's place, type, units, values and size.
std::vector<InterfaceItem> output_items(const nlohmann::json& definitions);

/// The file formats' items: the recording folder's text files, whose version integer (`openiris2_recording` in the sidecar) is promised.
std::vector<InterfaceItem> format_items();

/// The engine's own items (the core's and those of the plugins loaded), in the order surface, name: its commands, every setting
/// (the engine's, every component's and every kind of source's), every output definition, every component and the file formats.
std::vector<InterfaceItem> describe_interfaces(Engine& engine);

/// The facts of the core's stable items: sorted, one per line, ending in a newline.
std::string promised_facts(const std::vector<InterfaceItem>& items);

/// The full inventory as Markdown: the counts per surface and per area, then every item with its mark.
std::string inventory_text(const std::vector<InterfaceItem>& items);

/// Recorded facts against the engine's. `broken`: promised and gone. `added`: stable now, not recorded. `new_needs`: an input
/// that a component already recorded has come to require (`component  <ID>  requires  <output>`), or a procedure already
/// recorded to need (`component  <ID>  procedure  <P>  requires  <output>`), which it promised never to do (D546); a need
/// recorded and gone is no break, and one of a component or a procedure not recorded yet is `added` with it.
struct FactsDiff {
  std::vector<std::string> broken;
  std::vector<std::string> added;
  std::vector<std::string> new_needs;
  [[nodiscard]] bool same() const { return broken.empty() && added.empty() && new_needs.empty(); }
};
FactsDiff compare_facts(const std::string& recorded, const std::string& current);

/// What was recorded and what is `added`, sorted: recording only adds (what the update run writes), and never a new need.
std::string merge_facts(const std::string& recorded, const std::string& current);

}  // namespace oi
