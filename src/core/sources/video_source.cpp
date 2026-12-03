#include "openiris/video_source.hpp"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <stdexcept>

#ifdef OPENIRIS_HAVE_OPENCV

#include <atomic>
#include <cstring>
#include <memory>
#include <mutex>
#include <thread>

#include <opencv2/imgproc.hpp>
#include <opencv2/imgcodecs.hpp>
#include <opencv2/videoio.hpp>
#if defined(__APPLE__)
#include "camera_permission.hpp"
#endif

#include "openiris/cameras.hpp"
#include "openiris/clock.hpp"
#include "openiris/eye_model.hpp"
#include "openiris/eye_places.hpp"
#include "openiris/play_together.hpp"
#include "openiris/settings.hpp"

namespace oi {

namespace {

// Color to luminance (SPEC 8.1) in OpenCV's x86 fixed-point BT.601 arithmetic,
// (9798 R + 19235 G + 3735 B + 16384) >> 15, written out so every platform gives the same gray
// levels: OpenCV on ARM rounds differently (off by one), and a learned network trained on x86
// gray levels (webcam.eyes.saccadejs) should see the same ones everywhere.
void to_gray(const cv::Mat& image, cv::Mat& gray) {
  const int ch = image.channels();
  if (ch == 1) {
    gray = image;
    return;
  }
  gray.create(image.rows, image.cols, CV_8U);
  bgr_to_gray(image.ptr<std::uint8_t>(0), image.cols, image.rows, image.step, ch, gray.ptr<std::uint8_t>(0), gray.step);
}

class VideoSource : public FrameSource {
 public:
  VideoSource(const std::vector<std::string>& files, bool loop, const std::vector<CameraInfo>& stand_in_for)
      : loop_(loop) {
    const std::size_t most = stand_in_for.empty() ? 2 : static_cast<std::size_t>(kMaxCameras);
    if (files.empty() || files.size() > most) {
      throw std::invalid_argument(stand_in_for.empty() ? "video source: give one or two files"
                                                       : "video source: at most " + std::to_string(kMaxCameras) + " files");
    }
    if (!stand_in_for.empty() && stand_in_for.size() != files.size()) {
      throw std::invalid_argument("video source: one video per camera");
    }
    for (std::size_t i = 0; i < files.size(); ++i) {
      const auto& f = files[i];
      auto cam = std::make_unique<Cam>();
      cam->file = f;
      cam->name = f;
      if (!stand_in_for.empty()) {
        cam->role = stand_in_for[i].role;
        cam->name = "camera " + std::to_string(i) + ": " + std::filesystem::path(f).filename().string();
      }
      if (!cam->capture.open(f)) throw std::runtime_error("can't open video " + f);
      cam->width = static_cast<int>(cam->capture.get(cv::CAP_PROP_FRAME_WIDTH));
      cam->height = static_cast<int>(cam->capture.get(cv::CAP_PROP_FRAME_HEIGHT));
      cam->rate = cam->capture.get(cv::CAP_PROP_FPS);
      if (cam->rate <= 0.0 || cam->rate > 10000.0) cam->rate = 30.0;
      cam->count = static_cast<std::int64_t>(cam->capture.get(cv::CAP_PROP_FRAME_COUNT));
      cams_.push_back(std::move(cam));
    }
    count_ = cams_[0]->count;
    for (auto& c : cams_) count_ = std::min(count_, c->count);
    rate_ = cams_[0]->rate;
    play_ = std::make_unique<PlayTogether>(static_cast<int>(cams_.size()), rate_);
  }

  [[nodiscard]] std::vector<CameraInfo> cameras() const override {
    std::vector<CameraInfo> out;
    for (const auto& c : cams_) out.push_back({c->name, c->role, c->width, c->height, c->rate, true, CameraClock::File});
    return out;
  }

  void set_color(bool color) override { color_.store(color); }

  [[nodiscard]] Capabilities capabilities() const override {
    Capabilities caps;
    caps.seekable = true;
    return caps;
  }

  [[nodiscard]] std::array<EyeRegion, kEyeCount> eye_mapping() const override {
    if (cams_.size() == 1) return {EyeRegion{0, {}, {}}, EyeRegion{}};
    return {EyeRegion{0, {}, {}}, EyeRegion{1, {}, {}}};
  }

  void start(Pacing pacing) override {
    FrameSource::start(pacing);
    stopping_ = false;
    t0_ = now() + 0.01;
    // From the frame camera 0 would give next: the one it holds while paused.
    const Cam& first = *cams_[0];
    play_->restart(play_->paused() && first.have_current ? first.current_position : first.position,
                   pacing == Pacing::RealTime);
  }

  void stop() override { stopping_ = true; }

  bool grab(int camera, Frame& frame) override {
    if (stopping_ || camera < 0 || camera >= static_cast<int>(cams_.size())) return false;
    Cam& c = *cams_[static_cast<std::size_t>(camera)];

    // When this frame is due and what it shows, decided by its number as for every camera
    // (PlayTogether): the frame sets stay in step through seeks, pauses and slow reads. What it
    // shows is asked after the wait, so a seek or pause that came during it applies now.
    sleep_until(play_->due(camera));
    if (stopping_) return false;
    const PlayTogether::Next next = play_->next(camera);
    if (next.seek) {
      // To the frame the file reads next (a start, a step on), the decoder needn't move: a seek
      // makes it decode again from a key frame.
      if (*next.seek != c.position) c.capture.set(cv::CAP_PROP_POS_FRAMES, static_cast<double>(*next.seek));
      c.position = *next.seek;
      c.have_current = false;
    }
    if (!next.hold || !c.have_current) {
      if (c.position >= count_ || !c.capture.read(c.bgr)) {
        if (!loop_) return false;
        c.capture.set(cv::CAP_PROP_POS_FRAMES, 0);
        c.position = 0;
        if (!c.capture.read(c.bgr)) return false;
      }
      if (!color_.load()) to_gray(c.bgr, c.gray);
      c.current_position = c.position++;
      c.have_current = true;
      if (camera == 0) position_.store(c.current_position);
    }

    // Color only when a step uses it (SPEC 8.1); held frames are converted again from the decoded one.
    if (color_.load()) {
      bgr_to_yuv420(c.bgr.ptr<std::uint8_t>(0), c.bgr.cols, c.bgr.rows, c.bgr.step, c.bgr.channels(), frame);
    } else {
      frame.resize(c.gray.cols, c.gray.rows);
      for (int y = 0; y < c.gray.rows; ++y) {
        std::memcpy(frame.mutable_row(y), c.gray.ptr(y), static_cast<std::size_t>(c.gray.cols));
      }
    }
    auto& info = frame.mutable_info();
    info.camera = camera;
    info.role = c.role;
    info.frame_number = next.number;
    info.hw_timestamp = static_cast<double>(c.current_position) / rate_;
    info.host_timestamp = now();
    info.roi = Rect{0, 0, frame.width(), frame.height()};
    info.source_position = c.current_position;
    return true;
  }

  [[nodiscard]] std::int64_t frame_count() const override { return count_; }
  [[nodiscard]] std::int64_t position() const override { return position_.load(); }
  void seek(std::int64_t pos) override {
    play_->seek(std::clamp<std::int64_t>(pos, 0, std::max<std::int64_t>(0, count_ - 1)));
  }
  void set_paused(bool p) override { play_->set_paused(p); }
  [[nodiscard]] bool paused() const override { return play_->paused(); }
  void set_looping(bool looping) override { loop_ = looping; }

 private:
  // Each camera's, touched only by its thread once started.
  struct Cam {
    std::string file;
    std::string name;  // as cameras() gives it
    FrameRole role = FrameRole::Eye;
    cv::VideoCapture capture;
    cv::Mat bgr;
    cv::Mat gray;
    int width = 0;
    int height = 0;
    double rate = 30.0;
    std::int64_t count = 0;
    std::int64_t position = 0;          // next frame to read
    std::int64_t current_position = 0;  // frame currently held
    bool have_current = false;
  };

  std::vector<std::unique_ptr<Cam>> cams_;
  std::unique_ptr<PlayTogether> play_;
  std::int64_t count_ = 0;
  double rate_ = 30.0;
  double t0_ = 0.0;
  bool loop_ = true;
  std::atomic<bool> color_{false};  // yuv420 frames: a step uses color
  std::atomic<bool> stopping_{false};
  std::atomic<std::int64_t> position_{0};
};

/// Sample videos decoded into memory and looped forever, like a live camera.
class SampleLoopSource : public FrameSource {
 public:
  // Choosing the sample videos (a profile, the source list, the app restoring the last profile)
  // only reads each file's size and rate: the decoding waits for Start (open()), like a camera.
  SampleLoopSource(const std::vector<std::string>& files, double frame_rate) : requested_rate_(frame_rate) {
    if (files.empty() || files.size() > 2) throw std::invalid_argument("sample videos: give one or two files");
    cams_.resize(files.size());
    for (std::size_t i = 0; i < files.size(); ++i) {
      cv::VideoCapture cap;
      if (!cap.open(files[i])) throw std::runtime_error("can't open video " + files[i]);
      cams_[i].file = files[i];
      cams_[i].width = static_cast<int>(cap.get(cv::CAP_PROP_FRAME_WIDTH));
      cams_[i].height = static_cast<int>(cap.get(cv::CAP_PROP_FRAME_HEIGHT));
      if (i == 0) file_rate_ = cap.get(cv::CAP_PROP_FPS);
    }
    if (file_rate_ <= 0.0 || file_rate_ > 10000.0) file_rate_ = 30.0;
    rate_ = requested_rate_ > 0 ? requested_rate_ : file_rate_;
  }

  // Decodes the files into memory, the first time tracking starts; later starts reuse them.
  void open() override {
    if (length_ > 0) return;
    // Cap memory: very long videos keep only their first part.
    constexpr std::size_t kMaxBytes = std::size_t{1} << 30;
    const std::size_t per_camera = kMaxBytes / cams_.size();
    // Each file is decoded on its own thread: loading takes half as long.
    std::vector<Cam> loaded(cams_.size());
    std::vector<std::string> errors(cams_.size());
    std::vector<std::thread> loaders;
    for (std::size_t i = 0; i < cams_.size(); ++i) {
      loaders.emplace_back([&, i] {
        try {
          load(cams_[i].file, per_camera, loaded[i]);
        } catch (const std::exception& e) {
          errors[i] = e.what();
        }
      });
    }
    for (auto& t : loaders) t.join();
    for (const auto& e : errors) {
      if (!e.empty()) throw std::runtime_error(e);
    }
    // Both cameras loop together: use the shorter length.
    std::size_t n = loaded[0].frames.size();
    for (const auto& c : loaded) n = std::min(n, c.frames.size());
    for (auto& c : loaded) c.frames.resize(n);
    std::lock_guard lock(cams_mutex_);  // the sizes may differ from what the files' headers said
    cams_ = std::move(loaded);
    length_ = n;
  }

  // Keeps the decoded frames: they hold no hardware, and the next Start needn't decode again.
  void close() override {}

  [[nodiscard]] std::vector<CameraInfo> cameras() const override {
    std::lock_guard lock(cams_mutex_);
    std::vector<CameraInfo> out;
    for (const auto& c : cams_) out.push_back({c.file, FrameRole::Eye, c.width, c.height, rate_, false, CameraClock::File});
    return out;
  }

  [[nodiscard]] std::array<EyeRegion, kEyeCount> eye_mapping() const override {
    if (cams_.size() == 1) return {EyeRegion{0, {}, {}}, EyeRegion{}};
    return {EyeRegion{0, {}, {}}, EyeRegion{1, {}, {}}};
  }

  void declare_settings(Settings& settings) override { settings_ = &settings; }
  // The rate the sample videos play at, as if from a camera this fast; 0 plays them at their own rate.
  [[nodiscard]] std::optional<NumberLimits> frame_rate_limits() const override { return NumberLimits{0, 5000, requested_rate_}; }

  void start(Pacing pacing) override {
    open();  // the engine has opened it already; anyone else starting it directly hasn't
    FrameSource::start(pacing);
    if (settings_) {
      const double r = read_frame_rate(*settings_->snapshot(), id(), requested_rate_);
      rate_ = r > 0 ? r : file_rate_;
    }
    stopping_ = false;
    t0_ = now() + 0.01;
    for (auto& c : cams_) c.emitted = 0;
  }

  void stop() override { stopping_ = true; }

  bool grab(int camera, Frame& frame) override {
    if (stopping_ || camera < 0 || camera >= static_cast<int>(cams_.size())) return false;
    Cam& c = cams_[static_cast<std::size_t>(camera)];
    const std::uint64_t n = c.emitted;
    // Frame n is due at t0 + n / rate: both cameras stay in step and never drift.
    const double due = t0_ + static_cast<double>(n) / rate_;
    if (pacing_ == Pacing::RealTime) {
      sleep_until(due);
      if (stopping_) return false;
    }
    const std::size_t index = static_cast<std::size_t>(n % length_);
    frame.resize(c.width, c.height);
    const auto& px = c.frames[index];
    for (int y = 0; y < c.height; ++y) {
      std::memcpy(frame.mutable_row(y), px.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(c.width),
                  static_cast<std::size_t>(c.width));
    }
    auto& info = frame.mutable_info();
    info.camera = camera;
    info.role = FrameRole::Eye;
    info.frame_number = n;
    info.hw_timestamp = static_cast<double>(n) / rate_;
    info.host_timestamp = pacing_ == Pacing::RealTime ? now() : due;
    info.roi = Rect{0, 0, c.width, c.height};
    info.source_position = static_cast<std::int64_t>(index);
    c.emitted = n + 1;
    return true;
  }

 private:
  struct Cam {
    std::string file;
    int width = 0;
    int height = 0;
    std::vector<std::vector<std::uint8_t>> frames;
    std::uint64_t emitted = 0;  // touched only by this camera's thread
  };

  /// Decodes a file into `cam` (empty), up to `max_bytes` of pixels.
  static void load(const std::string& file, std::size_t max_bytes, Cam& cam) {
    cv::VideoCapture cap;
    if (!cap.open(file)) throw std::runtime_error("can't open video " + file);
    cam.file = file;
    cv::Mat bgr;
    cv::Mat gray;
    std::size_t bytes = 0;
    while (cap.read(bgr)) {
      to_gray(bgr, gray);
      if (cam.width == 0) {
        cam.width = gray.cols;
        cam.height = gray.rows;
      }
      if (gray.cols != cam.width || gray.rows != cam.height) break;
      const std::size_t n = static_cast<std::size_t>(gray.cols) * static_cast<std::size_t>(gray.rows);
      if (bytes + n > max_bytes) break;
      std::vector<std::uint8_t> px(n);
      for (int y = 0; y < gray.rows; ++y) {
        std::memcpy(px.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(gray.cols), gray.ptr(y),
                    static_cast<std::size_t>(gray.cols));
      }
      cam.frames.push_back(std::move(px));
      bytes += n;
    }
    if (cam.frames.empty()) throw std::runtime_error("no frames in video " + file);
  }

  mutable std::mutex cams_mutex_;  // cameras() may be asked while open() decodes
  std::vector<Cam> cams_;
  std::size_t length_ = 0;
  double requested_rate_ = 0.0;
  double file_rate_ = 30.0;
  double rate_ = 30.0;
  double t0_ = 0.0;
  Settings* settings_ = nullptr;
  std::atomic<bool> stopping_{false};
};

class WebcamSource : public FrameSource {
 public:
  // Only remembers what to ask for: the camera is opened when tracking starts (open()).
  WebcamSource(int index, int width, int height, double fps)
      : want_width_(width), want_height_(height), want_fps_(fps), index_(index) {
    width_ = width;
    height_ = height;
    rate_ = fps;
  }

  // Which device and what to ask it for are the standard camera settings (D538): `camera0.device` and `camera0.size`, and the
  // source's `frame_rate`; the camera gives the size and rate it has nearest (UI-SPEC 13.3). The webcam has no extras.
  void declare_settings(Settings& settings) override { settings_ = &settings; }
  [[nodiscard]] std::optional<NumberLimits> frame_rate_limits() const override { return NumberLimits{1, 1000, want_fps_}; }
  [[nodiscard]] std::vector<CameraMode> frame_modes() const override {
    return {{640, 480, 30}, {1280, 720, 30}, {1920, 1080, 30}};  // what webcams commonly give; a camera gives the nearest it has
  }
  [[nodiscard]] std::optional<CameraControls> camera_controls(int camera) const override {
    if (camera != 0) return std::nullopt;
    CameraControls c;
    c.device = IntLimits{0, 99, index_};
    c.size = CameraSize{{16, 7680, want_width_}, {16, 4320, want_height_}};
    return c;
  }

  void open() override {
    if (capture_.isOpened()) return;
    if (settings_) {
      const auto snap = settings_->snapshot();
      CameraValues v;
      v.device = index_;
      v.width = want_width_;
      v.height = want_height_;
      read_camera_values(*snap, id(), 0, v);
      index_ = v.device;
      want_width_ = v.width;
      want_height_ = v.height;
      want_fps_ = read_frame_rate(*snap, id(), want_fps_);
    }
    const int index = index_;
    const int width = want_width_;
    const int height = want_height_;
    const double fps = want_fps_;
#if defined(__APPLE__)
    // The first time, macOS asks the person and opens nothing until they answer: wait for that (this runs on the
    // engine's start worker, not the window's thread), then open.
    if (const auto why = wait_for_camera_permission(); !why.empty()) throw std::runtime_error(why);
    // macOS's own camera API (OpenCV would also try depth-camera drivers first).
    const bool opened = capture_.open(index, cv::CAP_AVFOUNDATION);
    if (!opened) {
      throw std::runtime_error("can't open camera " + std::to_string(index) +
                               " (camera access is allowed, so another program may be using it)");
    }
#else
    if (!capture_.open(index)) throw std::runtime_error("can't open camera " + std::to_string(index));
#endif
    // Many webcams give their larger sizes at full rate only compressed (MJPG): ask for it. Those
    // that can't ignore it.
    capture_.set(cv::CAP_PROP_FOURCC, cv::VideoWriter::fourcc('M', 'J', 'P', 'G'));
    capture_.set(cv::CAP_PROP_FRAME_WIDTH, width);
    capture_.set(cv::CAP_PROP_FRAME_HEIGHT, height);
    capture_.set(cv::CAP_PROP_FPS, fps);
    width_ = static_cast<int>(capture_.get(cv::CAP_PROP_FRAME_WIDTH));
    height_ = static_cast<int>(capture_.get(cv::CAP_PROP_FRAME_HEIGHT));
    rate_ = capture_.get(cv::CAP_PROP_FPS);
    if (rate_ <= 0 || rate_ > 10000) rate_ = 30.0;
  }

  void close() override { capture_.release(); }

  [[nodiscard]] std::vector<CameraInfo> cameras() const override {
    return {{"webcam " + std::to_string(index_), FrameRole::Face, width_, height_, rate_, true, CameraClock::Arrival}};
  }
  void set_color(bool color) override { color_ = color; }
  // A webcam films the face: both eyes, found in every frame by a face stage (webcam.face.mediapipe).
  [[nodiscard]] std::array<EyeRegion, kEyeCount> eye_mapping() const override { return {EyeRegion{0, {}, {}}, EyeRegion{0, {}, {}}}; }
  void start(Pacing pacing) override {
    FrameSource::start(pacing);
    stopping_ = false;
    n_ = 0;
  }
  void stop() override { stopping_ = true; }
  bool grab(int camera, Frame& frame) override {
    if (stopping_ || camera != 0) return false;
    // The camera paces itself. A live camera never ends: a read that fails (macOS drops one now and
    // then, often right after opening) is retried; only a camera silent for 5 s is an error, not
    // "the source ended", which would stop tracking as if a file were done.
    const double since = now();
    while (!capture_.read(bgr_)) {
      if (stopping_) return false;
      if (now() - since > 5.0) {
        throw std::runtime_error("camera " + std::to_string(index_) + " stopped sending frames (none for 5 s)");
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    const double arrival = now();
    if (color_) {
      bgr_to_yuv420(bgr_.ptr<std::uint8_t>(0), bgr_.cols, bgr_.rows, bgr_.step, bgr_.channels(), frame);
    } else {
      to_gray(bgr_, gray_);
      frame.resize(gray_.cols, gray_.rows);
      for (int y = 0; y < gray_.rows; ++y) std::memcpy(frame.mutable_row(y), gray_.ptr(y), static_cast<std::size_t>(gray_.cols));
    }
    auto& info = frame.mutable_info();
    info.camera = 0;
    info.role = FrameRole::Face;
    info.frame_number = n_++;
    info.hw_timestamp = arrival;  // no hardware clock: the arrival time stands in
    info.host_timestamp = arrival;
    info.roi = Rect{0, 0, frame.width(), frame.height()};
    info.source_position = -1;
    return true;
  }

 private:
  int want_width_ = 1280;
  int want_height_ = 720;
  double want_fps_ = 30;
  int index_;
  Settings* settings_ = nullptr;
  cv::VideoCapture capture_;
  cv::Mat bgr_, gray_;
  bool color_ = false;  // yuv420 frames: a step uses color (set before the camera thread starts)
  int width_ = 0, height_ = 0;
  double rate_ = 30;
  std::uint64_t n_ = 0;
  std::atomic<bool> stopping_{false};
};

}  // namespace

bool video_files_supported() { return true; }

GrayImage read_gray_image(const std::string& path) {
  GrayImage out;
  const cv::Mat color = cv::imread(path, cv::IMREAD_UNCHANGED);
  if (color.empty()) return out;
  cv::Mat m;
  to_gray(color.depth() == CV_8U ? color : cv::Mat(), m);
  if (m.empty()) m = cv::imread(path, cv::IMREAD_GRAYSCALE);  // 16-bit images: OpenCV's conversion
  out.width = m.cols;
  out.height = m.rows;
  out.pixels.resize(static_cast<std::size_t>(m.cols) * static_cast<std::size_t>(m.rows));
  for (int y = 0; y < m.rows; ++y) std::memcpy(out.pixels.data() + static_cast<std::size_t>(y) * m.cols, m.ptr(y), static_cast<std::size_t>(m.cols));
  return out;
}

FrameSourcePtr make_webcam_source(int index, int width, int height, double fps) {
  return std::make_unique<WebcamSource>(index, width, height, fps);
}

FrameSourcePtr make_video_source(const std::vector<std::string>& files, bool loop, const std::vector<CameraInfo>& stand_in_for) {
  return std::make_unique<VideoSource>(files, loop, stand_in_for);
}

FrameSourcePtr make_sample_loop_source(const std::vector<std::string>& files, double frame_rate) {
  return std::make_unique<SampleLoopSource>(files, frame_rate);
}

}  // namespace oi

#else  // no OpenCV

namespace oi {

bool video_files_supported() { return false; }

GrayImage read_gray_image(const std::string&) { return {}; }

FrameSourcePtr make_video_source(const std::vector<std::string>&, bool, const std::vector<CameraInfo>&) {
  throw std::runtime_error("this build of OpenIris 2 can't read video files (built without OpenCV)");
}

FrameSourcePtr make_sample_loop_source(const std::vector<std::string>&, double) {
  throw std::runtime_error("this build of OpenIris 2 can't read video files (built without OpenCV)");
}

FrameSourcePtr make_webcam_source(int, int, int, double) {
  throw std::runtime_error("this build of OpenIris 2 can't use webcams (built without OpenCV)");
}

}  // namespace oi

#endif

namespace oi {

void bgr_to_gray(const std::uint8_t* src, int width, int height, std::size_t src_stride, int channels, std::uint8_t* dst,
                 std::size_t dst_stride) {
  for (int y = 0; y < height; ++y) {
    const std::uint8_t* p = src + static_cast<std::size_t>(y) * src_stride;
    std::uint8_t* q = dst + static_cast<std::size_t>(y) * dst_stride;
    if (channels == 1) {
      for (int x = 0; x < width; ++x) q[x] = p[x];
      continue;
    }
    for (int x = 0; x < width; ++x, p += channels) {
      q[x] = static_cast<std::uint8_t>((p[2] * 9798 + p[1] * 19235 + p[0] * 3735 + 16384) >> 15);  // B, G, R
    }
  }
}

void bgr_to_yuv420(const std::uint8_t* src, int width, int height, std::size_t src_stride, int channels, Frame& frame) {
  frame.resize(width, height, PixelFormat::Yuv420);
  bgr_to_gray(src, width, height, src_stride, channels, frame.mutable_data(), static_cast<std::size_t>(frame.stride()));
  const int cw = frame.chroma_width();
  for (int cy = 0; cy < frame.chroma_height(); ++cy) {
    std::uint8_t* u = frame.mutable_u_row(cy);
    std::uint8_t* v = frame.mutable_v_row(cy);
    if (channels == 1) {
      std::fill_n(u, cw, std::uint8_t{128});
      std::fill_n(v, cw, std::uint8_t{128});
      continue;
    }
    const int rows = std::min(2, height - 2 * cy);
    for (int cx = 0; cx < cw; ++cx) {
      const int cols = std::min(2, width - 2 * cx);
      int b = 0, g = 0, r = 0;
      for (int dy = 0; dy < rows; ++dy) {
        const std::uint8_t* p = src + static_cast<std::size_t>(2 * cy + dy) * src_stride + static_cast<std::size_t>(2 * cx * channels);
        for (int dx = 0; dx < cols; ++dx, p += channels) {
          b += p[0];
          g += p[1];
          r += p[2];
        }
      }
      // Full-range BT.601 in 15-bit fixed point, from the block's mean, rounded:
      // U = 128 - 0.168736 R - 0.331264 G + 0.5 B, V = 128 + 0.5 R - 0.418688 G - 0.081312 B.
      const int scale = rows * cols * 32768;
      const int du = -5529 * r - 10855 * g + 16384 * b;
      const int dv = 16384 * r - 13720 * g - 2664 * b;
      u[cx] = static_cast<std::uint8_t>(std::min(255, (du + 128 * scale + scale / 2) / scale));
      v[cx] = static_cast<std::uint8_t>(std::min(255, (dv + 128 * scale + scale / 2) / scale));
    }
  }
}

std::vector<std::string> find_sample_videos() {
  namespace fs = std::filesystem;
  // Where OPENIRIS_SAMPLE_VIDEOS says; this repository's sample-videos, on the computer it was built
  // on; or one in the folder it runs from.
  std::vector<fs::path> folders;
  if (const char* env = std::getenv("OPENIRIS_SAMPLE_VIDEOS"); env && *env) folders.emplace_back(env);
#if defined(OPENIRIS_SOURCE_DIR)
  folders.push_back(fs::path(OPENIRIS_SOURCE_DIR) / "sample-videos");
#endif
  std::error_code ec;
  if (const fs::path cwd = fs::current_path(ec); !ec) folders.push_back(cwd / "sample-videos");
  for (const auto& f : folders) {
    const fs::path left = f / "JorgeLeft.mp4";
    const fs::path right = f / "JorgeRight.mp4";
    if (fs::is_regular_file(left, ec) && fs::is_regular_file(right, ec)) return {left.string(), right.string()};
  }
  return {};
}

}  // namespace oi
