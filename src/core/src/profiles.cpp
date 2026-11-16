#include "openiris/profiles.hpp"

#include <algorithm>
#include <stdexcept>

#include "openiris/log.hpp"
#include "openiris/plugin.hpp"
#include "openiris/plugin_loader.hpp"
#include "openiris/steps.hpp"

namespace oi {

std::vector<std::string> plugins_used(const nlohmann::json& profile) {
  std::vector<std::string> out;
  auto use = [&](const std::string& id) {
    const std::string p = plugin_giving(id);
    if (!p.empty() && p != "core" && std::find(out.begin(), out.end(), p) == out.end()) out.push_back(p);
  };
  if (profile.contains("source") && profile["source"].is_object()) use(profile["source"].value("type", ""));
  auto steps = [&](const nlohmann::json& list, const char* what) {
    try {
      for (const auto& s : steps_from_json(list, what)) use(s.plugin);
    } catch (const std::invalid_argument&) {
      // A list that isn't one: validate_profile() and loading say so.
    }
  };
  if (profile.contains("pipeline") && profile["pipeline"].is_object()) {
    for (const char* key : {"frameset", "eye"}) {
      if (profile["pipeline"].contains(key)) steps(profile["pipeline"][key], key);
    }
  }
  for (const char* key : {"calibration", "analysis"}) {
    if (profile.contains(key)) steps(profile[key], key);
  }
  return out;
}

std::vector<std::string> plugins_off_for(const nlohmann::json& profile) {
  std::vector<std::string> out;
  for (const auto& p : plugins_used(profile)) {
    if (!plugin_on(p)) out.push_back(p);
  }
  return out;
}

namespace {

/// The core's own profiles: those that need no plugin. A profile that uses a plugin comes with it,
/// in its profiles/ folder (PLUGINS-SPEC 22.4), and is listed in its group (UI-SPEC 4).
const std::vector<nlohmann::json>& core_profiles() {
  static const std::vector<nlohmann::json> profiles = {
      {
          {"openiris2_profile", 1},
          {"name", "Basic synthetic eyes, 1000 Hz"},
          {"description", "Two synthetic cameras with exact ground truth, at the headline rate."},
          {"source", {{"type", "synthetic"}}},
          {"pipeline", {{"eye", {"pupil.centroid.approx", "glints.blob", "pupil.centroid"}}}},
          {"calibration", {"gaze.eye_model"}},
          // The rig is the synthetic eyes' own (PLUGINS-SPEC 8.9).
          {"settings", {{"source.synthetic.frame_rate", 1000.0}, {"source.synthetic.noise", 2.0}}},
      },
      {
          {"openiris2_profile", 1},
          {"name", "Basic synthetic eyes, 250 Hz, noisy"},
          {"description", "A lower rate with strong sensor noise and large eye movements: a harder case."},
          {"source", {{"type", "synthetic"}}},
          {"pipeline", {{"eye", {"pupil.centroid.approx", "glints.blob", "pupil.centroid"}}}},
          {"calibration", {"gaze.eye_model"}},
          {"settings",
           {{"source.synthetic.frame_rate", 250.0}, {"source.synthetic.noise", 8.0}, {"source.synthetic.motion", 2.0}}},
      },
      {
          {"openiris2_profile", 1},
          {"name", "Demo video"},
          {"description",
           "Real eyes: the demo videos from the OpenIris repository, one per eye, looping like live cameras (100 "
           "Hz). Torsion from the iris too, its reference loaded with the profile (from the videos' steadiest look)."},
          {"source", {{"type", "samples"}}},
          {"pipeline", {{"eye", {"pupil.centroid.approx", "glints.blob", "pupil.centroid", "torsion.iris"}}}},
          {"calibration", {"gaze.eye_model", "torsion.reference"}},
          // Beside the videos (a built-in profile's relative path is its source's files' folder):
          // made from them, with the test tagged [.demo-calibration].
          {"calibration_file", "JorgeCalibration.json"},
          {"settings", nlohmann::json::object()},
          {"monitor", {{"panels", {"horizontal", "vertical", "oi/torsion/angle"}}}},
      },
      {
          {"openiris2_profile", 1},
          {"name", "Latency test"},
          {"description",
           "Pupil only, no filtering (spec 17.2). In milestone 1 with synthetic eyes; with a camera from milestone 2."},
          {"source", {{"type", "synthetic"}}},
          {"pipeline", {{"eye", {"pupil.centroid.approx", "pupil.centroid"}}}},
          {"calibration", nlohmann::json::array()},
          // No gaze, so no saccades (they read it); and nothing beside the pupil, for the latency.
          {"analysis", nlohmann::json::array()},
          {"settings", {{"pipeline.pupil.angles", 16}, {"source.synthetic.glint", false}}},
      },
  };
  return profiles;
}

}  // namespace

ProfileRegistry& ProfileRegistry::instance() {
  static ProfileRegistry r;
  return r;
}

void register_plugin_profiles(const char* json, PluginContext& plugin) {
  const nlohmann::json list = nlohmann::json::parse(json, nullptr, false);
  if (!list.is_array()) throw std::runtime_error("its profiles aren't a list of profiles");
  // All or none: a bad one is a mistake in the plugin, said when it loads.
  for (const auto& p : list) {
    if (const auto problems = validate_profile(p); !problems.empty()) {
      const std::string name = p.is_object() && p.contains("name") && p["name"].is_string() ? p["name"].get<std::string>() : "";
      throw std::runtime_error("its profile \"" + name + "\" isn't valid: " + problems.front());
    }
  }
  auto& registry = ProfileRegistry::instance();
  for (const auto& p : list) {
    const std::string name = p["name"];
    std::string taken;
    for (const auto& c : core_profiles()) {
      if (c["name"] == name) taken = "the core";
    }
    if (const std::string other = registry.plugin_of(name); taken.empty() && !other.empty() && other != plugin.name) {
      taken = other;
    }
    if (!taken.empty()) {
      log_warning("plugins", plugin.name + "'s profile \"" + name + "\" is left out: " + taken + " has one of that name");
      continue;
    }
    registry.add({name, p});
  }
}

std::vector<nlohmann::json> built_in_profiles() {
  std::vector<nlohmann::json> out = core_profiles();
  for (const auto& p : ProfileRegistry::instance().all()) out.push_back(p.profile);
  return out;
}

std::string profile_file_name(const std::string& name) {
  if (name.empty() || name.find_first_of("/\\:") != std::string::npos || name == "." || name == "..") return {};
  return name + ".json";
}

std::vector<std::string> validate_profile(const nlohmann::json& p) {
  std::vector<std::string> problems;
  if (!p.is_object()) return {"a profile must be a JSON object"};
  if (!p.contains("openiris2_profile")) problems.emplace_back("missing \"openiris2_profile\" (format version)");
  if (!p.contains("name") || !p["name"].is_string() || p["name"].get<std::string>().empty()) {
    problems.emplace_back("missing \"name\"");
  }
  if (p.contains("source")) {
    // Its shape only (PLUGINS-SPEC 22.12): whether the type exists is said when the profile is
    // listed (a plugin that's off) and when it loads (no plugin gives it), as for steps.
    const auto& s = p["source"];
    if (!s.is_object() || !s.contains("type") || !s["type"].is_string() || s["type"].get<std::string>().empty()) {
      problems.emplace_back("\"source\" must be an object with a \"type\"");
    } else if (const std::string type = s["type"]; type == "video") {
      // The core's own sources' fields.
      if (!s.contains("files") || !s["files"].is_array() || s["files"].empty()) problems.emplace_back("video source needs \"files\"");
    } else if (type == "recording") {
      if (!s.contains("folder") || !s["folder"].is_string()) problems.emplace_back("recording source needs \"folder\"");
    }
  }
  if (p.contains("pipeline")) {
    const auto& pl = p["pipeline"];
    if (!pl.is_object()) {
      problems.emplace_back("\"pipeline\" must be an object");
    } else {
      // Two lists of steps (PLUGINS-SPEC 18): each a step object or a plugin's ID.
      for (const auto& [key, list] : pl.items()) {
        if (key != "frameset" && key != "eye") {
          problems.push_back("\"pipeline\": \"" + key + "\" isn't a list of steps (frameset or eye; there are no slots)");
          continue;
        }
        const bool ok = list.is_array() && std::all_of(list.begin(), list.end(), [](const auto& x) {
                          return x.is_string() || (x.is_object() && (x.contains("step") || x.contains("plugin")));
                        });
        if (!ok) problems.push_back("\"pipeline\": \"" + key + "\" must be a list of steps");
      }
    }
  }
  if (p.contains("settings") && !p["settings"].is_object()) problems.emplace_back("\"settings\" must be an object");
  if (p.contains("analysis") && !p["analysis"].is_array()) problems.emplace_back("\"analysis\" must be a list");
  if (p.contains("calibration") && !p["calibration"].is_array()) problems.emplace_back("\"calibration\" must be a list");
  if (p.contains("calibration_file") && (!p["calibration_file"].is_string() || p["calibration_file"].get<std::string>().empty())) {
    problems.emplace_back("\"calibration_file\" must be a calibration file's path");
  }
  if (p.contains("record") && (!p["record"].is_object() || (p["record"].contains("outputs") && !p["record"]["outputs"].is_array()))) {
    problems.emplace_back("\"record\" must be an object with an \"outputs\" list");
  }
  auto string_list = [](const nlohmann::json& j) {
    return j.is_array() && std::all_of(j.begin(), j.end(), [](const auto& x) { return x.is_string(); });
  };
  // The Adjust tab shows what the steps declare as subject parameters (UI-SPEC 8.3); profiles don't
  // choose (2026-11-14).
  if (p.contains("adjust")) {
    problems.emplace_back("\"adjust\" is gone: the Adjust tab shows what the steps declare as subject parameters");
  }
  if (p.contains("monitor")) {
    const auto& m = p["monitor"];
    if (!m.is_object() || (m.contains("panels") && !string_list(m["panels"]))) {
      problems.emplace_back("\"monitor\" must be {\"panels\": [names]}");
    }
  }
  return problems;
}

}  // namespace oi
