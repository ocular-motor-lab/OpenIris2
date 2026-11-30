#include "lsl_bridge.hpp"

#include <algorithm>
#include <atomic>
#include <limits>
#include <memory>
#include <vector>
#include <chrono>
#include <cmath>
#include <stdexcept>
#include <string>
#include <thread>

#include <lsl_cpp.h>
#include <nlohmann/json.hpp>

#include "../../clients/c/openiris2_shm.h"

#if defined(_WIN32)
#include <winsock2.h>
#include <ws2tcpip.h>
#pragma comment(lib, "ws2_32.lib")
using socket_t = SOCKET;
#define OI_CLOSE closesocket
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
using socket_t = int;
#define OI_CLOSE close
#endif

namespace {

double steady_now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

// The engine's clock against the set time (SPEC 9.5): a line, host = time + offset + rate * time, the one conversion between the data's
// time and this clock, asked for with `status` and given with each event. NaN offset: not known yet.
std::atomic<double> g_clock_offset{std::numeric_limits<double>::quiet_NaN()};
std::atomic<double> g_clock_rate{0.0};

void take_clock(const nlohmann::json& clock) {
  if (clock.is_object() && clock.value("offset", nlohmann::json()).is_number() && clock.value("rate", nlohmann::json()).is_number()) {
    g_clock_rate = clock["rate"].get<double>();
    g_clock_offset = clock["offset"].get<double>();
  }
}

// The engine's clock at a set time, or NaN while the line isn't known.
double host_of(double time) {
  const double offset = g_clock_offset.load();
  return std::isfinite(offset) ? time + offset + g_clock_rate.load() * time : std::numeric_limits<double>::quiet_NaN();
}

// Events: a minimal JSON-RPC client (plain sockets), subscribing to events.
void events_loop(const LslBridgeOptions& o, double clock_origin, lsl::stream_outlet& outlet,
                 const std::atomic<bool>& stop, std::uint64_t& count) {
#if defined(_WIN32)
  WSADATA wsa;
  WSAStartup(MAKEWORD(2, 2), &wsa);
#endif
  while (!stop) {
    socket_t s = socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(o.events_port);
    inet_pton(AF_INET, o.events_host.c_str(), &addr.sin_addr);
    if (connect(s, reinterpret_cast<sockaddr*>(&addr), sizeof addr) != 0) {
      OI_CLOSE(s);
      std::this_thread::sleep_for(std::chrono::milliseconds(500));
      continue;
    }
    const std::string sub = R"({"jsonrpc":"2.0","id":1,"method":"remote.subscribe","params":{"events":true}})" "\n";
    send(s, sub.data(), static_cast<int>(sub.size()), 0);
    std::string buffer;
    char chunk[4096];
    double asked = 0;  // when `status` was last asked for (steady clock)
    while (!stop) {
      if (const double t = steady_now(); t - asked >= 1.0) {
        asked = t;
        const std::string status = R"({"jsonrpc":"2.0","id":2,"method":"status"})" "\n";
        send(s, status.data(), static_cast<int>(status.size()), 0);
      }
      fd_set fds;
      FD_ZERO(&fds);
      FD_SET(s, &fds);
      timeval tv{0, 100000};
      if (select(static_cast<int>(s) + 1, &fds, nullptr, nullptr, &tv) <= 0) continue;
      const int n = static_cast<int>(recv(s, chunk, sizeof chunk, 0));
      if (n <= 0) break;  // disconnected: reconnect
      buffer.append(chunk, static_cast<std::size_t>(n));
      std::size_t pos;
      while ((pos = buffer.find('\n')) != std::string::npos) {
        const auto j = nlohmann::json::parse(buffer.substr(0, pos), nullptr, false);
        buffer.erase(0, pos + 1);
        if (j.is_object() && j.value("id", 0) == 2 && j.contains("result")) {  // the answer to `status`
          take_clock(j["result"].value("clock", nlohmann::json()));
          continue;
        }
        if (!j.is_object() || j.value("method", "") != "event") continue;
        const auto& p = j["params"];
        take_clock(p.value("clock", nlohmann::json()));
        // A component's event: its type and fields; stamped with when it happened (a saccade's onset): its `time` in the set time,
        // converted to the engine's clock by the fit of it against the set time. Before that is known: when it was received.
        std::string m = p.value("source", "") + ": " + p.value("message", "");
        if (p.contains("data") && !p["data"].is_null()) m += " " + p["data"].dump();
        const double converted = p.contains("time") && p["time"].is_number() ? host_of(p["time"].get<double>()) : std::numeric_limits<double>::quiet_NaN();
        const double when = std::isfinite(converted) ? converted : steady_now() - clock_origin;
        outlet.push_sample(&m, when + clock_origin);
        ++count;
      }
    }
    OI_CLOSE(s);
  }
}

}  // namespace

LslBridgeStats run_lsl_bridge(const LslBridgeOptions& o, const std::atomic<bool>& stop) {
  oi2_shm shm;
  if (oi2_shm_open(&shm, o.shm_name.c_str()) != 0) {
    throw std::runtime_error("can't open shared memory \"" + o.shm_name + "\" (version 2): is OpenIris 2 running?");
  }
  const double clock_origin = shm.header->clock_origin;
  // LSL's clock is the steady clock too: host_time + clock_origin is already on it.
  const double lsl_offset = lsl::local_clock() - steady_now();

  LslBridgeStats stats;
  std::thread events_thread;
  std::unique_ptr<lsl::stream_outlet> markers;
  if (o.events_port != 0) {
    lsl::stream_info mi(o.stream_name + "-Events", "Markers", 1, lsl::IRREGULAR_RATE, lsl::cf_string,
                        "openiris2-" + o.stream_name + "-events");
    markers = std::make_unique<lsl::stream_outlet>(mi);
    events_thread = std::thread([&] { events_loop(o, clock_origin + lsl_offset, *markers, stop, stats.events); });
  }

  // The samples: one channel per field of the shared memory, named like the samples file's
  // columns (PLUGINS-SPEC 3.8). The fields change when tracking starts with other steps: the
  // stream is then made again with the new channels.
  std::unique_ptr<lsl::stream_outlet> gaze;
  std::uint64_t generation = 1;  // odd: no stream yet
  std::size_t time_field = 0;  // the field `time`: the sample's set time
  std::vector<double> values(OI2_MAX_FIELDS);
  std::vector<double> sample;
  std::uint64_t next = oi2_shm_count(&shm);  // start with what comes next
  auto make_stream = [&]() -> bool {
    const std::uint64_t g = oi2_shm_generation(&shm);
    if (g & 1) return false;  // being rewritten
    const std::uint32_t n = oi2_shm_field_count(&shm);
    if (n == 0) return false;  // nothing written yet
    std::vector<std::string> names;
    char name[OI2_NAME_SIZE];
    for (std::uint32_t f = 0; f < n && oi2_shm_field_name(&shm, f, name); ++f) names.emplace_back(name);
    if (names.size() != n || oi2_shm_generation(&shm) != g) return false;
    lsl::stream_info info(o.stream_name, "Gaze", static_cast<std::int32_t>(n),
                          o.nominal_rate > 0 ? o.nominal_rate : lsl::IRREGULAR_RATE, lsl::cf_double64,
                          "openiris2-" + o.stream_name);
    auto channels = info.desc().append_child("channels");
    time_field = n;
    for (std::uint32_t f = 0; f < n; ++f) {
      channels.append_child("channel").append_child_value("label", names[f]);
      if (names[f] == "time") time_field = f;
    }
    info.desc().append_child("acquisition").append_child_value("manufacturer", "OpenIris 2");
    gaze.reset();
    gaze = std::make_unique<lsl::stream_outlet>(info);
    sample.assign(n, 0.0);
    generation = g;
    return true;
  };

  const double end = o.seconds > 0 ? steady_now() + o.seconds : 1e300;
  while (!stop && steady_now() < end) {
    if (oi2_shm_generation(&shm) != generation && !make_stream()) {
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
      continue;
    }
    const std::uint64_t n = oi2_shm_count(&shm);
    if (n == next) {
      std::this_thread::sleep_for(std::chrono::microseconds(500));
      continue;
    }
    if (n - next >= shm.header->capacity) {  // fell behind a whole ring: skip ahead
      stats.missed += n - next - (shm.header->capacity - 1);
      next = n - (shm.header->capacity - 1);
    }
    for (; next < n; ++next) {
      if (!oi2_shm_get(&shm, next, values.data())) {
        // Overwritten, or written with other fields (then the stream is made again first).
        if (oi2_shm_generation(&shm) != generation) break;
        ++stats.missed;
        continue;
      }
      std::copy_n(values.begin(), sample.size(), sample.begin());
      // The sample's `time` (set time) on the engine's clock by the clock at set time 0; before that is known: when it was read.
      const double converted = time_field < sample.size() ? host_of(sample[time_field]) : std::numeric_limits<double>::quiet_NaN();
      const double t = std::isfinite(converted) ? converted : steady_now() - clock_origin;
      gaze->push_sample(sample, t + clock_origin + lsl_offset);
      ++stats.samples;
    }
  }
  if (events_thread.joinable()) {
    // The events loop watches `stop`; with a time limit, wait for it to see the end too.
    while (!stop && o.seconds > 0 && steady_now() < end) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    const_cast<std::atomic<bool>&>(stop) = true;
    events_thread.join();
  }
  oi2_shm_close(&shm);
  return stats;
}
