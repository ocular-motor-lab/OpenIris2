// An OMLab Mobile recording as a seekable source (SPEC 16.8, OMLAB-SPEC 2 to 4): the front camera's
// video, upright and in gray, each frame on ARKit's clock and numbered by its data row, with what
// the app measured on that frame given as the source's own outputs (PLUGINS-SPEC 9.1): ARKit's gaze
// (the reference gaze), the demos' target, ARKit's eye blend shapes and look-at point.
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cmath>
#include <mutex>
#include <stdexcept>

#include <opencv2/core.hpp>
#include <opencv2/videoio.hpp>

#include "omlab.hpp"
#include "omlab/outputs.hpp"  // the plugin's own outputs (PLUGINS-SPEC 18.10)
#include "openiris/clock.hpp"
#include "openiris/outputs.hpp"
#include "openiris/pipeline.hpp"
#include "openiris/video_source.hpp"

namespace oi::omlab {

namespace fs = std::filesystem;

namespace {

constexpr double kMatchTolerance = 0.002;  // s: the file keeps times to 1/600 s, rows are 16.7 ms apart

const char* const kBlendShapes[14] = {"eyeBlinkLeft",  "eyeLookDownLeft",  "eyeLookInLeft",  "eyeLookOutLeft",
                                      "eyeLookUpLeft", "eyeSquintLeft",    "eyeWideLeft",    "eyeBlinkRight",
                                      "eyeLookDownRight", "eyeLookInRight", "eyeLookOutRight", "eyeLookUpRight",
                                      "eyeSquintRight", "eyeWideRight"};

class OmlabSource : public FrameSource {
 public:
  OmlabSource(const fs::path& folder, bool loop, bool recorded_timing)
      : rec_(read_recording(folder)), track_(read_video_track(rec_.video_file)), loop_(loop), recorded_timing_(recorded_timing) {
    const double first = rec_.info.is_object() ? rec_.info.value("firstFrameTimestamp", 0.0) : 0.0;
    rows_ = match_rows(track_.times, rec_.times, first, kMatchTolerance, offset_);
    count_ = static_cast<std::int64_t>(track_.times.size());
    if (count_ >= 2 && track_.times.back() > 0) rate_ = static_cast<double>(count_ - 1) / track_.times.back();
    open_capture();
    // The picture as delivered, upright: turned here unless the reader turns it (OpenCV on macOS
    // and with FFmpeg follows the track's rotation; the docs of OMLab Mobile say it doesn't).
    cv::Mat probe;
    if (!capture_.read(probe) || probe.empty()) throw std::runtime_error(rec_.video_file.filename().string() + ": no frames can be read");
    opencv_zero_ = capture_.get(cv::CAP_PROP_POS_MSEC) - track_.times.front() * 1000.0;  // the reader's time of frame 0
    const bool quarter = track_.rotation == 90 || track_.rotation == 270;
    const bool already = quarter ? (probe.cols == track_.height && probe.rows == track_.width && track_.width != track_.height)
                                 : capture_.get(cv::CAP_PROP_ORIENTATION_AUTO) != 0;
    turn_ = already ? 0 : track_.rotation;
    width_ = quarter && turn_ != 0 ? probe.rows : probe.cols;
    height_ = quarter && turn_ != 0 ? probe.cols : probe.rows;
    // The columns of the app's data, by name (OMLAB-SPEC 4).
    for (const char* c : {"LeftEyeX", "LeftEyeY", "RightEyeX", "RightEyeY", "lookAtPoint0", "lookAtPoint1", "lookAtPoint2"}) {
      cols_.push_back(rec_.column(c));
    }
    for (const char* c : kBlendShapes) shape_cols_.push_back(rec_.column(c));
    open_capture();  // from the first frame again
    // The demos' target at each frame, worked out once.
    targets_.resize(static_cast<std::size_t>(count_), {std::nan(""), std::nan("")});
    for (std::size_t i = 0; i < targets_.size(); ++i) {
      double h = 0, v = 0;
      if (target_at(rec_.trials, track_.times[i] + offset_, h, v)) targets_[i] = {h, v};
    }
  }

  [[nodiscard]] std::string name() const override { return "omlab"; }
  /// The phone's camera: kept by its model, as a webcam's (the rig, PLUGINS-SPEC 8.9).
  [[nodiscard]] std::string camera_key(int) const override {
    return "omlab/" + (rec_.info.is_object() ? rec_.info.value("deviceModel", std::string("phone")) : std::string("phone"));
  }

  [[nodiscard]] std::vector<CameraInfo> cameras() const override {
    const std::string device = rec_.info.is_object() ? rec_.info.value("deviceModel", std::string()) : std::string();
    return {{"OMLab Mobile front camera" + (device.empty() ? std::string() : " (" + device + ")"), FrameRole::Face, width_,
             height_, rate_}};
  }
  [[nodiscard]] Capabilities capabilities() const override {
    Capabilities caps;
    caps.seekable = true;
    caps.hardware_timestamps = true;
    return caps;
  }
  /// One camera that sees the face: the face stage finds the eyes, as with a webcam.
  [[nodiscard]] std::array<EyeRegion, kEyeCount> eye_mapping() const override { return {EyeRegion{0, {}, {}}, EyeRegion{0, {}, {}}}; }

  void declare(Declarations& d) override {
    d.describe("OMLab Mobile", "What the OMLab app measured with each frame (ARKit)",
               "What the app measured with each frame, from its data file: ARKit's own gaze for each eye (the reference "
               "gaze, to compare with OpenIris's and to teach a calibration), the target its demos showed, ARKit's "
               "blink and look values and its look-at point.",
               "OMLAB-SPEC 4. Each frame's row of the data file, found by time (the frame's presentation time plus the "
               "first frame's ARKit time, within 2 ms). oi/gaze/reference: h = -LeftEyeX, v = LeftEyeY (ARKit's face x "
               "to the subject's left), both eyes the mean. oi/target: the demos' trial messages (Saccades' still "
               "targets, Pursuit's motion, OKN's fixation), h right and v up from the screen's center. A frame with no "
               "row: not measured.");
    reference_ = d.provide<out::GazeReference>("ARKit's gaze for each eye and both, eye in head.");
    target_ = d.provide<out::Target>("The target the app's demo showed, from the screen's center.");
    shapes_ = d.provide<out::omlab::BlendShapes>("ARKit's eye blend shapes (0 to 1).");
    look_at_ = d.provide<out::omlab::LookAt>("ARKit's look-at point, mm in the head.");
  }

  void write(const FrameSet& set, SampleBlock& sample) override {
    if (set.camera_count <= 0 || !set.frames[0]) return;
    const std::int64_t pos = set.frames[0]->info().source_position;
    if (pos < 0 || pos >= count_) return;
    const auto& [th, tv] = targets_[static_cast<std::size_t>(pos)];
    if (std::isfinite(th)) {
      auto& t = sample.write(target_, 0, Status::Good);
      t.h = th;
      t.v = tv;
    }
    const int row = rows_[static_cast<std::size_t>(pos)];
    if (row < 0) return;  // a picture with no data: not measured
    const auto r = static_cast<std::size_t>(row);
    auto val = [&](int col) { return rec_.value(r, col); };
    double lh = 0, lv = 0, rh = 0, rv = 0;
    arkit_eye_angles(val(cols_[0]), val(cols_[1]), lh, lv);
    arkit_eye_angles(val(cols_[2]), val(cols_[3]), rh, rv);
    const bool left = std::isfinite(lh) && std::isfinite(lv), right = std::isfinite(rh) && std::isfinite(rv);
    if (left || right) {
      auto& g = sample.write(reference_, 0, Status::Good);
      g.left_h = left ? lh : kNaN;
      g.left_v = left ? lv : kNaN;
      g.right_h = right ? rh : kNaN;
      g.right_v = right ? rv : kNaN;
      g.h = left && right ? (lh + rh) / 2 : left ? lh : rh;
      g.v = left && right ? (lv + rv) / 2 : left ? lv : rv;
    }
    if (std::all_of(shape_cols_.begin(), shape_cols_.end(), [](int c) { return c >= 0; }) && std::isfinite(val(shape_cols_[0]))) {
      auto& s = sample.write(shapes_, 0, Status::Good);
      double* f[14] = {&s.left_blink,  &s.left_look_down,  &s.left_look_in,  &s.left_look_out,  &s.left_look_up,
                       &s.left_squint, &s.left_wide,       &s.right_blink, &s.right_look_down, &s.right_look_in,
                       &s.right_look_out, &s.right_look_up, &s.right_squint, &s.right_wide};
      for (int i = 0; i < 14; ++i) *f[i] = val(shape_cols_[static_cast<std::size_t>(i)]);
    }
    const double ax = val(cols_[4]), ay = val(cols_[5]), az = val(cols_[6]);
    if (std::isfinite(ax) && std::isfinite(ay) && std::isfinite(az)) {
      // The face's frame (x to the subject's left, y up, z out of the face), m, to the head's (SPEC
      // 9.2: x forward, y right, z down), mm.
      sample.write(look_at_, 0, Status::Good).point = {.x = az * 1000.0, .y = -ax * 1000.0, .z = -ay * 1000.0};
    }
  }

  void start(Pacing pacing) override {
    FrameSource::start(pacing);
    stopping_ = false;
    emitted_ = 0;
    next_due_ = 0.0;
  }
  void stop() override { stopping_ = true; }

  bool grab(int camera, Frame& frame) override {
    if (stopping_ || camera != 0) return false;
    const bool is_paused = paused_.load();
    if (pacing_ == Pacing::RealTime || is_paused) {
      const double period = is_paused ? 1.0 / 30.0 : 1.0 / rate_;
      if (next_due_ == 0.0 || next_due_ < now() - 0.5) next_due_ = now();
      sleep_until(next_due_);
      next_due_ += period;
      if (stopping_) return false;
    }
    std::lock_guard lock(mutex_);
    const bool hold = paused_.load();  // again: a pause may have come while sleeping
    if (seek_generation_ != seen_seek_.load()) {
      seek_generation_ = seen_seek_.load();
      position_next_ = seek_target_.load();
      have_current_ = false;
    }
    if (!hold || !have_current_) {
      std::int64_t pos = position_next_;
      if (pos >= count_) {
        if (!loop_) return false;
        pos = 0;
      }
      if (!decode(pos)) return false;
      current_ = pos;
      position_next_ = pos + 1;
      have_current_ = true;
      position_.store(pos);
    }
    frame.resize(gray_.cols, gray_.rows);
    for (int y = 0; y < gray_.rows; ++y) std::copy_n(gray_.ptr<std::uint8_t>(y), gray_.cols, frame.mutable_row(y));
    auto& info = frame.mutable_info();
    info.camera = 0;
    info.role = FrameRole::Face;
    info.source_position = current_;
    info.roi = Rect{0, 0, gray_.cols, gray_.rows};
    const double t = track_.times[static_cast<std::size_t>(current_)] + offset_;  // ARKit's clock
    info.hw_timestamp = t;
    const int row = rows_[static_cast<std::size_t>(current_)];
    if (recorded_timing_) {
      // Reprocessing: the data row's number and ARKit's time, so the samples line up with the
      // app's rows and messages (SPEC 16.5).
      info.frame_number = row >= 0 ? static_cast<std::uint64_t>(row) : static_cast<std::uint64_t>(current_);
      info.host_timestamp = t;
      ++emitted_;
    } else {
      info.frame_number = emitted_++;
      info.host_timestamp = now();
    }
    return true;
  }

  [[nodiscard]] std::int64_t frame_count() const override { return count_; }
  [[nodiscard]] std::int64_t position() const override { return position_.load(); }
  void seek(std::int64_t pos) override {
    seek_target_.store(std::clamp<std::int64_t>(pos, 0, std::max<std::int64_t>(0, count_ - 1)));
    seen_seek_.fetch_add(1);
  }
  void set_paused(bool p) override { paused_.store(p); }
  [[nodiscard]] bool paused() const override { return paused_.load(); }
  void set_looping(bool looping) override { loop_ = looping; }

 private:
  void open_capture() {
    capture_.open(rec_.video_file.string());
    if (!capture_.isOpened()) throw std::runtime_error("can't open the video " + rec_.video_file.string());
    capture_.set(cv::CAP_PROP_ORIENTATION_AUTO, 1);
    decoded_ = 0;
  }
  // Seeks to the frame shown at `ms` (from the first frame). OpenCV on macOS takes whole
  // milliseconds (rounded down) and gives the last frame at or before them, so just past the frame's
  // own time: frames are more than a millisecond apart.
  void seek_to(double ms) { capture_.set(cv::CAP_PROP_POS_MSEC, std::max(0.0, std::ceil(ms + opencv_zero_) + 1.0)); }

  // Frame `pos` into gray_, upright. Reading on from the last frame is the usual case, checked by
  // the frame's time; a jump seeks by time (the frame's own, exact: by frame number OpenCV lands
  // frames off in a variable-rate video). Right after a seek OpenCV reports the time asked for, not
  // the frame's, so that frame is taken as it comes.
  bool decode(std::int64_t pos) {
    const double want = track_.times[static_cast<std::size_t>(pos)] * 1000.0;  // ms from the first frame
    const double half = 500.0 / std::max(rate_, 1.0);
    auto read = [&] {
      if (capture_.read(bgr_) && !bgr_.empty()) return true;
      open_capture();  // past the end, or a seek the reader couldn't do: once more from a fresh reader
      if (pos > 0) seek_to(want);
      return capture_.read(bgr_) && !bgr_.empty();
    };
    if (pos != decoded_) {
      seek_to(want);
      if (!read()) return false;
    } else {
      if (!read()) return false;
      const double t = capture_.get(cv::CAP_PROP_POS_MSEC) - opencv_zero_;
      if (std::abs(t - want) > half) {
        seek_to(want);
        if (!read()) return false;
      }
    }
    decoded_ = pos + 1;
    // Gray as every video is made gray (PLUGINS-SPEC 16.5), then turned upright.
    cv::Mat gray(bgr_.rows, bgr_.cols, CV_8U);
    bgr_to_gray(bgr_.ptr<std::uint8_t>(0), bgr_.cols, bgr_.rows, bgr_.step, bgr_.channels(), gray.ptr<std::uint8_t>(0), gray.step);
    if (turn_ == 90) cv::rotate(gray, gray_, cv::ROTATE_90_CLOCKWISE);
    else if (turn_ == 180) cv::rotate(gray, gray_, cv::ROTATE_180);
    else if (turn_ == 270) cv::rotate(gray, gray_, cv::ROTATE_90_COUNTERCLOCKWISE);
    else gray_ = gray;
    return true;
  }

  Recording rec_;
  VideoTrack track_;
  std::vector<int> rows_;  // each frame's data row, or -1
  std::vector<std::pair<double, double>> targets_;  // each frame's target (h, v), NaN when none
  std::vector<int> cols_, shape_cols_;
  double offset_ = 0;  // the first frame's ARKit time
  std::int64_t count_ = 0;
  double rate_ = 60.0;
  int width_ = 0, height_ = 0;
  int turn_ = 0;  // clockwise, done here
  bool loop_ = true;
  bool recorded_timing_ = false;

  cv::VideoCapture capture_;
  cv::Mat bgr_, gray_;
  double opencv_zero_ = std::nan("");  // OpenCV's time of the first frame (ms)
  std::int64_t decoded_ = 0;           // the frame the reader gives next
  std::mutex mutex_;
  std::int64_t position_next_ = 0;
  std::int64_t current_ = 0;
  bool have_current_ = false;
  std::uint64_t emitted_ = 0;
  double next_due_ = 0.0;
  std::uint64_t seek_generation_ = 0;
  std::atomic<std::uint64_t> seen_seek_{0};
  std::atomic<std::int64_t> seek_target_{0};
  std::atomic<bool> stopping_{false};
  std::atomic<bool> paused_{false};
  std::atomic<std::int64_t> position_{0};

  Out<out::GazeReference> reference_;
  Out<out::Target> target_;
  Out<out::omlab::BlendShapes> shapes_;
  Out<out::omlab::LookAt> look_at_;
};

}  // namespace

FrameSourcePtr make_source(const fs::path& folder, bool loop, bool recorded_timing) {
  return std::make_unique<OmlabSource>(folder, loop, recorded_timing);
}

}  // namespace oi::omlab
