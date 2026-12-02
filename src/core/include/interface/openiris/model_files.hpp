// Learned model files are part of the method (PLUGINS-SPEC 16.2): a network gives different
// numbers when its file changes, and a GPU gives slightly different numbers from a CPU. Every
// component that loads one notes it here (what file, its SHA-256 fingerprint, the published version
// it matches, and what runs it); recordings write the list into their sidecar and the log gets a
// line, so any dataset can be traced to the exact weights that made it.
#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace oi {

struct ModelFileInfo {
  std::string component;    ///< Who loaded it: "webcam.eyes.saccadejs", "webcam.face.mediapipe".
  std::string name;      ///< What it is: "eye-embedding", "face landmarks".
  std::string version;   ///< The published release it matches ("1.0.0"), or "" if unknown.
  std::string sha256;    ///< Of the file's bytes, hex.
  std::string file;      ///< Where it was loaded from.
  std::string runtime;   ///< "ONNX Runtime 1.31.1, CPU, 4 threads", "OpenCV DNN 4.10.0".
};

/// SHA-256 of a file's bytes, as 64 hex digits; empty if it can't be read.
[[nodiscard]] std::string sha256_file(const std::filesystem::path& path);
/// SHA-256 of bytes in memory.
[[nodiscard]] std::string sha256_hex(const void* data, std::size_t size);

/// Notes a loaded model file (replacing an earlier note for the same component and name) and logs it.
void note_model_file(ModelFileInfo info);
/// Every model file noted in this run.
[[nodiscard]] std::vector<ModelFileInfo> model_files();

}  // namespace oi
