// The frame set's time (SPEC 9.5, D544): the mean over the set's cameras of each camera's own time from the source's first set,
// made by the engine where it pairs the cameras' frames.
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <map>
#include <memory>
#include <random>
#include <mutex>
#include <thread>
#include <vector>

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
class EpochSource : public FrameSource {
 public:
  explicit EpochSource(double skew_constant, double skew_jitter) : skew_constant_(skew_constant), skew_jitter_(skew_jitter) {}
  [[nodiscard]] std::vector<CameraInfo> cameras() const override {
    return {{"camera 0", FrameRole::Eye, 64, 48, 200.0}, {"camera 1", FrameRole::Eye, 64, 48, 200.0}};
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
