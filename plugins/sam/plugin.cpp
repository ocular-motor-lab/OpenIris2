// The sam plugin: the iris in videos of eyes in visible light with SAM 2.1 (Meta's Segment Anything
// 2.1, run by ONNX Runtime), sam.iris.segment; sam.head.skin, the head's movement from the skin around each eye
// (close-ups, with no face); and sam.gaze.model_fit, rough eye angles from the iris alone.
#include "openiris/plugin.hpp"

#include <onnxruntime_c_api.h>

#include <stdexcept>
#include <string>

#include "sam_plugin.hpp"

OI_PLUGIN(sam, OI_CORE_VERSION, OI_PLUGIN_DESCRIPTION) {
  // The ONNX Runtime found must give the API this was built with (as the saccadejs plugin checks).
  const OrtApiBase* base = OrtGetApiBase();
  if (base == nullptr || base->GetApi(ORT_API_VERSION) == nullptr) {
    throw std::runtime_error("ONNX Runtime " + std::string(base ? base->GetVersionString() : "?") +
                             " found, but this plugin needs API version " + std::to_string(ORT_API_VERSION) +
                             " or newer: put the ONNX Runtime it was built with next to it");
  }
  oi::register_sam_stage();
  oi::register_skin_stage();
  oi::register_iris_calibration();
}
