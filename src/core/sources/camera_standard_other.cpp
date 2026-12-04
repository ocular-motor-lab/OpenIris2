// The standard cameras where there is no backend yet (camera_standard.hpp): Windows' Media Foundation and Linux's V4L2 are to come (issue 152).
#include "camera_standard.hpp"

#include <stdexcept>

namespace oi::standard_camera {

std::vector<Device> list() { return {}; }

std::unique_ptr<Capture> open(int, int, int, double, bool) {
  throw std::runtime_error("standard cameras are not available on this system yet (macOS only for now)");
}

}  // namespace oi::standard_camera
