// SaccadeJS's part of the webcam plugin (PLUGINS-SPEC 16): webcam gaze on the screen with its eye
// network (de Leeuw et al., https://saccade.jspsych.org). Built only with ONNX Runtime; without it,
// register_saccadejs_none.cpp.
#include <stdexcept>
#include <string>

#include <onnxruntime_c_api.h>

#include "openiris/log.hpp"
#include "saccadejs.hpp"

namespace oi {

void register_saccadejs() {
  // The ONNX Runtime found must give the API this was built with. An older one (Windows has its own
  // in System32, found when the build's isn't next to the plugin) gives none, and the stage would
  // crash the program when made: SaccadeJS is left out instead, saying why, and the face steps stay.
  const OrtApiBase* base = OrtGetApiBase();
  if (base == nullptr || base->GetApi(ORT_API_VERSION) == nullptr) {
    log_warning("plugins", "webcam: SaccadeJS left out: ONNX Runtime " + std::string(base ? base->GetVersionString() : "?") +
                               " found, but it needs API version " + std::to_string(ORT_API_VERSION) +
                               " or newer: put the ONNX Runtime it was built with next to the plugin");
    return;
  }
  register_saccadejs_stage();
  register_saccadejs_calibration();
}

}  // namespace oi
