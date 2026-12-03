// The client contract on both clients (ENGINE-SPEC 10): a remote client connected to an engine in
// this process sees and does what a local client does.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <variant>

#include <asio.hpp>

#include "openiris/clock.hpp"
#include "openiris/engine.hpp"
#include "openiris/local_client.hpp"
#include "openiris/remote.hpp"
#include "openiris/remote_client.hpp"

using namespace oi;

namespace {

double time_scale() {
  const char* s = std::getenv("OI_TEST_TIME_SCALE");
  return s ? std::max(1.0, std::atof(s)) : 1.0;
}

/// Polls the client (as the interface does every frame) until `done`, at most `seconds`.
bool wait_for(Client& c, const std::function<bool()>& done, double seconds = 5.0) {
  const double end = now() + seconds * time_scale();
  while (now() < end) {
    c.poll();
    if (done()) return true;
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  c.poll();
  return done();
}

ChannelOptions json_rpc_only(std::uint16_t port = 0) {
  ChannelOptions o;
  o.json_rpc = true;
  o.port = port;
  o.shm = false;
  return o;
}

double number_of(const Value* v) {
  if (!v) return NAN;
  if (const auto* d = std::get_if<double>(v)) return *d;
  if (const auto* i = std::get_if<std::int64_t>(v)) return static_cast<double>(*i);
  return NAN;
}

/// An "engine" that is not this build's: it answers remote.hello with the reply it is given (another `protocol`, or none), and
/// keeps what it was asked and how many times it was connected to.
class FakeEngine {
 public:
  explicit FakeEngine(Json hello) : hello_(std::move(hello)), acceptor_(io_, asio::ip::tcp::endpoint(asio::ip::address_v4::loopback(), 0)) {
    accept();
    thread_ = std::thread([this] { io_.run(); });
  }
  ~FakeEngine() {
    asio::post(io_, [this] {
      asio::error_code ec;
      acceptor_.close(ec);
      for (auto& s : sessions_) s->socket.close(ec);
    });
    thread_.join();
  }
  [[nodiscard]] std::uint16_t port() const { return acceptor_.local_endpoint().port(); }
  [[nodiscard]] int connections() const { return connections_; }
  [[nodiscard]] int closed() const { return closed_; }
  [[nodiscard]] std::vector<std::string> asked() const {
    std::lock_guard lock(m_);
    return asked_;
  }

 private:
  struct Session {
    explicit Session(asio::ip::tcp::socket s) : socket(std::move(s)) {}
    asio::ip::tcp::socket socket;
    asio::streambuf buffer;
  };

  void accept() {
    acceptor_.async_accept([this](const asio::error_code& ec, asio::ip::tcp::socket socket) {
      if (ec) return;
      ++connections_;
      sessions_.push_back(std::make_shared<Session>(std::move(socket)));
      read(sessions_.back());
      accept();
    });
  }

  void read(const std::shared_ptr<Session>& session) {
    asio::async_read_until(session->socket, session->buffer, '\n', [this, session](const asio::error_code& ec, std::size_t) {
      if (ec) {
        ++closed_;
        return;
      }
      std::istream in(&session->buffer);
      std::string line;
      std::getline(in, line);
      const Json request = Json::parse(line);
      const std::string method = request.at("method");
      {
        std::lock_guard lock(m_);
        asked_.push_back(method);
      }
      Json reply = {{"jsonrpc", "2.0"}, {"id", request.at("id")}};
      if (method == "remote.hello") reply["result"] = hello_;
      else reply["error"] = {{"code", -32601}, {"message", "unknown command: " + method}};
      asio::error_code write_ec;
      asio::write(session->socket, asio::buffer(reply.dump() + "\n"), write_ec);
      read(session);
    });
  }

  Json hello_;
  asio::io_context io_;
  asio::ip::tcp::acceptor acceptor_;
  std::vector<std::shared_ptr<Session>> sessions_;
  std::thread thread_;
  mutable std::mutex m_;
  std::vector<std::string> asked_;
  std::atomic<int> connections_{0};
  std::atomic<int> closed_{0};
};

}  // namespace

TEST_CASE("remote client: an address is host:port") {
  std::string host;
  std::uint16_t port = 0;
  CHECK(RemoteClient::parse_address("127.0.0.1:9011", host, port));
  CHECK(host == "127.0.0.1");
  CHECK(port == 9011);
  CHECK(RemoteClient::parse_address("tracker.local", host, port));
  CHECK(host == "tracker.local");
  CHECK(port == 9010);
  CHECK(RemoteClient::parse_address("[::1]:9012", host, port));
  CHECK(host == "::1");
  CHECK(port == 9012);
  CHECK_FALSE(RemoteClient::parse_address(":9010", host, port));
  CHECK_FALSE(RemoteClient::parse_address("host:notaport", host, port));
  CHECK_FALSE(RemoteClient::parse_address("host:70000", host, port));
}

TEST_CASE("remote client: connects, and has the state a local client has") {
  Engine e;
  e.start_channels(json_rpc_only());
  REQUIRE(e.port() != 0);
  LocalClient local(e);
  RemoteClient remote("127.0.0.1", e.port());
  CHECK_FALSE(remote.local());
  CHECK(remote.address() == "127.0.0.1:" + std::to_string(e.port()));
  REQUIRE(wait_for(remote, [&] { return remote.connection() == Client::Connection::Ready; }));

  for (const char* q : {"pipeline.list", "analysis.list", "calibration.list", "source.describe", "outputs.describe",
                        "outputs.produced", "recording.columns", "monitor.panels", "components.describe"}) {
    INFO(q);
    CHECK(*remote.query(q) == *local.query(q));
  }
  CHECK(remote.query("profile.status")->at("current") == local.query("profile.status")->at("current"));
  CHECK(remote.status().state == State::Idle);
  CHECK(remote.available("tracking.start"));
  CHECK_FALSE(remote.available("recording.stop"));

  // The settings: the same declarations and values.
  const auto rv = remote.settings();
  const auto lv = local.settings();
  REQUIRE(rv->descriptors().size() == lv->descriptors().size());
  for (const auto& d : lv->descriptors()) {
    INFO(d.path);
    REQUIRE(rv->value(d.path) != nullptr);
    CHECK(*rv->value(d.path) == *lv->value(d.path));
  }
  const auto& threshold = rv->descriptors()[static_cast<std::size_t>(rv->index_of("pipeline.pupil.threshold.left"))];
  CHECK_FALSE(threshold.preview.empty());  // previews come too: a remote interface draws them
}

TEST_CASE("remote client: commands, settings both ways, edits, reset, its own settings") {
  Engine e;
  e.start_channels(json_rpc_only());
  Tracker& t = e.tracker();
  RemoteClient remote("127.0.0.1", e.port());
  REQUIRE(wait_for(remote, [&] { return remote.connection() == Client::Connection::Ready; }));
  const std::string path = "pipeline.pupil.threshold.left";

  // A command: the engine changes, and the change notice brings it back.
  remote.call("pipeline.remove", {{"step", "oi.glints.blob"}});
  CHECK(wait_for(remote, [&] { return remote.query("pipeline.list")->at("in_use") == t.pipeline_config(); }));
  CHECK_THROWS_AS(remote.call("recording.stop"), CommandError);

  // A setting from here: at once here, then in the engine, as the interface's change.
  std::vector<Client::Reply> replies;
  remote.set(path, 70.0, [&](const Client::Reply& r) { replies.push_back(r); });
  CHECK(number_of(remote.settings()->value(path)) == 70.0);
  auto engine_value = [&] {
    const auto snap = t.settings().snapshot();
    return number_of(&snap->value(t.settings().index_of(path)));
  };
  CHECK(wait_for(remote, [&] { return engine_value() == 70.0; }));
  CHECK(wait_for(remote, [&] { return replies.size() == 1; }));
  CHECK(replies[0].ok);
  // Refused: the reply says why, and the value goes back to the engine's.
  remote.set(path, 1e9, [&](const Client::Reply& r) { replies.push_back(r); });
  CHECK(wait_for(remote, [&] { return replies.size() == 2; }));
  CHECK_FALSE(replies[1].ok);
  CHECK(wait_for(remote, [&] { return number_of(remote.settings()->value(path)) == 70.0; }));

  // A setting changed elsewhere: heard.
  t.settings().set(path, 66.0);
  CHECK(wait_for(remote, [&] { return number_of(remote.settings()->value(path)) == 66.0; }));

  // Reset: to the profile's value or the default.
  remote.reset(path);
  const double def = std::get<double>(t.settings().snapshot()->desc(t.settings().index_of(path)).default_value);
  CHECK(wait_for(remote, [&] { return number_of(remote.settings()->value(path)) == def; }));

  // Its own settings: here at once, in the engine soon after.
  ParamDesc mine;
  mine.path = "ui.test_choice";
  mine.type = ParamType::Choice;
  mine.default_value = std::string("b");
  mine.choices = {"a", "b"};
  remote.declare(mine);
  CHECK(remote.settings()->index_of("ui.test_choice") >= 0);
  CHECK(wait_for(remote, [&] { return t.settings().index_of("ui.test_choice") >= 0; }));
  mine.path = "pipeline.mine";
  CHECK_THROWS_AS(remote.declare(mine), CommandError);

  // An edit left open by an interface that goes away is ended for it.
  {
    RemoteClient other("127.0.0.1", e.port());
    REQUIRE(wait_for(other, [&] { return other.connection() == Client::Connection::Ready; }));
    other.begin_edit(path);
    CHECK(other.settings()->editing(path));
    CHECK(wait_for(other, [&] { return t.settings().editing() == std::vector<std::string>{path}; }));
  }
  CHECK(wait_for(remote, [&] { return t.settings().editing().empty(); }));
}

TEST_CASE("remote client: frames with their sample, traces, events and the engine's clock") {
  Engine e;
  e.tracker().settings().set("source.cameras.synthetic.frame_rate", 300.0);
  e.start_channels(json_rpc_only());
  RemoteClient remote("127.0.0.1", e.port());
  REQUIRE(wait_for(remote, [&] { return remote.connection() == Client::Connection::Ready; }));
  remote.call("tracking.start");

  // Whole frames and the sample measured on them, read as the app reads a local one.
  REQUIRE(wait_for(remote, [&] {
    const Display d = remote.display();
    return d.sample && d.frames.size() == 2 && d.frames[0] && d.frames[1];
  }));
  const Display d = remote.display();
  CHECK(d.frames[0]->info().frame_number == d.sample->info.frame_number);
  CHECK(d.frames[0]->width() > 0);
  CHECK(d.frames[0]->info().roi.width == d.frames[0]->width());
  const auto c = d.sample->read<out::PupilCenter>(Eye::Left);
  REQUIRE(c.good());
  CHECK(c->center.x > 0);
  const auto contour = d.sample->read<out::PupilContour>(Eye::Left);
  CHECK(contour);

  // Traces: the engine's columns, filled as it tracks.
  REQUIRE(wait_for(remote, [&] {
    const Traces tr = remote.trace_last(1e300, 4000);
    const auto* x = tr.column("left_pupil_center_x");
    return x && tr.time.size() > 50 && std::any_of(x->begin(), x->end(), [](float v) { return !std::isnan(v); });
  }));
  // Each row's camera time comes with it, in order; the last seconds of it are from the newest back.
  const Traces placed = remote.trace_last(1e300, 4000);
  REQUIRE(placed.time.size() == placed.time.size());
  for (std::size_t i = 0; i < placed.time.size(); ++i) {
    CHECK(std::isfinite(placed.time[i]));
    if (i > 0) CHECK(placed.time[i] > placed.time[i - 1]);
  }
  const Traces last = remote.trace_last(0.1, 4000);
  REQUIRE_FALSE(last.time.empty());
  CHECK(last.time.back() == placed.time.back());
  CHECK(last.time.back() - last.time.front() <= 0.1);
  // A window between two times (a paused Monitor scrolled back), from the mirrored rows: the rows in it.
  const double mid = placed.time[placed.time.size() / 2];
  const Traces window = remote.trace_between(mid - 0.05, mid + 0.05, 4000);
  REQUIRE_FALSE(window.time.empty());
  CHECK(window.time.front() >= mid - 0.05);
  CHECK(window.time.back() <= mid + 0.05);

  // Events, as they happen.
  remote.call("event.add", {{"message", "stimulus on"}});
  CHECK(wait_for(remote, [&] {
    for (const auto& ev : remote.recent_events()) {
      if (ev.message == "stimulus on") return true;
    }
    return false;
  }));

  // The status, and the clock: one process here, so the engine's time is this one's.
  CHECK(wait_for(remote, [&] { return remote.status().state == State::Tracking; }));
  CHECK(std::abs(remote.now() - now()) < 0.05);
  remote.call("tracking.stop");
}

TEST_CASE("remote client: says when the engine goes away, keeps what it had, and comes back") {
  Engine e;
  e.start_channels(json_rpc_only());
  const std::uint16_t port = e.port();
  RemoteClient remote("127.0.0.1", port);
  REQUIRE(wait_for(remote, [&] { return remote.connection() == Client::Connection::Ready; }));
  const auto list = remote.query("pipeline.list");

  e.stop_channels();
  CHECK(wait_for(remote, [&] { return remote.connection() == Client::Connection::Lost; }));
  CHECK_FALSE(remote.connection_message().empty());
  CHECK(*remote.query("pipeline.list") == *list);  // the last state, still shown
  CHECK_THROWS_AS(remote.call("status"), CommandError);

  e.start_channels(json_rpc_only(port));
  REQUIRE(e.port() == port);
  CHECK(wait_for(remote, [&] { return remote.connection() == Client::Connection::Ready; }, 10.0));
  CHECK(remote.call("status").at("state") == "idle");
}

TEST_CASE("remote client: an engine of another protocol is refused with a plain message, and nothing is said to it but hello") {
  const int other = kProtocolVersion + 1;
  FakeEngine engine({{"protocol", other}, {"api", kApiVersion}, {"openiris", "a newer build"}, {"role", "interface"}});
  RemoteClient remote("127.0.0.1", engine.port());
  REQUIRE(wait_for(remote, [&] { return remote.connection() == Client::Connection::Refused; }));

  // The message names both numbers and the engine.
  const std::string message = remote.connection_message();
  INFO(message);
  CHECK(message.find("127.0.0.1:" + std::to_string(engine.port())) != std::string::npos);
  CHECK(message.find("speaks protocol " + std::to_string(other)) != std::string::npos);
  CHECK(message.find("this app speaks protocol " + std::to_string(kProtocolVersion)) != std::string::npos);
  CHECK(message.find("newer OpenIris 2 app") != std::string::npos);  // the engine's is the newer one

  // It says hello and nothing else, and does not connect again by itself (the retry is every second).
  std::this_thread::sleep_for(std::chrono::milliseconds(static_cast<int>(2500 * time_scale())));
  remote.poll();
  CHECK(remote.connection() == Client::Connection::Refused);
  CHECK(engine.connections() == 1);
  CHECK(engine.asked() == std::vector<std::string>{"remote.hello"});
  CHECK(engine.closed() == 1);  // the app hung up
  CHECK_THROWS_AS(remote.call("status"), CommandError);
  CHECK_FALSE(remote.available("tracking.start"));
}

TEST_CASE("remote client: an engine older than the app says so the other way, and one that names no protocol is refused too") {
  {
    FakeEngine engine({{"protocol", kProtocolVersion - 1}});
    RemoteClient remote("127.0.0.1", engine.port());
    REQUIRE(wait_for(remote, [&] { return remote.connection() == Client::Connection::Refused; }));
    CHECK(remote.connection_message().find("older OpenIris 2 app") != std::string::npos);
    CHECK(remote.connection_message().find("speaks protocol " + std::to_string(kProtocolVersion - 1)) != std::string::npos);
  }
  {
    FakeEngine engine({{"openiris", "no protocol in this reply"}});
    RemoteClient remote("127.0.0.1", engine.port());
    REQUIRE(wait_for(remote, [&] { return remote.connection() == Client::Connection::Refused; }));
    CHECK(remote.connection_message().find("did not say which protocol it speaks") != std::string::npos);
    CHECK(engine.asked() == std::vector<std::string>{"remote.hello"});
  }
}

TEST_CASE("remote client: an engine of this protocol is spoken to: it subscribes and asks for the commands") {
  FakeEngine engine({{"protocol", kProtocolVersion}, {"api", kApiVersion}, {"role", "interface"}});
  RemoteClient remote("127.0.0.1", engine.port());
  // This fake has no commands, so it never gets ready; what counts is what was said after hello.
  REQUIRE(wait_for(remote, [&] { return engine.asked().size() >= 3; }));
  CHECK(engine.asked() == std::vector<std::string>{"remote.hello", "remote.subscribe", "remote.commands"});
  CHECK(remote.connection() != Client::Connection::Refused);
}
