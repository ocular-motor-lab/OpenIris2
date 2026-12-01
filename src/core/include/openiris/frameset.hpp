// FrameSets: the frames that belong to the same moment, and which part of them shows each eye
// (spec 8). This replaces OpenIris's "one camera = one eye" model.
#pragma once

#include <array>
#include <cstdint>
#include <limits>
#include <string>

#include "openiris/frame.hpp"

namespace oi {

enum class Eye : std::uint8_t { Left = 0, Right = 1 };
inline constexpr int kEyeCount = 2;
inline constexpr std::array<Eye, kEyeCount> kEyes{Eye::Left, Eye::Right};
const char* to_string(Eye eye);
inline int index(Eye eye) { return static_cast<int>(eye); }
/// "left" or "right": an eye's key in a model's values and in JSON (0 the left eye).
[[nodiscard]] inline const char* eye_key(int eye) { return eye == 0 ? "left" : "right"; }

inline constexpr int kMaxCameras = 8;
/// Views a frame set can hold: each eye as each camera sees it (PLUGINS-SPEC 4.1, 19).
inline constexpr int kMaxViews = 8;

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

/// A view (PLUGINS-SPEC 4.1): which eye, which camera of the set, and which region of that
/// camera's frame (in full-sensor coordinates). An empty region means the whole frame. camera < 0:
/// not tracked. A frame-set stage may also give the region's corners (a rotated or skewed ROI);
/// `region` is then their bounding box.
struct EyeRegion {
  int camera = -1;
  Rect region;
  Corners corners;
  Eye eye = Eye::Left;  ///< The eye it shows.
  /// One image of both eyes together (a strip across them, PLUGINS-SPEC 19.3): no eye step runs on
  /// it, a step that reads both eyes at once does. `eye` doesn't apply. After the eyes' views.
  bool both = false;
  [[nodiscard]] bool tracked() const { return camera >= 0; }
};

/// Where a run's set time starts (SPEC 9.5): each camera's raw `hw_timestamp` that is time 0 (NaN until its first frame), and the
/// time of day at set time 0 (the recorded one for a recording replayed; else by the engine's clock against the set time; empty
/// until there is a set).
struct TimeZero {
  std::array<double, kMaxCameras> camera;
  std::string wall;
  /// When the cameras' clocks are mapped onto the engine's (D560): the engine's clock at set time 0; NaN when they aren't.
  double host = std::numeric_limits<double>::quiet_NaN();
  /// Each camera's mapping (CameraClockMap::Line) as it is now: the line through (`hw`, `host`) at `rate`, fitted by `method`
  /// ("latch" or "arrivals"); an empty method when the camera's clock isn't mapped.
  struct ClockMap {
    std::string method;
    double hw = std::numeric_limits<double>::quiet_NaN();
    double host = std::numeric_limits<double>::quiet_NaN();
    double rate = std::numeric_limits<double>::quiet_NaN();
  };
  std::array<ClockMap, kMaxCameras> map{};
  TimeZero() { camera.fill(std::numeric_limits<double>::quiet_NaN()); }
};

struct FrameSet {
  std::uint64_t sequence = 0;  ///< Counts FrameSets from the start of tracking.
  /// The set's time, in seconds from the source's first set (SPEC 9.5): the mean of its frames' `time` (each its camera's clock
  /// mapped onto the engine's, D560, or the camera's own time less its zero). NaN: no camera gave a time.
  double time = std::numeric_limits<double>::quiet_NaN();
  /// Not a frame set: one camera's frame that went into none (the cameras run on their own clocks and the faster one took an
  /// extra frame, or its partner was lost), given to the recording so the videos keep every frame (D560). Nothing tracks it.
  bool lone = false;
  std::array<FrameRef, kMaxCameras> frames;
  int camera_count = 0;
  /// The views, the left eye's first, each eye's in camera order (PLUGINS-SPEC 19.4): fixed for a
  /// run; a frame-set stage may move their regions (a face stage finding the eyes).
  std::array<EyeRegion, kMaxViews> views{};
  int view_count = 0;
  /// The cameras that see the face (rig.camera<N>.sees is "face"), one bit each: where face steps look.
  std::uint32_t face_cameras = 0;

  /// The first camera that sees the face, or -1.
  [[nodiscard]] int face_camera() const {
    for (int c = 0; c < camera_count; ++c) {
      if (face_cameras & (1u << c)) return c;
    }
    return -1;
  }

  [[nodiscard]] const FrameRef& frame(int camera) const { return frames.at(static_cast<std::size_t>(camera)); }
  /// An eye's first view; an untracked one if the eye has none.
  [[nodiscard]] const EyeRegion& eye(Eye e) const {
    for (int v = 0; v < view_count; ++v) {
      const EyeRegion& r = views[static_cast<std::size_t>(v)];
      if (r.eye == e && !r.both) return r;
    }
    static const EyeRegion none{};
    return none;
  }
  /// An eye's first view, to change its region (nullptr if the eye has none).
  [[nodiscard]] EyeRegion* first_view(Eye e) {
    for (int v = 0; v < view_count; ++v) {
      EyeRegion& r = views[static_cast<std::size_t>(v)];
      if (r.eye == e && !r.both) return &r;
    }
    return nullptr;
  }
  /// Sets the views (at most kMaxViews).
  template <class List>
  void set_views(const List& list) {
    view_count = 0;
    for (const EyeRegion& r : list) {
      if (view_count == kMaxViews) break;
      views[static_cast<std::size_t>(view_count++)] = r;
    }
  }
  /// The frame number of the first camera: the set's frame number.
  [[nodiscard]] std::uint64_t frame_number() const {
    return camera_count > 0 && frames[0] ? frames[0]->info().frame_number : 0;
  }
  /// The latest host arrival time among the set's frames: when the set was complete.
  [[nodiscard]] double arrival_time() const;
};

}  // namespace oi
