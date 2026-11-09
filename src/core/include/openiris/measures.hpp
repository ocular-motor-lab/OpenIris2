// Measures: the contract between plugins (spec 10). Raw measures are in full-sensor image
// coordinates (spec 9.1): pixels, origin top-left, x right, y down, pixel centers at integers.
#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <limits>

#include "openiris/frameset.hpp"

namespace oi {

inline constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

/// Status of a measure (spec 10.7).
enum class Status : std::uint8_t { NotMeasured, Good, NoPupil, Blink, OutOfRoi, Skipped, Failed, NoFace };
const char* to_string(Status status);

inline constexpr int kMaxRadialAngles = 128;

/// Pupil (spec 10.2): area centroid, area, equivalent diameter, and the radial shape r(θ) at N
/// equally spaced angles from the centroid. θ goes from +x toward +y. NaN where the edge wasn't
/// seen (hidden by a glint, or outside the image).
struct PupilMeasure {
  Status status = Status::NotMeasured;
  double quality = kNaN;  ///< 0 to 1.
  double cx = kNaN;
  double cy = kNaN;
  double area = kNaN;      ///< px²
  double diameter = kNaN;  ///< Equivalent diameter: 2 √(area / π), px.
  int angles = 0;          ///< N; 0 if no shape was measured.
  std::array<float, kMaxRadialAngles> radii{};

  [[nodiscard]] bool good() const { return status == Status::Good; }
  /// θ of radius i.
  [[nodiscard]] double angle(int i) const { return 2.0 * 3.14159265358979323846 * i / angles; }
};

/// A glint (spec 10.3): a bright reflection, with optional labels.
struct Glint {
  double x = kNaN;
  double y = kNaN;
  double size = kNaN;
  int source = -1;   ///< Illuminator index, -1 if unknown.
  int purkinje = 0;  ///< 1 to 4, or 0 if unknown.
};

inline constexpr int kMaxGlints = 8;

struct GlintsMeasure {
  Status status = Status::NotMeasured;
  int count = 0;
  std::array<Glint, kMaxGlints> items{};
};

/// Iris (spec 10.4): center and radius, full-sensor image coordinates.
struct IrisMeasure {
  Status status = Status::NotMeasured;
  double cx = kNaN;
  double cy = kNaN;
  double radius = kNaN;  ///< px
  [[nodiscard]] bool good() const { return status == Status::Good; }
};

inline constexpr int kMaxEyelidPoints = 16;

/// The eye opening: its outline from one corner along the lower lid to the other corner and back
/// along the upper lid, and the distance between the lids in the middle.
struct EyelidsMeasure {
  Status status = Status::NotMeasured;
  int count = 0;  ///< Points in the outline.
  std::array<float, 2 * kMaxEyelidPoints> outline{};  ///< x0, y0, x1, y1…
  double opening = kNaN;  ///< Between the lids at the middle of the eye, px.
  double width = kNaN;    ///< Between the corners, px.
};

/// The view's region when it isn't an upright rectangle of the frame (a webcam's eye, found by a
/// face stage, PLUGINS-SPEC 4.1): four corners in the camera image, full-sensor coordinates, outer
/// pixel edges, from the eye image's top-left, clockwise. cx, cy, size and angle describe the same
/// region as a rotated square (exact when it is one), for drawing; `pixels` is the size the eye
/// image is shown at.
struct EyeView {
  bool resampled = false;
  std::array<double, 8> corners{};
  double cx = kNaN;
  double cy = kNaN;
  double size = kNaN;
  double angle = 0.0;
  int pixels = 0;
};

/// Everything measured for one eye in one FrameSet. Torsion arrives in v3.
/// Calibrated gaze (PLUGINS-SPEC 8): where the eye looks, in degrees from straight ahead, from a
/// calibration plugin's models. Fick angles: h positive to the subject's right, v up.
struct GazeMeasure {
  Status status = Status::NotMeasured;
  double h = kNaN;  ///< deg
  double v = kNaN;  ///< deg
  [[nodiscard]] bool good() const { return status == Status::Good; }
};

struct EyeResult {
  Eye eye = Eye::Left;
  bool tracked = false;
  int camera = -1;
  Rect region;  ///< The part of the camera image the eye pipeline looked at.
  std::uint64_t frame_number = 0;
  double hw_timestamp = kNaN;
  PupilMeasure pupil_approx;
  PupilMeasure pupil;
  GlintsMeasure glints;
  IrisMeasure iris;
  EyelidsMeasure eyelids;
  EyeView view;
  GazeMeasure gaze;  ///< Calibrated; NotMeasured without a gaze calibration.
};

/// Head pose from a camera that sees the face (spec 10.6). Relative to the head facing the camera
/// squarely. Angles in degrees, positive toward the subject's right (yaw), chin up (pitch), right
/// ear down (roll). Position of the nose tip from the camera, mm: to the subject's right, up, and
/// the distance.
struct HeadMeasure {
  Status status = Status::NotMeasured;
  double yaw = kNaN;
  double pitch = kNaN;
  double roll = kNaN;
  double x = kNaN;
  double y = kNaN;
  double z = kNaN;
  /// Relative to the head reference (a moment looking straight ahead), from a calibration plugin;
  /// NaN without one.
  double rel_yaw = kNaN;
  double rel_pitch = kNaN;
  double rel_roll = kNaN;
  [[nodiscard]] bool good() const { return status == Status::Good; }
};

inline constexpr int kMaxFacePoints = 40;

/// A face found in a camera image, for display: its outline and the region it was searched in.
struct FaceMeasure {
  Status status = Status::NotMeasured;
  int camera = -1;
  double score = kNaN;  ///< 0 to 1: how sure the detector is there's a face.
  int count = 0;        ///< Points in the outline.
  std::array<float, 2 * kMaxFacePoints> outline{};
  double region_cx = kNaN;  ///< Where the face was searched for (a rotated square, as EyeView).
  double region_cy = kNaN;
  double region_size = kNaN;
  double region_angle = 0.0;
  double process_ms = kNaN;  ///< Time spent finding the face and eyes in this frame.
};

}  // namespace oi
