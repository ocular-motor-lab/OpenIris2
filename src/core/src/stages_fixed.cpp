// Fixed values as plugins: for setups that don't measure something, a step that gives it from its
// settings, so what depends on it works. "head.fixed": a head that doesn't move (a chin rest, a
// bite bar), at the pose and distance set. "iris.manual": the iris's width in each eye's image,
// typed in, which gives the eye model the pixel size at the eye.
#include "openiris/frameset.hpp"
#include "openiris/head_angles.hpp"
#include "openiris/pipeline.hpp"

namespace oi {

namespace {

class HeadFixedStage : public FrameSetStage {
 public:
  [[nodiscard]] std::string name() const override { return "head.fixed"; }

  void declare(Declarations& d) override {
    d.describe("Head fixed", "Head pose typed in, for a chin rest or bite bar",
               "For a head that doesn't move (a chin rest, a bite bar): gives the head's pose and distance from its "
               "settings every frame, so what needs the head (head reference, head-relative data) works without a "
               "camera that sees the face.",
               "Writes the settings into the head's outputs every frame, status good. Position: the head the distance "
               "set behind the screen, straight ahead of it (SPEC 9.2). Nothing is measured.");
    Settings& s = d.settings();
    const std::string& prefix = d.prefix();
    yaw_ = Param<double>{s.declare_double(prefix + "yaw", 0, -90, 90, "deg",
                                          "Head yaw (+ toward the subject's right). 0: facing the screen.")};
    pitch_ = Param<double>{s.declare_double(prefix + "pitch", 0, -90, 90, "deg", "Head pitch (+ chin up).")};
    roll_ = Param<double>{s.declare_double(prefix + "roll", 0, -90, 90, "deg", "Head roll (+ right ear down).")};
    distance_ = Param<double>{s.declare_double(prefix + "distance", 600, 50, 5000, "mm",
                                               "From the eyes to the screen, straight ahead.")};
    GroupDesc pose;  // one row (UI-SPEC 13.3)
    pose.path = prefix + "pose";
    pose.kind = GroupKind::Angles;
    pose.label = "Head pose";
    pose.help = "The head's yaw, pitch and roll. 0, 0, 0: facing the screen.";
    pose.parts = {{"yaw", prefix + "yaw"}, {"pitch", prefix + "pitch"}, {"roll", prefix + "roll"}};
    s.declare_group(std::move(pose));
    d.uses("samples", "Every frame: the pose is written for each.");
    orientation_ = d.provide<out::HeadOrientation>("The yaw, pitch and roll set.");
    position_ = d.provide<out::HeadPosition>("The distance set, straight ahead of the screen.");
  }

  void process(FrameSet&, const SettingsSnapshot& s, SampleBlock& sample) override {
    auto& o = sample.write(orientation_, 0, Status::Good);
    o.euler = head_euler_from_ypr(s.get(yaw_), s.get(pitch_), s.get(roll_));
    o.quaternion = quaternion_from_euler_zyx(o.euler);
    sample.write(position_, 0, Status::Good).position = head_position_from_camera(0, 0, s.get(distance_));
  }

 private:
  Param<double> yaw_, pitch_, roll_, distance_;
  Out<out::HeadOrientation> orientation_;
  Out<out::HeadPosition> position_;
};

class IrisManualStage : public Stage {
 public:
  [[nodiscard]] std::string name() const override { return "iris.manual"; }

  void declare(Declarations& d) override {
    d.describe("Iris size (typed in)", "The iris's width, typed in: the pixel size at the eye",
               "How wide the iris looks in each eye's image, typed in below the eye: a circle on the eye shows the "
               "size while you change it, to match the iris's edge. The iris is about 11.7 mm across in every "
               "adult, so this tells the eye model how big a pixel is at the eye; a one-target calibration then "
               "gets the eye's size in the image right.",
               "Writes the diameter set for the view's eye into oi/iris/size every frame, status good; 0 (not set): "
               "not measured. Nothing is measured from the image. Subject setting, per eye, in image pixels: it "
               "is what gives the pixel size (PLUGINS-SPEC 8.5).");
    ParamDesc p;
    p.path = d.prefix() + "diameter";
    p.type = ParamType::Double;
    p.default_value = 0.0;
    p.min = 0;
    p.max = 2000;
    p.units = "px";
    p.help = "How wide the iris looks in this eye's image, edge to edge. 0: not set.";
    p.role = ParamRole::Subject;
    p.preview = Preview::circle_of(Preview::Size::Diameter, "oi/pupil/center");  // to match to the iris's edge
    diameter_ = d.settings().declare_per_eye_param<double>(std::move(p));
    // Any view will do: one camera per eye or one for both, regions set or found. It only needs to
    // know which eye the view shows, which every view does.
    d.uses("samples", "Every frame: the diameter set for the view's eye.");
    size_ = d.provide<out::IrisSize>("The diameter set, per eye.");
  }

  void process(ViewContext& v) override {
    const double diameter = v.settings.get(diameter_[index(v.eye())]);
    if (diameter > 0) {
      v.set(size_, {.diameter = diameter}, Status::Good);
    } else {
      v.write(size_, Status::NotMeasured);
    }
  }

 private:
  EyeParam<double> diameter_;
  Out<out::IrisSize> size_;
};

}  // namespace

void register_fixed_stages() {
  static bool done = false;
  if (done) return;
  done = true;
  FrameSetStageRegistry::instance().add({"head.fixed", "A head that doesn't move: the pose and distance set.",
                                         [] { return std::make_unique<HeadFixedStage>(); }});
  StageRegistry::instance().add({"iris.manual",
                                 "The iris's width in each eye's image, typed in: the pixel size at the eye.",
                                 [] { return std::make_unique<IrisManualStage>(); }});
}

}  // namespace oi
