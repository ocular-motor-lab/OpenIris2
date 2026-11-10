// Where the program's own files are at run time. A build finds them in the source tree; an
// installed copy (docs/building.md, "Packages") carries them with the program, so it runs from any
// folder, on a computer without the source.
#pragma once

#include <filesystem>
#include <vector>

namespace oi {

/// The folder holding the running program (symlinks resolved), e.g. OpenIris2.app/Contents/MacOS;
/// empty if the system can't say.
[[nodiscard]] std::filesystem::path program_folder();

/// The folders that may hold the learned models (each with subfolders such as mediapipe or
/// saccadejs), in the order to try:
///   1. $OPENIRIS_MODELS, if set;
///   2. the copy installed with the program: OpenIris2.app/Contents/Resources/models on macOS,
///      models next to the program on Windows, ../share/openiris2/models on Linux;
///   3. ./models;
///   4. the source tree's models folder, where it was built (useful only on that computer).
[[nodiscard]] std::vector<std::filesystem::path> model_folders();

}  // namespace oi
