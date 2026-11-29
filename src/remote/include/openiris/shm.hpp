// Shared-memory sample channel (spec 14.2, PLUGINS-SPEC 3.8): live samples for stimulus programs
// on the same computer, without the network stack. Microseconds from the live thread to a reader.
//
// Version 2 is self-describing (decided 2026-11-09). A named shared-memory object holds:
//
//   header       64 bytes (ShmHeader)
//   field names  max_fields × 64 bytes, NUL-terminated; the first field_count are in use, named
//                like the samples file's columns ("frame_number", "left_pupil_center_x"…)
//   records      capacity × max_fields float64; record i in slot i % capacity, its first
//                field_count values in use: a status as its code (oi::Status, 100 held, 101 not
//                tracked), a label as its index, NaN when missing
//
// The writer (the tracker's live thread) fills record i, then publishes it by storing
// write_count = i + 1 (release). A reader takes write_count, copies the record, and checks
// write_count again: if the writer lapped it meanwhile (capacity records later), it retries.
// Readers never block or slow the writer.
//
// The fields depend on the plugins in use, so they can change when tracking starts again: the
// writer then makes `generation` odd, rewrites the fields, sets generation_start to write_count,
// and makes `generation` even again. A reader looks fields up by name, and again when generation
// changes; records before generation_start have other fields.
//
// Names: "openiris2_samples" by default ("/openiris2_samples" on POSIX, a named file mapping on
// Windows). Python attaches with clients/python/openiris2.py (SharedMemorySamples), C programs
// with clients/c/openiris2_shm.h, which defines the same layout.
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "openiris/recording.hpp"

namespace oi {

class Tracker;

#pragma pack(push, 1)
struct ShmHeader {
  char magic[8];                   ///< "OISHM002"
  std::uint32_t version;           ///< 2
  std::uint32_t field_count;       ///< Fields in use.
  std::uint32_t capacity;          ///< Records in the ring.
  std::uint32_t max_fields;        ///< Room per record, and in the name table.
  std::uint64_t write_count;       ///< Records written so far (atomic); the newest is write_count - 1.
  std::uint64_t writer_pid;
  double clock_origin;             ///< The writer's steady clock (s since its epoch) at host_time 0:
                                   ///< host_time + clock_origin is comparable across processes.
  std::uint64_t generation;        ///< Changes when the fields change; odd while they're rewritten (atomic).
  std::uint64_t generation_start;  ///< write_count when the current fields began.
};
#pragma pack(pop)

static_assert(sizeof(ShmHeader) == 64, "shared-memory header layout");
inline constexpr std::size_t kShmNameSize = 64;
/// The room a record has, in fields. Wide enough for the glints of a rig with the most lights an eye can have (kMaxLights items of three columns each, in each eye)
/// beside the other outputs; a stream with more columns is cut here (`field_count` says how many are in use).
inline constexpr std::uint32_t kShmMaxFields = 512;

/// Writes every published sample to shared memory while it exists: the outputs asked for (default:
/// the default stream outputs), as numbers.
class ShmWriter {
 public:
  ShmWriter(Tracker& tracker, const std::string& name = "openiris2_samples", std::uint32_t capacity = 4096,
            std::vector<std::string> outputs = default_stream_outputs());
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
  /// The fields of the records now, by name.
  [[nodiscard]] std::vector<std::string> fields() const;
  /// A field's place in a record, or -1.
  [[nodiscard]] int field(const std::string& name) const;
  /// Copies the newest record's values. False if nothing was written yet (with these fields).
  bool latest(std::vector<double>& values) const;
  /// Copies record number i (0-based, counting from the first ever written). False if it was
  /// already overwritten, not yet written, or written with other fields.
  bool get(std::uint64_t i, std::vector<double>& values) const;

 private:
  class Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace oi
