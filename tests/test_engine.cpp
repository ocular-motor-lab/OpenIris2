// The engine (ENGINE-SPEC 7.1): a tracker and its channels, opened from the remote.* settings.
#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <optional>
#include <string>
#include <thread>

#include <asio.hpp>
#include <nlohmann/json.hpp>

#include "openiris/clock.hpp"
#include "openiris/engine.hpp"
#include "openiris/shm.hpp"

using namespace oi;
using asio::ip::tcp;

namespace {

std::string unique_shm_name() {
  return "oi2engine_" + std::to_string(static_cast<long long>(now() * 1e6) % 100000000);
}

/// Channels that can't collide with another test or a running OpenIris 2: free ports, a name of
/// their own.
ChannelOptions private_channels() {
  ChannelOptions o;
  o.port = 0;
  o.shm_name = unique_shm_name();
  return o;
}

std::optional<Endpoint> find(const Engine& e, const std::string& name) {
  for (const auto& ep : e.endpoints()) {
    if (ep.name == name) return ep;
  }
  return std::nullopt;
}

/// One JSON-RPC call over a fresh connection.
Json call(std::uint16_t port, const std::string& method) {
  asio::io_context io;
  tcp::socket s(io);
  s.connect(tcp::endpoint(asio::ip::make_address("127.0.0.1"), port));
  asio::write(s, asio::buffer(Json{{"jsonrpc", "2.0"}, {"id", 1}, {"method", method}}.dump() + "\n"));
  std::string line;
  asio::read_until(s, asio::dynamic_buffer(line), '\n');
  return Json::parse(line.substr(0, line.find('\n')));
}

}  // namespace

TEST_CASE("engine: declares the channels' settings and opens no channel until asked") {
  Engine e;
  for (const char* path : {"remote.enabled", "remote.bind", "remote.port", "remote.shm"}) {
    CHECK(e.tracker().settings().index_of(path) >= 0);
  }
  CHECK(e.endpoints().empty());
  CHECK(e.port() == 0);
  CHECK(e.remote_clients() == 0);
}

TEST_CASE("engine: opens the channels the settings turn on, and closes them") {
  Engine e;
  e.start_channels(private_channels());
  REQUIRE(e.endpoints().size() == 2);
  for (const auto& ep : e.endpoints()) CHECK(ep.ok);
  REQUIRE(e.port() != 0);
  CHECK(find(e, "JSON-RPC (TCP)")->address == "127.0.0.1:" + std::to_string(e.port()));

  // The JSON-RPC channel controls this engine's tracker; its status counts the clients connected
  // (this one) and gives the engine's clock.
  const double t0 = now();
  const Json reply = call(e.port(), "status");
  REQUIRE(reply.contains("result"));
  CHECK(reply["result"]["state"] == "idle");
  CHECK(reply["result"]["clients"] == 1);
  CHECK(reply["result"]["now"].get<double>() >= t0);

  // Opening again closes what was open first.
  e.start_channels(private_channels());
  CHECK(e.endpoints().size() == 2);
  CHECK(e.port() != 0);

  e.stop_channels();
  CHECK(e.endpoints().empty());
  CHECK(e.port() == 0);
}

TEST_CASE("engine: the settings turn channels off, and options take precedence") {
  Engine e;
  auto& s = e.tracker().settings();
  REQUIRE(s.set("remote.enabled", false).empty());
  REQUIRE(s.set("remote.shm", false).empty());

  e.start_channels(private_channels());
  const auto eps = e.endpoints();
  REQUIRE(eps.size() == 1);
  CHECK(eps[0].name == "JSON-RPC (TCP)");
  CHECK(eps[0].address == "off");
  CHECK_FALSE(eps[0].ok);
  CHECK(e.port() == 0);

  // openiris2-serve always opens JSON-RPC: it's the only way in.
  ChannelOptions o = private_channels();
  o.json_rpc = true;
  e.start_channels(o);
  CHECK(e.port() != 0);
  CHECK(!find(e, "Shared memory"));
}

TEST_CASE("engine: a channel that can't open is listed as unavailable; the others open") {
  // Take a port, then ask the engine for it.
  asio::io_context io;
  tcp::acceptor taken(io, tcp::endpoint(asio::ip::make_address("127.0.0.1"), 0));
  ChannelOptions o = private_channels();
  o.port = taken.local_endpoint().port();

  Engine e;
  e.start_channels(o);
  const auto rpc = find(e, "JSON-RPC (TCP)");
  REQUIRE(rpc);
  CHECK_FALSE(rpc->ok);
  CHECK(rpc->address.rfind("unavailable: ", 0) == 0);
  CHECK(e.port() == 0);
  REQUIRE(find(e, "Shared memory").has_value());
  CHECK(find(e, "Shared memory")->ok);
}

TEST_CASE("engine: two engines on one computer each have shared memory when each has a name of its own (#70)") {
  // The first takes the name; a second with the same one runs without shared memory and says so.
  Engine first, second, third;
  ChannelOptions a = private_channels();
  first.start_channels(a);
  REQUIRE(find(first, "Shared memory").has_value());
  CHECK(find(first, "Shared memory")->ok);

  second.start_channels(a);  // the same name (the port is free: 0 picks one)
  REQUIRE(find(second, "Shared memory").has_value());
  CHECK_FALSE(find(second, "Shared memory")->ok);
  CHECK(find(second, "Shared memory")->address.rfind("unavailable: ", 0) == 0);
  CHECK(second.port() != 0);  // JSON-RPC is not shared memory: it opens

  // A name of its own (openiris2-serve --shm): both are there, and each is read by its own name.
  ChannelOptions b = private_channels();
  REQUIRE(b.shm_name != a.shm_name);
  third.start_channels(b);
  REQUIRE(find(third, "Shared memory").has_value());
  CHECK(find(third, "Shared memory")->ok);
  CHECK(find(first, "Shared memory")->ok);
  CHECK_NOTHROW(ShmReader(a.shm_name));
  CHECK_NOTHROW(ShmReader(b.shm_name));
}

TEST_CASE("engine: counts remote clients, and shuts down while tracking with one connected") {
  Engine e;
  e.tracker().settings().set("source.cameras.synthetic.frame_rate", 500.0);
  e.start_channels(private_channels());
  REQUIRE(e.port() != 0);
  e.tracker().commands().invoke("tracking.start");

  asio::io_context io;
  tcp::socket client(io);
  client.connect(tcp::endpoint(asio::ip::make_address("127.0.0.1"), e.port()));
  const double deadline = now() + 5.0;
  while (e.remote_clients() == 0 && now() < deadline) std::this_thread::sleep_for(std::chrono::milliseconds(5));
  CHECK(e.remote_clients() == 1);

  e.shutdown();
  CHECK(e.tracker().state() == State::Idle);
  CHECK(e.port() == 0);
  CHECK(e.remote_clients() == 0);
}
