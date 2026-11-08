// Profiles (spec 13.1): what users choose. A profile names the frame source, the stage in each
// pipeline slot, and settings. Built-in profiles ship with OpenIris 2 and are read-only; users
// save their own copies, stored as JSON files:
//
//   {
//     "openiris2_profile": 1,
//     "name": "My rig",
//     "description": "...",
//     "source": {"type": "synthetic"} | {"type": "video", "files": [...]} | {"type": "recording", "folder": "..."},
//     "pipeline": {"pupil_approx": "pupil.centroid.approx", "pupil": "pupil.centroid"},
//     "settings": {"pipeline.pupil.threshold": 55, ...}
//   }
//
// Settings are layered (spec 13.2): defaults, then the profile's values. Values missing from a
// profile keep their defaults, so a profile saved by an older version still loads.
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
};

/// The profiles that ship with OpenIris 2.
const std::vector<nlohmann::json>& built_in_profiles();

/// A file name for a profile name ("My rig" → "My rig.json"), refusing path separators.
std::string profile_file_name(const std::string& name);

/// Checks a profile's structure. Returns a list of problems (empty if fine).
std::vector<std::string> validate_profile(const nlohmann::json& profile);

}  // namespace oi
