#include "openiris/interfaces.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <sstream>

#include "openiris/commands.hpp"
#include "openiris/component_catalog.hpp"
#include "openiris/engine.hpp"
#include "openiris/output_store.hpp"
#include "openiris/recording.hpp"
#include "openiris/remote.hpp"
#include "openiris/settings.hpp"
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

/// A number as text, whole when it is; a word (a capacity of "lights", the rig's limit) as it is.
std::string number_text(const Json& n) {
  if (n.is_string()) return n.get<std::string>();
  return n.is_number_integer() ? std::to_string(n.get<long long>()) : n.dump();
}

/// "1 field", "2 fields".
std::string count_of(std::size_t n, const std::string& noun) { return std::to_string(n) + " " + noun + (n == 1 ? "" : "s"); }

/// The first sentence of a help text, short enough for a list.
std::string first_sentence(const std::string& text) {
  std::string out = text.substr(0, text.find(". "));
  if (!out.empty() && out.back() == '.') out.pop_back();
  if (out.size() > 110) out = out.substr(0, 107) + "...";
  return out;
}

Mark mark_from(const Json& j) { return j.value("mark", "changing") == "stable" ? Mark::Stable : Mark::Changing; }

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

const char* kSurfaces[] = {"command", "setting", "output", "component", "format"};
const char* surface_title(const std::string& surface) {
  if (surface == "command") return "Commands";
  if (surface == "setting") return "Settings";
  if (surface == "output") return "Outputs";
  if (surface == "format") return "Formats";
  return "Components";
}

}  // namespace

std::vector<InterfaceItem> command_items(const Json& commands) {
  std::vector<InterfaceItem> items;
  for (const auto& c : commands) {
    InterfaceItem item;
    item.surface = "command";
    item.name = c.at("name").get<std::string>();
    item.mark = mark_from(c);
    item.area = before(item.name, '.');
    item.source = "core";
    item.detail = first_sentence(c.value("help", ""));
    // The states it is allowed in may grow, never shrink; a query stays a query.
    item.facts.push_back(fact("command", item.name));
    for (const auto& state : split(c.value("allowed", ""), ", ")) item.facts.push_back(fact("command", item.name, {"state", state}));
    if (c.value("query", false)) item.facts.push_back(fact("command", item.name, {"query"}));
    finish(item);
    items.push_back(std::move(item));
  }
  return items;
}

std::vector<InterfaceItem> setting_items(const Json& settings) {
  std::vector<InterfaceItem> items;
  for (const auto& j : settings) {
    InterfaceItem item;
    item.surface = "setting";
    // A per-eye setting is one item: its base path, stored as base.left and base.right.
    const std::string path = j.at("path").get<std::string>();
    const bool per_eye = j.contains("base") || j.value("per_eye", false);
    item.name = j.contains("base") ? j["base"].get<std::string>() : path;
    item.mark = mark_from(j);
    item.area = before(item.name, '.');
    item.source = j.value("source", "core");
    const std::string type = j.at("type").get<std::string>();
    const std::string units = j.value("units", "");
    // The names, types, units and choices are the promise; a default, a range and a help text may change.
    item.facts.push_back(fact("setting", item.name));
    item.facts.push_back(fact("setting", item.name, {"type", type}));
    if (!units.empty()) item.facts.push_back(fact("setting", item.name, {"units", units}));
    if (per_eye) item.facts.push_back(fact("setting", item.name, {"per_eye"}));
    std::string choices;
    for (const auto& c : j.value("choices", Json::array())) {
      item.facts.push_back(fact("setting", item.name, {"choice", c.get<std::string>()}));
      choices += (choices.empty() ? "" : ", ") + c.get<std::string>();
    }
    item.detail = type + (units.empty() ? "" : " " + units) + (per_eye ? ", per eye" : "") + (choices.empty() ? "" : ": " + choices);
    finish(item);
    items.push_back(std::move(item));
  }
  return items;
}

std::vector<InterfaceItem> component_items(const Json& components, const Json& definitions) {
  std::set<std::string> stable_outputs;
  for (const auto& d : definitions) {
    if (d.value("status", "draft") == "stable") stable_outputs.insert(d.at("id").get<std::string>());
  }
  std::vector<InterfaceItem> items;
  for (const auto& c : components) {
    InterfaceItem item;
    item.surface = "component";
    item.name = c.at("id").get<std::string>();
    const std::string kind = c.value("kind", "");
    item.mark = mark_from(c);
    item.area = kind;
    item.source = c.value("plugin", "core");
    // What keeps a profile loading and its columns appearing (D546): the stable outputs it gives, a list that grows as outputs are
    // promoted, and the inputs it requires, a list that may only shrink (compare_facts). What it reads when it is there, and what
    // it gives that is still changing, are not facts.
    item.facts.push_back(fact("component", item.name));
    item.facts.push_back(fact("component", item.name, {"kind", kind}));
    if (const std::string family = c.value("family", ""); !family.empty()) item.facts.push_back(fact("component", item.name, {"family", family}));
    const Json none = Json::array();
    std::size_t required = 0, stable = 0;
    for (const auto& in : c.value("inputs", none)) {
      if (!in.value("required", false)) continue;
      ++required;
      item.facts.push_back(fact("component", item.name, {"requires", in.at("id").get<std::string>()}));
    }
    for (const auto& out : c.value("outputs", none)) {
      const std::string id = out.at("id").get<std::string>();
      if (stable_outputs.count(id) == 0) continue;
      ++stable;
      item.facts.push_back(fact("component", item.name, {"provides", id}));
    }
    // A procedure with a mark of its own (a calibration's): its ID under its component, and each input it needs, a list that
    // may only shrink, as the component's.
    std::size_t promised = 0;
    for (const auto& p : c.value("procedures", none)) {
      if (p.value("mark", "changing") != "stable") continue;
      ++promised;
      const std::string procedure = p.at("id").get<std::string>();
      item.facts.push_back(fact("component", item.name, {"procedure", procedure}));
      for (const auto& in : p.value("inputs", none)) {
        if (in.value("required", false)) item.facts.push_back(fact("component", item.name, {"procedure", procedure, "requires", in.at("id").get<std::string>()}));
      }
    }
    item.detail = kind + ": requires " + std::to_string(required) + " of " + count_of(c.value("inputs", none).size(), "input") + ", gives " +
                  std::to_string(c.value("outputs", none).size()) + " (" + std::to_string(stable) + " stable), " +
                  count_of(c.value("settings", none).size(), "setting");
    if (const auto n = c.value("procedures", none).size(); n > 0) item.detail += ", " + count_of(n, "procedure") + " (" + std::to_string(promised) + " stable)";
    finish(item);
    items.push_back(std::move(item));
  }
  return items;
}

namespace {

/// A field's facts, and those of the fields in its list items (their path joined by a dot): its place, type and units, the values a
/// label may have, how many entries a list or vector may hold (the columns it makes), and the columns' signs (by part, when a field has
/// several) and the Euler angles' axes. A default (of the size) is not promised.
void field_facts(const std::string& output, const std::string& parent, const Json& fields, std::vector<std::string>& facts) {
  for (const auto& f : fields) {
    const std::string path = parent + f.at("id").get<std::string>();
    std::vector<std::string> rest = {"field", path, f.value("type", "")};
    // Units: one for every part of the field, or by part (an ellipse's angle is deg, its axes px).
    const bool units_by_part = f.contains("units") && f["units"].is_object();
    if (!units_by_part) {
      if (const std::string units = f.value("units", ""); !units.empty()) rest.push_back(units);
    }
    facts.push_back(fact("output", output, rest));
    if (units_by_part) {
      for (const auto& [part, unit] : f["units"].items()) facts.push_back(fact("output", output, {"field", path, "units", part, unit.get<std::string>()}));
    }
    for (const auto& v : f.value("values", Json::array())) facts.push_back(fact("output", output, {"field", path, "value", v.get<std::string>()}));
    // A size is a number, or {setting, default, capacity}: the capacity is what the columns are made for (a number, or "lights": the rig's).
    for (const char* key : {"max", "length"}) {
      if (!f.contains(key)) continue;
      const Json& size = f[key];
      if (size.is_number()) {
        facts.push_back(fact("output", output, {"field", path, key, number_text(size)}));
      } else {
        if (size.contains("capacity")) facts.push_back(fact("output", output, {"field", path, key, number_text(size["capacity"])}));
        if (size.contains("setting")) facts.push_back(fact("output", output, {"field", path, std::string(key) + "_setting", size["setting"].get<std::string>()}));
      }
    }
    // A list with an item per light: the producing step's setting and its value that say the lights are known.
    if (f.contains("by_light")) {
      facts.push_back(fact("output", output, {"field", path, "by_light_setting", f["by_light"].value("setting", "")}));
      facts.push_back(fact("output", output, {"field", path, "by_light_value", f["by_light"].value("value", "")}));
    }
    // Signs: one entry for a field of one column, else one for each column by its part.
    if (f.contains("signs")) {
      if (f["signs"].is_object()) {
        for (const auto& [part, sign] : f["signs"].items()) facts.push_back(fact("output", output, {"field", path, "signs", part, sign.get<std::string>()}));
      } else {
        facts.push_back(fact("output", output, {"field", path, "signs", f["signs"].get<std::string>()}));
      }
    }
    if (f.contains("axis_names")) {
      for (const auto& [axis, name] : f["axis_names"].items()) facts.push_back(fact("output", output, {"field", path, "axis", axis, name.get<std::string>()}));
    }
    if (f.contains("item")) field_facts(output, path + ".", f["item"], facts);
  }
}

}  // namespace

std::vector<InterfaceItem> output_items(const Json& definitions) {
  std::vector<InterfaceItem> items;
  for (const auto& d : definitions) {
    InterfaceItem item;
    item.surface = "output";
    item.name = d.at("id").get<std::string>();
    const std::string status = d.value("status", "draft");
    item.mark = status == "stable" ? Mark::Stable : Mark::Changing;
    item.area = before(item.name, '/');
    item.source = d.value("source", "core");
    item.facts.push_back(fact("output", item.name));
    for (const char* key : {"kind", "scope"}) {
      if (d.contains(key)) item.facts.push_back(fact("output", item.name, {key, d[key].get<std::string>()}));
    }
    field_facts(item.name, "", d.value("fields", Json::array()), item.facts);
    item.detail = status + ", " + d.value("kind", "") + (d.contains("scope") ? ", per " + d["scope"].get<std::string>() : "") + ", " +
                  count_of(d.value("fields", Json::array()).size(), "field");
    finish(item);
    items.push_back(std::move(item));
  }
  return items;
}

namespace {

/// The settings the engine has: as settings.describe lists them, with each one's mark.
Json engine_settings(const Settings& settings) {
  Json list = Json::array();
  for (const auto& d : settings.descriptors()) {
    Json j = describe(d);
    j["mark"] = to_string(settings.mark_of(d.path));
    list.push_back(std::move(j));
  }
  return list;
}

/// Adds the items whose names are not there yet.
void add_new(std::vector<InterfaceItem>& items, std::vector<InterfaceItem> more) {
  std::set<std::pair<std::string, std::string>> have;
  for (const auto& i : items) have.insert({i.surface, i.name});
  for (auto& i : more) {
    if (have.insert({i.surface, i.name}).second) items.push_back(std::move(i));
  }
}

}  // namespace

std::vector<InterfaceItem> format_items() {
  // The recording folder's text files carry one version integer, written once in the sidecar (#63, docs/interfaces.md). What is
  // promised is where it is and its name; the number is the engine's to raise for a break (#80), and a build still opens the older ones.
  auto item = [](const std::string& name, const std::string& detail, std::vector<std::string> facts) {
    InterfaceItem i;
    i.surface = "format";
    i.name = name;
    i.mark = Mark::Stable;
    i.area = "text files";
    i.source = "core";
    i.detail = detail;
    i.facts = std::move(facts);
    std::sort(i.facts.begin(), i.facts.end());
    return i;
  };
  InterfaceItem recording =
      item("recording", "the version integer of the recording folder's text files (`" + std::string(kRecordingVersionKey) + "` in the sidecar)",
           {fact("format", "recording"), fact("format", "recording", {"version_key", kRecordingVersionKey}),
            fact("format", "recording", {"version_file", "_samples.json"})});
  // The rest of the folder's text files promise their keys and columns, which only grow (D535): a name, not a value or a text.
  std::vector<std::string> sidecar{fact("format", "recording.sidecar")}, samples{fact("format", "recording.samples")},
      events{fact("format", "recording.events")}, frames{fact("format", "recording.frames")}, log{fact("format", "recording.log")};
  for (const char* k : kSidecarStableKeys) sidecar.push_back(fact("format", "recording.sidecar", {"key", k}));
  for (const char* k : kTimingColumns) samples.push_back(fact("format", "recording.samples", {"timing_column", k}));
  // Columns carry their place: the file reads by name, but a later build keeps the order and adds at the end.
  for (std::size_t i = 0; i < kEventColumns.size(); ++i) events.push_back(fact("format", "recording.events", {"column", std::to_string(i + 1), kEventColumns[i]}));
  for (std::size_t i = 0; i < kFrameColumns.size(); ++i) frames.push_back(fact("format", "recording.frames", {"column", std::to_string(i + 1), kFrameColumns[i]}));
  for (const char* k : kLogKeys) log.push_back(fact("format", "recording.log", {"key", k}));
  return {item("recording.events", "`_events.tsv`: its columns, in order (the event types and the fields in `data` are not promised)", events),
          item("recording.frames", "`_frames.tsv`: its columns, in order", frames),
          item("recording.log", "`_log.jsonl`: its keys (the category names and the `message` texts are not promised)", log),
          std::move(recording),
          item("recording.samples", "`_samples.tsv`: tab-separated with a header row, `NaN` for a missing value, the timing columns, the columns of the stable outputs", samples),
          item("recording.sidecar", "`_samples.json`: its top-level keys (what is inside `settings`, `plugins` and `analysis` is not promised)", sidecar)};
}

std::vector<InterfaceItem> describe_interfaces(Engine& engine) {
  const Settings& settings = engine.tracker().settings();
  std::vector<InterfaceItem> items = command_items(describe_commands(engine.tracker().commands()));
  // A setting is one item however many places declare it: the engine's own and a component's (a source is a component:
  // every source's settings are there, not only those of the one in use).
  add_new(items, setting_items(engine_settings(settings)));
  const Json components = describe_components();
  for (const auto& c : components) {
    Json list = c.value("settings", Json::array());
    for (auto& s : list) s["source"] = c.value("plugin", "core");
    add_new(items, setting_items(list));
  }
  const Json definitions = output_definitions();
  add_new(items, output_items(definitions));
  add_new(items, component_items(components, definitions));
  add_new(items, format_items());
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
         "channels) is in docs/interfaces.md. Settings are those of the engine and of every component, the sources among them "
         "(one that plays a person's files, the videos or a recording, can't be made without them, so its settings are not "
         "listed); a per-eye setting is one item.\n\n";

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
            << (i->source == "core" ? "" : " (" + i->source + ")") << (i->detail.empty() ? "" : ": " + i->detail) << "\n";
      }
    }
  }
  return out.str();
}

namespace {

/// The fact a need is of: "component  <ID>" for "component  <ID>  requires  <output>", and "component  <ID>  procedure  <P>"
/// for a need of one of its procedures; empty for any other fact.
std::string needing(const std::string& line) {
  const auto parts = split(line, "  ");
  if (parts.size() < 4 || parts[0] != "component" || parts[parts.size() - 2] != "requires") return {};
  std::string owner = parts[0];
  for (std::size_t i = 1; i + 2 < parts.size(); ++i) owner += "  " + parts[i];
  return owner;
}

}  // namespace

FactsDiff compare_facts(const std::string& recorded, const std::string& current) {
  const auto then = fact_lines(recorded);
  const auto now = fact_lines(current);
  FactsDiff diff;
  // Every fact but a need only grows: one recorded that the engine no longer has is broken.
  for (const auto& line : then) {
    if (now.count(line) == 0 && needing(line).empty()) diff.broken.push_back(line);
  }
  // A need goes the other way (D546): the engine may come to have fewer than were recorded, never more. One the record does not
  // have is new with what it is of (a component, or a procedure of one), when the record does not promise that yet; else the
  // component has come to require an input, which is what stops a profile from loading, or the procedure to need one.
  for (const auto& line : now) {
    if (then.count(line) != 0) continue;
    const std::string of = needing(line);
    const bool promised = !of.empty() && then.count(of) != 0;
    (promised ? diff.new_needs : diff.added).push_back(line);
  }
  return diff;
}

std::string merge_facts(const std::string& recorded, const std::string& current) {
  std::string out;
  for (const auto& line : split(recorded, "\n")) {
    if (line[0] == '#') out += line + "\n";  // the file's own header stays
  }
  // What was recorded and what is new: never a need of a component already promised (compare_facts).
  std::set<std::string> lines = fact_lines(recorded);
  const FactsDiff diff = compare_facts(recorded, current);
  lines.insert(diff.added.begin(), diff.added.end());
  for (const auto& line : lines) out += line + "\n";
  return out;
}

}  // namespace oi
