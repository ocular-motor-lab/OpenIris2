// Face tracking with a camera that sees the whole face (a webcam), in two stages, and the pieces of
// them that are useful on their own (and testable without a camera). Three neural networks from
// Google's MediaPipe (Apache License 2.0), as ONNX files run by OpenCV's DNN module
// (models/mediapipe/README.md):
//
//   face.mediapipe (frame-set stage):
//   1. BlazeFace finds the face, only at the start or when the face was lost.
//   2. The face mesh finds 468 points on the face in every frame, in a square around the face
//      found in the previous frame. The head pose comes from six of them fitted to a generic face.
//      Each eye's region is four corners (PLUGINS-SPEC 4.1): a square level with the eye corners
//      and 2.3 eye widths wide.
//
//   iris.mediapipe (eye stage, in the iris slot):
//   3. The eye's region is resampled to 64 x 64, and the iris network finds the iris and the eye
//      opening in it.
// In visible light the
// pupil is hard to see, so the iris center stands in for the pupil center, and the iris diameter
// for the pupil diameter.
#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "openiris/measures.hpp"

namespace oi {

struct Point2 {
  double x = 0.0;
  double y = 0.0;
};

/// A square of an image, rotated: `size` px wide, centered at (cx, cy), rotated by `angle`
/// (radians, from +x toward +y). Resampled to `pixels` x `pixels`, its pixel (u, v) comes from
/// to_image(u, v). Pixel centers are at integer coordinates.
struct RotatedSquare {
  double cx = 0.0;
  double cy = 0.0;
  double size = 0.0;
  double angle = 0.0;

  /// The affine map from the resampled image (pixels x pixels) to the image: x = m[0] u + m[1] v
  /// + m[2], y = m[3] u + m[4] v + m[5].
  [[nodiscard]] std::array<double, 6> transform(int pixels) const;
  [[nodiscard]] Point2 to_image(Point2 p, int pixels) const;
  /// The smallest whole-pixel rectangle that contains the square.
  [[nodiscard]] Rect bounding_box() const;
};

/// The One Euro filter (Casiez, Roussel and Vogel, CHI 2012): smooths a noisy signal strongly when
/// it's still and little when it moves fast, so jitter goes away without much lag.
class OneEuroFilter {
 public:
  OneEuroFilter(double min_cutoff, double beta) : min_cutoff_(min_cutoff), beta_(beta) {}
  void reset(double value, double t);
  /// Filters a new value at time t (s). `unit` scales the speed (e.g. the eye width, so the
  /// filter behaves the same near and far).
  double filter(double value, double t, double unit = 1.0);
  [[nodiscard]] double value() const { return value_; }

 private:
  double min_cutoff_;
  double beta_;
  double value_ = 0.0;
  double derivative_ = 0.0;
  double last_t_ = 0.0;
};

/// The six face points used for the head pose, in image pixels: the nose tip, the chin, the outer
/// corners of the subject's right and left eyes, and the subject's right and left mouth corners.
using PosePoints = std::array<Point2, 6>;

/// Head pose by fitting a generic face to the six points (OpenCV's solvePnP), for an image
/// `width` x `height` px taken with a horizontal field of view of `fov_deg`. Relative to facing
/// the camera squarely. Status Failed if the fit fails, or if this build can't (no calib3d).
HeadMeasure head_pose(const PosePoints& points, int width, int height, double fov_deg);
/// The pixel positions of the six generic face points for a head at pose (yaw, pitch, roll, x, y,
/// z, as in HeadMeasure): the inverse of head_pose(), for tests.
PosePoints project_head(const HeadMeasure& pose, int width, int height, double fov_deg);

/// True if this build has the face stages (OpenCV with its dnn and calib3d modules).
bool face_tracking_supported();
/// The folder holding the MediaPipe models (face_detection_short_range.onnx, face_landmark.onnx,
/// iris_landmark.onnx): the mediapipe subfolder of the first of model_folders() (app_folders.hpp)
/// that has them. Empty if not found.
std::string find_face_models();

/// What face.mediapipe and iris.mediapipe find in a grayscale image, without the tracker: for tests
/// and timing.
struct FaceFinding {
  bool found = false;
  double score = 0.0;
  std::vector<Point2> mesh;  ///< 468 points, image pixels.
  std::array<IrisMeasure, 2> iris{};       ///< Left eye, right eye (the subject's).
  std::array<EyelidsMeasure, 2> eyelids{};
  HeadMeasure head;
  double detect_ms = 0.0;  ///< Time in each network, this image.
  double mesh_ms = 0.0;
  double iris_ms = 0.0;    ///< Both eyes.
};
/// Finds faces like face.mediapipe, image after image (each call continues from the face found in
/// the previous one, as frames of a video). Throws if this build can't or the models are missing.
class FaceFinder {
 public:
  FaceFinder();
  ~FaceFinder();
  FaceFinder(const FaceFinder&) = delete;
  FaceFinder& operator=(const FaceFinder&) = delete;
  /// `image` is `width` x `height`, `stride` bytes per row.
  FaceFinding find(const std::uint8_t* image, int width, int height, int stride, double fov_deg = 65.0);

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace oi
