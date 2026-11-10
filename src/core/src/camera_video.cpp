#include "openiris/camera_video.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <random>
#include <sstream>
#include <stdexcept>

#include <nlohmann/json.hpp>

#include "openiris/frameset.hpp"
#include "openiris/log.hpp"
#include "openiris/recording.hpp"
#include "openiris/version.hpp"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>
#endif
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif

namespace oi {

namespace fs = std::filesystem;

// ---------------------------------------------------------------------------------------------
// Formats
// ---------------------------------------------------------------------------------------------

const char* to_string(VideoFormat format) {
  switch (format) {
    case VideoFormat::Oivid: return "oivid";
    case VideoFormat::Mkv: return "mkv";
    case VideoFormat::Mp4: return "mp4";
  }
  return "oivid";
}

std::optional<VideoFormat> parse_video_format(std::string_view text) {
  if (!text.empty() && text.front() == '.') text.remove_prefix(1);
  if (text == "oivid") return VideoFormat::Oivid;
  if (text == "mkv" || text == "ffv1") return VideoFormat::Mkv;
  if (text == "mp4" || text == "h264") return VideoFormat::Mp4;
  return std::nullopt;
}

const char* video_extension(VideoFormat format) {
  switch (format) {
    case VideoFormat::Oivid: return ".oivid";
    case VideoFormat::Mkv: return ".mkv";
    case VideoFormat::Mp4: return ".mp4";
  }
  return ".oivid";
}

const char* video_format_description(VideoFormat format) {
  switch (format) {
    case VideoFormat::Oivid:
      return "OpenIris frame file (.oivid): one file per camera, each frame compressed with zstd, see docs/file-formats.md";
    case VideoFormat::Mkv:
      return "FFV1 in Matroska (.mkv): one file per camera, lossless; frame i of a camera's video is that camera's "
             "i-th row in _frames.tsv, see docs/file-formats.md";
    case VideoFormat::Mp4:
      return "H.264 in MP4 (.mp4): one file per camera, lossy; frame i of a camera's video is that camera's i-th row "
             "in _frames.tsv, see docs/file-formats.md";
  }
  return "";
}

bool is_lossless(VideoFormat format) { return format != VideoFormat::Mp4; }

// ---------------------------------------------------------------------------------------------
// Running ffmpeg
// ---------------------------------------------------------------------------------------------

namespace {

#ifdef _WIN32
std::string quote(const std::string& s) { return "\"" + s + "\""; }
std::FILE* open_pipe(const std::string& command, bool write) {
  // cmd.exe /c drops the first and last quote of the line: quote the whole line once more.
  const std::string line = "\"" + command + "\"";
  return _popen(line.c_str(), write ? "wb" : "rb");
}
int close_pipe(std::FILE* f) { return _pclose(f); }
#else
std::string quote(const std::string& s) {
  std::string out = "'";
  for (char c : s) {
    if (c == '\'') {
      out += "'\\''";
    } else {
      out += c;
    }
  }
  return out + "'";
}
std::FILE* open_pipe(const std::string& command, bool write) { return ::popen(command.c_str(), write ? "w" : "r"); }
int close_pipe(std::FILE* f) {
  const int status = ::pclose(f);
  if (status == -1) return -1;
  if (WIFEXITED(status)) return WEXITSTATUS(status);
  return 128 + (WIFSIGNALED(status) ? WTERMSIG(status) : 0);
}
#endif

/// Writing to an ffmpeg that stopped must fail the write, not end the program (SIGPIPE).
void no_sigpipe([[maybe_unused]] std::FILE* pipe) {
#if defined(F_SETNOSIGPIPE)
  ::fcntl(::fileno(pipe), F_SETNOSIGPIPE, 1);
#elif !defined(_WIN32)
  static std::once_flag once;
  std::call_once(once, [] { std::signal(SIGPIPE, SIG_IGN); });
#endif
}

/// Where an ffmpeg run writes its messages (errors only), read when it ends.
fs::path temp_log() {
  static std::mutex mutex;
  static std::mt19937_64 rng(std::random_device{}());
  std::lock_guard lock(mutex);
  return fs::temp_directory_path() / ("openiris2-ffmpeg-" + std::to_string(rng()) + ".log");
}

/// The log's last lines, and the log removed.
std::string take_log(const fs::path& log) {
  std::string text;
  {
    std::ifstream in(log);
    std::stringstream ss;
    ss << in.rdbuf();
    text = ss.str();
  }
  std::error_code ec;
  fs::remove(log, ec);
  while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back()))) text.pop_back();
  if (text.size() > 1500) text = "…" + text.substr(text.size() - 1500);
  return text;
}

std::string no_ffmpeg_message() {
  return "ffmpeg wasn't found. Install it (macOS: brew install ffmpeg; Windows: winget install ffmpeg; Linux: the "
         "ffmpeg package), or set OPENIRIS_FFMPEG to the program";
}

fs::path executable_dir() {
#if defined(__APPLE__)
  std::uint32_t size = 0;
  _NSGetExecutablePath(nullptr, &size);
  std::string buf(size, '\0');
  if (_NSGetExecutablePath(buf.data(), &size) == 0) return fs::path(buf.c_str()).parent_path();
#elif defined(_WIN32)
  std::wstring buf(32768, L'\0');
  const DWORD n = GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
  if (n > 0) return fs::path(buf.substr(0, n)).parent_path();
#else
  std::error_code ec;
  const fs::path p = fs::read_symlink("/proc/self/exe", ec);
  if (!ec) return p.parent_path();
#endif
  return {};
}

/// A frame rate for ffmpeg: a whole number when it's within 1% of one (a camera set to 500 Hz
/// measures 499.98), else in thousandths.
std::string rate_text(double rate) {
  if (!(rate > 0.0) || !std::isfinite(rate)) rate = 30.0;
  const double whole = std::round(rate);
  if (whole >= 1.0 && std::abs(rate - whole) <= 0.01 * rate) return std::to_string(static_cast<long long>(whole));
  return std::to_string(std::llround(rate * 1000.0)) + "/1000";
}

}  // namespace

fs::path find_ffmpeg() {
#ifdef _WIN32
  const char* exe = "ffmpeg.exe";
  const char separator = ';';
#else
  const char* exe = "ffmpeg";
  const char separator = ':';
#endif
  auto usable = [](const fs::path& p) {
    std::error_code ec;
    return !p.empty() && fs::is_regular_file(p, ec);
  };
  if (const char* env = std::getenv("OPENIRIS_FFMPEG"); env && *env && usable(env)) return env;
  if (const fs::path dir = executable_dir(); !dir.empty() && usable(dir / exe)) return dir / exe;
  if (const char* path = std::getenv("PATH")) {
    std::stringstream ss(path);
    std::string dir;
    while (std::getline(ss, dir, separator)) {
      if (!dir.empty() && usable(fs::path(dir) / exe)) return fs::path(dir) / exe;
    }
  }
  // Where installers put it, for programs started without the shell's PATH (an app opened from
  // the Finder sees only /usr/bin:/bin).
  std::vector<fs::path> dirs;
#ifdef _WIN32
  if (const char* p = std::getenv("ProgramFiles")) dirs.push_back(fs::path(p) / "ffmpeg" / "bin");
  if (const char* p = std::getenv("LOCALAPPDATA")) dirs.push_back(fs::path(p) / "Microsoft" / "WinGet" / "Links");
  if (const char* p = std::getenv("USERPROFILE")) dirs.push_back(fs::path(p) / "scoop" / "shims");
  dirs.emplace_back("C:/ProgramData/chocolatey/bin");
  dirs.emplace_back("C:/ffmpeg/bin");
#else
  for (const char* d : {"/opt/homebrew/bin", "/usr/local/bin", "/opt/local/bin", "/usr/bin", "/snap/bin"}) dirs.emplace_back(d);
  // Homebrew's versioned ffmpeg (ffmpeg@6) isn't linked into bin: the plain one first, then the newest.
  for (const char* opt : {"/opt/homebrew/opt", "/usr/local/opt"}) {
    std::error_code ec;
    std::vector<std::string> kegs;
    for (const auto& e : fs::directory_iterator(opt, ec)) {
      const std::string n = e.path().filename().string();
      if (n.rfind("ffmpeg", 0) == 0) kegs.push_back(n);
    }
    std::sort(kegs.begin(), kegs.end(), [](const std::string& a, const std::string& b) {
      if (a == "ffmpeg" || b == "ffmpeg") return a == "ffmpeg" && b != "ffmpeg";
      return a > b;
    });
    for (const auto& k : kegs) dirs.push_back(fs::path(opt) / k / "bin");
  }
#endif
  for (const auto& d : dirs) {
    if (usable(d / exe)) return d / exe;
  }
  return {};
}

// ---------------------------------------------------------------------------------------------
// FfmpegWriter
// ---------------------------------------------------------------------------------------------

FfmpegWriter::FfmpegWriter(const fs::path& file, const FfmpegWriterOptions& o) : file_(file) {
  if (o.format == VideoFormat::Oivid) throw std::invalid_argument("FfmpegWriter writes .mkv or .mp4");
  if (o.width <= 0 || o.height <= 0) throw std::invalid_argument("FfmpegWriter: the video has no size");
  const fs::path ffmpeg = o.ffmpeg.empty() ? find_ffmpeg() : o.ffmpeg;
  if (ffmpeg.empty()) throw std::runtime_error(std::string("writing ") + video_extension(o.format) + " needs ffmpeg. " +
                                               no_ffmpeg_message() + ". Or record .oivid and convert later.");
  if (!fs::exists(ffmpeg)) throw std::runtime_error("no ffmpeg at " + ffmpeg.string());
  const bool mp4 = o.format == VideoFormat::Mp4;
  // H.264 in 4:2:0 needs an even width and height: a column or row of black is added if needed.
  width_ = mp4 ? (o.width + 1) / 2 * 2 : o.width;
  height_ = mp4 ? (o.height + 1) / 2 * 2 : o.height;
  double rate = o.frame_rate;
  // Matroska keeps times in whole milliseconds: above 1000 Hz two frames would share one. The
  // video's frame rate is only nominal anyway (the real times are in _frames.tsv).
  if (!mp4) rate = std::min(rate > 0.0 ? rate : 30.0, 1000.0);

  std::string cmd = quote(ffmpeg.string()) + " -hide_banner -nostats -loglevel error -y" +
                    " -f rawvideo -pix_fmt gray -video_size " + std::to_string(width_) + "x" + std::to_string(height_) +
                    " -framerate " + rate_text(rate) + " -i -";
  if (mp4) {
    // Gray becomes the luma (in video range, which every player expects); the chroma is neutral.
    cmd += std::string(" -c:v libx264 -preset ") + (o.live ? "veryfast" : "medium") + " -crf " +
           std::to_string(std::clamp(o.crf, 0, 51)) + " -pix_fmt yuv420p -color_range tv";
    // The index at the front, for players: it rewrites the file at the end, too slow after a long
    // recording.
    if (!o.live) cmd += " -movflags +faststart";
  } else {
    // FFV1 version 3, the archival settings: every frame on its own (any frame can be read first),
    // a checksum in each slice. More slices encode on more cores.
    const bool large = static_cast<long long>(width_) * height_ >= 320LL * 240;
    cmd += std::string(" -c:v ffv1 -level 3 -g 1 -slices ") + (o.live && large ? "16" : "4") + " -slicecrc 1 -pix_fmt gray";
  }
  // Every frame in, every frame out: none dropped or repeated to fit a frame rate.
  cmd += " -fps_mode passthrough";
  if (!o.title.empty()) cmd += " -metadata title=" + quote(o.title);
  if (!o.comment.empty()) cmd += " -metadata comment=" + quote(o.comment);
  log_ = temp_log();
  cmd += std::string(" -f ") + (mp4 ? "mp4" : "matroska") + " " + quote(file.string()) + " 2>" + quote(log_.string());

  pipe_ = open_pipe(cmd, true);
  if (!pipe_) throw std::runtime_error("can't start ffmpeg (" + ffmpeg.string() + ")");
  std::setvbuf(pipe_, nullptr, _IOFBF, 1 << 20);
  no_sigpipe(pipe_);
  buffer_.assign(static_cast<std::size_t>(width_) * static_cast<std::size_t>(height_), 0);
}

FfmpegWriter::~FfmpegWriter() { close(); }

void FfmpegWriter::write(const Frame& frame) { write(frame.data(), frame.width(), frame.height(), frame.stride()); }

void FfmpegWriter::write(const std::uint8_t* pixels, int width, int height, int stride) {
  if (failed_ || !pipe_) {
    lost_.fetch_add(1, std::memory_order_relaxed);
    return;
  }
  const std::uint8_t* data = pixels;
  if (width != width_ || height != height_ || stride != width) {
    // A frame of another size (the camera's ROI changed): at the top left, the rest black.
    const int w = std::min(width, width_);
    const int h = std::min(height, height_);
    for (int y = 0; y < height_; ++y) {
      std::uint8_t* row = buffer_.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(width_);
      if (y < h) {
        std::memcpy(row, pixels + static_cast<std::ptrdiff_t>(y) * stride, static_cast<std::size_t>(w));
        std::memset(row + w, 0, static_cast<std::size_t>(width_ - w));
      } else {
        std::memset(row, 0, static_cast<std::size_t>(width_));
      }
    }
    data = buffer_.data();
  }
  if (std::fwrite(data, 1, buffer_.size(), pipe_) != buffer_.size()) {
    fail("ffmpeg stopped taking frames for " + file_.filename().string());
    lost_.fetch_add(1, std::memory_order_relaxed);
    return;
  }
  frames_.fetch_add(1, std::memory_order_relaxed);
  raw_bytes_.fetch_add(static_cast<std::uint64_t>(width) * static_cast<std::uint64_t>(height), std::memory_order_relaxed);
}

void FfmpegWriter::fail(std::string why) {
  failed_ = true;
  std::lock_guard lock(error_mutex_);
  if (error_.empty()) error_ = std::move(why);
}

void FfmpegWriter::close() {
  if (!pipe_) return;
  const int status = close_pipe(pipe_);  // waits for ffmpeg to finish the file
  pipe_ = nullptr;
  const std::string messages = take_log(log_);
  if (status != 0 || failed_) {
    std::string why = "ffmpeg " + (status != 0 ? "failed (exit status " + std::to_string(status) + ")" : std::string("stopped")) +
                      " writing " + file_.string();
    if (lost_.load() > 0) why += "; the " + std::to_string(lost_.load()) + " frames after it stopped weren't written";
    if (!messages.empty()) why += ": " + messages;
    {
      std::lock_guard lock(error_mutex_);
      error_ = why;
    }
    failed_ = true;
    log_error("video", why);
  }
}

std::uint64_t FfmpegWriter::stored_bytes() const {
  std::error_code ec;
  const auto size = fs::file_size(file_, ec);
  return ec ? 0 : static_cast<std::uint64_t>(size);
}

std::string FfmpegWriter::error() const {
  std::lock_guard lock(error_mutex_);
  return error_;
}

// ---------------------------------------------------------------------------------------------
// FfmpegReader
// ---------------------------------------------------------------------------------------------

FfmpegReader::FfmpegReader(const fs::path& file, const fs::path& ffmpeg_path) : file_(file) {
  const fs::path ffmpeg = ffmpeg_path.empty() ? find_ffmpeg() : ffmpeg_path;
  if (ffmpeg.empty()) throw std::runtime_error("reading " + file.filename().string() + " needs ffmpeg. " + no_ffmpeg_message() + ".");
  if (!fs::exists(ffmpeg)) throw std::runtime_error("no ffmpeg at " + ffmpeg.string());
  if (!fs::exists(file)) throw std::runtime_error("no file " + file.string());
  log_ = temp_log();
  // Decoded to 8-bit gray, one PGM image after another: each says its own size.
  const std::string cmd = quote(ffmpeg.string()) + " -hide_banner -nostats -loglevel error -nostdin -i " +
                          quote(file.string()) +
                          " -map 0:v:0 -fps_mode passthrough -pix_fmt gray -f image2pipe -c:v pgm - 2>" + quote(log_.string());
  pipe_ = open_pipe(cmd, false);
  if (!pipe_) throw std::runtime_error("can't start ffmpeg (" + ffmpeg.string() + ")");
  std::setvbuf(pipe_, nullptr, _IOFBF, 1 << 20);
}

FfmpegReader::~FfmpegReader() {
  if (pipe_) {
    close_pipe(pipe_);  // ffmpeg stops when it can't write any more
    pipe_ = nullptr;
    take_log(log_);
  }
}

void FfmpegReader::finish() {
  if (!pipe_) return;
  const int status = close_pipe(pipe_);
  pipe_ = nullptr;
  const std::string messages = take_log(log_);
  if (status != 0) {
    throw std::runtime_error("ffmpeg couldn't read " + file_.string() + (messages.empty() ? "" : ": " + messages));
  }
}

bool FfmpegReader::next() {
  if (!pipe_) return false;
  int c = std::getc(pipe_);
  if (c == EOF) {
    finish();
    return false;
  }
  // "P5", the width, the height and the largest value, then one white-space character.
  auto number = [&]() -> long {
    int ch = std::getc(pipe_);
    while (ch != EOF && std::isspace(ch)) ch = std::getc(pipe_);
    long v = -1;
    while (ch != EOF && std::isdigit(ch)) {
      v = (v < 0 ? 0 : v * 10) + (ch - '0');
      if (v > 1000000) return -1;
      ch = std::getc(pipe_);
    }
    return v;  // the character after the digits (the single white space) is consumed
  };
  const bool magic = c == 'P' && std::getc(pipe_) == '5';
  const long w = magic ? number() : -1;
  const long h = magic ? number() : -1;
  const long maxval = magic ? number() : -1;
  if (w <= 0 || h <= 0 || maxval != 255) {
    finish();
    throw std::runtime_error("unexpected data from ffmpeg reading " + file_.string());
  }
  pixels_.resize(static_cast<std::size_t>(w) * static_cast<std::size_t>(h));
  if (std::fread(pixels_.data(), 1, pixels_.size(), pipe_) != pixels_.size()) {
    finish();
    throw std::runtime_error(file_.string() + ": a frame was cut short");
  }
  width_ = static_cast<int>(w);
  height_ = static_cast<int>(h);
  ++count_;
  return true;
}

// ---------------------------------------------------------------------------------------------
// Converting a session
// ---------------------------------------------------------------------------------------------

namespace {

/// One camera's row of _frames.tsv.
struct FrameRow {
  FrameInfo info;
  int width = 0;
  int height = 0;
};

std::vector<std::string> split_tabs(const std::string& line) {
  std::vector<std::string> out(1);
  for (char c : line) {
    if (c == '\t') {
      out.emplace_back();
    } else if (c != '\r') {
      out.back() += c;
    }
  }
  return out;
}

/// _frames.tsv's rows, per camera, in order. Columns are read by name.
std::map<int, std::vector<FrameRow>> read_frames_tsv(const fs::path& file) {
  std::map<int, std::vector<FrameRow>> out;
  std::ifstream in(file);
  std::string line;
  if (!in || !std::getline(in, line)) return out;
  std::map<std::string, std::size_t> col;
  const auto names = split_tabs(line);
  for (std::size_t i = 0; i < names.size(); ++i) col[names[i]] = i;
  if (!col.count("camera") || !col.count("frame_number")) return out;
  while (std::getline(in, line)) {
    if (line.empty()) continue;
    const auto cells = split_tabs(line);
    auto cell = [&](const char* name) -> const std::string* {
      const auto it = col.find(name);
      return it != col.end() && it->second < cells.size() ? &cells[it->second] : nullptr;
    };
    auto integer = [&](const char* name, long long def) {
      const std::string* s = cell(name);
      return s && !s->empty() ? std::strtoll(s->c_str(), nullptr, 10) : def;
    };
    auto real = [&](const char* name) {
      const std::string* s = cell(name);
      return s && !s->empty() ? std::strtod(s->c_str(), nullptr) : std::nan("");
    };
    FrameRow r;
    r.info.camera = static_cast<int>(integer("camera", 0));
    r.info.frame_number = static_cast<std::uint64_t>(std::strtoull(cell("frame_number")->c_str(), nullptr, 10));
    r.info.source_position = integer("source_position", -1);
    r.info.hw_timestamp = real("hw_timestamp");
    r.info.host_timestamp = real("host_time");
    r.info.roi = Rect{static_cast<int>(integer("roi_x", 0)), static_cast<int>(integer("roi_y", 0)),
                      static_cast<int>(integer("width", 0)), static_cast<int>(integer("height", 0))};
    r.info.lines = static_cast<std::int32_t>(integer("lines", -1));
    r.width = static_cast<int>(integer("width", 0));
    r.height = static_cast<int>(integer("height", 0));
    out[r.info.camera].push_back(r);
  }
  return out;
}

/// The frame rate from timestamps: the median interval, so dropped frames don't change it.
double rate_from(const std::vector<double>& t) {
  std::vector<double> d;
  for (std::size_t i = 1; i < t.size(); ++i) {
    const double dt = t[i] - t[i - 1];
    if (dt > 0.0 && std::isfinite(dt)) d.push_back(dt);
  }
  if (d.empty()) return 0.0;
  std::nth_element(d.begin(), d.begin() + static_cast<std::ptrdiff_t>(d.size() / 2), d.end());
  return 1.0 / d[d.size() / 2];
}

FrameRole role_from(const std::string& s) {
  for (FrameRole r : {FrameRole::Eye, FrameRole::Scene, FrameRole::Retina, FrameRole::Other, FrameRole::Face}) {
    if (s == to_string(r)) return r;
  }
  return FrameRole::Eye;
}

/// A camera's frames read in order, from any format.
class FrameStream {
 public:
  virtual ~FrameStream() = default;
  /// The next frame (valid until the next call), or null at the end.
  virtual const Frame* next() = 0;
  /// The video's size: the largest frame.
  [[nodiscard]] int width() const { return width_; }
  [[nodiscard]] int height() const { return height_; }

 protected:
  int width_ = 0;
  int height_ = 0;
};

class OividStream : public FrameStream {
 public:
  explicit OividStream(const fs::path& file) : reader_(file) {
    width_ = reader_.header().max_width;
    height_ = reader_.header().max_height;
    for (std::size_t i = 0; i < reader_.size(); ++i) {
      width_ = std::max(width_, reader_.record(i).width);
      height_ = std::max(height_, reader_.record(i).height);
    }
    if (width_ > 0 && height_ > 0) pool_ = std::make_unique<FramePool>(1, width_, height_);
  }
  const Frame* next() override {
    if (!pool_ || index_ >= reader_.size()) return nullptr;
    frame_.reset();
    frame_ = pool_->acquire();
    reader_.read(index_++, *frame_.writable());
    return frame_.get();
  }
  [[nodiscard]] const OividReader& reader() const { return reader_; }

 private:
  OividReader reader_;
  std::unique_ptr<FramePool> pool_;
  FrameRef frame_;
  std::size_t index_ = 0;
};

/// A standard video's frames, with their info from _frames.tsv (and cut back to each frame's own
/// size, which the video padded).
class FfmpegStream : public FrameStream {
 public:
  FfmpegStream(const fs::path& file, const fs::path& ffmpeg, const std::vector<FrameRow>* rows, int camera, FrameRole role)
      : reader_(file, ffmpeg), rows_(rows), camera_(camera), role_(role) {
    if (reader_.next()) {
      pending_ = true;
      width_ = reader_.width();
      height_ = reader_.height();
      pool_ = std::make_unique<FramePool>(1, width_, height_);
    }
  }
  const Frame* next() override {
    if (!pending_ && !reader_.next()) return nullptr;
    pending_ = false;
    if (reader_.width() != width_ || reader_.height() != height_) throw std::runtime_error("the video's frame size changes");
    const std::size_t i = index_++;
    FrameInfo info;
    info.frame_number = i;
    int w = width_;
    int h = height_;
    if (rows_ && i < rows_->size()) {
      const FrameRow& r = (*rows_)[i];
      info = r.info;
      if (r.width > 0 && r.width <= width_) w = r.width;
      if (r.height > 0 && r.height <= height_) h = r.height;
    }
    info.camera = camera_;
    info.role = role_;
    frame_.reset();
    frame_ = pool_->acquire();
    Frame& f = *frame_.writable();
    f.resize(w, h);
    for (int y = 0; y < h; ++y) {
      std::memcpy(f.mutable_row(y), reader_.pixels() + static_cast<std::size_t>(y) * static_cast<std::size_t>(width_),
                  static_cast<std::size_t>(w));
    }
    f.mutable_info() = info;
    return frame_.get();
  }

 private:
  FfmpegReader reader_;
  const std::vector<FrameRow>* rows_;
  int camera_;
  FrameRole role_;
  std::unique_ptr<FramePool> pool_;
  FrameRef frame_;
  std::size_t index_ = 0;
  bool pending_ = false;
};

std::string megabytes(const fs::path& file) {
  std::error_code ec;
  const auto size = fs::file_size(file, ec);
  char buf[32];
  std::snprintf(buf, sizeof buf, "%.1f MB", ec ? 0.0 : static_cast<double>(size) / 1e6);
  return buf;
}

const char* format_name(VideoFormat f) {
  switch (f) {
    case VideoFormat::Oivid: return ".oivid (zstd, lossless)";
    case VideoFormat::Mkv: return ".mkv (FFV1, lossless)";
    case VideoFormat::Mp4: return ".mp4 (H.264, lossy)";
  }
  return "";
}

}  // namespace

std::vector<ConvertedVideo> convert_session(const fs::path& folder, const ConvertOptions& opt) {
  auto say = [&](const std::string& s) {
    if (opt.log) opt.log(s);
  };
  const std::string name = session_name(folder);
  const auto rows_by_camera = read_frames_tsv(folder / (name + "_frames.tsv"));
  nlohmann::json side;
  {
    std::ifstream in(folder / (name + "_samples.json"));
    side = nlohmann::json::parse(in, nullptr, false);
    if (side.is_discarded()) side = nlohmann::json::object();
  }
  if (!side.contains("finished")) {
    say("note: " + name + " has no end in its sidecar: it is still being recorded, or was cut short");
  }
  std::vector<VideoFormat> targets;
  for (VideoFormat f : opt.to) {
    if (std::find(targets.begin(), targets.end(), f) == targets.end()) targets.push_back(f);
  }
  fs::path ffmpeg = opt.ffmpeg;
  auto need_ffmpeg = [&]() -> const fs::path& {
    if (ffmpeg.empty()) ffmpeg = find_ffmpeg();
    if (ffmpeg.empty()) throw std::runtime_error(no_ffmpeg_message() + ".");
    return ffmpeg;
  };

  std::vector<ConvertedVideo> done;
  for (int cam = 0; cam < kMaxCameras; ++cam) {
    const std::string stem = name + "_cam" + std::to_string(cam);
    std::optional<VideoFormat> from;
    for (VideoFormat f : {VideoFormat::Oivid, VideoFormat::Mkv, VideoFormat::Mp4}) {
      if (fs::exists(folder / (stem + video_extension(f)))) {
        from = f;
        break;
      }
    }
    if (!from) break;
    const fs::path source = folder / (stem + video_extension(*from));
    const auto rows_it = rows_by_camera.find(cam);
    const std::vector<FrameRow>* rows = rows_it != rows_by_camera.end() ? &rows_it->second : nullptr;
    FrameRole role = FrameRole::Eye;
    double sidecar_rate = 0.0;
    if (side.contains("source") && side["source"].contains("cameras") && side["source"]["cameras"].is_array() &&
        static_cast<int>(side["source"]["cameras"].size()) > cam) {
      const auto& c = side["source"]["cameras"][static_cast<std::size_t>(cam)];
      role = role_from(c.value("role", std::string("eye")));
      sidecar_rate = c.value("frame_rate", 0.0);
    }

    // The frame rate the video says (nominal): from the timestamps, else what the camera said.
    std::vector<double> hw;
    std::vector<double> host;
    if (rows) {
      for (const auto& r : *rows) {
        hw.push_back(r.info.hw_timestamp);
        host.push_back(r.info.host_timestamp);
      }
    } else if (*from == VideoFormat::Oivid) {
      OividReader r(source);
      for (std::size_t i = 0; i < r.size(); ++i) {
        hw.push_back(r.record(i).info.hw_timestamp);
        host.push_back(r.record(i).info.host_timestamp);
      }
    }
    double rate = rate_from(hw);
    if (!(rate > 0.0)) rate = rate_from(host);
    if (!(rate > 0.0)) rate = sidecar_rate;
    if (!(rate > 0.0)) rate = 30.0;

    // Frame i of every video is row i of this camera in _frames.tsv: check that the .oivid agrees.
    if (*from == VideoFormat::Oivid && rows) {
      OividReader r(source);
      const std::size_t common = std::min(r.size(), rows->size());
      for (std::size_t i = 0; i < common; ++i) {
        if (r.record(i).info.frame_number != (*rows)[i].info.frame_number) {
          throw std::runtime_error(source.filename().string() + ": frame " + std::to_string(i) + " is number " +
                                   std::to_string(r.record(i).info.frame_number) + " but row " + std::to_string(i) +
                                   " of camera " + std::to_string(cam) + " in _frames.tsv is number " +
                                   std::to_string((*rows)[i].info.frame_number));
        }
      }
      if (r.size() > rows->size()) {
        say("note: " + source.filename().string() + " has " + std::to_string(r.size() - rows->size()) +
            " frames more than _frames.tsv (the recording was cut short): their timing is only in the .oivid");
      } else if (rows->size() > r.size()) {
        say("note: _frames.tsv has " + std::to_string(rows->size() - r.size()) + " rows of camera " + std::to_string(cam) +
            " more than " + source.filename().string() + " has frames (the recording was cut short)");
      }
    }

    auto open = [&](const fs::path& file, VideoFormat f) -> std::unique_ptr<FrameStream> {
      if (f == VideoFormat::Oivid) return std::make_unique<OividStream>(file);
      return std::make_unique<FfmpegStream>(file, need_ffmpeg(), rows, cam, role);
    };

    for (VideoFormat to : targets) {
      ConvertedVideo result;
      result.camera = cam;
      result.from = *from;
      result.to = to;
      result.file = folder / (stem + video_extension(to));
      if (to == *from) {
        result.skipped = true;
        done.push_back(result);
        continue;
      }
      if (fs::exists(result.file) && !opt.overwrite) {
        say(result.file.filename().string() + " exists: kept (--overwrite replaces it)");
        result.skipped = true;
        done.push_back(result);
        continue;
      }
      if (*from == VideoFormat::Mp4) {
        say("note: converting from " + source.filename().string() + ", the only video of camera " + std::to_string(cam) +
            ": its frames are H.264's approximation of the originals");
      }
      say(source.filename().string() + " → " + result.file.filename().string() + "  " + format_name(to));
      const auto start = std::chrono::steady_clock::now();
      fs::path part = result.file;
      part += ".part";
      try {
        auto in = open(source, *from);
        if (in->width() <= 0 || in->height() <= 0) {
          say("  no frames: skipped");
          result.skipped = true;
          done.push_back(result);
          continue;
        }
        std::unique_ptr<FrameWriter> out;
        if (to == VideoFormat::Oivid) {
          out = std::make_unique<OividWriter>(part, OividHeader{cam, in->width(), in->height(), role}, 3);
        } else {
          FfmpegWriterOptions wo;
          wo.format = to;
          wo.width = in->width();
          wo.height = in->height();
          wo.frame_rate = rate;
          wo.ffmpeg = need_ffmpeg();
          wo.crf = opt.crf;
          wo.title = name + " camera " + std::to_string(cam);
          wo.comment = "OpenIris 2 (" + build_id() + "). Frame i of this video (from 0) is camera " + std::to_string(cam) +
                       "'s i-th row in " + name + "_frames.tsv, with its frame number and timestamps; this video's own "
                       "times are nominal.";
          out = std::make_unique<FfmpegWriter>(part, wo);
        }
        std::uint64_t n = 0;
        while (const Frame* f = in->next()) {
          out->write(*f);
          ++n;
        }
        out->close();
        if (!out->error().empty()) throw std::runtime_error(out->error());
        if (out->frames() != n) throw std::runtime_error("only " + std::to_string(out->frames()) + " of " + std::to_string(n) + " frames written");
        result.frames = n;
        if (rows && n != rows->size() && *from != VideoFormat::Oivid) {
          say("note: " + std::to_string(n) + " frames but " + std::to_string(rows->size()) + " rows of camera " +
              std::to_string(cam) + " in _frames.tsv");
        }

        if (opt.verify) {
          // Read both again, side by side.
          auto a = open(source, *from);
          auto b = open(part, to);
          std::uint64_t m = 0;
          double sum = 0.0;
          std::uint64_t pixels = 0;
          int worst = 0;
          for (;;) {
            const Frame* fa = a->next();
            const Frame* fb = b->next();
            if (!fa || !fb) {
              if (fa || fb) throw std::runtime_error("verification: the new video has " + std::string(fa ? "fewer" : "more") + " frames");
              break;
            }
            const int w = std::min(fa->width(), fb->width());
            const int h = std::min(fa->height(), fb->height());
            for (int y = 0; y < h; ++y) {
              const std::uint8_t* ra = fa->row(y);
              const std::uint8_t* rb = fb->row(y);
              for (int x = 0; x < w; ++x) {
                const int d = std::abs(static_cast<int>(ra[x]) - static_cast<int>(rb[x]));
                sum += d;
                worst = std::max(worst, d);
              }
            }
            pixels += static_cast<std::uint64_t>(w) * static_cast<std::uint64_t>(h);
            if (is_lossless(to) && worst > 0) {
              throw std::runtime_error("verification: frame " + std::to_string(m) + " differs from the original");
            }
            ++m;
          }
          if (m != n) throw std::runtime_error("verification: " + std::to_string(m) + " frames read back, " + std::to_string(n) + " written");
          char buf[160];
          if (is_lossless(to)) {
            std::snprintf(buf, sizeof buf, "  verified: %llu frames, every pixel the same", static_cast<unsigned long long>(m));
          } else {
            std::snprintf(buf, sizeof buf, "  verified: %llu frames; pixels differ by %.2f gray levels on average (largest %d)",
                          static_cast<unsigned long long>(m), pixels ? sum / static_cast<double>(pixels) : 0.0, worst);
          }
          say(buf);
          result.verified = true;
        }
      } catch (...) {
        std::error_code ec;
        fs::remove(part, ec);
        throw;
      }
      fs::rename(part, result.file);
      const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
      char buf[160];
      std::snprintf(buf, sizeof buf, "  %llu frames, %s, %.1f s", static_cast<unsigned long long>(result.frames),
                    megabytes(result.file).c_str(), seconds);
      say(buf);
      done.push_back(result);
    }
  }
  if (done.empty()) throw std::runtime_error("no camera videos in " + folder.string());
  return done;
}

}  // namespace oi
