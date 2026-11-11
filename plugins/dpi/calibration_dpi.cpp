// gaze.dpi (PLUGINS-SPEC 8.6, DPI-SPEC 8): gaze from P4 − P1, by regression on targets. A thin
// plugin over the core's GazeRegression (gaze_regression.hpp), which does the fit, the choice of
// order and λ by left-out targets, the drift check and apply(). P4 − P1 is already unchanged by a
// shift of the eye image, so it needs no declared invariance.
#include "dpi.hpp"
#include "openiris/gaze_regression.hpp"
#include "openiris/outputs.hpp"
#include "dpi/outputs.hpp"  // the plugin's own outputs (PLUGINS-SPEC 18.10)

namespace oi {

namespace {

GazeRegressionSetup dpi_setup() {
  GazeRegressionSetup s;
  s.model_id = "oi/model/gaze_dpi";
  s.inputs = {{"p4_p1", &out::dpi::P4P1::def(), false, false}};
  s.amplitude = 8;  // P4 hides behind the iris beyond about ±10°
  return s;
}

class GazeDpi : public GazeRegression {
 public:
  GazeDpi() : GazeRegression(dpi_setup()) {}
  [[nodiscard]] std::string name() const override { return "gaze.dpi"; }

 protected:
  void declare_inputs(Declarations& d) override {
    d.describe("Regression (DPI)",
               "Where the subject looks, from P4 − P1 (dual Purkinje imaging), after they look at targets. It picks "
               "its own model and reports its error on targets left out of the fit.",
               "PLUGINS-SPEC 8.6, DPI-SPEC 8. Ridge regression per eye from dpi/p4_p1, unpenalized intercept, "
               "standardized; linear (gain, offset, rotation) and second order both fitted, the order and lambda kept "
               "are those that best predict left-out targets. 9 targets at ±8°.");
    signal_ = d.require<out::dpi::P4P1>("Per eye.");
  }

  bool read(const SampleBlock& s, int group, int, std::vector<double>& x, double& quality) const override {
    const int view = tracked_view(s, group);
    if (view < 0) return false;
    const auto p = s.get(signal_, view);
    if (!good(p, quality)) return false;
    x.push_back(p->p4_p1.x);
    x.push_back(p->p4_p1.y);
    return true;
  }

 private:
  In<out::dpi::P4P1> signal_;
};

}  // namespace

void register_dpi_calibration() {
  CalibrationRegistry::instance().add(
      {"gaze.dpi", "Gaze from P4 − P1 (DPI), by regression on targets.", [] { return std::make_unique<GazeDpi>(); }});
}

}  // namespace oi
