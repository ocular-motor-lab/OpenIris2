// Standard cameras (D610, issue 152): the cameras an operating system reaches without a vendor's driver (UVC and the like), through its own
// camera API: AVFoundation on macOS, Media Foundation on Windows. The source that uses this (standard_cameras.cpp) is the same on every system; this is the part that isn't.
// A system with no backend yet lists no camera and says why when one is opened.
#pragma once

#include <cstdint>
#include <limits>
#include <memory>
#include <string>
#include <vector>

namespace oi::standard_camera {

/// One size a device gives, with the lowest and highest frame rate it gives at that size (Hz).
struct Format {
  int width = 0;
  int height = 0;
  double min_rate = 0;
  double max_rate = 0;
};

struct Device {
  std::string name;  ///< For people ("FaceTime HD Camera").
  std::string id;    ///< The system's own, stable.
  std::vector<Format> formats;
};

/// The cameras of this computer, in a stable order (by id): a device's number in a setting is its place here.
[[nodiscard]] std::vector<Device> list();

/// A frame as the system delivered it, copied out.
struct Grabbed {
  int width = 0;
  int height = 0;
  int channels = 1;  ///< 1: luminance; 4: BGRA (color asked for).
  double time = 0;   ///< The system's capture clock, in seconds, on its own epoch: when the frame was taken.
  double arrival = 0;  ///< now() when it reached the program.
  std::uint64_t number = 0;  ///< From 0, counting the frames dropped before this one reached grab.
  std::vector<std::uint8_t> pixels;  ///< Rows tightly packed.
};

/// What a camera did with the exposure asked: the exposure it reports (NaN where it won't say) and, where it can't be set, why.
struct AppliedExposure {
  double exposure_ms = std::numeric_limits<double>::quiet_NaN();
  std::string note;
};

/// An open camera, streaming. Frames queue (a few) until `next` takes them; a full queue drops its oldest.
class Capture {
 public:
  virtual ~Capture() = default;
  /// Waits up to `timeout` seconds for the next frame; false when none came (or the camera was closed). Throws std::runtime_error, saying why,
  /// once the system said the camera failed (Windows: another program took it, it was disconnected).
  virtual bool next(Grabbed& out, double timeout) = 0;
  /// Wakes a `next` that waits, and makes later ones return false.
  virtual void interrupt() = 0;
  [[nodiscard]] virtual int width() const = 0;  ///< What the format it set gives.
  [[nodiscard]] virtual int height() const = 0;
  [[nodiscard]] virtual double rate() const = 0;  ///< What it set (Hz).
  [[nodiscard]] virtual std::string name() const = 0;
  [[nodiscard]] virtual std::uint64_t dropped() const = 0;
  /// Sets the exposure time (ms; 0: as long as the frame rate allows) with the camera in manual exposure, and says what it did. A system or a camera that gives
  /// no control says so in the note and changes nothing. Callable while the camera streams.
  virtual AppliedExposure set_exposure(double exposure_ms) {
    (void)exposure_ms;
    return {std::numeric_limits<double>::quiet_NaN(), "this system gives no control of the camera's exposure"};
  }
};

/// Opens device number `index` of list(), at the size and rate nearest the ones asked for. Throws std::runtime_error saying why not
/// (no such device, access denied, another program has it, no backend on this system).
[[nodiscard]] std::unique_ptr<Capture> open(int index, int width, int height, double rate, bool color);

}  // namespace oi::standard_camera
