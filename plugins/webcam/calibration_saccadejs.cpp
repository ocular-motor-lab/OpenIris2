// gaze.embedding (PLUGINS-SPEC 8.6, 16.4): gaze on the screen from the eye network's numbers for
// both eyes, SaccadeJS's method. A thin calibration over the core's GazeRegression (gaze_regression.hpp),
// which does the fit, one target and apply(). Only this plugin's numbers use it, so it's here.
#include "openiris/calibration.hpp"
#include "openiris/gaze_regression.hpp"
#include "openiris/outputs.hpp"
#include "saccadejs.hpp"

namespace oi {

namespace {

GazeRegressionSetup embedding_setup() {
  GazeRegressionSetup s;
  s.model = &out::ModelGazeEmbedding::def();
  s.inputs = {{"embedding", &out::EyesEmbedding::def(), false, false}};
  s.binocular = true;
  // SaccadeJS's published fit: linear, λ 3, no intercept, raw numbers, weights + 1e-7.
  s.options.intercept = false;
  s.options.standardize = false;
  s.options.weight_eps = 1e-7;
  s.terms_setting = false;
  s.lambda = 3;
  s.targets = 13;
  s.settle = 1.0;
  s.collect = 0.5;
  // No targets in OMLab Mobile's recordings: ARKit's gaze teaches it (OMLAB-SPEC 5.1).
  s.teachable = true;
  return s;
}

class GazeEmbedding : public GazeRegression {
 public:
  GazeEmbedding() : GazeRegression(embedding_setup()) {}
  [[nodiscard]] std::string name() const override { return "gaze.embedding"; }

 protected:
  void declare_inputs(Declarations& d) override {
    d.describe("Regression (webcam network)", "Gaze on the screen from the webcam network's numbers",
               "Where the subject looks on the screen, from a webcam network's numbers for both eyes (SaccadeJS), "
               "after they look at targets. No model of the eye: valid for this screen and head position.",
               "PLUGINS-SPEC 8.6, 16.4. SaccadeJS's ridge regression from oi/eyes/embedding: linear, lambda 3, no "
               "intercept, every frame weighted by the network's rating; 13 targets. Its error on targets left out "
               "is the number to report. Not applied when the network's model file changed.");
    embedding_ = d.require<out::EyesEmbedding>("Both eyes, one vector per frame.");
  }

  bool read(const SampleBlock& s, int, int, std::vector<double>& x, double& quality) const override {
    const auto e = s.get(embedding_, 0);
    if (!good(e, quality) || e->values.count < 1) return false;
    for (int i = 0; i < e->values.count; ++i) x.push_back(e->values.values[static_cast<std::size_t>(i)]);
    return true;
  }

 private:
  In<out::EyesEmbedding> embedding_;
};

}  // namespace

void register_saccadejs_calibration() {
  CalibrationRegistry::instance().add({"gaze.embedding", "Gaze on the screen from the eye network's numbers (SaccadeJS).",
                                       [] { return std::make_unique<GazeEmbedding>(); }});
}

}  // namespace oi
