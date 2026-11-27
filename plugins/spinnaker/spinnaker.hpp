// Teledyne cameras through the Spinnaker SDK (Blackfly S and others): one camera, or up to eight
// (kMaxCameras) wired so that one triggers all the others (OpenIris's "Spinnaker Dual Camera" setup
// with as many followers as needed, wiring in docs/hardware.md).
//
// With several cameras, the leader runs on its own clock and drives line 2 (red wire) with its
// exposure signal; every follower takes a frame on each rising edge. The followers start acquiring
// first, so all cameras' first frames are the same exposure and their frame numbers match (spec
// 7.3: a hardware trigger, matched by frame number). Which camera is which, the leader, the start
// order and the USB bandwidth are worked out in spinnaker_plan.hpp, without the SDK. Each frame carries the camera's timestamp, frame
// number, window position on the sensor, and the state of the input lines at the end of exposure
// (line 0, black wire: free for a sync signal from a stimulus computer).
//
// The spinnaker plugin (PLUGINS-SPEC 17), built only when the Spinnaker SDK is found. On a computer
// without the SDK the module doesn't load, and the log says why: the rest of OpenIris 2 runs.
#pragma once

#include <string>
#include <vector>

#include "openiris/source.hpp"

namespace oi {

/// True: the plugin is loaded only where the SDK is.
[[nodiscard]] bool spinnaker_available();

/// The Spinnaker source, for `cameras` cameras (the rig's count; 0: two). Opens no camera until tracking starts (open()).
FrameSourcePtr make_spinnaker_source(int cameras);

struct SpinnakerCameraInfo {
  std::string serial;
  std::string model;
  std::string firmware;  ///< Only filled once the camera is opened (empty when just listed).
};
/// The Spinnaker cameras connected now (briefly takes the Spinnaker system). Empty without support.
std::vector<SpinnakerCameraInfo> list_spinnaker_cameras();

}  // namespace oi
