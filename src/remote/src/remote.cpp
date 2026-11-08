#include "openiris/remote.hpp"

#include <array>
#include <atomic>
#include <cctype>
#include <cmath>
#include <functional>
#include <deque>
#include <mutex>
#include <set>
#include <thread>

#include <asio.hpp>

#include "openiris/commands.hpp"
#include "openiris/settings.hpp"
#include "openiris/tracker.hpp"

namespace oi {

namespace {

using asio::ip::tcp;
using asio::ip::udp;

// JSON-RPC 2.0 error codes.
constexpr int kParseError = -32700;
constexpr int kInvalidRequest = -32600;
constexpr int kMethodNotFound = -32601;
constexpr int kCommandError = -32000;

constexpr std::size_t kMaxLine = 1 << 20;     // a request longer than 1 MB is refused
constexpr std::size_t kMaxQueued = 20000;     // messages waiting for a slow client before it's dropped

Json number(double v) { return std::isnan(v) ? Json(nullptr) : Json(v); }

Json eye_json(const EyeResult& r) {
  if (!r.tracked) return nullptr;
  return {{"status", to_string(r.pupil.status)},
          {"x", number(r.pupil.cx)},
          {"y", number(r.pupil.cy)},
          {"d", number(r.pupil.diameter)},
          {"q", number(r.pupil.quality)}};
}

Json error_reply(const Json& id, int code, const std::string& message) {
  return {{"jsonrpc", "2.0"}, {"id", id}, {"error", {{"code", code}, {"message", message}}}};
}

}  // namespace

Json sample_json(const Sample& s) {
  return {{"frame", s.frame_number},
          {"t", number(s.hw_timestamp)},
          {"host_t", number(s.times.arrival)},
          {"latency_ms", number(s.times.latency() * 1000.0)},
          {"pos", s.source_position},
          {"left", eye_json(s.eyes[0])},
          {"right", eye_json(s.eyes[1])},
          {"head", s.head.status == Status::NotMeasured
                       ? Json(nullptr)
                       : Json{{"status", to_string(s.head.status)},
                              {"yaw", number(s.head.yaw)},
                              {"pitch", number(s.head.pitch)},
                              {"roll", number(s.head.roll)},
                              {"x", number(s.head.x)},
                              {"y", number(s.head.y)},
                              {"z", number(s.head.z)}}}};
}

class RemoteServer::Impl {
 public:
  Impl(Tracker& tracker, RemoteConfig config)
      : tracker_(tracker), acceptor_(io_), udp_socket_(io_) {
    const auto address = asio::ip::make_address(config.bind);
    const tcp::endpoint endpoint(address, config.port);
    acceptor_.open(endpoint.protocol());
    acceptor_.set_option(tcp::acceptor::reuse_address(true));
    acceptor_.bind(endpoint);
    acceptor_.listen();
    port_ = acceptor_.local_endpoint().port();
    udp_socket_.open(udp::v4());
    udp_socket_.non_blocking(true);  // the live thread never waits on the network

    event_listener_ = tracker_.on_event([this](const Event& e) { on_event(e); });
    sample_listener_ = tracker_.on_sample([this](const Sample& s) { on_sample(s); });

    accept();
    thread_ = std::thread([this] {
      configure_current_thread("oi-remote", ThreadPriority::Normal);
      io_.run();
    });
  }

  ~Impl() {
    // After these return, the tracker never calls into this object again.
    tracker_.remove_sample_listener(sample_listener_);
    tracker_.remove_event_listener(event_listener_);
    io_.stop();
    if (thread_.joinable()) thread_.join();
    // The io thread is gone: close everything from here.
    asio::error_code ec;
    acceptor_.close(ec);
    for (auto& s : sessions_) s->close();
    sessions_.clear();
  }

  [[nodiscard]] std::uint16_t port() const { return port_; }
  [[nodiscard]] std::size_t clients() const { return client_count_.load(); }

 private:
  class Session : public std::enable_shared_from_this<Session> {
   public:
    Session(Impl& server, tcp::socket socket) : server_(server), socket_(std::move(socket)) {
      asio::error_code ec;
      socket_.set_option(tcp::no_delay(true), ec);  // replies and notifications go out at once
    }

    void start() { read(); }

    void close() {
      asio::error_code ec;
      socket_.shutdown(tcp::socket::shutdown_both, ec);
      socket_.close(ec);
    }

    void send(const Json& message) {
      if (queue_.size() >= kMaxQueued) {
        // The client doesn't keep up: drop it rather than let memory grow without bound.
        close();
        return;
      }
      queue_.push_back(message.dump() + "\n");
      if (queue_.size() == 1) write();
    }

    bool events = false;
    bool samples = false;
    int decimate = 1;
    std::uint64_t seen = 0;

   private:
    void read() {
      auto self = shared_from_this();
      asio::async_read_until(socket_, asio::dynamic_buffer(buffer_, kMaxLine), '\n',
                             [this, self](const asio::error_code& ec, std::size_t n) {
                               if (ec) {
                                 if (ec == asio::error::not_found) {
                                   send(error_reply(nullptr, kInvalidRequest, "request too long"));
                                 }
                                 server_.remove(self);
                                 return;
                               }
                               std::string line = buffer_.substr(0, n);
                               buffer_.erase(0, n);
                               while (!line.empty() && (line.back() == '\n' || line.back() == '\r')) line.pop_back();
                               if (!line.empty()) server_.handle(*this, line);
                               read();
                             });
    }

    void write() {
      auto self = shared_from_this();
      asio::async_write(socket_, asio::buffer(queue_.front()), [this, self](const asio::error_code& ec, std::size_t) {
        if (ec) {
          server_.remove(self);
          return;
        }
        queue_.pop_front();
        if (!queue_.empty()) write();
      });
    }

    Impl& server_;
    tcp::socket socket_;
    std::string buffer_;
    std::deque<std::string> queue_;
  };

  void accept() {
    acceptor_.async_accept([this](const asio::error_code& ec, tcp::socket socket) {
      if (ec) return;  // closed
      auto session = std::make_shared<Session>(*this, std::move(socket));
      sessions_.insert(session);
      client_count_.store(sessions_.size());
      session->start();
      accept();
    });
  }

  void remove(const std::shared_ptr<Session>& s) {
    s->close();
    sessions_.erase(s);
    client_count_.store(sessions_.size());
    update_sample_subscribers();
  }

  void update_sample_subscribers() {
    int n = 0;
    for (const auto& s : sessions_) n += s->samples ? 1 : 0;
    sample_subscribers_.store(n);
  }

  // Runs on the io thread.
  void handle(Session& session, const std::string& line) {
    Json request = Json::parse(line, nullptr, false);
    if (request.is_discarded()) {
      session.send(error_reply(nullptr, kParseError, "not valid JSON"));
      return;
    }
    if (!request.is_object() || request.value("jsonrpc", "") != "2.0" || !request.contains("method") ||
        !request["method"].is_string()) {
      session.send(error_reply(request.is_object() ? request.value("id", Json(nullptr)) : Json(nullptr), kInvalidRequest,
                               "expected a JSON-RPC 2.0 request object"));
      return;
    }
    const bool notification = !request.contains("id");
    const Json id = request.value("id", Json(nullptr));
    const std::string method = request["method"];
    const Json params = request.value("params", Json::object());

    Json reply;
    try {
      Json result;
      if (method == "remote.subscribe") {
        session.events = params.value("events", session.events);
        session.samples = params.value("samples", session.samples);
        session.decimate = std::max(1, params.value("decimate", session.decimate));
        update_sample_subscribers();
        result = {{"events", session.events}, {"samples", session.samples}, {"decimate", session.decimate}};
      } else if (method == "remote.udp") {
        result = configure_udp(params);
      } else if (method == "remote.commands") {
        result = Json::array();
        for (const auto& c : tracker_.commands().list()) {
          result.push_back({{"name", c.name}, {"help", c.help}, {"allowed", c.allowed.describe()}});
        }
      } else {
        result = tracker_.commands().invoke(method, params);
      }
      reply = {{"jsonrpc", "2.0"}, {"id", id}, {"result", result}};
    } catch (const CommandError& e) {
      const std::string what = e.what();
      reply = error_reply(id, what.rfind("unknown command", 0) == 0 ? kMethodNotFound : kCommandError, what);
    } catch (const std::exception& e) {
      reply = error_reply(id, kCommandError, e.what());
    }
    if (!notification) session.send(reply);
  }

  Json configure_udp(const Json& params) {
    std::lock_guard lock(udp_mutex_);
    if (!params.value("enabled", true)) {
      udp_enabled_ = false;
      return {{"enabled", false}};
    }
    const std::string host = params.value("host", std::string("127.0.0.1"));
    const auto port = params.at("port").get<std::uint16_t>();
    udp_target_ = udp::endpoint(asio::ip::make_address(host), port);
    udp_enabled_ = true;
    return {{"enabled", true}, {"host", host}, {"port", port}};
  }

  // Any thread.
  void on_event(const Event& e) {
    Json n = {{"jsonrpc", "2.0"},
              {"method", "event"},
              {"params", {{"time", e.time}, {"frame", e.frame_number}, {"source", e.source}, {"message", e.message}}}};
    asio::post(io_, [this, n = std::move(n)] {
      for (const auto& s : sessions_) {
        if (s->events) s->send(n);
      }
    });
  }

  // The live thread: keep it short.
  void on_sample(const Sample& s) {
    {
      std::unique_lock lock(udp_mutex_, std::try_to_lock);  // never wait on a reconfiguration
      if (lock.owns_lock() && udp_enabled_) {
        const std::string payload = sample_json(s).dump();
        asio::error_code ec;
        udp_socket_.send_to(asio::buffer(payload), udp_target_, 0, ec);  // non-blocking; a full buffer drops
      }
    }
    if (sample_subscribers_.load(std::memory_order_relaxed) > 0) {
      Json n = {{"jsonrpc", "2.0"}, {"method", "sample"}, {"params", sample_json(s)}};
      asio::post(io_, [this, n = std::move(n)] {
        for (const auto& session : sessions_) {
          if (session->samples && (session->seen++ % static_cast<std::uint64_t>(session->decimate)) == 0) session->send(n);
        }
      });
    }
  }

  Tracker& tracker_;
  asio::io_context io_;
  tcp::acceptor acceptor_;
  udp::socket udp_socket_;
  std::mutex udp_mutex_;
  udp::endpoint udp_target_;
  bool udp_enabled_ = false;
  std::set<std::shared_ptr<Session>> sessions_;
  std::atomic<std::size_t> client_count_{0};
  std::atomic<int> sample_subscribers_{0};
  std::uint16_t port_ = 0;
  int event_listener_ = 0;
  int sample_listener_ = 0;
  std::thread thread_;
};

// ---------------------------------------------------------------------------------------------
// The legacy adapter
// ---------------------------------------------------------------------------------------------

Json legacy_data_json(const Sample* s) {
  auto eye = [&](int i) -> Json {
    if (!s || !s->eyes[static_cast<std::size_t>(i)].tracked) {
      return {{"FrameNumber", nullptr}, {"Seconds", nullptr}, {"Pupil", nullptr}, {"CRs", Json::array()}};
    }
    const EyeResult& r = s->eyes[static_cast<std::size_t>(i)];
    Json crs = Json::array();
    for (int g = 0; g < r.glints.count; ++g) {
      crs.push_back({{"X", number(r.glints.items[static_cast<std::size_t>(g)].x)},
                     {"Y", number(r.glints.items[static_cast<std::size_t>(g)].y)}});
    }
    return {{"FrameNumber", r.frame_number},
            {"Seconds", number(r.hw_timestamp)},
            {"Pupil",
             {{"Center", {{"X", number(r.pupil.cx)}, {"Y", number(r.pupil.cy)}}},
              {"Size", {{"Width", number(r.pupil.diameter)}, {"Height", number(r.pupil.diameter)}}},
              {"Angle", 0.0}}},
            {"CRs", crs}};
  };
  return {{"Left", eye(0)}, {"Right", eye(1)}, {"Extra", nullptr}};
}

class LegacyServer::Impl {
 public:
  Impl(Tracker& tracker, LegacyConfig config) : tracker_(tracker), acceptor_(io_), udp_(io_) {
    const auto address = asio::ip::make_address(config.bind);
    const tcp::endpoint te(address, config.tcp_port);
    acceptor_.open(te.protocol());
    acceptor_.set_option(tcp::acceptor::reuse_address(true));
    acceptor_.bind(te);
    acceptor_.listen();
    udp_.open(udp::v4());
    udp_.bind(udp::endpoint(address, config.udp_port));
    listener_ = tracker_.on_sample([this](const Sample& s) {
      std::lock_guard lock(waiters_mutex_);
      if (waiters_.empty()) return;
      std::vector<std::function<void(const Sample&)>> w;
      w.swap(waiters_);
      asio::post(io_, [w = std::move(w), s] {
        for (auto& f : w) f(s);
      });
    });
    accept();
    receive_udp();
    thread_ = std::thread([this] {
      configure_current_thread("oi-legacy", ThreadPriority::Normal);
      io_.run();
    });
  }

  ~Impl() {
    tracker_.remove_sample_listener(listener_);
    io_.stop();
    if (thread_.joinable()) thread_.join();
    asio::error_code ec;
    acceptor_.close(ec);
    udp_.close(ec);
  }

  [[nodiscard]] std::uint16_t tcp_port() const { return acceptor_.local_endpoint().port(); }
  [[nodiscard]] std::uint16_t udp_port() const { return udp_.local_endpoint().port(); }

 private:
  using Reply = std::function<void(const std::string&)>;

  // Runs one command; calls reply (maybe later, for WAITFORDATA) unless the command has no reply.
  void execute(const std::string& line, const Reply& reply) {
    std::string text = line;
    while (!text.empty() && (text.back() == '\r' || text.back() == '\n')) text.pop_back();
    const auto bar = text.find('|');
    std::string command = text.substr(0, bar);
    const std::string data = bar == std::string::npos ? std::string() : text.substr(bar + 1);
    for (char& c : command) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    auto run = [&](const std::string& name, const Json& params = Json::object()) {
      try {
        return tracker_.commands().invoke(name, params);
      } catch (const std::exception&) {
        return Json();  // like OpenIris: refused commands are ignored
      }
    };
    if (command == "STARTRECORDING") {
      run("recording.start");
    } else if (command == "STOPRECORDING") {
      run("recording.stop");
    } else if (command == "SETSESSIONNAME") {
      run("settings.set", {{"path", "recording.session_name"}, {"value", data}});
    } else if (command == "RECORDEVENT") {
      run("event.add", {{"message", data}, {"source", "remote"}});
      const auto s = tracker_.latest_sample();
      reply(std::to_string(s ? s->frame_number : 0));
    } else if (command == "GETDATA") {
      const auto s = tracker_.latest_sample();
      reply(legacy_data_json(s ? &*s : nullptr).dump());
    } else if (command == "WAITFORDATA") {
      std::lock_guard lock(waiters_mutex_);
      waiters_.push_back([reply](const Sample& s) { reply(legacy_data_json(&s).dump()); });
    } else if (command == "CALIBRATION") {
      reply("ack");
    } else if (command == "TESEMPTY") {
      reply("D");
    }
  }

  struct Connection : std::enable_shared_from_this<Connection> {
    explicit Connection(Impl& s, tcp::socket sock) : server(s), socket(std::move(sock)) {}
    Impl& server;
    tcp::socket socket;
    std::string buffer;
    std::deque<std::string> out;
    void read() {
      auto self = shared_from_this();
      asio::async_read_until(socket, asio::dynamic_buffer(buffer, kMaxLine), '\n',
                             [this, self](const asio::error_code& ec, std::size_t n) {
                               if (ec) return;
                               const std::string line = buffer.substr(0, n);
                               buffer.erase(0, n);
                               std::weak_ptr<Connection> weak = self;
                               server.execute(line, [weak](const std::string& r) {
                                 if (auto c = weak.lock()) c->send(r);
                               });
                               read();
                             });
    }
    void send(const std::string& r) {
      out.push_back(r);
      if (out.size() == 1) write();
    }
    void write() {
      auto self = shared_from_this();
      asio::async_write(socket, asio::buffer(out.front()), [this, self](const asio::error_code& ec, std::size_t) {
        if (ec) return;
        out.pop_front();
        if (!out.empty()) write();
      });
    }
  };

  void accept() {
    acceptor_.async_accept([this](const asio::error_code& ec, tcp::socket socket) {
      if (ec) return;
      asio::error_code e2;
      socket.set_option(tcp::no_delay(true), e2);
      auto c = std::make_shared<Connection>(*this, std::move(socket));
      c->read();
      accept();
    });
  }

  void receive_udp() {
    udp_.async_receive_from(asio::buffer(udp_buffer_), udp_from_, [this](const asio::error_code& ec, std::size_t n) {
      if (ec) {
        if (ec == asio::error::operation_aborted) return;
        receive_udp();
        return;
      }
      const udp::endpoint to = udp_from_;
      execute(std::string(udp_buffer_.data(), n), [this, to](const std::string& r) {
        auto data = std::make_shared<std::string>(r);
        udp_.async_send_to(asio::buffer(*data), to, [data](const asio::error_code&, std::size_t) {});
      });
      receive_udp();
    });
  }

  Tracker& tracker_;
  asio::io_context io_;
  tcp::acceptor acceptor_;
  udp::socket udp_;
  std::array<char, 65536> udp_buffer_{};
  udp::endpoint udp_from_;
  std::mutex waiters_mutex_;
  std::vector<std::function<void(const Sample&)>> waiters_;
  int listener_ = 0;
  std::thread thread_;
};

LegacyServer::LegacyServer(Tracker& tracker, LegacyConfig config)
    : impl_(std::make_unique<Impl>(tracker, std::move(config))) {}
LegacyServer::~LegacyServer() = default;
std::uint16_t LegacyServer::tcp_port() const { return impl_->tcp_port(); }
std::uint16_t LegacyServer::udp_port() const { return impl_->udp_port(); }

void declare_remote_settings(Settings& settings) {
  settings.declare_bool("remote.shm", true,
                        "Publish samples in shared memory (openiris2_samples) for programs on this computer.", false);
  settings.declare_bool("remote.legacy", true,
                        "Accept OpenIris's text protocol (STARTRECORDING, GETDATA…) on TCP 9002 and UDP 9003, so "
                        "existing scripts keep working. Same address as remote.bind.",
                        false);
  settings.declare_bool("remote.enabled", true, "Accept remote control (JSON-RPC over TCP).", false);
  settings.declare_text("remote.bind", "127.0.0.1",
                        "Address to listen on. 127.0.0.1: this computer only. 0.0.0.0: every network interface "
                        "(anyone who can connect controls the tracker).",
                        false);
  settings.declare_int("remote.port", 9010, 1, 65535, "", "TCP port for remote control.", false);
}

RemoteConfig remote_config(const Settings& settings, bool* enabled) {
  const auto snap = settings.snapshot();
  RemoteConfig c;
  c.bind = std::get<std::string>(snap->value(settings.index_of("remote.bind")));
  c.port = static_cast<std::uint16_t>(std::get<std::int64_t>(snap->value(settings.index_of("remote.port"))));
  if (enabled) *enabled = std::get<bool>(snap->value(settings.index_of("remote.enabled")));
  return c;
}

LegacyConfig legacy_config(const Settings& settings, bool* enabled) {
  const auto snap = settings.snapshot();
  LegacyConfig c;
  c.bind = std::get<std::string>(snap->value(settings.index_of("remote.bind")));
  if (enabled) *enabled = std::get<bool>(snap->value(settings.index_of("remote.legacy")));
  return c;
}

RemoteServer::RemoteServer(Tracker& tracker, RemoteConfig config)
    : impl_(std::make_unique<Impl>(tracker, std::move(config))) {}
RemoteServer::~RemoteServer() = default;
std::uint16_t RemoteServer::port() const { return impl_->port(); }
std::size_t RemoteServer::clients() const { return impl_->clients(); }

}  // namespace oi
