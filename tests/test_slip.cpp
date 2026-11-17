// Tracking the slip (PLUGINS-SPEC 8.12, UI-SPEC 5.6): the eye's center on the sensor (eye.center)
// moves with the eye against the camera (a head drifting in front of a desk's cameras, goggles
// slipping on the head) and not when the eye turns; against the rendered eyes' truth.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <functional>
#include <string>
#include <thread>
#include <vector>

#include "openiris/clock.hpp"
#include "openiris/eye_model.hpp"
#include "openiris/outputs.hpp"
#include "openiris/rendered_eye.hpp"
#include "openiris/rig.hpp"
#include "openiris/tracker.hpp"

using namespace oi;

namespace {

bool wait_for(const std::function<bool()>& done, double seconds) {
  const double end = now() + seconds;
  while (now() < end) {
    if (done()) return true;
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  return done();
}

void set(Tracker& t, const std::string& path, const Json& value) {
  t.commands().invoke("settings.set", {{"path", path}, {"value", value}});
}

double median(std::vector<double> v) {
  std::nth_element(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(v.size() / 2), v.end());
  return v[v.size() / 2];
}

/// Each eye's measured center less the true one (px), over `frames` frame sets taken after the
/// latest one now (frames already rendered or on their way have the old head).
struct Offsets {
  std::array<std::vector<double>, kEyeCount> x, y;
  std::array<double, kEyeCount> truth_x{}, truth_y{};  // the true center, the last frame's
};
Offsets offsets(Tracker& t, RenderedEyeSource& source, int frames) {
  Offsets out;
  std::array<std::uint64_t, kEyeCount> after{};
  if (const auto s0 = t.latest_sample()) {
    for (const Eye eye : kEyes) {
      const int view = s0->layout().view_of(eye);
      if (view >= 0) after[static_cast<std::size_t>(index(eye))] = s0->info.views[static_cast<std::size_t>(view)].frame_number + 8;
    }
  }
  const RenderedEyeParams p = source.params();
  const auto snap = t.settings().snapshot();
  std::uint64_t last = 0;
  const double end = now() + 60;
  while (now() < end && static_cast<int>(out.x[0].size()) < frames) {
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    const auto s = t.latest_sample();
    if (!s || s->info.frame_number == last) continue;
    last = s->info.frame_number;
    std::array<double, kEyeCount> mx{}, my{}, tx{}, ty{};
    bool both = true;
    for (const Eye eye : kEyes) {
      const auto e = static_cast<std::size_t>(index(eye));
      const int view = s->layout().view_of(eye);
      const ViewInfo& vi = s->info.views[static_cast<std::size_t>(view)];
      const auto c = s->read<out::EyeCenter>(eye);
      if (vi.frame_number <= after[e] || !c.good()) {
        both = false;
        break;
      }
      // The true center: where the rig's camera shows the subject's eye's center of rotation.
      const EyeView ev = eye_view(camera_rig(*snap, vi.camera), index(eye), false, rig_eye_distance(*snap));
      REQUIRE(rig_project(ev.pose, rendered_subject_eye(p, eye), tx[e], ty[e]));
      mx[e] = c->center.x;
      my[e] = c->center.y;
    }
    if (!both) continue;
    for (std::size_t e = 0; e < kEyeCount; ++e) {
      out.x[e].push_back(mx[e] - tx[e]);
      out.y[e].push_back(my[e] - ty[e]);
      out.truth_x[e] = tx[e];
      out.truth_y[e] = ty[e];
    }
  }
  return out;
}

}  // namespace

TEST_CASE("tracking the slip: the eye's center holds while the eye turns and follows the head, on rendered eyes",
          "[rendered]") {
  for (const char* setup : {"goggles", "desk"}) {
    INFO(setup);
    Tracker t;
    REQUIRE(t.load_profile("Realistic synthetic eyes, one camera per eye").empty());
    set(t, "source.rendered.setup", setup);
    for (const int c : {0, 1}) t.commands().invoke("rig.reset", {{"camera", c}});  // the new setup's cameras
    const RenderedEyeParams sensor;
    for (const int c : {0, 1}) {  // the whole sensor: a head that moves moves the eyes in the images
      const std::string p = "source.rendered.camera" + std::to_string(c) + ".roi.";
      set(t, p + "x", 0);
      set(t, p + "y", 0);
      set(t, p + "width", sensor.width);
      set(t, p + "height", sensor.height);
    }
    (void)t.add_step("eye.center");
    REQUIRE(t.plugin_problems().empty());
    t.commands().invoke("tracking.start");
    REQUIRE(wait_for([&] { return t.stats().live_processed > 30; }, 60.0));
    auto* source = dynamic_cast<RenderedEyeSource*>(t.source());
    REQUIRE(source);

    // The eyes turning (±12°, the rendered eyes' own movements), the head where the rig expects it.
    const Offsets still = offsets(t, *source, 25);
    // Then the head 2 mm to the left and 1.5 mm down: a head in a chin rest drifting, goggles slipping.
    set(t, "source.rendered.head_y", 2.0);
    set(t, "source.rendered.head_z", -1.5);
    const Offsets moved = offsets(t, *source, 25);
    t.commands().invoke("tracking.stop");

    for (int e = 0; e < kEyeCount; ++e) {
      const auto i = static_cast<std::size_t>(e);
      INFO((e == 0 ? "left" : "right") << " eye");
      REQUIRE(still.x[i].size() >= 20);
      REQUIRE(moved.x[i].size() >= 20);
      // The eye turning: the center, less the true one, barely moves.
      double spread = 0;
      const double sx = median(still.x[i]), sy = median(still.y[i]);
      for (std::size_t k = 0; k < still.x[i].size(); ++k) {
        spread = std::max(spread, std::hypot(still.x[i][k] - sx, still.y[i][k] - sy));
      }
      // The head moving: it moves as the true center does.
      const double mx = median(moved.x[i]), my = median(moved.y[i]);
      const double true_move = std::hypot(moved.truth_x[i] - still.truth_x[i], moved.truth_y[i] - still.truth_y[i]);
      const double error = std::hypot(mx - sx, my - sy);
      WARN(setup << ", " << (e == 0 ? "left" : "right") << " eye: while the eye turned, within " << spread
                 << " px; the head moved it " << true_move << " px, followed within " << error << " px");
      CHECK(true_move > 20);
      // Measured 2026-11-17: within 0.6 to 0.95 px while the eyes turned; the head's 47.6 px
      // followed within 1.4 to 1.7 px on the goggles, 0.2 to 0.4 px on the desk. On the desk the rendered
      // P4 (the lens's back, inside the pupil) showed when the eye turned and, nearest the pupil, was
      // taken for the glint until the first glint had to have a quarter of the brightest's light: the
      // center jumped 120 px.
      CHECK(spread < 2.0);
      CHECK(error < 2.5);
    }
  }
}

TEST_CASE("tracking the slip: the eye model's grid fits each eye's k, near what the rig's geometry gives", "[rendered]") {
  Tracker t;
  REQUIRE(t.load_profile("Realistic synthetic eyes, one camera per eye").empty());
  (void)t.add_step("eye.center");
  set(t, "calibration.gaze.eye_model.settle", 0.4);
  set(t, "calibration.gaze.eye_model.collect", 0.3);
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 30; }, 60.0));
  t.commands().invoke("calibration.start", {{"plugin", "gaze.eye_model"}, {"procedure", "grid"}});
  REQUIRE(wait_for([&] { return t.calibration_status()["active"] == false; }, 120.0));
  REQUIRE(t.calibration_status()["result"]["ok"] == true);
  const auto model = t.models().get("oi/model/eye");
  REQUIRE(model);
  const auto snap = t.settings().snapshot();
  const auto s = t.latest_sample();
  REQUIRE(s);
  t.commands().invoke("tracking.stop");
  for (const Eye eye : kEyes) {
    const char* key = eye == Eye::Left ? "left" : "right";
    INFO(key << ": " << model->values[key].dump());
    REQUIRE(model->values[key].contains("center_k"));
    EyeView view;
    REQUIRE(eye_view_of(*s, *snap, index(eye), view));
    const double rig_k = slip_geometry(view, rig_shared(*snap).lights, kNaN).k;
    const double fitted = model->values[key]["center_k"].get<double>();
    WARN(key << " eye: k fitted " << fitted << ", from the rig's geometry " << rig_k);
    CHECK_THAT(fitted, Catch::Matchers::WithinAbs(rig_k, 0.1));
  }
}
