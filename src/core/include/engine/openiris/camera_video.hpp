// Camera videos in standard formats (spec 15.4), next to OpenIris's own frame files (.oivid).
//
//   .avi    Uncompressed 8-bit gray AVI (OpenDML, any length): lossless, no compression at all, so
//           written as fast as the disk takes it, with no ffmpeg; about 2 to 7 times larger than
//           .oivid. Opens in video players (VLC, Windows' Media Player), MATLAB (VideoReader),
//           Fiji/ImageJ, Python (OpenCV, PyAV) and ffmpeg, and OpenIris plays it back. The default
//           while recording.
//   .oivid  OpenIris frame file: lossless and compressed, for cameras faster than the disk can take
//           uncompressed; read by OpenIris (and the readers in docs/file-formats.md), not promised
//           to stay as it is.
//   .mkv    FFV1 in Matroska: lossless and standard. Python (OpenCV, PyAV), VLC, ffmpeg.
//   .mp4    H.264: lossy (close to the original, not exact), opens everywhere: MATLAB on macOS and
//           Windows, QuickTime, every player.
//
// Standard videos are written and read through the ffmpeg program (not its libraries), so OpenIris
// links no codec and works with any ffmpeg build (5.1 or later). A camera's video holds every
// recorded frame of that camera, in order, and nothing else: frame i of the video (from 0) is
// that camera's i-th row in _frames.tsv, which has its frame number and timestamps. The video's
// own timestamps are nominal (a constant frame rate) and never the real ones.
#pragma once

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openiris/frame.hpp"

namespace oi {

enum class VideoFormat : std::uint8_t { Oivid, Mkv, Mp4, Avi };

/// "oivid", "mkv", "mp4", "avi".
const char* to_string(VideoFormat format);
std::optional<VideoFormat> parse_video_format(std::string_view text);
/// ".oivid", ".mkv", ".mp4", ".avi".
const char* video_extension(VideoFormat format);
/// One line for the sidecar: what the format is and where it's described.
const char* video_format_description(VideoFormat format);
/// Every frame exactly as recorded.
bool is_lossless(VideoFormat format);

/// Writes one camera's frames, one after another: the recorder's and the converter's.
class FrameWriter {
 public:
  virtual ~FrameWriter() = default;
  virtual void write(const Frame& frame) = 0;
  /// Finishes the file. Safe to call twice.
  virtual void close() = 0;
  // Read from other threads (statistics) while the recording thread writes.
  [[nodiscard]] virtual std::uint64_t frames() const = 0;
  [[nodiscard]] virtual std::uint64_t raw_bytes() const = 0;
  [[nodiscard]] virtual std::uint64_t stored_bytes() const = 0;
  /// What went wrong (ffmpeg stopped, the disk is full), empty if nothing. Frames after the error
  /// weren't written. Complete once closed.
  [[nodiscard]] virtual std::string error() const { return {}; }
};

/// The ffmpeg program: OPENIRIS_FFMPEG if set, next to this program, on the PATH, or where Homebrew
/// and the usual installers put it. Empty if there's none.
std::filesystem::path find_ffmpeg();

struct FfmpegWriterOptions {
  VideoFormat format = VideoFormat::Mkv;  ///< Mkv or Mp4.
  int width = 0;                          ///< The video's size: frames are padded (black) or cut to it.
  int height = 0;
  double frame_rate = 0.0;                ///< Nominal (the real timing is in _frames.tsv).
  std::filesystem::path ffmpeg;           ///< Empty: find_ffmpeg().
  int crf = 18;                           ///< H.264 quality: 0 best, 51 worst; 18 looks like the original.
  bool live = false;                      ///< While recording: faster settings, compressing a little less.
  std::string title;                      ///< Saved in the file's metadata.
  std::string comment;
};

/// Pipes 8-bit gray frames to ffmpeg, which writes an FFV1 .mkv or an H.264 .mp4. write() never
/// throws (it runs on the recording thread): if ffmpeg stops, frames are counted as lost and
/// error() says why once closed.
class FfmpegWriter : public FrameWriter {
 public:
  /// Starts ffmpeg; throws if it can't (none found).
  FfmpegWriter(const std::filesystem::path& file, const FfmpegWriterOptions& options);
  ~FfmpegWriter() override;
  FfmpegWriter(const FfmpegWriter&) = delete;
  FfmpegWriter& operator=(const FfmpegWriter&) = delete;

  void write(const Frame& frame) override;
  /// Writes pixels (rows `stride` bytes apart).
  void write(const std::uint8_t* pixels, int width, int height, int stride);
  void close() override;
  [[nodiscard]] std::uint64_t frames() const override { return frames_.load(std::memory_order_relaxed); }
  [[nodiscard]] std::uint64_t raw_bytes() const override { return raw_bytes_.load(std::memory_order_relaxed); }
  [[nodiscard]] std::uint64_t stored_bytes() const override;
  [[nodiscard]] std::string error() const override;
  [[nodiscard]] std::uint64_t lost() const { return lost_.load(std::memory_order_relaxed); }
  [[nodiscard]] int width() const { return width_; }
  [[nodiscard]] int height() const { return height_; }

 private:
  void fail(std::string why);

  std::filesystem::path file_;
  std::filesystem::path log_;
  std::FILE* pipe_ = nullptr;
  int width_ = 0;
  int height_ = 0;
  std::vector<std::uint8_t> buffer_;
  std::atomic<std::uint64_t> frames_{0};
  std::atomic<std::uint64_t> raw_bytes_{0};
  std::atomic<std::uint64_t> lost_{0};
  bool failed_ = false;
  mutable std::mutex error_mutex_;
  std::string error_;
};

/// Writes uncompressed 8-bit gray AVI (a gray palette, rows bottom-up as DIBs are), with the
/// OpenDML extension so a file can hold any number of frames: a new RIFF part every GiB, each with
/// its own index, written when the part is complete (a recording cut short by a crash loses only
/// the last part's index, which AviReader rebuilds). No compression: each frame costs a copy and a
/// write. write() throws if the disk takes no more.
class AviWriter : public FrameWriter {
 public:
  struct Options {
    int width = 0;  ///< The video's size: frames are padded (black) or cut to it.
    int height = 0;
    double frame_rate = 0.0;  ///< Nominal (the real timing is in _frames.tsv).
    std::string title;        ///< Saved in the file's INFO list.
    std::string comment;
    std::uint64_t part_bytes = 1ull << 30;  ///< A part's largest size (smaller only to test).
  };
  AviWriter(const std::filesystem::path& file, const Options& options);
  ~AviWriter() override;
  AviWriter(const AviWriter&) = delete;
  AviWriter& operator=(const AviWriter&) = delete;

  void write(const Frame& frame) override;
  void write(const std::uint8_t* pixels, int width, int height, int stride);
  void close() override;
  [[nodiscard]] std::uint64_t frames() const override { return frames_.load(std::memory_order_relaxed); }
  [[nodiscard]] std::uint64_t raw_bytes() const override { return raw_bytes_.load(std::memory_order_relaxed); }
  [[nodiscard]] std::uint64_t stored_bytes() const override { return stored_bytes_.load(std::memory_order_relaxed); }
  [[nodiscard]] std::string error() const override;

 private:
  void put(const void* data, std::size_t size);
  void seek(std::uint64_t pos);
  void patch32(std::uint64_t pos, std::uint32_t value);
  void start_part();
  void finish_part();
  void update_headers();

  std::filesystem::path file_;
  std::FILE* out_ = nullptr;
  int width_ = 0;
  int height_ = 0;
  std::size_t stride_ = 0;  ///< Bytes a row: the width rounded up to 4.
  std::uint64_t part_bytes_ = 0;
  std::vector<std::uint8_t> chunk_;  ///< A frame's chunk: its header, then its rows bottom-up.
  std::uint64_t pos_ = 0;            ///< Where the next write goes.
  // Where the headers' counts are, to fill in.
  std::uint64_t at_avih_frames_ = 0, at_strh_length_ = 0, at_indx_ = 0, at_dmlh_frames_ = 0;
  std::size_t index_capacity_ = 0;
  struct Part {
    std::uint64_t ix_offset = 0;  ///< Its ix00 chunk.
    std::uint32_t ix_size = 0;
    std::uint32_t frames = 0;
  };
  std::vector<Part> parts_;
  // The part being written.
  std::uint64_t riff_start_ = 0, movi_start_ = 0;
  std::vector<std::uint32_t> offsets_;  ///< Of each frame's data, from riff_start_.
  std::uint64_t first_part_frames_ = 0;
  bool open_part_ = false;
  std::atomic<std::uint64_t> frames_{0};
  std::atomic<std::uint64_t> raw_bytes_{0};
  std::atomic<std::uint64_t> stored_bytes_{0};
  mutable std::mutex error_mutex_;
  std::string error_;
};

/// Reads 8-bit uncompressed AVI as AviWriter writes it (and other 8-bit uncompressed AVI, with or
/// without OpenDML): finds every frame from the indexes, or by walking the chunks where an index
/// is missing (a recording cut short). Any frame can be read, in any order.
class AviReader {
 public:
  explicit AviReader(const std::filesystem::path& file);
  [[nodiscard]] std::size_t size() const { return offsets_.size(); }
  [[nodiscard]] int width() const { return width_; }
  [[nodiscard]] int height() const { return height_; }
  [[nodiscard]] double frame_rate() const { return rate_; }
  /// Frame i, top row first, `width()` bytes a row, into `out` (width() * height() bytes).
  void read(std::size_t i, std::uint8_t* out);

 private:
  std::filesystem::path file_;
  std::ifstream in_;
  int width_ = 0;
  int height_ = 0;
  bool bottom_up_ = true;
  std::size_t stride_ = 0;
  double rate_ = 0.0;
  std::vector<std::uint64_t> offsets_;  ///< Of each frame's data.
  std::vector<std::uint8_t> row_buffer_;
};

/// One camera's row of a session's _frames.tsv.
struct RecordedFrameRow {
  FrameInfo info;
  int width = 0;
  int height = 0;
  /// The frame set it belongs to: the samples' and events' `frame_number`, counted from the recording's first set. A row's place
  /// is not its set's number (the recorder can drop a set): the frames of a set are the rows whose `set` is its number. kNoSet:
  /// a frame in no set (D560: a camera's extra frame when the cameras run on their own clocks, or one whose partner was lost).
  std::uint64_t set = 0;
  static constexpr std::uint64_t kNoSet = ~std::uint64_t{0};
};
/// A session's _frames.tsv, per camera, in order (empty if there's none). Columns are read by name.
std::map<int, std::vector<RecordedFrameRow>> read_frames_tsv(const std::filesystem::path& file);

/// Reads a video's frames in order as 8-bit gray, through ffmpeg. Lossless for FFV1; an H.264
/// video gives back its luma (close to the original).
class FfmpegReader {
 public:
  /// Starts ffmpeg; throws if it can't. The first frame is read when next() is first called.
  explicit FfmpegReader(const std::filesystem::path& file, const std::filesystem::path& ffmpeg = {});
  ~FfmpegReader();
  FfmpegReader(const FfmpegReader&) = delete;
  FfmpegReader& operator=(const FfmpegReader&) = delete;

  /// Reads the next frame: false at the end. Throws if ffmpeg reports an error.
  bool next();
  [[nodiscard]] const std::uint8_t* pixels() const { return pixels_.data(); }
  [[nodiscard]] int width() const { return width_; }
  [[nodiscard]] int height() const { return height_; }
  /// Frames read so far.
  [[nodiscard]] std::uint64_t count() const { return count_; }

 private:
  void finish();

  std::filesystem::path file_;
  std::filesystem::path log_;
  std::FILE* pipe_ = nullptr;
  std::vector<std::uint8_t> pixels_;
  int width_ = 0;
  int height_ = 0;
  std::uint64_t count_ = 0;
};

// ---- Converting a session's camera videos (openiris2-convert) ----

struct ConvertOptions {
  std::vector<VideoFormat> to = {VideoFormat::Mkv, VideoFormat::Mp4};
  std::filesystem::path ffmpeg;  ///< Empty: find_ffmpeg().
  int crf = 18;                  ///< H.264 quality.
  bool overwrite = false;        ///< Replace videos that exist (otherwise they're left as they are).
  /// Read each new video back and compare it with the original: every pixel for lossless formats,
  /// the frame count for .mp4.
  bool verify = false;
  std::function<void(const std::string&)> log;  ///< Progress messages.
};

struct ConvertedVideo {
  int camera = 0;
  VideoFormat from = VideoFormat::Oivid;
  VideoFormat to = VideoFormat::Mkv;
  std::filesystem::path file;
  std::uint64_t frames = 0;
  bool skipped = false;  ///< It existed already.
  bool verified = false;
};

/// Converts every camera's video in a session folder into the formats asked for, from the best
/// one the session has (.oivid, then .mkv, then .mp4). A video is written under a temporary name
/// and renamed when complete, so an interrupted conversion never leaves a file that looks done.
/// Throws on errors (no ffmpeg, a video that doesn't match _frames.tsv, a failed verification).
std::vector<ConvertedVideo> convert_session(const std::filesystem::path& session_folder, const ConvertOptions& options);

}  // namespace oi
