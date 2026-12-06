// The standard cameras where there is no backend yet (camera_standard.hpp): Linux, whose V4L2 backend is to come (issue 152).
#include "camera_standard.hpp"

#include <stdexcept>

namespace oi::standard_camera {

std::vector<Device> list() { return {}; }

std::unique_ptr<Capture> open(int, int, int, double, bool) {
  throw std::runtime_error("standard cameras are not available on this system yet (macOS and Windows only for now)");
}

}  // namespace oi::standard_camera
