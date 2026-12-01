#include "openiris/camera_video.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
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
    case VideoFormat::Avi: return "avi";
  }
  return "oivid";
}

std::optional<VideoFormat> parse_video_format(std::string_view text) {
  if (!text.empty() && text.front() == '.') text.remove_prefix(1);
  if (text == "oivid") return VideoFormat::Oivid;
  if (text == "mkv" || text == "ffv1") return VideoFormat::Mkv;
  if (text == "mp4" || text == "h264") return VideoFormat::Mp4;
  if (text == "avi" || text == "uncompressed") return VideoFormat::Avi;
  return std::nullopt;
}

const char* video_extension(VideoFormat format) {
  switch (format) {
    case VideoFormat::Oivid: return ".oivid";
    case VideoFormat::Mkv: return ".mkv";
    case VideoFormat::Mp4: return ".mp4";
    case VideoFormat::Avi: return ".avi";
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
    case VideoFormat::Avi:
      return "Uncompressed 8-bit gray AVI (.avi, OpenDML): one file per camera, lossless; frame i of a camera's video "
             "is that camera's i-th row in _frames.tsv, see docs/file-formats.md";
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
  // Decoded to 8-bit gray, one PGM image after another: each says its own size. An .avi's gray
  // palette is applied and one channel kept: ffmpeg's palette-to-gray conversion goes through a
  // luma formula that's off by one for some levels (and so does its palette-to-gbrp one, in ffmpeg 6.1:
  // through rgb24 the levels come back exactly).
  std::string ext = file.extension().string();
  std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  if (ext == ".part") {
    ext = file.stem().extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  }
  const std::string filter = ext == ".avi" ? " -vf format=rgb24,extractplanes=r" : "";
  const std::string cmd = quote(ffmpeg.string()) + " -hide_banner -nostats -loglevel error -nostdin -i " +
                          quote(file.string()) + " -map 0:v:0 -fps_mode passthrough" + filter +
                          " -pix_fmt gray -f image2pipe -c:v pgm - 2>" + quote(log_.string());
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
// Uncompressed AVI (OpenDML)
// ---------------------------------------------------------------------------------------------
//
//   RIFF 'AVI '                          the first part
//     LIST 'hdrl'
//       avih                             frames in the first part, the size, the rate
//       LIST 'strl'
//         strh 'vids'                    every frame (dwLength), the rate
//         strf                           BITMAPINFOHEADER, 8 bits, BI_RGB, then 256 grays
//         indx                           the super index: one entry per part's ix00
//       LIST 'odml' dmlh                 every frame
//     LIST 'INFO' ISFT INAM ICMT
//     LIST 'movi'
//       00db ... 00db                    the frames, rows bottom-up, each row a multiple of 4 bytes
//       ix00                             this part's index (OpenDML standard index)
//     idx1                               the first part's AVI 1.0 index, for older readers
//   RIFF 'AVIX'                          further parts, about 1 GiB each
//     LIST 'movi' 00db ... ix00

namespace {

constexpr std::size_t kAviIndexEntries = 16384;      // parts the super index has room for: 16 TiB
constexpr std::uint32_t kAviKeyframe = 0x10;         // AVIIF_KEYFRAME

std::uint32_t fourcc(const char* s) {
  return static_cast<std::uint32_t>(static_cast<std::uint8_t>(s[0])) |
         static_cast<std::uint32_t>(static_cast<std::uint8_t>(s[1])) << 8 |
         static_cast<std::uint32_t>(static_cast<std::uint8_t>(s[2])) << 16 |
         static_cast<std::uint32_t>(static_cast<std::uint8_t>(s[3])) << 24;
}

/// Little-endian bytes, appended.
struct Bytes {
  std::vector<std::uint8_t> b;
  void u8(std::uint8_t v) { b.push_back(v); }
  void u16(std::uint16_t v) {
    u8(static_cast<std::uint8_t>(v));
    u8(static_cast<std::uint8_t>(v >> 8));
  }
  void u32(std::uint32_t v) {
    u16(static_cast<std::uint16_t>(v));
    u16(static_cast<std::uint16_t>(v >> 16));
  }
  void u64(std::uint64_t v) {
    u32(static_cast<std::uint32_t>(v));
    u32(static_cast<std::uint32_t>(v >> 32));
  }
  void cc(const char* s) { u32(fourcc(s)); }
  void zeros(std::size_t n) { b.insert(b.end(), n, 0); }
  /// Starts a chunk; returns where its size goes (filled by end()).
  std::size_t begin(const char* id) {
    cc(id);
    u32(0);
    return b.size() - 4;
  }
  std::size_t begin_list(const char* type) {
    const std::size_t at = begin("LIST");
    cc(type);
    return at;
  }
  void end(std::size_t at) {
    if (b.size() % 2) u8(0);  // chunks are word aligned
    set32(at, static_cast<std::uint32_t>(b.size() - at - 4));
  }
  void set32(std::size_t at, std::uint32_t v) {
    for (int i = 0; i < 4; ++i) b[at + static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(v >> (8 * i));
  }
  [[nodiscard]] std::size_t size() const { return b.size(); }
};

std::uint32_t get32(const std::uint8_t* p) {
  return static_cast<std::uint32_t>(p[0]) | static_cast<std::uint32_t>(p[1]) << 8 |
         static_cast<std::uint32_t>(p[2]) << 16 | static_cast<std::uint32_t>(p[3]) << 24;
}
std::uint64_t get64(const std::uint8_t* p) { return get32(p) | static_cast<std::uint64_t>(get32(p + 4)) << 32; }

int seek64(std::FILE* f, std::uint64_t pos) {
#ifdef _WIN32
  return _fseeki64(f, static_cast<long long>(pos), SEEK_SET);
#else
  return fseeko(f, static_cast<off_t>(pos), SEEK_SET);
#endif
}

std::FILE* open_for_writing(const fs::path& file) {
#ifdef _WIN32
  return _wfopen(file.wstring().c_str(), L"wb");
#else
  return std::fopen(file.c_str(), "wb");
#endif
}

}  // namespace

AviWriter::AviWriter(const fs::path& file, const Options& o) : file_(file) {
  if (o.width <= 0 || o.height <= 0) throw std::invalid_argument("AviWriter: the video has no size");
  width_ = o.width;
  height_ = o.height;
  stride_ = (static_cast<std::size_t>(width_) + 3) / 4 * 4;
  // About 1 GiB a part, as ffmpeg and others write them: what every OpenDML reader takes.
  part_bytes_ = std::clamp<std::uint64_t>(o.part_bytes, 4096, 1ull << 30);
  const std::size_t image = stride_ * static_cast<std::size_t>(height_);
  if (image + 8 > 0x7fffffffu) throw std::invalid_argument("AviWriter: frames this large don't fit in AVI");
  chunk_.assign(8 + image, 0);
  std::memcpy(chunk_.data(), "00db", 4);
  for (int i = 0; i < 4; ++i) chunk_[4 + static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(image >> (8 * i));

  const double rate = o.frame_rate > 0.0 && std::isfinite(o.frame_rate) ? o.frame_rate : 30.0;
  std::uint32_t scale = 1;
  auto whole_rate = static_cast<std::uint32_t>(std::llround(rate));
  if (whole_rate < 1 || std::abs(rate - whole_rate) > 0.01 * rate) {
    scale = 1000;
    whole_rate = static_cast<std::uint32_t>(std::llround(rate * 1000.0));
  }
  const auto usec = static_cast<std::uint32_t>(std::llround(1e6 * scale / whole_rate));
  const auto image32 = static_cast<std::uint32_t>(image);

  out_ = open_for_writing(file);
  if (!out_) throw std::runtime_error("can't create " + file.string());
  std::setvbuf(out_, nullptr, _IOFBF, 1 << 20);

  Bytes h;
  h.begin("RIFF");  // its size is filled when the part ends
  h.cc("AVI ");
  const std::size_t hdrl = h.begin_list("hdrl");
  const std::size_t avih = h.begin("avih");
  h.u32(usec);
  h.u32(static_cast<std::uint32_t>(std::min<double>(4e9, static_cast<double>(image) * whole_rate / scale)));
  h.u32(0);
  h.u32(0x10 | 0x100 | 0x800);  // AVIF_HASINDEX | AVIF_ISINTERLEAVED | AVIF_TRUSTCKTYPE
  at_avih_frames_ = h.size();
  h.u32(0);  // frames in the first part
  h.u32(0);
  h.u32(1);  // streams
  h.u32(image32 + 8);
  h.u32(static_cast<std::uint32_t>(width_));
  h.u32(static_cast<std::uint32_t>(height_));
  h.zeros(16);
  h.end(avih);
  const std::size_t strl = h.begin_list("strl");
  const std::size_t strh = h.begin("strh");
  h.cc("vids");
  h.u32(0);  // no codec: uncompressed
  h.u32(0);
  h.u16(0);
  h.u16(0);
  h.u32(0);
  h.u32(scale);
  h.u32(whole_rate);
  h.u32(0);
  at_strh_length_ = h.size();
  h.u32(0);  // every frame
  h.u32(image32 + 8);
  h.u32(0xffffffffu);
  h.u32(0);
  h.u16(0);
  h.u16(0);
  h.u16(static_cast<std::uint16_t>(std::min(width_, 0xffff)));
  h.u16(static_cast<std::uint16_t>(std::min(height_, 0xffff)));
  h.end(strh);
  const std::size_t strf = h.begin("strf");
  h.u32(40);
  h.u32(static_cast<std::uint32_t>(width_));
  h.u32(static_cast<std::uint32_t>(height_));  // positive: rows bottom-up, as every reader expects
  h.u16(1);
  h.u16(8);
  h.u32(0);  // BI_RGB
  h.u32(image32);
  h.u32(0);
  h.u32(0);
  h.u32(256);
  h.u32(256);
  for (int g = 0; g < 256; ++g) {
    h.u8(static_cast<std::uint8_t>(g));
    h.u8(static_cast<std::uint8_t>(g));
    h.u8(static_cast<std::uint8_t>(g));
    h.u8(0);
  }
  h.end(strf);
  const std::size_t indx = h.begin("indx");
  h.u16(4);  // longs per entry
  h.u8(0);
  h.u8(0);  // AVI_INDEX_OF_INDEXES
  at_indx_ = h.size();
  h.u32(0);  // entries in use
  h.cc("00db");
  h.zeros(12);
  index_capacity_ = kAviIndexEntries;
  h.zeros(16 * index_capacity_);
  h.end(indx);
  h.end(strl);
  const std::size_t odml = h.begin_list("odml");
  const std::size_t dmlh = h.begin("dmlh");
  at_dmlh_frames_ = h.size();
  h.u32(0);
  h.zeros(244);
  h.end(dmlh);
  h.end(odml);
  h.end(hdrl);
  const std::size_t info = h.begin_list("INFO");
  auto text = [&](const char* id, const std::string& s) {
    if (s.empty()) return;
    const std::size_t at = h.begin(id);
    h.b.insert(h.b.end(), s.begin(), s.end());
    h.u8(0);
    h.end(at);
  };
  text("ISFT", "OpenIris 2 (" + build_id() + ")");
  text("INAM", o.title);
  text("ICMT", o.comment);
  h.end(info);
  riff_start_ = 0;
  movi_start_ = h.size();
  h.cc("LIST");
  h.u32(0);
  h.cc("movi");
  put(h.b.data(), h.b.size());
  open_part_ = true;
}

AviWriter::~AviWriter() {
  try {
    close();
  } catch (...) {
  }
}

void AviWriter::put(const void* data, std::size_t size) {
  if (size > 0 && std::fwrite(data, 1, size, out_) != size) {
    throw std::runtime_error("can't write " + file_.filename().string() + " (is the disk full?)");
  }
  pos_ += size;
}

void AviWriter::seek(std::uint64_t pos) {
  if (std::fflush(out_) != 0 || seek64(out_, pos) != 0) throw std::runtime_error("can't write " + file_.filename().string());
}

void AviWriter::patch32(std::uint64_t pos, std::uint32_t value) {
  seek(pos);
  std::uint8_t b[4];
  for (int i = 0; i < 4; ++i) b[i] = static_cast<std::uint8_t>(value >> (8 * i));
  if (std::fwrite(b, 1, 4, out_) != 4) throw std::runtime_error("can't write " + file_.filename().string());
}

void AviWriter::start_part() {
  riff_start_ = pos_;
  Bytes b;
  b.cc("RIFF");
  b.u32(0);
  b.cc("AVIX");
  b.cc("LIST");
  b.u32(0);
  b.cc("movi");
  put(b.b.data(), b.b.size());
  movi_start_ = riff_start_ + 12;
  open_part_ = true;
}

void AviWriter::finish_part() {
  if (!open_part_) return;
  open_part_ = false;
  const bool first = parts_.empty();
  if (parts_.size() >= index_capacity_) throw std::runtime_error(file_.filename().string() + " is as long as an AVI can be");
  // This part's standard index, at the end of its movi list.
  Bytes ix;
  ix.cc("ix00");
  ix.u32(static_cast<std::uint32_t>(24 + 8 * offsets_.size()));
  ix.u16(2);
  ix.u8(0);
  ix.u8(1);  // AVI_INDEX_OF_CHUNKS
  ix.u32(static_cast<std::uint32_t>(offsets_.size()));
  ix.cc("00db");
  ix.u64(riff_start_);
  ix.u32(0);
  const auto image = static_cast<std::uint32_t>(chunk_.size() - 8);
  for (std::uint32_t off : offsets_) {
    ix.u32(off);
    ix.u32(image);  // bit 31 clear: a key frame
  }
  Part part;
  part.ix_offset = pos_;
  part.ix_size = static_cast<std::uint32_t>(ix.size());
  part.frames = static_cast<std::uint32_t>(offsets_.size());
  put(ix.b.data(), ix.b.size());
  const std::uint64_t movi_end = pos_;
  if (first) {
    // The AVI 1.0 index, offsets from the movi list's type ('movi').
    Bytes idx;
    idx.cc("idx1");
    idx.u32(static_cast<std::uint32_t>(16 * offsets_.size()));
    for (std::uint32_t off : offsets_) {
      idx.cc("00db");
      idx.u32(kAviKeyframe);
      idx.u32(static_cast<std::uint32_t>(riff_start_ + off - 8 - (movi_start_ + 8)));
      idx.u32(image);
    }
    put(idx.b.data(), idx.b.size());
    first_part_frames_ = offsets_.size();
  }
  const std::uint64_t riff_end = pos_;
  parts_.push_back(part);
  offsets_.clear();
  patch32(movi_start_ + 4, static_cast<std::uint32_t>(movi_end - movi_start_ - 8));
  patch32(riff_start_ + 4, static_cast<std::uint32_t>(riff_end - riff_start_ - 8));
  update_headers();
  seek(pos_);
}

void AviWriter::update_headers() {
  const auto total = static_cast<std::uint32_t>(std::min<std::uint64_t>(frames_.load(), 0xffffffffu));
  patch32(at_avih_frames_, static_cast<std::uint32_t>(first_part_frames_));
  patch32(at_strh_length_, total);
  patch32(at_dmlh_frames_, total);
  patch32(at_indx_, static_cast<std::uint32_t>(parts_.size()));
  // Only the newest entry is new.
  const Part& p = parts_.back();
  Bytes e;
  e.u64(p.ix_offset);
  e.u32(p.ix_size);
  e.u32(p.frames);
  seek(at_indx_ + 4 + 4 + 12 + 16 * (parts_.size() - 1));
  if (std::fwrite(e.b.data(), 1, e.b.size(), out_) != e.b.size()) {
    throw std::runtime_error("can't write " + file_.filename().string());
  }
}

void AviWriter::write(const Frame& frame) { write(frame.data(), frame.width(), frame.height(), frame.stride()); }

void AviWriter::write(const std::uint8_t* pixels, int width, int height, int stride) {
  if (!out_) throw std::runtime_error(file_.filename().string() + " is closed");
  try {
    // The part's indexes (ix00, and idx1 in the first) are written at its end: keep room for them.
    const std::uint64_t index_bytes = 24 * (offsets_.size() + 1) + 64;
    if (!offsets_.empty() && pos_ + chunk_.size() + index_bytes - riff_start_ > part_bytes_) {
      finish_part();
      start_part();
    }
    // Rows bottom-up; a frame of another size at the top left, the rest black.
    const int w = std::min(width, width_);
    const int h = std::min(height, height_);
    std::uint8_t* image = chunk_.data() + 8;
    for (int y = 0; y < height_; ++y) {
      std::uint8_t* row = image + static_cast<std::size_t>(height_ - 1 - y) * stride_;
      if (y < h) {
        std::memcpy(row, pixels + static_cast<std::ptrdiff_t>(y) * stride, static_cast<std::size_t>(w));
        if (static_cast<std::size_t>(w) < stride_) std::memset(row + w, 0, stride_ - static_cast<std::size_t>(w));
      } else {
        std::memset(row, 0, stride_);
      }
    }
    offsets_.push_back(static_cast<std::uint32_t>(pos_ + 8 - riff_start_));
    put(chunk_.data(), chunk_.size());
  } catch (const std::exception& e) {
    std::lock_guard lock(error_mutex_);
    if (error_.empty()) error_ = e.what();
    throw;
  }
  frames_.fetch_add(1, std::memory_order_relaxed);
  raw_bytes_.fetch_add(static_cast<std::uint64_t>(width) * static_cast<std::uint64_t>(height), std::memory_order_relaxed);
  stored_bytes_.store(pos_, std::memory_order_relaxed);
}

void AviWriter::close() {
  if (!out_) return;
  std::string why;
  try {
    finish_part();
    if (std::fflush(out_) != 0) throw std::runtime_error("can't write " + file_.filename().string());
  } catch (const std::exception& e) {
    why = e.what();
  }
  std::fclose(out_);
  out_ = nullptr;
  stored_bytes_.store(pos_, std::memory_order_relaxed);
  if (!why.empty()) {
    std::lock_guard lock(error_mutex_);
    if (error_.empty()) error_ = why;
    log_error("video", why);
  }
}

std::string AviWriter::error() const {
  std::lock_guard lock(error_mutex_);
  return error_;
}

AviReader::AviReader(const fs::path& file) : file_(file), in_(file, std::ios::binary) {
  if (!in_) throw std::runtime_error("can't open " + file.string());
  in_.seekg(0, std::ios::end);
  const auto end = static_cast<std::uint64_t>(in_.tellg());
  auto read_at = [&](std::uint64_t pos, void* out, std::size_t n) {
    if (pos + n > end) return false;
    in_.clear();
    in_.seekg(static_cast<std::streamoff>(pos));
    return static_cast<bool>(in_.read(static_cast<char*>(out), static_cast<std::streamsize>(n)));
  };
  std::uint8_t head[12];
  if (!read_at(0, head, 12) || get32(head) != fourcc("RIFF") || get32(head + 8) != fourcc("AVI ")) {
    throw std::runtime_error(file.string() + " isn't an AVI file");
  }

  // A part's end. Its size may be missing (0) or past the end when the file was cut short: it
  // then runs to the end of the file.
  auto part_end = [&](std::uint64_t riff) {
    std::uint8_t b[8];
    if (!read_at(riff, b, 8)) return end;
    const std::uint32_t size = get32(b + 4);
    const std::uint64_t e = riff + 8 + size;
    return size == 0 || e > end ? end : e;
  };

  // The headers: the first video stream's format and super index, the first movi list, idx1.
  std::uint32_t image = 0;
  std::uint32_t video_id = fourcc("00db");
  std::vector<std::pair<std::uint64_t, std::uint32_t>> ix_chunks;  // from the super index
  std::uint64_t first_movi = 0;
  std::uint64_t idx1 = 0;
  int streams = 0;
  int video_stream = -1;
  std::function<void(std::uint64_t, std::uint64_t, int)> walk = [&](std::uint64_t pos, std::uint64_t stop, int depth) {
    while (pos + 8 <= stop) {
      std::uint8_t c[12];
      if (!read_at(pos, c, 8)) return;
      const std::uint32_t id = get32(c);
      const std::uint32_t size = get32(c + 4);
      const std::uint64_t data = pos + 8;
      const std::uint64_t next = data + size + (size & 1);
      if (id == fourcc("LIST")) {
        if (!read_at(data, c + 8, 4)) return;
        const std::uint32_t type = get32(c + 8);
        if (type == fourcc("movi")) {
          if (!first_movi) first_movi = pos;
          if (size == 0 || next > stop) return;  // cut short: the frames run to the end
        } else if (type == fourcc("strl")) {
          ++streams;
          if (depth < 4) walk(data + 4, std::min(data + size, stop), depth + 1);
        } else if (depth < 4) {
          walk(data + 4, std::min(data + size, stop), depth + 1);
        }
      } else if (id == fourcc("strh") && video_stream < 0) {
        std::uint8_t s[36];
        if (size >= 36 && read_at(data, s, 36) && get32(s) == fourcc("vids")) {
          video_stream = streams - 1;
          const std::uint32_t scale = get32(s + 20);
          const std::uint32_t r = get32(s + 24);
          if (scale > 0) rate_ = static_cast<double>(r) / scale;
          const char digits[3] = {static_cast<char>('0' + video_stream / 10), static_cast<char>('0' + video_stream % 10), 0};
          video_id = fourcc((std::string(digits) + "db").c_str());
        }
      } else if (id == fourcc("strf") && video_stream == streams - 1 && width_ == 0) {
        std::uint8_t b[40];
        if (size < 40 || !read_at(data, b, 40)) throw std::runtime_error(file.string() + ": no video format");
        width_ = static_cast<int>(get32(b + 4));
        const auto hgt = static_cast<std::int32_t>(get32(b + 8));
        height_ = hgt > 0 ? hgt : -hgt;
        const std::uint32_t bits = static_cast<std::uint32_t>(b[14]) | static_cast<std::uint32_t>(b[15]) << 8;
        const std::uint32_t compression = get32(b + 16);
        const bool gray = compression == fourcc("Y800") || compression == fourcc("GREY") || compression == fourcc("Y8  ");
        if (bits != 8 || (compression != 0 && !gray) || width_ <= 0 || height_ <= 0) {
          throw std::runtime_error(file.string() + ": not 8-bit uncompressed video (OpenIris reads the AVIs it writes; "
                                   "openiris2-convert reads others through ffmpeg)");
        }
        // DIBs (BI_RGB) are bottom-up unless the height is negative; YUV formats are top-down.
        bottom_up_ = compression == 0 && hgt > 0;
        stride_ = compression == 0 ? (static_cast<std::size_t>(width_) + 3) / 4 * 4 : static_cast<std::size_t>(width_);
        image = static_cast<std::uint32_t>(stride_ * static_cast<std::size_t>(height_));
      } else if (id == fourcc("indx") && video_stream == streams - 1 && ix_chunks.empty()) {
        std::uint8_t b[24];
        if (size >= 24 && read_at(data, b, 24) && b[3] == 0) {  // AVI_INDEX_OF_INDEXES
          const std::uint32_t n = get32(b + 4);
          std::vector<std::uint8_t> e(16 * static_cast<std::size_t>(n));
          if (n > 0 && 24 + e.size() <= size && read_at(data + 24, e.data(), e.size())) {
            for (std::uint32_t i = 0; i < n; ++i) ix_chunks.emplace_back(get64(&e[16 * i]), get32(&e[16 * i + 8]));
          }
        }
      } else if (id == fourcc("idx1") && depth == 0) {
        idx1 = pos;
      }
      pos = next;
    }
  };
  walk(12, part_end(0), 0);
  if (video_stream < 0 || width_ == 0) throw std::runtime_error(file.string() + ": no video stream");
  if (!first_movi) throw std::runtime_error(file.string() + ": no frames");
  // The stream's frames: "NNdb" (uncompressed) or "NNdc".
  const std::uint32_t video_dc = (video_id & 0xffffu) | (fourcc("00dc") & 0xffff0000u);
  auto is_frame = [&](std::uint32_t id) { return id == video_id || id == video_dc; };

  // Walks a movi list's chunks from `pos`: each frame's data, until `stop` or a chunk cut short.
  auto scan = [&](std::uint64_t pos, std::uint64_t stop) {
    std::uint8_t c[8];
    while (pos + 8 <= stop && read_at(pos, c, 8)) {
      const std::uint32_t id = get32(c);
      const std::uint32_t size = get32(c + 4);
      if (pos + 8 + size > end) break;  // the last frame, cut short
      if (id == fourcc("LIST")) {
        pos += 12;  // into a 'rec ' list
        continue;
      }
      if (is_frame(id) && size >= image) offsets_.push_back(pos + 8);
      pos += 8 + size + (size & 1);
    }
  };

  // The parts: the first, then each RIFF 'AVIX'. A part's frames from its ix00 when the super index
  // has it, else from idx1 (AVI 1.0), else by walking its chunks (the last part of a recording cut
  // short).
  std::uint64_t riff = 0;
  std::size_t next_ix = 0;
  bool first = true;
  while (riff + 12 <= end) {
    std::uint8_t b[12];
    if (!read_at(riff, b, 12) || get32(b) != fourcc("RIFF")) break;
    const std::uint64_t stop = part_end(riff);
    bool indexed = false;
    while (next_ix < ix_chunks.size() && ix_chunks[next_ix].first < riff) ++next_ix;
    if (next_ix < ix_chunks.size() && ix_chunks[next_ix].first < stop) {
      const auto [at, chunk_size] = ix_chunks[next_ix++];
      std::vector<std::uint8_t> ix(std::max<std::uint32_t>(chunk_size, 32));
      if (read_at(at, ix.data(), ix.size()) && ix[8 + 3] == 1) {  // AVI_INDEX_OF_CHUNKS
        const std::uint32_t n = get32(&ix[8 + 4]);
        const std::uint64_t base = get64(&ix[8 + 12]);
        const std::uint32_t per = static_cast<std::uint32_t>(ix[8]) * 4;  // bytes an entry
        if (per >= 8 && 32 + static_cast<std::uint64_t>(n) * per <= ix.size()) {
          for (std::uint32_t i = 0; i < n; ++i) {
            const std::uint32_t off = get32(&ix[32 + i * per]);
            const std::uint32_t size = get32(&ix[32 + i * per + 4]) & 0x7fffffffu;
            if (size >= image && base + off + image <= end) offsets_.push_back(base + off);
          }
          indexed = true;
        }
      }
    }
    if (!indexed && first && idx1 && ix_chunks.empty()) {
      // AVI 1.0: offsets from the movi list's type, or from the start of the file.
      std::uint8_t c[8];
      if (read_at(idx1, c, 8)) {
        const std::uint32_t n = get32(c + 4) / 16;
        std::vector<std::uint8_t> e(16 * static_cast<std::size_t>(n));
        if (read_at(idx1 + 8, e.data(), e.size())) {
          std::vector<std::uint64_t> found;
          for (std::uint32_t i = 0; i < n; ++i) {
            if (is_frame(get32(&e[16 * i])) && get32(&e[16 * i + 12]) >= image) found.push_back(get32(&e[16 * i + 8]));
          }
          std::uint64_t base = first_movi + 8;
          std::uint8_t probe[4];
          if (!found.empty() && !(read_at(base + found[0], probe, 4) && is_frame(get32(probe)))) base = 0;
          for (std::uint64_t f : found) offsets_.push_back(base + f + 8);
          indexed = !found.empty();
        }
      }
    }
    if (!indexed) scan((first ? first_movi : riff + 12) + 12, stop);
    first = false;
    if (stop >= end) break;
    riff = stop;
  }
  row_buffer_.resize(stride_ * static_cast<std::size_t>(height_));
}

void AviReader::read(std::size_t i, std::uint8_t* out) {
  in_.clear();
  in_.seekg(static_cast<std::streamoff>(offsets_.at(i)));
  if (!in_.read(reinterpret_cast<char*>(row_buffer_.data()), static_cast<std::streamsize>(row_buffer_.size()))) {
    throw std::runtime_error(file_.filename().string() + ": can't read frame " + std::to_string(i));
  }
  const auto w = static_cast<std::size_t>(width_);
  for (int y = 0; y < height_; ++y) {
    const int src = bottom_up_ ? height_ - 1 - y : y;
    std::memcpy(out + static_cast<std::size_t>(y) * w, row_buffer_.data() + static_cast<std::size_t>(src) * stride_, w);
  }
}

// ---------------------------------------------------------------------------------------------
// Converting a session
// ---------------------------------------------------------------------------------------------

namespace {

using FrameRow = RecordedFrameRow;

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

}  // namespace

std::map<int, std::vector<RecordedFrameRow>> read_frames_tsv(const fs::path& file) {
  std::map<int, std::vector<FrameRow>> out;
  std::ifstream in(file);
  std::string line;
  if (!in || !std::getline(in, line)) return out;
  std::map<std::string, std::size_t> col;
  const auto names = split_tabs(line);
  for (std::size_t i = 0; i < names.size(); ++i) col[names[i]] = i;
  for (const char* name : kFrameColumns) {
    if (std::string(name) == "time") continue;  // added by D556: the recordings before it have none
    if (!col.count(name)) throw std::runtime_error(file.string() + " has no column " + name + ": not a _frames.tsv of this format");
  }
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
    r.info.exposure_ms = real("exposure_ms");  // NaN, written or blank: the camera couldn't say
    r.info.gain_db = real("gain_db");
    r.width = static_cast<int>(integer("width", 0));
    r.height = static_cast<int>(integer("height", 0));
    const std::string* set = cell("set");
    r.set = set && !set->empty() ? static_cast<std::uint64_t>(std::strtoull(set->c_str(), nullptr, 10)) : RecordedFrameRow::kNoSet;
    r.info.time = real("time");  // NaN in a recording from before D556: the set time is then made from hw_timestamp again
    out[r.info.camera].push_back(r);
  }
  return out;
}

namespace {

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
    case VideoFormat::Avi: return ".avi (uncompressed, lossless)";
  }
  return "";
}

}  // namespace

std::vector<ConvertedVideo> convert_session(const fs::path& folder, const ConvertOptions& opt) {
  auto say = [&](const std::string& s) {
    if (opt.log) opt.log(s);
  };
  const std::string name = session_name(folder);
  nlohmann::json side = read_sidecar(folder);  // its version first
  const auto rows_by_camera = read_frames_tsv(folder / (name + "_frames.tsv"));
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
    for (VideoFormat f : {VideoFormat::Oivid, VideoFormat::Avi, VideoFormat::Mkv, VideoFormat::Mp4}) {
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
      // OividReader reads an .avi too, with each frame's info from _frames.tsv.
      if (f == VideoFormat::Oivid || f == VideoFormat::Avi) return std::make_unique<OividStream>(file);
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
        } else if (to == VideoFormat::Avi) {
          AviWriter::Options ao;
          ao.width = in->width();
          ao.height = in->height();
          ao.frame_rate = rate;
          ao.title = name + " camera " + std::to_string(cam);
          ao.comment = "OpenIris 2 (" + build_id() + "). Frame i of this video (from 0) is camera " + std::to_string(cam) +
                       "'s i-th row in " + name + "_frames.tsv, with its frame number and timestamps.";
          out = std::make_unique<AviWriter>(part, ao);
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
