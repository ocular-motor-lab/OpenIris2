// Statuses, and what the built-in algorithms return inside their components (the pupil, glints, iris,
// eyelids and head pose finders). These aren't how components share data: components write and read the
// outputs defined in docs/outputs through the sample (PLUGINS-SPEC 3.10). Measures are in
// full-sensor image coordinates (spec 9.1): pixels, origin top-left, x right, y down, pixel
// centers at integers.
#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <limits>

#include "openiris/frameset.hpp"

namespace oi {

inline constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
/// Angles: π, and the conversions between degrees and radians (one set for every file).
inline constexpr double kPi = 3.14159265358979323846;
inline constexpr double kTwoPi = 2.0 * kPi;
inline constexpr double kRadPerDeg = kPi / 180.0;
inline constexpr double kDegPerRad = 180.0 / kPi;
/// The diameter of the circle whose area is `area` (any unit squared): 2 √(area / π). A size is an area (oi/pupil/size); a diameter is
/// arithmetic on it.
[[nodiscard]] inline double equivalent_diameter(double area) { return 2.0 * std::sqrt(area / kPi); }

/// Status of a measure (spec 10.7).
/// CutShort: measured, but over a shorter window than the step declared, because the samples stop
/// there: a recording's end, or a seek (PLUGINS-SPEC 23.4).
enum class Status : std::uint8_t { NotMeasured, Good, NoPupil, Blink, OutOfRoi, Failed, NoFace, CutShort };
const char* to_string(Status status);

inline constexpr int kMaxRadialAngles = 128;

/// Pupil (spec 10.2): area centroid, area, equivalent diameter, and the radial shape r(θ) at N
/// equally spaced angles from where its rays start (ox, oy), near the centroid. θ goes from +x toward
/// +y. NaN where the edge wasn't seen (hidden by a glint, or outside the image).
struct PupilMeasure {
  Status status = Status::NotMeasured;
  double quality = kNaN;  ///< 0 to 1.
  double cx = kNaN;
  double cy = kNaN;
  double area = kNaN;      ///< px²
  double diameter = kNaN;  ///< Equivalent diameter: 2 √(area / π), px.
  /// The area's central second moments, per unit area (px²): its ellipse (moment_ellipse).
  double mu20 = kNaN, mu02 = kNaN, mu11 = kNaN;
  int angles = 0;          ///< N; 0 if no shape was measured.
  std::array<float, kMaxRadialAngles> radii{};
  /// Where the rays start, the radial shape's origin (refine_pupil, D593): the centroid of the pixels
  /// darker than the threshold near the first pass's center, not the area centroid the rays then give.
  double ox = kNaN, oy = kNaN;

  [[nodiscard]] bool good() const { return status == Status::Good; }
  /// θ of radius i.
  [[nodiscard]] double angle(int i) const { return kTwoPi * i / angles; }
};

/// A glint (spec 10.3): a bright reflection.
struct Glint {
  double x = kNaN;
  double y = kNaN;
  double size = kNaN;  ///< Its area, px² of the sensor's frame (after the camera's rotation and flip).
};

/// The most lights a rig has (`rig.lights` refuses more). The one limit the glints have: their list has room for an item per light, so the room is
/// the rig's, not a number of the output's (a definition says `"capacity": "lights"`).
inline constexpr int kMaxLights = 32;

struct GlintsMeasure {
  Status status = Status::NotMeasured;
  int count = 0;  ///< The highest slot with a glint, plus one: slot k is light k (the slots aren't packed).
  std::array<Glint, kMaxLights> items{};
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
  [[nodiscard]] bool good() const { return status == Status::Good; }
};

}  // namespace oi
