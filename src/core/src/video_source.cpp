#include "openiris/video_source.hpp"

#include <stdexcept>

#ifdef OPENIRIS_HAVE_OPENCV

#include <algorithm>
#include <atomic>
#include <cstring>
#include <memory>
#include <mutex>

#include <opencv2/imgproc.hpp>
#include <opencv2/videoio.hpp>

#include "openiris/clock.hpp"

namespace oi {

namespace {

class VideoSource : public FrameSource {
 public:
  VideoSource(const std::vector<std::string>& files, bool loop) : loop_(loop) {
    if (files.empty() || files.size() > 2) throw std::invalid_argument("video source: give one or two files");
    for (const auto& f : files) {
      auto cam = std::make_unique<Cam>();
      cam->file = f;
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
  }

  [[nodiscard]] std::string name() const override { return "video"; }

  [[nodiscard]] std::vector<CameraInfo> cameras() const override {
    std::vector<CameraInfo> out;
    for (const auto& c : cams_) out.push_back({c->file, FrameRole::Eye, c->width, c->height, c->rate});
    return out;
  }

  [[nodiscard]] Capabilities capabilities() const override {
    Capabilities caps;
    caps.seekable = true;
    return caps;
  }

  [[nodiscard]] std::array<EyeRegion, kEyeCount> eye_mapping() const override {
    if (cams_.size() == 1) return {EyeRegion{0, {}}, EyeRegion{}};
    return {EyeRegion{0, {}}, EyeRegion{1, {}}};
  }

  void start(Pacing pacing) override {
    FrameSource::start(pacing);
    stopping_ = false;
    t0_ = now() + 0.01;
    for (auto& c : cams_) c->emitted = 0;
  }

  void stop() override { stopping_ = true; }

  bool grab(int camera, Frame& frame) override {
    if (stopping_ || camera < 0 || camera >= static_cast<int>(cams_.size())) return false;
    Cam& c = *cams_[static_cast<std::size_t>(camera)];

    const bool is_paused = paused_.load();
    const double period = is_paused ? 1.0 / 30.0 : 1.0 / rate_;
    if (pacing_ == Pacing::RealTime || is_paused) {
      if (c.next_due == 0.0 || c.next_due < now() - 0.5) c.next_due = now();
      sleep_until(c.next_due);
      c.next_due += period;
      if (stopping_) return false;
    }

    std::lock_guard lock(c.mutex);
    // Apply a seek requested since the last frame.
    const std::int64_t seek_to = seek_target_.load();
    if (seek_to >= 0 && c.seek_generation != seek_generation_.load()) {
      c.seek_generation = seek_generation_.load();
      c.capture.set(cv::CAP_PROP_POS_FRAMES, static_cast<double>(seek_to));
      c.position = seek_to;
      c.have_current = false;
    }
    if (!is_paused || !c.have_current) {
      if (c.position >= count_ || !c.capture.read(c.bgr)) {
        if (!loop_) return false;
        c.capture.set(cv::CAP_PROP_POS_FRAMES, 0);
        c.position = 0;
        if (!c.capture.read(c.bgr)) return false;
      }
      if (c.bgr.channels() == 3) {
        cv::cvtColor(c.bgr, c.gray, cv::COLOR_BGR2GRAY);
      } else if (c.bgr.channels() == 4) {
        cv::cvtColor(c.bgr, c.gray, cv::COLOR_BGRA2GRAY);
      } else {
        c.gray = c.bgr;
      }
      c.current_position = c.position++;
      c.have_current = true;
      if (camera == 0) position_.store(c.current_position);
    }

    frame.resize(c.gray.cols, c.gray.rows);
    for (int y = 0; y < c.gray.rows; ++y) {
      std::memcpy(frame.mutable_row(y), c.gray.ptr(y), static_cast<std::size_t>(c.gray.cols));
    }
    auto& info = frame.mutable_info();
    info.camera = camera;
    info.role = FrameRole::Eye;
    info.frame_number = c.emitted++;
    info.hw_timestamp = static_cast<double>(c.current_position) / rate_;
    info.host_timestamp = now();
    info.roi = Rect{0, 0, c.gray.cols, c.gray.rows};
    info.source_position = c.current_position;
    return true;
  }

  [[nodiscard]] std::int64_t frame_count() const override { return count_; }
  [[nodiscard]] std::int64_t position() const override { return position_.load(); }
  void seek(std::int64_t pos) override {
    seek_target_.store(std::clamp<std::int64_t>(pos, 0, std::max<std::int64_t>(0, count_ - 1)));
    seek_generation_.fetch_add(1);
  }
  void set_paused(bool p) override { paused_.store(p); }
  [[nodiscard]] bool paused() const override { return paused_.load(); }
  void set_looping(bool looping) override { loop_ = looping; }

 private:
  struct Cam {
    std::string file;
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
    std::uint64_t emitted = 0;
    std::uint64_t seek_generation = 0;
    double next_due = 0.0;
    std::mutex mutex;
  };

  std::vector<std::unique_ptr<Cam>> cams_;
  std::int64_t count_ = 0;
  double rate_ = 30.0;
  double t0_ = 0.0;
  bool loop_ = true;
  std::atomic<bool> stopping_{false};
  std::atomic<bool> paused_{false};
  std::atomic<std::int64_t> position_{0};
  std::atomic<std::int64_t> seek_target_{-1};
  std::atomic<std::uint64_t> seek_generation_{0};
};

}  // namespace

bool video_files_supported() { return true; }

FrameSourcePtr make_video_source(const std::vector<std::string>& files, bool loop) {
  return std::make_unique<VideoSource>(files, loop);
}

}  // namespace oi

#else  // no OpenCV

namespace oi {

bool video_files_supported() { return false; }

FrameSourcePtr make_video_source(const std::vector<std::string>&, bool) {
  throw std::runtime_error("this build of OpenIris 2 can't read video files (built without OpenCV)");
}

}  // namespace oi

#endif
