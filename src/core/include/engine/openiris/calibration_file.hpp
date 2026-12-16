// The calibration record (PLUGINS-SPEC 8.7, docs/file-formats.md): the one form the calibration in
// effect takes when it is kept. It is the models in effect, the runs behind them (each with the
// frames it was fitted on: its inputs' numbers, statuses and quality, the target showing) and the
// steps they work with (the pipeline and the calibration). Saved on request, loaded to put its
// models back in effect (its steps compared with the ones in use first), and kept with a recording
// as the one file in its folder, `<name>_calibration.json`. A run can be fitted again with other
// settings, from the store or from a record. What happens to models besides (loaded, reset) is in
// the log, not in other files.
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "openiris/calibration.hpp"
#include "openiris/calibration_estimate.hpp"
#include "openiris/frame.hpp"

namespace oi {

/// What a run says about itself, besides the result and the frames.
struct CalibrationRunInfo {
  std::string component, procedure, name;
  std::vector<Target> targets;
  double settle_seconds = 0, collect_seconds = 0;
  /// How its targets were shown to the eyes (calibration.target_eyes, PLUGINS-SPEC 20.4), and each target's
  /// eyes beside `targets` (empty: both saw every one).
  std::string eyes = "binocular";
  std::vector<TargetEyes> target_eyes;
  /// Which pass of the grid each target is in, beside `targets` (empty: one pass).
  std::vector<int> target_pass;
  nlohmann::json settings = nlohmann::json::object();  ///< The component's and the display's, as used.
  /// The luminance behind the targets (CalibrationBackground::to_json) and the pupil sizes the run covered, per eye: what the pupil-size term can be told from
  /// (PLUGINS-SPEC 8.5.3); null when the run shows no targets.
  nlohmann::json background;
  std::vector<Model> models_before;  ///< In effect when it started: what the fit could read.
  std::string participant;
  std::string from;  ///< The run whose model it moved on from (a drift check of a loaded calibration).
  /// On a file's fixations (PLUGINS-SPEC 8.8.3): where they were found and how, and each cluster with
  /// the target typed in for it; null otherwise.
  nlohmann::json fixations;
  /// On a file that gave its targets (PLUGINS-SPEC 8.8.3): the targets file loaded ({"name", "rows": [[frame_number, h, v], …]}) or the file's
  /// own `oi/target` ({"output": "oi/target"}); null otherwise.
  nlohmann::json targets_file;
};

/// How a run's targets were known when it ran on a file whose frames showed none, as the end of its models' `by` says it: ", on fixations"
/// (typed in on the subject's fixations), ", on a targets file", ", on the file's own targets" (its `oi/target`); empty when the targets
/// were shown live. From the run's `fixations` and `targets_file` (null when it has none).
[[nodiscard]] std::string targets_known_by(const nlohmann::json& fixations, const nlohmann::json& targets_file);

/// One camera's image of a frame held for a procedure placed by hand: its luminance, and where it
/// sits on the sensor.
struct HeldImage {
  int camera = -1;
  Rect roi;
  int width = 0, height = 0;
  std::vector<std::uint8_t> gray;
};

/// A run as the store keeps it. `inputs` are the outputs the component reads: their numbers in every
/// collected frame make the frames table. `images` (a frame placed by hand that is the zero, PLUGINS-SPEC
/// 8.8.1): kept in it, each camera's as a PNG. Its id is the participant, the time, the component and
/// the procedure (the store makes it unique).
RunRecord make_run_record(const CalibrationRunInfo& run, const FitResult& result, const std::vector<TaggedSample>& samples,
                          const std::vector<const OutputDef*>& inputs, const std::vector<HeldImage>* images = nullptr);

/// The record as the file writes it ("format": "openiris2-calibration", version 10): a key a line, the
/// runs' frames a row a line (readable, and a diff of two records shows what changed).
std::string calibration_record_text(const nlohmann::json& pipeline, const nlohmann::json& calibration,
                                    const StoreContents& contents);

/// Writes `text` to `path` (its folder made if needed), over what is there. Throws std::runtime_error.
void write_calibration_record(const std::filesystem::path& path, const std::string& text);
/// Reads a record this build reads (its format and version); throws std::runtime_error naming the problem.
nlohmann::json read_calibration_record(const std::filesystem::path& path);
/// The models and the runs of a record read by read_calibration_record.
StoreContents contents_of_record(const nlohmann::json& record);

/// Why a record's models can't be used by the pipeline and the calibration in use, a sentence each; none when they can (PLUGINS-SPEC 8.7,
/// D540): the component that made each model (a model's `by` starts with it, and every run's) must be in the calibration in use, and
/// every input a run kept must be an output some step in use gives. Which step gives it is not asked.
std::vector<std::string> calibration_problems(const nlohmann::json& record, const nlohmann::json& pipeline,
                                              const nlohmann::json& calibration);
/// How the record differs from what is in use, a sentence each; none when it matches. Notes, not problems: an input defined
/// differently since the run (its hash), and how the steps that fed what the calibration read differ from the ones in use (the same
/// outputs from other steps are the same outputs). Of the pipeline's two lists, the steps that feed
/// what it read (its models' components' inputs, and the runs' own lists: a step that makes one, or feeds a step that does) are
/// compared as components in order.
std::vector<std::string> calibration_pipeline_differences(const nlohmann::json& record, const nlohmann::json& pipeline);

/// A fit again from a run's frames, by a new instance of its component, with the run's settings and
/// `overrides` ({path: value}). Throws std::runtime_error when the component isn't loaded, a setting
/// is refused, or an input's definition changed since the run was made.
struct Refit {
  std::string component, procedure;
  std::string eyes = "binocular";
  std::string targets_by;  ///< How its targets were known on a file (targets_known_by); empty: shown live.
  FitResult result;
  ErrorEstimate estimate;  ///< The error on frames it was not fitted on (calibration_estimate.hpp), of the models it gives.
  std::size_t samples = 0;
};
Refit refit_calibration(const RunRecord& run, const nlohmann::json& overrides);

}  // namespace oi
