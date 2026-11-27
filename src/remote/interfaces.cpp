#include "openiris/interfaces.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <sstream>

#include "openiris/commands.hpp"
#include "openiris/engine.hpp"
#include "openiris/remote.hpp"
#include "openiris/version.hpp"

namespace oi {

namespace {

using Json = nlohmann::json;

/// One fact: surface, name and what follows, separated by two spaces.
std::string fact(const std::string& surface, const std::string& name, const std::vector<std::string>& rest = {}) {
  std::string line = surface + "  " + name;
  for (const auto& r : rest) line += "  " + r;
  return line;
}

std::vector<std::string> split(const std::string& text, const std::string& separator) {
  std::vector<std::string> out;
  std::size_t from = 0;
  while (from <= text.size()) {
    const auto to = text.find(separator, from);
    const std::string part = text.substr(from, to == std::string::npos ? std::string::npos : to - from);
    if (!part.empty()) out.push_back(part);
    if (to == std::string::npos) break;
    from = to + separator.size();
  }
  return out;
}

std::string before(const std::string& text, char c) { return text.substr(0, text.find(c)); }

void finish(InterfaceItem& item) {
  std::sort(item.facts.begin(), item.facts.end());
  item.facts.erase(std::unique(item.facts.begin(), item.facts.end()), item.facts.end());
}

/// The fact lines of a text (a promised.txt, or promised_facts' result): no comments, no blanks.
std::set<std::string> fact_lines(const std::string& text) {
  std::set<std::string> out;
  for (const auto& line : split(text, "\n")) {
    if (line[0] != '#') out.insert(line);
  }
  return out;
}

const char* kSurfaces[] = {"command", "setting", "output", "component"};
const char* surface_title(const std::string& surface) {
  if (surface == "command") return "Commands";
  if (surface == "setting") return "Settings";
  if (surface == "output") return "Outputs";
  return "Components";
}

}  // namespace

std::vector<InterfaceItem> command_items(const Json& commands) {
  std::vector<InterfaceItem> items;
  for (const auto& c : commands) {
    InterfaceItem item;
    item.surface = "command";
    item.name = c.at("name").get<std::string>();
    item.mark = c.value("mark", "changing") == "stable" ? Mark::Stable : Mark::Changing;
    item.area = before(item.name, '.');
    item.source = "core";
    // The states it is allowed in may grow, never shrink; a query stays a query.
    item.facts.push_back(fact("command", item.name));
    for (const auto& state : split(c.value("allowed", ""), ", ")) item.facts.push_back(fact("command", item.name, {"state", state}));
    if (c.value("query", false)) item.facts.push_back(fact("command", item.name, {"query"}));
    finish(item);
    items.push_back(std::move(item));
  }
  return items;
}

std::vector<InterfaceItem> describe_interfaces(Engine& engine) {
  std::vector<InterfaceItem> items = command_items(describe_commands(engine.tracker().commands()));
  std::stable_sort(items.begin(), items.end(), [](const InterfaceItem& a, const InterfaceItem& b) {
    return a.surface != b.surface ? a.surface < b.surface : a.name < b.name;
  });
  return items;
}

std::string promised_facts(const std::vector<InterfaceItem>& items) {
  std::set<std::string> lines;
  for (const auto& item : items) {
    if (item.mark != Mark::Stable || item.source != "core") continue;
    lines.insert(item.facts.begin(), item.facts.end());
  }
  std::string out;
  for (const auto& line : lines) out += line + "\n";
  return out;
}

std::string inventory_text(const std::vector<InterfaceItem>& items) {
  std::ostringstream out;
  out << "# Interface inventory\n\nMade by `openiris2-serve --interfaces` from the engine of build " << build_id()
      << ". Every item has a mark: stable (it only grows, #80) or changing. The hand-written part (file formats and wire "
         "channels) is in docs/interfaces.md.\n\n";

  struct Count {
    int stable = 0, changing = 0;
  };
  std::map<std::string, Count> by_surface;
  std::map<std::string, std::map<std::string, std::vector<const InterfaceItem*>>> by_area;
  for (const auto& item : items) {
    (item.mark == Mark::Stable ? by_surface[item.surface].stable : by_surface[item.surface].changing)++;
    by_area[item.surface][item.area].push_back(&item);
  }

  out << "| Surface | Items | Stable | Changing |\n|---|---|---|---|\n";
  for (const char* surface : kSurfaces) {
    const Count c = by_surface[surface];
    out << "| " << surface_title(surface) << " | " << c.stable + c.changing << " | " << c.stable << " | " << c.changing << " |\n";
  }

  for (const char* surface : kSurfaces) {
    if (by_area[surface].empty()) continue;
    out << "\n## " << surface_title(surface) << "\n";
    for (const auto& [area, list] : by_area[surface]) {
      const auto stable = std::count_if(list.begin(), list.end(), [](const InterfaceItem* i) { return i->mark == Mark::Stable; });
      out << "\n### " << (area.empty() ? "(none)" : area) << ": " << list.size() << " (" << stable << " stable, " << list.size() - stable
          << " changing)\n\n";
      for (const InterfaceItem* i : list) {
        out << "- " << (i->mark == Mark::Stable ? "**stable** " : "") << "`" << i->name << "`"
            << (i->source == "core" ? "" : " (" + i->source + ")") << "\n";
      }
    }
  }
  return out.str();
}

FactsDiff compare_facts(const std::string& recorded, const std::string& current) {
  const auto then = fact_lines(recorded);
  const auto now = fact_lines(current);
  FactsDiff diff;
  std::set_difference(then.begin(), then.end(), now.begin(), now.end(), std::back_inserter(diff.broken));
  std::set_difference(now.begin(), now.end(), then.begin(), then.end(), std::back_inserter(diff.added));
  return diff;
}

std::string merge_facts(const std::string& recorded, const std::string& current) {
  std::string out;
  for (const auto& line : split(recorded, "\n")) {
    if (line[0] == '#') out += line + "\n";  // the file's own header stays
  }
  std::set<std::string> lines = fact_lines(recorded);
  const auto now = fact_lines(current);
  lines.insert(now.begin(), now.end());
  for (const auto& line : lines) out += line + "\n";
  return out;
}

}  // namespace oi
