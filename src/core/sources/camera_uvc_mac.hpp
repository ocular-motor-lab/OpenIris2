// USB video class controls on macOS, over IOKit (issue 152): AVFoundation gives no manual exposure on a Mac, so a camera that is a USB device
// (UVC) is asked directly, through the device's control endpoint, which the system's own video driver leaves free (the picture keeps streaming).
// The camera's unique id in AVFoundation is "0x" and the USB location, vendor and product ids in hex: that is how the device is found.
// Not tried on a real camera yet (D612): written from the UVC 1.5 specification.
#pragma once

#include <memory>
#include <optional>
#include <string>
#include <utility>

namespace oi::standard_camera::uvc {

class Controls {
 public:
  /// The camera of an AVFoundation unique id; null for one that is not a USB device (the built-in camera), or that can't be reached (`why`).
  static std::unique_ptr<Controls> find(const std::string& unique_id, std::string& why);
  ~Controls();
  Controls(const Controls&) = delete;
  Controls& operator=(const Controls&) = delete;

  /// The shortest and longest exposure the camera gives (ms); none where it has no control of the exposure time.
  [[nodiscard]] std::optional<std::pair<double, double>> exposure_range_ms();
  /// Switches the camera to manual exposure at `ms` (clamped to its range); false when the camera refused. `why` says what failed.
  bool set_exposure_ms(double ms, std::string& why);
  /// What the camera says its exposure time is (ms); none where it won't say.
  [[nodiscard]] std::optional<double> exposure_ms();

 private:
  struct Impl;
  explicit Controls(std::unique_ptr<Impl> impl);
  std::unique_ptr<Impl> impl_;
};

}  // namespace oi::standard_camera::uvc
