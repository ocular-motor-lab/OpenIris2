// The LSL bridge (spec 14.2): publishes OpenIris 2's samples and events as Lab Streaming Layer
// streams, from a separate process. It reads samples from the shared-memory channel and events
// from the JSON-RPC server, so it links neither the engine nor its networking (liblsl bundles its
// own, older Asio, and the two collided in one program).
#pragma once

#include <atomic>
#include <cstdint>
#include <string>

struct LslBridgeOptions {
  std::string shm_name = "openiris2_samples";
  std::string stream_name = "OpenIris2";
  double nominal_rate = 0;            ///< Hz; 0 = irregular
  std::string events_host = "127.0.0.1";
  std::uint16_t events_port = 9010;   ///< 0: no events stream
  double seconds = 0;                 ///< 0: until stop
};

struct LslBridgeStats {
  std::uint64_t samples = 0;
  std::uint64_t missed = 0;  ///< records overwritten before the bridge read them
  std::uint64_t events = 0;
};

/// Runs until `stop` becomes true (or for options.seconds). Throws if shared memory can't be opened.
LslBridgeStats run_lsl_bridge(const LslBridgeOptions& options, const std::atomic<bool>& stop);
