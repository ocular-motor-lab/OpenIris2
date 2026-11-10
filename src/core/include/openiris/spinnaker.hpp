// FLIR / Teledyne cameras through the Spinnaker SDK (Blackfly S and others): one camera, or two
// cameras wired so that one triggers the other (OpenIris's "Spinnaker Dual Camera" setup, wiring in
// docs/hardware.md).
//
// With two cameras, the leader runs on its own clock and drives line 2 (red wire) with its exposure
// signal; the follower takes a frame on each rising edge. The follower starts acquiring first, so
// both cameras' first frames are the same exposure and their frame numbers match (spec 7.3: a
// hardware trigger, matched by frame number). Each frame carries the camera's timestamp, frame
// number, window position on the sensor, and the state of the input lines at the end of exposure
// (line 0, black wire: free for a sync signal from a stimulus computer).
//
// Built only when the Spinnaker SDK is found (OPENIRIS_HAVE_SPINNAKER).
#pragma once

#include <string>
#include <vector>

#include "openiris/source.hpp"

namespace oi {

/// True if this build includes Spinnaker support and the SDK's library is there at run time (on
/// macOS it's linked weakly, so a copy of OpenIris 2 runs without it: docs/building.md).
[[nodiscard]] bool spinnaker_available();

/// The Spinnaker source. Opens no camera until tracking starts (open()). Throws if this build has
/// no Spinnaker support, or the SDK isn't installed.
FrameSourcePtr make_spinnaker_source();

struct SpinnakerCameraInfo {
  std::string serial;
  std::string model;
  std::string firmware;  ///< Only filled once the camera is opened (empty when just listed).
};
/// The Spinnaker cameras connected now (briefly takes the Spinnaker system). Empty without support.
std::vector<SpinnakerCameraInfo> list_spinnaker_cameras();

}  // namespace oi
