// The printed target for calibrating the cameras (PLUGINS-SPEC 8.14 (d)): the old OpenIris's page of
// dot grids (its Tools > Camera calibration, CameraCalibrationTarget.cs), and finding a grid's dots in
// an image. Eye cameras see 3 to 4 cm with a few mm of depth of focus, so the page isn't tilted
// about: it faces the cameras where the eyes go and moves in known steps along the head's forward
// axis.
//
// The page (US Letter, printed at 100 %) has three sizes of grid, A, B and C, each as a pair for the
// left and right eye, 63 mm apart, and two 150 mm rulers for the printer's scale. Each grid has a
// fiducial of missing dots at its center, where the eye goes: the center, some dots to its right and
// some above it. How many says which grid and which eye; the arms' different lengths give the dots'
// numbering, the grid's orientation and whether it looks mirrored. The PDF is the old OpenIris's
// (tools/make-calibration-target.py there), published on its website: keep both in step.
#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <vector>

#include <nlohmann/json_fwd.hpp>

#include "openiris/output_types.hpp"  // Point

namespace oi {

/// The printable page, and the manual's page on using it (the old OpenIris's website).
inline constexpr const char* kTargetPdfUrl = "https://omlab.berkeley.edu/OpenIris/downloads/OpenIris-calibration-targets.pdf";
inline constexpr const char* kTargetManualUrl = "https://omlab.berkeley.edu/OpenIris/user-manual/camera-calibration/";
/// The printed rulers' length, mm: what they measure gives the printer's scale.
inline constexpr double kTargetRulerMm = 150.0;
/// The distance between a pair's two grids on the page, mm (a typical adult's eyes).
inline constexpr double kTargetEyesApartMm = 63.0;

/// One of the page's grids.
struct TargetGrid {
  const char* name;      ///< "A", "B" or "C", as printed
  double pitch_mm;       ///< between dots, as designed
  double dot_mm;         ///< the dots' diameter
  int dots_per_side;     ///< in each row and column
  int up_arm;            ///< missing dots above the center
  /// Missing dots to the right of the center for an eye (0 left, 1 right): one more than above for
  /// the left eye, two more for the right.
  [[nodiscard]] int right_arm(int eye) const { return up_arm + (eye == 1 ? 2 : 1); }
  /// Whether (`column`, `row`) from the center (columns to the right, rows down, as printed) is one of
  /// the fiducial's missing dots for `eye`.
  [[nodiscard]] bool missing(int eye, int column, int row) const {
    return (row == 0 && column >= 0 && column <= right_arm(eye)) || (column == 0 && row < 0 && -row <= up_arm);
  }
};

/// The page's grids: A (1 mm pitch, the default), B (1.5 mm, bigger dots, for blurrier images) and C
/// (0.75 mm).
[[nodiscard]] std::span<const TargetGrid> printed_grids();
/// Which of printed_grids() `name` is; −1 for none.
[[nodiscard]] int printed_grid(const char* name);

/// A grid's dots found in an image.
struct DotGridFound {
  /// The dots' centers, px (the image's, plus the offset given: full-sensor px).
  std::vector<Point> dots;
  /// Each dot's column and row from the fiducial's center as printed (columns to the right, rows
  /// down); from some dot only when the fiducial wasn't found.
  std::vector<std::array<int, 2>> at;
  bool fiducial = false;  ///< The fiducial was found: the numbering is the printed one.
  bool mirrored = false;  ///< The grid looks mirrored in the image. The frames are flipped back for a camera behind a mirror (PLUGINS-SPEC 8.9), so this says the rig's Mirror is wrong.
  int grid = -1;          ///< Which of printed_grids(), from the fiducial; −1 when it wasn't found.
  int eye = -1;           ///< Whose grid it is (0 left, 1 right), from the fiducial; −1 when it wasn't found.
  Point center;           ///< Where the fiducial's center is (where the eye goes), px.
  double pitch_px = 0.0;  ///< Between neighboring dots, on average, px.
};

/// Finds a grid's dots in an 8-bit gray image (`stride` bytes a row; `x0`, `y0` added to every
/// position: where the image is on the sensor): dark round blobs on a light background (a local
/// threshold, then each blob's center weighted by how dark its pixels are), numbered by walking from
/// neighbor to neighbor (so perspective and some distortion don't matter), and the fiducial. Blobs cut
/// by the image's edge are left out. False when fewer than 12 dots are found.
bool find_dot_grid(const std::uint8_t* gray, int width, int height, int stride, double x0, double y0, DotGridFound& out);

/// As a command gives it: {"grid": "A", "eye": "left", "fiducial", "mirrored", "center": [x, y],
/// "pitch_px", "dots": [[x, y, column, row], …]} ("grid" and "eye" null when the fiducial wasn't found).
nlohmann::json to_json(const DotGridFound& grid);
/// False when it isn't one.
bool from_json(const nlohmann::json& j, DotGridFound& grid);

}  // namespace oi
