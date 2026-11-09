// Torsion (PLUGINS-SPEC 8.5): the eye's rotation about its line of sight, from the iris pattern.
//
// "torsion.iris" is a wrapper for now: it declares what an iris-pattern torsion method reads and
// produces, so profiles, the load check, the pipeline diagram and the help can include it, and
// measures nothing yet (status skipped). A real method unwraps the iris around the pupil into
// polar coordinates, undoing with the eye model the distortion that the eye's rotation and the
// camera's projection give the iris image, and finds the angle that best matches the reference
// pattern (cross-correlation along the angle).
#include "openiris/pipeline.hpp"

namespace oi {

namespace {

class TorsionIrisStage : public Stage {
 public:
  [[nodiscard]] Slot slot() const override { return Slot::Torsion; }
  [[nodiscard]] std::string name() const override { return "torsion.iris"; }

  void declare(Declarations& d) override {
    d.describe("Torsion (iris pattern, not yet)",
               "How much each eye rotates about its line of sight, from the pattern of the iris. Not measured yet: "
               "this step shows where torsion will come from and what it needs.",
               "Wrapper (PLUGINS-SPEC 8.5): measures nothing yet (status skipped). A method will unwrap the iris "
               "around the pupil center into polar coordinates, undo with the eye model the distortion that the "
               "eye's rotation and the camera's projection give the iris image, and find the angle that best "
               "matches the torsion reference (cross-correlation along the angle). The reference comes from a "
               "\"set torsion reference\" procedure, looking straight ahead (not yet).");
    d.uses("image", "The eye's image: the iris pattern.");
    pupil_ = d.require<out::PupilCenter>("The center the iris is unwrapped around.");
    iris_ = d.can_use<out::IrisEllipse>("The iris's outer edge; without it, a ring of typical size around the pupil.");
    d.reads_model("oi/model/eye", "To undo the iris image's distortion by the eye's rotation and the camera.");
    d.reads_model("oi/model/torsion_reference", "The iris pattern at zero torsion.");
    torsion_ = d.provide<out::TorsionAngle>("Torsion relative to the reference (not measured yet).");
  }

  void process(ViewContext& v) override {
    // Nothing measured yet: say so, every frame, so consumers see the output exists.
    v.write(torsion_, Status::Skipped);
  }

 private:
  In<out::PupilCenter> pupil_;
  In<out::IrisEllipse> iris_;
  Out<out::TorsionAngle> torsion_;
};

}  // namespace

void register_torsion_stages() {
  StageRegistry::instance().add({"torsion.iris", Slot::Torsion,
                                 "Torsion from the iris pattern (a wrapper: declares what it needs, measures nothing yet).",
                                 [] { return std::make_unique<TorsionIrisStage>(); }});
}

}  // namespace oi
