// The saccadejs plugin (PLUGINS-SPEC 16, 17): webcam gaze on the screen with SaccadeJS's eye network
// (de Leeuw et al., https://saccade.jspsych.org). The frame-set stage eyes.saccadejs turns the eyes
// in a webcam's image into 128 numbers; the calibration gaze.ridge maps them to the screen.
#include "openiris/plugin.hpp"
#include "saccadejs.hpp"

OI_PLUGIN(saccadejs, OI_CORE_VERSION, "Webcam gaze on the screen with SaccadeJS's eye network (ONNX Runtime)") {
  oi::register_saccadejs_stage();
  oi::register_ridge_calibration();
}
