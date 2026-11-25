// The real headset through Varjo's Native SDK (Windows; built only where the SDK is found). Ported in
// behavior from the old OpenIris's plugin (ocular-motor-lab/VarjoOpenIris: Varjo's streaming example
// with a callback into C#), with its lessons kept (VARJO-SPEC 1):
// - the eye camera stream (varjo_StreamType_EyeCamera), 8-bit gray, both channels, CPU buffers;
// - the size, rate and row stride from the stream's configuration, not fixed in the code;
// - nothing allocated per frame: each image is copied from Varjo's buffer into a ring allocated
//   when the headset opens, then into the engine's frame;
// - Varjo's callback returns at once (Varjo drops frames that arrive while it runs).
// New: the head's pose at each frame, and Varjo's own gaze, into the frame record.
//
// The head's pose: an XR-4's eye camera frames come with none (hmdPose is the identity, VARJO-SPEC 9
// question 2, seen 2026-11-20 with Varjo Base 4.16), so it's Varjo's own head pose from its frame loop
// (varjo_WaitSync, varjo_FrameGetPose: 75 Hz, each for its display time) on a session of its own,
// interpolated to each eye camera frame's time. A headset whose frames do carry a pose uses that.
//
// Written against the SDK 4.5 headers; run on an XR-4 with SDK 4.14 and Varjo Base 4.16 (2026-11-20).
#include <Varjo.h>
#include <Varjo_datastream.h>
#include <Varjo_types_datastream.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "openiris/clock.hpp"
#include "openiris/head_angles.hpp"
#include "openiris/log.hpp"
#include "varjo.hpp"
#include "varjo_display.hpp"
#include "varjo_headset.hpp"

namespace oi::varjo {

namespace {

constexpr int kSlots = 16;      // frames waiting per camera: 80 ms at 200 Hz
constexpr int kGazeBatch = 64;  // gaze samples read at once
constexpr auto kGazeWait = std::chrono::milliseconds(10);  // the longest a frame waits for its gaze
constexpr double kSameTime = 1e-4;  // s: a gaze sample this close to a frame's time is that frame's
constexpr int kPoses = 64;      // the head's poses from Varjo's frame loop kept: 0.85 s at 75 Hz
constexpr double kPoseReach = 0.02;  // s: a frame beyond the poses kept takes the nearest this close

// A pose matrix that says nothing: all zeros, or the identity (an XR-4's eye camera frames).
bool no_pose(const double (&m)[16]) {
  bool zero = true, identity = true;
  for (int i = 0; i < 16; ++i) {
    zero = zero && m[i] == 0.0;
    identity = identity && m[i] == (i % 5 == 0 ? 1.0 : 0.0);
  }
  return zero || identity;
}

// The head between two of its poses, `f` of the way from `a` to `b`. Within one of Varjo's display
// frames (13 ms) the head turns a few degrees at most, where a normalized lerp is a slerp.
HeadPose between(const HeadPose& a, const HeadPose& b, double f) {
  Quaternion qb = b.orientation;
  const Quaternion& qa = a.orientation;
  if (qa.w * qb.w + qa.x * qb.x + qa.y * qb.y + qa.z * qb.z < 0) qb = {.w = -qb.w, .x = -qb.x, .y = -qb.y, .z = -qb.z};
  Quaternion q{.w = qa.w + f * (qb.w - qa.w),
               .x = qa.x + f * (qb.x - qa.x),
               .y = qa.y + f * (qb.y - qa.y),
               .z = qa.z + f * (qb.z - qa.z)};
  const double n = std::sqrt(q.w * q.w + q.x * q.x + q.y * q.y + q.z * q.z);
  q = {.w = q.w / n, .x = q.x / n, .y = q.y / n, .z = q.z / n};
  HeadPose p;
  p.orientation = q;
  p.euler = euler_zyx_from_quaternion(q);
  p.position = {.x = a.position.x + f * (b.position.x - a.position.x),
                .y = a.position.y + f * (b.position.y - a.position.y),
                .z = a.position.z + f * (b.position.z - a.position.z)};
  return p;
}

std::string varjo_error(varjo_Session* session) {
  const varjo_Error e = varjo_GetError(session);
  if (e == varjo_NoError) return {};
  const char* d = varjo_GetErrorDesc(e);
  return d != nullptr ? std::string(d) : "error " + std::to_string(e);
}

void check(varjo_Session* session, const std::string& what) {
  const std::string e = varjo_error(session);
  if (!e.empty()) throw std::runtime_error("Varjo: " + what + ": " + e);
}

class VarjoHeadset final : public Headset {
 public:
  VarjoHeadset(bool swap_eyes, bool gaze, FrameRecord& record) : record_(record), swap_(swap_eyes), gaze_(gaze) {
    if (varjo_IsAvailable() != varjo_True) {
      throw std::runtime_error("Varjo: no Varjo system found. Is Varjo Base running, with the headset connected?");
    }
    session_ = varjo_SessionInit();
    if (session_ == nullptr) throw std::runtime_error("Varjo: couldn't open a session with Varjo Base (varjo_SessionInit)");
    try {
      find_stream();
      if (gaze_) init_gaze();
      for (auto& camera : slots_) {
        for (auto& s : camera) s.pixels.assign(static_cast<std::size_t>(stream_.width) * stream_.height, 0);
      }
    } catch (...) {
      varjo_SessionShutDown(session_);
      throw;
    }
    // The head's pose, from Varjo's frame loop on a session of its own (its varjo_WaitSync blocks).
    pose_session_ = varjo_SessionInit();
    if (pose_session_ == nullptr) {
      log_warning("varjo", "couldn't open a second session with Varjo Base for the head's pose: only a pose that "
                           "comes with the eye camera frames is given");
    }
  }

  ~VarjoHeadset() override {
    stop();
    if (pose_session_ != nullptr) varjo_SessionShutDown(pose_session_);
    varjo_SessionShutDown(session_);
  }

  [[nodiscard]] StreamInfo stream() const override { return stream_; }

  void start() override {
    {
      std::lock_guard lock(mutex_);
      stopping_ = false;
      written_ = {0, 0};
      read_ = {0, 0};
    }
    if (pose_session_ != nullptr) {
      {
        std::lock_guard lock(pose_mutex_);
        pose_count_ = 0;
      }
      pose_stop_ = false;
      pose_thread_ = std::thread([this] { follow_head(); });  // before the frames, so their poses are there
    }
    varjo_StartDataStream(session_, stream_id_, varjo_ChannelFlag_Left | varjo_ChannelFlag_Right, &VarjoHeadset::on_frame,
                          this);
    check(session_, "starting the eye camera stream");
    streaming_ = true;
    if (gaze_) gaze_thread_ = std::thread([this] { poll_gaze(); });
  }

  void stop() override {
    {
      std::lock_guard lock(mutex_);
      stopping_ = true;
    }
    cv_.notify_all();
    if (streaming_.exchange(false)) {
      // After it returns, no more callbacks (the SDK says so).
      varjo_StopDataStream(session_, stream_id_);
    }
    {
      std::lock_guard lock(gaze_mutex_);  // a frame waiting for its gaze: no longer
    }
    gaze_cv_.notify_all();
    if (gaze_thread_.joinable()) gaze_thread_.join();
    pose_stop_ = true;  // Varjo's frame loop runs on (75 Hz) with or without the headset worn
    if (pose_thread_.joinable()) pose_thread_.join();
    display_.show({});  // a target left up: the application again
  }

  void show_target(const ShownTarget& target) override { display_.show(target); }
  void show_background(double level) override { display_.set_background(level); }
  [[nodiscard]] bool target_shown() const override { return display_.shown(); }

  bool grab(int camera, Frame& frame) override {
    const auto c = static_cast<std::size_t>(camera);
    std::unique_lock lock(mutex_);
    cv_.wait(lock, [&] { return stopping_ || written_[c] > read_[c]; });
    if (stopping_) return false;
    // Fallen behind by more than the ring: the oldest were overwritten (the frame numbers jump).
    if (written_[c] - read_[c] > kSlots) read_[c] = written_[c] - kSlots;
    const Slot& s = slots_[c][read_[c] % kSlots];
    ++read_[c];
    frame.resize(stream_.width, stream_.height);
    for (int y = 0; y < stream_.height; ++y) {
      std::memcpy(frame.mutable_row(y), s.pixels.data() + static_cast<std::size_t>(y) * stream_.width,
                  static_cast<std::size_t>(stream_.width));
    }
    auto& info = frame.mutable_info();
    info.camera = camera;
    info.role = FrameRole::Eye;
    info.frame_number = s.frame_number;
    info.hw_timestamp = s.time;
    info.host_timestamp = s.arrival;
    info.roi = Rect{0, 0, stream_.width, stream_.height};
    info.source_position = -1;
    const double time = s.time;
    lock.unlock();
    if (gaze_) wait_for_gaze(time);
    return true;
  }

 private:
  // Varjo's gaze sample for a frame has the frame's own time and comes about 2.6 ms after it (at
  // most 4 seen, VARJO-SPEC 8.1): the frame waits for it, so the source finds it when it writes the
  // frame set. At most kGazeWait: a sample Varjo skips doesn't hold the frames up.
  void wait_for_gaze(double time) {
    GazeSample g;
    std::unique_lock lock(gaze_mutex_);
    gaze_cv_.wait_for(lock, kGazeWait, [&] { return !streaming_.load() || record_.gaze_near(time, kSameTime, g); });
  }

  struct Slot {
    std::vector<std::uint8_t> pixels;  // width x height, rows packed
    std::uint64_t frame_number = 0;
    double time = 0;
    double arrival = 0;
  };

  void find_stream() {
    const std::int32_t count = varjo_GetDataStreamConfigCount(session_);
    check(session_, "listing the data streams");
    std::vector<varjo_StreamConfig> configs(static_cast<std::size_t>(std::max(0, count)));
    if (count > 0) varjo_GetDataStreamConfigs(session_, configs.data(), count);
    check(session_, "reading the data streams");
    const varjo_ChannelFlag both = varjo_ChannelFlag_Left | varjo_ChannelFlag_Right;
    for (const auto& c : configs) {
      if (c.streamType == varjo_StreamType_EyeCamera && c.bufferType == varjo_BufferType_CPU &&
          c.format == varjo_TextureFormat_Y8_UNORM && (c.channelFlags & both) == both) {
        stream_id_ = c.streamId;
        stream_ = {c.width, c.height, static_cast<double>(c.frameRate)};
        return;
      }
    }
    throw std::runtime_error(
        "Varjo: this headset offers no eye camera stream (8-bit, both eyes, in memory). It may have to be allowed in "
        "Varjo Base (VARJO-SPEC 9, question 8).");
  }

  void init_gaze() {
    if (varjo_IsGazeAllowed(session_) != varjo_True) {
      log_warning("varjo", "Varjo's gaze isn't allowed (Varjo Base's privacy settings): varjo/gaze will be not measured");
      gaze_ = false;
      return;
    }
    // Unfiltered, at the highest rate: for research, not for rendering.
    varjo_GazeParameters params[2] = {
        {varjo_GazeParametersKey_OutputFilterType, varjo_GazeParametersValue_OutputFilterNone},
        {varjo_GazeParametersKey_OutputFrequency, varjo_GazeParametersValue_OutputFrequencyMaximumSupported}};
    varjo_GazeInitWithParameters(session_, params, 2);
    const std::string e = varjo_error(session_);
    if (!e.empty()) {
      log_warning("varjo", "Varjo's gaze couldn't start (" + e + "): varjo/gaze will be not measured");
      gaze_ = false;
    }
  }

  static void on_frame(const varjo_StreamFrame* frame, varjo_Session* session, void* user) {
    static_cast<VarjoHeadset*>(user)->handle(frame, session);
  }

  // On Varjo's thread, one frame at a time: copy, record, return.
  void handle(const varjo_StreamFrame* frame, varjo_Session* session) {
    if (frame == nullptr || frame->type != varjo_StreamType_EyeCamera) return;
    const double arrival = now();
    const auto number = static_cast<std::uint64_t>(frame->frameNumber);
    const double time = static_cast<double>(frame->metadata.eyeCamera.timestamp) * 1e-9;
    // The pose first: the source looks it up once the frames are delivered (VARJO-SPEC 10). The one
    // that came with the frame if there is one; otherwise the head's pose from Varjo's frame loop at
    // the frame's time (an XR-4's frames come with the identity: VARJO-SPEC 9, question 2).
    double m[16];
    for (int i = 0; i < 16; ++i) m[i] = frame->hmdPose.value[i];
    HeadPose head;
    if (!no_pose(m)) {
      record_.put_pose(number, time, head_pose_from_varjo(m));
    } else if (pose_at(time, head)) {
      record_.put_pose(number, time, head);
    }

    std::array<bool, 2> got{false, false};
    {
      std::lock_guard lock(mutex_);
      if (stopping_) return;
      for (varjo_ChannelIndex ch : {varjo_ChannelIndex_Left, varjo_ChannelIndex_Right}) {
        if ((frame->channels & (1ull << ch)) == 0 || (frame->dataFlags & varjo_DataFlag_Buffer) == 0) continue;
        const varjo_BufferId id = varjo_GetBufferId(session, frame->id, frame->frameNumber, ch);
        if (id == varjo_InvalidId) continue;
        varjo_LockDataStreamBuffer(session, id);
        const varjo_BufferMetadata meta = varjo_GetBufferMetadata(session, id);
        const auto* data = static_cast<const std::uint8_t*>(varjo_GetBufferCPUData(session, id));
        const std::size_t camera = swap_ ? static_cast<std::size_t>(1 - ch) : static_cast<std::size_t>(ch);
        if (data != nullptr && meta.format == varjo_TextureFormat_Y8_UNORM && meta.width == stream_.width &&
            meta.height == stream_.height && meta.rowStride >= meta.width) {
          Slot& s = slots_[camera][written_[camera] % kSlots];
          for (int y = 0; y < stream_.height; ++y) {
            std::memcpy(s.pixels.data() + static_cast<std::size_t>(y) * stream_.width,
                        data + static_cast<std::size_t>(y) * static_cast<std::size_t>(meta.rowStride),
                        static_cast<std::size_t>(stream_.width));
          }
          s.frame_number = number;
          s.time = time;
          s.arrival = arrival;
          got[camera] = true;
        }
        varjo_UnlockDataStreamBuffer(session, id);
      }
      // Both or neither: a frame with one eye's image would have no partner.
      if (got[0] && got[1]) {
        ++written_[0];
        ++written_[1];
      }
    }
    cv_.notify_all();
  }

  // Varjo's frame loop, on its own session: the head's pose for each of Varjo's display frames (75 Hz),
  // predicted for its display time, which runs about 12 ms ahead of now, so the poses around an eye
  // camera frame are there by the time it arrives. Nothing is rendered or submitted.
  void follow_head() {
    varjo_FrameInfo* info = varjo_CreateFrameInfo(pose_session_);
    bool told = false;
    double m[16] = {};
    while (!pose_stop_.load()) {
      varjo_WaitSync(pose_session_, info);
      const varjo_Matrix pose = varjo_FrameGetPose(pose_session_, varjo_PoseType_Center);
      const std::string e = varjo_error(pose_session_);
      if (!e.empty()) {
        if (!told) log_warning("varjo", "the head's pose from Varjo's frame loop: " + e);
        told = true;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        continue;
      }
      for (int i = 0; i < 16; ++i) m[i] = pose.value[i];
      if (no_pose(m)) continue;
      const double t = static_cast<double>(info->displayTime) * 1e-9;
      std::lock_guard lock(pose_mutex_);
      if (pose_count_ > 0 && t <= poses_[(pose_count_ - 1) % kPoses].time) continue;  // the same display frame
      poses_[pose_count_ % kPoses] = {t, head_pose_from_varjo(m)};
      ++pose_count_;
    }
    varjo_FreeFrameInfo(info);
  }

  // The head at `time` (s, Varjo's clock): between the two poses around it; the nearest one if it's
  // beyond them by kPoseReach at most; none otherwise.
  bool pose_at(double time, HeadPose& out) {
    std::lock_guard lock(pose_mutex_);
    const std::uint64_t n = pose_count_;
    if (n == 0) return false;
    const std::uint64_t oldest = n > kPoses ? n - kPoses : 0;
    for (std::uint64_t i = n; i-- > oldest;) {  // from the newest back, to the first at or before `time`
      const TimedPose& a = poses_[i % kPoses];
      if (a.time > time) continue;
      if (i + 1 < n) {
        const TimedPose& b = poses_[(i + 1) % kPoses];
        out = between(a.pose, b.pose, (time - a.time) / (b.time - a.time));
        return true;
      }
      if (time - a.time > kPoseReach) return false;  // newer than every pose, by too much
      out = a.pose;
      return true;
    }
    const TimedPose& first = poses_[oldest % kPoses];  // older than every pose
    if (first.time - time > kPoseReach) return false;
    out = first.pose;
    return true;
  }

  // Varjo's gaze queue, drained every 2 ms into the frame record.
  void poll_gaze() {
    std::array<varjo_Gaze, kGazeBatch> gaze{};
    std::array<varjo_EyeMeasurements, kGazeBatch> eyes{};
    while (true) {
      {
        std::lock_guard lock(mutex_);
        if (stopping_) return;
      }
      const std::int32_t n = varjo_GetGazeDataArray(session_, gaze.data(), eyes.data(), kGazeBatch);
      for (std::int32_t i = 0; i < n; ++i) {
        const varjo_Gaze& g = gaze[static_cast<std::size_t>(i)];
        const varjo_EyeMeasurements& em = eyes[static_cast<std::size_t>(i)];
        GazeSample s;
        s.time = static_cast<double>(g.captureTime) * 1e-9;
        const bool valid = g.status != varjo_GazeStatus_Invalid;
        const varjo_Ray* rays[2] = {&g.leftEye, &g.rightEye};
        const varjo_GazeEyeStatus status[2] = {g.leftStatus, g.rightStatus};
        const float pupil[2] = {em.leftPupilDiameterInMM, em.rightPupilDiameterInMM};
        const float open[2] = {em.leftEyeOpenness, em.rightEyeOpenness};
        for (std::size_t e = 0; e < 2; ++e) {
          double f[3] = {rays[e]->forward[0], rays[e]->forward[1], rays[e]->forward[2]};
          s.eyes[e] = {.status = valid ? static_cast<int>(status[e]) : 0,
                       .direction = head_direction_from_varjo_gaze(f),
                       .pupil_mm = pupil[e],
                       .openness = open[e]};
        }
        record_.put_gaze(s);
      }
      if (n > 0) {
        { std::lock_guard lock(gaze_mutex_); }  // a frame checking for its gaze doesn't miss this
        gaze_cv_.notify_all();
      }
      if (n < kGazeBatch) std::this_thread::sleep_for(std::chrono::milliseconds(1));  // the frames wait for it
    }
  }

  FrameRecord& record_;  // the source's
  varjo_Session* session_ = nullptr;
  bool swap_;
  bool gaze_;
  varjo_StreamId stream_id_ = varjo_InvalidId;
  StreamInfo stream_;
  std::atomic<bool> streaming_{false};
  std::thread gaze_thread_;
  std::mutex gaze_mutex_;  // with gaze_cv_: a frame waiting for its gaze (wait_for_gaze)
  std::condition_variable gaze_cv_;
  std::mutex mutex_;  // the rings, and stopping_
  std::condition_variable cv_;
  bool stopping_ = false;
  std::array<std::array<Slot, kSlots>, 2> slots_;
  std::array<std::uint64_t, 2> written_{0, 0};
  std::array<std::uint64_t, 2> read_{0, 0};

  // The head's pose from Varjo's frame loop (follow_head), by display time.
  struct TimedPose {
    double time = 0;  // s, Varjo's clock
    HeadPose pose;
  };
  varjo_Session* pose_session_ = nullptr;
  std::thread pose_thread_;
  std::atomic<bool> pose_stop_{false};
  std::mutex pose_mutex_;  // poses_, pose_count_
  std::array<TimedPose, kPoses> poses_{};
  std::uint64_t pose_count_ = 0;

  TargetDisplay display_;  // the calibration targets, on a session of their own while they're up
};

}  // namespace

bool headset_supported() { return true; }

std::unique_ptr<Headset> open_headset(bool swap_eyes, bool gaze, FrameRecord& record) {
  return std::make_unique<VarjoHeadset>(swap_eyes, gaze, record);
}

}  // namespace oi::varjo
