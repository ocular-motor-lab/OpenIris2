// Calibration files (PLUGINS-SPEC 8.7, docs/file-formats.md): every procedure run is saved, recording
// or not, failed or not: the plugin, procedure, targets and settings, the models fitted with their
// quality, the build and the model files, and every frame collected (its inputs' numbers, statuses
// and quality, the target showing). A file can be loaded to put its models back in effect, fitted
// again from its frames with other settings, and a drift check of a loaded calibration names it.
// A saved calibration (calibration.save) is the other kind: every model in effect, no frames, as a
// recording's sidecar keeps them. Both say the steps they were made with, which loading compares
// with the ones in use; a recording can be loaded too (recording_calibration(), playback.hpp).
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "openiris/calibration.hpp"
#include "openiris/frame.hpp"

namespace oi {

/// What a calibration file says about its run, besides the result and the frames.
struct CalibrationRunInfo {
  std::string plugin, procedure, name;
  std::vector<Target> targets;
  double settle_seconds = 0, collect_seconds = 0;
  /// How its targets were shown to the eyes (calibration.eyes, PLUGINS-SPEC 20.4), and each target's
  /// eyes beside `targets` (empty: both saw every one); a file without them, binocular.
  std::string eyes = "binocular";
  std::vector<TargetEyes> target_eyes;
  nlohmann::json settings = nlohmann::json::object();  ///< The plugin's and the display's, as used.
  std::vector<Model> models_before;  ///< In effect when it started: what the fit could read.
  std::string participant;
  std::string from;       ///< The file it came from: a refit, or a drift check of a loaded calibration.
  std::string recording;  ///< The session folder, when it ran during a recording.
  /// Images kept beside the file (PLUGINS-SPEC 8.8.1: the frame placed by hand, when it's the zero):
  /// each {"file", "camera", "roi": [x, y, width, height]}, the file's name in the same folder.
  nlohmann::json images = nlohmann::json::array();
  /// The steps it ran with: the pipeline ({"frameset": [...], "eye": [...]}) and the calibration
  /// plugins, as pipeline.set and calibration.set take them.
  nlohmann::json pipeline = nlohmann::json::object();
  nlohmann::json calibration = nlohmann::json::array();
};

/// One camera's image of a frame held for a procedure placed by hand: its luminance, and where it
/// sits on the sensor.
struct HeldImage {
  int camera = -1;
  Rect roi;
  int width = 0, height = 0;
  std::vector<std::uint8_t> gray;
};

/// Writes an 8-bit gray image as a PNG (stored, not compressed: every viewer opens it, and no
/// library is needed). Throws std::runtime_error if it can't.
void write_gray_png(const std::filesystem::path& path, int width, int height, const std::uint8_t* pixels);

/// The file's content ("format": "openiris2-calibration", version 2, "kind": "run"). `inputs` are
/// the outputs the plugin reads: their numbers in every collected frame make the frames table.
nlohmann::json calibration_file_json(const CalibrationRunInfo& run, const FitResult& result,
                                     const std::vector<TaggedSample>& samples,
                                     const std::vector<const OutputDef*>& inputs);

/// A saved calibration's content ("kind": "saved"): `in_effect` as a recording's sidecar holds it
/// ({"pipeline", "calibration", "models"}: Tracker::calibration_in_effect()), and the rig's
/// settings (`settings`, rig.* only).
nlohmann::json saved_calibration_json(const nlohmann::json& in_effect, const std::string& participant,
                                      const nlohmann::json& settings);

/// participant_date-time_plugin_procedure.json (date-time first without a participant).
std::string calibration_file_name(const std::string& participant, const std::string& plugin,
                                  const std::string& procedure);
/// participant_date-time_saved.json, for a saved calibration.
std::string saved_calibration_file_name(const std::string& participant);

/// Writes it into `folder` (made if needed), never over another file (_2, _3… then); its path.
std::filesystem::path write_calibration_file(const nlohmann::json& content, const std::filesystem::path& folder,
                                             const std::string& name);
/// The path write_calibration_file would take for `name` in `folder` now: for files beside it,
/// named after it, before it's written.
std::filesystem::path free_calibration_path(const std::filesystem::path& folder, const std::string& name);

/// Writes it at `path` exactly (its folder made if needed), over a file there: a save the person
/// named. Throws std::runtime_error if it can't.
void write_calibration_file_at(const nlohmann::json& content, const std::filesystem::path& path);

/// Reads one (version 2, either kind); throws std::runtime_error naming the problem.
nlohmann::json read_calibration_file(const std::filesystem::path& path);

/// How a file's steps differ from the ones in use, a sentence each; none when they match. Of the
/// pipeline's two lists, the steps that feed what the calibration read (its models' plugins'
/// inputs, and a run's own list: a step that makes one, or feeds a step that does) must be the same
/// plugins in the same order; the calibration in use must have the plugin of every model in the
/// file (a model's `by` starts with it) and a run's plugin.
std::vector<std::string> calibration_pipeline_differences(const nlohmann::json& file, const nlohmann::json& pipeline,
                                                          const nlohmann::json& calibration);

/// A fit again from a file's frames, by a new instance of its plugin, with the file's settings and
/// `overrides` ({path: value}). Throws std::runtime_error when the plugin isn't loaded, a setting
/// is refused, or an input's definition changed since the file was written.
struct Refit {
  CalibrationRunInfo run;  ///< The file's, with the settings used now; `from` left to the caller.
  FitResult result;
  std::vector<TaggedSample> samples;
  std::vector<const OutputDef*> inputs;
};
Refit refit_calibration(const nlohmann::json& file, const nlohmann::json& overrides);

}  // namespace oi
