// The limbus found on the frames a calibration keeps (PLUGINS-SPEC 8.13), against the rendered
// eyes' truth: how wide the iris looks, white to white.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <algorithm>
#include <cmath>
#include <vector>

#include "openiris/eye_model.hpp"
#include "openiris/frame.hpp"
#include "openiris/iris_limbus.hpp"
#include "openiris/rendered_eye.hpp"
#include "openiris/rig.hpp"
#include "openiris/stats.hpp"

using namespace oi;

namespace {

}  // namespace

TEST_CASE("the limbus found on rendered eyes, against the truth", "[rendered]") {
  RenderedEyeParams p;
  p.motion = 0;
  p.torsion = 0;
  FramePool pool{1, 2048, 2048};
  for (const Eye eye : kEyes) {
    const int camera = index(eye);  // one camera per eye
    INFO("eye " << to_string(eye));
    // The truth's limbus: the rendered eye as the eye model has it (the default eye at its center,
    // through its camera), which draws it within 0.003 % (test_eye_by_hand).
    Eye3D model;
    model.rest_center = rendered_subject_eye(p, eye);
    model.camera = rig_camera(rendered_camera_rig(p, camera));
    model.alpha_h = typical_alpha_h_deg(index(eye));
    std::vector<double> errors;
    int found = 0, tried = 0;
    for (double h = -20; h <= 20; h += 10) {
      for (double v = -15; v <= 15; v += 7.5) {
        const RenderedEyeState s = rendered_eye_looking(eye, 0, h, v, p);
        const RenderedEyeTruth t = rendered_eye_truth(p, camera, eye, s);
        if (!std::isfinite(t.pupil_x) || !std::isfinite(t.iris_diameter)) continue;
        Ellipse limbus;
        REQUIRE(limbus_in_image(model, eye_orientation(line_of_sight(t.optical_axis, model.alpha_h, 0.0, 0.0), 0.0), limbus));
        FrameRef frame = pool.acquire();
        Frame& f = *frame.writable();
        const Rect roi{0, 0, p.width, p.height};
        f.resize(roi.width, roi.height);
        f.mutable_info().roi = roi;
        render_rendered_eye(f, p, camera, s, roi, 1);
        // The glints masked, as the calibration masks them.
        std::vector<IrisMask> masks;
        for (const auto& led : t.purkinje) {
          const PurkinjeImage& p1 = led[0];
          if (p1.visible) masks.push_back({.x = p1.x, .y = p1.y, .r2 = 6.0 * 6.0});
        }
        const double pupil_r = std::sqrt(t.pupil_area / kPi);
        const double expected = t.iris_diameter;
        LimbusFound got;
        ++tried;
        const bool ok = find_limbus(GrayView::of(f), {t.pupil_x, t.pupil_y}, 1.3 * pupil_r,
                                    std::max(6.0 * pupil_r, 1.4 * expected / 2), limbus.angle, limbus.minor / limbus.major, masks, got);
        UNSCOPED_INFO("looking " << h << ", " << v << ": found " << got.width_px << " px (" << got.agree << " of " << got.edges
                                 << " edges agree, contrast " << got.contrast << "), the limbus " << limbus.major << " px");
        if (!ok) continue;
        ++found;
        errors.push_back((got.width_px - limbus.major) / limbus.major);
      }
    }
    std::vector<double> sizes;
    for (const double e : errors) sizes.push_back(std::abs(e));
    WARN(to_string(eye) << " eye: the limbus found on " << found << " of " << tried << " gazes; its width off the truth's by "
                        << 100 * median(errors) << " % (median), " << 100 * median(sizes) << " % (median size), "
                        << 100 * (sizes.empty() ? kNaN : *std::max_element(sizes.begin(), sizes.end())) << " % at worst");
    // Measured 2026-11-22 (the realistic goggles, a camera 10° below each eye; gazes ±20° × ±15°; rays
    // from just past the pupil to six pupil radii, the size expected not trusted): found on 24 of 25
    // each, within 0.17 and 0.20 % (median size) of the truth, 0.33 and 0.39 % at worst. The left eye
    // looking 20° to the side isn't found: the circle most rays agree on there runs through a lid's
    // steps, 11 % too wide, its center 0.15 of its radius off the pupil's, past the 0.12 a pupil may
    // sit off (the found ones sit within 0.013).
    const auto close = std::count_if(sizes.begin(), sizes.end(), [](double e) { return e < 0.01; });
    // Measured 2026-11-27 on the picture the pipeline sees (the goggles' mirror flipped back, #98): the mirror image of the rest (nothing
    // else changed), and the gazes that fail differ: the left eye is found on 25 of 25 (one 3.7 % wide), the right on 24 of 25 (looking
    // straight ahead and 15° down, the lashes), the others as before.
    CHECK(found >= 24);
    CHECK(close >= found - 1);
    // 0.17 to 0.20 % in 2026-11 with the cornea a sphere; 0.30 and 0.31 % with its conic (D619), whose light bends the iris's edge a little differently from the truth's ellipse.
    CHECK(median(sizes) < 0.0035);
  }
}


