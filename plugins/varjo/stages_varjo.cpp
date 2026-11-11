// The Varjo headset's whole-frame steps (VARJO-SPEC 3): head.varjo gives the head's pose that came
// with each frame, eyes.varjo Varjo's own gaze and pupil nearest the frame. Both read the frame
// record the source "varjo" writes; with another source they give "not measured".
#include <cmath>

#include "openiris/pipeline.hpp"
#include "varjo.hpp"
#include "varjo/outputs.hpp"  // the plugin's own outputs (PLUGINS-SPEC 18.10)

namespace oi::varjo {

namespace {

/// The first camera's frame: the set's number and moment (both of the headset's are the same).
const FrameInfo* first_frame(const FrameSet& set) {
  if (set.camera_count <= 0 || !set.frames[0]) return nullptr;
  return &set.frames[0]->info();
}

class HeadVarjoStage : public FrameSetStage {
 public:
  [[nodiscard]] std::string name() const override { return "head.varjo"; }

  void declare(Declarations& d) override {
    d.describe("Head (Varjo headset)",
               "The head's orientation and position, from the Varjo headset's own tracking, for every frame of its "
               "eye cameras: the head at the moment each frame was taken. The angles are in the headset's tracking "
               "space, where straight ahead is wherever Varjo's origin faces: set the head reference (Calibrate) to "
               "read them from a rest posture.",
               "Reads the pose the source varjo stored with each frame (varjo_StreamFrame::hmdPose), found by the frame's "
               "number and checked against its timestamp: no interpolation. Varjo's axes (x right, y up, -z forward, "
               "m) become SPEC 9.2's (x forward, y left, z up, mm). Not measured without the source varjo running "
               "(VARJO-SPEC 3).");
    d.uses("samples", "Every frame: the head's pose the source varjo gave with it (the headset's tracking).");
    orientation_ = d.provide<out::HeadOrientation>("The headset's orientation in Varjo's tracking space.");
    position_ = d.provide<out::HeadPosition>("The headset's position in Varjo's tracking space, mm.");
  }

  void process(FrameSet& set, const SettingsSnapshot&, SampleBlock& sample) override {
    const FrameInfo* f = first_frame(set);
    HeadPose p;
    if (f == nullptr || !frame_record().pose(f->frame_number, f->hw_timestamp, p)) {
      sample.write(orientation_, 0, Status::NotMeasured);
      sample.write(position_, 0, Status::NotMeasured);
      return;
    }
    auto& o = sample.write(orientation_, 0, Status::Good);
    o.quaternion = p.orientation;
    o.euler = p.euler;
    sample.write(position_, 0, Status::Good).position = p.position;
  }

 private:
  Out<out::HeadOrientation> orientation_;
  Out<out::HeadPosition> position_;
};

class EyesVarjoStage : public FrameSetStage {
 public:
  [[nodiscard]] std::string name() const override { return "eyes.varjo"; }

  void declare(Declarations& d) override {
    d.describe("Varjo's eye tracking",
               "The headset's own gaze and pupil size for each eye, beside OpenIris's: Varjo's estimate, recorded to "
               "compare. Needs Varjo's own calibration (in Varjo Base) to be right.",
               "Reads the gaze samples the source varjo collects from Varjo's gaze API (unfiltered, at its highest "
               "rate), and takes the one nearest the frame's timestamp, within half a frame period; none, and the "
               "outputs are not measured. Gaze rays become head-frame directions (SPEC 9.2) and Fick angles "
               "(VARJO-SPEC 3, 9).");
    d.uses("samples", "Every frame: Varjo's gaze sample nearest it, collected by the source varjo.");
    gaze_ = d.provide<out::varjo::Gaze>("Each eye's line of sight, as Varjo measures it.");
    pupil_ = d.provide<out::varjo::Pupil>("Each eye's pupil diameter (mm) and openness, as Varjo measures them.");
  }

  void reset() override {
    last_number_ = 0;
    last_time_ = kNaN;
    period_ = kNaN;
  }

  void process(FrameSet& set, const SettingsSnapshot&, SampleBlock& sample) override {
    const FrameInfo* f = first_frame(set);
    GazeSample g;
    bool found = false;
    if (f != nullptr) {
      // The frame period, from the frames themselves (Varjo says its rate only once the stream runs).
      if (std::isfinite(last_time_) && f->frame_number > last_number_) {
        const double p = (f->hw_timestamp - last_time_) / static_cast<double>(f->frame_number - last_number_);
        if (p > 0 && p < 0.1) period_ = p;
      }
      last_number_ = f->frame_number;
      last_time_ = f->hw_timestamp;
      const double tolerance = std::isfinite(period_) ? period_ / 2 : 0.0025;  // 200 Hz until known
      found = frame_record().gaze_near(f->hw_timestamp, tolerance, g);
    }
    for (const Eye eye : kEyes) {
      const int i = index(eye);
      if (!found) {
        sample.write(gaze_, i, Status::NotMeasured);
        sample.write(pupil_, i, Status::NotMeasured);
        continue;
      }
      const EyeSample& e = g.eyes[static_cast<std::size_t>(i)];
      // Varjo's status: 3 tracked, 2 tracked but the headset moved since its calibration, 1 seen
      // but not tracked (a saccade, a blink), 0 not seen.
      const Status status = e.status >= 2 ? Status::Good : e.status == 1 ? Status::Failed : Status::NotMeasured;
      auto& gz = sample.write(gaze_, i, status, e.status == 3 ? 1.0 : e.status == 2 ? 0.5 : kNaN);
      if (status == Status::Good) {
        gz.direction = e.direction;
        fick_angles(e.direction, gz.h, gz.v);
      }
      auto& pu = sample.write(pupil_, i, e.status >= 1 ? Status::Good : Status::NotMeasured);
      if (e.status >= 1) {
        pu.diameter = e.pupil_mm;
        pu.openness = e.openness;
      }
    }
  }

 private:
  Out<out::varjo::Gaze> gaze_;
  Out<out::varjo::Pupil> pupil_;
  std::uint64_t last_number_ = 0;
  double last_time_ = kNaN;
  double period_ = kNaN;
};

}  // namespace

void register_stages() {
  auto& r = FrameSetStageRegistry::instance();
  r.add({"head.varjo", "The head's pose from a Varjo headset, with each frame of its eye cameras.",
         [] { return std::make_unique<HeadVarjoStage>(); }});
  r.add({"eyes.varjo", "A Varjo headset's own gaze and pupil size, beside OpenIris's.",
         [] { return std::make_unique<EyesVarjoStage>(); }});
}

}  // namespace oi::varjo
