#include <catch2/catch_approx.hpp>
// The traces are in the camera's time (ENGINE-SPEC 5.10): each row keeps its frame's time (hw_timestamp), the Monitor draws by it, and
// asks for the last seconds of it. The arrival, which comes in bursts, is for debugging.
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <map>
#include <mutex>
#include <memory>
#include <thread>
#include <tuple>
#include <vector>

#include "openiris/clock.hpp"
#include "openiris/tracker.hpp"
#include "test_family.hpp"

using namespace oi;

TEST_CASE("the last seconds of the camera's time: from the newest row back, to a gap in the clock or the end of the window") {
  auto last = [](const std::vector<double>& times, double seconds) {
    return first_row_of_last([&](std::size_t i) { return times[i]; }, times.size(), seconds);
  };
  const std::vector<double> steady = {0.0, 0.5, 1.0, 1.5, 2.0, 2.5};
  CHECK(last(steady, 1.0) == 3);   // 1.5, 2.0, 2.5: within a second of the newest
  CHECK(last(steady, 100.0) == 0);
  CHECK(last(steady, 0.0) == 5);   // the newest alone
  // A camera that started over: what came before it is another clock's, and ends the span.
  const std::vector<double> restarted = {10.0, 10.5, 11.0, 0.0, 0.5, 1.0};
  CHECK(last(restarted, 100.0) == 3);
  CHECK(last(restarted, 0.6) == 4);
  // A row with no time (NaN) is nobody's: it ends the span, and as the newest it leaves none.
  const double nan = std::nan("");
  CHECK(last({0.0, 0.5, nan, 1.5, 2.0}, 100.0) == 3);
  CHECK(last({0.0, 0.5, 1.0, nan}, 100.0) == 4);
  CHECK(last({}, 1.0) == 0);
}

namespace {
// Two live cameras at 200 Hz whose frames reach the program in pairs, as a computer under load delivers them: the two of a pair 2 ms
// apart, then 8 ms to the next pair (frames taken every 5 ms: the odd one of a pair is 3 ms late, the even one on time). Pairs, not
// longer bursts: the live path drops the frames that come while it works on the one before, and the test wants every row.
// Its clock counts from 0, a simulation's: the engine uses it as given (D560 maps only live `hardware` and `varjo` clocks onto
// its own), so each row's time is exactly its frame's.
class BurstySource : public FrameSource {
 public:
  [[nodiscard]] std::vector<CameraInfo> cameras() const override {
    std::vector<CameraInfo> out = {{"camera 0", FrameRole::Eye, 64, 48, 200.0}, {"camera 1", FrameRole::Eye, 64, 48, 200.0}};
    for (auto& c : out) c.clock = CameraClock::Simulated;
    return out;
  }
  [[nodiscard]] std::array<EyeRegion, kEyeCount> eye_mapping() const override {
    return {EyeRegion{0, Rect{0, 0, 64, 48}, {}}, EyeRegion{1, Rect{0, 0, 64, 48}, {}}};
  }
  bool grab(int camera, Frame& frame) override {
    const std::uint64_t k = ++given_[static_cast<std::size_t>(camera)];
    const double due = start_ + static_cast<double>((k - 1) / 2) * 2 * kPeriod + (k % 2 == 1 ? 0.8 : 1.0) * 2 * kPeriod;
    sleep_until(due);
    if (stopped_) return false;
    frame.resize(64, 48);
    for (int y = 0; y < 48; ++y) std::memset(frame.mutable_row(y), 128, 64);
    auto& info = frame.mutable_info();
    info.camera = camera;
    info.role = FrameRole::Eye;
    info.frame_number = k;
    info.hw_timestamp = static_cast<double>(k) * kPeriod;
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
  static constexpr double kPeriod = 0.005;

 private:
  std::atomic<bool> stopped_{false};
  std::atomic<double> start_{0.0};
  std::array<std::atomic<std::uint64_t>, 2> given_{};
};
}  // namespace

TEST_CASE("traces keep each row's time, however the rows arrive, and give the last seconds of it (ENGINE-SPEC 5.10)", "[realtime]") {
  Tracker t;
  t.use_source(test_source("bursty", std::make_unique<BurstySource>()));
  std::mutex m;
  std::map<std::uint64_t, double> arrived;  // when each frame set arrived: for debugging, and to see that the test is bursty
  t.on_sample([&](const SampleRef& s) {
    std::lock_guard lock(m);
    arrived[s->info.sequence] = s->info.times.arrival;
  });
  t.start(Pacing::RealTime);
  std::this_thread::sleep_for(std::chrono::milliseconds(3000));
  const Traces all = t.trace_last(1e300, 100000);
  const Traces recent = t.trace_last(0.5, 100000);
  // A paused Monitor's window, scrolled to: the rows whose time is in it, from the same history (D592).
  const double mid = all.time[all.time.size() / 2];
  const Traces between = t.trace_between(mid - 0.25, mid + 0.25, 100000);
  const Traces thin = t.trace_between(mid - 0.25, mid + 0.25, 10);
  t.stop();
  REQUIRE(all.time.size() == all.frame_number.size());
  REQUIRE(all.time.size() > 200);
  // Every row's time is its set's own, a multiple of the cameras' 5 ms from the first set (a row the live path skipped leaves a gap),
  // in order, and its frame set's number grows with it.
  std::size_t apart = 0, together = 0;
  std::lock_guard lock(m);
  for (std::size_t i = 0; i < all.time.size(); ++i) {
    const double frames = all.time[i] / BurstySource::kPeriod;
    CHECK(frames == Catch::Approx(std::round(frames)).margin(1e-6));
    if (i == 0) continue;
    CHECK(all.time[i] > all.time[i - 1]);
    CHECK(all.frame_number[i] > all.frame_number[i - 1]);
    // The arrivals are bursty (2 ms, then 8 ms), so the test sees what it tests: the rows' arrival is not their time.
    const double gap = arrived.at(all.frame_number[i]) - arrived.at(all.frame_number[i - 1]);
    if (gap < 0.004) ++together;
    if (gap > 0.006) ++apart;
  }
  CHECK(together >= 5);  // (a computer under load also skips frames, so not a fixed share)
  CHECK(apart >= 5);
  // The last half second of the set time: the rows of `all` within it of the newest, and no others.
  REQUIRE_FALSE(recent.time.empty());
  CHECK(recent.time.back() == all.time.back());
  CHECK(recent.time.back() - recent.time.front() <= 0.5);
  std::size_t within = 0;
  for (double f : all.time) within += all.time.back() - f <= 0.5 ? 1 : 0;
  CHECK(recent.time.size() == within);
  // trace_between: those rows of `all` whose time is in the window, and no others; thinned when asked.
  REQUIRE_FALSE(between.time.empty());
  std::size_t inside = 0;
  for (double f : all.time) inside += (f >= mid - 0.25 && f <= mid + 0.25) ? 1 : 0;
  CHECK(between.time.size() == inside);
  CHECK(between.time.front() >= mid - 0.25);
  CHECK(between.time.back() <= mid + 0.25);
  CHECK(thin.time.size() <= 11);
  CHECK(thin.stride > 1);
}

TEST_CASE("rows_between finds the rows of the newest run whose time is in a window") {
  const std::vector<double> times = {0, 1, 2, 3, 4, 0.5, 1.5, 2.5, 3.5, 4.5};  // a source that started again at row 5
  auto at = [&](std::size_t i) { return times[i]; };
  auto [lo, hi] = rows_between(at, times.size(), 1.0, 3.0);
  CHECK(lo == 6);  // the newest run only: 1.5, 2.5
  CHECK(hi == 8);
  std::tie(lo, hi) = rows_between(at, times.size(), -1.0, 100.0);
  CHECK(lo == 5);
  CHECK(hi == 10);
  std::tie(lo, hi) = rows_between(at, times.size(), 10.0, 20.0);
  CHECK(lo == hi);  // none
}
