// Fixed values as plugins: for setups that don't measure something, a step that gives it from its
// settings, so what depends on it works. "iris.manual": the iris's width in each eye's image, typed
// in, which gives the eye model the pixel size at the eye. (A head that doesn't move needs no step:
// with none giving the head's pose, the head is where the rig says, PLUGINS-SPEC 8.12.)
#include "openiris/frameset.hpp"
#include "openiris/pipeline.hpp"

namespace oi {

namespace {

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
    p.label = "Iris diameter";
    p.type = ParamType::Double;
    p.default_value = 0.0;
    p.min = 0;
    p.max = 2000;
    p.units = "px";
    p.help = "How wide the iris looks in this eye's image, edge to edge. 0: not set.";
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
  StageRegistry::instance().add({"iris.manual",
                                 "The iris's width in each eye's image, typed in: the pixel size at the eye.",
                                 [] { return std::make_unique<IrisManualStage>(); }});
}

}  // namespace oi
