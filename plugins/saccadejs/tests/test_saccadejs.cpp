// The saccadejs plugin: SaccadeJS's eye network and its calibration (PLUGINS-SPEC 16), checked
// against SaccadeJS's own reference data (data/: from jspsych/saccadejs, MIT; made with OpenCV in
// Python, the training pipeline's preprocessing), and end to end on a face photo and synthetic
// embeddings. The plugin's pieces are linked into the tests; the stage and the calibration come
// from the loaded module, as in the programs.
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <random>
#include <vector>

#include <nlohmann/json.hpp>

#include "openiris/app_folders.hpp"
#include "openiris/calibration.hpp"
#include "openiris/model_files.hpp"
#include "openiris/monitor.hpp"
#include "openiris/outputs.hpp"
#include "openiris/pipeline.hpp"
#include "openiris/plugin_loader.hpp"
#include "openiris/profiles.hpp"
#include "openiris/video_source.hpp"
#include "saccadejs.hpp"

using namespace oi;
using Catch::Approx;
namespace fs = std::filesystem;
using Json = nlohmann::json;

namespace {

const fs::path kData = fs::path(OPENIRIS_SOURCE_DIR) / "plugins" / "saccadejs" / "tests" / "data";

// The face stage (the mediapipe plugin) finds the landmarks the strip is cut from.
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

TEST_CASE("gaze.ridge's solver gives SaccadeJS's kernel on its reference case") {
  const Json c = read_json(kData / "ridge_case.json");
  std::vector<std::vector<float>> e;
  std::vector<double> w, x, y;
  for (std::size_t i = 0; i < c["embeddings"].size(); ++i) {
    e.push_back(c["embeddings"][i].get<std::vector<float>>());
    w.push_back(c["weights"][i].get<double>());
    // SaccadeJS fits screen fractions minus the center; ours fits positions from the center.
    x.push_back(c["coords"][i][0].get<double>() - c["center"].get<double>());
    y.push_back(c["coords"][i][1].get<double>() - c["center"].get<double>());
  }
  std::vector<double> kx, ky;
  REQUIRE(ridge_kernels(e, w, x, y, c["lambda"].get<double>(), kx, ky));
  REQUIRE(kx.size() == 128);
  double worst = 0;
  for (std::size_t i = 0; i < 128; ++i) {
    worst = std::max(worst, std::abs(kx[i] - c["kernel"][i][0].get<double>()));
    worst = std::max(worst, std::abs(ky[i] - c["kernel"][i][1].get<double>()));
  }
  REQUIRE(worst < 1e-5);
  // And its predictions on new embeddings.
  for (std::size_t p = 0; p < c["probes"].size(); ++p) {
    const auto probe = c["probes"][p].get<std::vector<float>>();
    double gx = 0, gy = 0;
    for (std::size_t i = 0; i < 128; ++i) {
      gx += probe[i] * kx[i];
      gy += probe[i] * ky[i];
    }
    REQUIRE(gx + 0.5 == Approx(c["predictions"][p][0].get<double>()).margin(1e-5));
    REQUIRE(gy + 0.5 == Approx(c["predictions"][p][1].get<double>()).margin(1e-5));
  }
}

TEST_CASE("the strip is prepared exactly as SaccadeJS's training pipeline (its reference images)") {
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
  if (!face_stage_ready()) SKIP("no face stage: the mediapipe plugin or its models are missing");
  const char* home = std::getenv("HOME");
  const fs::path shot = fs::path(home ? home : "") / "Documents/GitHub/OpenIris/docs/images/user-manual/webcam-tracking.jpg";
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
  set.eyes[0].camera = set.eyes[1].camera = 0;

  Settings settings;
  auto face = FrameSetStageRegistry::instance().create("face.mediapipe");
  auto eyes = FrameSetStageRegistry::instance().create("eyes.saccadejs");
  REQUIRE(face);
  REQUIRE(eyes);
  Declarations fd(settings, "pipeline.face.mediapipe.", "face.mediapipe", 0);
  face->declare(fd);
  Declarations ed(settings, "pipeline.eyes.saccadejs.", "eyes.saccadejs", 1);
  eyes->declare(ed);
  const auto layout = SampleLayout::build({fd.take(), ed.take()}, {Eye::Left, Eye::Right});
  const auto snap = settings.snapshot();
  auto sample = SampleBlock::make(layout);
  face->process(set, *snap, *sample);
  REQUIRE(sample->read<out::FaceLandmarks>().good());
  REQUIRE(sample->read<out::FaceLandmarks>()->points.count == 468);
  eyes->process(set, *snap, *sample);
  const auto e = sample->read<out::EyesEmbedding>();
  REQUIRE(e.good());
  REQUIRE(e->values.count == 128);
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
    if (m.plugin == "eyes.saccadejs") {
      noted = true;
      REQUIRE(m.version == "1.0.0");
      REQUIRE(m.sha256.rfind("5a1a111e", 0) == 0);
    }
  }
  REQUIRE(noted);

  // Without a face, nothing.
  auto empty = SampleBlock::make(layout);
  eyes->process(set, *snap, *empty);
  REQUIRE_FALSE(empty->read<out::EyesEmbedding>().good());
}

TEST_CASE("gaze.ridge learns a map from embeddings to the screen, and checks it on targets left out") {
  load_plugins();
  Settings settings;
  // A stand-in for the network: it provides the embedding.
  Declarations net(settings, "pipeline.test.", "test.embedding", 0);
  const auto embedding = net.provide<out::EyesEmbedding>();
  auto plugin = CalibrationRegistry::instance().create("gaze.ridge");
  REQUIRE(plugin);
  Declarations cd(settings, "calibration.gaze.ridge.", "gaze.ridge", 1);
  plugin->declare(cd);
  const auto layout = SampleLayout::build({net.take(), cd.take()}, {Eye::Left, Eye::Right});
  // The Monitor plots it: a panel of the output, its point's two numbers (the webcam gaze profile
  // shows it first).
  REQUIRE(panel_columns("oi/gaze/binocular_screen_point", layout.get(), Json::object()) ==
          std::vector<std::string>{"gaze_binocular_screen_point_point_x", "gaze_binocular_screen_point_point_y"});
  bool shown = false;
  for (const auto& p : built_in_profiles()) {
    if (p.value("name", "") == "Webcam (SaccadeJS)") shown = p["monitor"]["panels"][0] == "oi/gaze/binocular_screen_point";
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
  const auto procs = plugin->procedures(*snap);
  REQUIRE(procs.size() == 1);
  REQUIRE(procs[0].targets.size() == 13);  // SaccadeJS's 13 by default
  std::vector<TaggedSample> collected;
  for (std::size_t k = 0; k < procs[0].targets.size(); ++k) {
    const Target t = procs[0].targets[k];
    const double x = distance * std::tan(t.h * 3.14159265358979 / 180), y = distance * std::tan(t.v * 3.14159265358979 / 180);
    for (int frame = 0; frame < 15; ++frame) {
      auto s = SampleBlock::make(layout);
      embed(x, y, *s, frame == 3 ? 0.0 : 0.9);  // one blink-like frame per target
      collected.push_back({static_cast<int>(k), t, std::shared_ptr<const SampleBlock>(std::move(s))});
    }
  }
  ModelStore models;
  const FitResult r = plugin->fit("grid", collected, models, *snap);
  INFO(r.message);
  REQUIRE(r.ok);
  REQUIRE(r.models.size() == 1);
  const Model& m = r.models[0];
  REQUIRE(m.id == "oi/model/gaze_ridge");
  REQUIRE(m.values["dim"] == kDim);
  REQUIRE(m.values["weighting"] == "model");
  REQUIRE(m.quality["leave_one_out_error_deg"].get<double>() < 1.0);
  models.set(m);

  // Applied: a new look lands where it should.
  auto s = SampleBlock::make(layout);
  embed(40, -25, *s, 0.9);
  plugin->apply(*s, models, *snap);
  const auto g = s->read<out::GazeBinocularScreenPoint>();
  REQUIRE(g.good());
  REQUIRE(g->point.x == Approx(40).margin(8));
  REQUIRE(g->point.y == Approx(-25).margin(8));
}
