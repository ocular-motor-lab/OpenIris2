// No Varjo SDK in this build (it's Windows only): the headset can't be opened, and says why. The
// simulated headset works (VARJO-SPEC 7).
#include <stdexcept>

#include "varjo.hpp"
#include "varjo_headset.hpp"

namespace oi::varjo {

bool headset_supported() { return false; }

std::unique_ptr<Headset> open_headset(bool, bool, FrameRecord&) {
  throw std::runtime_error(
      "this OpenIris 2 was built without Varjo's SDK, so it can't open a Varjo headset (the SDK is for Windows: "
      "build there with OPENIRIS_VARJO_SDK_DIR set, docs/spec/VARJO-SPEC.md 7). The simulated headset works "
      "anywhere: set source.varjo.cameras.input to \"simulated\".");
}

}  // namespace oi::varjo
