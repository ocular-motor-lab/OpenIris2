// Shared-memory sample channel (spec 14.2): live samples for stimulus programs on the same
// computer, without the network stack. Microseconds from the live thread to a reader.
//
// A named shared-memory object holds a header and a ring of fixed-size records. The writer (the
// tracker's live thread) fills record i % capacity, then publishes by storing write_count = i + 1
// (release). A reader takes write_count, copies the newest record, and checks write_count again: if
// the writer lapped it meanwhile (capacity records later), it retries. Readers never block or slow
// the writer.
//
// Names: "openiris2_samples" by default ("/openiris2_samples" on POSIX, a named file mapping on
// Windows). Python attaches with multiprocessing.shared_memory.SharedMemory(name); C programs use
// clients/c/openiris2_shm.h, which defines the same layout.
#pragma once

#include <cstdint>
#include <memory>
#include <string>

#include "openiris/sample.hpp"

namespace oi {

class Tracker;

#pragma pack(push, 1)
struct ShmEye {
  std::uint8_t tracked;  ///< 0 or 1
  std::uint8_t status;   ///< oi::Status
  std::uint8_t reserved[2];
  float x;         ///< pupil centroid, px (NaN if not measured)
  float y;
  float diameter;  ///< px
  float quality;   ///< 0..1
};

struct ShmRecord {
  std::uint64_t frame_number;
  std::int64_t source_position;
  double hw_timestamp;  ///< camera clock, s
  double host_time;     ///< host clock when the frames arrived, s (OpenIris's steady clock)
  double latency;       ///< arrival to published, s
  ShmEye eyes[2];
};

struct ShmHeader {
  char magic[8];             ///< "OISHM001"
  std::uint32_t version;     ///< 1
  std::uint32_t record_size; ///< sizeof(ShmRecord)
  std::uint32_t capacity;    ///< records in the ring
  std::uint32_t reserved;
  std::uint64_t write_count; ///< records written so far (atomic; the newest is write_count - 1)
  std::uint64_t writer_pid;
  double clock_origin;       ///< the writer's steady clock (s since its epoch) at host_time 0:
                             ///< host_time + clock_origin is comparable across processes
  std::uint8_t padding[16];  ///< header is 64 bytes
};
#pragma pack(pop)

static_assert(sizeof(ShmHeader) == 64, "shared-memory header layout");
static_assert(sizeof(ShmRecord) == 80, "shared-memory record layout");

/// Writes every published sample to shared memory while it exists.
class ShmWriter {
 public:
  ShmWriter(Tracker& tracker, const std::string& name = "openiris2_samples", std::uint32_t capacity = 4096);
  ~ShmWriter();
  ShmWriter(const ShmWriter&) = delete;
  ShmWriter& operator=(const ShmWriter&) = delete;
  [[nodiscard]] const std::string& name() const;

 private:
  class Impl;
  std::unique_ptr<Impl> impl_;
};

/// Reads samples from shared memory (used by tests; C and Python clients do the same).
class ShmReader {
 public:
  explicit ShmReader(const std::string& name = "openiris2_samples");
  ~ShmReader();
  ShmReader(const ShmReader&) = delete;
  ShmReader& operator=(const ShmReader&) = delete;
  /// Records written so far.
  [[nodiscard]] std::uint64_t count() const;
  /// Copies the newest record. False if nothing was written yet.
  bool latest(ShmRecord& out) const;
  /// Copies record number i (0-based, counting from the first ever written). False if it was
  /// already overwritten or not yet written.
  bool get(std::uint64_t i, ShmRecord& out) const;

 private:
  class Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace oi
