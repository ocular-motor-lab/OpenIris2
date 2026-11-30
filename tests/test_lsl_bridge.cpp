// The LSL bridge, in its own test program: it links liblsl, which can't share a program with the
// engine's networking. A fake writer fills shared memory with known samples (C header layout).
#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <thread>

#include <lsl_cpp.h>

#include "../clients/c/openiris2_shm.h"
#include "../src/tools/lsl_bridge.hpp"

#if !defined(_WIN32)
#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>
#endif

namespace {

double steady_now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

// Creates the shared memory and writes records like OpenIris 2's ShmWriter (version 2), with four
// fields.
constexpr std::uint32_t kFields = 4;
const char* const kFieldNames[kFields] = {"frame_number", "left_pupil_center_x", "time", "right_pupil_center_y"};

class FakeWriter {
 public:
  FakeWriter(const std::string& name, std::uint32_t capacity) : name_(name), capacity_(capacity) {
    size_ = sizeof(oi2_header) + kFields * OI2_NAME_SIZE + std::size_t{capacity} * kFields * sizeof(double);
#if defined(_WIN32)
    handle_ = CreateFileMappingA(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, static_cast<DWORD>(size_), name.c_str());
    base_ = MapViewOfFile(handle_, FILE_MAP_ALL_ACCESS, 0, 0, size_);
#else
    const std::string path = "/" + name;
    const int fd = shm_open(path.c_str(), O_CREAT | O_RDWR, 0644);
    if (fd < 0 || ftruncate(fd, static_cast<off_t>(size_)) != 0) throw std::runtime_error("shm");
    base_ = mmap(nullptr, size_, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    close(fd);
#endif
    auto* h = static_cast<oi2_header*>(base_);
    std::memset(base_, 0, size_);
    std::memcpy(h->magic, "OISHM002", 8);
    h->version = 2;
    h->capacity = capacity;
    h->max_fields = kFields;
    h->field_count = kFields;
    h->generation = 2;
    char* names = static_cast<char*>(base_) + sizeof(oi2_header);
    for (std::uint32_t f = 0; f < kFields; ++f) std::strncpy(names + f * OI2_NAME_SIZE, kFieldNames[f], OI2_NAME_SIZE - 1);
    origin_ = steady_now();  // the engine's clock 0 of this fake writer
    h->clock_origin = origin_;
  }
  ~FakeWriter() {
#if defined(_WIN32)
    UnmapViewOfFile(base_);
    CloseHandle(handle_);
#else
    munmap(base_, size_);
    shm_unlink(("/" + name_).c_str());
#endif
  }
  void write(std::uint64_t i) {
    auto* recs = reinterpret_cast<double*>(static_cast<char*>(base_) + sizeof(oi2_header) + kFields * OI2_NAME_SIZE);
    double* r = recs + (i % capacity_) * kFields;
    r[0] = static_cast<double>(i);
    r[1] = static_cast<double>(100 + i % 50);
    r[2] = steady_now() - origin_;
    r[3] = 201;
    // write_count sits at offset 24 of the page-aligned mapping: 8-byte aligned.
    std::atomic_ref<std::uint64_t>(*reinterpret_cast<std::uint64_t*>(static_cast<char*>(base_) + 24))
        .store(i + 1, std::memory_order_release);
  }

 private:
  std::string name_;
  std::uint32_t capacity_;
  std::size_t size_;
  void* base_ = nullptr;
  double origin_ = 0;
#if defined(_WIN32)
  HANDLE handle_ = nullptr;
#endif
};

}  // namespace

TEST_CASE("lsl bridge: shared-memory samples arrive in LSL with their values and LSL timestamps") {
  const std::string shm = "oi2lsltest" + std::to_string(static_cast<long long>(steady_now() * 1000) % 1000000);
  const std::string stream = "OpenIris2Test" + shm;
  FakeWriter writer(shm, 256);
  std::atomic<bool> stop{false};
  std::thread producer([&] {
    for (std::uint64_t i = 0; !stop; ++i) {
      writer.write(i);
      std::this_thread::sleep_for(std::chrono::milliseconds(2));  // 500 Hz
    }
  });
  LslBridgeOptions o;
  o.shm_name = shm;
  o.stream_name = stream;
  o.events_port = 0;
  LslBridgeStats stats;
  std::thread bridge([&] { stats = run_lsl_bridge(o, stop); });

  const auto found = lsl::resolve_stream("name", stream, 1, 5.0);
  if (found.empty()) {
    stop = true;
    bridge.join();
    producer.join();
    SKIP("LSL stream discovery isn't available on this machine (multicast blocked?)");
  }
  lsl::stream_inlet inlet(found[0]);
  REQUIRE(inlet.info().channel_count() == 4);  // a channel per field, named like it
  REQUIRE(inlet.info().desc().child("channels").child("channel").child_value("label") == std::string("frame_number"));
  std::vector<double> s(4);
  double last_ts = 0;
  double last_frame = -1;
  int got = 0;
  while (got < 200) {
    const double ts = inlet.pull_sample(s, 2.0);
    REQUIRE(ts != 0.0);
    REQUIRE(ts > last_ts);
    REQUIRE(s[0] > last_frame);
    REQUIRE(s[1] == 100 + std::fmod(s[0], 50.0));  // left x, as written
    REQUIRE(s[3] == 201);                           // right y
    // With no engine to ask for its clock at set time 0 (events_port 0) the bridge stamps a sample when it reads it: just before "now".
    const double age = lsl::local_clock() - ts;
    REQUIRE(age >= -0.001);
    REQUIRE(age < 1.0);
    last_ts = ts;
    last_frame = s[0];
    ++got;
  }
  stop = true;
  bridge.join();
  producer.join();
  REQUIRE(stats.missed == 0);
}
