// Face tracking (webcams): the geometry, the head pose, frame-set stages in the engine, and the
// MediaPipe networks on a real face when one is available.
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <thread>

#include "openiris/app_folders.hpp"
#include "openiris/clock.hpp"
#include "openiris/face.hpp"
#include "openiris/head_angles.hpp"
#include "openiris/pipeline.hpp"
#include "openiris/profiles.hpp"
#include "openiris/tracker.hpp"
#include "openiris/video_source.hpp"

using namespace oi;
using Catch::Approx;
namespace fs = std::filesystem;

TEST_CASE("a rotated square maps its resampled pixels onto the image") {
  const RotatedSquare level{100, 50, 64, 0};
  // The middle of a 64-pixel image (31.5, 31.5) is the square's center.
  auto c = level.to_image({31.5, 31.5}, 64);
  REQUIRE(c.x == Approx(100));
  REQUIRE(c.y == Approx(50));
  // One resampled pixel is size / pixels image pixels.
  auto p = level.to_image({0, 0}, 32);
  REQUIRE(p.x == Approx(100 - 2 * 15.5));
  REQUIRE(p.y == Approx(50 - 2 * 15.5));
  REQUIRE(level.bounding_box() == Rect{68, 18, 64, 64});

  // Turned a quarter: +u in the resampled image goes down (+y) in the image.
  const RotatedSquare turned{100, 50, 64, 3.14159265358979 / 2};
  auto a = turned.to_image({31.5, 31.5}, 64);
  auto b = turned.to_image({41.5, 31.5}, 64);
  REQUIRE(b.x - a.x == Approx(0).margin(1e-9));
  REQUIRE(b.y - a.y == Approx(10));
  // At 45 degrees the bounding box is √2 times larger.
  const Rect box = RotatedSquare{0, 0, 100, 3.14159265358979 / 4}.bounding_box();
  REQUIRE(box.width == 142);
}

TEST_CASE("the One Euro filter removes jitter but follows movements") {
  OneEuroFilter f(1.0, 0.5);
  f.reset(10, 0);
  // A still signal with jitter: the output varies much less than the input.
  double lo = 1e9, hi = -1e9;
  for (int i = 1; i < 300; ++i) {
    const double v = f.filter(10 + (i % 2 ? 1 : -1), i / 30.0);
    if (i > 30) {
      lo = std::min(lo, v);
      hi = std::max(hi, v);
    }
  }
  REQUIRE(hi - lo < 0.5);
  // A step: it gets there within a fraction of a second.
  double v = 0;
  for (int i = 300; i < 315; ++i) v = f.filter(50, i / 30.0);
  REQUIRE(v == Approx(50).margin(1));
}

TEST_CASE("head pose: the generic face projected at a known pose comes back") {
  if (!face_tracking_supported()) SKIP("this build has no face tracking (OpenCV without dnn/calib3d)");
  const int w = 1280, h = 720;
  const double fov = 65;
  for (const auto& truth : {HeadMeasure{Status::Good, 0, 0, 0, 0, 0, 600},
                            HeadMeasure{Status::Good, 20, 0, 0, 30, -20, 550},
                            HeadMeasure{Status::Good, -15, 10, 5, -50, 40, 700},
                            HeadMeasure{Status::Good, 5, -12, -8, 0, 0, 450}}) {
    INFO("yaw " << truth.yaw << " pitch " << truth.pitch << " roll " << truth.roll);
    const HeadMeasure m = head_pose(project_head(truth, w, h, fov), w, h, fov);
    REQUIRE(m.good());
    REQUIRE(m.yaw == Approx(truth.yaw).margin(0.1));
    REQUIRE(m.pitch == Approx(truth.pitch).margin(0.1));
    REQUIRE(m.roll == Approx(truth.roll).margin(0.1));
    REQUIRE(m.x == Approx(truth.x).margin(0.5));
    REQUIRE(m.y == Approx(truth.y).margin(0.5));
    REQUIRE(m.z == Approx(truth.z).margin(0.5));
  }
  // Signs. Turning toward the subject's right: the right side of the face turns away, so in the
  // image (the camera faces the subject: their right is on the left) the right eye's outer corner
  // comes closer to the nose. Chin up: the nose tip rises toward the eyes.
  const auto ahead = project_head({Status::Good, 0, 0, 0, 0, 0, 600}, w, h, fov);
  const auto right = project_head({Status::Good, 20, 0, 0, 0, 0, 600}, w, h, fov);
  REQUIRE(ahead[2].x < ahead[0].x);
  REQUIRE(right[0].x - right[2].x < ahead[0].x - ahead[2].x);
  const auto up = project_head({Status::Good, 0, 15, 0, 0, 0, 600}, w, h, fov);
  REQUIRE(up[0].y - up[2].y < ahead[0].y - ahead[2].y);

}

namespace {

// A frame-set stage for tests: says where the eyes are, measures a head and part of each eye.
class MoveEyesStage : public FrameSetStage {
 public:
  [[nodiscard]] std::string name() const override { return "test.move_eyes"; }
  void declare(Declarations& d) override {
    d.describe("Move eyes (tests)", "Moves the left eye's region; measures a head and each eye's iris.", "For tests.");
    head_ = d.provide<out::HeadOrientation>();
    iris_ = d.provide<out::IrisCenter>();
  }
  void reset() override { ++resets; }
  void process(FrameSet& set, const SettingsSnapshot&, SampleBlock& s) override {
    set.eyes[0].region = Rect{8, 8, 120, 100};
    s.write(head_, 0, Status::Good).euler = head_euler_from_ypr(12, 0, 0);
    s.set(iris_, s.layout().view_of(Eye::Left), {.center = {5, kNaN}}, Status::Good);
    s.set(iris_, s.layout().view_of(Eye::Right), {.center = {7, kNaN}}, Status::Good);
  }
  static inline int resets = 0;

 private:
  Out<out::HeadOrientation> head_;
  Out<out::IrisCenter> iris_;
};

bool wait_for(const std::function<bool()>& done, double seconds) {
  const double end = now() + seconds;
  while (now() < end) {
    if (done()) return true;
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  return done();
}

}  // namespace

TEST_CASE("frame-set stages run before the eyes, can move them, and their measures are kept") {
  FrameSetStageRegistry::instance().add({"test.move_eyes", "test", [] { return std::make_unique<MoveEyesStage>(); }});
  Tracker t;
  REQUIRE_THROWS_AS(t.commands().invoke("pipeline.frameset", {{"stages", {"no.such"}}}), CommandError);
  t.commands().invoke("pipeline.frameset", {{"stages", {"test.move_eyes"}}});
  REQUIRE(t.pipeline_config()["frameset"] == Json{"test.move_eyes"});
  REQUIRE(t.commands().invoke("pipeline.list")["available"].contains("frameset"));
  REQUIRE_THROWS_AS(t.set_pipeline_stage("frameset", "test.move_eyes"), CommandError);

  const int resets = MoveEyesStage::resets;
  t.settings().set("source.synthetic.frame_rate", 200.0);
  t.commands().invoke("tracking.start");
  REQUIRE(MoveEyesStage::resets > resets);
  REQUIRE_THROWS_AS(t.commands().invoke("pipeline.frameset", {{"stages", Json::array()}}), CommandError);
  REQUIRE(wait_for([&] { return t.stats().live_processed > 20; }, 10));
  const auto s = t.latest_sample();
  t.commands().invoke("tracking.stop");
  REQUIRE(s);
  const auto head = s->read<out::HeadOrientation>();
  REQUIRE(head.good());
  double yaw = 0, pitch = 0, roll = 0;
  ypr_from_head_euler(head->euler, yaw, pitch, roll);
  REQUIRE(yaw == 12);
  REQUIRE(s->view_info(Eye::Left)->region == Rect{8, 8, 120, 100});
  REQUIRE(s->read<out::IrisCenter>(Eye::Left)->center.x == 5);
  REQUIRE(s->read<out::IrisCenter>(Eye::Right)->center.x == 7);
  REQUIRE(s->read<out::PupilCenter>(Eye::Right).good());  // the eye pipelines still ran
  REQUIRE(s->view_info(Eye::Right)->region.width > 0);

  t.commands().invoke("pipeline.frameset", {{"stages", Json::array()}});
  REQUIRE_FALSE(t.pipeline_config().contains("frameset"));
}

TEST_CASE("a profile's frame-set stages are a list of names") {
  Json p = {{"openiris2_profile", 1}, {"name", "x"}, {"pipeline", {{"frameset", {"face.mediapipe"}}}}};
  REQUIRE(validate_profile(p).empty());
  p["pipeline"]["frameset"] = "face.mediapipe";
  REQUIRE_FALSE(validate_profile(p).empty());
  p["pipeline"] = {{"pupil", Json::array()}};
  REQUIRE_FALSE(validate_profile(p).empty());
}

TEST_CASE("a camera that sees the face tracks both eyes in the whole image") {
  Tracker t;
  REQUIRE(t.settings().set("cameras.0.sees", std::string("face")).empty());
  REQUIRE(t.settings().set("cameras.1.sees", std::string("nothing")).empty());
  const auto m = t.eye_mapping();
  REQUIRE(m[0].camera == 0);
  REQUIRE(m[1].camera == 0);
  REQUIRE(m[0].region.empty());  // a face stage finds the eyes in every frame
  REQUIRE(m[1].region.empty());
}

namespace {
// A photo of a face: OPENIRIS_FACE_IMAGE, or the webcam screenshot of the OpenIris user manual
// (its face window), on the developer's machine.
GrayImage face_image() {
  if (const char* env = std::getenv("OPENIRIS_FACE_IMAGE")) return read_gray_image(env);
  const char* home = std::getenv("HOME");
  if (!home) return {};
  const fs::path shot = fs::path(home) / "Documents/GitHub/OpenIris/docs/images/user-manual/webcam-tracking.jpg";
  GrayImage full = read_gray_image(shot.string());
  if (full.empty() || full.width < 1397 || full.height < 956) return {};
  GrayImage face;  // the "Webcam face" window
  face.width = 640;
  face.height = 360;
  face.pixels.resize(640 * 360);
  for (int y = 0; y < 360; ++y) {
    std::copy_n(full.pixels.begin() + (596 + y) * full.width + 757, 640, face.pixels.begin() + y * 640);
  }
  return face;
}
}  // namespace

TEST_CASE("MediaPipe networks find the face, eyes, irises and head in a photo") {
  if (!face_tracking_supported()) SKIP("this build has no face tracking (OpenCV without dnn/calib3d)");
  if (find_face_models().empty()) SKIP("face tracking models not found");
  const GrayImage img = face_image();
  if (img.empty()) SKIP("no face photo (set OPENIRIS_FACE_IMAGE)");
  FaceFinder finder;
  FaceFinding r;
  double mesh = 0, iris = 0, detect = 0;
  constexpr int kRuns = 10;
  for (int i = 0; i < kRuns; ++i) {
    r = finder.find(img.pixels.data(), img.width, img.height, img.width);
    REQUIRE(r.found);
    if (i == 0) detect = r.detect_ms;
    if (i > 0) {
      mesh += r.mesh_ms / (kRuns - 1);
      iris += r.iris_ms / (kRuns - 1);
    }
  }
  std::fprintf(stderr, "[face timing] %dx%d: detector %.1f ms (first frame), mesh %.1f ms, irises %.1f ms\n",
               img.width, img.height, detect, mesh, iris);
  REQUIRE(r.score > 0.9);
  REQUIRE(r.mesh.size() == 468);
  // The subject's left eye is on the right of the image, the right eye on the left.
  const auto& left = r.iris[0];
  const auto& right = r.iris[1];
  REQUIRE(left.good());
  REQUIRE(right.good());
  REQUIRE(left.cx > right.cx);
  REQUIRE(std::abs(left.cy - right.cy) < 10);
  REQUIRE(left.radius > 2);
  REQUIRE(left.radius < 15);
  for (const auto& lids : r.eyelids) {
    REQUIRE(lids.count == kMaxEyelidPoints);
    REQUIRE(lids.opening / lids.width > 0.15);  // open eyes
    REQUIRE(lids.opening / lids.width < 0.6);
  }
  // The iris is inside the eye opening.
  const auto& l = r.eyelids[0];
  REQUIRE(left.cx > std::min(l.outline[0], l.outline[16]));
  REQUIRE(left.cx < std::max(l.outline[0], l.outline[16]));
  REQUIRE(r.head.good());
  REQUIRE(std::abs(r.head.yaw) < 35);
  REQUIRE(std::abs(r.head.roll) < 15);
  REQUIRE(r.head.z > 250);
  REQUIRE(r.head.z < 1200);

  // A blank image has no face.
  const std::vector<std::uint8_t> blank(640 * 360, 128);
  FaceFinder other;
  REQUIRE_FALSE(other.find(blank.data(), 640, 360, 640).found);
}

TEST_CASE("the webcam stages: the face stage gives each eye's region as corners, the iris stage measures in it") {
  if (!face_tracking_supported()) SKIP("this build has no face tracking (OpenCV without dnn/calib3d)");
  if (find_face_models().empty()) SKIP("face tracking models not found");
  const GrayImage img = face_image();
  if (img.empty()) SKIP("no face photo (set OPENIRIS_FACE_IMAGE)");
  // The same photo found without the tracker, for comparison.
  FaceFinder finder;
  const FaceFinding ref = finder.find(img.pixels.data(), img.width, img.height, img.width);
  REQUIRE(ref.found);

  // A frame from a sensor ROI that doesn't start at 0: results come in full-sensor coordinates.
  constexpr int kOx = 100, kOy = 40;
  FramePool pool(1, img.width, img.height);
  FrameRef f = pool.acquire();
  f.writable()->resize(img.width, img.height);
  for (int y = 0; y < img.height; ++y) std::copy_n(img.pixels.begin() + y * img.width, img.width, f.writable()->mutable_row(y));
  f.writable()->mutable_info().roi = Rect{kOx, kOy, img.width, img.height};
  FrameSet set;
  set.camera_count = 1;
  set.frames[0] = f;
  set.eyes[0].camera = set.eyes[1].camera = 0;

  register_builtin_stages();
  Settings settings;
  auto face = FrameSetStageRegistry::instance().create("face.mediapipe");
  REQUIRE(face);
  Declarations face_declared(settings, "pipeline.face.mediapipe.", "face.mediapipe", 0);
  face->declare(face_declared);
  std::array<StagePtr, 2> iris{StageRegistry::instance().create("iris.mediapipe"),
                               StageRegistry::instance().create("iris.mediapipe")};
  REQUIRE(iris[0]);
  REQUIRE(iris[0]->slot() == Slot::Iris);
  // One instance per view, one declaration (PLUGINS-SPEC 3.10).
  Declarations iris_declared(settings, slot_prefix(Slot::Iris), "iris.mediapipe", 1);
  iris[0]->declare(iris_declared);
  Declarations other(settings, slot_prefix(Slot::Iris), "iris.mediapipe", 1);
  iris[1]->declare(other);
  const auto layout = SampleLayout::build({face_declared.take(), iris_declared.take()}, {Eye::Left, Eye::Right});
  const auto snap = settings.snapshot();
  auto sample = SampleBlock::make(layout);

  // Without a region given as corners (and before the face stage looked), the iris stage does
  // nothing.
  {
    const EyeImage image{f.get(), Eye::Left, {}, {}};
    ViewContext v{image, 0, *snap, *sample, sample->info.views[0]};
    iris[0]->process(v);
    REQUIRE(sample->read<out::IrisCenter>(0).status() == Status::NotMeasured);
  }

  face->process(set, *snap, *sample);
  REQUIRE(sample->read<out::FaceDetection>().good());
  REQUIRE(sample->read<out::HeadOrientation>().good());
  for (int e = 0; e < 2; ++e) {
    INFO("eye " << e);
    const auto& reg = set.eyes[static_cast<std::size_t>(e)];
    REQUIRE(reg.corners.set);
    REQUIRE(reg.region == reg.corners.bounding_box());
    // Top-left to top-right runs along the eye, left to right in the image (a level face).
    REQUIRE(reg.corners.x(1) > reg.corners.x(0));
    REQUIRE(std::abs(reg.corners.y(1) - reg.corners.y(0)) < 0.3 * (reg.corners.x(1) - reg.corners.x(0)));
    const int view = layout->view_of(kEyes[static_cast<std::size_t>(e)]);
    const EyeImage image{f.get(), kEyes[static_cast<std::size_t>(e)], reg.region, reg.corners};
    ViewContext v{image, view, *snap, *sample, sample->info.views[static_cast<std::size_t>(view)]};
    iris[static_cast<std::size_t>(e)]->process(v);
    const auto& want = ref.iris[static_cast<std::size_t>(e)];
    const auto c = sample->read<out::IrisCenter>(view);
    REQUIRE(c.good());
    REQUIRE(c->center.x == Approx(want.cx + kOx).margin(0.5));
    REQUIRE(c->center.y == Approx(want.cy + kOy).margin(0.5));
    REQUIRE(sample->read<out::IrisEllipse>(view)->ellipse.major / 2 == Approx(want.radius).margin(0.5));
    REQUIRE(sample->read<out::EyelidsOutline>(view)->outline.count == kMaxEyelidPoints);
    REQUIRE(sample->read<out::PupilCenter>(view)->center.x == c->center.x);  // the iris stands in for the pupil
    // The iris is inside the eye's region.
    REQUIRE(c->center.x > reg.region.x);
    REQUIRE(c->center.x < reg.region.x + reg.region.width);
  }
}

TEST_CASE("the models are looked for next to the program before the source tree") {
  // A copy made with `cmake --install` carries its models (cmake/Package.cmake); a build falls back
  // to the source tree's.
  const fs::path program = program_folder();
  REQUIRE_FALSE(program.empty());
  REQUIRE((fs::exists(program / "openiris_tests") || fs::exists(program / "openiris_tests.exe")));
#if defined(__APPLE__)
  const fs::path installed = program.parent_path() / "Resources" / "models";
#elif defined(_WIN32)
  const fs::path installed = program / "models";
#else
  const fs::path installed = program.parent_path() / "share" / "openiris2" / "models";
#endif
  const auto folders = model_folders();
  const auto at = [&](const fs::path& p) {
    return std::find(folders.begin(), folders.end(), p) - folders.begin();
  };
  REQUIRE(at(installed) < at("models"));
  REQUIRE(at("models") < static_cast<std::ptrdiff_t>(folders.size()));
  if (face_tracking_supported()) REQUIRE(folders.back() == fs::path(OPENIRIS_SOURCE_DIR) / "models");
}
