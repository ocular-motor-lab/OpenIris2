// Recordings (spec 15).
//
// A session is a folder:
//   <name>_samples.tsv     one row per tracked frame: timing, then the recorded outputs' columns,
//                          named from their IDs (PLUGINS-SPEC 3.10)
//   <name>_samples.json    sidecar: columns, units, conventions, settings, source, summary; its
//                          `openiris2_recording` is the version of all the text files (below)
//   <name>_events.tsv      what the pipeline found (saccades, blinks…), the types the record list has
//   <name>_log.jsonl       the program's log while recording: messages, marks, commands, settings
//                          edits, calibration, one JSON object a line (log.hpp)
//   <name>_frames.tsv      timing of every recorded frame, per camera
//   <name>_cam<i>.avi      raw frames, one file per camera (or .oivid, .mkv, .mp4: recording.video_format)
//
// Raw video is by default an uncompressed AVI (.avi): lossless, written as fast as the disk takes
// it, and opened by every video player. For cameras faster than the disk, an OpenIris frame file
// (.oivid) compresses each frame on its own with zstd (lossless), preceded by a small header with
// its frame number and timestamps; it is not promised to stay as it is. A recording can also go
// straight to a standard video (FFV1 .mkv, H.264 .mp4) through ffmpeg, and openiris2-convert
// converts between them afterwards (camera_video.hpp, spec 15.4).
#pragma once

#include <array>
#include <atomic>
#include <functional>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include <nlohmann/json.hpp>

#include "openiris/camera_video.hpp"
#include "openiris/frameset.hpp"
#include "openiris/log.hpp"
#include "openiris/output_store.hpp"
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

class OividWriter : public FrameWriter {
 public:
  OividWriter(const std::filesystem::path& file, const OividHeader& header, int compression_level = 1);
  ~OividWriter() override;
  void write(const Frame& frame) override;
  void close() override;

  /// A frame's record as stored: its header and compressed pixels.
  struct Encoded {
    std::vector<std::uint8_t> bytes;
    std::uint64_t raw = 0;  ///< Pixels before compression.
  };
  /// Compresses a frame into its record, on any thread, with that thread's own context (made on
  /// first use, freed with free_context). Throws if compression fails. write() is encode + append;
  /// the recorder encodes on several threads and appends in order.
  static void encode(const Frame& frame, int level, void*& context, Encoded& out);
  static void free_context(void* context);
  /// Appends a record encode() made. Throws if it can't be written (the disk full).
  void append(const Encoded& record);
  [[nodiscard]] int level() const { return level_; }
  // Read from other threads (statistics) while the recording thread writes.
  [[nodiscard]] std::uint64_t frames() const override { return frames_.load(std::memory_order_relaxed); }
  [[nodiscard]] std::uint64_t raw_bytes() const override { return raw_bytes_.load(std::memory_order_relaxed); }
  [[nodiscard]] std::uint64_t stored_bytes() const override { return stored_bytes_.load(std::memory_order_relaxed); }

 private:
  std::ofstream out_;
  int level_;
  void* cctx_ = nullptr;
  Encoded scratch_;  // write()'s record
  std::atomic<std::uint64_t> frames_{0};
  std::atomic<std::uint64_t> raw_bytes_{0};
  std::atomic<std::uint64_t> stored_bytes_{0};
};

/// Reads a camera's recorded frames: an .oivid, or an uncompressed .avi (AviWriter's), whose
/// frames' info (frame number, timestamps, size) comes from the session's _frames.tsv. An .oivid's
/// records hold the frame's number, times, region and size; the rest of what a frame carries (the
/// camera's input lines, the exposure and gain it used) is in the session's _frames.tsv, read once
/// when the first frame is: row i of the camera is frame i.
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
  /// What _frames.tsv has of a frame that its .oivid record doesn't.
  struct RowFacts {
    std::uint64_t frame_number = 0;
    std::int32_t lines = -1;
    double exposure_ms = std::numeric_limits<double>::quiet_NaN();
    double gain_db = std::numeric_limits<double>::quiet_NaN();
    double time = std::numeric_limits<double>::quiet_NaN();  // the frame's time from set time 0 (D560)
  };
  void read_rows();  ///< The camera's rows of _frames.tsv beside the file, once; none outside a session folder.

  std::filesystem::path file_;
  std::vector<RowFacts> rows_;
  bool rows_read_ = false;
  std::ifstream in_;
  OividHeader header_;
  std::vector<OividRecord> records_;
  void* dctx_ = nullptr;
  std::vector<std::uint8_t> buffer_;
  std::unique_ptr<AviReader> avi_;  // when the file is an .avi
};

// ---- Columns of the samples file ----

struct Column {
  std::string name;  ///< "left_pupil_center_x"
  std::string units;
  std::string description;
  /// The output it records (PLUGINS-SPEC 3.8), e.g. "oi/pupil/center"; empty for timing columns,
  /// which every recording has.
  std::string output;
  std::string field;  ///< The output's field it comes from: "center.x", "status"…
  int eye = -1;       ///< 0 left, 1 right; -1 for timing and frame-set outputs.
  std::string step;   ///< The step that produced it (PLUGINS-SPEC 18); empty for timing columns.
  /// Made by a step that reads ahead (PLUGINS-SPEC 23.3): its place among them; -1: the live path's.
  int ahead = -1;
  /// What the column's sign says (FieldDef::signs): "+ right", "+ clockwise", or "none": every column states
  /// one, the timing, status and quality columns "none".
  std::string signs = "none";
  /// How many decimals the file writes the column's numbers with (by its unit: SampleTable's decimals_for): the file is rounded to them, not the exact double. -1: not a number written
  /// with decimals (a status or a label: text; a count, a frame number: an integer).
  int decimals = -1;
};

/// The column name of an output's field (PLUGINS-SPEC 3.10, decided 2026-11-09): the eye (for
/// per-view and per-eye outputs; `view_rank` > 0 numbers further views of an eye), the ID without
/// "oi/", then the field's path, leaving out a field named like the output's facet or family,
/// and numbering list items from 1: left_pupil_center_x, left_pupil_size_area,
/// left_glints_2_position_x, head_orientation_euler_z.
std::string column_name(const OutputDef& output, int eye, const std::string& field_path, int view_rank = 0);
/// A step's ID as part of a column name, without the core's `oi` as every name made from an ID
/// (PLUGINS-SPEC 25.3: "oi.glints.blob-2" → "glints_blob_2", "dpi.p4.blob" → "dpi_p4_blob"): when several steps
/// produce an output, the first in the order they run keeps the plain names (what traces, streams
/// and scripts look for) and the others' columns end in "__<step>" (PLUGINS-SPEC 18.8).
std::string column_safe(const std::string& step);

/// The samples file of a profile (PLUGINS-SPEC 3.8, 3.10): its columns, from the layout's field
/// table and the record list. Timing columns first; then, for each recorded output instance, its
/// status ("not_tracked" when its view has no frame), its quality when the
/// definition says what it means, and its fields. A list, a radial, a vector or a polygon has as
/// many items as the setting that sizes it says, else its capacity (`settings`: the flat
/// {path: value} of the settings): numbered columns, NaN beyond its count (a list's count isn't a
/// column: it is the number of its items that aren't NaN). A list with an item per light
/// (`FieldDef::by_light_setting`, the glints'), while its producer's setting says the lights are known, has the columns of the rig's
/// lights (`rig.lights` in `settings`) that reach each eye (lights_reaching), numbered as the lights are: an eye's first column can be light 3. A radial, a vector or
/// a polygon (tens to hundreds of columns) is there only when the record list names its output by
/// its ID: a wildcard doesn't carry it.
class SampleTable {
 public:
  /// `view_corners`: a stage gives the eyes' regions (a face stage): their corners get columns too,
  /// when "oi/eyes/regions" is on the record list.
  SampleTable(const SampleLayout& layout, const std::vector<std::string>& record_list, const nlohmann::json& settings,
              bool view_corners = false);

  [[nodiscard]] const std::vector<Column>& columns() const { return columns_; }
  /// One tab-separated row (no newline).
  void row(const SampleBlock& sample, std::string& out) const;
  /// One flat JSON object, keyed by the column names, NaN as null (remote clients, PLUGINS-SPEC
  /// 3.8). Reuses `out`'s memory: no allocation once it has grown.
  void json(const SampleBlock& sample, std::string& out) const;
  /// The row as numbers, one per column (shared memory): a status as its code (kStatusNotTracked
  /// too), a label as its index; NaN when missing.
  void numbers(const SampleBlock& sample, double* out) const;
  /// The opposite, for one column (a recording giving back what its source gave, PLUGINS-SPEC
  /// 9.1): writes column k's number into a sample of this table's layout. A status from its code
  /// (not tracked: not measured), a label from its index; NaN writes
  /// nothing for a status. Timing and view-corner columns are the core's: not written.
  void write(std::size_t k, double number, SampleBlock& sample) const;
  /// The frame set whose number is 0 (a recording's first set: its numbers are the rows of `_frames.tsv`); 0 until set.
  void set_sequence_origin(std::uint64_t first) { sequence_origin_.store(first, std::memory_order_relaxed); }

 private:
  struct Value {
    enum class Type : std::uint8_t { Number, Integer, Text, Empty } type = Type::Empty;
    double number = kNaN;  ///< Also for Text: a status's code, a label's index.
    const char* text = "";
    int decimals = 6;
  };
  [[nodiscard]] Value value(std::size_t k, const SampleBlock& s) const;

  enum class Kind : std::uint8_t {
    FrameNumber, Time, Latency, Status, Number, Label, Count, ViewCorner
  };
  struct Cell {
    Kind kind = Kind::Number;
    FieldColumn column;
    int element = 0;  ///< Of the column's array (a radius, a vector's value, a point's x or y).
    int decimals = 4;
    int view = -1;  ///< Status: the view whose frame it needs.
  };
  std::vector<Column> columns_;
  std::vector<Cell> cells_;
  std::vector<std::string> json_keys_;  // "\"name\":" per column
  /// The sequence the frame numbers count from: a recording's first frame set (its numbers are the rows of `_frames.tsv`), 0 else.
  std::atomic<std::uint64_t> sequence_origin_{0};
};

/// Status codes where a status is a number (shared memory): the Status values (0 not_measured,
/// 1 good, 2 no_pupil, 3 blink, 4 out_of_roi, 5 failed, 6 no_face, 7 cut_short), and this one, which the table
/// makes and no step does.
inline constexpr double kStatusNotTracked = 100;

/// What a stream sends when its client names no outputs (decided 2026-11-09): the pupil's center
/// and size, the eye's angles, the head's angles, when the components produce them.
const std::vector<std::string>& default_stream_outputs();

/// Whether an output is on a record list: IDs, or prefixes ending in "*" ("oi/pupil/*", "*").
[[nodiscard]] bool record_list_has(const std::vector<std::string>& list, const std::string& output);
/// Whether the list names the output by its ID, not through a wildcard: what its geometry
/// (radial, vector, polygon) needs to be recorded.
[[nodiscard]] bool record_list_names(const std::vector<std::string>& list, const std::string& output);

/// Samples and events waiting to be written: 10 s at 1000 Hz. The samples are the live path's own
/// (shared), so its pool has room for a full queue.
inline constexpr std::size_t kRecorderDataQueue = 10000;

// ---- The recorder ----

struct RecorderStats {
  std::uint64_t framesets_queued = 0;
  std::uint64_t framesets_written = 0;
  std::uint64_t framesets_dropped = 0;  ///< Recording queue full: must stay 0 (spec 6).
  std::uint64_t samples_written = 0;
  std::uint64_t events_written = 0;  ///< Lines of the events file.
  std::uint64_t log_lines = 0;       ///< Lines of the session's copy of the log.
  std::uint64_t data_dropped = 0;  ///< Samples or events not written (their queue was full): must stay 0.
  std::uint64_t raw_bytes = 0;
  std::uint64_t stored_bytes = 0;
  std::size_t queue_depth = 0;
  std::size_t queue_peak = 0;
  std::size_t queue_capacity = 0;
  /// The camera videos couldn't be written (the disk full, ffmpeg gone): from then on the frame
  /// sets are counted in framesets_dropped, not written. The log says why.
  bool video_failed = false;
};

struct RecorderConfig {
  std::filesystem::path folder;  ///< The session folder (created).
  std::string name;              ///< File name prefix.
  bool raw_video = true;
  /// The camera videos' format: an uncompressed .avi, .oivid, or a standard video written through ffmpeg.
  VideoFormat video_format = VideoFormat::Avi;
  std::filesystem::path ffmpeg;  ///< Empty: find_ffmpeg().
  /// The outputs recorded (the profile's record list, PLUGINS-SPEC 3.8): only their columns are
  /// written. Timing columns always are.
  std::vector<std::string> outputs = {"*"};
  /// How the samples are laid out: the profile's outputs (only produced outputs have columns).
  SampleLayoutPtr layout;
  bool view_corners = false;  ///< A stage gives the eyes' regions: record their corners (with "oi/eyes/regions" listed).
  /// Offline (as fast as possible): a full queue makes the caller wait instead of dropping, so
  /// nothing is lost when processing outruns the disk.
  bool wait_for_room = false;
  int compression_level = 1;     ///< zstd level.
  std::size_t queue_frames = 4000;
  std::optional<std::array<EyeRegion, kEyeCount>> eyes;  ///< The eye mapping used, if not the source's.
  std::vector<EyeRegion> views;  ///< Every view used (PLUGINS-SPEC 19.4); empty: the source's.
  /// Where the run's set time starts, asked for whenever the sidecar is written (it is known once the source's first set is):
  /// each camera's `hw_timestamp_zero` and the sidecar's `time_zero`, the time of day at set time 0.
  std::function<TimeZero()> time_zero;
  /// How long each step took over the recording (step_timing.hpp), asked for when it stops: the sidecar's `summary.step_timing`.
  std::function<nlohmann::json()> step_timing;
};

class Recorder {
 public:
  /// Creates the folder and files and writes the first sidecar (so even a crash leaves one).
  Recorder(RecorderConfig config, const FrameSource& source, const nlohmann::json& settings,
           const nlohmann::json& extra);
  ~Recorder();

  /// Queues a FrameSet's frames. Never blocks the caller; a full queue counts a drop. The first
  /// one given is where the recording starts.
  void push(const FrameSet& set);
  /// Queues one camera's frame that went into no frame set (D560): its video gets it and `_frames.tsv` a row with an empty `set`,
  /// so the videos keep every frame. Left out before the recording's first set. Never blocks; a full queue drops it.
  void push_lone(const FrameRef& frame, int camera_count);
  /// Queues a sample (shared, not copied) or an event. A full queue counts a drop, or waits with
  /// wait_for_room. A sample of a frame set from before the recording's first is left out: the
  /// live path was still on it when recording started, and its frames aren't recorded.
  void push(SampleRef sample);
  /// A pipeline event (a component's: it has a type), for the events file if the record list has its
  /// type. A full queue counts a drop, as for a sample.
  void push_event(const Event& event);
  /// A log entry of the core's `frames` category: its counts go to the summary. (The entry itself is in
  /// the session's log, which the log module writes.)
  void count_losses(const Event& event);

  /// Writes everything queued, closes the files, and rewrites the sidecar with a summary.
  void close();

  [[nodiscard]] RecorderStats stats() const;
  /// Frame sets waiting to be written: cheap, for the camera threads to tell whether the
  /// recording is what holds the frame pool.
  [[nodiscard]] std::size_t queue_depth() const { return frames_.size(); }
  [[nodiscard]] const std::filesystem::path& folder() const { return config_.folder; }
  [[nodiscard]] VideoFormat video_format() const { return config_.video_format; }

 private:
  void video_loop();
  void data_loop();
  void write_sidecar(bool final);
  void refresh_time_zero();
  // Cameras 1, 2...: each compresses and writes its frame of a set on a thread of its own while
  // the video thread does camera 0's, so the cameras use as many cores; the video thread waits
  // for all before the next set, so the files are written in the same order as by one thread.
  struct CameraWorker;
  std::vector<std::unique_ptr<CameraWorker>> camera_workers_;
  std::atomic<bool> video_failed_{false};
  // When every camera writes .oivid: frames are compressed on a pool of threads, several frames of
  // a camera at once (one core can't compress a noisy camera at 500 Hz), and written in order by
  // one thread. The video thread hands them out.
  struct Pipeline;
  std::unique_ptr<Pipeline> pipeline_;
  void pipeline_dispatch();
  void pipeline_encode();
  void pipeline_write();
  /// The frame set's lines in _frames.tsv (the camera videos written).
  void write_frame_lines(int camera, const FrameInfo& info, int width, int height, std::uint64_t set);
  /// A frame set's number in this recording: its sequence less the first set's; kNoSet for a lone frame.
  [[nodiscard]] std::uint64_t set_number(const FrameSet& set) const;
  static constexpr std::uint64_t kNoSet = ~std::uint64_t{0};

  RecorderConfig config_;
  nlohmann::json sidecar_;
  std::vector<std::unique_ptr<FrameWriter>> writers_;
  std::optional<SampleTable> table_;  // the samples file's columns
  BoundedQueue<FrameSet> frames_;
  struct DataItem {
    bool is_event = false;
    SampleRef sample;
    Event event;
  };
  void push_item(DataItem item);
  BoundedQueue<DataItem> data_;
  std::ofstream samples_;
  std::ofstream events_;
  std::unique_ptr<SessionLog> log_;  // this session's copy of the log
  std::ofstream frames_tsv_;
  std::thread video_thread_;
  std::thread data_thread_;
  // The sequence of the first frame set given (none yet: the largest), so every sample row is of a
  // frame set the recording has.
  std::atomic<std::uint64_t> first_sequence_{~std::uint64_t{0}};
  std::atomic<std::uint64_t> queued_{0};
  std::atomic<std::uint64_t> written_{0};
  std::atomic<std::uint64_t> dropped_{0};
  std::atomic<std::uint64_t> samples_written_{0};
  std::atomic<std::uint64_t> events_written_{0};
  std::atomic<std::uint64_t> data_dropped_{0};
  // Frames lost while recording, by cause: the sum of the core's frames entries, for the
  // summary.
  std::mutex losses_mutex_;
  std::mutex sidecar_mutex_;  // the sidecar is written from the sync thread (the first set) and the one that closes
  nlohmann::json losses_ = nlohmann::json::object();
  bool closed_ = false;
};

/// A recorded session as a seekable frame source (spec 16). With `recorded_timing` (reprocessing,
/// SPEC 16.5: from start to end, no seeking), each frame keeps its recorded frame number (camera
/// 0's, for every camera) and host time, so the new samples line up with the original events;
/// otherwise frames are numbered as delivered and stamped on arrival, as playback needs.
FrameSourcePtr make_recording_source(const std::filesystem::path& session_folder, bool loop = true,
                                     bool recorded_timing = false);

/// Finds the session name (file prefix) in a session folder.
std::string session_name(const std::filesystem::path& session_folder);

/// `openiris2_recording` of the sidecar: the version of the recording folder's text files together
/// (`_samples.tsv`, the sidecar, `_events.tsv`, `_frames.tsv`, `_log.jsonl`), written once, in the sidecar
/// (docs/file-formats.md, docs/interfaces.md). It stays while the format only grows (a new column, key
/// or file); a change that would break a reader raises it, and later builds still open the older ones
/// (the reader of a version below this keeps its own way). The binary files carry their own version
/// (the calibration record, shared memory, `.oivid`). 1 is the format of frame x forward, y right, z down.
inline constexpr int kRecordingVersion = 1;
inline constexpr const char* kRecordingVersionKey = "openiris2_recording";

/// What the folder's text files promise from the 0.2 freeze (docs/interfaces.md, D535): each only grows. The writers and the
/// inventory (`format_items`) use these lists, so the file and its promise cannot differ.
/// The sidecar's keys (`finished` and `summary` are written when the recording stops cleanly).
inline constexpr std::array<const char*, 14> kSidecarStableKeys = {
    "openiris2_recording", "software", "session",  "started",          "finished",       "host_time_zero", "time_zero", "conventions",
    "source",              "columns",  "record",   "outputs",          "calibration_record", "summary"};
/// The samples file's timing columns, always there, and the one first (the frame set's number: the rows of each camera's `_frames.tsv` whose `set` is it).
inline constexpr std::array<const char*, 3> kTimingColumns = {"frame_number", "time", "latency"};
/// `_events.tsv`'s columns, in order.
inline constexpr std::array<const char*, 7> kEventColumns = {"host_time", "time",    "frame_number", "source",
                                                             "type",      "message", "data"};
/// `_frames.tsv`'s columns, in order. `time` came later (D560): a reader takes a file without it, as the recordings before.
inline constexpr std::array<const char*, 14> kFrameColumns = {"camera",    "frame_number", "source_position", "hw_timestamp",
                                                              "host_time", "roi_x",        "roi_y",           "width",
                                                              "height",    "lines",        "exposure_ms",     "gain_db",
                                                              "set",       "time"};
/// `_log.jsonl`'s keys: the first five on every line, `frame` and `host_time` on the data's timeline, `data` when it has fields.
inline constexpr std::array<const char*, 8> kLogKeys = {"time", "level", "category", "thread", "message", "frame", "host_time", "data"};
/// A header line from a list of column names, tab-separated, with its newline.
template <typename Names>
std::string tab_header(const Names& names) {
  std::string line;
  for (const char* n : names) line += (line.empty() ? "" : "\t") + std::string(n);
  return line + "\n";
}

/// A recording this build can't read because of its version: none written, or a newer one.
class RecordingVersionError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
  // Defined in the core, so the type is the core's in every program and plugin (as CommandError's is).
  ~RecordingVersionError() override;
};

/// Checks the version of a sidecar already read (`file` is its path, for the message). Throws
/// RecordingVersionError, naming this build's number and the recording's, when the recording has none
/// or a newer one than kRecordingVersion.
void check_recording_version(const nlohmann::json& sidecar, const std::filesystem::path& file);

/// Reads a session folder's sidecar and checks its version, before anything else of the folder is read.
/// Throws std::runtime_error when it can't be read and RecordingVersionError when it is of another version.
nlohmann::json read_sidecar(const std::filesystem::path& session_folder);

}  // namespace oi
