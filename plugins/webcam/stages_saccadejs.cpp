// eyes.saccadejs: SaccadeJS's eye network (de Leeuw et al., https://saccade.jspsych.org) as a
// frame-set stage. From the face mesh's landmarks it cuts a strip spanning both eyes, prepares it
// exactly as the network was trained (models/saccadejs/README.md), and runs the network with ONNX
// Runtime: 128 numbers describing how the eyes look (oi/eyes/embedding) and how usable the frame
// is (the output's quality). The numbers mean nothing by themselves: gaze.embedding, fitted on
// this subject, maps them to the screen (PLUGINS-SPEC 16).
//
// Part of the webcam plugin (plugins/webcam), built only with ONNX Runtime.
#include "saccadejs.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include <onnxruntime_cxx_api.h>
#if defined(__APPLE__)
#include <coreml_provider_factory.h>
#endif
#include <nlohmann/json.hpp>

#include "openiris/app_folders.hpp"
#include "openiris/clock.hpp"
#include "openiris/log.hpp"
#include "openiris/model_files.hpp"
#include "openiris/outputs.hpp"
#include "openiris/pipeline.hpp"

namespace fs = std::filesystem;

namespace oi {

namespace {

constexpr int kStripW = 144;
constexpr int kStripH = 36;
constexpr double kPadding = 0.01;  // of the image's width (left, right) or height (top, bottom)

// The one lookup for models (PLUGINS-SPEC 17.6).
std::string find_saccadejs_model() {
  for (const auto& folder : model_folders()) {
    std::error_code ec;
    const fs::path f = folder / "saccadejs" / "eye_embedding.onnx";
    if (fs::exists(f, ec)) return f.string();
  }
  return {};
}

// The published release a file matches, from SaccadeJS's releases.json next to it.
std::string release_of(const fs::path& model, const std::string& sha) {
  std::ifstream in(model.parent_path() / "releases.json");
  const auto j = nlohmann::json::parse(in, nullptr, false);
  if (!j.is_object() || !j.contains("releases")) return {};
  for (const auto& r : j["releases"]) {
    if (r.value("sha256", "") == sha) return r.value("version", "");
  }
  return {};
}

Ort::Env& ort_env() {
  static Ort::Env env(ORT_LOGGING_LEVEL_WARNING, "openiris");
  return env;
}

}  // namespace

std::string onnxruntime_version() { return OrtGetApiBase()->GetVersionString(); }

bool saccadejs_strip_box(const Point* landmarks, int count, int width, int height, int& left, int& top, int& right,
                         int& bottom) {
  if (count < 447) return false;
  for (int i : {226, 446, 27, 257, 23, 253}) {
    if (std::isnan(landmarks[i].x) || std::isnan(landmarks[i].y)) return false;
  }
  // As SaccadeJS's cropBBox, in its arithmetic (normalized coordinates, padded, back to pixels,
  // truncated toward zero), so a box on a pixel boundary lands on the same side; then clamped.
  const double w = width, h = height;
  auto nx = [&](int i) { return landmarks[i].x / w; };
  auto ny = [&](int i) { return landmarks[i].y / h; };
  left = static_cast<int>(std::trunc((nx(226) - kPadding) * w));
  right = static_cast<int>(std::trunc((nx(446) + kPadding) * w));
  top = static_cast<int>(std::trunc((std::min(ny(27), ny(257)) - kPadding) * h));
  bottom = static_cast<int>(std::trunc((std::max(ny(23), ny(253)) + kPadding) * h));
  if (right - left <= 0 || bottom - top <= 0) return false;
  left = std::max(0, left);
  top = std::max(0, top);
  right = std::min(width, right);
  bottom = std::min(height, bottom);
  return right - left > 0 && bottom - top > 0;
}

// ---- OpenCV's x86 arithmetic, reproduced (ported from SaccadeJS's crop.ts, MIT, de Leeuw and
// contributors). OpenCV on ARM resizes and equalizes with different rounding (its NEON code), up to
// tens of gray levels apart after CLAHE: the network was trained on the x86 results, so they're
// computed here, the same on every platform. Each float step is rounded as SaccadeJS rounds it.

namespace {

// OpenCV's cvRound: to nearest, ties to even.
int cv_round(double v) {
  const double f = std::floor(v);
  const double d = v - f;
  if (d > 0.5) return static_cast<int>(f) + 1;
  if (d < 0.5) return static_cast<int>(f);
  return static_cast<int>(f) % 2 == 0 ? static_cast<int>(f) : static_cast<int>(f) + 1;
}
std::uint8_t sat_u8(double v) { return static_cast<std::uint8_t>(std::clamp(cv_round(v), 0, 255)); }
float fr(double v) { return static_cast<float>(v); }  // JavaScript's Math.fround

void linear_coeffs(int ssize, int dsize, std::vector<int>& ofs, std::vector<int>& alpha, bool clamp_edge) {
  const double scale = static_cast<double>(ssize) / dsize;
  ofs.assign(static_cast<std::size_t>(dsize), 0);
  alpha.assign(static_cast<std::size_t>(2 * dsize), 0);
  for (int d = 0; d < dsize; ++d) {
    float f = fr((d + 0.5) * scale - 0.5);
    int s = static_cast<int>(std::floor(f));
    f = fr(static_cast<double>(f) - s);
    if (clamp_edge) {
      if (s < 0) {
        s = 0;
        f = 0;
      }
      if (s >= ssize - 1) {
        s = ssize - 1;
        f = 0;
      }
    }
    ofs[static_cast<std::size_t>(d)] = s;
    alpha[static_cast<std::size_t>(2 * d)] = std::clamp(cv_round(fr(static_cast<double>(fr(1.0 - f)) * 2048)), -32768, 32767);
    alpha[static_cast<std::size_t>(2 * d + 1)] = std::clamp(cv_round(fr(static_cast<double>(f) * 2048)), -32768, 32767);
  }
}

int reflect101(int i, int n) {
  if (n == 1) return 0;
  const int p = 2 * n - 2;
  int v = ((i % p) + p) % p;
  return v < n ? v : p - v;
}

}  // namespace

void saccadejs_resize(const std::uint8_t* src, int sw, int sh, int stride, std::uint8_t* out, int dw, int dh) {
  std::vector<int> xofs, xalpha, yofs, yalpha;
  linear_coeffs(sw, dw, xofs, xalpha, true);
  linear_coeffs(sh, dh, yofs, yalpha, false);
  std::vector<std::int32_t> row0(static_cast<std::size_t>(dw)), row1(static_cast<std::size_t>(dw));
  auto hresize = [&](int sy, std::vector<std::int32_t>& dst) {
    const std::uint8_t* r = src + static_cast<std::ptrdiff_t>(sy) * stride;
    for (int d = 0; d < dw; ++d) {
      const int sx = xofs[static_cast<std::size_t>(d)];
      const int a0 = xalpha[static_cast<std::size_t>(2 * d)], a1 = xalpha[static_cast<std::size_t>(2 * d + 1)];
      dst[static_cast<std::size_t>(d)] = sx + 1 < sw ? r[sx] * a0 + r[sx + 1] * a1 : r[sx] * 2048;
    }
  };
  int c0 = -1, c1 = -1;
  for (int dy = 0; dy < dh; ++dy) {
    const int raw = yofs[static_cast<std::size_t>(dy)];
    const int sy0 = std::clamp(raw, 0, sh - 1);
    const int sy1 = std::clamp(raw + 1, 0, sh - 1);
    if (c1 == sy0 && c0 != sy0) {
      std::swap(row0, row1);
      std::swap(c0, c1);
    }
    if (c0 != sy0) {
      hresize(sy0, row0);
      c0 = sy0;
    }
    if (c1 != sy1) {
      hresize(sy1, row1);
      c1 = sy1;
    }
    const std::int32_t b0 = yalpha[static_cast<std::size_t>(2 * dy)], b1 = yalpha[static_cast<std::size_t>(2 * dy + 1)];
    for (int x = 0; x < dw; ++x) {
      const std::int32_t v = (((b0 * (row0[static_cast<std::size_t>(x)] >> 4)) >> 16) +
                              ((b1 * (row1[static_cast<std::size_t>(x)] >> 4)) >> 16) + 2) >> 2;
      out[static_cast<std::size_t>(dy * dw + x)] = static_cast<std::uint8_t>(v);
    }
  }
}

void saccadejs_clahe(const std::uint8_t* src, int w, int h, std::uint8_t* out) {
  constexpr int tiles_x = 8, tiles_y = 8;
  constexpr double clip = 2.0;
  // OpenCV pads to whole tiles, mirroring the edge (reflect 101), and when it pads at all it adds
  // tiles - (size % tiles) on both axes, a whole extra tile on an axis that already divided:
  // 144 x 36 becomes 152 x 40. Kept exactly: it's what the network was trained on.
  const bool padded = w % tiles_x != 0 || h % tiles_y != 0;
  const int pw = padded ? w + (tiles_x - w % tiles_x) : w;
  const int ph = padded ? h + (tiles_y - h % tiles_y) : h;
  const int tw = pw / tiles_x, th = ph / tiles_y;
  const int tile_total = tw * th;
  const float lut_scale = fr(255.0 / tile_total);
  int clip_limit = static_cast<int>(std::trunc(clip * tile_total / 256));
  clip_limit = std::max(clip_limit, 1);
  std::vector<std::uint8_t> pad(static_cast<std::size_t>(pw * ph));
  for (int y = 0; y < ph; ++y) {
    const int sy = y < h ? y : reflect101(y, h);
    for (int x = 0; x < pw; ++x) pad[static_cast<std::size_t>(y * pw + x)] = src[sy * w + (x < w ? x : reflect101(x, w))];
  }
  std::vector<std::uint8_t> lut(static_cast<std::size_t>(tiles_x * tiles_y * 256));
  std::array<int, 256> hist{};
  for (int ty = 0; ty < tiles_y; ++ty) {
    for (int tx = 0; tx < tiles_x; ++tx) {
      hist.fill(0);
      for (int y = 0; y < th; ++y) {
        for (int x = 0; x < tw; ++x) ++hist[pad[static_cast<std::size_t>((ty * th + y) * pw + tx * tw + x)]];
      }
      int clipped = 0;
      for (int& v : hist) {
        if (v > clip_limit) {
          clipped += v - clip_limit;
          v = clip_limit;
        }
      }
      const int batch = clipped / 256;
      int residual = clipped - batch * 256;
      for (int& v : hist) v += batch;
      if (residual != 0) {
        const int step = std::max(256 / residual, 1);
        for (int i = 0; i < 256 && residual > 0; i += step, --residual) ++hist[static_cast<std::size_t>(i)];
      }
      int sum = 0;
      const std::size_t lo = static_cast<std::size_t>((ty * tiles_x + tx) * 256);
      for (int i = 0; i < 256; ++i) {
        sum += hist[static_cast<std::size_t>(i)];
        lut[lo + static_cast<std::size_t>(i)] = sat_u8(fr(sum * static_cast<double>(lut_scale)));
      }
    }
  }
  const float inv_tw = fr(1.0 / tw), inv_th = fr(1.0 / th);
  std::vector<int> ind1(static_cast<std::size_t>(w)), ind2(static_cast<std::size_t>(w));
  std::vector<float> xa(static_cast<std::size_t>(w)), xa1(static_cast<std::size_t>(w));
  for (int x = 0; x < w; ++x) {
    const float txf = fr(static_cast<double>(fr(x * static_cast<double>(inv_tw))) - 0.5);
    int tx1 = static_cast<int>(std::floor(txf));
    int tx2 = tx1 + 1;
    xa[static_cast<std::size_t>(x)] = fr(static_cast<double>(txf) - tx1);
    xa1[static_cast<std::size_t>(x)] = fr(1.0 - xa[static_cast<std::size_t>(x)]);
    tx1 = std::max(tx1, 0);
    tx2 = std::min(tx2, tiles_x - 1);
    ind1[static_cast<std::size_t>(x)] = tx1 * 256;
    ind2[static_cast<std::size_t>(x)] = tx2 * 256;
  }
  for (int y = 0; y < h; ++y) {
    const float tyf = fr(static_cast<double>(fr(y * static_cast<double>(inv_th))) - 0.5);
    int ty1 = static_cast<int>(std::floor(tyf));
    int ty2 = ty1 + 1;
    const float ya = fr(static_cast<double>(tyf) - ty1);
    const float ya1 = fr(1.0 - ya);
    ty1 = std::max(ty1, 0);
    ty2 = std::min(ty2, tiles_y - 1);
    const std::size_t p1 = static_cast<std::size_t>(ty1 * tiles_x * 256), p2 = static_cast<std::size_t>(ty2 * tiles_x * 256);
    for (int x = 0; x < w; ++x) {
      const int v = src[y * w + x];
      const std::size_t i1 = static_cast<std::size_t>(ind1[static_cast<std::size_t>(x)] + v);
      const std::size_t i2 = static_cast<std::size_t>(ind2[static_cast<std::size_t>(x)] + v);
      const double a = xa[static_cast<std::size_t>(x)], a1 = xa1[static_cast<std::size_t>(x)];
      const float r1 = fr(static_cast<double>(fr(lut[p1 + i1] * a1)) + static_cast<double>(fr(lut[p1 + i2] * a)));
      const float r2 = fr(static_cast<double>(fr(lut[p2 + i1] * a1)) + static_cast<double>(fr(lut[p2 + i2] * a)));
      out[y * w + x] = sat_u8(fr(static_cast<double>(fr(r1 * static_cast<double>(ya1))) + static_cast<double>(fr(r2 * static_cast<double>(ya)))));
    }
  }
}

void saccadejs_prepare(const std::uint8_t* gray, int width, int height, int stride, std::uint8_t* strip) {
  std::array<std::uint8_t, static_cast<std::size_t>(kStripW * kStripH)> resized{};
  saccadejs_resize(gray, width, height, stride, resized.data(), kStripW, kStripH);
  saccadejs_clahe(resized.data(), kStripW, kStripH, strip);
}

namespace {

class SaccadeJsStage : public FrameSetStage {
 public:
  [[nodiscard]] std::string name() const override { return "eyes.saccadejs"; }
  /// One image of both eyes together: its strip (PLUGINS-SPEC 19.4).
  [[nodiscard]] ViewsGiven views_given() const override { return ViewsGiven::BothEyes; }

  void declare(Declarations& d) override {
    d.describe("Eye embedding (SaccadeJS)", "A network's numbers for both eyes, for webcam gaze",
               "A trained network (SaccadeJS) that turns one picture of both eyes into numbers describing how they "
               "look, for webcam gaze. Needs Face (MediaPipe) before it, and a gaze calibration (Regression, "
               "webcam network) to turn the numbers into where the subject looks. The eyes aren't split: it gives one image, "
               "both eyes together, and no eye step runs on it.",
               "SaccadeJS eye-embedding (de Leeuw et al.), run with ONNX Runtime: a 144 x 36 strip cut from the face "
               "mesh's points 226, 446, 27, 257, 23 and 253 (1% padding), grayscale, bilinear resize, CLAHE (clip 2, "
               "8 x 8 tiles), exactly as the network was trained (preprocessing contract 1). Outputs the embedding "
               "(128 numbers) and the network's per-frame usability as the output's quality. The model file and its "
               "SHA-256 are recorded (PLUGINS-SPEC 16.2).");
    Settings& s = d.settings();
    const std::string& p = d.prefix();
    threads_ = Param<int>{s.declare_int(p + "threads", 4, 1, 16, "",
                                        "Processor cores the network may use. More is faster, up to about 4.", false)};
    runtime_ = Param<std::string>{s.declare_choice(
        p + "runtime", "CPU", {"CPU", "CoreML"},
        "What runs the network. CPU gives the same numbers everywhere; CoreML (macOS) may use the GPU, in lower "
        "precision.",
        false)};
    model_file_ = Param<std::string>{s.declare_file(p + "model_file", "", {"onnx"},
                                                    "The network's file (empty: the SaccadeJS 1.0.0 file shipped with "
                                                    "OpenIris 2). Another file must take the same input.",
                                                    false)};
    (void)d.require<out::FrameFace>("The whole frame of the camera that sees the face.");
    (void)d.provide<out::Views>("One image of both eyes: the strip the network sees, in the camera image.");
    landmarks_ = d.require<out::FaceLandmarks>("Where to cut the strip: mesh points around the eyes.");
    embedding_ = d.provide<out::EyesEmbedding>("128 numbers per frame, and the frame's usability (0 to 1) as quality.");
  }

  void reset() override {}

  void process(FrameSetContext& c) override {
    FrameSet& set = c.set;
    const SettingsSnapshot& settings = c.settings;
    SampleBlock& sample = c.sample;
    const auto lm = sample.get(landmarks_);
    if (!lm.good()) {
      sample.write(embedding_, 0, lm ? lm.status() : Status::NoFace);
      return;
    }
    const int cam = set.face_camera();
    if (cam < 0 || cam >= set.camera_count || !set.frame(cam)) {
      sample.write(embedding_, 0, Status::NoFace);
      return;
    }
    if (!session_) load(settings);
    const Frame& f = *set.frame(cam);
    // The landmarks are in full-sensor pixels; the frame starts at its ROI.
    const int n = std::min(lm->points.count, static_cast<int>(lm->points.points.size()));
    for (int i = 0; i < n; ++i) {
      local_[static_cast<std::size_t>(i)] = {lm->points.points[static_cast<std::size_t>(i)].x - f.info().roi.x,
                                             lm->points.points[static_cast<std::size_t>(i)].y - f.info().roi.y};
    }
    int left = 0, top = 0, right = 0, bottom = 0;
    if (!saccadejs_strip_box(local_.data(), n, f.width(), f.height(), left, top, right, bottom)) {
      sample.write(embedding_, 0, Status::NoFace);
      return;
    }
    // The strip is the view of both eyes on this camera, in full-sensor pixels.
    for (int v = 0; v < set.view_count; ++v) {
      auto& reg = set.views[static_cast<std::size_t>(v)];
      if (reg.both && reg.camera == cam) reg.region = Rect{left + f.info().roi.x, top + f.info().roi.y, right - left, bottom - top};
    }
    saccadejs_prepare(f.row(top) + left, right - left, bottom - top, f.stride(), strip_.data());
    for (std::size_t i = 0; i < strip_.size(); ++i) input_[i] = strip_[i];
    const std::int64_t shape[4] = {1, kStripH, kStripW, 1};
    Ort::Value in = Ort::Value::CreateTensor<float>(memory_, input_.data(), input_.size(), shape, 4);
    const char* in_names[] = {input_name_.c_str()};
    session_->Run(Ort::RunOptions{nullptr}, in_names, &in, 1, out_names_.data(), outputs_.data(), out_names_.size());
    const float* e = outputs_[0].GetTensorData<float>();
    const double weight = weight_index_ >= 0 ? outputs_[static_cast<std::size_t>(weight_index_)].GetTensorData<float>()[0] : kNaN;
    auto& out = sample.write(embedding_, 0, Status::Good, weight);
    out.values.count = dim_;
    for (int i = 0; i < dim_; ++i) out.values.values[static_cast<std::size_t>(i)] = e[i];
  }

 private:
  void load(const SettingsSnapshot& settings) {
    std::string file = settings.get(model_file_);
    if (file.empty()) file = find_saccadejs_model();
    if (file.empty() || !fs::exists(file)) {
      throw std::runtime_error("SaccadeJS's eye network (models/saccadejs/eye_embedding.onnx) not found; set OPENIRIS_MODELS "
                               "to the models folder, or the stage's model_file");
    }
    Ort::SessionOptions opt;
    const int threads = settings.get(threads_);
    opt.SetIntraOpNumThreads(threads);
    opt.SetInterOpNumThreads(1);
    opt.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_ENABLE_ALL);
    std::string runtime = "CPU";
#if defined(__APPLE__)
    if (settings.get(runtime_) == "CoreML") {
      try {
        // The older CoreML format: the newer one can't convert this network's pooling (ONNX Runtime 1.31).
        opt.AppendExecutionProvider("CoreML", {{"ModelFormat", "NeuralNetwork"}, {"MLComputeUnits", "ALL"}});
        runtime = "CoreML";
      } catch (const Ort::Exception& ex) {
        log_warning("eyes.saccadejs", std::string("CoreML not available, using the CPU: ") + ex.what());
      }
    }
#endif
    const fs::path path(file);
    session_ = std::make_unique<Ort::Session>(ort_env(), path.native().c_str(), opt);
    Ort::AllocatorWithDefaultOptions alloc;
    input_name_ = session_->GetInputNameAllocated(0, alloc).get();
    const auto in_shape = session_->GetInputTypeInfo(0).GetTensorTypeAndShapeInfo().GetShape();
    if (in_shape.size() != 4 || in_shape[1] != kStripH || in_shape[2] != kStripW || in_shape[3] != 1) {
      throw std::runtime_error(file + ": the network must take a [1, 36, 144, 1] strip (SaccadeJS's input)");
    }
    names_.clear();
    weight_index_ = -1;
    const std::size_t outs = session_->GetOutputCount();
    for (std::size_t i = 0; i < outs; ++i) names_.push_back(session_->GetOutputNameAllocated(i, alloc).get());
    // As SaccadeJS: the first output is the embedding; a second named cal_weight, weight or quality
    // (or the only other, if it's a single number) rates each frame.
    for (std::size_t i = 1; i < outs; ++i) {
      const auto& nm = names_[i];
      if (nm == "cal_weight" || nm == "weight" || nm == "quality") weight_index_ = static_cast<int>(i);
    }
    if (weight_index_ < 0 && outs == 2) weight_index_ = 1;
    out_names_.clear();
    for (const auto& nm : names_) out_names_.push_back(nm.c_str());
    outputs_.clear();
    for (std::size_t i = 0; i < outs; ++i) outputs_.emplace_back(nullptr);
    const auto e_shape = session_->GetOutputTypeInfo(0).GetTensorTypeAndShapeInfo().GetShape();
    dim_ = e_shape.empty() ? 0 : static_cast<int>(e_shape.back());
    const int capacity = static_cast<int>(out::EyesEmbedding{}.values.values.size());
    if (dim_ <= 0 || dim_ > capacity) {
      throw std::runtime_error(file + ": its embedding has " + std::to_string(dim_) + " numbers; at most " +
                               std::to_string(capacity) + " fit");
    }
    const std::string sha = sha256_file(path);
    note_model_file({"eyes.saccadejs", "eye-embedding", release_of(path, sha), sha, path.string(),
                     "ONNX Runtime " + onnxruntime_version() + ", " + runtime + ", " + std::to_string(threads) + " threads"});
  }

  Param<int> threads_;
  Param<std::string> runtime_, model_file_;
  In<out::FaceLandmarks> landmarks_;
  Out<out::EyesEmbedding> embedding_;
  std::unique_ptr<Ort::Session> session_;
  Ort::MemoryInfo memory_ = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
  std::string input_name_;
  std::vector<std::string> names_;
  std::vector<const char*> out_names_;
  std::vector<Ort::Value> outputs_;
  int weight_index_ = -1;
  int dim_ = 0;
  std::array<Point, 478> local_{};
  std::vector<float> input_ = std::vector<float>(static_cast<std::size_t>(kStripW * kStripH));
  std::array<std::uint8_t, static_cast<std::size_t>(kStripW * kStripH)> strip_{};
};

}  // namespace

void register_saccadejs_stage() {
  FrameSetStageRegistry::instance().add({"eyes.saccadejs", "SaccadeJS's eye network: a webcam's eyes as 128 numbers.",
                                         [] { return std::make_unique<SaccadeJsStage>(); }});
}

}  // namespace oi
