// gaze.iris: rough eye angles from the iris alone, for videos with no targets: its width in the
// image gives the scale at the eye (the subject's iris width, 11.7 mm by default), and a reference
// gives straight ahead, either a moment of looking at the center (one target) or the median over a
// whole file. The eye turns the iris on a sphere of the population's radius (10.4 mm), seen by the
// camera as the rig places it (the core's eye model, PLUGINS-SPEC 8.5, with no kappa: straight
// ahead is the reference by definition). Angles are relative to that reference. With a face stage,
// the eye's corners on the face mesh are the head's place: each iris position is first carried into
// where the corners were at the reference (their midpoint, angle and spacing), so the angles are the
// eye's in the head; without one, they're in the camera's frame and a head that moves moves them.
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "openiris/calibration.hpp"
#include "openiris/eye_model.hpp"
#include "openiris/outputs.hpp"
#include "sam.hpp"
#include "sam/outputs.hpp"
#include "sam_plugin.hpp"

namespace oi {

using sam::EyeCorners;
using sam::to_reference;

namespace {

constexpr const char* kModel = "sam/model/gaze_iris";

// Each eye's corners in the face mesh's numbering (oi/face/landmarks, MediaPipe's), the one on the
// image's left first: the left eye's inner (362) and outer (263), the right eye's outer (33) and
// inner (133), as eyes.mediapipe cuts the eyes' regions.
constexpr int kCorners[kEyeCount][2] = {{362, 263}, {33, 133}};

bool corners_of(const Output<out::FaceLandmarks>& lm, int eye, EyeCorners& c) {
  if (!lm.good()) return false;
  const int a = kCorners[eye][0], b = kCorners[eye][1];
  if (lm->points.count <= std::max(a, b)) return false;
  const auto& pa = lm->points.points[static_cast<std::size_t>(a)];
  const auto& pb = lm->points.points[static_cast<std::size_t>(b)];
  if (!std::isfinite(pa.x) || !std::isfinite(pb.x)) return false;
  c = {(pa.x + pb.x) / 2, (pa.y + pb.y) / 2, std::atan2(pb.y - pa.y, pb.x - pa.x),
       std::hypot(pb.x - pa.x, pb.y - pa.y)};
  return c.length > 1.0;
}

double median(std::vector<double> v) {
  if (v.empty()) return kNaN;
  const auto mid = v.begin() + static_cast<std::ptrdiff_t>(v.size() / 2);
  std::nth_element(v.begin(), mid, v.end());
  return *mid;
}

}  // namespace

class IrisCalibration : public CalibrationPlugin {
 public:
  [[nodiscard]] std::string name() const override { return "gaze.iris"; }

  void declare(Declarations& d) override {
    d.describe("Eye angles from the iris (rough)",
               "Where each eye points, roughly, from where its iris is: the iris's width in the image gives the "
               "scale (the subject's iris width, 11.7 mm unless set), and a reference gives straight ahead: a moment "
               "of looking at the center, or the middle of where the eye was over a whole video. For videos with no "
               "targets (clinical, phones). With a face stage, the eye's corners keep the head's movement out (the "
               "eye in the head); without one, a head that moves moves these angles too. Set the rig for the camera "
               "that filmed (no mirror, how far it was).",
               "Per eye: mm per pixel = the iris width setting (view.iris_mm) over the median iris diameter "
               "(oi/iris/size, else oi/iris/ellipse's major axis) of the samples; straight ahead = the median iris "
               "center (oi/iris/center) of the samples. The core's eye model (PLUGINS-SPEC 8.5): the center on a "
               "sphere of 10.4 mm (the entrance pupil's distance from the center of rotation; the iris plane is about "
               "as far), seen orthographically from the rig's camera direction, kappa zero, placed so the reference "
               "is (0, 0). Straight ahead: one target (the frames collected; on a file, the next frame), or the "
               "whole file (every frame; openiris2-process --reference). With head = eye corners and the face "
               "mesh (oi/face/landmarks), each iris position (and diameter) is first carried into the corners' "
               "median place, angle and spacing over the samples: the head's shift, roll and distance taken out. "
               "Gaze basis: average.");
    iris_mm_ = IrisWidth::declare(d.settings());
    head_ = Param<std::string>{d.settings().declare_choice(
        d.prefix() + "head", "eye corners", {"eye corners", "camera"},
        "What the angles are relative to: the head, from the eye's corners on the face (when a face stage finds "
        "them), or the camera.")};
    center_ = d.require<out::IrisCenter>("Per eye: where the iris is.");
    size_ = d.can_use<out::IrisSize>("The iris's width in the image: the scale at the eye.");
    ellipse_ = d.can_use<out::IrisEllipse>("Its major axis, when no step gives the iris's width.");
    landmarks_ = d.can_use<out::FaceLandmarks>("The eye's corners: where the head is (head = eye corners).");
    d.reads_model("oi/model/camera", "The rig: the camera's direction, and whether it sees the eye through a mirror.");
    d.reads_model(kModel, "The reference and the scale.");
    angles_ = d.provide<out::GazeAngles>("Fick angles, deg, relative to the reference.");
    both_.declare(d, false);
    d.procedure({"straight_ahead",
                 "Straight ahead, now",
                 "The subject looks straight ahead (at the center target); on a video, the next frame.",
                 {{"oi/iris/center", "Looking straight ahead."}, {"oi/iris/size", "The scale.", false}},
                 {{kModel, "Straight ahead and the scale, per eye."}}});
    d.procedure({"whole_file",
                 "Straight ahead, the middle of the file",
                 "Every frame of the video: straight ahead is the median iris position, the scale the median iris "
                 "width.",
                 {{"oi/iris/center", "Every frame."}, {"oi/iris/size", "The scale.", false}},
                 {{kModel, "Straight ahead and the scale, per eye."}}});
  }

  [[nodiscard]] std::vector<ProcedureInfo> procedures(const SettingsSnapshot&) const override {
    ProcedureInfo now;
    now.id = "straight_ahead";
    now.name = "Straight ahead, now";
    now.description = "Look straight ahead, at the center target.";
    now.targets = {{0.0, 0.0}};
    ProcedureInfo file;
    file.id = "whole_file";
    file.name = "Straight ahead, the middle of the file";
    file.description = "Every frame of the video: its median iris position is straight ahead.";
    file.reference = out::IrisCenter::kId;  // no targets: every frame of the file (PLUGINS-SPEC 8)
    return {now, file};
  }

  FitResult fit(const std::string& procedure, const std::vector<TaggedSample>& samples, const ModelStore&,
                const SettingsSnapshot& s) override {
    FitResult result;
    Model m;
    m.id = kModel;
    m.source = "fitted";
    m.by = std::string("gaze.iris: ") + (procedure == "whole_file" ? "the whole file" : "straight ahead");
    std::string message;
    const bool use_corners = s.get(head_) == "eye corners";
    for (int e = 0; e < kEyeCount; ++e) {
      // The head's place: the corners' median midpoint, angle and spacing, if most frames give them.
      std::vector<double> cx, cy, ca, cl;
      int with_iris = 0;
      for (const auto& t : samples) {
        const int view = t.sample->layout().view_of(static_cast<Eye>(e));
        if (view < 0 || !t.sample->get(center_, view).good()) continue;
        ++with_iris;
        EyeCorners k;
        if (use_corners && corners_of(t.sample->get(landmarks_), e, k)) {
          cx.push_back(k.x);
          cy.push_back(k.y);
          ca.push_back(k.angle);
          cl.push_back(k.length);
        }
      }
      const bool head = use_corners && !cx.empty() && 2 * static_cast<int>(cx.size()) >= with_iris;
      const EyeCorners ref = head ? EyeCorners{median(cx), median(cy), median(ca), median(cl)} : EyeCorners{};
      std::vector<double> xs, ys, diameters;
      for (const auto& t : samples) {
        const int view = t.sample->layout().view_of(static_cast<Eye>(e));
        if (view < 0) continue;
        const auto c = t.sample->get(center_, view);
        if (!c.good()) continue;
        double x = c->center.x, y = c->center.y, scale = 1.0;
        if (head) {
          EyeCorners k;
          if (!corners_of(t.sample->get(landmarks_), e, k)) continue;
          to_reference(k, ref, x, y);
          scale = ref.length / k.length;
        }
        xs.push_back(x);
        ys.push_back(y);
        const auto sz = t.sample->get(size_, view);
        if (sz.good() && sz->diameter > 0) {
          diameters.push_back(scale * sz->diameter);
        } else {
          const auto el = t.sample->get(ellipse_, view);
          if (el.good() && el->ellipse.major > 0) diameters.push_back(scale * el->ellipse.major);
        }
      }
      const char* eye = e == 0 ? "left" : "right";
      if (xs.size() < 3 || diameters.size() < 3) {
        if (!xs.empty() || !diameters.empty())
          message += std::string(message.empty() ? "" : "; ") + eye + ": too few frames with the iris";
        continue;
      }
      EyeView view;
      if (!eye_view_of(samples, s, e, view)) continue;
      const double diameter = median(diameters);
      const double mm_per_px = s.get(iris_mm_.mm[e]) / diameter;
      const double x0 = median(xs), y0 = median(ys);
      std::vector<double> dev;
      for (std::size_t i = 0; i < xs.size(); ++i) dev.push_back(std::hypot(xs[i] - x0, ys[i] - y0));
      m.values[eye] = {{"x", x0},
                       {"y", y0},
                       {"mm_per_px", mm_per_px},
                       {"iris_px", diameter},
                       {"radius_mm", EyePopulation::pupil_distance_mm},
                       {"camera",
                        {{"azimuth", view.camera_place.azimuth},
                         {"elevation", view.camera_place.elevation},
                         {"roll", view.camera_place.roll},
                         {"direct_view", view.camera_place.direct_view}}}};
      if (head) m.values[eye]["corners"] = {{"x", ref.x}, {"y", ref.y}, {"angle", ref.angle}, {"length", ref.length}};
      m.quality[eye] = {{"frames", xs.size()}, {"spread_px", median(dev)}};
      char buf[200];
      std::snprintf(buf, sizeof buf, "%s: iris %.1f px (%.3f mm/px), %zu frames, %s", eye, diameter, mm_per_px,
                    xs.size(), head ? "in the head (eye corners)" : "in the camera");
      message += std::string(message.empty() ? "" : "; ") + buf;
    }
    if (m.values.is_null() || m.values.empty()) {
      result.message = message.empty() ? "no frames with the iris" : message;
      return result;
    }
    result.ok = true;
    result.message = message;
    result.models.push_back(std::move(m));
    return result;
  }

  void apply(SampleBlock& s, const ModelStore& models, const SettingsSnapshot&) override {
    const auto model = models.get(kModel);
    if (model.get() != decoded_.get()) decode(model);
    std::array<BothEyesGaze::EyeGaze, kEyeCount> both{};
    for (int e = 0; e < kEyeCount; ++e) {
      const EyeFit& g = eyes_[static_cast<std::size_t>(e)];
      if (!g.valid) continue;
      auto& b = both[static_cast<std::size_t>(e)];
      const int view = s.layout().view_of(static_cast<Eye>(e));
      if (view < 0) {
        b.status = Status::NotMeasured;
        s.write(angles_, e, b.status);
        continue;
      }
      const auto c = s.get(center_, view);
      if (!c.good()) {
        b.status = c ? c.status() : Status::NotMeasured;
        s.write(angles_, e, b.status);
        continue;
      }
      double x = c->center.x, y = c->center.y;
      if (g.head) {
        // The head's movement out: where the iris would be with the corners where they were.
        EyeCorners k;
        if (!corners_of(s.get(landmarks_), e, k)) {
          smooth_[static_cast<std::size_t>(e)].valid = false;
          b.status = Status::NotMeasured;
          s.write(angles_, e, b.status);
          continue;
        }
        to_reference(smoothed(e, k), g.corners, x, y);
      }
      double h = 0, v = 0;
      if (!eye_unproject(g.geometry, x, y, h, v)) {
        b.status = Status::Failed;
        s.write(angles_, e, b.status);
        continue;
      }
      s.set(angles_, e, {.h = h, .v = v, .basis = gaze_basis::kAverage}, Status::Good);
      b = {.status = Status::Good, .h = h, .v = v, .basis = gaze_basis::kAverage};
    }
    both_.write(s, both);
  }

 private:
  struct EyeFit {
    bool valid = false;
    EyeGeometry geometry;
    bool head = false;  ///< Relative to the eye's corners, where they were at the reference.
    EyeCorners corners;
  };

  /// The corners smoothed over the last frames: the face mesh's points jitter by a few pixels
  /// (about a degree each at a phone's distance), and the head moves slowly next to the eyes. An
  /// exponential average (a quarter new each frame: about 4 frames' time constant), started again
  /// after a frame without them or a jump of a fifth of their spacing (a cut).
  struct Smoothed {
    bool valid = false;
    EyeCorners k;
  };
  EyeCorners smoothed(int e, const EyeCorners& now) {
    Smoothed& sm = smooth_[static_cast<std::size_t>(e)];
    if (!sm.valid || std::hypot(now.x - sm.k.x, now.y - sm.k.y) > 0.2 * sm.k.length ||
        std::abs(now.length - sm.k.length) > 0.2 * sm.k.length) {
      sm = {true, now};
      return now;
    }
    constexpr double a = 0.25;
    sm.k.x += a * (now.x - sm.k.x);
    sm.k.y += a * (now.y - sm.k.y);
    sm.k.angle += a * (now.angle - sm.k.angle);
    sm.k.length += a * (now.length - sm.k.length);
    return sm.k;
  }

  void decode(const std::shared_ptr<const Model>& model) {
    decoded_ = model;
    for (int e = 0; e < kEyeCount; ++e) {
      EyeFit& g = eyes_[static_cast<std::size_t>(e)];
      g = EyeFit{};
      if (!model) continue;
      const auto& v = model->values;
      const char* eye = e == 0 ? "left" : "right";
      if (!v.contains(eye)) continue;
      const auto& j = v[eye];
      EyeGeometry geo;
      const auto& cam = j.value("camera", nlohmann::json::object());
      geo.camera.azimuth = cam.value("azimuth", 0.0);
      geo.camera.elevation = cam.value("elevation", 0.0);
      geo.camera.roll = cam.value("roll", 0.0);
      geo.camera.direct_view = cam.value("direct_view", false);
      const double mm_per_px = j.value("mm_per_px", 0.0);
      if (!(mm_per_px > 0)) continue;
      geo.gain = j.value("radius_mm", EyePopulation::pupil_distance_mm) / mm_per_px;
      geo.kappa_h = geo.kappa_v = 0.0;
      // Placed so the reference is straight ahead: where (0, 0) lands with the center at zero.
      double px = 0, py = 0;
      geo.center_x = geo.center_y = 0.0;
      if (!eye_project(geo, 0.0, 0.0, px, py)) continue;
      geo.center_x = j.value("x", 0.0) - px;
      geo.center_y = j.value("y", 0.0) - py;
      g.geometry = geo;
      if (j.contains("corners")) {
        const auto& k = j["corners"];
        g.corners = {k.value("x", 0.0), k.value("y", 0.0), k.value("angle", 0.0), k.value("length", 0.0)};
        g.head = g.corners.length > 0;
      }
      g.valid = true;
    }
  }

  IrisWidth iris_mm_;
  Param<std::string> head_;
  In<out::FaceLandmarks> landmarks_;
  In<out::IrisCenter> center_;
  In<out::IrisSize> size_;
  In<out::IrisEllipse> ellipse_;
  Out<out::GazeAngles> angles_;
  BothEyesGaze both_;
  std::shared_ptr<const Model> decoded_;
  std::array<EyeFit, kEyeCount> eyes_{};
  std::array<Smoothed, kEyeCount> smooth_{};
};

void register_iris_calibration() {
  CalibrationRegistry::instance().add({"gaze.iris",
                                       "Rough eye angles from the iris: its width for the scale, a reference for "
                                       "straight ahead (videos with no targets).",
                                       [] { return std::make_unique<IrisCalibration>(); }});
}

}  // namespace oi
