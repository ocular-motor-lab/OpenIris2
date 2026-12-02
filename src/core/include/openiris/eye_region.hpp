// Where an eye's region sits against what its camera sends (UI-SPEC 5.2, D578).
#pragma once

#include <algorithm>
#include <array>
#include <string_view>
#include <vector>

#include "openiris/frameset.hpp"

namespace oi {

/// The part two rectangles share; empty when they share none.
[[nodiscard]] inline Rect intersection(const Rect& a, const Rect& b) {
  const int x0 = std::max(a.x, b.x), y0 = std::max(a.y, b.y);
  const int x1 = std::min(a.x + a.width, b.x + b.width), y1 = std::min(a.y + a.height, b.y + b.height);
  return x1 > x0 && y1 > y0 ? Rect{x0, y0, x1 - x0, y1 - y0} : Rect{};
}

/// How an eye's region stands against the ROI.
enum class RegionFit {
  Automatic,  ///< No region is set: all the camera sends, or half of it.
  Inside,     ///< Set, and within the ROI.
  Cut,        ///< Set, and the ROI takes part of it away.
  Outside,    ///< Set, and wholly outside the ROI: ignored, the automatic region is used.
};

[[nodiscard]] inline RegionFit region_fit(const Rect& set, const Rect& roi) {
  if (set.empty()) return RegionFit::Automatic;
  if (roi.empty()) return RegionFit::Inside;
  const Rect shared = intersection(set, roi);
  if (shared.empty()) return RegionFit::Outside;
  return shared == set ? RegionFit::Inside : RegionFit::Cut;
}

/// Whether a camera that `sees` that view has one eye (its region is optional, whole frame by default).
[[nodiscard]] inline bool sees_one_eye(std::string_view sees) { return sees == "left eye" || sees == "right eye"; }

/// The eyes a drag on `camera` fixes into settings: those whose first view is on that camera, so a
/// click on one camera never writes the other camera's eye.
[[nodiscard]] inline std::vector<Eye> eyes_fixed_by_drag(const std::array<EyeRegion, kEyeCount>& mapping, int camera) {
  std::vector<Eye> out;
  for (Eye e : kEyes) {
    if (mapping[static_cast<std::size_t>(index(e))].camera == camera) out.push_back(e);
  }
  return out;
}

}  // namespace oi
