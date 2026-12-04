// A targets file (PLUGINS-SPEC 8.8.3): where the target was on a file's frames, written by whatever showed it (a stimulus program,
// a converter of another system's recordings), for a calibration of a file whose targets the file doesn't carry itself. Tab-separated,
// a header and one row where the target changes:
//
//   frame_number   the frame set's number, as a recording's samples have it (a plain video: the frame's index from 0)
//   h, v           where the target is, Fick angles in degrees from straight ahead as the calibration's targets are
//                  (h + to the subject's right, v + up); both empty: no target shown from that frame on
//
// A row holds until the next; before the first there is no target. Pure parsing, no tracker types: tested on its own.
#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "openiris/eye_places.hpp"

namespace oi {

struct TargetsFile {
  struct Row {
    std::uint64_t frame_number = 0;
    std::optional<Target> at;  ///< none: no target from this frame on
    std::size_t line = 0;      ///< Its line in the file (the header is line 1), for messages; 0 when it didn't come from a file.
  };
  std::string name;  ///< The file's name, for people and the calibration record.
  std::vector<Row> rows;

  /// The target shown at `frame_number`: the last row at or before it; none before the first row, or where that row has none.
  [[nodiscard]] std::optional<Target> at(std::uint64_t frame_number) const;
  /// The rows against a file's frames, `sets` the number of the frame set at each position (increasing): a copy whose rows' `frame_number`
  /// is the position of the set with that number, or of the next recorded when it was dropped (as the marks of a recording are replayed), so
  /// at(position) reads it; two rows on one position leave the later. Throws std::runtime_error, naming the line, for a row after the last
  /// set: not the targets file of this recording.
  [[nodiscard]] TargetsFile by_position(const std::vector<std::uint64_t>& sets) const;
  /// As the calibration record keeps it (`targets_file`): {"name", "rows": [[frame_number, h, v], …]}, h and v null for no target.
  [[nodiscard]] nlohmann::json to_json() const;
};

/// A targets file's text, `name` for the messages. Throws std::runtime_error with a message for people: a column missing, a row that isn't
/// a whole frame number with h and v both numbers or both empty, rows that aren't in increasing order of frame, no row that gives a target.
[[nodiscard]] TargetsFile parse_targets_file(const std::string& text, const std::string& name);

/// The file at `path`, as parse_targets_file reads it (named by its file name). Throws std::runtime_error.
[[nodiscard]] TargetsFile read_targets_file(const std::filesystem::path& path);

}  // namespace oi
