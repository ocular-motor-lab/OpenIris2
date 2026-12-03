// The webcam stages (face.hpp), MediaPipe's part of the webcam plugin: webcam.face.mediapipe (frame set:
// face, landmarks, head pose), webcam.eyes.mediapipe (frame set: each eye's region as four corners, from
// the landmarks) and webcam.iris.mediapipe (per eye: iris and eyelids in that region).
// Built only with OpenCV's dnn and calib3d modules.
#include "face.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <optional>
#include <stdexcept>

#include "openiris/app_folders.hpp"
#include "openiris/clock.hpp"
#include "openiris/euler.hpp"
#include "openiris/model_files.hpp"
#include "openiris/pipeline.hpp"

#include <opencv2/calib3d.hpp>
#include <opencv2/core.hpp>
#include <opencv2/dnn.hpp>
#include <opencv2/imgproc.hpp>

namespace oi {

namespace fs = std::filesystem;

namespace {

// The generic face for the head pose, mm, in the order of PosePoints. x toward the subject's left
// (right in the image when facing the camera), y up, z toward the camera; at 0 the point between the
// eyes, as the head's position is (oi/head/position): midway between the outer eye corners, where the
// eyes' centers of rotation about are (until 2026-11-21 the nose tip, 43 mm from it).
constexpr std::array<std::array<double, 3>, 6> kFaceModel{{
    {0, -34, 27},    // nose tip
    {0, -100, 14},   // chin
    {-45, 0, 0},     // outer corner of the right eye
    {45, 0, 0},      // outer corner of the left eye
    {-30, -64, 2},   // right mouth corner
    {30, -64, 2},    // left mouth corner
}};

double clamp1(double x) { return std::max(-1.0, std::min(1.0, x)); }
}  // namespace

// ---- OneEuroFilter: plain math (RotatedSquare is the core's, rotated_square.cpp) ----

void OneEuroFilter::reset(double value, double t) {
  value_ = value;
  derivative_ = 0.0;
  last_t_ = t;
}

double OneEuroFilter::filter(double value, double t, double unit) {
  double dt = t - last_t_;
  if (dt <= 0 || dt > 1) dt = 1 / 30.0;
  last_t_ = t;
  auto alpha = [dt](double cutoff) {
    const double tau = 1 / (kTwoPi * cutoff);
    return 1 / (1 + tau / dt);
  };
  constexpr double kDerivativeCutoff = 1.0;
  derivative_ += alpha(kDerivativeCutoff) * ((value - value_) / dt - derivative_);
  const double cutoff = min_cutoff_ + beta_ * std::abs(derivative_) / unit;
  value_ += alpha(cutoff) * (value - value_);
  return value_;
}

PosePoints project_head(const HeadMeasure& pose, int width, int height, double fov_deg) {
  // The head's orientation, as head_pose() reads it back: yaw about the vertical, then pitch, then
  // roll (with roll's sine scaled so that head_pose()'s roll comes out exactly).
  const double y = -pose.yaw / kDegPerRad;
  const double p = -pose.pitch / kDegPerRad;
  const double r = std::asin(clamp1(std::sin(pose.roll / kDegPerRad) / std::cos(pose.pitch / kDegPerRad)));
  using M = std::array<std::array<double, 3>, 3>;
  auto mul = [](const M& a, const M& b) {
    M c{};
    for (int i = 0; i < 3; ++i)
      for (int j = 0; j < 3; ++j)
        for (int k = 0; k < 3; ++k) c[i][j] += a[i][k] * b[k][j];
    return c;
  };
  const M ry{{{std::cos(y), 0, std::sin(y)}, {0, 1, 0}, {-std::sin(y), 0, std::cos(y)}}};
  const M rx{{{1, 0, 0}, {0, std::cos(p), -std::sin(p)}, {0, std::sin(p), std::cos(p)}}};
  const M rz{{{std::cos(r), -std::sin(r), 0}, {std::sin(r), std::cos(r), 0}, {0, 0, 1}}};
  const M head = mul(mul(ry, rx), rz);
  const double f = width / 2.0 / std::tan(fov_deg / kDegPerRad / 2);
  PosePoints out{};
  for (std::size_t i = 0; i < kFaceModel.size(); ++i) {
    std::array<double, 3> v{};
    for (int row = 0; row < 3; ++row) {
      for (int k = 0; k < 3; ++k) v[row] += head[row][k] * kFaceModel[i][k];
    }
    // From the face's frame (y up, z toward the camera) to the camera's (y down, z away).
    const double X = v[0] - pose.x;
    const double Y = -v[1] - pose.y;
    const double Z = -v[2] + pose.z;
    out[i] = {f * X / Z + (width - 1) / 2.0, f * Y / Z + (height - 1) / 2.0};  // the image's center: pixel centers at integers (SPEC 9.1)
  }
  return out;
}

bool face_tracking_supported() { return true; }

HeadMeasure head_pose(const PosePoints& points, int width, int height, double fov_deg) {
  HeadMeasure h;
  h.status = Status::Failed;
  std::vector<cv::Point3d> model;
  std::vector<cv::Point2d> image;
  for (std::size_t i = 0; i < points.size(); ++i) {
    model.emplace_back(kFaceModel[i][0], kFaceModel[i][1], kFaceModel[i][2]);
    image.emplace_back(points[i].x, points[i].y);
  }
  const double f = width / 2.0 / std::tan(fov_deg / kDegPerRad / 2);
  const cv::Matx33d camera(f, 0, (width - 1) / 2.0, 0, f, (height - 1) / 2.0, 0, 0, 1);  // the image's center: pixel centers at integers (SPEC 9.1)
  cv::Mat rvec, tvec;
  try {
    if (!cv::solvePnP(model, image, camera, cv::noArray(), rvec, tvec, false, cv::SOLVEPNP_ITERATIVE)) return h;
  } catch (const cv::Exception&) {
    return h;
  }
  cv::Matx33d R;
  cv::Rodrigues(rvec, R);
  // Relative to facing the camera: the camera's axes are x right in the image (the subject's
  // left), y down and z away, so facing it is diag(1, -1, -1).
  cv::Matx33d r;
  for (int row = 0; row < 3; ++row) {
    for (int col = 0; col < 3; ++col) r(row, col) = (row == 0 ? 1 : -1) * R(row, col);
  }
  // Fick angles from where the face points (its z axis) and where its left (x axis) points.
  const double fx = r(0, 2), fy = r(1, 2), fz = r(2, 2);
  h.yaw = std::atan2(-fx, fz) * kDegPerRad;
  h.pitch = std::asin(clamp1(fy)) * kDegPerRad;
  h.roll = std::asin(clamp1(r(1, 0))) * kDegPerRad;
  const auto t = tvec.ptr<double>();
  h.x = -t[0];
  h.y = -t[1];
  h.z = t[2];
  // A fit behind the camera, or absurdly far, is a failure.
  h.status = h.z > 50 && h.z < 5000 ? Status::Good : Status::Failed;
  return h;
}

std::string find_face_models() {
  auto has = [](const fs::path& d) {
    std::error_code ec;
    return fs::exists(d / "face_landmark.onnx", ec) && fs::exists(d / "face_detection_short_range.onnx", ec) &&
           fs::exists(d / "iris_landmark.onnx", ec);
  };
  for (const auto& folder : model_folders()) {
    if (has(folder / "mediapipe")) return (folder / "mediapipe").string();
  }
  return {};
}

namespace {

// ---- Networks ----

/// An ONNX network that takes a square grayscale image (as three equal RGB channels).
class Network {
 public:
  Network(const std::string& folder, const std::string& file, int size, std::vector<cv::String> outputs)
      : size_(size), outputs_(std::move(outputs)) {
    const fs::path path = fs::path(folder) / file;
    net_ = cv::dnn::readNetFromONNX(path.string());
    note_model_file({"mediapipe", fs::path(file).stem().string(), "", sha256_file(path), path.string(),
                     std::string("OpenCV DNN ") + CV_VERSION + ", CPU"});
    net_.setPreferableBackend(cv::dnn::DNN_BACKEND_OPENCV);
    net_.setPreferableTarget(cv::dnn::DNN_TARGET_CPU);
    const int dims[4] = {1, 3, size, size};
    blob_.create(4, dims, CV_32F);
  }

  /// `image`: size x size, 8-bit. Values become pixel * scale + offset. `mirror` flips it left-right.
  const std::vector<cv::Mat>& run(const cv::Mat& image, float scale, float offset, bool mirror = false) {
    const int plane = size_ * size_;
    auto* in = blob_.ptr<float>();
    for (int y = 0; y < size_; ++y) {
      const std::uint8_t* row = image.ptr<std::uint8_t>(y);
      for (int x = 0; x < size_; ++x) {
        const float v = row[mirror ? size_ - 1 - x : x] * scale + offset;
        const int i = y * size_ + x;
        in[i] = v;
        in[plane + i] = v;
        in[2 * plane + i] = v;
      }
    }
    net_.setInput(blob_);
    net_.forward(results_, outputs_);
    for (auto& r : results_) {
      if (!r.isContinuous()) r = r.clone();
    }
    return results_;
  }

  [[nodiscard]] int size() const { return size_; }

 private:
  cv::dnn::Net net_;
  int size_;
  std::vector<cv::String> outputs_;
  cv::Mat blob_;
  std::vector<cv::Mat> results_;
};

cv::Mat cut_out(const cv::Mat& image, const RotatedSquare& square, int pixels) {
  const auto m = square.transform(pixels);
  const cv::Matx23d t(m[0], m[1], m[2], m[3], m[4], m[5]);
  cv::Mat out;
  cv::warpAffine(image, out, t, cv::Size(pixels, pixels), cv::INTER_LINEAR | cv::WARP_INVERSE_MAP, cv::BORDER_REPLICATE);
  return out;
}

double ms_since(double t0) { return (now() - t0) * 1000.0; }

// Points of the face mesh.
constexpr int kRightEyeOuter = 33;
constexpr int kRightEyeInner = 133;
constexpr int kLeftEyeInner = 362;
constexpr int kLeftEyeOuter = 263;
constexpr int kNoseTip = 1;
constexpr int kChin = 152;
constexpr int kMouthRight = 61;
constexpr int kMouthLeft = 291;
// The outline of the face, in order around it.
constexpr std::array<int, 36> kFaceOval{10,  338, 297, 332, 284, 251, 389, 356, 454, 323, 361, 288,
                                        397, 365, 379, 378, 400, 377, 152, 148, 176, 149, 150, 136,
                                        172, 58,  132, 93,  234, 127, 162, 21,  54,  103, 67,  109};

constexpr double kFaceRegionScale = 1.5;  // the mesh's input square, in face sizes
constexpr double kEyeSquareWidths = 2.3;  // an eye image, in eye widths (corner to corner)
constexpr int kMeshPoints = 468;
constexpr int kIrisInput = 64;

struct Face {
  double score = 0;
  Point2 center;
  double size = 0;
  Point2 eye_a, eye_b;  // the two eye keypoints, left to right in the image
};

/// A quadrilateral of an image, in image pixels: outer pixel edges, from the top-left, clockwise.
using Quad = std::array<Point2, 4>;

Quad corners_of(const RotatedSquare& sq) {
  const double h = sq.size / 2, c = std::cos(sq.angle), s = std::sin(sq.angle);
  auto at = [&](double u, double v) { return Point2{sq.cx + u * c - v * s, sq.cy + u * s + v * c}; };
  return {at(-h, -h), at(h, -h), at(h, h), at(-h, h)};
}

/// Smooths an eye's square from frame to frame: still eye images, little lag when the head moves.
struct EyeSmoother {
  OneEuroFilter x{1.5, 5.0}, y{1.5, 5.0}, width{0.5, 1.0}, angle{0.5, 1.0};

  RotatedSquare update(Point2 a, Point2 b, double t, bool reset, bool smooth) {
    const double dx = b.x - a.x, dy = b.y - a.y;
    const double nx = (a.x + b.x) / 2, ny = (a.y + b.y) / 2;
    const double nw = std::hypot(dx, dy), na = std::atan2(dy, dx);
    if (reset || !smooth) {
      x.reset(nx, t);
      y.reset(ny, t);
      width.reset(nw, t);
      angle.reset(na, t);
    } else {
      const double unit = width.value();
      x.filter(nx, t, unit);
      y.filter(ny, t, unit);
      width.filter(nw, t, unit);
      angle.filter(na, t);
    }
    return {x.value(), y.value(), width.value() * kEyeSquareWidths, angle.value()};
  }
};

/// The face step: the detector and the face mesh, and what carries over from frame to frame. Gives
/// the face, the head pose and each eye's square.
class FaceEngine {
 public:
  explicit FaceEngine(const std::string& folder)
      : detector_(folder, "face_detection_short_range.onnx", 128, {"regressors", "classificators"}),
        mesh_(folder, "face_landmark.onnx", 192, {"landmarks", "scores"}) {
    // Anchors of BlazeFace (short range, 128 x 128): 16 x 16 cells with 2 anchors, 8 x 8 with 6.
    for (const auto& [grid, per_cell] : {std::pair{16, 2}, std::pair{8, 6}}) {
      for (int y = 0; y < grid; ++y)
        for (int x = 0; x < grid; ++x)
          for (int a = 0; a < per_cell; ++a) anchors_.push_back({(x + 0.5) / grid, (y + 0.5) / grid});
    }
  }

  void reset() {
    region_.reset();
    last_frame_ = 0;
  }

  struct Settings {
    double min_score = 0.5;
    double fov = 65.0;
    bool smooth = true;
  };

  /// Finds the face and the eyes in a grayscale image. `t` (s) and `frame` order the frames. Fills
  /// found, score, mesh, head, detect_ms and mesh_ms.
  FaceFinding track(const cv::Mat& image, double t, std::uint64_t frame, const Settings& s) {
    FaceFinding out;
    if (frame < last_frame_) region_.reset();  // a video went back: start again
    last_frame_ = frame;
    bool fresh = false;
    const bool found = find_mesh(image, s, out, fresh);
    last_region_ = region_used_;
    if (!found) return out;
    out.found = true;
    const auto& m = out.mesh;

    // Eyes. Without mirroring, the subject's right eye is on the left of the image.
    const RotatedSquare right = eyes_[1].update(m[kRightEyeOuter], m[kRightEyeInner], t, fresh, s.smooth);
    const RotatedSquare left = eyes_[0].update(m[kLeftEyeInner], m[kLeftEyeOuter], t, fresh, s.smooth);
    eye_squares_ = {left, right};

    out.head = head_pose({m[kNoseTip], m[kChin], m[kRightEyeOuter], m[kLeftEyeOuter], m[kMouthRight], m[kMouthLeft]},
                         image.cols, image.rows, s.fov);
    return out;
  }

  [[nodiscard]] const std::array<RotatedSquare, 2>& eye_squares() const { return eye_squares_; }
  [[nodiscard]] const std::optional<RotatedSquare>& last_region() const { return last_region_; }

 private:
  std::optional<Face> detect(const cv::Mat& image, double min_score) {
    constexpr int kSize = 128;
    const double scale = static_cast<double>(kSize) / std::max(image.cols, image.rows);
    const cv::Size scaled(std::max(1, static_cast<int>(std::lround(image.cols * scale))),
                          std::max(1, static_cast<int>(std::lround(image.rows * scale))));
    cv::Mat input = cv::Mat::zeros(kSize, kSize, CV_8U);
    cv::resize(image, input(cv::Rect({0, 0}, scaled)), scaled, 0, 0, cv::INTER_AREA);
    const auto& r = detector_.run(input, 2.0F / 255.0F, -1.0F);
    const float* reg = r[0].ptr<float>();
    const float* scores = r[1].ptr<float>();
    int best = 0;
    for (int i = 1; i < static_cast<int>(anchors_.size()); ++i) {
      if (scores[i] > scores[best]) best = i;
    }
    const double score = 1 / (1 + std::exp(-std::clamp(static_cast<double>(scores[best]), -100.0, 100.0)));
    if (score < min_score) return std::nullopt;
    const Point2 a = anchors_[static_cast<std::size_t>(best)];
    const float* b = reg + static_cast<std::ptrdiff_t>(best) * 16;
    auto point = [&](int k) {
      return Point2{(b[4 + 2 * k] / kSize + a.x) * kSize / scale, (b[5 + 2 * k] / kSize + a.y) * kSize / scale};
    };
    Face f;
    f.score = score;
    f.center = {(b[0] / kSize + a.x) * kSize / scale, (b[1] / kSize + a.y) * kSize / scale};
    f.size = std::max(b[2], b[3]) / scale;
    f.eye_a = point(0);
    f.eye_b = point(1);
    return f;
  }

  bool find_mesh(const cv::Mat& image, const Settings& s, FaceFinding& out, bool& fresh) {
    region_used_.reset();
    for (int attempt = 0; attempt < 2; ++attempt) {
      if (!region_) {
        const double t0 = now();
        const auto face = detect(image, s.min_score);
        out.detect_ms = ms_since(t0);
        if (!face) return false;
        const double angle = std::atan2(face->eye_b.y - face->eye_a.y, face->eye_b.x - face->eye_a.x);
        region_ = RotatedSquare{face->center.x, face->center.y, face->size * kFaceRegionScale, angle};
        fresh = true;
      }
      const double t0 = now();
      const int n = mesh_.size();
      const cv::Mat input = cut_out(image, *region_, n);
      const auto& r = mesh_.run(input, 1.0F / 255.0F, 0.0F);
      out.mesh_ms += ms_since(t0);
      const float* lm = r[0].ptr<float>();
      const double score = r[1].ptr<float>()[0];
      out.score = score;
      region_used_ = region_;
      if (score >= s.min_score && r[0].total() >= static_cast<std::size_t>(3 * kMeshPoints)) {
        out.mesh.resize(kMeshPoints);
        for (int i = 0; i < kMeshPoints; ++i) {
          // Fractions of the input with 0 at the edge of the first pixel; here 0 is its center.
          out.mesh[static_cast<std::size_t>(i)] = region_->to_image({lm[3 * i] * n - 0.5, lm[3 * i + 1] * n - 0.5}, n);
        }
        region_ = region_around(out.mesh);
        return true;
      }
      region_.reset();  // lost the face: look for it again, once
      if (fresh) return false;
    }
    return false;
  }

  static RotatedSquare region_around(const std::vector<Point2>& p) {
    const Point2 a = p[kRightEyeOuter], b = p[kLeftEyeOuter];
    const double angle = std::atan2(b.y - a.y, b.x - a.x);
    const double c = std::cos(angle), s = std::sin(angle);
    double u0 = 1e300, u1 = -1e300, v0 = 1e300, v1 = -1e300;
    for (const auto& q : p) {
      const double u = q.x * c + q.y * s, v = -q.x * s + q.y * c;
      u0 = std::min(u0, u);
      u1 = std::max(u1, u);
      v0 = std::min(v0, v);
      v1 = std::max(v1, v);
    }
    const double cu = (u0 + u1) / 2, cv = (v0 + v1) / 2;
    return {cu * c - cv * s, cu * s + cv * c, std::max(u1 - u0, v1 - v0) * kFaceRegionScale, angle};
  }

  Network detector_;
  Network mesh_;
  std::vector<Point2> anchors_;
  std::optional<RotatedSquare> region_;       // where to look for the face in the next frame
  std::optional<RotatedSquare> region_used_;  // where it was looked for in this one
  std::optional<RotatedSquare> last_region_;
  std::array<EyeSmoother, 2> eyes_;
  std::array<RotatedSquare, 2> eye_squares_{};
  std::uint64_t last_frame_ = 0;
};

/// The eye step: the iris network on one eye's region, given as four corners. No state between
/// frames.
class IrisEngine {
 public:
  explicit IrisEngine(const std::string& folder)
      : iris_(folder, "iris_landmark.onnx", kIrisInput, {"output_eyes_contours_and_brows", "output_iris"}) {}

  /// `quad`: the eye's region in `image` (pixels). `right`: the subject's right eye, which the
  /// network sees mirrored (it was trained on left eyes).
  void find(const cv::Mat& image, const Quad& quad, bool right, double blink_ratio, IrisMeasure& ir,
            EyelidsMeasure& lids) {
    // The eye image's corners, at the outer pixel edges; mirrored for a right eye by taking the
    // region's corners right to left.
    constexpr float e = -0.5F, f = kIrisInput - 0.5F;
    const std::array<cv::Point2f, 4> src{{{e, e}, {f, e}, {f, f}, {e, f}}};
    std::array<cv::Point2f, 4> dst;
    for (int i = 0; i < 4; ++i) {
      const Point2 q = quad[static_cast<std::size_t>(right ? (i ^ 1) : i)];
      dst[static_cast<std::size_t>(i)] = {static_cast<float>(q.x), static_cast<float>(q.y)};
    }
    const cv::Matx33d h = cv::getPerspectiveTransform(src.data(), dst.data());  // eye image to image
    cv::Mat input;
    cv::warpPerspective(image, input, h, cv::Size(kIrisInput, kIrisInput), cv::INTER_LINEAR | cv::WARP_INVERSE_MAP,
                        cv::BORDER_REPLICATE);
    const auto& r = iris_.run(input, 1.0F / 255.0F, 0.0F);
    const float* contour = r[0].ptr<float>();
    const float* iris = r[1].ptr<float>();
    auto point = [&](const float* pts, int i) {
      // Fractions of the input with 0 at the edge of the first pixel; here 0 is its center.
      const double u = pts[3 * i] - 0.5, v = pts[3 * i + 1] - 0.5;
      const double w = h(2, 0) * u + h(2, 1) * v + h(2, 2);
      return Point2{(h(0, 0) * u + h(0, 1) * v + h(0, 2)) / w, (h(1, 0) * u + h(1, 1) * v + h(1, 2)) / w};
    };
    const Point2 center = point(iris, 0);
    double radius = 0;
    for (int i = 1; i <= 4; ++i) {
      const Point2 q = point(iris, i);
      radius += std::hypot(q.x - center.x, q.y - center.y) / 4;
    }

    // The first 16 contour points outline the eye opening: a corner (0), the lower lid (1-7), the
    // other corner (8), and the upper lid from near corner 0 toward corner 8 (9-15). Stored as a
    // closed outline: 0 to 8 along the lower lid, then back along the upper lid (15 to 9).
    lids.count = kMaxEyelidPoints;
    for (int i = 0; i < kMaxEyelidPoints; ++i) {
      const Point2 q = point(contour, i <= 8 ? i : 24 - i);
      lids.outline[static_cast<std::size_t>(2 * i)] = static_cast<float>(q.x);
      lids.outline[static_cast<std::size_t>(2 * i + 1)] = static_cast<float>(q.y);
    }
    auto at = [&](int i) { return Point2{lids.outline[static_cast<std::size_t>(2 * i)], lids.outline[static_cast<std::size_t>(2 * i + 1)]}; };
    const Point2 c0 = at(0), c8 = at(8), low = at(4), up = at(12);  // corners, middles of the lids
    lids.width = std::hypot(c8.x - c0.x, c8.y - c0.y);
    lids.opening = std::hypot(up.x - low.x, up.y - low.y);
    const bool open = lids.width > 0 && lids.opening / lids.width >= blink_ratio;
    lids.status = Status::Good;

    ir.cx = center.x;
    ir.cy = center.y;
    ir.radius = radius;
    ir.status = open ? Status::Good : Status::Blink;
  }

 private:
  Network iris_;
};

// ---- FaceFinder (no tracker) ----

std::string models_or_throw() {
  std::string folder = find_face_models();
  if (folder.empty()) {
    throw std::runtime_error(
        "the face tracking models (models/mediapipe/*.onnx) weren't found: set OPENIRIS_MODELS to the models folder");
  }
  return folder;
}
}  // namespace

struct FaceFinder::Impl {
  std::string folder = models_or_throw();
  FaceEngine face{folder};
  IrisEngine iris{folder};
  std::uint64_t calls = 0;
};

FaceFinder::FaceFinder() : impl_(std::make_unique<Impl>()) {}
FaceFinder::~FaceFinder() = default;

FaceFinding FaceFinder::find(const std::uint8_t* image, int width, int height, int stride, double fov_deg) {
  const cv::Mat m(height, width, CV_8U, const_cast<std::uint8_t*>(image), static_cast<std::size_t>(stride));
  FaceEngine::Settings s;
  s.fov = fov_deg;
  const auto n = impl_->calls++;
  FaceFinding out = impl_->face.track(m, static_cast<double>(n) / 30.0, n, s);
  if (!out.found) return out;
  const double t0 = now();
  for (std::size_t e = 0; e < 2; ++e) {
    impl_->iris.find(m, corners_of(impl_->face.eye_squares()[e]), e == 1, 0.15, out.iris[e], out.eyelids[e]);
  }
  out.iris_ms = ms_since(t0);
  return out;
}

// ---- The stages ----

namespace {

/// The face step (frame set): the face, its mesh and the head pose. The eyes' images are another
/// step's (webcam.eyes.mediapipe, or a strip of both eyes: webcam.eyes.saccadejs).
class FaceMediaPipeStage : public FrameSetStage {
 public:
  void declare(Declarations& d) override {
    d.describe("Face (MediaPipe)", "The face, its landmarks and the head's turn, in a webcam",
               "Finds the face in a camera that sees it, such as a webcam: its outline, its mesh of landmarks, and how "
               "the head is turned. Steps after it use the landmarks: Eye regions (MediaPipe) gives each eye its "
               "image; Eye embedding (SaccadeJS) cuts one image of both eyes.",
               "MediaPipe's face detection and face landmark networks, run with OpenCV DNN. The detector runs only when "
               "the face is lost; otherwise the mesh looks where the face was in the previous frame. Head pose from six "
               "landmarks of a generic face and an assumed field of view of the camera (a webcam doesn't report its "
               "own), so its distance is approximate. Runs on the first camera that sees the face.");
    Settings& s = d.settings();
    const std::string& prefix = d.prefix();
    {
      ParamDesc score;
      score.path = prefix + "min_score";
      score.label = "Face score";
      score.type = ParamType::Double;
      score.default_value = 0.5;
      score.min = 0.05;
      score.max = 0.99;
      score.help = "How sure the networks must be that they see a face.";
      min_score_ = Param<double>{s.declare(std::move(score))};
    }
    fov_ = Param<double>{s.declare_double(prefix + "field_of_view", 65, 10, 170, "deg",
                                          "The camera's horizontal field of view, assumed: a webcam doesn't report its "
                                          "own, so the default is a typical one (as MediaPipe's face geometry does). "
                                          "A wrong value scales the head's distance and position, not its angles: with "
                                          "65, a camera of 60 reads about 10 % too far and one of 70 about 9 % too "
                                          "near. Set it from the camera's specifications if you have them.")};
    (void)d.require<out::ImageFace>("The whole frame of the camera that sees the face.");
    pose_ = d.provide<out::HeadCameraPose>(
        "The head relative to the camera: yaw, pitch, roll, the same as a quaternion, and the position of the point "
        "between the eyes from the face's size and the field of view (approximate: a generic face, an assumed field "
        "of view). The head step (oi.head.sensor) gives the head in the world from it.");
    face_ = d.provide<out::mediapipe::FaceDetection>("Detection score, outline, and where the face was searched.");
    // On the camera that sees it (its "camera" field): its outline with the score, and the square
    // the mesh searched in.
    d.overlay({.kind = OverlayMark::Kind::Outline, .output = "mediapipe/face/detection", .field = "outline", .color = 0x34D399DCu,
               .label = "Face", .value = "score", .camera = "camera", .missing = "No face"});
    d.overlay({.kind = OverlayMark::Kind::Square, .output = "mediapipe/face/detection", .field = "search_center",
               .size = "search_size", .color = 0xFFFFFF46u, .angle = "search_angle", .camera = "camera"});
    landmarks_ = d.provide<out::mediapipe::FaceLandmarks>("The face mesh's 468 points, full-sensor pixels.");
  }

  void reset() override {
    if (engine_) engine_->reset();
  }

  void process(FrameSetContext& c) override {
    FrameSet& set = c.set;
    const SettingsSnapshot& settings = c.settings;
    SampleBlock& sample = c.sample;
    const double t0 = now();
    // The camera that sees the face.
    const int cam = set.face_camera();
    if (cam < 0 || cam >= set.camera_count || !set.frame(cam)) return;
    if (!engine_) engine_ = std::make_unique<FaceEngine>(models_or_throw());
    const Frame& f = *set.frame(cam);
    const cv::Mat image(f.height(), f.width(), CV_8U, const_cast<std::uint8_t*>(f.data()), static_cast<std::size_t>(f.stride()));
    FaceEngine::Settings s;
    s.min_score = settings.get(min_score_);
    s.fov = settings.get(fov_);
    s.smooth = false;  // the eye squares are webcam.eyes.mediapipe's, with their own smoothing
    const FaceFinding found = engine_->track(image, set.time, f.info().frame_number, s);

    // Results in full-sensor coordinates: the frame's ROI offset.
    const double ox = f.info().roi.x, oy = f.info().roi.y;
    auto& face = sample.write(face_, 0, found.found ? Status::Good : Status::NoFace, found.score);
    face.camera = cam;
    face.score = found.score;
    if (const auto& r = engine_->last_region()) {
      face.search_center = {r->cx + ox, r->cy + oy};
      face.search_size = r->size;
      face.search_angle = r->angle * kDegPerRad;  // the search square is turned in degrees, as every angle in a sample
    }
    if (!found.found) {
      // No eye regions this frame: the eye stages see no face (mediapipe/face/detection says so).
      sample.write(pose_, 0, Status::NoFace);
      sample.write(landmarks_, 0, Status::NoFace);
      face.process_time = ms_since(t0);
      return;
    }
    // Every landmark, for stages that cut out regions by fixed points (webcam.eyes.saccadejs).
    auto& lm = sample.write(landmarks_, 0, Status::Good);
    lm.points.count = static_cast<int>(std::min(found.mesh.size(), lm.points.points.size()));
    for (std::size_t i = 0; i < static_cast<std::size_t>(lm.points.count); ++i) {
      lm.points.points[i] = {found.mesh[i].x + ox, found.mesh[i].y + oy};
    }
    face.outline.count = static_cast<int>(std::min(kFaceOval.size(), face.outline.points.size()));
    for (std::size_t i = 0; i < static_cast<std::size_t>(face.outline.count); ++i) {
      const Point2 q = found.mesh[static_cast<std::size_t>(kFaceOval[i])];
      face.outline.points[i] = {q.x + ox, q.y + oy};
    }
    const HeadMeasure& h = found.head;
    auto& o = sample.write(pose_, 0, h.status);
    o.euler = {.z = h.yaw, .y = h.pitch, .x = h.roll};
    o.quaternion = quaternion_from_euler_zyx(o.euler);
    o.position = head_position_from_camera(h.x, h.y, h.z);
    o.camera = cam;
    face.process_time = ms_since(t0);
  }

 private:
  std::unique_ptr<FaceEngine> engine_;
  Param<double> min_score_, fov_;
  Out<out::HeadCameraPose> pose_;
  Out<out::mediapipe::FaceDetection> face_;
  Out<out::mediapipe::FaceLandmarks> landmarks_;
};

/// The eye regions step (frame set): each eye's view on the camera that sees the face, from the face
/// mesh's eye corners (PLUGINS-SPEC 19.4).
class EyeRegionsMediaPipeStage : public FrameSetStage {
 public:
  [[nodiscard]] ViewsGiven views_given() const override { return ViewsGiven::EachEye; }

  void declare(Declarations& d) override {
    d.describe("Eye regions (MediaPipe)", "Each eye's image, cut where the face mesh puts it",
               "Gives each eye its image, cut from the camera that sees the face where the face mesh puts the eye. "
               "Use it after Face (MediaPipe), and before eye steps such as Iris and eyelids (MediaPipe), which "
               "measure in each eye's image.",
               "From the face mesh's two corners of each eye: a square level with them, 2.3 eye widths wide, as four "
               "corners (PLUGINS-SPEC 4.1), smoothed with a One Euro filter so the eye images stay still. A view of "
               "each eye on the camera that sees the face (PLUGINS-SPEC 19.4): the eye steps run on each, the left "
               "eye's and the right eye's at the same time.");
    smooth_ = Param<bool>{d.settings().declare_bool(d.prefix() + "smoothing", true,
                                                    "Smooth where the eye regions are, so the eye images stay still. "
                                                    "Doesn't smooth the measures.")};
    landmarks_ = d.require<out::mediapipe::FaceLandmarks>("Where each eye's corners are.");
    (void)d.provide<out::EyesRegions>("Each eye's region, as four corners in the camera image.");
    (void)d.provide<out::ImageEye>("Each eye's image, cut out of the frame along its region (by the core).");
  }

  void reset() override { fresh_ = true; }

  void process(FrameSetContext& c) override {
    FrameSet& set = c.set;
    const SettingsSnapshot& settings = c.settings;
    SampleBlock& sample = c.sample;
    const auto lm = sample.get(landmarks_);
    const int needed = std::max({kLeftEyeInner, kLeftEyeOuter, kRightEyeInner, kRightEyeOuter}) + 1;
    const int cam = set.face_camera();
    if (!lm.good() || lm->points.count < needed || cam < 0 || !set.frame(cam)) {
      fresh_ = true;  // no face: no eye regions, and the eye steps say so
      return;
    }
    auto at = [&](int i) {
      const Point& p = lm->points.points[static_cast<std::size_t>(i)];
      return Point2{p.x, p.y};
    };
    const double t = set.time;  // the set's time: what the eye squares are smoothed over
    const bool smooth = settings.get(smooth_);
    // Without mirroring, the subject's right eye is on the left of the image.
    const std::array<RotatedSquare, 2> squares = {eyes_[0].update(at(kLeftEyeInner), at(kLeftEyeOuter), t, fresh_, smooth),
                                                  eyes_[1].update(at(kRightEyeOuter), at(kRightEyeInner), t, fresh_, smooth)};
    fresh_ = false;
    for (int v = 0; v < set.view_count; ++v) {
      auto& reg = set.views[static_cast<std::size_t>(v)];
      if (reg.both || reg.camera != cam) continue;
      const Quad q = corners_of(squares[static_cast<std::size_t>(index(reg.eye))]);
      reg.corners.set = true;
      for (int i = 0; i < 4; ++i) {
        reg.corners.xy[static_cast<std::size_t>(2 * i)] = q[static_cast<std::size_t>(i)].x;
        reg.corners.xy[static_cast<std::size_t>(2 * i + 1)] = q[static_cast<std::size_t>(i)].y;
      }
      reg.region = reg.corners.bounding_box();
    }
  }

 private:
  Param<bool> smooth_;
  In<out::mediapipe::FaceLandmarks> landmarks_;
  std::array<EyeSmoother, 2> eyes_;
  bool fresh_ = true;
};

/// The eye step (per eye): iris and eyelids in the eye's region. Needs a region given as corners
/// (by webcam.face.mediapipe); does nothing without one.
class IrisMediaPipeStage : public Stage {
 public:
  void declare(Declarations& d) override {
    d.describe("Iris and eyelids (MediaPipe)", "The iris, the eyelids and blinks, in each eye's image",
               "Finds the iris and the eyelids in each eye's region, and whether the eye is closed (a blink). In "
               "visible light the pupil is rarely visible, so the iris can stand in for it. Needs eye regions from a "
               "face stage.",
               "MediaPipe's iris landmark network, run with OpenCV DNN on the eye's region resampled to 64 x 64 "
               "(mirrored for the right eye, as the network was trained on left eyes). Iris radius from its four edge "
               "points; eyelid outline from the first 16 contour points; the lids at the iris center's column from "
               "the outline. The pupil's center too: the iris's, which visible light shows.");
    Settings& s = d.settings();
    const std::string& prefix = d.prefix();
    {
      ParamDesc blink;
      blink.path = prefix + "blink_ratio";
      blink.label = "Blink ratio";
      blink.type = ParamType::Double;
      blink.default_value = 0.15;
      blink.min = 0;
      blink.max = 1;
      blink.help = "Below this eye opening (as a fraction of the eye's width), the eye is taken as closed: a blink.";
      blink_ = Param<double>{s.declare(std::move(blink))};
    }
    eye_pixels_ = Param<int>{s.declare_int(prefix + "eye_image_size", 128, 32, 512, "px",
                                           "Size of the eye images shown. Only for display: the iris network always "
                                           "works on 64 x 64.")};
    (void)d.require<out::EyesRegions>("The eye's region as four corners, from Eye regions (MediaPipe).");
    face_ = d.can_use<out::mediapipe::FaceDetection>("Whether a face was found: without one, this stage's outputs say so.");
    center_ = d.provide<out::IrisCenter>("Iris center.");
    ellipse_ = d.provide<out::IrisEllipse>("A circle: the iris radius from its four edge points.");
    outline_ = d.provide<out::EyelidsOutline>("The eye opening's outline, width and height.");
    d.overlay({.kind = OverlayMark::Kind::Outline, .output = "oi/eyelids/outline", .field = "outline", .color = 0xFFFFFFAAu});
    d.overlay({.kind = OverlayMark::Kind::Ellipse, .output = "oi/iris/ellipse", .field = "ellipse", .color = 0x34D399FFu});
    d.overlay({.kind = OverlayMark::Kind::Cross, .output = "oi/iris/center", .field = "center", .color = 0x34D399FFu,
               .missing = "Iris not found"});
    opening_ = d.provide<out::EyelidsOpening>("The lids at the iris center's column.");
    // In visible light the pupil rarely shows: the iris's center is where the pupil is.
    pupil_center_ = d.provide<out::PupilCenter>("The pupil's center: the iris's, which visible light shows.");
  }

  void process(ViewContext& v) override {
    const EyeImage& image = v.image;
    if (!image.corners.set || !image.frame) {
      // No eye region this frame: say why, when a face stage looked and found no face.
      const auto face = v.sample.get(face_, 0);
      if (face && face.status() == Status::NoFace) write_status(v, Status::NoFace);
      return;
    }
    if (!engine_) engine_ = std::make_unique<IrisEngine>(models_or_throw());
    const Frame& f = *image.frame;
    const cv::Mat m(f.height(), f.width(), CV_8U, const_cast<std::uint8_t*>(f.data()), static_cast<std::size_t>(f.stride()));
    const double ox = f.info().roi.x, oy = f.info().roi.y;
    Quad q;
    for (int i = 0; i < 4; ++i) q[static_cast<std::size_t>(i)] = {image.corners.x(i) - ox, image.corners.y(i) - oy};
    IrisMeasure iris;
    EyelidsMeasure lids;
    engine_->find(m, q, image.eye == Eye::Right, v.settings.get(blink_), iris, lids);
    iris.cx += ox;
    iris.cy += oy;
    for (int i = 0; i < lids.count; ++i) {
      lids.outline[static_cast<std::size_t>(2 * i)] += static_cast<float>(ox);
      lids.outline[static_cast<std::size_t>(2 * i + 1)] += static_cast<float>(oy);
    }
    v.info.display_pixels = v.settings.get(eye_pixels_);

    v.set(center_, {.center = {iris.cx, iris.cy}}, iris.status);
    v.set(ellipse_, {.ellipse = {.center = {iris.cx, iris.cy}, .major = 2 * iris.radius, .minor = 2 * iris.radius, .angle = 0}},
          iris.status);
    auto& o = v.write(outline_, lids.status);
    o.outline.count = std::min(lids.count, static_cast<int>(o.outline.points.size()));
    for (int i = 0; i < o.outline.count; ++i) {
      o.outline.points[static_cast<std::size_t>(i)] = {lids.outline[static_cast<std::size_t>(2 * i)],
                                                       lids.outline[static_cast<std::size_t>(2 * i + 1)]};
    }
    o.width = lids.width;
    o.height = lids.opening;
    auto& lid = v.write(opening_, lids.status);
    lid.upper = lid_at(lids, iris.cx, true);
    lid.lower = lid_at(lids, iris.cx, false);
    lid.opening = lid.lower - lid.upper;
    v.set(pupil_center_, {.center = {iris.cx, iris.cy}}, iris.status);  // the iris's: visible light
  }

 private:
  /// Every output, with a status and no values.
  void write_status(ViewContext& v, Status status) {
    v.write(center_, status);
    v.write(ellipse_, status);
    v.write(outline_, status);
    v.write(opening_, status);
    v.write(pupil_center_, status);
  }

  /// The y of a lid at column x, from the outline (0 to 8 along the lower lid, then back along the
  /// upper lid); NaN if the column isn't within the eye.
  static double lid_at(const EyelidsMeasure& l, double x, bool upper) {
    if (l.count != kMaxEyelidPoints || std::isnan(x)) return kNaN;
    auto px = [&](int i) { return static_cast<double>(l.outline[static_cast<std::size_t>(2 * (i % l.count))]); };
    auto py = [&](int i) { return static_cast<double>(l.outline[static_cast<std::size_t>(2 * (i % l.count) + 1)]); };
    const int first = upper ? 8 : 0;
    for (int i = first; i < first + 8; ++i) {
      const double x0 = px(i), x1 = px(i + 1);
      if ((x - x0) * (x - x1) <= 0 && x0 != x1) return py(i) + (py(i + 1) - py(i)) * (x - x0) / (x1 - x0);
    }
    return kNaN;
  }

  std::unique_ptr<IrisEngine> engine_;
  Param<double> blink_;
  Param<int> eye_pixels_;
  In<out::mediapipe::FaceDetection> face_;
  Out<out::IrisCenter> center_;
  Out<out::IrisEllipse> ellipse_;
  Out<out::EyelidsOutline> outline_;
  Out<out::EyelidsOpening> opening_;
  Out<out::PupilCenter> pupil_center_;
};

}  // namespace

void register_face_stages() {
  FrameSetStageRegistry::instance().add({"face", "mediapipe",
                                         "The face, its landmarks and the head pose, from a camera that sees the face "
                                         "(MediaPipe's networks).",
                                         [] { return std::make_unique<FaceMediaPipeStage>(); }});
  FrameSetStageRegistry::instance().add({"eyes", "mediapipe",
                                         "Each eye's image on the camera that sees the face, from the face mesh's eye "
                                         "corners.",
                                         [] { return std::make_unique<EyeRegionsMediaPipeStage>(); }});
  StageRegistry::instance().add({"iris", "mediapipe",
                                 "Iris and eyelids in each eye's image from Eye regions (MediaPipe's iris "
                                 "network). The iris can stand in for the pupil.",
                                 [] { return std::make_unique<IrisMediaPipeStage>(); }});
}

}  // namespace oi
