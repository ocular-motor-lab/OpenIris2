// The frame set's time (SPEC 9.5, D544): the mean over the set's cameras of each camera's own time from the source's first set,
// made by the engine where it pairs the cameras' frames.
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <map>
#include <memory>
#include <random>
#include <mutex>
#include <thread>
#include <vector>

#include "openiris/camera_video.hpp"
#include "openiris/clock.hpp"
#include "openiris/tracker.hpp"
#include "test_family.hpp"

using namespace oi;

TEST_CASE("the zero of a camera's time: given, else by its clock, else its first frame (SPEC 9.5)") {
  const double nan = std::nan("");
  // The clocks that start at 0, or have no physical time, are used as given.
  for (CameraClock c : {CameraClock::Simulated, CameraClock::File, CameraClock::Arrival}) CHECK(camera_time_zero(c, nan, 1234.5) == 0.0);
  // The others' epochs are their own: the camera's first frame.
  for (CameraClock c : {CameraClock::Hardware, CameraClock::Varjo, CameraClock::ARKit}) CHECK(camera_time_zero(c, nan, 1234.5) == 1234.5);
  // What a source gives (a recording: the recorded session's zero) wins, so a replay has the same times.
  for (CameraClock c : {CameraClock::Hardware, CameraClock::File, CameraClock::Arrival}) CHECK(camera_time_zero(c, 77.25, 1234.5) == 77.25);
}

namespace {
// Two cameras at 200 Hz on clocks of their own epochs (1000 s and 52 s), the second taking each frame `skew(k)` after the first.
// Their clocks are `arkit`'s: epochs of their own that the engine doesn't map onto its clock (D556 maps live `hardware` and
// `varjo` clocks), so the set time is D544's, each camera's own time less its zero, exactly.
class EpochSource : public FrameSource {
 public:
  explicit EpochSource(double skew_constant, double skew_jitter) : skew_constant_(skew_constant), skew_jitter_(skew_jitter) {}
  [[nodiscard]] std::vector<CameraInfo> cameras() const override {
    std::vector<CameraInfo> out = {{"camera 0", FrameRole::Eye, 64, 48, 200.0}, {"camera 1", FrameRole::Eye, 64, 48, 200.0}};
    for (auto& c : out) c.clock = CameraClock::ARKit;
    return out;
  }
  [[nodiscard]] std::array<EyeRegion, kEyeCount> eye_mapping() const override {
    return {EyeRegion{0, Rect{0, 0, 64, 48}, {}}, EyeRegion{1, Rect{0, 0, 64, 48}, {}}};
  }
  /// How much later than the first camera the second took frame k.
  [[nodiscard]] double skew(std::uint64_t k) const { return skew_constant_ + (k % 2 == 0 ? skew_jitter_ : -skew_jitter_); }
  static constexpr double kPeriod = 0.005;
  static constexpr double kEpoch0 = 1000.0, kEpoch1 = 52.0;

  bool grab(int camera, Frame& frame) override {
    const std::uint64_t k = ++given_[static_cast<std::size_t>(camera)];
    sleep_until(start_ + static_cast<double>(k) * kPeriod);
    if (stopped_) return false;
    frame.resize(64, 48);
    for (int y = 0; y < 48; ++y) std::memset(frame.mutable_row(y), 128, 64);
    auto& info = frame.mutable_info();
    info.camera = camera;
    info.role = FrameRole::Eye;
    info.frame_number = k;
    info.hw_timestamp = camera == 0 ? kEpoch0 + static_cast<double>(k) * kPeriod : kEpoch1 + static_cast<double>(k) * kPeriod + skew(k);
    info.host_timestamp = now();
    info.roi = Rect{0, 0, 64, 48};
    info.source_position = -1;
    return true;
  }
  void start(Pacing p) override {
    pacing_ = p;
    stopped_ = false;
    start_ = now();
  }
  void stop() override { stopped_ = true; }

 private:
  const double skew_constant_, skew_jitter_;
  std::atomic<bool> stopped_{false};
  std::atomic<double> start_{0.0};
  std::array<std::atomic<std::uint64_t>, 2> given_{};
};

struct Seen {
  std::uint64_t frame;
  double time;
};
}  // namespace

TEST_CASE("a sample's time is the mean of its cameras' own times from the first set: epochs and a constant skew cancel", "[realtime]") {
  Tracker t;
  auto source = test_source("epochs", std::make_unique<EpochSource>(0.0004, 0.0003));  // 0.4 ms apart, and a jitter of ±0.3 ms from frame to frame
  const EpochSource* src = source.get();
  t.use_source(std::move(source));
  std::mutex m;
  std::vector<Seen> seen;
  t.on_sample([&](const SampleRef& s) {
    std::lock_guard lock(m);
    seen.push_back({s->info.frame_number, s->info.time});
  });
  t.start(Pacing::RealTime);
  std::this_thread::sleep_for(std::chrono::milliseconds(1500));
  const TimeZero zero = t.time_zero();
  t.stop();
  REQUIRE(seen.size() > 50);
  // Each camera's zero is its raw time at the first set; set k's time is the mean of the two zeroed times.
  CHECK(zero.camera[0] == Catch::Approx(EpochSource::kEpoch0 + EpochSource::kPeriod).margin(1e-9));
  CHECK(zero.camera[1] == Catch::Approx(EpochSource::kEpoch1 + EpochSource::kPeriod + src->skew(1)).margin(1e-9));
  CHECK(t.clock().line().known);
  for (const auto& s : seen) {
    const double k = static_cast<double>(s.frame);
    const double expected = (k - 1) * EpochSource::kPeriod + (src->skew(s.frame) - src->skew(1)) / 2;
    CHECK(s.time == Catch::Approx(expected).margin(1e-9));
  }
  // In step: nothing was said about the cameras.
  for (const auto& e : t.recent_events()) CHECK(e.source != "cameras");
}

TEST_CASE("the engine says when the frames of a set were taken more than a frame apart, and corrects nothing", "[realtime]") {
  Tracker t;
  // The second camera's frames 8 ms before or after the first's, alternately: up to 16 ms (three periods) apart from set to set. (A
  // constant skew is not seen: it is zeroed away, the same for every set.)
  auto source = test_source("epochs", std::make_unique<EpochSource>(0.0, 0.008));
  const EpochSource* src = source.get();
  t.use_source(std::move(source));
  std::mutex m;
  std::vector<Seen> seen;
  t.on_sample([&](const SampleRef& s) {
    std::lock_guard lock(m);
    seen.push_back({s->info.frame_number, s->info.time});
  });
  t.start(Pacing::RealTime);
  std::this_thread::sleep_for(std::chrono::milliseconds(2300));
  t.stop();
  bool said = false;
  for (const auto& e : t.recent_events()) {
    if (e.source == "cameras" && e.message.find("not in step") != std::string::npos) {
      said = true;
      CHECK(e.data["worst_s"].get<double>() == Catch::Approx(0.016).margin(1e-6));
    }
  }
  CHECK(said);
  // Nothing is corrected: the set's time is the mean all the same.
  REQUIRE_FALSE(seen.empty());
  for (const auto& s : seen) {
    const double expected = (static_cast<double>(s.frame) - 1) * EpochSource::kPeriod + (src->skew(s.frame) - src->skew(1)) / 2;
    CHECK(s.time == Catch::Approx(expected).margin(1e-9));
  }
}

TEST_CASE("an event has its time in the set time and its frame set's number: a mark takes the newest sample's, and finds its row", "[realtime]") {
  Tracker t;
  t.use_source(test_source("epochs", std::make_unique<EpochSource>(0.0004, 0.0003)));
  std::mutex m;
  std::map<std::uint64_t, double> time_of;  // each sample's time, by its frame set
  t.on_sample([&](const SampleRef& s) {
    std::lock_guard lock(m);
    time_of[s->info.sequence] = s->info.time;
  });
  std::vector<Event> seen;
  t.on_event([&](const Event& e) {
    if (e.message == "stimulus on") seen.push_back(e);
  });
  t.start(Pacing::RealTime);
  std::this_thread::sleep_for(std::chrono::milliseconds(600));
  t.commands().invoke("event.add", {{"message", "stimulus on"}});
  std::this_thread::sleep_for(std::chrono::milliseconds(200));
  const Traces rows = t.trace_last(1e300, 100000);
  t.stop();
  REQUIRE(seen.size() == 1);
  const Event& e = seen[0];
  std::lock_guard lock(m);
  // The newest sample when it was made: its frame set, and that sample's time (what a mark from another program has, with no moment of its own).
  REQUIRE(time_of.count(e.frame_number) == 1);
  CHECK(e.time == time_of.at(e.frame_number));
  CHECK(std::isfinite(e.host_time));  // the engine's own clock, for debugging: another clock than `time`
  CHECK(e.host_time != e.time);
  // As remote clients get it: host_time, time and frame, and no `happened`.
  const Json j = event_json(e);
  CHECK(j["time"] == e.time);
  CHECK(j["host_time"] == e.host_time);
  CHECK(j["frame"] == e.frame_number);
  CHECK_FALSE(j.contains("happened"));

  // The traces' rows are keyed by their frame sets: `since` is a number, and one beyond the newest is a run that started again.
  REQUIRE(rows.frame_number.size() > 40);
  const std::size_t k = 10;
  const Traces after = t.trace_since(static_cast<double>(rows.frame_number[k]), 100000);
  CHECK(after.frame_number.size() == rows.frame_number.size() - k - 1);
  CHECK(after.frame_number.front() == rows.frame_number[k + 1]);
  CHECK(t.trace_since(static_cast<double>(rows.frame_number.back()), 100000).frame_number.empty());  // nothing new
  CHECK(t.trace_since(1e12, 100000).frame_number.size() == rows.frame_number.size());                // a run that started again: all
}

TEST_CASE("the engine's clock against the set time: a line through the least delayed sets, which follows a camera clock that drifts") {
  // A camera clock 50 ppm fast against the engine's: its time runs 1.00005 s for each engine second. Sets at 100 Hz for an hour, each
  // arriving late by 0 to 15 ms, in bursts (a run of sets held up, then released together), as a computer under load delivers them.
  constexpr double kFast = 50e-6, kHour = 3600.0, kPeriod = 0.01, kStart = 1234.5;
  ClockFit fit;
  std::mt19937 rng(11);
  double held = 0;  // the delay of the current burst
  double worst = 0, worst_single = 0, single = std::nan("");
  for (std::int64_t k = 0; k * kPeriod < kHour; ++k) {
    const double time = static_cast<double>(k) * kPeriod;            // the set time
    const double host = kStart + time / (1.0 + kFast);               // the engine's clock when it was taken
    if (k % 25 == 0) held = std::uniform_real_distribution<double>(0.0, 0.015)(rng);
    else held = std::max(0.0, held - kPeriod);                       // the rest of a burst: each 10 ms less held
    fit.add(time, host + held);
    if (k == 0) single = fit.host_of(0.0);                           // the single number (the first set's arrival): what time_zero_host was
    if (k >= 3000 && k % 6000 == 0) {                                // every ten minutes, from half a minute in
      worst = std::max(worst, std::abs(fit.host_of(time) - host));
      worst_single = std::max(worst_single, std::abs(single + time - host));
      // And back: the set time at an engine time.
      CHECK(fit.time_of(host) == Catch::Approx(time).margin(0.005));
    }
  }
  // Within a millisecond or two after an hour, far less than a frame (10 ms); the single number is 180 ms out.
  CHECK(worst < 0.002);
  CHECK(worst_single > 0.1);
  CHECK(fit.line().rate == Catch::Approx(-kFast / (1.0 + kFast)).margin(3e-6));
  // Before there is a set, nothing; and a source that starts over starts it over.
  ClockFit none;
  CHECK_FALSE(none.line().known);
  CHECK(std::isnan(none.host_of(1.0)));
  fit.add(0.5, 10.0);
  CHECK(fit.host_of(0.5) == Catch::Approx(10.0).margin(1e-9));
}

TEST_CASE("the engine's clock against the set time is in status, and a set's time lands on its arrival", "[realtime]") {
  Tracker t;
  t.use_source(test_source("epochs", std::make_unique<EpochSource>(0.0004, 0.0003)));
  std::mutex m;
  std::vector<std::pair<double, double>> sets;  // each sample's time and arrival
  t.on_sample([&](const SampleRef& s) {
    std::lock_guard lock(m);
    sets.emplace_back(s->info.time, s->info.times.arrival);
  });
  t.start(Pacing::RealTime);
  std::this_thread::sleep_for(std::chrono::milliseconds(2500));
  const Json clock = t.commands().invoke("status")["clock"];
  const auto line = t.clock().line();
  t.stop();
  REQUIRE(clock.is_object());
  CHECK(clock["offset"].get<double>() == line.offset);
  CHECK(clock["rate"].get<double>() == line.rate);
  // The engine's clock at a set's time is its arrival, less how long it was held up: never after it (a millisecond for the fit's own error),
  // and not far before it on a machine that isn't stalled.
  std::lock_guard lock(m);
  REQUIRE(sets.size() > 100);
  std::size_t checked = 0;
  for (const auto& [time, arrival] : sets) {
    if (time < 1.0) continue;
    const double late = arrival - t.clock().host_of(time);
    CHECK(late > -0.002);
    CHECK(late < 0.05);
    ++checked;
  }
  CHECK(checked > 50);
}

TEST_CASE("a camera's clock mapped onto the engine's: the camera's precision at the engine's pace, never jumping (D556)") {
  // A camera clock 50 ppm fast on an epoch of its own; frames at 500 Hz for two minutes, each reaching the engine 2 ms after it was
  // taken (readout and transfer) and up to 10 ms more in bursts. With latches (the clock read once a second, asked 0.2 ms before
  // the moment and answered 0.3 ms after) the mapping is the moment the frame was taken (to the latch's midpoint, 0.05 ms late);
  // without, the earliest arrivals', late by the shortest transfer.
  constexpr double kFast = 50e-6, kPeriod = 0.002, kEpoch = 5000.0, kStart = 100.0, kTransfer = 0.002;
  auto camera_clock = [&](double host) { return kEpoch + (host - kStart) * (1.0 + kFast); };
  for (const bool latches : {false, true}) {
    CameraClockMap map;
    std::mt19937 rng(7);
    double held = 0, last = std::nan(""), worst_off = 0, worst_step = 0, latched_at = -1e9;
    for (std::int64_t k = 0; static_cast<double>(k) * kPeriod < 120.0; ++k) {
      const double taken = kStart + static_cast<double>(k) * kPeriod;
      const double hw = camera_clock(taken);
      if (k % 50 == 0) held = std::uniform_real_distribution<double>(0.0, 0.010)(rng);
      else held = std::max(0.0, held - kPeriod);
      if (latches && taken - latched_at >= 1.0) {
        latched_at = taken;
        map.add_latch(hw, taken - 0.0002, taken + 0.0003);
      }
      map.add_arrival(hw, taken + kTransfer + held);
      const double mapped = map.map(hw);
      REQUIRE(std::isfinite(mapped));
      if (k > 0) worst_step = std::max(worst_step, std::abs(mapped - last - kPeriod));
      last = mapped;
      // A minute in, the mapping has closed the first frames' gap (it turns toward the fit, never jumps to it).
      if (taken - kStart >= 60.0) worst_off = std::max(worst_off, std::abs(mapped - (taken + (latches ? 0.00005 : kTransfer))));
    }
    INFO((latches ? "latches" : "arrivals") << ": worst " << worst_off * 1e6 << " us off, frames' spacing off by " << worst_step * 1e6
                                            << " us at worst");
    CHECK(worst_step < 2.5e-6);  // each frame 2 ms after the one before, to 2.5 us (the most the mapping turns: 1000 ppm)
    CHECK(worst_off < 1e-4);
    CHECK(map.line().method == (latches ? "latch" : "arrivals"));
    CHECK(map.line().rate == Catch::Approx(1.0 / (1.0 + kFast)).margin(2e-6));  // engine seconds per camera second
  }
  // Nothing added: nothing to map.
  CameraClockMap none;
  CHECK(std::isnan(none.map(1.0)));
  CHECK(none.line().method.empty());
}

namespace {
// Live cameras on hardware clocks of their own, mapped onto the engine's (D556). Camera c takes frame k at start + offset_c +
// k / rate_c on the engine's clock; its clock reads epoch_c + (1 + drift_c) times the time since start, and it gives a clock latch
// read exactly when asked. Triggered together unless `free` (then each runs at its own rate).
class LiveClocksSource : public FrameSource {
 public:
  struct Camera {
    double rate, offset, epoch, drift;
  };
  LiveClocksSource(std::array<Camera, 2> cams, bool free) : cams_(cams), free_(free) {}
  [[nodiscard]] std::vector<CameraInfo> cameras() const override {
    return {{"camera 0", FrameRole::Eye, 64, 48, cams_[0].rate}, {"camera 1", FrameRole::Eye, 64, 48, cams_[1].rate}};
  }
  [[nodiscard]] std::array<EyeRegion, kEyeCount> eye_mapping() const override {
    EyeRegion right{1, Rect{0, 0, 64, 48}, {}};
    right.eye = Eye::Right;
    return {EyeRegion{0, Rect{0, 0, 64, 48}, {}}, right};
  }
  [[nodiscard]] bool cameras_triggered_together() const override { return !free_; }
  [[nodiscard]] std::optional<ClockLatch> clock_latch(int camera) const override {
    const double t = now();
    return ClockLatch{clock(camera, t), t, t, ++latches_};
  }
  /// Camera `camera`'s clock at a moment of the engine's, and back.
  [[nodiscard]] double clock(int camera, double host) const {
    const Camera& c = cams_[static_cast<std::size_t>(camera)];
    return c.epoch + (host - start_) * (1.0 + c.drift);
  }
  [[nodiscard]] double taken(int camera, double hw) const {
    const Camera& c = cams_[static_cast<std::size_t>(camera)];
    return start_ + (hw - c.epoch) / (1.0 + c.drift);
  }
  bool grab(int camera, Frame& frame) override {
    const Camera& c = cams_[static_cast<std::size_t>(camera)];
    const std::uint64_t k = ++given_[static_cast<std::size_t>(camera)];
    const double at = start_ + c.offset + static_cast<double>(k) / c.rate;
    sleep_until(at);
    if (stopped_) return false;
    frame.resize(64, 48);
    for (int y = 0; y < 48; ++y) std::memset(frame.mutable_row(y), 128, 64);
    auto& info = frame.mutable_info();
    info.camera = camera;
    info.frame_number = k;
    info.hw_timestamp = clock(camera, at);
    info.host_timestamp = now();
    info.roi = Rect{0, 0, 64, 48};
    return true;
  }
  void start(Pacing p) override {
    pacing_ = p;
    stopped_ = false;
    start_ = now();
  }
  void stop() override { stopped_ = true; }

 private:
  std::array<Camera, 2> cams_;
  bool free_;
  std::atomic<bool> stopped_{false};
  std::atomic<double> start_{0.0};
  std::array<std::atomic<std::uint64_t>, 2> given_{};
  mutable std::atomic<std::uint64_t> latches_{0};
};
}  // namespace

TEST_CASE("live cameras' clocks are mapped onto the engine's: the set time is the moment on the engine's clock less set time 0 (D556)",
          "[realtime]") {
  Tracker t;
  // Triggered together at 200 Hz; their clocks 200 ppm fast and 100 ppm slow, on epochs of 1000 s and 52 s.
  auto source = test_source("live_clocks", std::make_unique<LiveClocksSource>(
                                               std::array<LiveClocksSource::Camera, 2>{{{200.0, 0.0, 1000.0, 200e-6}, {200.0, 0.0, 52.0, -100e-6}}},
                                               false));
  const LiveClocksSource* src = source.get();
  t.use_source(std::move(source));
  std::mutex m;
  std::vector<std::pair<double, double>> seen;  // each sample's time, and when its first camera took its frame
  t.on_sample([&](const SampleRef& s) {
    const ViewInfo* v = s->view_info(Eye::Left);
    if (!v) return;
    std::lock_guard lock(m);
    seen.emplace_back(s->info.time, src->taken(0, v->hw_timestamp));
  });
  t.start(Pacing::RealTime);
  std::this_thread::sleep_for(std::chrono::milliseconds(2500));
  const TimeZero zero = t.time_zero();
  const Json clock = t.commands().invoke("status")["clock"];
  t.stop();
  REQUIRE(std::isfinite(zero.host));
  CHECK(zero.map[0].method == "latch");
  CHECK(zero.map[1].method == "latch");
  // The conversion for other programs is set time 0's moment, at the engine's own rate.
  REQUIRE(clock.is_object());
  CHECK(clock["offset"].get<double>() == Catch::Approx(zero.host).margin(1e-12));
  CHECK(clock["rate"].get<double>() == 0.0);
  std::lock_guard lock(m);
  REQUIRE(seen.size() > 100);
  for (const auto& [time, taken] : seen) CHECK(time + zero.host == Catch::Approx(taken).margin(1e-4));
  for (const auto& e : t.recent_events()) CHECK(e.message.find("not in step") == std::string::npos);
}

TEST_CASE("cameras on their own clocks are paired by time; the faster one's extra frames are recorded in no set (D556)", "[realtime]") {
  namespace fs = std::filesystem;
  const fs::path data = fs::temp_directory_path() / ("openiris2-test-free-" + std::to_string(std::random_device{}()));
  fs::create_directories(data);
  std::string folder;
  std::uint64_t unpaired = 0;
  double worst_apart = 0;
  {
    Tracker t;
    // Camera 0 at 200 Hz; camera 1 at 200.8 Hz (4000 ppm faster: a frame more every 1.25 s), starting 1.3 ms after it. Neither
    // triggers the other.
    auto source = test_source("free_clocks", std::make_unique<LiveClocksSource>(
                                                 std::array<LiveClocksSource::Camera, 2>{{{200.0, 0.0, 1000.0, 0.0}, {200.8, 0.0013, 52.0, 0.0}}},
                                                 true));
    const LiveClocksSource* src = source.get();
    t.use_source(std::move(source));
    t.settings().set("recording.folder", data.string());
    std::mutex m;
    std::vector<double> apart;  // how far apart each set's frames were taken
    t.on_sample([&](const SampleRef& s) {
      const ViewInfo* l = s->view_info(Eye::Left);
      const ViewInfo* r = s->view_info(Eye::Right);
      if (!l || !r) return;
      std::lock_guard lock(m);
      apart.push_back(std::abs(src->taken(1, r->hw_timestamp) - src->taken(0, l->hw_timestamp)));
    });
    t.start(Pacing::RealTime);
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    folder = t.commands().invoke("recording.start", {{"name", "free"}}).at("folder").get<std::string>();
    std::this_thread::sleep_for(std::chrono::milliseconds(3500));
    t.commands().invoke("recording.stop");
    unpaired = t.stats().unpaired;
    t.stop();
    std::lock_guard lock(m);
    REQUIRE(apart.size() > 300);
    for (double a : apart) worst_apart = std::max(worst_apart, a);
    // Not in step is expected, not said.
    for (const auto& e : t.recent_events()) CHECK(e.message.find("not in step") == std::string::npos);
  }
  // Each set's frames within half a period (2.5 ms) of each other, by when they were taken; and the extra frames left out.
  INFO("frames of a set up to " << worst_apart * 1e6 << " us apart");
  CHECK(worst_apart <= 0.0025 + 0.0002);
  CHECK(unpaired >= 2);
  // The videos keep every frame: `_frames.tsv` has the frames in no set with an empty `set`, every frame has its time, and the
  // frames of a set were taken within half a period.
  const auto rows = read_frames_tsv(fs::path(folder) / "free_frames.tsv");
  REQUIRE(rows.count(0) == 1);
  REQUIRE(rows.count(1) == 1);
  std::size_t lone = 0;
  std::map<std::uint64_t, double> first_time;
  for (const auto& r : rows.at(0)) {
    CHECK(std::isfinite(r.info.time));
    if (r.set != RecordedFrameRow::kNoSet) first_time[r.set] = r.info.time;
  }
  for (const auto& r : rows.at(1)) {
    CHECK(std::isfinite(r.info.time));
    if (r.set == RecordedFrameRow::kNoSet) {
      ++lone;
      continue;
    }
    REQUIRE(first_time.count(r.set) == 1);
    CHECK(std::abs(r.info.time - first_time.at(r.set)) < 0.0025 + 0.0002);
  }
  CHECK(lone >= 2);
  CHECK(rows.at(1).size() > rows.at(0).size());
  std::error_code ec;
  fs::remove_all(data, ec);
}
