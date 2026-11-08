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
enum class Status : std::uint8_t { NotMeasured, Good, NoPupil, Blink, OutOfRoi, Skipped, Failed };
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

/// Everything measured for one eye in one FrameSet. Iris, eyelids and torsion arrive in v3.
struct EyeResult {
  Eye eye = Eye::Left;
  bool tracked = false;
  int camera = -1;
  std::uint64_t frame_number = 0;
  double hw_timestamp = kNaN;
  PupilMeasure pupil_approx;
  PupilMeasure pupil;
  GlintsMeasure glints;
};

}  // namespace oi
