// The remote API over real sockets on localhost.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <optional>
#include <random>
#include <thread>

#include <asio.hpp>
#include <nlohmann/json.hpp>

#include "openiris/clock.hpp"
#include "openiris/remote.hpp"
#include "openiris/tracker.hpp"

using namespace oi;
using asio::ip::tcp;
using asio::ip::udp;

namespace {

// A JSON-RPC client with timeouts: a broken server fails the test instead of hanging it.
class Client {
 public:
  explicit Client(std::uint16_t port) : socket_(io_) {
    socket_.connect(tcp::endpoint(asio::ip::make_address("127.0.0.1"), port));
  }

  void send_raw(const std::string& line) { asio::write(socket_, asio::buffer(line + "\n")); }

  /// The next message, or nothing after `seconds`.
  std::optional<Json> next(double seconds = 5.0) {
    if (auto m = take_buffered()) return m;
    bool done = false;
    std::optional<Json> out;
    asio::async_read_until(socket_, asio::dynamic_buffer(buffer_), '\n', [&](const asio::error_code& ec, std::size_t n) {
      done = true;
      if (ec) return;
      out = Json::parse(buffer_.substr(0, n));
      buffer_.erase(0, n);
    });
    io_.restart();
    io_.run_for(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::duration<double>(seconds)));
    if (!done) {
      socket_.cancel();
      io_.restart();
      io_.run();
    }
    return out;
  }

  /// Calls a method and returns its reply, keeping notifications that arrive meanwhile.
  Json call(const std::string& method, const Json& params = Json::object()) {
    const int id = next_id_++;
    send_raw(Json{{"jsonrpc", "2.0"}, {"id", id}, {"method", method}, {"params", params}}.dump());
    for (int i = 0; i < 100000; ++i) {
      auto m = next();
      if (!m) throw std::runtime_error("no reply to " + method);
      if (m->contains("id") && (*m)["id"] == id) return *m;
      notifications.push_back(*m);
    }
    throw std::runtime_error("no reply to " + method);
  }

  std::vector<Json> notifications;

 private:
  std::optional<Json> take_buffered() {
    const auto pos = buffer_.find('\n');
    if (pos == std::string::npos) return std::nullopt;
    Json j = Json::parse(buffer_.substr(0, pos + 1));
    buffer_.erase(0, pos + 1);
    return j;
  }

  asio::io_context io_;
  tcp::socket socket_;
  std::string buffer_;
  int next_id_ = 1;
};

double time_scale() {
  const char* s = std::getenv("OI_TEST_TIME_SCALE");
  return s ? std::max(1.0, std::atof(s)) : 1.0;
}

RemoteConfig any_port() {
  RemoteConfig c;
  c.port = 0;
  return c;
}

}  // namespace

TEST_CASE("remote: commands run, and errors follow JSON-RPC") {
  Tracker t;
  RemoteServer server(t, any_port());
  Client c(server.port());

  auto status = c.call("status");
  REQUIRE(status["result"]["state"] == "idle");

  auto unknown = c.call("no.such.command");
  REQUIRE(unknown["error"]["code"] == -32601);

  auto refused = c.call("recording.start");  // not while idle
  REQUIRE(refused["error"]["code"] == -32000);

  c.send_raw("this is not json");
  auto parse = c.next();
  REQUIRE(parse);
  REQUIRE((*parse)["error"]["code"] == -32700);

  c.send_raw(R"({"id": 5, "method": "status"})");  // missing "jsonrpc": "2.0"
  auto invalid = c.next();
  REQUIRE((*invalid)["error"]["code"] == -32600);
  REQUIRE((*invalid)["id"] == 5);

  // A notification (no id) runs but gets no reply: the next reply is for the next request.
  c.send_raw(R"({"jsonrpc": "2.0", "method": "event.add", "params": {"message": "from a notification"}})");
  auto after = c.call("status");
  REQUIRE(after.contains("result"));
  REQUIRE(c.notifications.empty());

  auto list = c.call("remote.commands");
  REQUIRE(list["result"].size() > 10);
}

TEST_CASE("remote: subscribers get events, including state changes") {
  Tracker t;
  RemoteServer server(t, any_port());
  Client c(server.port());
  c.call("remote.subscribe", {{"events", true}});
  c.call("tracking.start");
  c.call("event.add", {{"message", "stimulus on"}});
  c.call("tracking.stop");
  // Collect what's left.
  while (auto m = c.next(0.3)) c.notifications.push_back(*m);
  bool tracking = false;
  bool stimulus = false;
  for (const auto& n : c.notifications) {
    REQUIRE(n["method"] == "event");
    if (n["params"]["source"] == "state" && n["params"]["message"] == "tracking") tracking = true;
    if (n["params"]["message"] == "stimulus on") stimulus = true;
  }
  REQUIRE(tracking);
  REQUIRE(stimulus);
}

TEST_CASE("remote: samples stream over TCP (decimated) and UDP") {
  Tracker t;
  t.settings().set("source.synthetic.frame_rate", 500.0);
  RemoteServer server(t, any_port());

  // UDP receiver on a free port.
  asio::io_context io;
  udp::socket receiver(io, udp::endpoint(asio::ip::make_address("127.0.0.1"), 0));
  const auto udp_port = receiver.local_endpoint().port();

  Client c(server.port());
  REQUIRE(c.call("remote.udp", {{"host", "127.0.0.1"}, {"port", udp_port}})["result"]["enabled"] == true);
  // TCP: only the glints, decimated; UDP: the default outputs.
  const Json sub = c.call("remote.subscribe", {{"samples", true}, {"decimate", 10}, {"outputs", {"oi/glints/*"}}});
  REQUIRE(sub["result"]["outputs"] == Json::array({"oi/glints/*"}));
  REQUIRE(c.call("remote.subscribe", {{"outputs", "oi/glints/*"}}).contains("error"));  // must be a list
  c.call("tracking.start");

  // UDP: one datagram per sample.
  int datagrams = 0;
  std::uint64_t last_frame = 0;
  receiver.non_blocking(true);
  const double end = now() + 5.0 * time_scale();
  std::array<char, 65536> buf{};
  while (datagrams < 200 && now() < end) {
    udp::endpoint from;
    asio::error_code ec;
    const std::size_t n = receiver.receive_from(asio::buffer(buf), from, 0, ec);
    if (ec == asio::error::would_block) {
      std::this_thread::sleep_for(std::chrono::microseconds(200));
      continue;
    }
    REQUIRE_FALSE(ec);
    // One flat object, keyed like the samples file's columns.
    const Json s = Json::parse(std::string(buf.data(), n));
    REQUIRE(s["left_pupil_center_status"] == "good");
    REQUIRE(s["right_pupil_center_x"].is_number());
    REQUIRE(s["left_pupil_size_diameter"].is_number());
    REQUIRE(s.contains("left_gaze_angles_h"));  // the eye model is in use: null without a model
    REQUIRE_FALSE(s.contains("left_glints_points_count"));  // not a default output
    REQUIRE(s["frame_number"].get<std::uint64_t>() >= last_frame);
    last_frame = s["frame_number"];
    ++datagrams;
  }
  REQUIRE(datagrams >= 200);

  // TCP: decimated sample notifications.
  int tcp_samples = 0;
  while (tcp_samples < 20) {
    auto m = c.next(5.0 * time_scale());
    REQUIRE(m);
    if ((*m)["method"] != "sample") continue;
    const Json& p = (*m)["params"];
    REQUIRE(p["left_glints_points_count"].is_number());
    REQUIRE(p.contains("frame_number"));
    REQUIRE_FALSE(p.contains("left_pupil_center_x"));
    ++tcp_samples;
  }
  c.call("tracking.stop");
}

TEST_CASE("remote: remote.udp without outputs means the default ones, whatever came before") {
  Tracker t;
  RemoteServer server(t, any_port());
  const Json defaults = default_stream_outputs();
  const Json glints = Json::array({"oi/glints/*"});
  {
    Client first(server.port());
    REQUIRE(first.call("remote.udp", {{"port", 9}, {"outputs", glints}})["result"]["outputs"] == glints);
    // The same client, setting the stream up again without naming outputs.
    REQUIRE(first.call("remote.udp", {{"port", 9}})["result"]["outputs"] == defaults);
    REQUIRE(first.call("remote.udp", {{"port", 9}, {"outputs", glints}})["result"]["outputs"] == glints);
  }
  // A later client, after the first one's glints: the UDP stream is the server's, but its outputs
  // don't carry over.
  Client second(server.port());
  REQUIRE(second.call("remote.udp", {{"port", 9}})["result"]["outputs"] == defaults);
  second.call("remote.udp", {{"enabled", false}});

  // remote.subscribe is per connection: there, what isn't given keeps this connection's choice.
  REQUIRE(second.call("remote.subscribe", {{"samples", true}, {"outputs", glints}})["result"]["outputs"] == glints);
  REQUIRE(second.call("remote.subscribe", {{"events", true}})["result"]["outputs"] == glints);
  Client third(server.port());
  REQUIRE(third.call("remote.subscribe", {{"samples", true}})["result"]["outputs"] == defaults);
}

TEST_CASE("remote: the server shuts down cleanly with clients connected while tracking") {
  Tracker t;
  t.settings().set("source.synthetic.frame_rate", 1000.0);
  std::optional<Client> c;
  {
    RemoteServer server(t, any_port());
    c.emplace(server.port());
    c->call("remote.subscribe", {{"samples", true}, {"events", true}});
    c->call("tracking.start");
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    REQUIRE(server.clients() == 1);
  }  // destroyed here, while samples are flowing
  // The tracker keeps running without the server.
  std::this_thread::sleep_for(std::chrono::milliseconds(100));
  REQUIRE(t.state() == State::Tracking);
  t.stop();
}

TEST_CASE("remote: clients come and go") {
  Tracker t;
  RemoteServer server(t, any_port());
  for (int i = 0; i < 20; ++i) {
    Client c(server.port());
    REQUIRE(c.call("status").contains("result"));
  }
  const double end = now() + 2.0;
  while (server.clients() > 0 && now() < end) std::this_thread::sleep_for(std::chrono::milliseconds(5));
  REQUIRE(server.clients() == 0);
}

#ifdef OPENIRIS_TEST_PYTHON
TEST_CASE("remote: the Python client works end to end") {
  Tracker t;
  RemoteServer server(t, any_port());
  const std::string cmd = std::string("\"") + OPENIRIS_TEST_PYTHON + "\" \"" + OPENIRIS_PYTHON_CLIENT_DIR +
                          "/test_client.py\" " + std::to_string(server.port());
  // Twice against the same server: nothing one client set up should change what the next one gets.
  for (int run = 1; run <= 2; ++run) {
    INFO("run " << run);
#if defined(_WIN32)
    // cmd.exe strips the outer quotes of a command line that starts with one: add another pair.
    const int rc = std::system(("\"" + cmd + "\"").c_str());
#else
    const int rc = std::system(cmd.c_str());
#endif
    REQUIRE(rc == 0);
  }
}
#endif

TEST_CASE("legacy: OpenIris's text protocol works over TCP and UDP") {
  Tracker t;
  t.settings().set("source.synthetic.frame_rate", 500.0);
  LegacyConfig config;
  config.tcp_port = 0;
  config.udp_port = 0;
  LegacyServer legacy(t, config);

  asio::io_context io;
  tcp::socket sock(io);
  sock.connect(tcp::endpoint(asio::ip::make_address("127.0.0.1"), legacy.tcp_port()));
  auto ask = [&](const std::string& command, bool expect_reply = true) {
    asio::write(sock, asio::buffer(command + "\n"));
    if (!expect_reply) return std::string();
    std::array<char, 65536> buf{};
    const std::size_t n = sock.read_some(asio::buffer(buf));
    return std::string(buf.data(), n);
  };
  // TCP may deliver a long reply in pieces: read until it's complete JSON.
  auto ask_json = [&](const std::string& command) {
    std::string reply = ask(command);
    while (!Json::accept(reply)) {
      std::array<char, 65536> buf{};
      reply.append(buf.data(), sock.read_some(asio::buffer(buf)));
    }
    return Json::parse(reply);
  };

  REQUIRE(ask("TESEMPTY") == "D");
  ask("SETSESSIONNAME|legacy_test", false);
  t.commands().invoke("tracking.start");
  for (int i = 0; i < 100 && !t.latest_sample(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(20 * static_cast<int>(time_scale())));
  REQUIRE(t.latest_sample());
  const std::string frame = ask("RECORDEVENT|old script was here");
  REQUIRE(std::stoull(frame) > 0);
  const Json data = ask_json("GETDATA");
  REQUIRE(data["Left"]["Pupil"]["Center"]["X"].is_number());
  REQUIRE(data["Right"]["FrameNumber"].get<std::uint64_t>() > 0);
  const Json next = ask_json("WAITFORDATA");
  REQUIRE(next["Left"]["FrameNumber"].get<std::uint64_t>() >= data["Left"]["FrameNumber"].get<std::uint64_t>());
  REQUIRE(t.settings().to_json()["recording.session_name"] == "legacy_test");

  // UDP: one command per datagram, reply to the sender.
  udp::socket u(io, udp::endpoint(asio::ip::make_address("127.0.0.1"), 0));
  const udp::endpoint server(asio::ip::make_address("127.0.0.1"), legacy.udp_port());
  u.send_to(asio::buffer(std::string("GETDATA")), server);
  std::array<char, 65536> buf{};
  udp::endpoint from;
  const std::size_t n = u.receive_from(asio::buffer(buf), from);
  REQUIRE(Json::parse(std::string(buf.data(), n))["Left"]["Pupil"]["Center"]["Y"].is_number());

  ask("UNKNOWNCOMMAND", false);  // ignored, as in OpenIris
  REQUIRE(ask("TESEMPTY") == "D");
  t.stop();
}

TEST_CASE("remote: garbage, broken JSON, huge lines and connection storms don't hurt the server") {
  Tracker t;
  RemoteServer server(t, any_port());
  asio::io_context io;
  std::mt19937 rng(42);
  // Random bytes, broken JSON, wrong types, from many short-lived connections.
  const std::vector<std::string> nasty = {
      "{", "}", "[]", "null", "42", "\"string\"", R"({"jsonrpc":"2.0"})", R"({"jsonrpc":"2.0","method":5,"id":1})",
      R"({"jsonrpc":"2.0","method":"settings.set","id":2,"params":"not an object"})",
      R"({"jsonrpc":"2.0","method":"settings.set","id":3,"params":{"path":5,"value":[1,2]}})",
      R"({"jsonrpc":"2.0","method":"tracking.start","id":4,"params":{"pacing":17}})",
      R"({"jsonrpc":"2.0","method":"playback.seek","id":5,"params":{"position":"far"}})",
      std::string(100, '\0'), "\xff\xfe\xfd garbage \x01\x02"};
  for (int round = 0; round < 50; ++round) {
    tcp::socket s(io);
    s.connect(tcp::endpoint(asio::ip::make_address("127.0.0.1"), server.port()));
    std::string junk;
    for (int i = 0; i < 20; ++i) {
      if (rng() % 3 == 0) {
        for (int b = 0; b < 200; ++b) junk += static_cast<char>(rng() % 256);
      } else {
        junk += nasty[rng() % nasty.size()];
      }
      junk += '\n';
    }
    asio::error_code ec;
    asio::write(s, asio::buffer(junk), ec);
    s.close(ec);  // drop without reading the replies
  }
  // A line longer than the limit (1 MB) closes that connection, not the server.
  {
    tcp::socket s(io);
    s.connect(tcp::endpoint(asio::ip::make_address("127.0.0.1"), server.port()));
    std::string huge(1 << 21, 'x');
    asio::error_code ec;
    asio::write(s, asio::buffer(huge), ec);
    s.close(ec);
  }
  // The server still answers normally, and the tracker survived whatever was started.
  Client c(server.port());
  REQUIRE(c.call("status").contains("result"));
  t.stop();
  REQUIRE(t.state() == State::Idle);
}
