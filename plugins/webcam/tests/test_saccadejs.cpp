// The webcam plugin's SaccadeJS part: SaccadeJS's eye network, and gaze.embedding on its numbers
// (PLUGINS-SPEC 16), checked against SaccadeJS's own reference data (data/: from jspsych/saccadejs,
// MIT; made with OpenCV in Python, the training pipeline's preprocessing), and end to end on a face
// photo and synthetic embeddings. The plugin's pieces are linked into the tests; the stage and the
// calibration come from the loaded module, as in the programs.
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <random>
#include <vector>

#include <nlohmann/json.hpp>

#include "rig_support.hpp"
#include "openiris/app_folders.hpp"
#include "openiris/calibration.hpp"
#include "openiris/model_files.hpp"
#include "openiris/monitor.hpp"
#include "openiris/outputs.hpp"
#include "openiris/pipeline.hpp"
#include "openiris/plugin_loader.hpp"
#include "openiris/profiles.hpp"
#include "openiris/tracker.hpp"
#include "openiris/video_source.hpp"
#include "saccadejs.hpp"

using namespace oi;
using Catch::Approx;
namespace fs = std::filesystem;
using Json = nlohmann::json;

namespace {

const fs::path kData = fs::path(OPENIRIS_SOURCE_DIR) / "plugins" / "webcam" / "tests" / "data";

// The face stage (the webcam plugin's MediaPipe part) finds the landmarks the strip is cut from.
bool face_stage_ready() {
  load_plugins();
  if (!FrameSetStageRegistry::instance().create("face.mediapipe")) return false;
  for (const auto& folder : model_folders()) {
    std::error_code ec;
    if (fs::exists(folder / "mediapipe" / "face_landmark.onnx", ec)) return true;
  }
  return false;
}

int max_diff(const std::uint8_t* a, const std::vector<std::uint8_t>& b) {
  int m = 0;
  for (std::size_t i = 0; i < b.size(); ++i) m = std::max(m, std::abs(int(a[i]) - int(b[i])));
  return m;
}

Json read_json(const fs::path& p) {
  std::ifstream in(p);
  return Json::parse(in);
}

}  // namespace

TEST_CASE("the strip is prepared exactly as SaccadeJS's training pipeline (its reference images)") {
  if (!video_files_supported()) SKIP("built without OpenCV: can't read the reference images");
  const Json cases = read_json(kData / "cases.json");
  // Resize to 144 x 36, then CLAHE: every case's final image, byte for byte.
  for (const auto& rc : cases["resize_cases"]) {
    const std::string name = rc["name"];
    INFO(name);
    const GrayImage src = read_gray_image((kData / (name + "_src.png")).string());
    const GrayImage want = read_gray_image((kData / (name + "_clahe.png")).string());
    REQUIRE(src.width == rc["w"].get<int>());
    REQUIRE(want.pixels.size() == 144u * 36u);
    std::vector<std::uint8_t> strip(144 * 36);
    saccadejs_prepare(src.pixels.data(), src.width, src.height, src.width, strip.data());
    REQUIRE(max_diff(strip.data(), want.pixels) == 0);
  }

  // CLAHE alone, on sizes that do and don't divide into tiles.
  for (const auto& cc : cases["clahe_cases"]) {
    const std::string name = cc["name"];
    INFO(name);
    const GrayImage src = read_gray_image((kData / (name + "_src.png")).string());
    const GrayImage want = read_gray_image((kData / (name + "_out.png")).string());
    std::vector<std::uint8_t> out(src.pixels.size());
    saccadejs_clahe(src.pixels.data(), src.width, src.height, out.data());
    REQUIRE(max_diff(out.data(), want.pixels) == 0);
  }
  // And the resize alone.
  for (const auto& rc : cases["resize_cases"]) {
    const std::string name = rc["name"];
    INFO(name << " resize");
    const GrayImage src = read_gray_image((kData / (name + "_src.png")).string());
    std::vector<std::uint8_t> out(144 * 36);
    saccadejs_resize(src.pixels.data(), src.width, src.height, src.width, out.data(), 144, 36);
    REQUIRE(max_diff(out.data(), read_gray_image((kData / (name + "_resized.png")).string()).pixels) == 0);
  }

  // The whole pipeline on a frame: gray, the box from the landmarks, the crop, the strip.
  const Json p = cases["pipeline"];
  const int W = p["W"], H = p["H"];
  const GrayImage frame = read_gray_image((kData / "pipe_frame.png").string());
  const GrayImage gray_want = read_gray_image((kData / "pipe_frame_gray.png").string());
  REQUIRE(frame.width == W);
  REQUIRE(max_diff(frame.pixels.data(), gray_want.pixels) == 0);  // BT.601, as the webcam source converts
  std::vector<Point> lm;
  for (const auto& l : p["landmarks"]) lm.push_back({l[0].get<double>() * W, l[1].get<double>() * H});
  int left = 0, top = 0, right = 0, bottom = 0;
  REQUIRE(saccadejs_strip_box(lm.data(), static_cast<int>(lm.size()), W, H, left, top, right, bottom));
  REQUIRE(left == p["bbox"]["left"].get<int>());
  REQUIRE(top == p["bbox"]["top"].get<int>());
  REQUIRE(right == p["bbox"]["right"].get<int>());
  REQUIRE(bottom == p["bbox"]["bottom"].get<int>());
  const GrayImage crop_want = read_gray_image((kData / "pipe_crop_gray.png").string());
  REQUIRE(crop_want.width == right - left);
  std::vector<std::uint8_t> crop;
  for (int yy = top; yy < bottom; ++yy) {
    for (int xx = left; xx < right; ++xx) crop.push_back(frame.pixels[static_cast<std::size_t>(yy * W + xx)]);
  }
  REQUIRE(max_diff(crop.data(), crop_want.pixels) == 0);
  std::vector<std::uint8_t> strip(144 * 36);
  saccadejs_prepare(frame.pixels.data() + top * W + left, right - left, bottom - top, W, strip.data());
  REQUIRE(max_diff(strip.data(), read_gray_image((kData / "pipe_clahe.png").string()).pixels) == 0);

  // Missing or degenerate landmarks give no box.
  std::vector<Point> flat(468, Point{100, 100});
  REQUIRE_FALSE(saccadejs_strip_box(flat.data(), 10, W, H, left, top, right, bottom));
}

TEST_CASE("eyes.saccadejs turns a face photo into 128 numbers and a usability rating") {
  if (!face_stage_ready()) SKIP("no face stage: the webcam plugin or MediaPipe's models are missing");
  const fs::path shot = fs::path(OPENIRIS_SOURCE_DIR).parent_path() / "OpenIris/docs/images/user-manual/webcam-tracking.jpg";
  GrayImage full = read_gray_image(std::getenv("OPENIRIS_FACE_IMAGE") ? std::getenv("OPENIRIS_FACE_IMAGE") : shot.string());
  if (full.empty()) SKIP("no face photo (set OPENIRIS_FACE_IMAGE)");
  GrayImage img = full;
  if (!std::getenv("OPENIRIS_FACE_IMAGE")) {  // the "Webcam face" window of the manual's screenshot
    img.width = 640;
    img.height = 360;
    img.pixels.resize(640 * 360);
    for (int yy = 0; yy < 360; ++yy) std::copy_n(full.pixels.begin() + (596 + yy) * full.width + 757, 640, img.pixels.begin() + yy * 640);
  }
  FramePool pool(1, img.width, img.height);
  FrameRef f = pool.acquire();
  f.writable()->resize(img.width, img.height);
  for (int yy = 0; yy < img.height; ++yy) std::copy_n(img.pixels.begin() + yy * img.width, img.width, f.writable()->mutable_row(yy));
  f.writable()->mutable_info().roi = Rect{50, 20, img.width, img.height};  // results are in full-sensor pixels
  FrameSet set;
  set.camera_count = 1;
  set.frames[0] = f;
  set.face_cameras = 1;  // camera 0 sees the face
  // No view of each eye: one of both eyes, the strip (PLUGINS-SPEC 19.4).
  set.set_views(std::vector<EyeRegion>{{.camera = 0, .both = true}});

  Settings settings;
  auto face = FrameSetStageRegistry::instance().create("face.mediapipe");
  auto eyes = FrameSetStageRegistry::instance().create("eyes.saccadejs");
  REQUIRE(face);
  REQUIRE(eyes);
  Declarations source(settings, "source.test.", "source", 0);  // the camera that sees the face
  (void)source.provide<out::FrameFace>();
  Declarations fd(settings, "pipeline.face.mediapipe.", "face.mediapipe", 1);
  face->declare(fd);
  Declarations ed(settings, "pipeline.eyes.saccadejs.", "eyes.saccadejs", 2);
  eyes->declare(ed);
  REQUIRE(eyes->views_given() == ViewsGiven::BothEyes);
  const auto layout = SampleLayout::build({source.take(), fd.take(), ed.take()}, {});
  const auto snap = settings.snapshot();
  auto sample = SampleBlock::make(layout);
  {
    FrameSetContext context{.set = set, .settings = *snap, .sample = *sample};
    face->process(context);
  }
  REQUIRE(sample->read<out::face::Landmarks>().good());
  REQUIRE(sample->read<out::face::Landmarks>()->points.count == 468);
  {
    FrameSetContext context{.set = set, .settings = *snap, .sample = *sample};
    eyes->process(context);
  }
  const auto e = sample->read<out::EyesEmbedding>();
  REQUIRE(e.good());
  REQUIRE(e->values.count == 128);
  // Its strip is the view of both eyes, in full-sensor pixels, across both eyes.
  const Rect strip = set.views[0].region;
  REQUIRE(strip.width > 2 * strip.height);
  REQUIRE(strip.x >= 50);
  REQUIRE(strip.y >= 20);
  for (int i = 0; i < 128; ++i) REQUIRE(std::isfinite(e->values.values[static_cast<std::size_t>(i)]));
  const double q = e.header->quality;
  INFO("usability " << q);
  REQUIRE(q >= 0);
  REQUIRE(q <= 1);
  // The photo is a screenshot of the old OpenIris with its overlays drawn over the eyes, which the
  // network rates lower than a clean frame (0.26); a uniform gray strip rates about 0.03.
  REQUIRE(q > 0.15);

  // The network's file is noted, matched to its published release.
  bool noted = false;
  for (const auto& m : model_files()) {
    if (m.component == "eyes.saccadejs") {
      noted = true;
      REQUIRE(m.version == "1.0.0");
      REQUIRE(m.sha256.rfind("5a1a111e", 0) == 0);
    }
  }
  REQUIRE(noted);

  // Without a face, nothing.
  auto empty = SampleBlock::make(layout);
  {
    FrameSetContext context{.set = set, .settings = *snap, .sample = *empty};
    eyes->process(context);
  }
  REQUIRE_FALSE(empty->read<out::EyesEmbedding>().good());
}

TEST_CASE("gaze.embedding learns a map from embeddings to the screen, checked on targets left out") {
  load_plugins();
  Settings settings;
  // The display the point is on: 1920 × 1080 px, 520 mm wide (the rig's screen settings), so 0.2708 mm a pixel.
  declare_rig_shared(settings);
  REQUIRE(settings.set("rig.screen.width", 520.0).empty());
  REQUIRE(settings.set("rig.screen.width_px", std::int64_t{1920}).empty());
  REQUIRE(settings.set("rig.screen.height_px", std::int64_t{1080}).empty());
  // A stand-in for the network: it provides the embedding.
  Declarations net(settings, "pipeline.test.", "test.embedding", 0);
  const auto embedding = net.provide<out::EyesEmbedding>();
  auto plugin = CalibrationRegistry::instance().create("gaze.embedding");
  REQUIRE(plugin);
  Declarations cd(settings, "calibration.gaze.embedding.", "gaze.embedding", 1);
  plugin->declare(cd);
  const auto layout = SampleLayout::build({net.take(), cd.take()}, {Eye::Left, Eye::Right});
  // The Monitor plots it: a panel of the output, its point's two numbers (the webcam gaze profile
  // shows it first).
  REQUIRE(panel_columns("oi/gaze/conjugate_screen_point", layout.get(), Json::object()) ==
          std::vector<std::string>{"gaze_conjugate_screen_point_point_x", "gaze_conjugate_screen_point_point_y"});
  bool shown = false;
  for (const auto& p : built_in_profiles()) {
    if (p.value("name", "") == "Webcam (SaccadeJS)") {
      shown = p["monitor"]["panels"][0] == "oi/gaze/conjugate_screen_point" &&
              p["calibration"][0] == "gaze.embedding";
    }
  }
  REQUIRE(shown);
  const auto snap = settings.snapshot();

  // Embeddings that are a fixed linear function of where the subject looks, plus a little noise:
  // 16 numbers per frame here (any length works).
  constexpr int kDim = 16;
  std::mt19937 rng(7);
  std::normal_distribution<double> n01(0, 1);
  std::vector<std::array<double, 2>> mix(kDim);
  for (auto& m : mix) m = {n01(rng) / 100, n01(rng) / 100};
  const double distance = 600;
  auto embed = [&](double x_mm, double y_mm, SampleBlock& s, double quality) {
    auto& out = s.write(embedding, 0, Status::Good, quality);
    out.values.count = kDim;
    for (int i = 0; i < kDim; ++i) {
      out.values.values[static_cast<std::size_t>(i)] =
          static_cast<float>(mix[static_cast<std::size_t>(i)][0] * x_mm + mix[static_cast<std::size_t>(i)][1] * y_mm +
                             0.002 * n01(rng));
    }
  };
  auto procs = plugin->procedures(*snap);
  // The grid (one target comes first in the list).
  std::erase_if(procs, [](const ProcedureInfo& p) { return p.id != "grid"; });
  REQUIRE(procs.size() == 1);
  REQUIRE(procs[0].targets.size() == 13);  // SaccadeJS's 13 by default
  std::vector<TaggedSample> collected;
  for (std::size_t k = 0; k < procs[0].targets.size(); ++k) {
    const Target t = procs[0].targets[k];
    double x = 0, y = 0;  // where the target is drawn: its Fick angles' line of sight on the screen
    REQUIRE(fick_to_screen(t.h, t.v, distance, x, y));
    for (int frame = 0; frame < 15; ++frame) {
      auto s = SampleBlock::make(layout);
      embed(x, y, *s, frame == 3 ? 0.0 : 0.9);  // one blink-like frame per target
      collected.push_back({static_cast<int>(k), t, std::shared_ptr<const SampleBlock>(std::move(s))});
    }
  }
  ModelStore models;
  const FitResult r = plugin->fit("grid", collected, Models(&models), *snap);
  INFO(r.message);
  REQUIRE(r.ok);
  REQUIRE(r.models.size() == 1);
  const Model& m = r.models[0];
  REQUIRE(m.id == "oi/model/gaze_embedding");
  REQUIRE(m.values["inputs"][0]["output"] == "oi/eyes/embedding");
  REQUIRE(m.quality["both_left_out_deg"].get<double>() < 1.0);
  models.set(m);

  // Applied: a new look lands where it should.
  auto s = SampleBlock::make(layout);
  embed(40, -25, *s, 0.9);
  plugin->apply(*s, Models(&models), *snap);
  const auto g = s->read<out::GazeConjugateScreenPoint>();
  REQUIRE(g.good());
  // Where the look at (40, -25) mm is on the display, in its pixels: x right, y down, the top-left pixel's center (0, 0).
  const ScreenGeometry display = screen_geometry_of(rig_shared(*snap));
  REQUIRE(display.known());
  double want_x = 0, want_y = 0;
  display.to_pixels(40, -25, want_x, want_y);
  REQUIRE(g->point.x == Approx(want_x).margin(8 / display.mm_per_px()));
  REQUIRE(g->point.y == Approx(want_y).margin(8 / display.mm_per_px()));
}

TEST_CASE("gaze.embedding: one target needs a grid first (PLUGINS-SPEC 8.8)") {
  Tracker t;
  test::use_rig_of_source(t);  // the rig is the profile's: this test's source draws with its own
  t.commands().invoke("calibration.set", {{"steps", Json::array({"gaze.embedding"})}});
  const Json list = t.calibration_list();
  bool seen = false;
  for (const auto& p : list["calibrations"]) {
    for (const auto& proc : p["procedures"]) {
      if (proc["id"] != "one_point") continue;
      seen = true;
      CHECK(proc["ready"] == false);
      CHECK(proc["needs_model"] == "oi/model/gaze_embedding");
      CHECK(proc["needs"].get<std::string>().find("Start calibration first (13 targets)") != std::string::npos);
    }
  }
  CHECK(seen);
}
