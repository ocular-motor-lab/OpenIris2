// The headset's display, for calibration targets (VARJO-SPEC 11): a layer of OpenIris's own, drawn
// over whatever application is running, fixed to the head. While a target is up it has a Varjo
// session and a thread of its own, with a priority that puts it above the applications; when the
// procedure ends, the session closes and the headset shows the application again (a session that
// stays, even submitting nothing, leaves the headset black). Windows, built only with Varjo's SDK.
#pragma once

#include <memory>

namespace oi::varjo {

struct ShownTarget;

class TargetDisplay {
 public:
  TargetDisplay();
  ~TargetDisplay();  // closes it, if it's open
  TargetDisplay(const TargetDisplay&) = delete;
  TargetDisplay& operator=(const TargetDisplay&) = delete;

  /// Shows a target (opening the display if it isn't), or hides it (closing the display). Any thread;
  /// doesn't wait for the headset.
  void show(const ShownTarget& target);
  /// Whether the target last shown is on the headset: a frame with it submitted (opening the display
  /// takes a moment, VARJO-SPEC 11.1). True when it's hidden, or when the display couldn't open.
  [[nodiscard]] bool shown() const;
  /// The luminance of the field behind the target, a fraction of the display's range (0 black, 1 white); from the next frame. Any thread. The target is a white
  /// disc: brighter than about 0.8 it is hard to see.
  void set_background(double level);

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace oi::varjo
