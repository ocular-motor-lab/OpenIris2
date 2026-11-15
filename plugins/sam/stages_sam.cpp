// iris.sam: the iris in each eye's image with SAM 2.1 (Meta's Segment Anything 2.1, small), run by
// ONNX Runtime, for videos: slow (about 0.2 s per eye and frame with CoreML, 1 s on the CPU), offline.
//
// Per frame and eye: the eye's region (a rectangle, or a face stage's four corners) resampled to
// the network's 1024 x 1024 input at one scale (a rectangle grows to a square around its center),
// in color when the camera gives it (SPEC 8.1); the image encoder; then the decoder twice,
// prompted from the last frame where the iris was found:
// the iris (a box around its circle, clicks on the lids above and below it that aren't it, and that
// frame's mask) and the sclera (clicks on the white either side of it, and one on the iris that
// isn't). The clicks on the lids matter on gray frames: without color, a dark iris's mask bleeds into
// the lash line (one eye of a NOVEL clip: 8% of frames found without them, 98% with them). The
// circle is the one through the iris
// mask's edge where the sclera lies outside it (lids and lashes cut the iris without sclera
// beyond). The first frame, or after the iris is lost, starts from the darkest disc in the image.
#include <onnxruntime_cxx_api.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>
#include <stdexcept>
#include <string>
#include <vector>

#include "openiris/app_folders.hpp"
#include "openiris/log.hpp"
#include "openiris/model_files.hpp"
#include "openiris/outputs.hpp"
#include "openiris/pipeline.hpp"
#include "sam.hpp"
#include "sam_plugin.hpp"

namespace fs = std::filesystem;

namespace oi {

namespace {

constexpr int kInput = 1024;  // SAM 2.1's image size
constexpr int kLowRes = 256;  // its masks' size
constexpr const char* kEncoderFile = "sam2.1_hiera_small.encoder.onnx";
constexpr const char* kDecoderFile = "sam2.1_hiera_small.decoder.onnx";

Ort::Env& ort_env() {
  static Ort::Env env(ORT_LOGGING_LEVEL_WARNING, "openiris-sam");
  return env;
}

std::string find_model(const char* name) {
  for (const auto& folder : model_folders()) {
    std::error_code ec;
    const fs::path f = folder / "sam2" / name;
    if (fs::exists(f, ec)) return f.string();
  }
  return {};
}

/// The two networks, shared by the stage's instances (one per eye): sessions are safe to run from
/// several threads at once.
struct Engine {
  std::unique_ptr<Ort::Session> encoder, decoder;
  std::string runtime;
  std::vector<ModelFileInfo> files;  ///< Noted again by every stage that uses it.
};

/// Kept for the program's life: a file's whole-file calibration and its processing run the stages
/// twice, and CoreML compiles the encoder for about a minute each time it's loaded.
std::shared_ptr<Engine> engine_for(const std::string& encoder_file, const std::string& decoder_file,
                                   const std::string& runtime, int threads) {
  Ort::Env& env = ort_env();  // made before the cache, so it outlives the sessions at exit
  static std::mutex mutex;
  static std::map<std::string, std::shared_ptr<Engine>> cache;
  const std::string key = encoder_file + "|" + decoder_file + "|" + runtime + "|" + std::to_string(threads);
  std::lock_guard lock(mutex);
  if (auto& e = cache[key]) return e;
  auto e = std::make_shared<Engine>();
  auto options = [&](bool accelerate, std::string& used) {
    Ort::SessionOptions opt;
    opt.SetIntraOpNumThreads(threads);
    opt.SetInterOpNumThreads(1);
    opt.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_ENABLE_ALL);
    used = "CPU";
#if defined(__APPLE__)
    if (accelerate && runtime == "CoreML") {
      try {
        opt.AppendExecutionProvider("CoreML", {{"ModelFormat", "MLProgram"}, {"MLComputeUnits", "ALL"}});
        used = "CoreML";
      } catch (const Ort::Exception& ex) {
        log_warning("iris.sam", std::string("CoreML not available, using the CPU: ") + ex.what());
      }
    }
#else
    (void)accelerate;
#endif
    return opt;
  };
  std::string used_encoder, used_decoder;
  // The encoder is nearly all the work; the decoder, small and with a variable number of points,
  // stays on the CPU.
  e->encoder =
      std::make_unique<Ort::Session>(env, fs::path(encoder_file).native().c_str(), options(true, used_encoder));
  e->decoder =
      std::make_unique<Ort::Session>(env, fs::path(decoder_file).native().c_str(), options(false, used_decoder));
  e->runtime = used_encoder;
  const std::string version = OrtGetApiBase()->GetVersionString();
  for (const auto& [file, name, used] : {std::tuple{encoder_file, "image encoder", used_encoder},
                                         std::tuple{decoder_file, "prompt and mask decoder", used_decoder}}) {
    e->files.push_back({"iris.sam", std::string("SAM 2.1 small, ") + name, "", sha256_file(file), file,
                        "ONNX Runtime " + version + ", " + used + ", " + std::to_string(threads) + " threads"});
  }
  cache[key] = e;
  return e;
}

/// The map from the network's input (1024 x 1024, pixel centers at integers) to the camera's
/// full-sensor pixels, and back: a homography from the input's outer pixel edges to the view's
/// corners (PLUGINS-SPEC 4.1).
struct ViewMap {
  cv::Matx33d to_camera, to_input;
  [[nodiscard]] sam::Pt camera(sam::Pt p) const { return apply(to_camera, p); }
  [[nodiscard]] sam::Pt input(sam::Pt p) const { return apply(to_input, p); }
  /// Camera pixels per input pixel near a point (the square root of the local area scale).
  [[nodiscard]] double scale_at(sam::Pt p) const {
    const sam::Pt a = camera(p), bx = camera({p.x + 1, p.y}), by = camera({p.x, p.y + 1});
    return std::sqrt(std::abs((bx.x - a.x) * (by.y - a.y) - (bx.y - a.y) * (by.x - a.x)));
  }
  static sam::Pt apply(const cv::Matx33d& h, sam::Pt p) {
    const double w = h(2, 0) * p.x + h(2, 1) * p.y + h(2, 2);
    return {(h(0, 0) * p.x + h(0, 1) * p.y + h(0, 2)) / w, (h(1, 0) * p.x + h(1, 1) * p.y + h(1, 2)) / w};
  }
};

}  // namespace

class IrisSamStage : public Stage {
 public:
  [[nodiscard]] std::string name() const override { return "iris.sam"; }

  void declare(Declarations& d) override {
    d.describe("Iris (SAM 2.1)", "The iris, by a large network: visible light, files only",
               "Finds the iris in each eye's image with a large segmentation network (Meta's Segment Anything 2.1): "
               "for videos of eyes in visible light (phones, clinical videos), where the iris's edge against the "
               "white of the eye is what shows. Slow: for processing files, not live. Works on the eye regions "
               "set for the camera, or on those a face stage finds.",
               "SAM 2.1 small (Hiera-S), image encoder and prompt-and-mask decoder exported to ONNX "
               "(plugins/sam/export_onnx.py), run by ONNX Runtime. The view resampled to 1024 x 1024 at one scale (a "
               "rectangle grows to a square around its center), in color when the frames have it (SPEC 8.1), otherwise gray "
               "as three equal channels. Two masks a frame, "
               "prompted from the last frame where the iris was found: the iris (a box 1.1 radii around its "
               "circle, clicks 1.3 radii above and below it that aren't it, on the lids, and that frame's mask) and "
               "the sclera (clicks 1.45 radii either side, ones on the iris and the lids that aren't, and its "
               "mask). The iris: a robust circle (RANSAC, then Tukey's weights) through the iris mask's edge (its "
               "logits' zero crossings) where the sclera mask lies 0.06 and 0.14 radii outside it. The first frame, "
               "or after the iris was lost for a while, starts from the darkest disc ringed by brighter pixels.");
    Settings& s = d.settings();
    const std::string& p = d.prefix();
    threads_ = Param<int>{s.declare_int(p + "threads", 4, 1, 16, "", "Processor cores the network may use.", false)};
    runtime_ = Param<std::string>{s.declare_choice(
        p + "runtime", "CPU", {"CPU", "CoreML"},
        "What runs the image encoder. CPU gives the same numbers everywhere and takes about a second a frame per "
        "eye; CoreML (macOS) uses the GPU and Neural Engine, about 5 times faster, in lower precision.",
        false)};
    encoder_file_ = Param<std::string>{
        s.declare_file(p + "encoder_file", "", {"onnx"},
                       "The image encoder's file (empty: models/sam2/" + std::string(kEncoderFile) + ").", false)};
    decoder_file_ = Param<std::string>{s.declare_file(
        p + "decoder_file", "", {"onnx"},
        "The prompt-and-mask decoder's file (empty: models/sam2/" + std::string(kDecoderFile) + ").", false)};
    max_rms_ = Param<double>{s.declare_double(p + "max_rms", 0.05, 0.005, 0.2, "radii",
                                              "The most the iris's edge may stray from its circle (root mean "
                                              "square, as a fraction of its radius) for the circle to count.")};
    // It decides which outputs the stage provides, so it can't change while tracking.
    pupil_ = Param<bool>{s.declare_bool(p + "iris_as_pupil", true,
                                        "Use the iris center and size as the pupil's: in visible light the pupil "
                                        "rarely shows, and calibrations read the pupil.",
                                        false)};
    d.uses("image", "The eye's image: its region, or the four corners a face stage gives.");
    d.uses("color",
           "The eye's colors, when the camera gives them (video files, webcams): SAM tells a dark iris from the "
           "lashes far better in color.",
           false);
    face_ = d.can_use<out::FaceDetection>("Whether a face was found: without one, this stage's outputs say so.");
    center_ = d.provide<out::IrisCenter>("The center of the circle through the iris's edge.");
    ellipse_ = d.provide<out::IrisEllipse>("That circle (major = minor = its diameter).");
    size_ = d.provide<out::IrisSize>("The circle's diameter: the pixel size at the eye, for calibrations.");
    d.overlay({.kind = OverlayMark::Kind::Ellipse, .output = "oi/iris/ellipse", .field = "ellipse", .color = 0x34D399FFu});
    d.overlay({.kind = OverlayMark::Kind::Cross, .output = "oi/iris/center", .field = "center", .color = 0x34D399FFu,
               .missing = "Iris not found"});
    as_pupil_ = d.settings().snapshot()->get(pupil_);
    if (as_pupil_) {
      pupil_center_ = d.provide<out::PupilCenter>("The iris center (iris_as_pupil).");
      pupil_size_ = d.provide<out::PupilSize>("From the iris's diameter (iris_as_pupil).");
    }
  }

  void reset() override {
    have_ = false;
    lost_ = 0;
    has_masks_ = false;
    radii_.clear();
  }

  void process(ViewContext& v) override {
    const EyeImage& image = v.image;
    if (!image.frame) {
      const auto face = v.sample.get(face_, 0);
      write_status(v, face && face.status() == Status::NoFace ? Status::NoFace : Status::NotMeasured);
      return;
    }
    // A face stage that looked and found no face gives no eye region: the view is then the whole
    // frame, where the darkest disc may be anything (an occluder held over the face).
    if (const auto face = v.sample.get(face_, 0); face && face.status() == Status::NoFace) {
      write_status(v, Status::NoFace);
      return;
    }
    if (!engine_) load(v.settings);
    const Frame& f = *image.frame;
    const ViewMap map = view_map(image);
    // The network's input: the view at one scale, in color or gray in three channels.
    resample(f, image, map);
    run_encoder();

    // The prompts, from the last frame where the iris was found, with the iris's usual size (it
    // doesn't change: the median of the last good frames' radii, so one bad frame can't make the
    // next prompt bigger); else, at first or after the iris was lost for a while (a cut, a blink),
    // from the darkest disc, the size learned afresh.
    const bool fresh = !have_ || lost_ > kLostFrames;
    // A face stage's region keeps the iris's size through a loss (an occluder, a long blink): it
    // follows the eye. A rectangle set for the camera doesn't through a cut to another zoom.
    if (fresh && lost_ > kLostFrames && !image.corners.set) radii_.clear();
    const bool known_size = radii_.size() >= 5;
    // In the network's input's pixels: with a face stage's regions, the iris keeps its size there
    // when the face comes closer or the eye turns into a corner.
    const double usual_in = radii_.size() >= 5 ? median_radius() : (have_ ? last_r_in_ : 0.0);
    bool feed_masks = has_masks_;
    // Where to look for it from scratch: the region set for the eye, not what grew it to a square
    // (a clip's black band and captions are dark discs ringed by bright letters).
    sam::Box within;
    if (!image.corners.set && image.region.width > 0 && image.region.height > 0) {
      const Rect& g = image.region;
      const sam::Pt a = map.input({g.x - 0.5, g.y - 0.5}), b = map.input({g.x + g.width - 0.5, g.y + g.height - 0.5});
      within = {std::min(a.x, b.x), std::min(a.y, b.y), std::max(a.x, b.x), std::max(a.y, b.y)};
    }
    if (!fresh && lost_ > 0 && radii_.size() >= 5) {
      // Lost since the last frame (a fast movement can take the iris out of the last box): look for
      // it again, the darkest disc of its usual size; the last masks only if it's still there.
      const sam::Pt last = map.input(last_c_);
      const double r_in = usual_in;
      sam::Pt c;
      double r = 0;
      if (sam::find_dark_disc(input_gray_.ptr<std::uint8_t>(), kInput, kInput, static_cast<int>(input_gray_.step),
                              {0.85 * r_in, r_in, 1.2 * r_in}, c, r, within)) {
        prompt_c_ = c;
        prompt_r_ = r_in;
        feed_masks = std::hypot(c.x - last.x, c.y - last.y) < 0.5 * r_in;
      } else {
        prompt_c_ = last;
        prompt_r_ = r_in;
      }
    } else if (fresh) {
      sam::Pt c;
      double r = 0;
      // Every size an iris may have here, and its usual one when known (the size check then refuses
      // a disc that isn't it, such as an occluder).
      std::vector<double> radii = {0.04 * kInput, 0.06 * kInput, 0.085 * kInput, 0.12 * kInput, 0.16 * kInput};
      if (known_size) radii.insert(radii.end(), {0.85 * usual_in, usual_in, 1.2 * usual_in});
      if (!sam::find_dark_disc(input_gray_.ptr<std::uint8_t>(), kInput, kInput, static_cast<int>(input_gray_.step),
                               radii, c, r, within)) {
        write_status(v, Status::Failed);
        return;
      }
      prompt_c_ = c;
      prompt_r_ = r;
      has_masks_ = false;
      feed_masks = false;
    } else {
      prompt_c_ = map.input(last_c_);
      prompt_r_ = usual_in;
    }
    const sam::Pt c = prompt_c_;
    const double r = prompt_r_;
    const double usual = usual_in * map.scale_at(c);  // camera pixels, here
    const float box[] = {static_cast<float>(c.x - 1.1 * r), static_cast<float>(c.y - 1.1 * r),
                         static_cast<float>(c.x + 1.1 * r), static_cast<float>(c.y + 1.1 * r)};
    // The iris: its box, and two clicks that aren't it on the lids above and below it, which keep the
    // mask out of the lash line (without color, it bleeds into a dark one).
    decode({{box[0], box[1]},
            {box[2], box[3]},
            {static_cast<float>(c.x), static_cast<float>(c.y - 1.3 * r)},
            {static_cast<float>(c.x), static_cast<float>(c.y + 1.3 * r)}},
           {2.0F, 3.0F, 0.0F, 0.0F}, iris_low_, feed_masks, iris_next_);
    // The sclera: clicks on the white either side, and ones that aren't it on the iris and the lids.
    decode({{static_cast<float>(c.x - 1.45 * r), static_cast<float>(c.y)},
            {static_cast<float>(c.x + 1.45 * r), static_cast<float>(c.y)},
            {static_cast<float>(c.x), static_cast<float>(c.y)},
            {static_cast<float>(c.x), static_cast<float>(c.y - 1.3 * r)},
            {static_cast<float>(c.x), static_cast<float>(c.y + 1.3 * r)}},
           {1.0F, 1.0F, 0.0F, 0.0F, 0.0F}, sclera_low_, feed_masks, sclera_next_);

    // The masks at the input's size (as SAM's own post-processing: bilinear, half-pixel centers).
    cv::resize(cv::Mat(kLowRes, kLowRes, CV_32F, iris_next_.data()), iris_full_, cv::Size(kInput, kInput), 0, 0,
               cv::INTER_LINEAR);
    cv::resize(cv::Mat(kLowRes, kLowRes, CV_32F, sclera_next_.data()), sclera_full_, cv::Size(kInput, kInput), 0, 0,
               cv::INTER_LINEAR);
    const double r_camera = fresh ? r * map.scale_at(c) : usual;
    const sam::IrisFit fit = sam::iris_from_masks(
        iris_full_.ptr<float>(), sclera_full_.ptr<float>(), kInput, kInput, r_camera,
        [&](sam::Pt p) { return map.camera(p); }, [&](sam::Pt p) { return map.input(p); });
    const double max_rms = v.settings.get(max_rms_) * (fit.ok ? fit.circle.r : 1.0);
    // Its size: within 15% of the usual one once there is one (a fit through a lid's edge is bigger).
    // A fresh start with the size known may be 30% off it (a face stage's region changes a little
    // when the eye turns hard to a side): an occluder over the eye is several times bigger.
    const bool size_ok = (fresh && !known_size) || usual <= 0 ||
                         (radii_.size() >= 5 ? std::abs(fit.circle.r - usual) <= (fresh ? 0.3 : 0.15) * usual
                                             : fit.circle.r > 0.6 * usual && fit.circle.r < 1.6 * usual);
    // An iris fills a fair part of an eye's region, never all of it nor a speck: between 1.5% and 20%
    // of the input's width (a face stage's region, 2.3 eye widths, has it at about 9%).
    const double fit_r_in = fit.ok ? fit.circle.r / map.scale_at(map.input({fit.circle.cx, fit.circle.cy})) : 0.0;
    const bool in_region = fit_r_in >= 0.015 * kInput && fit_r_in <= 0.2 * kInput;
    bool plausible = fit.ok && in_region && fit.circle.rms <= std::max(0.3, max_rms) && fit.circle.arc >= 40 && size_ok;
    sam::Circle circle = fit.circle;
    bool measured_size = plausible;
    if (!plausible && !fresh && radii_.size() >= 5) {
      // With the usual size known, the center alone: a lid's edge that got through lies inside the
      // circle, and falls away.
      const bool near_usual = fit.ok && std::abs(fit.circle.r - usual) <= 0.3 * usual;
      sam::Circle fixed;
      if (sam::robust_center(fit.points, usual, near_usual ? sam::Pt{fit.circle.cx, fit.circle.cy} : last_c_, fixed) &&
          fixed.rms <= std::max(0.3, v.settings.get(max_rms_) * usual) && fixed.arc >= 40) {
        circle = fixed;
        plausible = true;
      }
    }
    // The iris is darker than what's beside it (the white of the eye, or skin at a corner): a circle
    // on something else (the masks on the sclera after a fast movement) isn't it.
    if (plausible) {
      const sam::Pt ci = map.input({circle.cx, circle.cy});
      plausible = darker_inside(ci, circle.r / map.scale_at(ci));
    }
    if (!plausible) {
      ++lost_;
      // Little or no iris: the lids are closed (or it went out of view).
      const double expected = 3.14159265358979323846 * (r * r);
      write_status(v, fit.area < 0.15 * expected ? Status::Blink : Status::Failed);
      return;
    }
    have_ = true;
    lost_ = 0;
    last_c_ = {circle.cx, circle.cy};
    if (measured_size) {
      last_r_in_ = circle.r / map.scale_at(map.input({circle.cx, circle.cy}));
      radii_.push_back(last_r_in_);
      if (radii_.size() > kRadii) radii_.erase(radii_.begin());
    }
    iris_low_ = iris_next_;
    sclera_low_ = sclera_next_;
    has_masks_ = true;

    // The size only when this frame measured it (not when the usual one placed the center).
    const double cx = circle.cx, cy = circle.cy, rr = circle.r;
    const Status size_status = measured_size ? Status::Good : Status::NotMeasured;
    v.set(center_, {.center = {cx, cy}}, Status::Good);
    v.set(ellipse_, {.ellipse = {.center = {cx, cy}, .major = 2 * rr, .minor = 2 * rr, .angle = 0}}, Status::Good);
    if (measured_size)
      v.set(size_, {.diameter = 2 * rr}, Status::Good);
    else
      v.write(size_, size_status);
    if (as_pupil_) {
      v.set(pupil_center_, {.center = {cx, cy}}, Status::Good);
      if (measured_size)
        v.set(pupil_size_, {.area = 3.14159265358979323846 * rr * rr, .diameter = 2 * rr}, Status::Good);
      else
        v.write(pupil_size_, size_status);
    }
  }

 private:
  static constexpr int kLostFrames = 15;     // frames without the iris before looking for it afresh
  static constexpr std::size_t kRadii = 31;  // good frames' radii kept, for the usual size

  /// Whether the disc (half its radius) is darker than the sides beside it (1.35 radii, within 35° of
  /// horizontal) by 12 gray levels, in the network's input image.
  [[nodiscard]] bool darker_inside(sam::Pt c, double r) const {
    auto at = [&](double x, double y) {
      const int xi = std::clamp(static_cast<int>(std::lround(x)), 0, kInput - 1);
      const int yi = std::clamp(static_cast<int>(std::lround(y)), 0, kInput - 1);
      return static_cast<double>(input_gray_.at<std::uint8_t>(yi, xi));
    };
    std::vector<double> in, beside;
    constexpr double kDeg = 3.14159265358979323846 / 180.0;
    for (int a = 0; a < 360; a += 15)
      in.push_back(at(c.x + 0.5 * r * std::cos(a * kDeg), c.y + 0.5 * r * std::sin(a * kDeg)));
    for (int a = -35; a <= 35; a += 5) {
      beside.push_back(at(c.x + 1.35 * r * std::cos(a * kDeg), c.y + 1.35 * r * std::sin(a * kDeg)));
      beside.push_back(at(c.x - 1.35 * r * std::cos(a * kDeg), c.y + 1.35 * r * std::sin(a * kDeg)));
    }
    auto median = [](std::vector<double> v) {
      std::nth_element(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(v.size() / 2), v.end());
      return v[v.size() / 2];
    };
    return median(beside) - median(in) > 12.0;
  }

  [[nodiscard]] double median_radius() const {
    std::vector<double> v = radii_;
    const auto mid = v.begin() + static_cast<std::ptrdiff_t>(v.size() / 2);
    std::nth_element(v.begin(), mid, v.end());
    return *mid;
  }

  void write_status(ViewContext& v, Status status) {
    v.write(center_, status);
    v.write(ellipse_, status);
    v.write(size_, status);
    if (as_pupil_) {
      v.write(pupil_center_, status);
      v.write(pupil_size_, status);
    }
  }

  void load(const SettingsSnapshot& settings) {
    std::string enc = settings.get(encoder_file_), dec = settings.get(decoder_file_);
    if (enc.empty()) enc = find_model(kEncoderFile);
    if (dec.empty()) dec = find_model(kDecoderFile);
    if (enc.empty() || dec.empty() || !fs::exists(enc) || !fs::exists(dec)) {
      throw std::runtime_error(std::string("SAM 2.1's network (models/sam2/") + kEncoderFile + " and " + kDecoderFile +
                               ") not found: make them with plugins/sam/export_onnx.py (see plugins/sam/README.md), or "
                               "set the stage's encoder_file and decoder_file");
    }
    engine_ = engine_for(enc, dec, settings.get(runtime_), settings.get(threads_));
    for (const auto& f : engine_->files) note_model_file(f);  // recorded with every session (PLUGINS-SPEC 16.2)
    Ort::AllocatorWithDefaultOptions alloc;
    for (std::size_t i = 0; i < engine_->encoder->GetOutputCount(); ++i) {
      encoder_out_names_.push_back(engine_->encoder->GetOutputNameAllocated(i, alloc).get());
    }
    if (encoder_out_names_.size() != 3) throw std::runtime_error(enc + ": not SAM 2.1's image encoder (3 outputs)");
    input_.resize(static_cast<std::size_t>(3) * kInput * kInput);
    iris_low_.assign(static_cast<std::size_t>(kLowRes) * kLowRes, 0.0F);
    sclera_low_ = iris_low_;
    iris_next_ = iris_low_;
    sclera_next_ = iris_low_;
  }

  /// The view's map to the network's input. A rectangle grows to a square around its center, so
  /// the input has one scale (circles stay circles).
  static ViewMap view_map(const EyeImage& image) {
    std::array<cv::Point2f, 4> dst;
    if (image.corners.set) {
      for (int i = 0; i < 4; ++i) {
        dst[static_cast<std::size_t>(i)] = {static_cast<float>(image.corners.x(i)),
                                            static_cast<float>(image.corners.y(i))};
      }
    } else {
      Rect r = image.region;
      if (r.width <= 0 || r.height <= 0) r = image.frame->info().roi;
      const double side = std::max(r.width, r.height);
      const double cx = r.x + r.width / 2.0, cy = r.y + r.height / 2.0;
      // Outer pixel edges: pixel centers are at integers, so a pixel's edges are half a pixel out.
      const float x0 = static_cast<float>(cx - side / 2.0 - 0.5), y0 = static_cast<float>(cy - side / 2.0 - 0.5);
      const float x1 = static_cast<float>(x0 + side), y1 = static_cast<float>(y0 + side);
      dst = {cv::Point2f{x0, y0}, cv::Point2f{x1, y0}, cv::Point2f{x1, y1}, cv::Point2f{x0, y1}};
    }
    constexpr float e = -0.5F, g = kInput - 0.5F;
    const std::array<cv::Point2f, 4> src{{{e, e}, {g, e}, {g, g}, {e, g}}};
    ViewMap m;
    m.to_camera = cv::getPerspectiveTransform(src.data(), dst.data());
    m.to_input = m.to_camera.inv();
    return m;
  }

  /// The view resampled into input_gray_ (1024 x 1024) and input_ (3 x 1024 x 1024 floats, 0-255,
  /// RGB): in color when the frame has it, otherwise the gray in all three.
  void resample(const Frame& f, const EyeImage& image, const ViewMap& map) {
    const cv::Mat frame(f.height(), f.width(), CV_8U, const_cast<std::uint8_t*>(f.data()),
                        static_cast<std::size_t>(f.stride()));
    const Rect& roi = f.info().roi;
    // The frame's pixels start at its ROI.
    resample(frame, roi.x, roi.y, image, map, input_gray_);
    const std::size_t plane = static_cast<std::size_t>(kInput) * kInput;
    if (!f.color()) {
      for (int y = 0; y < kInput; ++y) {
        const std::uint8_t* row = input_gray_.ptr<std::uint8_t>(y);
        float* out = input_.data() + static_cast<std::size_t>(y) * kInput;
        for (int x = 0; x < kInput; ++x) out[x] = row[x];
      }
      std::copy_n(input_.data(), plane, input_.data() + plane);
      std::copy_n(input_.data(), plane, input_.data() + 2 * plane);
      return;
    }
    // In color (SPEC 8.1): only the part of the frame the view covers (with a pixel or two for the
    // interpolation), as RGB, resampled the same way.
    double x0 = 1e9, y0 = 1e9, x1 = -1e9, y1 = -1e9;
    for (const sam::Pt corner : {sam::Pt{-0.5, -0.5}, sam::Pt{kInput - 0.5, -0.5}, sam::Pt{kInput - 0.5, kInput - 0.5},
                                 sam::Pt{-0.5, kInput - 0.5}}) {
      const sam::Pt c = map.camera(corner);
      x0 = std::min(x0, c.x);
      y0 = std::min(y0, c.y);
      x1 = std::max(x1, c.x);
      y1 = std::max(y1, c.y);
    }
    const cv::Rect around = cv::Rect(static_cast<int>(std::floor(x0)) - 2 - roi.x, static_cast<int>(std::floor(y0)) - 2 - roi.y,
                                     static_cast<int>(std::ceil(x1 - x0)) + 5, static_cast<int>(std::ceil(y1 - y0)) + 5) &
                            cv::Rect(0, 0, f.width(), f.height());
    const cv::Rect box = around.empty() ? cv::Rect(0, 0, f.width(), f.height()) : around;
    crop_rgb_.create(box.height, box.width, CV_8UC3);
    f.rgb(Rect{box.x, box.y, box.width, box.height}, crop_rgb_.ptr<std::uint8_t>(), crop_rgb_.step);
    resample(crop_rgb_, roi.x + box.x, roi.y + box.y, image, map, input_rgb_);
    for (int y = 0; y < kInput; ++y) {
      const std::uint8_t* row = input_rgb_.ptr<std::uint8_t>(y);
      float* r = input_.data() + static_cast<std::size_t>(y) * kInput;
      float* g = r + plane;
      float* b = g + plane;
      for (int x = 0; x < kInput; ++x, row += 3) {
        r[x] = row[0];
        g[x] = row[1];
        b[x] = row[2];
      }
    }
  }

  /// An image (gray or RGB) whose pixel (0, 0) is the camera's (x0, y0), resampled into `out`
  /// (1024 x 1024) along the view.
  static void resample(const cv::Mat& src, int x0, int y0, const EyeImage& image, const ViewMap& map, cv::Mat& out) {
    const cv::Matx33d shift(1, 0, -static_cast<double>(x0), 0, 1, -static_cast<double>(y0), 0, 0, 1);
    const cv::Matx33d h = shift * map.to_camera;
    const double scale = map.scale_at({kInput / 2.0, kInput / 2.0});
    if (!image.corners.set && scale > 1.0) {
      // Shrinking a rectangle: area averaging, as an antialiased resize does.
      const sam::Pt a = map.camera({-0.5, -0.5});
      const double side = scale * kInput;
      cv::Mat crop;
      const cv::Rect want(static_cast<int>(std::lround(a.x + 0.5 - x0)), static_cast<int>(std::lround(a.y + 0.5 - y0)),
                          static_cast<int>(std::lround(side)), static_cast<int>(std::lround(side)));
      cv::copyMakeBorder(src(want & cv::Rect(0, 0, src.cols, src.rows)), crop, std::max(0, -want.y),
                         std::max(0, want.y + want.height - src.rows), std::max(0, -want.x),
                         std::max(0, want.x + want.width - src.cols), cv::BORDER_REPLICATE);
      cv::resize(crop, out, cv::Size(kInput, kInput), 0, 0, cv::INTER_AREA);
    } else {
      cv::warpPerspective(src, out, h, cv::Size(kInput, kInput), cv::INTER_LINEAR | cv::WARP_INVERSE_MAP,
                          cv::BORDER_REPLICATE);
    }
  }

  void run_encoder() {
    const std::int64_t shape[4] = {1, 3, kInput, kInput};
    Ort::Value in = Ort::Value::CreateTensor<float>(memory_, input_.data(), input_.size(), shape, 4);
    const char* in_names[] = {"image"};
    std::vector<const char*> out_names;
    for (const auto& n : encoder_out_names_) out_names.push_back(n.c_str());
    features_ = engine_->encoder->Run(Ort::RunOptions{nullptr}, in_names, &in, 1, out_names.data(), out_names.size());
  }

  /// One decoder run: points in the input's pixels with their labels (the padding point added),
  /// the previous low-resolution mask as a prompt when there is one; `out` gets the new one.
  void decode(const std::vector<std::array<float, 2>>& points, const std::vector<float>& labels,
              const std::vector<float>& previous, bool with_mask, std::vector<float>& out) {
    std::vector<float> coords, labs;
    for (const auto& p : points) {
      coords.push_back(p[0]);
      coords.push_back(p[1]);
    }
    coords.push_back(0.0F);
    coords.push_back(0.0F);
    labs = labels;
    labs.push_back(-1.0F);
    const auto n = static_cast<std::int64_t>(labs.size());
    const std::int64_t cshape[3] = {1, n, 2}, lshape[2] = {1, n}, mshape[4] = {1, 1, kLowRes, kLowRes}, hshape[1] = {1};
    float has = with_mask ? 1.0F : 0.0F;
    std::vector<float> mask = previous;
    std::vector<Ort::Value> in;
    for (auto& f : features_) in.push_back(std::move(f));
    in.push_back(Ort::Value::CreateTensor<float>(memory_, coords.data(), coords.size(), cshape, 3));
    in.push_back(Ort::Value::CreateTensor<float>(memory_, labs.data(), labs.size(), lshape, 2));
    in.push_back(Ort::Value::CreateTensor<float>(memory_, mask.data(), mask.size(), mshape, 4));
    in.push_back(Ort::Value::CreateTensor<float>(memory_, &has, 1, hshape, 1));
    const char* in_names[] = {"image_embed",  "high_res_feats_0", "high_res_feats_1", "point_coords",
                              "point_labels", "mask_input",       "has_mask_input"};
    // The encoder's outputs, in its order, are the decoder's first three inputs by name.
    std::vector<const char*> names(std::begin(in_names), std::end(in_names));
    for (std::size_t i = 0; i < 3; ++i) names[i] = encoder_out_names_[i].c_str();
    const char* out_names[] = {"low_res_masks"};
    auto res = engine_->decoder->Run(Ort::RunOptions{nullptr}, names.data(), in.data(), in.size(), out_names, 1);
    for (std::size_t i = 0; i < 3; ++i) features_[i] = std::move(in[i]);  // kept for the next decode
    const float* m = res[0].GetTensorData<float>();
    out.assign(m, m + static_cast<std::size_t>(kLowRes) * kLowRes);
  }

  Param<int> threads_;
  Param<std::string> runtime_, encoder_file_, decoder_file_;
  Param<double> max_rms_;
  Param<bool> pupil_;
  bool as_pupil_ = true;
  In<out::FaceDetection> face_;
  Out<out::IrisCenter> center_;
  Out<out::IrisEllipse> ellipse_;
  Out<out::IrisSize> size_;
  Out<out::PupilCenter> pupil_center_;
  Out<out::PupilSize> pupil_size_;

  std::shared_ptr<Engine> engine_;
  Ort::MemoryInfo memory_ = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
  std::vector<std::string> encoder_out_names_;
  std::vector<float> input_;
  cv::Mat input_gray_, iris_full_, sclera_full_;
  cv::Mat crop_rgb_, input_rgb_;  // color frames: the view's part of the frame, and resampled
  std::vector<Ort::Value> features_;
  std::vector<float> iris_low_, sclera_low_, iris_next_, sclera_next_;
  bool have_ = false, has_masks_ = false;
  int lost_ = 0;
  sam::Pt last_c_, prompt_c_;
  double last_r_in_ = 0.0, prompt_r_ = 0.0;
  std::vector<double> radii_;
};

void register_sam_stage() {
  StageRegistry::instance().add({"iris.sam",
                                 "The iris in each eye's image with SAM 2.1 (a segmentation network), for videos "
                                 "of eyes in visible light: slow, for processing files.",
                                 [] { return std::make_unique<IrisSamStage>(); }});
}

}  // namespace oi
