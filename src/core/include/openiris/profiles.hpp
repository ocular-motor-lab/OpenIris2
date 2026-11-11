// Profiles (spec 13.1): what users choose. A profile names the frame source, its steps
// (PLUGINS-SPEC 18) and settings. Built-in profiles ship with OpenIris 2 and are read-only; users
// save their own copies, stored as JSON files:
//
//   {
//     "openiris2_profile": 1,
//     "name": "My rig",
//     "description": "...",
//     "source": {"type": "synthetic"},
//     "pipeline": {"eye": ["pupil.centroid.approx", "glints.blob", "pupil.centroid"]},
//     "calibration": ["gaze.eye_model"],
//     "settings": {"pipeline.pupil.threshold": 55, ...}
//   }
//
// Settings are layered (spec 13.2): defaults, then the profile's values; a value a profile doesn't
// give keeps its default.
#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace oi {

struct ProfileInfo {
  std::string name;
  std::string description;
  bool built_in = false;
  std::filesystem::path file;  ///< Empty for built-in profiles.
  /// The plugins it uses that are off on this computer (PLUGINS-SPEC 21.4): loading it fails
  /// until they're turned on.
  std::vector<std::string> needs = {};
};

/// The profiles that ship with OpenIris 2.
const std::vector<nlohmann::json>& built_in_profiles();

/// A file name for a profile name ("My rig" → "My rig.json"), refusing path separators.
std::string profile_file_name(const std::string& name);

/// The plugins a profile uses, by name, in the order it uses them: its source's and its steps'
/// (plugin_giving()); the core's left out, and what no plugin gives.
std::vector<std::string> plugins_used(const nlohmann::json& profile);

/// Of those, the ones that are off on this computer.
std::vector<std::string> plugins_off_for(const nlohmann::json& profile);

/// Checks a profile's structure. Returns a list of problems (empty if fine).
std::vector<std::string> validate_profile(const nlohmann::json& profile);

}  // namespace oi
