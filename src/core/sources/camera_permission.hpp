// Camera permission (macOS only): the first time a program asks for the camera, macOS shows a dialog and opens nothing
// until it is answered. wait_for_camera_permission() asks, waits for the answer and says what it was; call it from a
// worker thread (the engine's start runs on one), never from the one that draws the window.
#pragma once

#include <string>

namespace oi {

/// Empty when the camera may be used (or the platform has no such permission); otherwise why not (denied or restricted).
[[nodiscard]] std::string wait_for_camera_permission();

}  // namespace oi
