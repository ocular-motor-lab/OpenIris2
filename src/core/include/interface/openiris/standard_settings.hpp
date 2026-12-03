// Standard settings (D538): what the core declares once for the components of a kind. A component says which it has and
// its limits (range, default); the name, type, units, help and meaning are the core's, and every setting declared from a
// standard names it (ParamDesc::standard), so an interface or a script finds it by what it is.
//
// Cameras: a source's frame rate (`<its address>frame_rate`, its address being `source.<its ID without the core's oi>.`,
// PLUGINS-SPEC 25.4: `source.cameras.webcam.`, `source.spinnaker.cameras.`) and, for each camera, `<its address>camera<N>.`
// with `device`, `roi.x|y|width|height`, `size.width|height`, `exposure` and `gain`. Calibration: the grid of targets
// (calibration_grid.hpp).
#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "openiris/frame.hpp"

namespace oi {

class FrameSource;
class Settings;
class SettingsSnapshot;

/// The limits of an integer standard: its range and its default. A range that reaches the standard's named value (below)
/// offers it.
struct IntLimits {
  std::int64_t min = 0;
  std::int64_t max = 0;
  std::int64_t def = 0;
};

/// The limits of a number standard (a frame rate, an exposure, a gain).
struct NumberLimits {
  double min = 0;
  double max = 0;
  double def = 0;
};

/// The window of the sensor a camera sends (`roi`): x and y reach -1 when it can center the window, width and height reach 0
/// when it can send the whole sensor.
struct CameraWindow {
  IntLimits x, y, width, height;
};

/// The image size a camera is asked for, when it gives the nearest it has (`size`, D383).
struct CameraSize {
  IntLimits width, height;
};

/// What a camera of a source offers of the standards (FrameSource::camera_controls); each it doesn't offer is not declared.
struct CameraControls {
  std::optional<IntLimits> device;  ///< Which physical device: its number in the system's list, from 0.
  std::optional<CameraWindow> window;
  std::optional<CameraSize> size;
  std::optional<NumberLimits> exposure_ms;  ///< 0 is "as long as the frame rate allows" where the range reaches it.
  std::optional<NumberLimits> gain_db;
};

/// The path of a standard of camera `camera` of the source `source` (its ID): "source.spinnaker.cameras.camera0.", then `leaf`.
[[nodiscard]] std::string camera_setting_path(const std::string& source, int camera, const std::string& leaf);
/// "source.spinnaker.cameras.frame_rate" for the source "spinnaker.cameras".
[[nodiscard]] std::string frame_rate_setting_path(const std::string& source);
/// "source.spinnaker.cameras.trigger": the standard `source.trigger` (FrameSource::trigger_default).
[[nodiscard]] std::string trigger_setting_path(const std::string& source);

/// For a camera's `device` path ("source.spinnaker.cameras.camera1.device"), the path of its serial setting; empty for any other path. A person
/// who changes the device number clears the serial (the settings' `set_brings`): the serial wins when it is not empty, and "the
/// second camera" is a number.
[[nodiscard]] std::string serial_path_of_device(const std::string& path);

/// Checks where a source's settings are (PLUGINS-SPEC 25.7, point 4), declaring it on settings of its own, which it keeps:
/// throws NameRefused for a source that was told no ID (one made by hand: SourceRegistry::tell) and for one that declares a
/// setting that is neither under its address nor a family's shared one. Changes nothing else, so the engine asks it of a
/// source as soon as it has one, before anything of the setup changes. A source is checked this way and not when it
/// registers, as a step is: it is made from a profile's source object or from a file, which a registration has not.
void check_source_settings(FrameSource& source);

/// Declares a source's settings: its own extras (FrameSource::declare_settings) and the standards it offers
/// (frame_rate_limits, camera_controls), for each camera slot it has. The settings of a standard are stable (Settings::declare marks them).
/// Checked first (check_source_settings): a source that is refused leaves `settings` untouched.
void declare_source_settings(Settings& settings, FrameSource& source);

/// What a camera's standard settings hold now; a field of a standard the camera does not offer keeps what the caller put in it.
struct CameraValues {
  int device = 0;
  Rect roi;
  int width = 0;  ///< The size asked for.
  int height = 0;
  double exposure_ms = 0;
  double gain_db = 0;
};

/// Reads camera `camera`'s standard settings of the source `source` (its ID) from `snapshot` into `out`.
void read_camera_values(const SettingsSnapshot& snapshot, const std::string& source, int camera, CameraValues& out);
/// The source's frame rate setting, or `fallback` where none is declared.
[[nodiscard]] double read_frame_rate(const SettingsSnapshot& snapshot, const std::string& source, double fallback);

}  // namespace oi
