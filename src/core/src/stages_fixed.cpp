// Fixed values as plugins: for setups that don't measure something, a step that gives it from its
// settings, so what depends on it works. "head.fixed": a head that doesn't move (a chin rest, a
// bite bar), at the pose and distance set.
#include "openiris/plugin_catalog.hpp"
#include "openiris/pipeline.hpp"

namespace oi {

namespace {

class HeadFixedStage : public FrameSetStage {
 public:
  [[nodiscard]] std::string name() const override { return "head.fixed"; }

  void declare_settings(Settings& s, const std::string& prefix) override {
    yaw_ = Param<double>{s.declare_double(prefix + "yaw", 0, -90, 90, "deg",
                                          "Head yaw (+ toward the subject's right). 0: facing the screen.")};
    pitch_ = Param<double>{s.declare_double(prefix + "pitch", 0, -90, 90, "deg", "Head pitch (+ chin up).")};
    roll_ = Param<double>{s.declare_double(prefix + "roll", 0, -90, 90, "deg", "Head roll (+ right ear down).")};
    distance_ = Param<double>{s.declare_double(prefix + "distance", 600, 50, 5000, "mm",
                                               "From the eyes to the screen, straight ahead.")};
  }

  void process(FrameSet&, const SettingsSnapshot& s, Sample& sample) override {
    sample.head.status = Status::Good;
    sample.head.yaw = s.get(yaw_);
    sample.head.pitch = s.get(pitch_);
    sample.head.roll = s.get(roll_);
    sample.head.x = 0;
    sample.head.y = 0;
    sample.head.z = s.get(distance_);
  }

 private:
  Param<double> yaw_, pitch_, roll_, distance_;
};

}  // namespace

void register_fixed_stages() {
  static bool done = false;
  if (done) return;
  done = true;
  PluginContracts::instance().add(
      "head.fixed",
      {"Head fixed",
       "For a head that doesn't move (a chin rest, a bite bar): gives the head's pose and distance from its settings "
       "every frame, so what needs the head (head reference, head-relative data) works without a camera that sees "
       "the face.",
       "Writes the settings into the head measure every frame, status good. Position: x and y 0, z the distance to "
       "the screen (SPEC 9.2). Nothing is measured.",
       {{"samples", true, "Every frame: the pose is written for each."}},
       {{"oi/head/orientation", "The yaw, pitch and roll set."}, {"oi/head/position", "0, 0 and the distance set."}}});
  FrameSetStageRegistry::instance().add({"head.fixed", "A head that doesn't move: the pose and distance set.",
                                         [] { return std::make_unique<HeadFixedStage>(); }});
}

}  // namespace oi
