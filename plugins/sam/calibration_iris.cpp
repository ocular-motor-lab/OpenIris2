// gaze.iris: rough eye angles from the iris alone, for videos with no targets: its width in the
// image gives the scale at the eye (the subject's iris width, set in Calibrate), and a reference
// gives straight ahead, either a moment of looking at the center (one target) or the median over a
// whole file. The eye turns the iris on a sphere of the population's radius (10.4 mm), seen by the
// camera as the rig places it (the core's eye model, PLUGINS-SPEC 8.5, with no kappa: straight
// ahead is the reference by definition). Angles are relative to that reference. The head's place in
// the image, when a step gives it: the skin around the eye (head.skin, for close-ups), else the eye's
// corners on a face mesh. Each iris position is first carried into where the head was at the
// reference (a point on it, its roll and its size), so the angles are the eye's in the head; with
// neither, they're in the camera's frame and a head that moves moves them.
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "openiris/calibration.hpp"
#include "openiris/eye_model.hpp"
#include "openiris/outputs.hpp"
#include "openiris/stats.hpp"
#include "sam.hpp"
#include "sam/outputs.hpp"  // the plugin's own outputs (PLUGINS-SPEC 18.10)
#include "sam_plugin.hpp"

namespace oi {

using sam::HeadPlace;
using sam::to_reference;

namespace {


// Each eye's corners in the face mesh's numbering (face/landmarks, MediaPipe's), the one on the
// image's left first: the left eye's inner (362) and outer (263), the right eye's outer (33) and
// inner (133), as eyes.mediapipe cuts the eyes' regions.
constexpr int kCorners[kEyeCount][2] = {{362, 263}, {33, 133}};

/// Where the head is next to the eye from the face mesh: the eye's corners' midpoint, the angle of
/// the line through them, and how far apart they are.
bool corners_of(const Output<out::face::Landmarks>& lm, int eye, HeadPlace& c) {
  if (!lm.good()) return false;
  const int a = kCorners[eye][0], b = kCorners[eye][1];
  if (lm->points.count <= std::max(a, b)) return false;
  const auto& pa = lm->points.points[static_cast<std::size_t>(a)];
  const auto& pb = lm->points.points[static_cast<std::size_t>(b)];
  if (!std::isfinite(pa.x) || !std::isfinite(pb.x)) return false;
  c = {(pa.x + pb.x) / 2, (pa.y + pb.y) / 2, std::atan2(pb.y - pa.y, pb.x - pa.x),
       std::hypot(pb.x - pa.x, pb.y - pa.y)};
  return c.size > 1.0;
}

/// Where the head is next to the eye from the skin around it: where it moved since head.skin's
/// first frame, its roll and its scale.
bool skin_of(const Output<out::sam::Skin>& sk, HeadPlace& c) {
  if (!sk.good() || !std::isfinite(sk->center.x) || !(sk->scale > 0)) return false;
  c = {sk->center.x, sk->center.y, sk->roll * kRadPerDeg, sk->scale};
  return true;
}

/// What gives the head's place: names kept in the model.
enum class HeadFrom { None, Skin, Corners };
const char* head_name(HeadFrom f) { return f == HeadFrom::Skin ? "skin" : "eye corners"; }

}  // namespace

class IrisCalibration : public Calibration {
 public:
  [[nodiscard]] std::string name() const override { return "gaze.iris"; }

  void declare(Declarations& d) override {
    d.describe("Eye angles from the iris (rough)", "Rough eye angles from where the iris is",
               "Where each eye points, roughly, from where its iris is: the iris's width in the image gives the "
               "scale (the subject's iris width, set in Calibrate: 11.7 mm unless measured), and a reference gives straight ahead: a moment "
               "of looking at the center, or the middle of where the eye was over a whole video. For videos with no "
               "targets (clinical, phones). The head's movement is kept out (the eye in the head) when a step says "
               "where the head is: the skin around the eye (head.skin, for close-ups of the eyes) or the eye's "
               "corners on the face (a face stage); with neither, a head or a camera that moves moves these angles "
               "too. Set the rig for the camera that filmed (no mirror, how far it was).",
               "Per eye: mm per pixel = the iris's width (the typical width, or the width the models in effect were "
               "made with, PLUGINS-SPEC 8.13; recorded in the model as iris_mm) over the median iris diameter "
               "(oi/iris/size, else oi/iris/ellipse's major axis) of the samples; straight ahead = the median iris "
               "center (oi/iris/center) of the samples. The core's eye model (PLUGINS-SPEC 8.5): the center on a "
               "sphere of 10.4 mm (the entrance pupil's distance from the center of rotation; the iris plane is about "
               "as far), seen orthographically from the rig's camera direction, kappa zero, placed so the reference "
               "is (0, 0). Straight ahead: one target (the frames collected; on a file, the next frame), or the "
               "whole file (every frame; openiris2-process --reference). With head = head, the head's place in the "
               "image: the skin around the eye (sam/skin: where it moved, its roll and scale) if at least half the "
               "samples with the iris have it, else the eye's corners on the face mesh (face/landmarks: their "
               "midpoint, angle and spacing) if as many do; each iris position (and diameter) is first carried into "
               "the head's median place, roll and size over the samples: the head's shift, roll and distance taken "
               "out (not its yaw or pitch). Frame by frame the corners are smoothed (an exponential average, a "
               "quarter new each frame), the skin not. Basis (in the calibration record): average.");
    head_ = Param<std::string>{d.settings().declare_choice(
        d.prefix() + "head", "head", {"head", "camera"},
        "What the angles are relative to: the head, from the skin around the eye or the eye's corners on the face "
        "(when a step gives them), or the camera.")};
    center_ = d.require<out::IrisCenter>("Per eye: where the iris is.");
    size_ = d.can_use<out::IrisSize>("The iris's width in the image: the scale at the eye.");
    ellipse_ = d.can_use<out::IrisEllipse>("Its major axis, when no step gives the iris's width.");
    skin_ = d.can_use<out::sam::Skin>("Per eye: the skin around it, where the head is with no face (head = head).");
    landmarks_ = d.can_use<out::face::Landmarks>("The eye's corners: where the head is, if no step gives the skin.");
    d.reads_rig("Each eye's camera: its direction, and whether it sees the eye through a mirror.", true);
    model_ = d.provide<out::sam::ModelGazeIris>("The reference and the scale.");
    angles_ = d.provide<out::EyeAngles>("Fick angles of the eye, deg, relative to the reference.");
    gaze_ = d.provide<out::Gaze>("The same in the world: no head is given, the head where it is expected.");
    both_.declare(d, false);
    d.procedure({"straight_ahead",
                 "Straight ahead, now",
                 "The subject looks straight ahead (at the center target); on a video, the next frame.",
                 {{"oi/iris/center", "Looking straight ahead."}, {"oi/iris/size", "The scale.", false}},
                 {{out::sam::ModelGazeIris::kId, "Straight ahead and the scale, per eye."}}});
    d.procedure({"whole_file",
                 "Straight ahead, the middle of the file",
                 "Every frame of the video: straight ahead is the median iris position, the scale the median iris "
                 "width.",
                 {{"oi/iris/center", "Every frame."}, {"oi/iris/size", "The scale.", false}},
                 {{out::sam::ModelGazeIris::kId, "Straight ahead and the scale, per eye."}}});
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

  FitResult fit(const std::string& procedure, const std::vector<TaggedSample>& samples, const Models& models,
                const SettingsSnapshot& s) override {
    FitResult result;
    Model m;
    m.id = model_.id();
    m.source = "fitted";
    m.by = std::string("gaze.iris: ") + (procedure == "whole_file" ? "the whole file" : "straight ahead");
    std::string message;
    const bool use_head = s.get(head_) == "head";
    const auto rig = s.rig_ptr();
    for (int e = 0; e < kEyeCount; ++e) {
      // The head's place: the skin's, else the corners', median place, roll and size, if at least half
      // the frames with the iris give them.
      HeadFrom from = HeadFrom::None;
      HeadPlace ref;
      for (const HeadFrom f : {HeadFrom::Skin, HeadFrom::Corners}) {
        if (!use_head) break;
        std::vector<double> kx, ky, ka, ks;
        int with_iris = 0;
        for (const auto& t : samples) {
          const int view = t.sample->layout().view_of(static_cast<Eye>(e));
          if (view < 0 || !t.sample->get(center_, view).good()) continue;
          ++with_iris;
          HeadPlace k;
          if (place_of(*t.sample, view, e, f, k)) {
            kx.push_back(k.x);
            ky.push_back(k.y);
            ka.push_back(k.angle);
            ks.push_back(k.size);
          }
        }
        if (!kx.empty() && 2 * static_cast<int>(kx.size()) >= with_iris) {
          from = f;
          ref = {median(kx), median(ky), median(ka), median(ks)};
          break;
        }
      }
      const bool head = from != HeadFrom::None;
      std::vector<double> xs, ys, diameters;
      for (const auto& t : samples) {
        const int view = t.sample->layout().view_of(static_cast<Eye>(e));
        if (view < 0) continue;
        const auto c = t.sample->get(center_, view);
        if (!c.good()) continue;
        double x = c->center.x, y = c->center.y, scale = 1.0;
        if (head) {
          HeadPlace k;
          if (!place_of(*t.sample, view, e, from, k)) continue;
          to_reference(k, ref, x, y);
          scale = ref.size / k.size;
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
      const char* eye = eye_key(e);
      if (xs.size() < 3 || diameters.size() < 3) {
        if (!xs.empty() || !diameters.empty())
          message += std::string(message.empty() ? "" : "; ") + eye + ": too few frames with the iris";
        continue;
      }
      EyeView view;
      if (!eye_view_of(samples, *rig, e, view)) continue;
      const double diameter = median(diameters);
      const double iris_mm = iris_width(models, e);  // the models' in effect, else the typical width (PLUGINS-SPEC 8.13)
      const double mm_per_px = iris_mm / diameter;
      const double x0 = median(xs), y0 = median(ys);
      std::vector<double> dev;
      for (std::size_t i = 0; i < xs.size(); ++i) dev.push_back(std::hypot(xs[i] - x0, ys[i] - y0));
      m.values[eye] = {{"basis", gaze_basis::kAverage},  // an average eye, placed by straight ahead
                       {"x", x0},
                       {"y", y0},
                       {"mm_per_px", mm_per_px},
                       {"iris_mm", iris_mm},
                       {"iris_px", diameter},
                       {"radius_mm", EyeShape{}.pupil_distance_mm},  // the default eye's: the pupil's sphere
                       {"camera",
                        {{"azimuth", view.camera_place.azimuth},
                         {"elevation", view.camera_place.elevation},
                         {"roll", view.camera_place.roll},
                         {"direct_view", view.camera_place.direct_view}}}};
      if (head)
        m.values[eye]["head"] = {
            {"from", head_name(from)}, {"x", ref.x}, {"y", ref.y}, {"angle", ref.angle}, {"size", ref.size}};
      m.quality[eye] = {{"frames", xs.size()}, {"spread_px", median(dev)}};
      char buf[200];
      std::snprintf(buf, sizeof buf, "%s: iris %.1f px (%.3f mm/px), %zu frames, %s", eye, diameter, mm_per_px,
                    xs.size(),
                    !head                    ? "in the camera"
                    : from == HeadFrom::Skin ? "in the head (skin)"
                                             : "in the head (eye corners)");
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

  void apply(SampleBlock& s, const Models& models, const SettingsSnapshot&) override {
    const auto model = models.get(model_);
    if (model.get() != decoded_.get()) decode(model);
    std::array<BothEyesGaze::EyeGaze, kEyeCount> both{};
    for (int e = 0; e < kEyeCount; ++e) {
      const EyeFit& g = eyes_[static_cast<std::size_t>(e)];
      if (!g.valid) continue;
      auto& b = both[static_cast<std::size_t>(e)];
      const int view = s.layout().view_of(static_cast<Eye>(e));
      b.calibrated = view >= 0;
      if (view < 0) {
        b.status = Status::NotMeasured;
        s.write(angles_, e, b.status);
        s.write(gaze_, e, b.status);
        continue;
      }
      const auto c = s.get(center_, view);
      if (!c.good()) {
        b.status = c ? c.status() : Status::NotMeasured;
        s.write(angles_, e, b.status);
        s.write(gaze_, e, b.status);
        continue;
      }
      double x = c->center.x, y = c->center.y;
      if (g.from != HeadFrom::None) {
        // The head's movement out: where the iris would be with the head where it was.
        HeadPlace k;
        if (!place_of(s, view, e, g.from, k)) {
          smooth_[static_cast<std::size_t>(e)].valid = false;
          b.status = Status::NotMeasured;
          s.write(angles_, e, b.status);
          s.write(gaze_, e, b.status);
          continue;
        }
        to_reference(g.from == HeadFrom::Corners ? smoothed(e, k) : k, g.head, x, y);
      }
      double h = 0, v = 0;
      if (!eye_unproject(g.geometry, x, y, h, v)) {
        b.status = Status::Failed;
        s.write(angles_, e, b.status);
        s.write(gaze_, e, b.status);
        continue;
      }
      s.set(angles_, e, {.h = h, .v = v}, Status::Good, 1.0);
      write_gaze(s, gaze_, e, {}, fick_direction(h, v));
      b = {.status = Status::Good, .h = h, .v = v, .calibrated = true};
    }
    both_.write(s, both);
  }

 private:
  struct EyeFit {
    bool valid = false;
    EyeGeometry geometry;
    HeadFrom from = HeadFrom::None;  ///< Relative to the head (from what), where it was at the reference.
    HeadPlace head;
  };

  /// Where the head is next to eye `e` (its view `view`) on a sample, from what the model says.
  bool place_of(const SampleBlock& s, int view, int e, HeadFrom from, HeadPlace& k) const {
    if (from == HeadFrom::Skin) return skin_of(s.get(skin_, view), k);
    if (from == HeadFrom::Corners) return corners_of(s.get(landmarks_), e, k);
    return false;
  }

  /// The corners smoothed over the last frames: the face mesh's points jitter by a few pixels
  /// (about a degree each at a phone's distance), and the head moves slowly next to the eyes. An
  /// exponential average (a quarter new each frame: about 4 frames' time constant), started again
  /// after a frame without them or a jump of a fifth of their spacing (a cut).
  struct Smoothed {
    bool valid = false;
    HeadPlace k;
  };
  HeadPlace smoothed(int e, const HeadPlace& now) {
    Smoothed& sm = smooth_[static_cast<std::size_t>(e)];
    if (!sm.valid || std::hypot(now.x - sm.k.x, now.y - sm.k.y) > 0.2 * sm.k.size ||
        std::abs(now.size - sm.k.size) > 0.2 * sm.k.size) {
      sm = {true, now};
      return now;
    }
    constexpr double a = 0.25;
    sm.k.x += a * (now.x - sm.k.x);
    sm.k.y += a * (now.y - sm.k.y);
    sm.k.angle += a * (now.angle - sm.k.angle);
    sm.k.size += a * (now.size - sm.k.size);
    return sm.k;
  }

  void decode(const std::shared_ptr<const Model>& model) {
    decoded_ = model;
    for (int e = 0; e < kEyeCount; ++e) {
      EyeFit& g = eyes_[static_cast<std::size_t>(e)];
      g = EyeFit{};
      if (!model) continue;
      const auto& v = model->values;
      const char* eye = eye_key(e);
      if (!v.contains(eye)) continue;
      const auto& j = v[eye];
      EyeGeometry geo;
      const auto& cam = j.value("camera", nlohmann::json::object());
      geo.camera.azimuth = cam.value("azimuth", 0.0);
      geo.camera.elevation = cam.value("elevation", 0.0);
      geo.camera.roll = cam.value("roll", 0.0);
      geo.camera.direct_view = cam.value("direct_view", false);
      const double mm_per_px = j.value("mm_per_px", 0.0), radius_mm = j.value("radius_mm", 0.0);
      if (!(mm_per_px > 0) || !(radius_mm > 0)) continue;
      geo.gain = radius_mm / mm_per_px;
      geo.kappa_h = geo.kappa_v = 0.0;
      // Placed so the reference is straight ahead: where (0, 0) lands with the center at zero.
      double px = 0, py = 0;
      geo.center_x = geo.center_y = 0.0;
      if (!eye_project(geo, 0.0, 0.0, px, py)) continue;
      geo.center_x = j.value("x", 0.0) - px;
      geo.center_y = j.value("y", 0.0) - py;
      g.geometry = geo;
      if (j.contains("head")) {
        const auto& k = j["head"];
        const std::string from = k.value("from", std::string());
        g.head = {k.value("x", 0.0), k.value("y", 0.0), k.value("angle", 0.0), k.value("size", 0.0)};
        if (g.head.size > 0) {
          if (from == head_name(HeadFrom::Skin)) g.from = HeadFrom::Skin;
          if (from == head_name(HeadFrom::Corners)) g.from = HeadFrom::Corners;
        }
      }
      g.valid = true;
    }
  }

  Param<std::string> head_;
  In<out::sam::Skin> skin_;
  In<out::face::Landmarks> landmarks_;
  In<out::IrisCenter> center_;
  In<out::IrisSize> size_;
  ModelOut model_;
  In<out::IrisEllipse> ellipse_;
  Out<out::EyeAngles> angles_;
  Out<out::Gaze> gaze_;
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
