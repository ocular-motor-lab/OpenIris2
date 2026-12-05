// The eyelink plugin: EyeLink eye images saved as a folder of JPEGs (README.md). Each picture holds both eyes
// side by side. Two devices, which differ in where a picture's time is and in how the picture lies:
//   EyeLink 3 : `0.jpg`, `1.jpg` … and `index.csv` ("File Name, Time (ms)"), the pictures mirrored left to right;
//   Glasses   : `sync_<counter>_<time>_<counter>_<time>.jpg` (microseconds), not mirrored.
// Exposed here for the tests.
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "openiris/playback.hpp"
#include "openiris/source.hpp"

namespace oi::eyelink {

enum class Device { EyeLink3, Glasses };

/// What a device is, to the engine: the reader's method (`eyelink.cameras.<method>`), its title for people, its
/// camera's name, and whether its pictures arrive mirrored (`rig.camera0.mirror`).
struct DeviceInfo {
  const char* method;
  const char* title;
  const char* camera;
  bool mirrored;
};
[[nodiscard]] const DeviceInfo& device_info(Device device);

/// One folder, read: the pictures in the order they were taken, each with its own number and, where the folder has
/// them, its time.
struct Recording {
  Device device = Device::EyeLink3;
  std::filesystem::path folder;
  std::string name;                           ///< The folder's name.
  std::vector<std::filesystem::path> files;   ///< Each picture, in order.
  std::vector<std::int64_t> numbers;          ///< Each picture's own number: the EyeLink 3's image number, the Glasses' counter.
  std::vector<double> times;                  ///< Each picture's time in seconds on the device's clock; empty: the folder has none.
  int width = 0, height = 0;                  ///< The pictures' size, from the first.
  double pair_difference = 0;                 ///< Glasses: the largest difference between the file name's two times (s).
  [[nodiscard]] bool timed() const { return !times.empty(); }
};

/// True if the folder is one of this device's: cheap, it looks at one header line or at the first picture's name.
[[nodiscard]] bool is_recording(Device device, const std::filesystem::path& folder);
/// Reads the folder (not the pictures but the first, for the size). Throws std::runtime_error with a message for
/// people: not this device's, a picture missing, numbers or times that do not rise.
Recording read_recording(Device device, const std::filesystem::path& folder);
/// What the engine replays: the folder's name, the picture count, and the file's rig (one camera that sees both
/// eyes, mirrored or not as the device's pictures are).
RecordedSession read_session(Device device, const std::filesystem::path& folder);
/// The folder as a seekable source: one camera, the whole picture in gray, each frame on the device's clock.
FrameSourcePtr make_source(Device device, const std::filesystem::path& folder, bool loop, bool recorded_timing);

/// The largest difference between a Glasses file name's two times that is taken as one picture (s); more is refused.
inline constexpr double kPairTolerance = 0.001;

}  // namespace oi::eyelink
