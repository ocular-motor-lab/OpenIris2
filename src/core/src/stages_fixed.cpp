// Fixed values as plugins: for setups that don't measure something, a step that gives it from its
// settings, so what depends on it works. "head.fixed": a head that doesn't move (a chin rest, a
// bite bar), at the pose and distance set.
#include "openiris/head_angles.hpp"
#include "openiris/pipeline.hpp"

namespace oi {

namespace {

class HeadFixedStage : public FrameSetStage {
 public:
  [[nodiscard]] std::string name() const override { return "head.fixed"; }

  void declare(Declarations& d) override {
    d.describe("Head fixed",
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

}  // namespace

void register_fixed_stages() {
  static bool done = false;
  if (done) return;
  done = true;
  FrameSetStageRegistry::instance().add({"head.fixed", "A head that doesn't move: the pose and distance set.",
                                         [] { return std::make_unique<HeadFixedStage>(); }});
}

}  // namespace oi
