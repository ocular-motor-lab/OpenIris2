#include "openiris/step_timing.hpp"

#include <algorithm>
#include <cmath>

namespace oi {

using Json = nlohmann::json;

namespace {
// A window never reads this many of the newest places' neighbours: the writer may be overwriting the oldest while it is read.
constexpr std::size_t kMargin = 16;
}  // namespace

TimingRing::TimingRing(std::size_t width, std::size_t capacity)
    : width_(std::max<std::size_t>(1, width)),
      capacity_(std::max<std::size_t>(2 * kMargin, capacity)),
      times_(new std::atomic<double>[capacity_]),
      values_(new std::atomic<double>[capacity_ * width_]),
      total_sum_(new std::atomic<double>[width_]),
      total_ran_(new std::atomic<std::uint64_t>[width_]) {
  for (std::size_t i = 0; i < capacity_; ++i) times_[i].store(kNaN, std::memory_order_relaxed);
  for (std::size_t i = 0; i < capacity_ * width_; ++i) values_[i].store(kNaN, std::memory_order_relaxed);
  for (std::size_t w = 0; w < width_; ++w) {
    total_sum_[w].store(0.0, std::memory_order_relaxed);
    total_ran_[w].store(0, std::memory_order_relaxed);
  }
}

void TimingRing::push(double time, const double* seconds) {
  const std::uint64_t n = count_.load(std::memory_order_relaxed);
  const std::size_t at = static_cast<std::size_t>(n % capacity_);
  times_[at].store(time, std::memory_order_relaxed);
  for (std::size_t w = 0; w < width_; ++w) {
    const double v = seconds[w];
    values_[at * width_ + w].store(v, std::memory_order_relaxed);
    if (std::isfinite(v)) {
      total_sum_[w].store(total_sum_[w].load(std::memory_order_relaxed) + v, std::memory_order_relaxed);
      total_ran_[w].store(total_ran_[w].load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
    }
  }
  count_.store(n + 1, std::memory_order_release);  // the record is there once it is counted
}

TimingSums TimingRing::window(double from) const {
  TimingSums out;
  out.sum.assign(width_, 0.0);
  out.ran.assign(width_, 0);
  const std::uint64_t n = count_.load(std::memory_order_acquire);
  const std::uint64_t keep = capacity_ - kMargin;
  const std::uint64_t first = n > keep ? n - keep : 0;
  for (std::uint64_t i = n; i > first; --i) {
    const std::size_t at = static_cast<std::size_t>((i - 1) % capacity_);
    const double t = times_[at].load(std::memory_order_relaxed);
    if (!(t >= from)) break;  // older (records are in time order); NaN, a place never written, ends it too
    ++out.records;
    out.first_time = t;
    for (std::size_t w = 0; w < width_; ++w) {
      const double v = values_[at * width_ + w].load(std::memory_order_relaxed);
      if (std::isfinite(v)) {
        out.sum[w] += v;
        ++out.ran[w];
      }
    }
  }
  return out;
}

TimingSums TimingRing::totals() const {
  TimingSums out;
  out.records = count_.load(std::memory_order_acquire);
  out.sum.resize(width_);
  out.ran.resize(width_);
  for (std::size_t w = 0; w < width_; ++w) {
    out.sum[w] = total_sum_[w].load(std::memory_order_relaxed);
    out.ran[w] = total_ran_[w].load(std::memory_order_relaxed);
  }
  return out;
}

double TimingRing::newest() const {
  const std::uint64_t n = count_.load(std::memory_order_acquire);
  return n == 0 ? kNaN : times_[static_cast<std::size_t>((n - 1) % capacity_)].load(std::memory_order_relaxed);
}

TimingLane& StepTimings::add(std::string thread, std::vector<TimedColumn> columns, std::size_t capacity) {
  return lanes_.emplace_back(std::move(thread), std::move(columns), capacity);
}

Json StepTimings::window(double seconds) const {
  std::vector<TimingSums> sums;
  const double until = lanes_.empty() ? kNaN : lanes_.front().ring.newest();
  for (const auto& lane : lanes_) {
    if (std::isnan(until)) {
      TimingSums none;
      none.sum.assign(lane.columns.size(), 0.0);
      none.ran.assign(lane.columns.size(), 0);
      sums.push_back(std::move(none));
    } else {
      sums.push_back(lane.ring.window(until - seconds));
    }
  }
  Json out = report(sums);
  out["window_s"] = seconds;
  const double first = sums.empty() ? kNaN : sums.front().first_time;
  out["span_s"] = std::isnan(until) || std::isnan(first) ? Json(0.0) : Json(until - first);
  return out;
}

std::vector<TimingSums> StepTimings::marks() const {
  std::vector<TimingSums> out;
  for (const auto& lane : lanes_) out.push_back(lane.ring.totals());
  return out;
}

Json StepTimings::since(const std::vector<TimingSums>& start) const {
  std::vector<TimingSums> sums = marks();
  for (std::size_t l = 0; l < sums.size() && l < start.size(); ++l) {
    sums[l].records -= std::min(sums[l].records, start[l].records);
    for (std::size_t w = 0; w < sums[l].sum.size() && w < start[l].sum.size(); ++w) {
      sums[l].sum[w] -= start[l].sum[w];
      sums[l].ran[w] -= std::min(sums[l].ran[w], start[l].ran[w]);
    }
  }
  return report(sums);
}

Json StepTimings::report(const std::vector<TimingSums>& sums) const {
  const std::uint64_t frames = sums.empty() ? 0 : sums.front().records;
  Json out = {{"frames", frames}, {"period_ms", period_ * 1e3}};
  // One column's numbers: its mean when it ran, the fraction of the frames it ran on, and the share of the frame period it took
  // from each frame (its mean times how often it ran: what the shares of the parts add up to).
  auto entry = [&](const TimedColumn& c, const TimingSums& s, std::size_t w) {
    Json e = {{"kind", c.kind}};
    if (!c.step.empty()) e["step"] = c.step;
    if (!c.eye.empty()) {
      e["eye"] = c.eye;
      e["view"] = c.view;
    }
    const std::uint64_t ran = s.ran[w];
    e["mean_ms"] = ran > 0 ? Json(s.sum[w] / static_cast<double>(ran) * 1e3) : Json(nullptr);
    e["ran"] = frames > 0 ? std::min(1.0, static_cast<double>(ran) / static_cast<double>(frames)) : 0.0;
    e["share"] = frames > 0 && period_ > 0 ? Json(s.sum[w] / static_cast<double>(frames) / period_) : Json(nullptr);
    return e;
  };
  Json live = {{"process_ms", nullptr}, {"share", nullptr}, {"parts", Json::array()}, {"eye_steps", Json::array()}};
  Json off = Json::array();
  for (std::size_t l = 0; l < lanes_.size() && l < sums.size(); ++l) {
    const TimingLane& lane = lanes_[l];
    const TimingSums& s = sums[l];
    for (std::size_t w = 0; w < lane.columns.size(); ++w) {
      const TimedColumn& c = lane.columns[w];
      Json e = entry(c, s, w);
      if (l > 0) {
        e["thread"] = lane.thread;
        off.push_back(std::move(e));
      } else if (c.kind == "process") {
        live["process_ms"] = e["mean_ms"];
        live["share"] = e["share"];
      } else if (c.kind == "eye") {
        live["eye_steps"].push_back(std::move(e));
      } else {
        live["parts"].push_back(std::move(e));
      }
    }
  }
  // The parts in the order the live thread does them, whatever order the columns are in.
  {
    auto rank = [](const Json& part) {
      const std::string kind = part.value("kind", "");
      return kind == "source" ? 0 : kind == "frame_set" ? 1 : kind == "eyes" ? 2 : kind == "calibration" ? 3 : 4;
    };
    std::vector<Json> parts(live["parts"].begin(), live["parts"].end());
    std::stable_sort(parts.begin(), parts.end(), [&](const Json& a, const Json& b) { return rank(a) < rank(b); });
    live["parts"] = Json::array();
    for (auto& part : parts) live["parts"].push_back(std::move(part));
  }
  out["live"] = std::move(live);
  out["off_path"] = std::move(off);
  return out;
}

}  // namespace oi
