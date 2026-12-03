// The dpi plugin's profiles (docs/spec/P4-SPEC.md 6): the rigs they set up. The tests that run them on synthetic and rendered eyes are test_dpi_gaze.cpp and
// test_dpi_rendered.cpp; the stages and the eye model with P4 they use are the core's (tests/test_p4.cpp).
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "openiris/rig.hpp"
#include "openiris/tracker.hpp"

using namespace oi;
using Catch::Matchers::WithinAbs;

TEST_CASE("the realistic synthetic DPI rig's camera bench: facing the eye, on the world") {
  Tracker t;
  REQUIRE(t.load_profile("Synthetic DPI rig (realistic)").empty());
  const CameraRig dpi = camera_rig(*t.settings().snapshot(), 0);
  CHECK_FALSE(dpi.mirror);
  CHECK_FALSE(dpi.head_fixed);
  // At the eye it faces (the nearer).
  const EyeView l = eye_view(dpi, 0), r = eye_view(dpi, 1);
  CHECK_THAT((l.distance < r.distance ? l : r).mm_per_px, WithinAbs(0.0255, 0.0005));
  CHECK_FALSE(rig_shared(*t.settings().snapshot()).lights_head_fixed);
}
