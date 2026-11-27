// A one-off (PLUGINS-SPEC 8.15, step 2), hidden: [.write_rig_values].
//
// Writes the rig values of the built-in profiles into their files, so the rig is the profile's like a user's: for each profile (the
// core's src/core/profiles and each plugin's profiles) it loads it and takes what the source type offers (camera_rig(), rig_shared(),
// eye_population(), and what each camera sees), the profile's own rig values over them, and writes into the file's "settings" every one
// that differs from the declared default. Nothing else in the file changes. It depends on the offers, so it is deleted with them (step 3).
//
//   openiris_tests "[.write_rig_values]"
//
// The lights: with OPENIRIS_WRITE_RIG_LIGHTS set (and nothing else), a profile's lights in the old form (x y z only) are rewritten with each aimed at the
// nearer eye's usual place and the default beam, which is what a light added by hand starts as; the rendered eyes' presets are no longer settings, so
// the offers no longer say which camera a light belonged to.
//
// With OPENIRIS_WRITE_RIG_FOLDER set to a folder of user profiles, it writes into those (the same way) in place of the built-in ones: copy
// the folder first, and compare.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "openiris/eye_population.hpp"
#include "openiris/rig.hpp"
#include "openiris/source.hpp"
#include "openiris/tracker.hpp"

using namespace oi;
using Json = nlohmann::json;
using OrderedJson = nlohmann::ordered_json;
namespace fs = std::filesystem;

namespace {

/// The text span of a profile's "settings" object, from its '{' to its '}' (the keys of the top level are read as a JSON reader does).
bool settings_span(const std::string& text, std::size_t& open, std::size_t& close) {
  auto skip_string = [&](std::size_t i) {  // i at the opening quote: the index after the closing one
    for (++i; i < text.size(); ++i) {
      if (text[i] == '\\') ++i;
      else if (text[i] == '"') return i + 1;
    }
    return text.size();
  };
  int depth = 0;
  for (std::size_t i = 0; i < text.size();) {
    const char c = text[i];
    if (c == '"') {
      const std::size_t end = skip_string(i);
      if (depth == 1 && text.compare(i, end - i, "\"settings\"") == 0) {
        std::size_t j = end;
        while (j < text.size() && std::isspace(static_cast<unsigned char>(text[j]))) ++j;
        if (j < text.size() && text[j] == ':') {
          ++j;
          while (j < text.size() && std::isspace(static_cast<unsigned char>(text[j]))) ++j;
          if (j < text.size() && text[j] == '{') {
            open = j;
            int d = 0;
            for (std::size_t k = j; k < text.size();) {
              if (text[k] == '"') {
                k = skip_string(k);
                continue;
              }
              if (text[k] == '{') ++d;
              if (text[k] == '}' && --d == 0) {
                close = k;
                return true;
              }
              ++k;
            }
          }
        }
      }
      i = end;
      continue;
    }
    if (c == '{' || c == '[') ++depth;
    if (c == '}' || c == ']') --depth;
    ++i;
  }
  return false;
}

/// The old form of the lights' text, "x y z; x y z", read: each aimed at the nearer eye's usual place with the default beam. Empty: not that form.
std::string upgraded_lights(const std::string& text) {
  std::vector<RigLight> lights;
  std::stringstream all(text);
  for (std::string one; std::getline(all, one, ';');) {
    std::stringstream in(one);
    double x, y, z;
    if (!(in >> x)) {
      if (one.find_first_not_of(" \t") == std::string::npos) continue;
      return {};
    }
    if (!(in >> y >> z)) return {};
    std::string more;
    if (in >> more) return {};  // already has its direction
    lights.push_back(light_aimed_at_nearest_eye(x, y, z));
  }
  return lights.empty() ? std::string() : lights_text(lights);
}

bool is_rig_value(const std::string& path) { return path == kRigCameras || is_camera_rig_path(path) || rig_shared_path(path) || path == kSubjectPopulation; }

}  // namespace

TEST_CASE("write the rig values of the built-in profiles into their files", "[.write_rig_values]") {
  const fs::path root = OPENIRIS_SOURCE_DIR;
  const char* folder = std::getenv("OPENIRIS_WRITE_RIG_FOLDER");
  std::vector<fs::path> files;
  if (folder != nullptr) {
    for (const auto& e : fs::directory_iterator(folder)) {
      if (e.path().extension() == ".json") files.push_back(e.path());
    }
  } else {
    for (const auto& e : fs::directory_iterator(root / "src" / "core" / "profiles")) {
      if (e.path().extension() == ".json") files.push_back(e.path());
    }
    for (const auto& plugin : fs::directory_iterator(root / "plugins")) {
      const fs::path dir = plugin.path() / "profiles";
      if (!fs::is_directory(dir)) continue;
      for (const auto& e : fs::directory_iterator(dir)) {
        if (e.path().extension() == ".json") files.push_back(e.path());
      }
    }
  }
  std::sort(files.begin(), files.end());
  REQUIRE_FALSE(files.empty());

  int written = 0;
  for (const auto& file : files) {
    std::ifstream in(file);
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    in.close();
    const Json profile = Json::parse(text);
    const std::string name = profile.at("name");
    if (std::getenv("OPENIRIS_WRITE_RIG_LIGHTS") != nullptr) {
      const std::string old = profile.contains("settings") && profile["settings"].contains(kRigLights) && profile["settings"][kRigLights].is_string()
                                  ? profile["settings"][kRigLights].get<std::string>()
                                  : std::string();
      const std::string upgraded = upgraded_lights(old);
      if (upgraded.empty()) continue;
      std::size_t open = 0, close = 0;
      REQUIRE(settings_span(text, open, close));
      OrderedJson settings = OrderedJson::parse(text.substr(open, close - open + 1));
      settings[kRigLights] = upgraded;
      std::string body = "{";
      std::size_t i = 0;
      for (const auto& [k, v] : settings.items()) body += (i++ ? ",\n    " : "\n    ") + OrderedJson(k).dump() + ": " + v.dump();
      body += "\n  }";
      text.replace(open, close - open + 1, body);
      std::ofstream out(file);
      out << text;
      std::printf("%-60s lights upgraded\n", fs::relative(file, folder != nullptr ? fs::path(folder) : root).string().c_str());
      continue;
    }

    Tracker t;
    if (folder != nullptr) t.settings().set("profiles.folder", std::string(folder));
    try {
      for (const auto& problem : t.load_profile(name)) std::printf("%s: %s\n", name.c_str(), problem.c_str());
    } catch (const std::exception& e) {  // a profile in a form that no longer loads
      std::printf("%-60s skipped: %s\n", fs::relative(file, folder != nullptr ? fs::path(folder) : root).string().c_str(), e.what());
      continue;
    }
    FrameSource* source = t.source();
    REQUIRE(source != nullptr);

    // What the source type offers, as the profile loaded it.
    const int n = static_cast<int>(source->cameras().size());
    Json values = rig_shared_values(source->rig_shared().value_or(RigShared{}));
    values[kRigCameras] = n;
    for (int c = 0; c < n; ++c) {
      values.update(camera_rig_values(c, source->camera_rig(c).value_or(default_camera_rig(source->eye_seen_by(c)))));
      values[camera_sees_path(c)] = camera_view_of(*source, c);
    }
    if (const std::string population = source->eye_population(); !population.empty()) values[kSubjectPopulation] = population;
    // The profile's own over them.
    if (profile.contains("settings")) {
      for (const auto& [path, v] : profile["settings"].items()) {
        if (is_rig_value(path)) values[path] = v;
      }
    }
    // Only what differs from the declared default.
    Json defaults = Json::object();
    for (const auto& d : t.settings().descriptors()) defaults[d.path] = Settings::value_to_json(d.default_value);
    std::vector<std::pair<std::string, Json>> add;
    for (const auto& [path, v] : values.items()) {
      if (!defaults.contains(path)) continue;  // a camera past the rig's, not declared
      if (v == defaults[path]) continue;
      if (v.is_number() && defaults[path].is_number() && std::abs(v.get<double>() - defaults[path].get<double>()) < 1e-9) continue;  // rounding noise
      if (profile.contains("settings") && profile["settings"].contains(path)) continue;  // already there
      add.emplace_back(path, v);
    }

    std::size_t open = 0, close = 0;
    REQUIRE(settings_span(text, open, close));
    OrderedJson settings = OrderedJson::parse(text.substr(open, close - open + 1));
    std::vector<std::string> keys;
    for (const auto& [k, v] : settings.items()) keys.push_back(k);
    const bool sorted = std::is_sorted(keys.begin(), keys.end());
    for (const auto& [path, v] : add) settings[path] = OrderedJson::parse(v.dump());
    std::vector<std::pair<std::string, OrderedJson>> list;
    for (const auto& [k, v] : settings.items()) list.emplace_back(k, v);
    if (sorted) {
      std::stable_sort(list.begin(), list.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    } else {
      std::stable_sort(list.begin() + static_cast<std::ptrdiff_t>(keys.size()), list.end(),
                       [](const auto& a, const auto& b) { return a.first < b.first; });
    }
    std::string body = "{";
    for (std::size_t i = 0; i < list.size(); ++i) {
      body += (i ? ",\n    " : "\n    ") + OrderedJson(list[i].first).dump() + ": " + list[i].second.dump();
    }
    body += list.empty() ? "}" : "\n  }";
    text.replace(open, close - open + 1, body);
    std::ofstream out(file);
    REQUIRE(out.good());
    out << text;
    out.close();
    written += static_cast<int>(add.size());
    std::printf("%-60s +%zu values, %d camera(s)\n", fs::relative(file, root).string().c_str(), add.size(), n);
  }
  std::printf("%d values written in %zu profiles\n", written, files.size());
}
