// FrameSets: the frames that belong to the same moment, and which part of them shows each eye
// (spec 8). This replaces OpenIris's "one camera = one eye" model.
#pragma once

#include <array>
#include <cstdint>

#include "openiris/frame.hpp"

namespace oi {

enum class Eye : std::uint8_t { Left = 0, Right = 1 };
inline constexpr int kEyeCount = 2;
inline constexpr std::array<Eye, kEyeCount> kEyes{Eye::Left, Eye::Right};
const char* to_string(Eye eye);
inline int index(Eye eye) { return static_cast<int>(eye); }

inline constexpr int kMaxCameras = 4;

/// A view's region as four corners (PLUGINS-SPEC 4.1), in full-sensor coordinates: the outer
/// pixel edges of the view's image at its top-left, top-right, bottom-right and bottom-left, so an
/// n x n image maps exactly onto them. Any quadrilateral; the order gives the orientation.
struct Corners {
  bool set = false;
  std::array<double, 8> xy{};  ///< x0, y0 (top-left), x1, y1 (top-right), x2, y2, x3, y3.
  [[nodiscard]] double x(int i) const { return xy[static_cast<std::size_t>(2 * i)]; }
  [[nodiscard]] double y(int i) const { return xy[static_cast<std::size_t>(2 * i + 1)]; }
  /// The smallest whole-pixel rectangle that contains them.
  [[nodiscard]] Rect bounding_box() const;
};

/// Where an eye is: which camera of the set, and which region of that camera's frame (in
/// full-sensor coordinates). An empty region means the whole frame. camera < 0: eye not tracked.
/// A frame-set stage may also give the region's corners (a rotated or skewed ROI); `region` is
/// then their bounding box.
struct EyeRegion {
  int camera = -1;
  Rect region;
  Corners corners;
  [[nodiscard]] bool tracked() const { return camera >= 0; }
};

struct FrameSet {
  std::uint64_t sequence = 0;  ///< Counts FrameSets from the start of tracking.
  std::array<FrameRef, kMaxCameras> frames;
  int camera_count = 0;
  std::array<EyeRegion, kEyeCount> eyes;

  [[nodiscard]] const FrameRef& frame(int camera) const { return frames.at(static_cast<std::size_t>(camera)); }
  [[nodiscard]] const EyeRegion& eye(Eye e) const { return eyes[static_cast<std::size_t>(index(e))]; }
  /// The frame number of the first camera: the set's frame number.
  [[nodiscard]] std::uint64_t frame_number() const {
    return camera_count > 0 && frames[0] ? frames[0]->info().frame_number : 0;
  }
  /// The latest host arrival time among the set's frames: when the set was complete.
  [[nodiscard]] double arrival_time() const;
};

}  // namespace oi
