// Calibration files (PLUGINS-SPEC 8.7, docs/file-formats.md): one kind, a procedure's run, saved
// whenever one runs, recording or not, failed or not: the component, procedure, targets and settings,
// the models fitted with their quality, the build and the model files, the steps it was made with,
// and every frame collected (its inputs' numbers, statuses and quality, the target showing): the
// models and the data they were fitted on, together. A file can be loaded to put its models back in
// effect (its steps compared with the ones in use first), fitted again from its frames with other
// settings, and a drift check of a loaded calibration names it. A recording keeps a copy of each run
// behind its models (PLUGINS-SPEC 8.7); what happens to models besides (loaded, reset) is in the
// events, not in other files.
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
  std::string component, procedure, name;
  std::vector<Target> targets;
  double settle_seconds = 0, collect_seconds = 0;
  /// How its targets were shown to the eyes (calibration.eyes, PLUGINS-SPEC 20.4), and each target's
  /// eyes beside `targets` (empty: both saw every one); a file without them, binocular.
  std::string eyes = "binocular";
  std::vector<TargetEyes> target_eyes;
  nlohmann::json settings = nlohmann::json::object();  ///< The component's and the display's, as used.
  std::vector<Model> models_before;  ///< In effect when it started: what the fit could read.
  std::string participant;
  std::string from;       ///< The file it came from: a refit, or a drift check of a loaded calibration.
  std::string recording;  ///< The session folder, when it ran during a recording.
  /// On a file's fixations (PLUGINS-SPEC 8.8.3): where they were found and how, and each cluster with
  /// the target typed in for it; null otherwise.
  nlohmann::json fixations;
  /// Images kept beside the file (PLUGINS-SPEC 8.8.1: the frame placed by hand, when it's the zero):
  /// each {"file", "camera", "roi": [x, y, width, height]}, the file's name in the same folder.
  nlohmann::json images = nlohmann::json::array();
  /// The steps it ran with: the pipeline ({"frameset": [...], "eye": [...]}) and the calibration
  /// steps, as pipeline.set and calibration.set take them.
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

/// The file's content ("format": "openiris2-calibration", version 3). `inputs` are the outputs the
/// component reads: their numbers in every collected frame make the frames table.
nlohmann::json calibration_file_json(const CalibrationRunInfo& run, const FitResult& result,
                                     const std::vector<TaggedSample>& samples,
                                     const std::vector<const OutputDef*>& inputs);

/// participant_date-time_plugin_procedure.json (date-time first without a participant).
std::string calibration_file_name(const std::string& participant, const std::string& component,
                                  const std::string& procedure);

/// Writes it into `folder` (made if needed), never over another file (_2, _3… then); its path.
std::filesystem::path write_calibration_file(const nlohmann::json& content, const std::filesystem::path& folder,
                                             const std::string& name);
/// The path write_calibration_file would take for `name` in `folder` now: for files beside it,
/// named after it, before it's written.
std::filesystem::path free_calibration_path(const std::filesystem::path& folder, const std::string& name);

/// Whether `path` is a calibration file this build reads (its format and version, from its first
/// lines: cheap, for listing them).
bool is_calibration_file(const std::filesystem::path& path);
/// Reads one (version 3); throws std::runtime_error naming the problem.
nlohmann::json read_calibration_file(const std::filesystem::path& path);

/// How a file's steps differ from the ones in use, a sentence each; none when they match. Of the
/// pipeline's two lists, the steps that feed what the calibration read (its models' components'
/// inputs, and a run's own list: a step that makes one, or feeds a step that does) must be the same
/// components in the same order; the calibration in use must have the component of every model in the
/// file (a model's `by` starts with it) and a run's component.
std::vector<std::string> calibration_pipeline_differences(const nlohmann::json& file, const nlohmann::json& pipeline,
                                                          const nlohmann::json& calibration);

/// A fit again from a file's frames, by a new instance of its component, with the file's settings and
/// `overrides` ({path: value}). Throws std::runtime_error when the component isn't loaded, a setting
/// is refused, or an input's definition changed since the file was written.
struct Refit {
  CalibrationRunInfo run;  ///< The file's, with the settings used now; `from` left to the caller.
  FitResult result;
  std::vector<TaggedSample> samples;
  std::vector<const OutputDef*> inputs;
};
Refit refit_calibration(const nlohmann::json& file, const nlohmann::json& overrides);

}  // namespace oi
