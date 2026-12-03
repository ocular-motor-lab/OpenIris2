#include "openiris/remote_client.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <deque>
#include <future>
#include <map>
#include <mutex>
#include <set>
#include <stdexcept>
#include <thread>

#include <asio.hpp>
#include <zstd.h>

#include "openiris/clock.hpp"
#include "openiris/remote.hpp"
#include "openiris/sample_codec.hpp"

namespace oi {

using asio::ip::tcp;

namespace {

constexpr double kTracesEvery = 0.1;       // s between fetches of the traces' new rows
constexpr double kCalibrationEvery = 0.1;  // a procedure's progress moves all the time
constexpr double kClockEvery = 2.0;        // s between round trips that measure the clock offset
constexpr std::size_t kMaxEvents = 500;
constexpr double kImageRate = 15.0;        // the most the engine sends (ENGINE-SPEC 5.8)
constexpr std::size_t kMaxLine = std::size_t{64} << 20;  // images make long lines

Event event_from_json(const Json& j) {
  Event e;
  auto num = [&](const char* k) {
    const auto it = j.find(k);
    return it != j.end() && it->is_number() ? it->get<double>() : kNaN;
  };
  e.host_time = num("host_time");
  e.time = num("time");
  e.frame_number = j.value("frame", std::uint64_t{0});
  e.source = j.value("source", std::string());
  e.type = j.value("type", std::string());
  e.message = j.value("message", std::string());
  e.data = j.value("data", Json());
  return e;
}

}  // namespace

class RemoteClient::Impl {
 public:
  Impl(std::string host, std::uint16_t port)
      : host_(std::move(host)), port_(port), socket_(io_), resolver_(io_), retry_timer_(io_), work_(asio::make_work_guard(io_)) {
    mirror_ = std::make_unique<Settings>();
    thread_ = std::thread([this] { io_.run(); });
    asio::post(io_, [this] { connect(); });
  }

  ~Impl() {
    asio::post(io_, [this] {
      closing_ = true;
      retry_timer_.cancel();
      resolver_.cancel();
      asio::error_code ec;
      socket_.close(ec);
      connected_ = false;
      verified_ = false;
      fail_pending("the client closed");
    });
    work_.reset();
    thread_.join();
  }

  // ---- What the interface's thread calls ----

  [[nodiscard]] Connection connection() const {
    std::lock_guard lock(m_);
    return state_;
  }
  [[nodiscard]] std::string connection_message() const {
    std::lock_guard lock(m_);
    return message_;
  }
  [[nodiscard]] std::string address() const { return host_ + ":" + std::to_string(port_); }

  void run(std::string command, Json params, Done done) {
    asio::post(io_, [this, command = std::move(command), params = std::move(params), done = std::move(done)]() mutable {
      send(command, std::move(params), [this, done](const Reply& r) { reply_later(done, r); });
    });
  }

  Json call(const std::string& command, const Json& params) {
    auto promise = std::make_shared<std::promise<Reply>>();
    auto future = promise->get_future();
    asio::post(io_, [this, command, params, promise] {
      send(command, params, [promise](const Reply& r) { promise->set_value(r); });
    });
    Reply r = future.get();
    if (!r.ok) throw CommandError(r.error);
    return std::move(r.result);
  }

  [[nodiscard]] bool available(const std::string& command) const {
    std::lock_guard lock(m_);
    const auto it = allowed_.find(command);
    if (it == allowed_.end()) return false;
    const std::string state = to_string(stats_.state);
    return std::find(it->second.begin(), it->second.end(), state) != it->second.end();
  }

  std::shared_ptr<const Json> query(const std::string& command) {
    {
      std::lock_guard lock(m_);
      if (auto it = queries_.find(command); it != queries_.end()) return it->second;
      if (!queries_known_.empty() && std::find(queries_known_.begin(), queries_known_.end(), command) == queries_known_.end()) {
        throw std::invalid_argument("not a query: " + command);
      }
    }
    // Not fetched yet (an engine that doesn't mark it a query, or before the first connection):
    // ask and wait.
    auto reply = std::make_shared<const Json>(call(command, Json::object()));
    std::lock_guard lock(m_);
    queries_[command] = reply;
    return reply;
  }

  TrackerStats status() {
    std::lock_guard lock(m_);
    return stats_;
  }

  std::shared_ptr<const SettingsView> settings() {
    std::lock_guard lock(m_);
    if (!view_) {
      Json profile = Json::object();
      if (auto it = queries_.find("profile.status"); it != queries_.end()) profile = it->second->value("values", Json::object());
      view_ = std::make_shared<const SettingsView>(mirror_->snapshot(), std::move(profile), editing_);
    }
    return view_;
  }

  void set(const std::string& path, const Value& value, Done done) {
    {
      // At once here (a dragged slider shows its value); the engine's notification confirms it.
      std::lock_guard lock(m_);
      mirror_->set(path, value, ChangeOrigin::Code);
      view_.reset();
    }
    asio::post(io_, [this, path, v = Settings::value_to_json(value), done = std::move(done)] {
      send("settings.set", {{"path", path}, {"value", v}}, [this, done](const Reply& r) {
        if (!r.ok) fetch("settings.describe");  // refused: back to the engine's values
        reply_later(done, r);
      });
    });
  }

  void set_together(const std::vector<std::pair<std::string, Value>>& values, Done done) {
    Json list = Json::object();
    {
      std::lock_guard lock(m_);
      (void)mirror_->set(values, ChangeOrigin::Code);
      view_.reset();
    }
    for (const auto& [path, value] : values) list[path] = Settings::value_to_json(value);
    asio::post(io_, [this, list = std::move(list), done = std::move(done)] {
      send("settings.set", {{"values", list}}, [this, done](const Reply& r) {
        if (!r.ok) fetch("settings.describe");
        reply_later(done, r);
      });
    });
  }

  void edit(const std::string& path, bool begin) {
    {
      std::lock_guard lock(m_);
      editing_.erase(std::remove(editing_.begin(), editing_.end(), path), editing_.end());
      if (begin) editing_.push_back(path);
      view_.reset();
    }
    asio::post(io_, [this, path, begin] { send(begin ? "settings.begin_edit" : "settings.end_edit", {{"path", path}}, {}); });
  }

  void reset(const std::string& path, Done done) {
    asio::post(io_, [this, path, done = std::move(done)] {
      send("settings.reset", {{"path", path}}, [this, done](const Reply& r) {
        if (r.ok) {
          std::lock_guard lock(m_);
          const Json values = r.result.value("values", Json::object());  // held: items() refers to it
          for (const auto& [p, v] : values.items()) mirror_->set_json(p, v, ChangeOrigin::Code);
          view_.reset();
        }
        reply_later(done, r);
      });
    });
  }

  void declare(const ParamDesc& d) {
    if (d.path.rfind("ui.", 0) != 0) throw CommandError("an interface declares settings under ui. only");
    {
      // Here at once, so the interface reads it before the engine has it; sent again on every
      // connection (the engine may have restarted).
      std::lock_guard lock(m_);
      try {
        mirror_->declare(d);
      } catch (const std::invalid_argument& e) {
        throw CommandError(e.what());
      }
      declared_.push_back(d);
      view_.reset();
    }
    asio::post(io_, [this, j = describe(d)] {
      if (verified_) send("settings.declare", j, {});  // before that, on_hello sends every one
    });
  }

  Display display() {
    std::lock_guard lock(m_);
    return display_;
  }

  Traces trace_last(double seconds, std::size_t max_points) {
    std::lock_guard lock(m_);
    Traces out;
    out.names = trace_names_;
    out.columns.resize(trace_names_.size());
    const std::size_t lo = first_row_of_last([&](std::size_t i) { return trace_time_[i]; }, trace_number_.size(), seconds);
    const std::size_t n = trace_number_.size() - lo;
    const std::size_t stride = max_points > 0 ? std::max<std::size_t>(1, n / max_points) : 1;
    out.stride = stride;
    for (std::size_t i = lo; i < trace_number_.size(); i += stride) {
      out.frame_number.push_back(trace_number_[i]);
      out.time.push_back(trace_time_[i]);
      out.file_t.push_back(trace_file_t_[i]);
      out.position.push_back(trace_position_[i]);
      for (std::size_t k = 0; k < trace_cols_.size(); ++k) out.columns[k].push_back(trace_cols_[k][i]);
    }
    return out;
  }

  Traces trace_between(double from, double until, std::size_t max_points) {
    std::lock_guard lock(m_);
    Traces out;
    out.names = trace_names_;
    out.columns.resize(trace_names_.size());
    const auto [lo, hi] = rows_between([&](std::size_t i) { return trace_time_[i]; }, trace_number_.size(), from, until);
    const std::size_t n = hi - lo;
    const std::size_t stride = max_points > 0 ? std::max<std::size_t>(1, n / max_points) : 1;
    out.stride = stride;
    for (std::size_t i = lo; i < hi; i += stride) {
      out.frame_number.push_back(trace_number_[i]);
      out.time.push_back(trace_time_[i]);
      out.file_t.push_back(trace_file_t_[i]);
      out.position.push_back(trace_position_[i]);
      for (std::size_t k = 0; k < trace_cols_.size(); ++k) out.columns[k].push_back(trace_cols_[k][i]);
    }
    return out;
  }

  Traces trace_of_file(double before, double after, std::size_t max_points) {
    std::lock_guard lock(m_);
    Traces out;
    out.names = trace_names_;
    out.columns.resize(trace_names_.size());
    const auto rows = file_window_rows([&](std::size_t i) { return trace_file_t_[i]; }, trace_number_.size(), before, after,
                                       out.file_now);
    const std::size_t stride = max_points > 0 ? std::max<std::size_t>(1, rows.size() / max_points) : 1;
    out.stride = stride;
    for (std::size_t k = 0; k < rows.size(); k += stride) {
      out.frame_number.push_back(trace_number_[rows[k]]);
      out.time.push_back(trace_time_[rows[k]]);
      out.file_t.push_back(trace_file_t_[rows[k]]);
      out.position.push_back(trace_position_[rows[k]]);
      for (std::size_t c = 0; c < trace_cols_.size(); ++c) out.columns[c].push_back(trace_cols_[c][rows[k]]);
    }
    return out;
  }

  std::vector<Event> recent_events() {
    std::lock_guard lock(m_);
    return {events_.begin(), events_.end()};
  }

  double now() const { return oi::now() + offset_.load(std::memory_order_relaxed); }

  void poll() {
    std::deque<std::pair<Done, Reply>> ready;
    {
      std::lock_guard lock(replies_mutex_);
      ready.swap(replies_);
    }
    for (auto& [done, reply] : ready) done(reply);
    if (!verified_) return;
    // What changes all the time, fetched from the interface's rhythm.
    const double t = oi::now();
    if (t - traces_polled_ >= kTracesEvery) {
      traces_polled_ = t;
      asio::post(io_, [this] { fetch_traces(); });
    }
    if (t - calibration_polled_ >= kCalibrationEvery) {
      calibration_polled_ = t;
      asio::post(io_, [this] { fetch("calibration.status"); });
    }
    // Disk space and speed for the next recording (an older engine without it just says no).
    if (t - check_polled_ >= 1.0) {
      check_polled_ = t;
      asio::post(io_, [this] { fetch("recording.check"); });
    }
    if (t - clock_polled_ >= kClockEvery) {
      clock_polled_ = t;
      asio::post(io_, [this] { fetch("status"); });  // its reply's "now" measures the clock too
    }
  }

 private:
  struct Pending {
    std::function<void(const Reply&)> handler;
    double sent = 0;
  };

  void reply_later(const Done& done, const Reply& r) {
    if (!done) return;
    std::lock_guard lock(replies_mutex_);
    replies_.emplace_back(done, r);
  }

  // ---- The io thread from here on ----

  void connect() {
    if (closing_) return;
    resolver_.async_resolve(host_, std::to_string(port_), [this](const asio::error_code& ec, const tcp::resolver::results_type& results) {
      if (closing_) return;
      if (ec) {
        retry(ec.message());
        return;
      }
      asio::async_connect(socket_, results, [this](const asio::error_code& ec2, const tcp::endpoint&) {
        if (closing_) return;
        if (ec2) {
          retry(ec2.message());
          return;
        }
        on_connected();
      });
    });
  }

  void retry(const std::string& why) {
    {
      std::lock_guard lock(m_);
      message_ = why;
      if (state_ == Connection::Ready) state_ = Connection::Lost;
    }
    asio::error_code ec;
    socket_.close(ec);
    retry_timer_.expires_after(std::chrono::seconds(1));
    retry_timer_.async_wait([this](const asio::error_code& e) {
      if (!e && !closing_) connect();
    });
  }

  void lost(const std::string& why) {
    if (!connected_) return;
    connected_ = false;
    verified_ = false;
    ++generation_;
    out_.clear();
    in_.clear();
    fail_pending(why);
    {
      std::lock_guard lock(m_);
      in_flight_.clear();
      images_cameras_ = -1;
      traces_in_flight_ = false;
    }
    retry(why);
  }

  void fail_pending(const std::string& why) {
    auto pending = std::move(pending_);
    pending_.clear();
    for (auto& [id, p] : pending) {
      if (p.handler) p.handler(Reply{false, Json(), why});
    }
  }

  void on_connected() {
    connected_ = true;
    ++generation_;
    asio::error_code ec;
    socket_.set_option(tcp::no_delay(true), ec);
    read();
    // The first thing said, and nothing else until the engine's `protocol` is the app's (ENGINE-SPEC 8).
    send("remote.hello", {{"client", "openiris2"}, {"role", "interface"}}, [this, gen = generation_](const Reply& r) {
      if (gen == generation_ && !closing_) on_hello(r);  // not the failure of a connection that was lost before the engine answered
    });
  }

  /// The engine's answer to remote.hello: an app and an engine must have the same `protocol`. Another is
  /// refused with a plain message, and nothing more is sent to it.
  void on_hello(const Reply& r) {
    const std::string problem = protocol_problem(r);
    if (!problem.empty()) {
      refuse(problem);
      return;
    }
    verified_ = true;
    std::vector<ParamDesc> declared;
    {
      std::lock_guard lock(m_);
      declared = declared_;
    }
    for (const auto& d : declared) send("settings.declare", describe(d), {});
    send("remote.subscribe", {{"events", true}, {"settings", true}, {"changes", true}, {"status", 4}}, {});
    send("remote.commands", Json::object(), [this](const Reply& c) {
      if (c.ok) on_commands(c.result);
    });
  }

  /// Empty when the engine's `protocol` is this app's, else what to say about it.
  std::string protocol_problem(const Reply& hello) const {
    const std::string engine = "The engine at " + address();
    if (!hello.ok) {
      return engine + " did not answer remote.hello (" + hello.error + "), so the app can't tell which protocol it speaks. This app speaks protocol " +
             std::to_string(kProtocolVersion) + ".";
    }
    const Json& protocol = hello.result.is_object() ? hello.result.value("protocol", Json()) : Json();
    if (!protocol.is_number_integer()) {
      return engine + " did not say which protocol it speaks (remote.hello has no `protocol`). This app speaks protocol " +
             std::to_string(kProtocolVersion) + ".";
    }
    if (protocol.get<int>() == kProtocolVersion) return {};
    const bool engine_newer = protocol.get<int>() > kProtocolVersion;
    return engine + " speaks protocol " + protocol.dump() + " and this app speaks protocol " + std::to_string(kProtocolVersion) +
           ": they can't work together. " +
           (engine_newer ? "Use a newer OpenIris 2 app, the one that came with that engine." : "Use an older OpenIris 2 app, the one that came with that engine.");
  }

  /// The engine speaks another protocol: say so, stop talking to it, and don't connect again by itself.
  void refuse(const std::string& why) {
    connected_ = false;
    verified_ = false;
    ++generation_;
    out_.clear();
    in_.clear();
    fail_pending(why);
    {
      std::lock_guard lock(m_);
      in_flight_.clear();
      images_cameras_ = -1;
      traces_in_flight_ = false;
      state_ = Connection::Refused;
      message_ = why;
    }
    asio::error_code ec;
    socket_.close(ec);
  }

  /// The commands and which are queries: fetch every query, the events and the traces; ready once
  /// they're all here.
  void on_commands(const Json& list) {
    std::vector<std::string> queries;
    {
      std::lock_guard lock(m_);
      allowed_.clear();
      for (const auto& c : list) {
        const std::string name = c.value("name", std::string());
        std::vector<std::string> states;
        std::string s = c.value("allowed", std::string());
        for (std::size_t at = 0; at < s.size();) {
          const std::size_t comma = s.find(", ", at);
          states.push_back(s.substr(at, comma == std::string::npos ? std::string::npos : comma - at));
          at = comma == std::string::npos ? s.size() : comma + 2;
        }
        allowed_[name] = std::move(states);
        if (c.value("query", false)) queries.push_back(name);
      }
      queries_known_ = queries;
      prefetch_left_ = static_cast<int>(queries.size()) + 2;
    }
    for (const auto& q : queries) fetch(q, true);
    send("events.recent", Json::object(), [this](const Reply& r) {
      if (r.ok) {
        std::lock_guard lock(m_);
        events_.clear();
        for (const auto& e : r.result.value("events", Json::array())) events_.push_back(event_from_json(e));
      }
      prefetched();
    });
    {
      std::lock_guard lock(m_);
      trace_number_.clear();
      trace_time_.clear();
      trace_file_t_.clear();
      trace_position_.clear();
      trace_names_.clear();
      trace_cols_.clear();
      trace_cursor_ = -1e300;
    }
    traces_in_flight_ = true;
    send("traces.recent", {{"max_points", 20000}}, [this](const Reply& r) {
      traces_in_flight_ = false;
      if (r.ok) add_traces(r.result);
      prefetched();
    });
  }

  void prefetched() {
    bool ready = false;
    {
      std::lock_guard lock(m_);
      if (prefetch_left_ > 0 && --prefetch_left_ == 0) {
        state_ = Connection::Ready;
        message_.clear();
        ready = true;
      }
    }
    if (ready) manage_images();
  }

  void send(const std::string& method, Json params, std::function<void(const Reply&)> handler) {
    if (!connected_ || (!verified_ && method != "remote.hello")) {
      if (handler) handler(Reply{false, Json(), "not connected to " + address()});
      return;
    }
    const int id = next_id_++;
    pending_[id] = {std::move(handler), oi::now()};
    write(Json{{"jsonrpc", "2.0"}, {"id", id}, {"method", method}, {"params", params.is_null() ? Json::object() : params}}.dump());
  }

  void write(std::string line) {
    line += '\n';
    out_.push_back(std::move(line));
    if (out_.size() == 1) write_next();
  }

  void write_next() {
    asio::async_write(socket_, asio::buffer(out_.front()), [this, gen = generation_](const asio::error_code& ec, std::size_t) {
      if (gen != generation_) return;
      if (ec) {
        lost(ec.message());
        return;
      }
      out_.pop_front();
      if (!out_.empty()) write_next();
    });
  }

  void read() {
    asio::async_read_until(socket_, asio::dynamic_buffer(in_, kMaxLine), '\n', [this, gen = generation_](const asio::error_code& ec, std::size_t n) {
      if (gen != generation_ || closing_) return;
      if (ec) {
        lost(ec == asio::error::eof ? "the engine closed the connection" : ec.message());
        return;
      }
      std::string line = in_.substr(0, n);
      in_.erase(0, n);
      handle(line);
      if (connected_) read();  // not after a refusal: the socket is closed
    });
  }

  void handle(const std::string& line) {
    const Json m = Json::parse(line, nullptr, false);
    if (m.is_discarded() || !m.is_object()) return;
    if (m.contains("id") && m["id"].is_number_integer()) {
      const auto it = pending_.find(m["id"].get<int>());
      if (it == pending_.end()) return;
      Pending p = std::move(it->second);
      pending_.erase(it);
      Reply r;
      if (m.contains("result")) {
        r.ok = true;
        r.result = m["result"];
        if (r.result.is_object() && r.result.contains("now") && r.result["now"].is_number()) {
          measure_clock(p.sent, oi::now(), r.result["now"].get<double>());
        }
      } else {
        r.error = m.value("error", Json::object()).value("message", std::string("error"));
      }
      if (p.handler) p.handler(r);
      return;
    }
    const std::string method = m.value("method", std::string());
    const Json params = m.value("params", Json());
    if (method == "settings") on_settings(params);
    else if (method == "changed") on_changed(params);
    else if (method == "status") on_query("status", params);
    else if (method == "event") on_event(params);
    else if (method == "images") on_images(params);
  }

  /// The engine's clock, from a round trip: the reply's time is the middle of the trip. The
  /// fastest of the last few trips is the most exact (ENGINE-SPEC 7.2).
  void measure_clock(double sent, double received, double engine_now) {
    clock_samples_.emplace_back(received - sent, engine_now - (sent + received) / 2);
    if (clock_samples_.size() > 8) clock_samples_.pop_front();
    const auto best = std::min_element(clock_samples_.begin(), clock_samples_.end());
    offset_.store(best->second, std::memory_order_relaxed);
  }

  /// Fetches a query again (not twice at once).
  void fetch(const std::string& q, bool counting = false) {
    {
      std::lock_guard lock(m_);
      if (!counting && in_flight_.count(q) != 0) return;
      in_flight_.insert(q);
    }
    send(q, Json::object(), [this, q, counting](const Reply& r) {
      if (r.ok) on_query(q, r.result);
      {
        std::lock_guard lock(m_);
        in_flight_.erase(q);
      }
      if (counting) prefetched();
    });
  }

  void on_query(const std::string& q, const Json& result) {
    {
      std::lock_guard lock(m_);
      queries_[q] = std::make_shared<const Json>(result);
      if (q == "settings.describe") rebuild_settings(result);
      if (q == "profile.status") view_.reset();  // the profile's values
      if (q == "status") stats_ = stats_from_json(result);
    }
    if (q == "samples.layout") {
      const Json d = result.value("layout", Json());
      layout_description_ = d;
      layout_generation_ = d.is_object() ? d.value("generation", std::string()) : std::string();
      try {
        layout_ = d.is_object() ? layout_from_description(d) : nullptr;
      } catch (const std::exception&) {
        layout_ = nullptr;
      }
    }
    if (q == "status" || q == "source.describe") manage_images();
  }

  void rebuild_settings(const Json& d) {  // with m_ held
    auto mirror = std::make_unique<Settings>();
    for (const auto& s : d.value("settings", Json::array())) {
      try {
        mirror->declare(param_from_json(s));
      } catch (const std::exception&) {
      }
    }
    for (const auto& s : d.value("settings", Json::array())) mirror->set_json(s.value("path", std::string()), s.value("value", Json()), ChangeOrigin::Code);
    for (const auto& decl : declared_) {
      try {
        mirror->declare(decl);  // ours, if the engine hasn't them yet
      } catch (const std::exception&) {
      }
    }
    mirror_ = std::move(mirror);
    editing_ = d.value("editing", std::vector<std::string>{});
    schema_ = d.value("schema", std::uint64_t{0});
    view_.reset();
  }

  void on_settings(const Json& p) {
    bool schema_changed = false;
    {
      std::lock_guard lock(m_);
      const Json values = p.value("values", Json::object());  // held: items() refers to it
      for (const auto& [path, value] : values.items()) mirror_->set_json(path, value, ChangeOrigin::Code);
      editing_ = p.value("editing", std::vector<std::string>{});
      schema_changed = p.value("schema", schema_) != schema_;
      view_.reset();
    }
    if (schema_changed) fetch("settings.describe");
  }

  void on_changed(const Json& p) {
    std::set<std::string> stale;
    for (const auto& t : p.value("topics", Json::array())) {
      if (t == "settings.schema") stale.insert("settings.describe");
      for (const auto& q : queries_for_topic(t.get<std::string>())) stale.insert(q);
    }
    for (const auto& q : stale) fetch(q);
  }

  void on_event(const Json& p) {
    std::lock_guard lock(m_);
    events_.push_back(event_from_json(p));
    while (events_.size() > kMaxEvents) events_.pop_front();
  }

  /// Images while tracking: every camera's whole frame, with the sample in full (ENGINE-SPEC 5.8).
  void manage_images() {
    if (!verified_) return;
    int cameras = 0;
    {
      std::lock_guard lock(m_);
      const State s = stats_.state;
      const bool running = s == State::Tracking || s == State::Recording || s == State::Calibrating;
      if (running) {
        if (auto it = queries_.find("source.describe"); it != queries_.end()) {
          cameras = static_cast<int>(it->second->value("cameras", Json::array()).size());
        }
      }
      if (cameras == images_cameras_) return;
      images_cameras_ = cameras;
    }
    Json images = false;
    if (cameras > 0) {
      Json list = Json::array();
      for (int c = 0; c < cameras; ++c) list.push_back({{"camera", c}, {"step", 1}});
      images = {{"rate", kImageRate}, {"eyes", Json::array()}, {"cameras", list}, {"sample", "full"}, {"format", "delta-zstd"}};
    }
    send("remote.subscribe", {{"images", images}}, {});
  }

  void on_images(const Json& p) {
    // The sample first: a frame set without its sample isn't shown (the overlays would be wrong).
    SampleRef sample;
    const Json& s = p.value("sample", Json());
    if (!s.is_object() || !s.contains("fields")) return;
    if (!layout_ || s.value("layout", std::string()) != layout_generation_) {
      fetch("samples.layout");  // another layout: this one waits for it
      return;
    }
    try {
      sample = SampleRef::adopt(sample_from_json(s, layout_description_, layout_));
    } catch (const std::exception&) {
      return;
    }
    std::vector<FrameRef> frames;
    for (const auto& f : p.value("frames", Json::array())) {
      FrameRef ref = decode_frame(f);
      const int c = f.value("camera", -1);
      if (!ref || c < 0 || c >= kMaxCameras) continue;
      if (frames.size() <= static_cast<std::size_t>(c)) frames.resize(static_cast<std::size_t>(c) + 1);
      frames[static_cast<std::size_t>(c)] = std::move(ref);
    }
    std::lock_guard lock(m_);
    display_.frames = std::move(frames);
    display_.sample = std::move(sample);
  }

  /// A whole frame from its JSON: pixels decoded into a frame of this client's pool.
  FrameRef decode_frame(const Json& f) {
    const int columns = f.value("columns", 0), rows = f.value("rows", 0);
    if (columns <= 0 || rows <= 0 || f.value("step", 1) != 1) return {};
    std::vector<std::uint8_t> bytes;
    try {
      bytes = base64_decode(f.value("data", std::string()));
    } catch (const std::exception&) {
      return {};
    }
    const std::size_t n = static_cast<std::size_t>(columns) * static_cast<std::size_t>(rows);
    std::vector<std::uint8_t> pixels(n);
    if (f.value("format", std::string()) == "delta-zstd") {
      const std::size_t got = ZSTD_decompress(pixels.data(), n, bytes.data(), bytes.size());
      if (ZSTD_isError(got) || got != n) return {};
      for (int j = 0; j < rows; ++j) {  // a running sum along each row, mod 256
        std::uint8_t* row = pixels.data() + static_cast<std::size_t>(j) * static_cast<std::size_t>(columns);
        for (int i = 1; i < columns; ++i) row[i] = static_cast<std::uint8_t>(row[i] + row[i - 1]);
      }
    } else if (bytes.size() == n) {
      pixels = std::move(bytes);
    } else {
      return {};
    }
    // Frames of this client's own pool, as large as the largest frame seen.
    std::erase_if(retired_pools_, [](const auto& pool) { return pool->in_use() == 0; });
    if (!pool_ || pool_->max_width() < columns || pool_->max_height() < rows) {
      const int w = std::max(columns, pool_ ? pool_->max_width() : 0), h = std::max(rows, pool_ ? pool_->max_height() : 0);
      if (pool_) retired_pools_.push_back(std::move(pool_));  // frames still shown keep it
      pool_ = std::make_unique<FramePool>(4 * kMaxCameras, w, h);
    }
    FrameRef ref = pool_->acquire();
    if (!ref) return {};
    Frame& frame = *ref.writable();
    frame.resize(columns, rows);
    for (int j = 0; j < rows; ++j) std::memcpy(frame.mutable_row(j), pixels.data() + static_cast<std::size_t>(j) * static_cast<std::size_t>(columns), static_cast<std::size_t>(columns));
    FrameInfo& info = frame.mutable_info();
    info.camera = f.value("camera", 0);
    info.frame_number = f.value("frame_number", std::uint64_t{0});
    info.hw_timestamp = f.contains("hw_timestamp") && f["hw_timestamp"].is_number() ? f["hw_timestamp"].get<double>() : kNaN;
    info.roi = {f.value("x", 0), f.value("y", 0), f.value("width", columns), f.value("height", rows)};
    return ref;
  }

  void fetch_traces() {
    if (!verified_ || traces_in_flight_) return;
    double since = 0;
    {
      std::lock_guard lock(m_);
      since = trace_cursor_;
    }
    traces_in_flight_ = true;
    send("traces.recent", {{"since", since}, {"max_points", 20000}}, [this](const Reply& r) {
      traces_in_flight_ = false;
      if (r.ok) add_traces(r.result);
    });
  }

  /// New rows of the traces (traces.recent), after those kept: columns new to this client start
  /// with NaN, columns the engine stopped keeping go on with NaN.
  void add_traces(const Json& r) {
    const Json& numbers = r.value("frame_number", Json::array());
    if (numbers.empty()) return;
    std::lock_guard lock(m_);
    // Rows that don't come after the last kept are a run that started again (its set numbers count from its start): what is kept is
    // another run's.
    if (static_cast<double>(numbers[0].get<std::uint64_t>()) <= trace_cursor_) {
      trace_number_.clear();
      trace_time_.clear();
      trace_file_t_.clear();
      trace_position_.clear();
      for (auto& c : trace_cols_) c.clear();
      trace_cursor_ = -1e300;
    }
    const Json& columns = r.value("columns", Json::object());
    for (const auto& [name, values] : columns.items()) {
      if (std::find(trace_names_.begin(), trace_names_.end(), name) == trace_names_.end()) {
        trace_names_.push_back(name);
        trace_cols_.emplace_back(trace_number_.size(), NAN);
      }
    }
    const Json& time = r.value("time", Json::array());
    const Json& file_t = r.value("file_t", Json::array());
    const Json& position = r.value("position", Json::array());
    for (std::size_t i = 0; i < numbers.size(); ++i) {
      const auto ni = numbers[i].get<std::uint64_t>();
      if (static_cast<double>(ni) <= trace_cursor_) continue;
      trace_number_.push_back(ni);
      trace_time_.push_back(i < time.size() && time[i].is_number() ? time[i].get<double>() : NAN);
      trace_file_t_.push_back(i < file_t.size() && file_t[i].is_number() ? file_t[i].get<double>() : NAN);
      trace_position_.push_back(i < position.size() && position[i].is_number_integer() ? position[i].get<std::int64_t>() : -1);
      for (std::size_t k = 0; k < trace_names_.size(); ++k) {
        float v = NAN;
        if (const auto it = columns.find(trace_names_[k]); it != columns.end() && i < it->size() && (*it)[i].is_number()) {
          v = (*it)[i].get<float>();
        }
        trace_cols_[k].push_back(v);
      }
      trace_cursor_ = static_cast<double>(ni);
    }
    // As the engine keeps: live, kTraceHistorySeconds; a file, kTraceFileSpanSeconds of it either side of
    // the frame shown; at most 100 000 rows.
    std::size_t drop = 0;
    const double f_last = trace_file_t_.empty() ? NAN : trace_file_t_.back();
    while (drop < trace_number_.size() &&
           (std::isfinite(f_last) ? !(std::abs(trace_file_t_[drop] - f_last) <= kTraceFileSpanSeconds)
                                  : trace_time_[drop] < trace_time_.back() - kTraceHistorySeconds)) {
      ++drop;
    }
    if (trace_number_.size() - drop > 100000) drop = trace_number_.size() - 100000;
    if (drop > 0) {
      trace_number_.erase(trace_number_.begin(), trace_number_.begin() + static_cast<std::ptrdiff_t>(drop));
      trace_time_.erase(trace_time_.begin(), trace_time_.begin() + static_cast<std::ptrdiff_t>(drop));
      trace_file_t_.erase(trace_file_t_.begin(), trace_file_t_.begin() + static_cast<std::ptrdiff_t>(drop));
      trace_position_.erase(trace_position_.begin(), trace_position_.begin() + static_cast<std::ptrdiff_t>(drop));
      for (auto& c : trace_cols_) c.erase(c.begin(), c.begin() + static_cast<std::ptrdiff_t>(drop));
    }
  }

  // Where and how.
  const std::string host_;
  const std::uint16_t port_;
  asio::io_context io_;
  tcp::socket socket_;
  tcp::resolver resolver_;
  asio::steady_timer retry_timer_;
  asio::executor_work_guard<asio::io_context::executor_type> work_;
  std::thread thread_;

  // The io thread's alone.
  std::atomic<bool> connected_{false};
  std::atomic<bool> verified_{false};  // the engine's `protocol` is this app's: only then is anything but remote.hello sent
  bool closing_ = false;
  std::uint64_t generation_ = 0;  // handlers of an older connection do nothing
  int next_id_ = 1;
  std::map<int, Pending> pending_;
  std::string in_;
  std::deque<std::string> out_;
  std::deque<std::pair<double, double>> clock_samples_;  // (round trip, offset)
  std::atomic<double> offset_{0.0};
  std::atomic<bool> traces_in_flight_{false};
  Json layout_description_;
  std::string layout_generation_;
  SampleLayoutPtr layout_;
  std::unique_ptr<FramePool> pool_;
  std::vector<std::unique_ptr<FramePool>> retired_pools_;

  // The copies the interface reads (m_).
  mutable std::mutex m_;
  Connection state_ = Connection::Connecting;
  std::string message_ = "connecting";
  std::map<std::string, std::shared_ptr<const Json>> queries_;
  std::vector<std::string> queries_known_;
  std::set<std::string> in_flight_;
  std::map<std::string, std::vector<std::string>> allowed_;  // command → states it's allowed in
  int prefetch_left_ = 0;
  std::unique_ptr<Settings> mirror_;  // the engine's settings, as last heard
  std::vector<ParamDesc> declared_;   // the interface's own (ui.)
  std::vector<std::string> editing_;
  std::uint64_t schema_ = 0;
  std::shared_ptr<const SettingsView> view_;
  TrackerStats stats_;
  std::deque<Event> events_;
  std::vector<std::uint64_t> trace_number_;  // each row's frame set (the key for what is new)
  std::vector<double> trace_time_;  // each row's set time (Traces::time)
  std::vector<double> trace_file_t_;  // a file playing: each row's time in it (NaN live)
  std::vector<std::int64_t> trace_position_;  // and its frame in it (-1 live)
  std::vector<std::string> trace_names_;
  std::vector<std::vector<float>> trace_cols_;
  double trace_cursor_ = -1e300;  // the newest row kept's number: the next ask is for what comes after
  Display display_;
  int images_cameras_ = -1;  // cameras the images subscription asks for (-1: not asked yet)

  // The interface thread's.
  std::mutex replies_mutex_;
  std::deque<std::pair<Done, Reply>> replies_;
  double traces_polled_ = 0, calibration_polled_ = 0, clock_polled_ = 0, check_polled_ = 0;
};

RemoteClient::RemoteClient(std::string host, std::uint16_t port) : impl_(std::make_unique<Impl>(std::move(host), port)) {}
RemoteClient::~RemoteClient() = default;

Client::Connection RemoteClient::connection() const { return impl_->connection(); }
std::string RemoteClient::connection_message() const { return impl_->connection_message(); }
std::string RemoteClient::address() const { return impl_->address(); }
void RemoteClient::run(std::string command, Json params, Done done) { impl_->run(std::move(command), std::move(params), std::move(done)); }
Json RemoteClient::call(const std::string& command, const Json& params) { return impl_->call(command, params); }
bool RemoteClient::available(const std::string& command) const { return impl_->available(command); }
std::shared_ptr<const Json> RemoteClient::query(const std::string& command) { return impl_->query(command); }
TrackerStats RemoteClient::status() { return impl_->status(); }
std::shared_ptr<const SettingsView> RemoteClient::settings() { return impl_->settings(); }
void RemoteClient::set(const std::string& path, const Value& value, Done done) { impl_->set(path, value, std::move(done)); }
void RemoteClient::set_together(const std::vector<std::pair<std::string, Value>>& values, Done done) {
  impl_->set_together(values, std::move(done));
}
void RemoteClient::begin_edit(const std::string& path) { impl_->edit(path, true); }
void RemoteClient::end_edit(const std::string& path) { impl_->edit(path, false); }
void RemoteClient::reset(const std::string& path, Done done) { impl_->reset(path, std::move(done)); }
void RemoteClient::declare(const ParamDesc& setting) { impl_->declare(setting); }
Display RemoteClient::display() { return impl_->display(); }
// Debug images stay on the computer that tracks (PLUGINS-SPEC 10).
std::shared_ptr<const DebugImage> RemoteClient::debug_image(int, const std::string&, const std::string&) { return nullptr; }
Traces RemoteClient::trace_last(double seconds, std::size_t max_points) { return impl_->trace_last(seconds, max_points); }
Traces RemoteClient::trace_between(double from, double until, std::size_t max_points) {
  return impl_->trace_between(from, until, max_points);
}
Traces RemoteClient::trace_of_file(double before, double after, std::size_t max_points) {
  return impl_->trace_of_file(before, after, max_points);
}
std::vector<Event> RemoteClient::recent_events() { return impl_->recent_events(); }
double RemoteClient::now() { return impl_->now(); }
void RemoteClient::poll() { impl_->poll(); }

bool RemoteClient::parse_address(const std::string& text, std::string& host, std::uint16_t& port) {
  port = 9010;
  std::string rest = text;
  if (!rest.empty() && rest.front() == '[') {  // [::1]:9010
    const auto close = rest.find(']');
    if (close == std::string::npos) return false;
    host = rest.substr(1, close - 1);
    rest = rest.substr(close + 1);
  } else {
    const auto colon = rest.rfind(':');
    host = rest.substr(0, colon);
    rest = colon == std::string::npos ? std::string() : rest.substr(colon);
  }
  if (host.empty()) return false;
  if (rest.empty()) return true;
  if (rest.front() != ':' || rest.size() < 2) return false;
  try {
    const int p = std::stoi(rest.substr(1));
    if (p <= 0 || p > 65535) return false;
    port = static_cast<std::uint16_t>(p);
  } catch (const std::exception&) {
    return false;
  }
  return true;
}

}  // namespace oi
