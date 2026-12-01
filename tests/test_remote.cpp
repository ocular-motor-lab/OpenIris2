// The remote API over real sockets on localhost.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <functional>
#include <optional>
#include <random>
#include <thread>

#include <asio.hpp>
#include <nlohmann/json.hpp>
#include <zstd.h>

#include "rig_support.hpp"
#include "openiris/clock.hpp"
#include "openiris/remote.hpp"
#include "openiris/sample_codec.hpp"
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

/// The next notification of a method (kept ones first), or nothing after `seconds`.
std::optional<Json> next_of(Client& c, const std::string& method, double seconds) {
  for (auto it = c.notifications.begin(); it != c.notifications.end(); ++it) {
    if ((*it)["method"] == method) {
      Json m = *it;
      c.notifications.erase(it);
      return m;
    }
  }
  const double end = now() + seconds;
  while (now() < end) {
    auto m = c.next(end - now());
    if (!m) return std::nullopt;
    if ((*m)["method"] == method) return m;
  }
  return std::nullopt;
}

std::vector<std::uint8_t> base64_decode(const std::string& text) {
  auto digit = [](char ch) -> int {
    if (ch >= 'A' && ch <= 'Z') return ch - 'A';
    if (ch >= 'a' && ch <= 'z') return ch - 'a' + 26;
    if (ch >= '0' && ch <= '9') return ch - '0' + 52;
    return ch == '+' ? 62 : ch == '/' ? 63 : -1;
  };
  std::vector<std::uint8_t> out;
  std::uint32_t bits = 0;
  int count = 0;
  for (char ch : text) {
    const int d = digit(ch);
    if (d < 0) continue;  // '=' padding
    bits = (bits << 6) | static_cast<std::uint32_t>(d);
    count += 6;
    if (count >= 8) {
      count -= 8;
      out.push_back(static_cast<std::uint8_t>((bits >> count) & 0xFF));
    }
  }
  return out;
}

/// An eye's pixels from an "images" notification: columns × rows, 8-bit gray.
std::vector<std::uint8_t> pixels_of(const Json& eye) {
  std::vector<std::uint8_t> data = base64_decode(eye["data"].get<std::string>());
  REQUIRE(data.size() == eye["bytes"].get<std::size_t>());
  const std::size_t n = eye["columns"].get<std::size_t>() * eye["rows"].get<std::size_t>();
  if (eye["format"] == "raw") return data;
  REQUIRE(eye["format"] == "delta-zstd");
  std::vector<std::uint8_t> pixels(n);
  const std::size_t got = ZSTD_decompress(pixels.data(), n, data.data(), data.size());
  REQUIRE_FALSE(ZSTD_isError(got));
  REQUIRE(got == n);
  // Each row: differences from the pixel on the left.
  const std::size_t columns = eye["columns"];
  for (std::size_t row = 0; row < n; row += columns) {
    for (std::size_t i = 1; i < columns; ++i) pixels[row + i] = static_cast<std::uint8_t>(pixels[row + i] + pixels[row + i - 1]);
  }
  return pixels;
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
  t.settings().set("source.cameras.synthetic.frame_rate", 500.0);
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
    REQUIRE(s["left_pupil_size_area"].is_number());
    REQUIRE(s.contains("left_eye_angles_h"));  // the eye model is in use: null without a model
    REQUIRE_FALSE(s.contains("left_glints_1_position_x"));  // not a default output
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
    REQUIRE(p.contains("left_glints_1_position_x"));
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

TEST_CASE("remote: subscribers get each eye's image, its region and the sample of the same frame") {
  Tracker t;
  t.settings().set("source.cameras.synthetic.frame_rate", 250.0);
  // The right eye's camera sends part of its 320 × 240 sensor: its image is there.
  t.settings().set("source.cameras.synthetic.camera1.roi.x", std::int64_t{40});
  t.settings().set("source.cameras.synthetic.camera1.roi.y", std::int64_t{20});
  t.settings().set("source.cameras.synthetic.camera1.roi.width", std::int64_t{240});
  t.settings().set("source.cameras.synthetic.camera1.roi.height", std::int64_t{200});
  RemoteServer server(t, any_port());
  Client c(server.port());

  // Wrong options are refused and change nothing.
  REQUIRE(c.call("remote.subscribe", {{"images", {{"rate", 100}}}})["error"]["code"] == -32000);  // at most 15 Hz
  REQUIRE(c.call("remote.subscribe", {{"images", {{"eyes", {"middle"}}}}}).contains("error"));
  REQUIRE(c.call("remote.subscribe", {{"images", {{"format", "png"}}}}).contains("error"));
  REQUIRE(c.call("remote.subscribe", {{"images", {{"step", 0}}}}).contains("error"));
  REQUIRE(c.call("remote.subscribe", {{"events", false}})["result"]["images"] == false);

  const Json sub = c.call("remote.subscribe", {{"images", {{"rate", 10}}}});
  REQUIRE(sub["result"]["images"]["rate"] == 10.0);
  REQUIRE(sub["result"]["images"]["eyes"] == Json::array({"left", "right"}));
  REQUIRE(sub["result"]["images"]["format"] == "delta-zstd");
  c.call("tracking.start");

  // Where the pupil's center is, on the eye's image: it's dark there (the threshold is 60).
  auto gray_at_pupil = [](const Json& eye, const std::vector<std::uint8_t>& pixels, const Json& sample) {
    const std::string name = eye["eye"].get<std::string>();
    REQUIRE(sample[name + "_pupil_center_status"] == "good");
    const int step = eye["step"];
    const double px = (sample[name + "_pupil_center_x"].get<double>() - eye["x"].get<double>()) / step;
    const double py = (sample[name + "_pupil_center_y"].get<double>() - eye["y"].get<double>()) / step;
    const int i = static_cast<int>(std::lround(px));
    const int j = static_cast<int>(std::lround(py));
    REQUIRE(i >= 0);
    REQUIRE(j >= 0);
    REQUIRE(i < eye["columns"].get<int>());
    REQUIRE(j < eye["rows"].get<int>());
    return static_cast<int>(pixels[static_cast<std::size_t>(j) * eye["columns"].get<std::size_t>() + static_cast<std::size_t>(i)]);
  };

  // A few images: both eyes, each with its camera's region, and the sample of that frame.
  for (int k = 0; k < 3; ++k) {
    const auto m = next_of(c, "images", 5.0 * time_scale());
    REQUIRE(m);
    const Json& p = (*m)["params"];
    REQUIRE(p["frame_number"] == p["sample"]["frame_number"]);
    REQUIRE(p["eyes"].size() == 2);
    for (const Json& eye : p["eyes"]) {
      const bool right = eye["eye"] == "right";
      INFO(eye.dump().substr(0, 300));
      REQUIRE(eye["camera"] == (right ? 1 : 0));
      REQUIRE(eye["frame_number"] == p["frame_number"]);
      REQUIRE(eye["x"] == (right ? 40 : 0));
      REQUIRE(eye["y"] == (right ? 20 : 0));
      REQUIRE(eye["width"] == (right ? 240 : 320));
      REQUIRE(eye["height"] == (right ? 200 : 240));
      REQUIRE(eye["columns"] == eye["width"]);
      REQUIRE(eye["rows"] == eye["height"]);
      REQUIRE(eye["resampled"] == false);
      REQUIRE(eye["corners"].is_null());
      const auto pixels = pixels_of(eye);
      REQUIRE(eye["bytes"].get<std::size_t>() < pixels.size());  // compressed
      CHECK(gray_at_pupil(eye, pixels, p["sample"]) < 60);
    }
  }

  // The right eye only, every other pixel, uncompressed.
  c.call("remote.subscribe", {{"images", {{"eyes", {"right"}}, {"step", 2}, {"format", "raw"}}}});
  c.notifications.clear();
  for (int k = 0; k < 2; ++k) {
    const auto m = next_of(c, "images", 5.0 * time_scale());
    REQUIRE(m);
    const Json& p = (*m)["params"];
    if (k == 0) continue;  // the first may have been on its way already
    REQUIRE(p["eyes"].size() == 1);
    const Json& eye = p["eyes"][0];
    REQUIRE(eye["eye"] == "right");
    REQUIRE(eye["step"] == 2);
    REQUIRE(eye["width"] == 240);
    REQUIRE(eye["columns"] == 120);
    REQUIRE(eye["rows"] == 100);
    REQUIRE(eye["format"] == "raw");
    const auto pixels = pixels_of(eye);
    REQUIRE(pixels.size() == 120 * 100);
    CHECK(gray_at_pupil(eye, pixels, p["sample"]) < 60);
  }

  // At most the rate asked for, not the camera's.
  c.call("remote.subscribe", {{"images", {{"rate", 5}}}});
  c.notifications.clear();
  const double t0 = now();
  int count = 0;
  while (now() - t0 < 1.0) {
    if (next_of(c, "images", 1.0)) ++count;
  }
  CHECK(count <= 7);
  CHECK(count >= 1);

  // Off: no more images.
  c.call("remote.subscribe", {{"images", false}});
  c.notifications.clear();
  while (c.next(0.3)) {
  }
  REQUIRE_FALSE(next_of(c, "images", 0.5));
  c.call("tracking.stop");
}

TEST_CASE("remote: the server shuts down cleanly with clients connected while tracking") {
  Tracker t;
  t.settings().set("source.cameras.synthetic.frame_rate", 1000.0);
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

namespace {

/// The data of the next calibration event of a kind ("target", "end") on a connection, or null after `seconds`.
Json next_calibration_event(Client& c, const std::string& kind, double seconds) {
  const double end = now() + seconds;
  while (now() < end) {
    auto m = next_of(c, "event", end - now());
    if (!m) break;
    const Json& e = (*m)["params"];
    if (e["source"] == "calibration" && e["data"].is_object() && e["data"].value("event", "") == kind) return e["data"];
  }
  return Json();
}

bool wait_until(const std::function<bool()>& done, double seconds) {
  const double end = now() + seconds * time_scale();
  while (now() < end) {
    if (done()) return true;
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  return done();
}

}  // namespace

TEST_CASE("remote: a calibration a program shows stops without fitting when that program's connection closes", "[slow]") {
  Tracker t;
  test::use_rig_of_source(t);
  t.commands().invoke("calibration.set", {{"steps", Json::array({"oi.gaze.regression"})}});
  t.commands().invoke("settings.set", {{"path", "calibration.gaze.regression.settle"}, {"value", 0.5}});
  t.commands().invoke("settings.set", {{"path", "calibration.gaze.regression.collect"}, {"value", 0.5}});
  t.commands().invoke("tracking.start");
  REQUIRE(wait_until([&] { return t.stats().live_processed > 100; }, 5.0));
  RemoteServer server(t, any_port());
  auto active = [&] { return t.calibration_status()["active"].get<bool>(); };

  Client watcher(server.port());  // another program, only listening
  watcher.call("remote.subscribe", {{"events", true}});

  SECTION("the program showing the targets goes away") {
    {
      Client program(server.port());
      program.call("remote.subscribe", {{"events", true}});
      const Json started = program.call("calibration.start", {{"component", "oi.gaze.regression"}, {"procedure", "grid"},
                                                              {"shown_by", "program"}})["result"];
      CHECK(started["shown_by"] == "program");
      const Json first = next_calibration_event(program, "target", 5.0);
      REQUIRE(first.is_object());
      CHECK(first["target"] == 0);
      CHECK(first["at"] == Json::array({0.0, 0.0}));
      Client other(server.port());  // another connection coming and going doesn't touch the run
      other.call("status");
    }
    REQUIRE(wait_until([&] { return !active(); }, 5.0));
    const Json result = t.calibration_status()["result"];
    CHECK(result["ok"] == false);
    CHECK(result["message"].get<std::string>().find("disconnected") != std::string::npos);
    CHECK(t.models().all().empty());  // nothing was fitted
    const Json end = next_calibration_event(watcher, "end", 5.0);
    REQUIRE(end.is_object());
    CHECK(end["ended"] == "disconnected");
    CHECK(end["ok"] == false);
  }

  SECTION("a run an interface or a script started without shown_by goes on without its starter, as before") {
    {
      Client starter(server.port());
      starter.call("calibration.start", {{"component", "oi.gaze.regression"}, {"procedure", "grid"}});
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(500));
    CHECK(active());
    CHECK(t.calibration_status()["shown_by"] == "interface");
    t.commands().invoke("calibration.stop");
  }

  SECTION("another connection's end doesn't stop the run, and calibration.stop from it does") {
    Client program(server.port());
    program.call("calibration.start", {{"component", "oi.gaze.regression"}, {"procedure", "grid"}, {"shown_by", "program"}});
    {
      Client other(server.port());
      other.call("status");
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    CHECK(active());
    Client operator_(server.port());
    operator_.call("calibration.stop");  // the operator stops it from the app
    CHECK_FALSE(active());
    const Json end = next_calibration_event(watcher, "end", 5.0);
    REQUIRE(end.is_object());
    CHECK(end["ended"] == "stopped");
  }
  t.commands().invoke("tracking.stop");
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

#ifdef OPENIRIS_TEST_PYTHON
TEST_CASE("remote: a Python program draws the targets of a calibration, follows it to the end and can stop it", "[slow]") {
  Tracker t;
  test::use_rig_of_source(t);
  t.commands().invoke("calibration.set", {{"steps", Json::array({"oi.gaze.regression"})}});
  t.commands().invoke("settings.set", {{"path", "calibration.gaze.regression.settle"}, {"value", 0.25}});
  t.commands().invoke("settings.set", {{"path", "calibration.gaze.regression.collect"}, {"value", 0.15}});
  t.commands().invoke("settings.set", {{"path", "calibration.first_settle"}, {"value", 0.3}});
  t.commands().invoke("tracking.start");
  REQUIRE(wait_until([&] { return t.stats().live_processed > 100; }, 5.0));
  RemoteServer server(t, any_port());
  const std::string cmd = std::string("\"") + OPENIRIS_TEST_PYTHON + "\" \"" + OPENIRIS_PYTHON_CLIENT_DIR +
                          "/test_calibration.py\" " + std::to_string(server.port());
#if defined(_WIN32)
  const int rc = std::system(("\"" + cmd + "\"").c_str());
#else
  const int rc = std::system(cmd.c_str());
#endif
  REQUIRE(rc == 0);
  t.commands().invoke("tracking.stop");
}
#endif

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

TEST_CASE("remote: an interface says so; its setting changes are the interface's, and subscribers hear them") {
  Tracker t;
  declare_remote_settings(t.settings());
  RemoteServer server(t, any_port());
  const std::string path = "pipeline.pupil.threshold.left";
  int ui_id = 0;
  {
    Client ui(server.port());
    Client watcher(server.port());
    const Json hello = ui.call("remote.hello", {{"client", "test"}, {"role", "interface"}})["result"];
    CHECK(hello["protocol"] == kProtocolVersion);
    CHECK(hello["api"] == kApiVersion);
    CHECK(hello["role"] == "interface");
    CHECK(hello["now"].is_number());
    CHECK(hello.contains("openiris"));
    ui_id = hello["client"].get<int>();
    CHECK(ui_id > 0);
    CHECK(watcher.call("remote.hello")["result"]["role"] == "program");
    REQUIRE(watcher.call("remote.subscribe", {{"settings", true}})["result"]["settings"] == true);

    // The interface's change: logged as the interface's (not while recording), heard by the watcher.
    ui.call("settings.set", {{"path", path}, {"value", 66.0}});
    auto n = next_of(watcher, "settings", 3.0 * time_scale());
    REQUIRE(n);
    CHECK((*n)["params"]["origin"] == "interface");
    CHECK((*n)["params"]["client"] == ui_id);
    CHECK((*n)["params"]["values"][path] == 66.0);
    CHECK((*n)["params"]["version"].get<std::uint64_t>() == t.settings().snapshot()->version());
    CHECK((*n)["params"]["schema"].get<std::uint64_t>() == t.settings().snapshot()->schema());

    // A program's change is a remote one.
    watcher.call("settings.set", {{"path", path}, {"value", 67.0}});
    n = next_of(watcher, "settings", 3.0 * time_scale());
    REQUIRE(n);
    CHECK((*n)["params"]["origin"] == "remote");

    // Changes close together go out as one.
    t.settings().set(path, 68.0);
    t.settings().set("pipeline.pupil.threshold.right", 69.0);
    n = next_of(watcher, "settings", 3.0 * time_scale());
    REQUIRE(n);
    CHECK((*n)["params"]["values"].size() == 2);
    CHECK((*n)["params"]["origin"] == "code");

    // An interface that goes away mid-drag: its edit is ended for it.
    ui.call("settings.begin_edit", {{"path", path}});
    CHECK(t.settings().editing() == std::vector<std::string>{path});
  }
  const double end = now() + 3.0 * time_scale();
  while (!t.settings().editing().empty() && now() < end) std::this_thread::sleep_for(std::chrono::milliseconds(5));
  CHECK(t.settings().editing().empty());
}

TEST_CASE("remote: change notices and the status, pushed") {
  Tracker t;
  t.settings().set("source.cameras.synthetic.frame_rate", 200.0);
  RemoteServer server(t, any_port());
  Client c(server.port());
  const Json sub = c.call("remote.subscribe", {{"changes", true}, {"status", 10}})["result"];
  CHECK(sub["changes"] == true);
  CHECK(sub["status"] == 10.0);
  REQUIRE(next_of(c, "status", 2.0 * time_scale()));  // one at once

  c.call("pipeline.remove", {{"step", "oi.glints.blob"}});
  auto n = next_of(c, "changed", 2.0 * time_scale());
  REQUIRE(n);
  const Json topics = (*n)["params"]["topics"];
  CHECK(std::find(topics.begin(), topics.end(), "steps") != topics.end());
  CHECK(std::find(topics.begin(), topics.end(), "profile") != topics.end());

  // A state change sends the status at once, whatever the rate.
  c.call("remote.subscribe", {{"status", 0.2}});
  c.notifications.clear();
  c.call("tracking.start");
  bool tracking = false;
  for (int i = 0; i < 20 && !tracking; ++i) {
    auto s = next_of(c, "status", 1.0 * time_scale());
    tracking = s && (*s)["params"]["state"] == "tracking";
  }
  CHECK(tracking);
  c.call("tracking.stop");
  CHECK(c.call("remote.subscribe", {{"status", 100}}).contains("error"));
}

TEST_CASE("remote: whole frames and the sample in full come with the images") {
  Tracker t;
  t.settings().set("source.cameras.synthetic.frame_rate", 200.0);
  RemoteServer server(t, any_port());
  Client c(server.port());
  CHECK(c.call("remote.subscribe", {{"images", {{"cameras", {"x"}}}}}).contains("error"));
  CHECK(c.call("remote.subscribe", {{"images", {{"sample", "everything"}}}}).contains("error"));
  const Json sub = c.call("remote.subscribe", {{"images", {{"rate", 15}, {"eyes", {"left"}}, {"cameras", {{{"camera", 0}, {"step", 4}}, 1}},
                                                           {"sample", "full"}, {"format", "raw"}}}})["result"]["images"];
  CHECK(sub["sample"] == "full");
  CHECK(sub["cameras"] == Json::array({{{"camera", 0}, {"step", 4}}, {{"camera", 1}, {"step", 1}}}));
  c.call("tracking.start");
  const auto n = next_of(c, "images", 5.0 * time_scale());
  REQUIRE(n);
  const Json& p = (*n)["params"];
  REQUIRE(p["frames"].size() == 2);
  const Json& f0 = p["frames"][0];
  CHECK(f0["camera"] == 0);
  CHECK(f0["step"] == 4);
  CHECK(f0["columns"].get<int>() == (f0["width"].get<int>() + 3) / 4);
  CHECK(f0["frame_number"] == p["frame_number"]);
  CHECK(oi::base64_decode(f0["data"].get<std::string>()).size() == f0["columns"].get<std::size_t>() * f0["rows"].get<std::size_t>());
  CHECK(p["frames"][1]["camera"] == 1);

  // The sample, rebuilt on this side from samples.layout.
  const Json desc = c.call("samples.layout")["result"]["layout"];
  REQUIRE(p["sample"]["layout"] == desc["generation"]);
  const auto block = sample_from_json(p["sample"], desc, layout_from_description(desc));
  CHECK(block->info.frame_number == p["frame_number"].get<std::uint64_t>());
  CHECK(block->read<out::PupilCenter>(Eye::Left));
  c.call("tracking.stop");
}
