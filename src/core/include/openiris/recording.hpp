// Recordings (spec 15).
//
// A session is a folder:
//   <name>_samples.tsv     one row per tracked frame: core columns (NaN when not measured)
//   <name>_samples.json    sidecar: columns, units, conventions, settings, source, summary
//   <name>_events.tsv      messages, commands, settings edits
//   <name>_frames.tsv      timing of every recorded frame, per camera
//   <name>_shapes.bin      pupil radial shapes, when enabled
//   <name>_cam<i>.oivid    raw frames, one file per camera
//
// Raw video in v1 is an OpenIris frame file (.oivid): each frame compressed on its own with zstd
// (lossless and fast enough to keep up with recording), preceded by a small header with its
// frame number and timestamps. A crash loses at most the frame being written. Conversion to
// FFV1/MKV (spec 15.4) comes later.
#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include <nlohmann/json.hpp>

#include "openiris/frameset.hpp"
#include "openiris/queue.hpp"
#include "openiris/sample.hpp"
#include "openiris/source.hpp"

namespace oi {

// ---- Raw frame files (.oivid) ----

struct OividHeader {
  int camera = 0;
  int max_width = 0;
  int max_height = 0;
  FrameRole role = FrameRole::Eye;
};

/// One frame record, as stored.
struct OividRecord {
  FrameInfo info;
  int width = 0;
  int height = 0;
  std::uint64_t offset = 0;      ///< Of the compressed pixels in the file.
  std::uint32_t compressed = 0;  ///< Bytes.
};

class OividWriter {
 public:
  OividWriter(const std::filesystem::path& file, const OividHeader& header, int compression_level = 1);
  ~OividWriter();
  void write(const Frame& frame);
  void close();
  // Read from other threads (statistics) while the recording thread writes.
  [[nodiscard]] std::uint64_t frames() const { return frames_.load(std::memory_order_relaxed); }
  [[nodiscard]] std::uint64_t raw_bytes() const { return raw_bytes_.load(std::memory_order_relaxed); }
  [[nodiscard]] std::uint64_t stored_bytes() const { return stored_bytes_.load(std::memory_order_relaxed); }

 private:
  std::ofstream out_;
  int level_;
  void* cctx_ = nullptr;
  std::vector<std::uint8_t> buffer_;
  std::atomic<std::uint64_t> frames_{0};
  std::atomic<std::uint64_t> raw_bytes_{0};
  std::atomic<std::uint64_t> stored_bytes_{0};
};

class OividReader {
 public:
  /// Opens a file and indexes its frames (a truncated last frame is ignored).
  explicit OividReader(const std::filesystem::path& file);
  ~OividReader();
  [[nodiscard]] const OividHeader& header() const { return header_; }
  [[nodiscard]] std::size_t size() const { return records_.size(); }
  [[nodiscard]] const OividRecord& record(std::size_t i) const { return records_.at(i); }
  /// Decompresses frame i into `frame` (pixels and info).
  void read(std::size_t i, Frame& frame);

 private:
  std::ifstream in_;
  OividHeader header_;
  std::vector<OividRecord> records_;
  void* dctx_ = nullptr;
  std::vector<std::uint8_t> buffer_;
};

// ---- Columns of the samples file ----

struct Column {
  std::string name;
  std::string units;
  std::string description;
  /// The output it records (PLUGINS-SPEC 3.8), e.g. "oi/pupil/center"; empty for timing columns,
  /// which every recording has.
  std::string output;
};

/// Every column the samples file can have (spec 15.3), NaN when not measured.
const std::vector<Column>& sample_columns();
/// One tab-separated row (no newline), in the order of sample_columns().
void format_sample_row(const Sample& s, std::string& out);
/// Whether an output is on a record list: IDs, or prefixes ending in "*" ("oi/pupil/*", "*").
[[nodiscard]] bool record_list_has(const std::vector<std::string>& list, const std::string& output);

// ---- The recorder ----

struct RecorderStats {
  std::uint64_t framesets_queued = 0;
  std::uint64_t framesets_written = 0;
  std::uint64_t framesets_dropped = 0;  ///< Recording queue full: must stay 0 (spec 6).
  std::uint64_t samples_written = 0;
  std::uint64_t events_written = 0;
  std::uint64_t raw_bytes = 0;
  std::uint64_t stored_bytes = 0;
  std::size_t queue_depth = 0;
  std::size_t queue_peak = 0;
  std::size_t queue_capacity = 0;
};

struct RecorderConfig {
  std::filesystem::path folder;  ///< The session folder (created).
  std::string name;              ///< File name prefix.
  bool raw_video = true;
  bool shapes = true;
  /// The outputs recorded (the profile's record list, PLUGINS-SPEC 3.8): only their columns are
  /// written. Timing columns always are.
  std::vector<std::string> outputs = {"*"};
  /// The outputs the profile's plugins produce: columns of others aren't written (they'd be all
  /// NaN). Empty: not known, every listed column is written.
  std::vector<std::string> produced;
  int compression_level = 1;     ///< zstd level.
  std::size_t queue_frames = 4000;
  std::optional<std::array<EyeRegion, kEyeCount>> eyes;  ///< The eye mapping used, if not the source's.
};

class Recorder {
 public:
  /// Creates the folder and files and writes the first sidecar (so even a crash leaves one).
  Recorder(RecorderConfig config, const FrameSource& source, const nlohmann::json& settings,
           const nlohmann::json& extra);
  ~Recorder();

  /// Queues a FrameSet's frames. Never blocks the caller; a full queue counts a drop.
  void push(const FrameSet& set);
  void push(const Sample& sample);
  void push(const Event& event);

  /// Writes everything queued, closes the files, and rewrites the sidecar with a summary.
  void close();

  [[nodiscard]] RecorderStats stats() const;
  [[nodiscard]] const std::filesystem::path& folder() const { return config_.folder; }

 private:
  void video_loop();
  void data_loop();
  void write_sidecar(bool final);

  RecorderConfig config_;
  nlohmann::json sidecar_;
  std::vector<std::unique_ptr<OividWriter>> writers_;
  std::vector<std::size_t> columns_;  // the columns written: sample_columns() indices
  BoundedQueue<FrameSet> frames_;
  struct DataItem {
    bool is_event = false;
    Sample sample;
    Event event;
  };
  BoundedQueue<DataItem> data_;
  std::ofstream samples_;
  std::ofstream events_;
  std::ofstream frames_tsv_;
  std::ofstream shapes_;
  std::thread video_thread_;
  std::thread data_thread_;
  std::atomic<std::uint64_t> queued_{0};
  std::atomic<std::uint64_t> written_{0};
  std::atomic<std::uint64_t> dropped_{0};
  std::atomic<std::uint64_t> samples_written_{0};
  std::atomic<std::uint64_t> events_written_{0};
  std::atomic<std::uint64_t> data_dropped_{0};
  bool closed_ = false;
};

/// A recorded session as a seekable frame source (spec 16).
FrameSourcePtr make_recording_source(const std::filesystem::path& session_folder, bool loop = true);

/// Finds the session name (file prefix) in a session folder.
std::string session_name(const std::filesystem::path& session_folder);

}  // namespace oi
