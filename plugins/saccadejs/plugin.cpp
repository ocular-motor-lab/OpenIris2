// The saccadejs plugin (PLUGINS-SPEC 16, 17): webcam gaze on the screen with SaccadeJS's eye network
// (de Leeuw et al., https://saccade.jspsych.org). The frame-set stage eyes.saccadejs turns the eyes
// in a webcam's image into 128 numbers; the core's gaze.embedding maps them to the
// screen.
#include <stdexcept>
#include <string>

#include <onnxruntime_c_api.h>

#include "openiris/plugin.hpp"
#include "saccadejs.hpp"

OI_PLUGIN(saccadejs, OI_CORE_VERSION, "Webcam gaze on the screen with SaccadeJS's eye network (ONNX Runtime)") {
  // The ONNX Runtime found must give the API this was built with. An older one (Windows has its own
  // in System32, found when the build's isn't next to the plugin) gives none, and the stage would
  // crash the program when made: the plugin fails instead, saying why, and the program goes on.
  const OrtApiBase* base = OrtGetApiBase();
  if (base == nullptr || base->GetApi(ORT_API_VERSION) == nullptr) {
    throw std::runtime_error("ONNX Runtime " + std::string(base ? base->GetVersionString() : "?") +
                             " found, but this plugin needs API version " + std::to_string(ORT_API_VERSION) +
                             " or newer: put the ONNX Runtime it was built with next to it");
  }
  oi::register_saccadejs_stage();
}
