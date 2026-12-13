// Debug images (PLUGINS-SPEC 10): made only while debug mode is on and someone looks at one, on
// this computer only; oi.torsion.iris's iris as it reads it.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <functional>
#include <thread>

#include "openiris/component_catalog.hpp"
#include "openiris/debug_image.hpp"
#include "openiris/iris_pattern.hpp"
#include "openiris/tracker.hpp"
#include "openiris/video_source.hpp"

using namespace oi;
namespace fs = std::filesystem;

namespace {

double g_clock = 0;  // the test's clock, s
double test_clock() { return g_clock; }

bool wait_for(const std::function<bool()>& done, double seconds) {
  const auto end = std::chrono::steady_clock::now() + std::chrono::duration<double>(seconds);
  while (!done() && std::chrono::steady_clock::now() < end) std::this_thread::sleep_for(std::chrono::milliseconds(5));
  return done();
}

}  // namespace

TEST_CASE("debug images: made only while looked at, the newest handed out") {
  g_clock = 100;
  DebugImages board(&test_clock);
  const int a = board.add(0, "oi.torsion.iris", {.id = "gray", .title = "Gray"});
  const int b = board.add(1, "oi.torsion.iris", {.id = "gray", .title = "Gray"});
  REQUIRE(board.size() == 2);

  // Nobody looked: no buffer, nothing to see.
  CHECK(board.take(a) == nullptr);
  board.publish(a, 1);
  CHECK(board.look(0, "oi.torsion.iris", "gray") == nullptr);  // and now it's looked at
  CHECK(board.look(0, "oi.torsion.iris", "other") == nullptr);
  CHECK(board.look(2, "oi.torsion.iris", "gray") == nullptr);

  // Looked at: a buffer each frame; only one the step made is shown.
  DebugImage* d = board.take(a);
  REQUIRE(d);
  CHECK(board.take(b) == nullptr);  // the other view's isn't looked at
  d->resize(4, 2);
  std::fill(d->pixels.begin(), d->pixels.end(), 1.0f);
  board.publish(a, 7);  // not made: not shown
  CHECK(board.look(0, "oi.torsion.iris", "gray") == nullptr);
  d = board.take(a);
  REQUIRE(d);
  d->resize(4, 2);
  std::fill(d->pixels.begin(), d->pixels.end(), 2.0f);
  d->made = true;
  board.publish(a, 8);
  const auto first = board.look(0, "oi.torsion.iris", "gray");
  REQUIRE(first);
  CHECK(first->frame_number == 8);
  CHECK(first->width == 4);
  CHECK(first->pixels[0] == 2.0f);

  // The one held isn't written over: the step gets another buffer.
  d = board.take(a);
  REQUIRE(d);
  CHECK(d != first.get());
  d->resize(4, 2);
  std::fill(d->pixels.begin(), d->pixels.end(), 3.0f);
  d->made = true;
  board.publish(a, 9);
  CHECK(first->pixels[0] == 2.0f);
  const auto second = board.look(0, "oi.torsion.iris", "gray");
  REQUIRE(second);
  CHECK(second->frame_number == 9);
  CHECK(second->serial > first->serial);

  // Not looked at for longer than kLookedWithin: no more buffers.
  g_clock += DebugImages::kLookedWithin * 0.9;
  CHECK(board.take(a) != nullptr);
  board.publish(a, 10);
  g_clock += DebugImages::kLookedWithin * 0.2;
  CHECK(board.take(a) == nullptr);
  CHECK(board.take(a) == nullptr);

  // Looked at again, then debug mode turned off: none from the next frame.
  (void)board.look(0, "oi.torsion.iris", "gray");
  CHECK(board.take(a) != nullptr);
  board.publish(a, 11);
  board.forget();
  CHECK(board.take(a) == nullptr);
}

TEST_CASE("debug images: oi.torsion.iris declares the iris as it reads it") {
  const Json found = describe_components("oi.torsion.iris");
  REQUIRE(found.size() == 1);
  REQUIRE(found[0].contains("debug_images"));
  const Json& images = found[0]["debug_images"];
  REQUIRE(images.size() == 3);
  CHECK(images[0]["id"] == "gray");
  CHECK(images[0]["white"] == 255.0);
  CHECK(images[0]["stretch"] == true);  // the iris's gray levels are faint
  CHECK(images[1]["id"] == "pattern");
  CHECK(images[1]["white"] == IrisPattern::kClip);
  CHECK(images[2]["id"] == "reference");
  for (const auto& i : images) {
    CHECK_FALSE(i.value("title", "").empty());
    CHECK_FALSE(i.value("help", "").empty());
  }
}

TEST_CASE("debug images: debug mode is this computer's, not a profile's") {
  Tracker t;
  const int at = t.settings().index_of(kDebugMode);
  REQUIRE(at >= 0);
  CHECK(std::get<bool>(t.settings().snapshot()->value(at)) == false);
  t.load_profile("Realistic synthetic eyes, one camera per eye");
  t.commands().invoke("settings.set", {{"path", kDebugMode}, {"value", true}});
  // Not a change to the profile, and loading one leaves it as it is.
  const auto changes = t.unsaved_changes();
  CHECK(std::find(changes.begin(), changes.end(), std::string(kDebugMode)) == changes.end());
  t.load_profile("Realistic synthetic eyes, one camera per eye");
  CHECK(std::get<bool>(t.settings().snapshot()->value(at)) == true);
}

// On the demo videos with their calibration (the Torsion video profile): oi.torsion.iris's images, made
// once looked at, only in debug mode.
TEST_CASE("debug images: torsion's iris on the demo videos") {
  const auto files = find_sample_videos();
  if (!video_files_supported() || files.size() != 2) SKIP("needs OpenCV and the sample videos");
  if (!fs::exists(fs::path(files[0]).parent_path() / "JorgeOneTarget.json")) SKIP("needs the demo videos' calibration");
  Tracker t;
  REQUIRE(t.load_profile("Torsion video").empty());
  t.commands().invoke("playback.videos", {{"files", files}, {"loop", true}});
  t.start(Pacing::RealTime);
  const int view = 0;
  REQUIRE(wait_for([&] { return static_cast<bool>(t.latest_display().sample); }, 30.0));

  // Debug mode off: nothing, however long it's asked for.
  for (int i = 0; i < 20; ++i) {
    CHECK(t.debug_image(view, "oi.torsion.iris", "gray") == nullptr);
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  t.commands().invoke("settings.set", {{"path", kDebugMode}, {"value", true}});
  // Nothing made before anyone looked; then, looked at, it comes.
  CHECK(t.debug_image(view, "oi.torsion.iris", "gray") == nullptr);
  std::shared_ptr<const DebugImage> gray, pattern, reference;
  REQUIRE(wait_for(
      [&] {
        gray = t.debug_image(view, "oi.torsion.iris", "gray");
        pattern = t.debug_image(view, "oi.torsion.iris", "pattern");
        reference = t.debug_image(view, "oi.torsion.iris", "reference");
        return gray && pattern && reference;
      },
      20.0));
  const Eye eye = t.latest_display().sample->layout().view_eye(view);
  t.stop();
  const auto rings = static_cast<int>(std::get<std::int64_t>(t.settings().snapshot()->value(t.settings().index_of("pipeline.torsion.iris.rings"))));
  for (const auto* d : {gray.get(), pattern.get(), reference.get()}) {
    CHECK(d->height == rings);
    CHECK(d->width == 360);  // a sample a degree
    CHECK(d->row_height > 1);  // a ring's band is taller than a degree around it is wide
    CHECK(d->frame_number > 0);
  }
  // The gray as read (lashes, shadow and glints left out), and the pattern as compared, clipped.
  int seen = 0;
  for (const float x : gray->pixels) {
    if (!std::isfinite(x)) continue;
    ++seen;
    CHECK((x > 6 && x < 235));
  }
  CHECK(seen > static_cast<int>(gray->pixels.size()) / 2);
  for (const float x : pattern->pixels) {
    if (std::isfinite(x)) CHECK(std::abs(x) <= IrisPattern::kClip);
  }
  // The reference's is the model's pattern.
  const auto held = t.models().get("oi/torsion/reference");
  REQUIRE(held);
  const Json& model = held->values[to_string(eye)];
  for (std::size_t i = 0; i < reference->pixels.size(); i += 37) {
    if (model["pattern"][i].is_number()) CHECK(std::abs(reference->pixels[i] - model["pattern"][i].get<float>()) < 1e-6f);
    else CHECK_FALSE(std::isfinite(reference->pixels[i]));
  }
  // Debug mode off: none handed out.
  t.commands().invoke("settings.set", {{"path", kDebugMode}, {"value", false}});
  CHECK(t.debug_image(view, "oi.torsion.iris", "gray") == nullptr);
}

// On the rendered eyes (the realistic synthetic eyes' profile), calibrated as a person would: one
// target, which places the eye model and, there being none, sets the torsion reference. The calibrations are saved under a folder of
// the system's temporary files (openiris2-debug-images), to load in the app.
TEST_CASE("debug images: torsion's iris on the rendered eyes", "[rendered]") {
  Tracker t;
  REQUIRE(t.load_profile("Realistic synthetic eyes, one camera per eye").empty());
  auto& set = t.settings();
  REQUIRE(set.set("source.cameras.rendered.motion", 0.0).empty());   // still, looking straight ahead
  REQUIRE(set.set("source.cameras.rendered.torsion", 0.0).empty());  // no torsion, for the reference
  REQUIRE(set.set("source.cameras.rendered.frame_rate", 30.0).empty());
  const fs::path folder = fs::temp_directory_path() / "openiris2-debug-images";
  fs::remove_all(folder);
  REQUIRE(set.set("recording.folder", folder.string()).empty());
  REQUIRE(set.set(kDebugMode, true).empty());
  t.commands().invoke("tracking.start", {{"pacing", "as_fast_as_possible"}});
  REQUIRE(wait_for([&] { return t.stats().live_processed > 30; }, 20.0));
  const int view = t.latest_display().sample->layout().view_of(Eye::Right);
  REQUIRE(view >= 0);
  // No eye model: the iris isn't read, so nothing is made, however long it's looked at.
  for (int i = 0; i < 20; ++i) {
    CHECK(t.debug_image(view, "oi.torsion.iris", "gray") == nullptr);
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  auto run = [&](const char* component, const char* procedure) {
    t.commands().invoke("calibration.start", {{"component", component}, {"procedure", procedure}});
    REQUIRE(wait_for([&] { return t.calibration_status()["active"] == false; }, 30.0));
    INFO(t.calibration_status()["result"].dump());
    REQUIRE(t.calibration_status()["result"]["ok"] == true);
  };
  run("oi.gaze.eye_model", "one_point");  // the eye model, and with it the torsion reference (none yet)
  std::shared_ptr<const DebugImage> gray, pattern, reference;
  REQUIRE(wait_for(
      [&] {
        gray = t.debug_image(view, "oi.torsion.iris", "gray");
        pattern = t.debug_image(view, "oi.torsion.iris", "pattern");
        reference = t.debug_image(view, "oi.torsion.iris", "reference");
        return gray && pattern && reference;
      },
      20.0));
  t.stop();
  for (const auto* d : {gray.get(), pattern.get(), reference.get()}) {
    CHECK(d->width == 360);
    CHECK(d->row_height > 1);
  }
  // The rendered eye looks straight at the camera, lids wide: nearly all the band is seen.
  const auto seen = std::count_if(gray->pixels.begin(), gray->pixels.end(), [](float x) { return std::isfinite(x); });
  CHECK(static_cast<double>(seen) > 0.8 * static_cast<double>(gray->pixels.size()));
}
