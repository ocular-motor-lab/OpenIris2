// Profiles (spec 13.1): what users choose. A profile names the frame source, its steps
// (PLUGINS-SPEC 18) and settings. Built-in profiles are read-only: the core's own, and those the
// plugins bring (PLUGINS-SPEC 22.4); users save their own copies, stored as JSON files:
//
//   {
//     "openiris2_profile": 6,
//     "name": "My rig",
//     "description": "...",
//     "source": {"type": "oi.cameras.synthetic"},
//     "pipeline": {"eye": ["oi.pupil_approx.blob", "oi.glints.blob", "oi.pupil.centroid"]},
//     "calibration": ["oi.gaze.eye_model"],
//     "settings": {"pipeline.pupil.threshold": 55, ...}
//   }
//
// Settings are layered (spec 13.2): defaults, then the profile's values; a value a profile doesn't
// give keeps its default.
#pragma once

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

#include "openiris/registry.hpp"

namespace oi {

/// `openiris2_profile` of a profile file: the version of its format (docs/interfaces.md). A profile
/// of another version is refused (validate_profile). 6: a gaze calibration is named by its method
/// (`oi.gaze.eye_model`, `oi.gaze.regression`; D553, PLUGINS-SPEC 25.5) and its
/// settings follow its ID; 5: a source is a component, its type its ID
/// (`oi.cameras.webcam`) and its settings under `source.<its ID without oi>.` (PLUGINS-SPEC 25.6);
/// 4: an output's ID is `<library>/<family>/<what>`
/// (PLUGINS-SPEC 25, D545), in the steps' `inputs` and the record list; 3: a component's ID is
/// `<who>.<family>.<method>` and its settings follow it; 2: the rig in the frame x forward, y right, z down.
inline constexpr int kProfileVersion = 6;

struct ProfileInfo {
  std::string name;
  std::string description;
  bool built_in = false;
  std::filesystem::path file;  ///< Empty for built-in profiles.
  /// The plugins it uses that are off on this computer (PLUGINS-SPEC 21.4): loading it fails
  /// until they're turned on.
  std::vector<std::string> needs = {};
  /// The plugin that brings it (PLUGINS-SPEC 22.4), its group on the start screen (UI-SPEC 4).
  /// Empty: the core's own, or the user's.
  std::string plugin = {};
  /// The profile can only play files: no live camera, so tracking.start is refused for it (PLUGINS-SPEC 22.5, D617).
  bool video_only = false;
};

/// Why a video-only profile does not start live tracking; the engine's answer and what an interface shows.
inline constexpr std::string_view kVideoOnlyReason =
    "This profile can only play files (its pictures exist only as saved files): open a file to process it.";

/// A profile a plugin brings (PLUGINS-SPEC 22.4): a file of its `profiles/` folder, which its build
/// put in its module.
struct PluginProfile {
  std::string name;
  nlohmann::json profile;
};

/// The plugins' profiles, each stamped with its plugin, and taken out while it's off (PLUGINS-SPEC
/// 21.3).
class ProfileRegistry : public Registry<PluginProfile> {
 public:
  static ProfileRegistry& instance();
};

/// The read-only profiles: the core's own, then those of the plugins that are on (PLUGINS-SPEC
/// 22.4), in the order they loaded.
std::vector<nlohmann::json> built_in_profiles();

/// A file name for a profile name ("My rig" → "My rig.json"), refusing path separators.
std::string profile_file_name(const std::string& name);

/// The plugins a profile uses, by name, in the order it uses them: its source's and its steps'
/// (plugin_giving()); the core's left out, and what no plugin gives.
std::vector<std::string> plugins_used(const nlohmann::json& profile);

/// Of those, the ones that are off on this computer.
std::vector<std::string> plugins_off_for(const nlohmann::json& profile);

/// Checks a profile's structure. Returns a list of problems (empty if fine).
std::vector<std::string> validate_profile(const nlohmann::json& profile);

/// The Monitor panels' y axes (UI-SPEC 6.1), as a profile keeps them: {panel: {"span": the range
/// shown, fixed (> 0), "center": its middle, fixed}}, either or both; a panel not listed fits its
/// data. What's wrong with one, or empty.
std::string monitor_axes_problem(const nlohmann::json& axes);

}  // namespace oi
