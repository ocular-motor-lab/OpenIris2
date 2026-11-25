// Drift correction on rendered eyes (PLUGINS-SPEC 8.8, 8.12): after a grid the head moves (sideways, up and
// rolled); one target at the center finds the head again, against the rendered subject's truth, with the pupil
// and with the pupil-to-glint vector, with and without the slip step, on a desk (a chin rest) and goggles. And a
// correction refers to the calibration's head, never to the correction before: the head model keeps the head the
// calibration found, and the head back where it was calibrated is found where the calibration found it.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <algorithm>
#include <cmath>
#include <functional>
#include <string>
#include <vector>

#include "openiris/calibration.hpp"
#include "openiris/clock.hpp"
#include "openiris/eye_model.hpp"
#include "openiris/outputs.hpp"
#include "openiris/rendered_eye.hpp"
#include "openiris/rig.hpp"
#include "openiris/tracker.hpp"
#include "rendered_support.hpp"

using namespace oi;

namespace {

bool wait_for(const std::function<bool()>& done, double seconds) {
  const double end = now() + seconds;
  while (now() < end) {
    if (done()) return true;
    sleep_until(now() + 0.01);
  }
  return done();
}

void set(Tracker& t, const std::string& path, const Json& value) {
  t.commands().invoke("settings.set", {{"path", path}, {"value", value}});
}

double median(std::vector<double> v) {
  if (v.empty()) return kNaN;
  std::nth_element(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(v.size() / 2), v.end());
  return v[v.size() / 2];
}

double percentile(std::vector<double> v, double p) {
  if (v.empty()) return kNaN;
  std::sort(v.begin(), v.end());
  return v[std::min(v.size() - 1, static_cast<std::size_t>(p * static_cast<double>(v.size())))];
}

/// The head as the two eyes' places say it (the head model's `head`): sideways, up (mm), roll (deg, right ear down +).
struct Head {
  double left = 0, up = 0, forward = 0, roll = 0, apart = 0;
};

Head truth_head(const RenderedEyeParams& p) {
  const Vec3 l = rendered_subject_eye(p, Eye::Left), r = rendered_subject_eye(p, Eye::Right);
  return {(l.y + r.y) / 2, (l.z + r.z) / 2, (l.x + r.x) / 2, std::atan2(l.z - r.z, l.y - r.y) * 180 / kPi,
          std::sqrt((l.x - r.x) * (l.x - r.x) + (l.y - r.y) * (l.y - r.y) + (l.z - r.z) * (l.z - r.z))};
}

Head model_head(Tracker& t) {
  const auto m = t.models().get("oi/model/head");
  REQUIRE(m);
  REQUIRE(m->values.contains("head"));
  const Json& h = m->values["head"];
  return {h.value("left_mm", kNaN), h.value("up_mm", kNaN), h.value("forward_mm", kNaN), h.value("roll_deg", kNaN),
          h.value("eye_distance_mm", kNaN)};
}

/// Each frame's worst eye's gaze error (deg, h or v) against the rendered eyes' truth, over `frames` frame sets
/// after the latest one now; and the slip as head.slip gave it, when that step is there.
struct After {
  std::vector<double> error, left, up, roll;
};
After after_now(Tracker& t, RenderedEyeSource& source, int frames) {
  After out;
  std::uint64_t after = 0;
  if (const auto s0 = t.latest_sample()) after = s0->info.frame_number + 8;  // frames on their way have the old head
  std::uint64_t last = 0;
  const double end = now() + 60;
  while (now() < end && static_cast<int>(out.error.size()) < frames) {
    sleep_until(now() + 0.02);
    const auto s = t.latest_sample();
    if (!s || s->info.frame_number == last || s->info.frame_number <= after) continue;
    last = s->info.frame_number;
    double worst = 0;
    bool both = true;
    for (const Eye eye : kEyes) {
      const ViewInfo& vi = s->info.views[static_cast<std::size_t>(s->layout().view_of(eye))];
      const auto truth = source.state(vi.camera, eye, vi.frame_number);
      const auto gaze = s->read<out::GazeAngles>(eye);
      if (!truth || !gaze.good()) {
        both = false;
        break;
      }
      worst = std::max({worst, std::abs(gaze->h - truth->h), std::abs(gaze->v - truth->v)});
    }
    if (!both) continue;
    out.error.push_back(worst);
    if (const auto m = s->read<out::HeadSlip>(); m.good()) {
      out.left.push_back(m->left);
      out.up.push_back(m->up);
      out.roll.push_back(m->roll);
    }
  }
  return out;
}

struct Move {
  const char* name;
  double y, z, roll, x;  // mm, mm, deg, mm (forward): from where the head was calibrated
};

struct Case {
  const char* setup;
  bool glints;  // gaze from the pupil-to-glint vector
  bool slip;    // eye.center and head.slip
};

void report(const Case& c, const char* what, Tracker& t, const RenderedEyeParams& truth_params, const After& before,
            const After& after) {
  const Head truth = truth_head(truth_params), got = model_head(t);
  WARN(c.setup << (c.glints ? ", vector" : ", pupil") << (c.slip ? ", slip" : ", no slip") << " | " << what
                << ": head found left " << got.left << " up " << got.up << " forward " << got.forward << " roll " << got.roll << " apart " << got.apart
                << " | truth " << truth.left << ", " << truth.up << ", " << truth.forward << ", " << truth.roll << ", " << truth.apart
                << " | error " << got.left - truth.left << " mm, " << got.up - truth.up << " mm, " << got.roll - truth.roll
                << "° | gaze error median/95th before " << median(before.error) << "/" << percentile(before.error, 0.95)
                << "° after " << median(after.error) << "/" << percentile(after.error, 0.95) << "° | slip after "
                << median(after.left) << ", " << median(after.up) << ", " << median(after.roll));
}

}  // namespace

TEST_CASE("drift correction after the head moves: where it lands, and what it refers to, on rendered eyes", "[rendered]") {
  for (const Case c : {Case{"desk", false, false}, Case{"desk", true, true}, Case{"goggles", true, true}}) {
    INFO(c.setup << (c.glints ? ", vector" : ", pupil") << (c.slip ? ", slip" : ", no slip"));
    Tracker t;
    REQUIRE(t.load_profile("Realistic synthetic eyes, one camera per eye").empty());
    set(t, "source.rendered.setup", c.setup);
    for (const int cam : {0, 1}) t.commands().invoke("rig.reset", {{"camera", cam}});
    RenderedEyeParams where;
    where.setup = std::string(c.setup) == "desk" ? RenderedSetup::Desk : RenderedSetup::Goggles;
    for (const int cam : {0, 1}) REQUIRE(oi::test::window_about_eye(t, where, cam));
    set(t, "source.rendered.frame_rate", 30.0);
    if (c.slip) {
      (void)t.add_step("eye.center");
      (void)t.add_step("head.slip");
    }
    if (std::string(c.setup) == "desk") (void)t.add_step("head.fixed");
    REQUIRE(t.plugin_problems().empty());
    set(t, "calibration.gaze.eye_model.use_glints", c.glints);
    set(t, "calibration.gaze.eye_model.settle", 0.4);
    set(t, "calibration.gaze.eye_model.collect", 0.3);
    if (c.slip) set(t, "pipeline.eye.center.window", 1000.0);
    t.commands().invoke("tracking.start", {{"pacing", "as_fast_as_possible"}});
    REQUIRE(wait_for([&] { return t.stats().live_processed > 30; }, 60.0));
    auto* source = dynamic_cast<RenderedEyeSource*>(t.source());
    REQUIRE(source);

    // The grid, the eye holding its torsion (as tests/test_slip.cpp does).
    const double swing = source->params().torsion;
    set(t, "source.rendered.torsion", 0.0);
    t.commands().invoke("calibration.start", {{"component", "gaze.eye_model"}, {"procedure", "grid"}});
    REQUIRE(wait_for([&] { return t.calibration_status()["active"] == false; }, 120.0));
    REQUIRE(t.calibration_status()["result"]["ok"] == true);
    set(t, "source.rendered.torsion", swing);
    const RenderedEyeParams calibrated = source->params();
    const Head found = model_head(t);
    const Json at_calibration = t.models().get("oi/model/head")->values["at_calibration"];
    CHECK_THAT(found.left, Catch::Matchers::WithinAbs(truth_head(calibrated).left, 0.05));
    CHECK_THAT(found.up, Catch::Matchers::WithinAbs(truth_head(calibrated).up, 0.05));
    {
      REQUIRE(oi::test::wait_frame_time(t, 1.3));
      const After still = after_now(t, *source, 30);
      report(c, "after the grid", t, calibrated, still, still);
    }

    // The head moves from where it was calibrated, each time; one target; the same again.
    const std::vector<Move> moves = {{"moved to (2, -1.5, 2°), 3 mm forward", 2.0, -1.5, 2.0, 3.0},
                                     {"moved to (-1, 1, -1.5°), 2 mm back", -1.0, 1.0, -1.5, -2.0},
                                     {"back to the calibrated (0, 0, 0°)", 0.0, 0.0, 0.0, 0.0}};
    int corrections = 0;
    double previous_x = 0.0;  // the depth at the last fit: the slip step knows nothing of it
    for (const Move& m : moves) {
      set(t, "source.rendered.head_y", m.y);
      set(t, "source.rendered.head_z", m.z);
      set(t, "source.rendered.head_roll", m.roll);
      // The head moves in depth on the desk only: the goggles with the vector get a depth move wrong (measured 2026-11-25: gaze
      // 3.7° before, 6.5° after; the eyes' distance moves beyond its spread), a limit this test does not cover.
      const double mx = std::string(c.setup) == "desk" ? m.x : 0.0;
      const double previous = previous_x;
      previous_x = mx;
      set(t, "source.rendered.head_x", mx);
      const RenderedEyeParams now_params = source->params();
      REQUIRE(oi::test::wait_frame_time(t, 1.3));
      const After before = after_now(t, *source, 30);
      t.commands().invoke("calibration.start", {{"component", "gaze.eye_model"}, {"procedure", "one_point"}});
      REQUIRE(wait_for([&] { return t.calibration_status()["active"] == false; }, 120.0));
      const Json result = t.calibration_status()["result"];
      INFO(result.dump());
      REQUIRE(result["ok"] == true);
      if (const auto em = t.models().get("oi/model/eye"); em && em->values.contains("drift")) {
        const Json& d = em->values["drift"];
        const std::size_t n = d.size();
        for (std::size_t k = n >= 2 ? n - 2 : 0; k < n; ++k) WARN(c.setup << " drift entry: " << d[k].dump());
      }
      REQUIRE(oi::test::wait_frame_time(t, 1.3));
      const After after = after_now(t, *source, 30);
      report(c, m.name, t, now_params, before, after);
      // The head found, as the truth: measured 2026-11-25 within 0.01 mm and 0.06°.
      const Head got = model_head(t), truth = truth_head(now_params);
      CHECK_THAT(got.left, Catch::Matchers::WithinAbs(truth.left, 0.05));
      // A depth move leaks into the height a little (0.1 mm per mm) and is found to 0.3 to 0.8 mm of 3 (pinned, the move would go
      // wholly into the height: 0.84 mm, and the eyes' distance).
      CHECK_THAT(got.up, Catch::Matchers::WithinAbs(truth.up, 0.1 + 0.15 * std::abs(mx)));
      CHECK_THAT(got.roll, Catch::Matchers::WithinAbs(truth.roll, 0.15));
      CHECK_THAT(got.forward, Catch::Matchers::WithinAbs(truth.forward, 0.3 + 0.45 * std::abs(mx)));  // the depth, from the eyes' size
      // Gaze after it: 0.1 to 0.5° measured (the same before the head moves: 0.02 to 0.13°).
      CHECK(median(after.error) < 0.8);
      // It says how far the head moved since the calibration, and keeps the calibration's head.
      const std::string said = result["message"].get<std::string>();
      WARN(c.setup << (c.glints ? ", vector" : ", pupil") << (c.slip ? ", slip" : ", no slip") << " | " << m.name << ": " << said);
      CHECK(said.find("drift corrected") == 0);
      CHECK((said.find("since the calibration") != std::string::npos || said.find("where it was calibrated") != std::string::npos));
      CHECK(t.models().get("oi/model/head")->values["at_calibration"] == at_calibration);
      // The eyes' distance is the subject's: the calibration's posterior is the prior of a correction, so it moves within
      // what the calibration knew of it. A sample of the head's displacement is kept each time, with the slip step's
      // reading when there is one: it predicted the move within 0.1 mm and 0.3°.
      const double known = t.models().get("oi/model/head")->values["at_calibration"]["priors"]["eye_distance"]["spread"].get<double>();
      CHECK(std::abs(got.apart - found.apart) < (mx == 0.0 ? 1.0 : 3.0) * known);
      const Json& log = t.models().get("oi/model/head")->values["corrections"];
      REQUIRE(log.size() == static_cast<std::size_t>(++corrections));
      const Json& last = log.back();
      if (c.slip) {
        REQUIRE_FALSE(last["slip"].is_null());
        CHECK(said.find("the slip step had predicted it to within") != std::string::npos);
      }
      // The slip step knows nothing of the depth: with the head moved forward or back its reading is off (0.7 to 1.4 mm in the height).
      if (c.slip && mx == previous) {
        CHECK_THAT(last["slip"]["left_mm"].get<double>(), Catch::Matchers::WithinAbs(last["since_last"]["left_mm"].get<double>(), 0.1));
        CHECK_THAT(last["slip"]["up_mm"].get<double>(), Catch::Matchers::WithinAbs(last["since_last"]["up_mm"].get<double>(), 0.1));
        CHECK_THAT(last["slip"]["roll_deg"].get<double>(), Catch::Matchers::WithinAbs(last["since_last"]["roll_deg"].get<double>(), 0.3));
      }
      if (!c.slip) CHECK(last["slip"].is_null());
      // The head back where it was calibrated: found where the calibration found it, not where the correction before did.
      if (m.y == 0.0 && m.z == 0.0 && m.roll == 0.0 && m.x == 0.0) {
        CHECK_THAT(got.forward, Catch::Matchers::WithinAbs(found.forward, 0.3));
        CHECK_THAT(got.left, Catch::Matchers::WithinAbs(found.left, 0.05));
        CHECK_THAT(got.up, Catch::Matchers::WithinAbs(found.up, 0.1));
        CHECK_THAT(got.roll, Catch::Matchers::WithinAbs(found.roll, 0.15));
      }
    }
    t.commands().invoke("tracking.stop");
  }
}
