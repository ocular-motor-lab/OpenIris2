// The webcam plugin's MediaPipe part: the One Euro filter, the head pose, and the MediaPipe
// networks on a real face when one is available. The stages come from the loaded module, as in the
// programs; the plugin's pieces (FaceFinder, head_pose) are linked into the tests.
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
#include "face.hpp"
#include "openiris/plugin_loader.hpp"
#include "openiris/euler.hpp"
#include "openiris/pipeline.hpp"
#include "openiris/profiles.hpp"
#include "openiris/tracker.hpp"
#include "openiris/video_source.hpp"

using namespace oi;
using Catch::Approx;
namespace fs = std::filesystem;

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
  // The image's center is ((w - 1) / 2, (h - 1) / 2), as everywhere (pixel centers at integers, SPEC 9.1): a frontal face's outer eye corners,
  // ±45 mm and level with the axis, are symmetric about it.
  REQUIRE((ahead[2].x + ahead[3].x) / 2 == Approx((w - 1) / 2.0).margin(1e-9));
  REQUIRE(ahead[2].y == Approx((h - 1) / 2.0).margin(1e-9));
  const auto up = project_head({Status::Good, 0, 15, 0, 0, 0, 600}, w, h, fov);
  REQUIRE(up[0].y - up[2].y < ahead[0].y - ahead[2].y);

}

namespace {
// A photo of a face: OPENIRIS_FACE_IMAGE, or the webcam screenshot of the OpenIris user manual
// (its face window), in the OpenIris checkout beside this one.
GrayImage face_image() {
  if (const char* env = std::getenv("OPENIRIS_FACE_IMAGE")) return read_gray_image(env);
  const fs::path shot = fs::path(OPENIRIS_SOURCE_DIR).parent_path() / "OpenIris/docs/images/user-manual/webcam-tracking.jpg";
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
  set.face_cameras = 1;  // camera 0 sees the face
  set.set_views(std::vector<EyeRegion>{{.camera = 0, .eye = Eye::Left}, {.camera = 0, .eye = Eye::Right}});

  load_plugins();
  Settings settings;
  auto face = FrameSetStageRegistry::instance().create("webcam.face.mediapipe");
  auto regions = FrameSetStageRegistry::instance().create("webcam.eyes.mediapipe");
  REQUIRE(face);
  REQUIRE(regions);
  REQUIRE(face->views_given() == ViewsGiven::None);  // the face only: the eyes are the next step's
  REQUIRE(regions->views_given() == ViewsGiven::EachEye);
  Declarations source(settings, "source.test.", "source", 0);  // the camera that sees the face
  (void)source.provide<out::ImageFace>();
  Declarations face_declared(settings, "pipeline.webcam.face.mediapipe.", "webcam.face.mediapipe", 1);
  face->declare(face_declared);
  Declarations regions_declared(settings, "pipeline.webcam.eyes.mediapipe.", "webcam.eyes.mediapipe", 2);
  regions->declare(regions_declared);
  std::array<StagePtr, 2> iris{StageRegistry::instance().create("webcam.iris.mediapipe"),
                               StageRegistry::instance().create("webcam.iris.mediapipe")};
  REQUIRE(iris[0]);
  // One instance per view, one declaration (PLUGINS-SPEC 3.10).
  Declarations iris_declared(settings, "pipeline.webcam.iris.mediapipe.", "webcam.iris.mediapipe", 3);
  iris[0]->declare(iris_declared);
  Declarations other(settings, "pipeline.webcam.iris.mediapipe.", "webcam.iris.mediapipe", 3);
  iris[1]->declare(other);
  const auto layout = SampleLayout::build({source.take(), face_declared.take(), regions_declared.take(), iris_declared.take()},
                                          {Eye::Left, Eye::Right});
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

  {
    FrameSetContext context{.set = set, .settings = *snap, .sample = *sample};
    face->process(context);
  }
  REQUIRE(sample->read<out::mediapipe::FaceDetection>().good());
  REQUIRE(sample->read<out::HeadCameraPose>().good());
  REQUIRE_FALSE(set.eye(Eye::Left).corners.set);  // the face step doesn't place the eyes
  {
    FrameSetContext context{.set = set, .settings = *snap, .sample = *sample};
    regions->process(context);
  }
  for (int e = 0; e < 2; ++e) {
    INFO("eye " << e);
    const auto& reg = set.eye(static_cast<Eye>(e));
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

TEST_CASE("the webcam profiles on a face video: MediaPipe gives each eye an image, SaccadeJS one of both") {
  // PLUGINS-SPEC 19.4: the face step finds the face; Eye regions gives each eye its image (the iris
  // step runs on each); SaccadeJS gives one image of both eyes (no eye steps).
  if (find_face_models().empty()) SKIP("face tracking models not found");
  const GrayImage img = face_image();
  if (img.empty()) SKIP("no face photo (set OPENIRIS_FACE_IMAGE)");
  // The photo as a short video: a numbered image sequence plays like one.
  const fs::path dir = fs::temp_directory_path() / ("openiris2-test-face-" + std::to_string(static_cast<long long>(now() * 1e6)));
  fs::create_directories(dir);
  for (int i = 0; i < 30; ++i) {
    char name[32];
    std::snprintf(name, sizeof name, "face_%03d.pgm", i);
    std::FILE* out = std::fopen((dir / name).string().c_str(), "wb");
    REQUIRE(out);
    std::fprintf(out, "P5\n%d %d\n255\n", img.width, img.height);
    std::fwrite(img.pixels.data(), 1, img.pixels.size(), out);
    std::fclose(out);
  }
  const std::string video = (dir / "face_%03d.pgm").string();
  auto track = [&](Tracker& t) {
    t.commands().invoke("playback.videos", {{"files", {video}}});
    t.commands().invoke("tracking.start");
    SampleRef s;
    const double end = now() + 20;
    while (now() < end) {
      s = t.latest_sample();
      if (s && s->read<out::mediapipe::FaceLandmarks>().good()) break;
      std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    t.commands().invoke("tracking.stop");
    return s;
  };
  {
    Tracker t;
    REQUIRE(t.load_profile("Webcam (MediaPipe)").empty());
    const auto views = t.views();
    REQUIRE(views.size() == 2);
    REQUIRE((!views[0].both && views[0].eye == Eye::Left && !views[1].both && views[1].eye == Eye::Right));
    const auto s = track(t);
    REQUIRE(s);
    REQUIRE(s->layout().view_count() == 2);
    for (int v = 0; v < 2; ++v) {
      INFO("view " << v);
      REQUIRE(s->info.views[static_cast<std::size_t>(v)].corners.set);  // placed by Eye regions
      REQUIRE(s->read<out::IrisCenter>(v).good());                      // measured in it
    }
  }
  if (FrameSetStageRegistry::instance().create("webcam.eyes.saccadejs")) {
    Tracker t;
    REQUIRE(t.load_profile("Webcam (SaccadeJS)").empty());
    const auto views = t.views();
    REQUIRE(views.size() == 1);
    REQUIRE(views[0].both);
    const auto s = track(t);
    REQUIRE(s);
    REQUIRE(s->layout().view_count() == 0);  // no eye outputs: the eyes aren't split
    const ViewInfo& strip = s->info.views[0];
    REQUIRE(strip.tracked);
    REQUIRE(strip.region.width > 2 * strip.region.height);  // across both eyes
    REQUIRE(s->read<out::EyesEmbedding>().good());
  }
  std::error_code ec;
  fs::remove_all(dir, ec);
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
