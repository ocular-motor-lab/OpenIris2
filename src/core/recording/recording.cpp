#include "openiris/recording.hpp"
#include "openiris/version.hpp"
#include "openiris/model_files.hpp"
#include "openiris/plugin_loader.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <condition_variable>
#include <deque>
#include <cstring>
#include <ctime>
#include <functional>
#include <iomanip>
#include <map>
#include <mutex>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string_view>

#include <zstd.h>

#include "openiris/clock.hpp"
#include "openiris/families.hpp"
#include "openiris/log.hpp"
#include "openiris/play_together.hpp"
#include "openiris/rig.hpp"

namespace oi {

namespace fs = std::filesystem;

// ---------------------------------------------------------------------------------------------
// .oivid
// ---------------------------------------------------------------------------------------------

namespace {

// The learned model files in use (PLUGINS-SPEC 16.2): which weights made this data.
nlohmann::json model_files_json() {
  nlohmann::json out = nlohmann::json::array();
  for (const auto& f : model_files()) {
    out.push_back({{"component", f.component}, {"name", f.name}, {"version", f.version}, {"sha256", f.sha256},
                   {"file", f.file}, {"runtime", f.runtime}});
  }
  return out;
}

// The plugins that were there (PLUGINS-SPEC 17.7): what made this data, beyond the core's build.
nlohmann::json plugins_json() {
  nlohmann::json out = nlohmann::json::array();
  for (const auto& m : plugin_modules()) {
    if (m.status != "loaded" && m.status != "built in") continue;
    out.push_back({{"name", m.name},
                   {"version", m.version},
                   {"file", m.file.filename().string()},
                   {"built_with", m.core_build}});
  }
  return out;
}

constexpr char kOividMagic[8] = {'O', 'I', 'V', 'I', 'D', '0', '0', '1'};
constexpr std::uint32_t kOividVersion = 1;
constexpr std::uint32_t kCompressionZstd = 1;
constexpr std::uint32_t kRecordMagic = 0x314D5246;  // "FRM1"
constexpr std::size_t kHeaderSize = 64;
constexpr std::size_t kRecordHeaderSize = 4 + 8 + 8 + 8 + 8 + 16 + 8 + 4 + 4;

template <class T>
void put(std::uint8_t*& p, T v) {
  std::memcpy(p, &v, sizeof(T));
  p += sizeof(T);
}
template <class T>
T get(const std::uint8_t*& p) {
  T v;
  std::memcpy(&v, p, sizeof(T));
  p += sizeof(T);
  return v;
}

}  // namespace

OividWriter::OividWriter(const fs::path& file, const OividHeader& header, int compression_level)
    : out_(file, std::ios::binary | std::ios::trunc), level_(compression_level) {
  if (!out_) throw std::runtime_error("can't create " + file.string());
  std::uint8_t h[kHeaderSize] = {};
  std::uint8_t* p = h;
  std::memcpy(p, kOividMagic, 8);
  p += 8;
  put<std::uint32_t>(p, kOividVersion);
  put<std::uint32_t>(p, static_cast<std::uint32_t>(header.camera));
  put<std::uint32_t>(p, static_cast<std::uint32_t>(header.max_width));
  put<std::uint32_t>(p, static_cast<std::uint32_t>(header.max_height));
  put<std::uint32_t>(p, static_cast<std::uint32_t>(header.role));
  put<std::uint32_t>(p, kCompressionZstd);
  out_.write(reinterpret_cast<const char*>(h), kHeaderSize);
}

OividWriter::~OividWriter() {
  close();
  free_context(cctx_);
}

void OividWriter::write(const Frame& frame) {
  encode(frame, level_, cctx_, scratch_);
  append(scratch_);
}

void OividWriter::free_context(void* context) { ZSTD_freeCCtx(static_cast<ZSTD_CCtx*>(context)); }

void OividWriter::append(const Encoded& record) {
  out_.write(reinterpret_cast<const char*>(record.bytes.data()), static_cast<std::streamsize>(record.bytes.size()));
  // A stream that fails says nothing: without this a full disk would leave the file cut short, unnoticed.
  if (!out_) throw std::runtime_error("can't write a camera's frames (is the disk full?)");
  ++frames_;
  raw_bytes_ += record.raw;
  stored_bytes_ += record.bytes.size();
}

void OividWriter::encode(const Frame& frame, int level, void*& context, Encoded& out) {
  if (context == nullptr) context = ZSTD_createCCtx();
  auto* cctx = static_cast<ZSTD_CCtx*>(context);
  const std::size_t raw = static_cast<std::size_t>(frame.width()) * static_cast<std::size_t>(frame.height());
  const std::size_t bound = ZSTD_compressBound(raw);
  out.bytes.resize(kRecordHeaderSize + bound);
  std::uint8_t* dst = out.bytes.data() + kRecordHeaderSize;
  std::size_t size;
  if (frame.stride() == frame.width()) {
    size = ZSTD_compressCCtx(cctx, dst, bound, frame.data(), raw, level);
  } else {
    std::vector<std::uint8_t> packed(raw);
    for (int y = 0; y < frame.height(); ++y) {
      std::memcpy(packed.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(frame.width()), frame.row(y),
                  static_cast<std::size_t>(frame.width()));
    }
    size = ZSTD_compressCCtx(cctx, dst, bound, packed.data(), raw, level);
  }
  if (ZSTD_isError(size)) throw std::runtime_error(std::string("zstd: ") + ZSTD_getErrorName(size));
  out.bytes.resize(kRecordHeaderSize + size);
  out.raw = raw;
  const FrameInfo& i = frame.info();
  std::uint8_t* p = out.bytes.data();
  put<std::uint32_t>(p, kRecordMagic);
  put<std::uint64_t>(p, i.frame_number);
  put<double>(p, i.hw_timestamp);
  put<double>(p, i.host_timestamp);
  put<std::int64_t>(p, i.source_position);
  put<std::int32_t>(p, i.roi.x);
  put<std::int32_t>(p, i.roi.y);
  put<std::int32_t>(p, i.roi.width);
  put<std::int32_t>(p, i.roi.height);
  put<std::int32_t>(p, frame.width());
  put<std::int32_t>(p, frame.height());
  put<std::uint32_t>(p, static_cast<std::uint32_t>(size));
  put<std::uint32_t>(p, 0);
}

void OividWriter::close() {
  if (out_.is_open()) {
    out_.flush();
    out_.close();
  }
}

namespace {

/// The sidecar of the session folder a video is in, with its version checked (RecordingVersionError
/// when it is another); null when the video is not in a session folder.
nlohmann::json sidecar_beside(const fs::path& file) {
  try {
    return read_sidecar(file.parent_path());
  } catch (const RecordingVersionError&) {
    throw;
  } catch (const std::exception&) {
    return nlohmann::json();
  }
}

/// The camera number in a video's name: "<session>_cam<i>.avi" (or .avi.part).
int camera_of(const fs::path& file) {
  const std::string name = file.filename().string();
  const auto at = name.rfind("_cam");
  if (at == std::string::npos) return 0;
  return std::atoi(name.c_str() + at + 4);
}

}  // namespace

OividReader::OividReader(const fs::path& file) : file_(file), in_(file, std::ios::binary) {
  if (!in_) throw std::runtime_error("can't open " + file.string());
  std::uint8_t h[kHeaderSize];
  if (in_.read(reinterpret_cast<char*>(h), 4) && std::memcmp(h, "RIFF", 4) == 0) {
    // An uncompressed AVI: the pixels from the file, the rest from the session's files.
    in_.close();
    avi_ = std::make_unique<AviReader>(file);
    header_.camera = camera_of(file);
    header_.max_width = avi_->width();
    header_.max_height = avi_->height();
    const fs::path folder = file.parent_path();
    const nlohmann::json side = sidecar_beside(file);  // first: a recording of another version is refused, not guessed at
    std::vector<RecordedFrameRow> rows;
    try {
      const std::string name = session_name(folder);
      auto all = read_frames_tsv(folder / (name + "_frames.tsv"));
      rows = std::move(all[header_.camera]);
      if (side.is_object() && side.contains("source") && side["source"].contains("cameras") &&
          side["source"]["cameras"].is_array() && static_cast<int>(side["source"]["cameras"].size()) > header_.camera) {
        const std::string role = side["source"]["cameras"][static_cast<std::size_t>(header_.camera)].value("role", std::string("eye"));
        for (FrameRole r : {FrameRole::Eye, FrameRole::Scene, FrameRole::Retina, FrameRole::Other, FrameRole::Face}) {
          if (role == to_string(r)) header_.role = r;
        }
      }
    } catch (const std::exception&) {
      // Not in a session folder: frames numbered from 0, at the video's own rate.
    }
    const double rate = avi_->frame_rate() > 0 ? avi_->frame_rate() : 30.0;
    records_.reserve(avi_->size());
    for (std::size_t i = 0; i < avi_->size(); ++i) {
      OividRecord r;
      if (i < rows.size()) {
        r.info = rows[i].info;
        r.width = rows[i].width > 0 && rows[i].width <= header_.max_width ? rows[i].width : header_.max_width;
        r.height = rows[i].height > 0 && rows[i].height <= header_.max_height ? rows[i].height : header_.max_height;
      } else {
        // A frame _frames.tsv doesn't have (a recording cut short).
        r.info.frame_number = i == 0 ? 0 : records_.back().info.frame_number + 1;
        r.info.hw_timestamp = i == 0 ? 0.0 : records_.back().info.hw_timestamp + 1.0 / rate;
        r.info.host_timestamp = i == 0 ? 0.0 : records_.back().info.host_timestamp + 1.0 / rate;
        r.width = header_.max_width;
        r.height = header_.max_height;
      }
      r.info.camera = header_.camera;
      r.info.role = header_.role;
      records_.push_back(r);
    }
    buffer_.resize(static_cast<std::size_t>(header_.max_width) * static_cast<std::size_t>(header_.max_height));
    return;
  }
  in_.clear();
  in_.seekg(0);
  if (!in_.read(reinterpret_cast<char*>(h), kHeaderSize) || std::memcmp(h, kOividMagic, 8) != 0) {
    throw std::runtime_error(file.string() + " isn't an OpenIris frame file");
  }
  const std::uint8_t* p = h + 8;
  const auto version = get<std::uint32_t>(p);
  if (version != kOividVersion) throw std::runtime_error(file.string() + ": unsupported version");
  (void)sidecar_beside(file);  // in a session folder, _frames.tsv is read for this camera: the folder's version first
  header_.camera = static_cast<int>(get<std::uint32_t>(p));
  header_.max_width = static_cast<int>(get<std::uint32_t>(p));
  header_.max_height = static_cast<int>(get<std::uint32_t>(p));
  header_.role = static_cast<FrameRole>(get<std::uint32_t>(p));

  // Index the frames: read each record header and skip its pixels.
  in_.seekg(0, std::ios::end);
  const auto end = static_cast<std::uint64_t>(in_.tellg());
  std::uint64_t pos = kHeaderSize;
  std::uint8_t rh[kRecordHeaderSize];
  while (pos + kRecordHeaderSize <= end) {
    in_.seekg(static_cast<std::streamoff>(pos));
    if (!in_.read(reinterpret_cast<char*>(rh), kRecordHeaderSize)) break;
    const std::uint8_t* q = rh;
    if (get<std::uint32_t>(q) != kRecordMagic) break;
    OividRecord r;
    r.info.camera = header_.camera;
    r.info.role = header_.role;
    r.info.frame_number = get<std::uint64_t>(q);
    r.info.hw_timestamp = get<double>(q);
    r.info.host_timestamp = get<double>(q);
    r.info.source_position = get<std::int64_t>(q);
    r.info.roi.x = get<std::int32_t>(q);
    r.info.roi.y = get<std::int32_t>(q);
    r.info.roi.width = get<std::int32_t>(q);
    r.info.roi.height = get<std::int32_t>(q);
    r.width = get<std::int32_t>(q);
    r.height = get<std::int32_t>(q);
    r.compressed = get<std::uint32_t>(q);
    r.offset = pos + kRecordHeaderSize;
    if (r.offset + r.compressed > end) break;  // truncated last frame (crash): ignore it
    records_.push_back(r);
    pos = r.offset + r.compressed;
  }
  in_.clear();
  dctx_ = ZSTD_createDCtx();
}

OividReader::~OividReader() { ZSTD_freeDCtx(static_cast<ZSTD_DCtx*>(dctx_)); }

void OividReader::read_rows() {
  rows_read_ = true;
  try {
    const fs::path folder = file_.parent_path();
    auto all = read_frames_tsv(folder / (session_name(folder) + "_frames.tsv"));
    const auto mine = all.find(header_.camera);
    if (mine == all.end()) return;
    rows_.reserve(mine->second.size());
    for (const auto& r : mine->second) rows_.push_back({r.info.frame_number, r.info.lines, r.info.exposure_ms, r.info.gain_db, r.info.time});
  } catch (const std::exception&) {
    // Not in a session folder, or no _frames.tsv: the camera's lines, exposure and gain are not known.
  }
}

void OividReader::read(std::size_t i, Frame& frame) {
  const OividRecord& r = records_.at(i);
  if (avi_) {
    avi_->read(i, buffer_.data());
    frame.resize(r.width, r.height);
    const auto w = static_cast<std::size_t>(header_.max_width);
    for (int y = 0; y < r.height; ++y) {
      std::memcpy(frame.mutable_row(y), buffer_.data() + static_cast<std::size_t>(y) * w, static_cast<std::size_t>(r.width));
    }
    frame.mutable_info() = r.info;
    return;
  }
  buffer_.resize(r.compressed);
  in_.seekg(static_cast<std::streamoff>(r.offset));
  if (!in_.read(reinterpret_cast<char*>(buffer_.data()), r.compressed)) throw std::runtime_error("read error");
  frame.resize(r.width, r.height);
  const std::size_t raw = static_cast<std::size_t>(r.width) * static_cast<std::size_t>(r.height);
  const std::size_t n = ZSTD_decompressDCtx(static_cast<ZSTD_DCtx*>(dctx_), frame.mutable_data(), raw,
                                            buffer_.data(), buffer_.size());
  if (ZSTD_isError(n) || n != raw) throw std::runtime_error("corrupt frame in recording");
  frame.mutable_info() = r.info;
  // What the record doesn't hold: from the camera's row i, if it is this frame's (a recording cut
  // short, or a row lost, leaves the frame as the record says: no lines, exposure, gain or time unknown).
  if (!rows_read_) read_rows();
  if (i < rows_.size() && rows_[i].frame_number == r.info.frame_number) {
    FrameInfo& info = frame.mutable_info();
    info.lines = rows_[i].lines;
    info.exposure_ms = rows_[i].exposure_ms;
    info.gain_db = rows_[i].gain_db;
    info.time = rows_[i].time;
  }
}

// ---------------------------------------------------------------------------------------------
// Sample columns (PLUGINS-SPEC 3.8, 3.10): from the layout's field table and the record list
// ---------------------------------------------------------------------------------------------

namespace {

void append_number(std::string& out, double v, int decimals) {
  if (std::isnan(v)) {
    out += "NaN";
    return;
  }
  char buf[64];
  std::snprintf(buf, sizeof buf, "%.*f", decimals, v);
  out += buf;
}

void append_integer(std::string& out, long long v) {
  char buf[32];
  std::snprintf(buf, sizeof buf, "%lld", v);
  out += buf;
}

/// Decimals worth writing for a unit: a hundredth of a pixel is noise; microseconds matter. Stated in file-formats.md, not promised.
int decimals_for(const std::string& units) {
  if (units == "px") return 4;
  if (units == "px\u00b2" || units == "mm\u00b2") return 2;
  if (units == "deg") return 4;
  if (units == "mm" || units == "ms") return 3;
  if (units == "s") return 6;  // a microsecond
  return 6;
}

std::string clean_text(std::string s) {
  for (char& c : s) {
    if (c == '\t' || c == '\n' || c == '\r') c = ' ';
  }
  return s;
}

nlohmann::json conventions() {
  return {
      {"image_coordinates",
       "pixels of the frame the pipeline saw, which is the camera's turned clockwise by source.cameras[].rotation and then flipped left "
       "to right when its mirror is true (undo both to get to the sensor); x right, y down; the top-left pixel's center is (0, 0), so "
       "integers are pixel centers (OpenCV)"},
      {"angles_in_image", "degrees from +x toward +y (clockwise as displayed)"},
      {"head_frame", "right-handed; x forward, y to the subject's right, z down; mm"},
      {"quaternion_order", "w, x, y, z (w first), in the head frame"},
      {"euler_angles",
       "the plain conversion of the quaternion, about z, then y, then x (intrinsic ZYX), degrees: the right-hand rule is the "
       "subject's: yaw and horizontal + rightward, pitch and vertical + upward, roll and torsion + clockwise (right ear down)"},
      {"clocks",
       "host_time: the engine's own clock, in seconds since the program started (not since the recording began, not the time of "
       "day): the time of day is host_time_zero plus host_time. hw_timestamp: each camera's own clock, in seconds; "
       "source.cameras[].clock says what it measures. frame_number: the camera's own count of its frames (a hardware counter where it "
       "has one); source_position: where the frame is in the file that plays, -1 live"},
      {"units_and_signs",
       "each column's units and signs are in columns[]: signs is \"+ <the direction the value grows toward>\" (+ right, + up, + "
       "clockwise as the subject sees, + clockwise as displayed for an angle in an image) or \"none\" (a size, a count, a time, no direction)"},
      {"radial_shape",
       "pupil radius r(theta) at N equally spaced angles from the area centroid, theta from +x toward +y; "
       "NaN where the edge wasn't seen"},
      {"missing_values", "NaN"},
  };
}


/// The column name of a field path: "glints[1].position.x" -> "glints_2_position_x" (items from 1).
std::vector<std::string> path_parts(const std::string& path) {
  std::vector<std::string> parts;
  std::string cur;
  for (std::size_t i = 0; i <= path.size(); ++i) {
    const char c = i < path.size() ? path[i] : '.';
    if (c == '.') {
      if (!cur.empty()) parts.push_back(cur);
      cur.clear();
    } else {
      cur += c;
    }
  }
  return parts;
}

}  // namespace

std::string column_safe(const std::string& step) {
  // As every name made from an ID: without the core's `oi` (PLUGINS-SPEC 25.3).
  std::string s;
  for (char c : without_oi(step)) s += std::isalnum(static_cast<unsigned char>(c)) ? c : '_';
  return s;
}

std::string column_name(const OutputDef& output, int eye, const std::string& field_path, int view_rank) {
  // The ID's segments, without the oi/ library: pupil, center.
  std::vector<std::string> id;
  {
    std::string cur;
    for (std::size_t i = 0; i <= output.id.size(); ++i) {
      const char c = i < output.id.size() ? output.id[i] : '/';
      if (c == '/') {
        id.push_back(cur);
        cur.clear();
      } else {
        cur += c;
      }
    }
  }
  if (!id.empty() && id.front() == "oi") id.erase(id.begin());
  std::string name;
  auto add = [&](const std::string& part) {
    if (part.empty()) return;
    if (!name.empty()) name += '_';
    name += part;
  };
  if (eye >= 0) {
    add(to_string(static_cast<Eye>(eye)));
    if (view_rank > 0) add(std::to_string(view_rank + 1));
  }
  for (const auto& s : id) add(s);
  auto parts = path_parts(field_path);
  if (!parts.empty()) {
    // The first part is the field: left out when it repeats the facet or the family. A list
    // item keeps its number: glints[1] -> 2.
    std::string& first = parts.front();
    std::string item;
    if (const auto b = first.find('['); b != std::string::npos) {
      item = std::to_string(std::stoi(first.substr(b + 1)) + 1);
      first = first.substr(0, b);
    }
    const std::string facet = id.empty() ? "" : id.back();
    const std::string family = id.size() >= 2 ? id[id.size() - 2] : "";
    if (first != facet && first != family) add(first);
    add(item);
    for (std::size_t i = 1; i < parts.size(); ++i) {
      std::string p = parts[i];
      if (const auto b = p.find('['); b != std::string::npos) {
        add(p.substr(0, b));
        add(std::to_string(std::stoi(p.substr(b + 1)) + 1));
      } else {
        add(p);
      }
    }
  }
  return name;
}

bool record_list_names(const std::vector<std::string>& list, const std::string& output) {
  return std::find(list.begin(), list.end(), output) != list.end();
}

bool record_list_has(const std::vector<std::string>& list, const std::string& output) {
  for (const auto& p : list) {
    if (p == output) return true;
    if (!p.empty() && p.back() == '*' && output.compare(0, p.size() - 1, p, 0, p.size() - 1) == 0) return true;
    // "oi/glints/*": the family's own output too (oi/glints), when it has one.
    if (p.size() > 2 && p.compare(p.size() - 2, 2, "/*") == 0 && output == p.substr(0, p.size() - 2)) return true;
  }
  return false;
}

SampleTable::SampleTable(const SampleLayout& layout, const std::vector<std::string>& record_list,
                         const nlohmann::json& settings, bool view_corners) {
  // Timing: every recording has it.
  auto timing = [&](Kind kind, const char* name, const char* units, const char* description, int decimals = -1) {
    columns_.push_back({name, units, description, "", "", -1});
    columns_.back().decimals = decimals;
    Cell cell;
    cell.kind = kind;
    cells_.push_back(cell);
  };
  timing(Kind::FrameNumber, "frame_number", "",
         "The frame set's number, from 0 at the recording's first set: the camera frames whose `set` in `_frames.tsv` is `frame_number` "
         "are its frames. A set the live path skipped, or the recorder dropped, leaves a gap.");
  timing(Kind::Time, "time", "s",
         "The set's time, in seconds from the source's first set: the mean of its frames' `time` in `_frames.tsv`. Live cameras with "
         "clocks of their own have them mapped onto the engine's (the sidecar's source.cameras[].clock_map), so it runs at the "
         "computer's pace with the cameras' precision; other cameras give their own time less its value at the first set "
         "(source.cameras[].hw_timestamp_zero). The real time of the measurement; the sidecar's time_zero is the time of day at 0.", 6);
  timing(Kind::Latency, "latency", "s", "From the frames' arrival to the sample being published.", 6);

  // How many items a list, radial, vector or polygon has: as its size setting says (under its
  // producer's prefix), else all.
  auto size_in_use = [&](const FieldDef& f, const std::string& prefix) {
    int n = f.capacity;
    if (!f.size_setting.empty()) {
      n = f.size_default;
      const auto it = settings.find(prefix + f.size_setting);
      if (it != settings.end() && it->is_number()) n = it->get<int>();
    }
    return std::clamp(n, 0, f.capacity);
  };
  // A list with an item per light (by_light, the glints): while its producer's setting says the lights are known, the items an eye has are the rig's lights that
  // reach it (lights_reaching, from the rig's lights in the settings), numbered as the lights are; otherwise the setting that sizes it says how many, as for any list.
  const std::vector<RigLight> lights_of_rig = rig_lights(settings);
  std::array<std::optional<std::vector<int>>, kEyeCount> reaching;
  auto lights_of_eye = [&](int eye) -> const std::vector<int>& {
    auto& r = reaching.at(static_cast<std::size_t>(eye));
    if (!r) r = lights_reaching(lights_of_rig, eye);
    return *r;
  };
  // The lights an eye's list is made of, when it is by light and the lights are known (else empty: no light is known, the list is sized by its setting).
  auto lights_of_list = [&](const FieldDef& f, const std::string& prefix, int eye) -> const std::vector<int>* {
    if (f.by_light_setting.empty() || eye < 0 || eye >= kEyeCount) return nullptr;
    const auto it = settings.find(prefix + f.by_light_setting);
    if (it == settings.end() || !it->is_string() || it->get<std::string>() != f.by_light_value) return nullptr;
    const std::vector<int>& lights = lights_of_eye(eye);
    return lights.empty() ? nullptr : &lights;
  };
  auto item_in_use = [&](const FieldColumn& c, const std::string& prefix) {
    if (const auto* lights = lights_of_list(*c.list, prefix, c.eye)) return std::find(lights->begin(), lights->end(), c.item) != lights->end();
    return c.item < size_in_use(*c.list, prefix);
  };
  // The rank of a view among its eye's views (0: the first), for names when an eye has several.
  auto view_rank = [&](int view) {
    int rank = 0;
    for (int v = 0; v < view; ++v) rank += layout.view_eye(v) == layout.view_eye(view) ? 1 : 0;
    return rank;
  };
  auto describe = [&](const FieldColumn& c) {
    std::string d = c.output->name;
    if (!c.field) return d;
    d += ": " + c.field->name;
    // Which part of the field: the x of a point, a list's count.
    if (const auto dot = c.path.rfind('.'); dot != std::string::npos && c.path.substr(dot + 1) != c.field->id) {
      d += " (" + c.path.substr(dot + 1) + ")";
    }
    if (c.item >= 0) d += (c.list && lights_of_list(*c.list, layout.producer_prefixes().at(static_cast<std::size_t>(c.producer)), c.eye) ? ", light " : ", item ") + std::to_string(c.item + 1);
    if (!c.field->units.empty() && c.field->type == FieldType::Number) d += ", " + c.field->units;
    return d;
  };

  // When several steps produce an output (PLUGINS-SPEC 18.6): the first in the order they run
  // keeps the plain names, the others' columns name their step.
  auto named = [&](const std::string& name, const OutputDef& def, int producer) {
    const SampleLayout::Entry* first = layout.entry(def.index);
    if (producer < 0 || !first || first->producer == producer) return name;
    return name + "__" + column_safe(layout.producers().at(static_cast<std::size_t>(producer)));
  };
  for (const FieldColumn& c : layout.field_table()) {
    if (!record_list_has(record_list, c.output->id)) continue;
    const std::string& prefix = layout.producer_prefixes().at(static_cast<std::size_t>(c.producer));
    const int rank = c.output->scope == Scope::View ? view_rank(c.instance) : 0;
    Cell cell;
    cell.column = c;
    Column col{named(column_name(*c.output, c.eye, c.path, rank), *c.output, c.producer), c.units, describe(c),
               c.output->id, c.path, c.eye, layout.producers().at(static_cast<std::size_t>(c.producer)), c.ahead, c.signs};
    if (c.path == "status") {
      cell.kind = Kind::Status;
      cell.view = c.output->scope == Scope::View ? c.instance
                  : c.output->scope == Scope::Eye ? layout.view_of(static_cast<Eye>(c.instance))
                                                  : -1;
      col.description = c.output->name + ": status (good, no_pupil, blink, not_tracked…)";
      col.signs = "none";  // a word
    } else if (c.path == "quality") {
      if (c.output->quality.empty()) continue;
      cell.kind = Kind::Number;
      cell.decimals = 3;
      col.decimals = cell.decimals;
      col.description = c.output->name + ": quality. " + c.output->quality;
      col.signs = "none";  // a rating, 0 to 1
    } else {
      if (!c.field) continue;
      const FieldType t = c.field->type;
      if (t == FieldType::List) continue;  // its count: the items that aren't NaN, so no column (the metadata rule, #95)
      // A radial, a vector or a polygon is tens to hundreds of columns: only a list that names its output (a vector that
      // says it is small, the pupil shape's harmonics, goes with a wildcard).
      if ((t == FieldType::Radial || t == FieldType::Vector || t == FieldType::Polygon) && !c.field->small &&
          !record_list_names(record_list, c.output->id)) {
        continue;
      }
      if (c.list && !item_in_use(c, prefix)) continue;
      if (t == FieldType::Label) {
        cell.kind = Kind::Label;
      } else if (c.scalar == ScalarType::Int32) {
        cell.kind = Kind::Count;
      } else {
        cell.kind = Kind::Number;
        cell.decimals = decimals_for(c.units);
        col.decimals = cell.decimals;
      }
      if (c.length > 1) {
        // The values of a radial (the radii), a vector or a polygon (x, y of each point): numbered
        // columns up to the length in use, from 1, as a list's items are.
        const bool polygon = t == FieldType::Polygon;
        const int used = size_in_use(*c.field, prefix) * (polygon ? 2 : 1);
        const std::string base = t == FieldType::Radial ? c.path : c.path.substr(0, c.path.rfind('.'));
        for (int i = 0; i < used; ++i) {
          const std::string part = polygon ? "[" + std::to_string(i / 2) + "]." + (i % 2 == 0 ? "x" : "y")
                                           : "[" + std::to_string(i) + "]";
          Column each = col;
          each.name = named(column_name(*c.output, c.eye, base + part, rank), *c.output, c.producer);
          each.field = base + part;
          if (polygon) each.signs = c.field->sign_of(i % 2 == 0 ? "points.x" : "points.y");
          each.description = c.output->name + ": " + c.field->name + ", " +
                             (t == FieldType::Radial ? "radius " : t == FieldType::Vector ? "value " : "point ") +
                             std::to_string((polygon ? i / 2 : i) + 1) + (polygon ? (i % 2 == 0 ? " x" : " y") : "") +
                             (c.units.empty() ? "" : ", " + c.units);
          Cell element = cell;
          element.element = i;
          columns_.push_back(std::move(each));
          cells_.push_back(std::move(element));
        }
        continue;
      }
    }
    columns_.push_back(std::move(col));
    cells_.push_back(std::move(cell));
  }

  // The views' corners, when a stage gives the eyes' regions (a face stage's, PLUGINS-SPEC 4.1).
  if (view_corners && record_list_has(record_list, out::EyesRegions::kId)) {
    static constexpr const char* kCorner[] = {"top-left", "top-right", "bottom-right", "bottom-left"};
    for (int v = 0; v < layout.view_count(); ++v) {
      const int eye = index(layout.view_eye(v));
      const int rank = view_rank(v);
      for (int i = 0; i < 8; ++i) {
        const std::string part = std::string(i % 2 == 0 ? "x" : "y") + std::to_string(i / 2);
        std::string name = to_string(static_cast<Eye>(eye));
        if (rank > 0) name += "_" + std::to_string(rank + 1);
        columns_.push_back({name + "_view_" + part, "px",
                            std::string("Eye region corner ") + std::to_string(i / 2) + " (" + kCorner[i / 2] +
                                " of the eye image), pixels of the frame as turned, outer pixel edges; NaN unless a stage set it.",
                            out::EyesRegions::kId, part, eye, std::string(), -1, i % 2 == 0 ? "+ right" : "+ down", 2});
        Cell cell;
        cell.kind = Kind::ViewCorner;
        cell.view = v;
        cell.decimals = i;  // which coordinate
        cells_.push_back(cell);
      }
    }
  }

  for (const auto& c : columns_) json_keys_.push_back(nlohmann::json(c.name).dump() + ":");
}

SampleTable::Value SampleTable::value(std::size_t k, const SampleBlock& s) const {
  const SampleInfo& in = s.info;
  const Cell& c = cells_[k];
  Value v;
  auto integer = [&](double x) {
    v.type = Value::Type::Integer;
    v.number = x;
  };
  auto number = [&](double x, int decimals) {
    v.type = Value::Type::Number;
    v.number = x;
    v.decimals = decimals;
  };
  switch (c.kind) {
    case Kind::FrameNumber: integer(static_cast<double>(in.sequence - sequence_origin_.load(std::memory_order_relaxed))); break;
    case Kind::Time: number(in.time, 6); break;
    case Kind::Latency: number(in.times.latency(), 6); break;
    case Kind::Status: {
      v.type = Value::Type::Text;
      if (c.view >= 0 && !in.views[static_cast<std::size_t>(c.view)].tracked) {
        v.text = "not_tracked";
        v.number = kStatusNotTracked;
        break;
      }
      if (!s.ahead_there(c.column.ahead)) {  // a step that reads ahead hasn't added it yet
        v.text = to_string(Status::NotMeasured);
        v.number = 0;
        break;
      }
      const auto* h = reinterpret_cast<const SlotHeader*>(s.data() + c.column.offset);
      v.text = to_string(h->status);
      v.number = static_cast<double>(static_cast<std::uint8_t>(h->status));
      break;
    }
    case Kind::Number: number(read_number(s, c.column, c.element), c.decimals); break;
    case Kind::Count: integer(read_number(s, c.column)); break;
    case Kind::Label: {
      const double x = read_number(s, c.column);
      if (std::isnan(x) || x < 0) break;  // no label: empty
      const auto i = static_cast<std::size_t>(x);
      if (c.column.field && !c.column.field->values.empty()) {
        if (i < c.column.field->values.size()) {
          v.type = Value::Type::Text;
          v.text = c.column.field->values[i].c_str();
          v.number = x;
        }
      } else {
        integer(x);
      }
      break;
    }
    case Kind::ViewCorner: {
      const Corners& corners = in.views[static_cast<std::size_t>(c.view)].corners;
      number(corners.set ? corners.xy[static_cast<std::size_t>(c.decimals)] : kNaN, 2);
      break;
    }
  }
  return v;
}

void SampleTable::row(const SampleBlock& s, std::string& out) const {
  out.clear();
  for (std::size_t k = 0; k < cells_.size(); ++k) {
    if (k > 0) out += '\t';
    const Value v = value(k, s);
    switch (v.type) {
      case Value::Type::Number: append_number(out, v.number, v.decimals); break;
      case Value::Type::Integer: append_integer(out, static_cast<long long>(v.number)); break;
      case Value::Type::Text: out += v.text; break;
      case Value::Type::Empty: break;
    }
  }
}

void SampleTable::json(const SampleBlock& s, std::string& out) const {
  out.clear();
  out += '{';
  for (std::size_t k = 0; k < cells_.size(); ++k) {
    if (k > 0) out += ',';
    out += json_keys_[k];
    const Value v = value(k, s);
    switch (v.type) {
      case Value::Type::Number:
        if (std::isnan(v.number) || std::isinf(v.number)) {
          out += "null";
        } else {
          append_number(out, v.number, v.decimals);
        }
        break;
      case Value::Type::Integer: append_integer(out, static_cast<long long>(v.number)); break;
      case Value::Type::Text:
        out += '"';
        out += v.text;  // status names and label values: plain words
        out += '"';
        break;
      case Value::Type::Empty: out += "null"; break;
    }
  }
  out += '}';
}

void SampleTable::numbers(const SampleBlock& s, double* out) const {
  for (std::size_t k = 0; k < cells_.size(); ++k) out[k] = value(k, s).number;
}

void SampleTable::write(std::size_t k, double x, SampleBlock& s) const {
  const Cell& c = cells_.at(k);
  switch (c.kind) {
    case Kind::Status: {
      if (std::isnan(x)) return;
      write_number(s, c.column, 0, x == kStatusNotTracked ? static_cast<double>(Status::NotMeasured) : x);
      return;
    }
    case Kind::Number:
    case Kind::Count:
    case Kind::Label: write_number(s, c.column, c.element, x); return;
    default: return;
  }
}

const std::vector<std::string>& default_stream_outputs() {
  static const std::vector<std::string> outputs{"oi/pupil/center", "oi/pupil/size", "oi/eye/angles", "oi/head/angles"};
  return outputs;
}

// ---------------------------------------------------------------------------------------------
// Recorder
// ---------------------------------------------------------------------------------------------

// A camera's writer on a thread of its own: given one frame at a time, it writes it and says
// whether that worked.
struct Recorder::CameraWorker {
  std::thread thread;
  std::mutex mutex;
  std::condition_variable cv;
  const Frame* job = nullptr;  // the frame to write; null when done
  std::string error;           // why the last one failed
  bool quit = false;

  void run(FrameWriter& writer) {
    std::unique_lock lock(mutex);
    for (;;) {
      cv.wait(lock, [&] { return quit || job != nullptr; });
      if (job == nullptr) return;  // quit, nothing left
      const Frame* frame = job;
      lock.unlock();
      std::string why;
      try {
        writer.write(*frame);
      } catch (const std::exception& e) {
        why = e.what();
      } catch (...) {
        why = "unknown error";
      }
      lock.lock();
      error = std::move(why);
      job = nullptr;
      cv.notify_all();
    }
  }
  void give(const Frame& frame) {
    std::lock_guard lock(mutex);
    job = &frame;
    cv.notify_all();
  }
  /// Waits for the frame given; returns why it failed, or nothing.
  std::string wait() {
    std::unique_lock lock(mutex);
    cv.wait(lock, [&] { return job == nullptr; });
    return std::move(error);
  }
  void stop() {
    {
      std::lock_guard lock(mutex);
      quit = true;
      cv.notify_all();
    }
    if (thread.joinable()) thread.join();
  }
};

// The compressing pool: a frame set in flight, its frames compressed by any thread, written in
// order once all are.
struct Recorder::Pipeline {
  struct Set {
    FrameSet frames;  // each frame let go as soon as it's compressed: back to the cameras' pool
    int n = 0;
    std::vector<bool> present;
    std::vector<FrameInfo> info;
    std::vector<int> width, height;
    std::vector<OividWriter::Encoded> out;
    std::vector<std::string> errors;
    int left = 0;  // frames still to compress; guarded by mutex
  };
  struct Job {
    std::shared_ptr<Set> set;
    int camera = 0;
  };
  std::mutex mutex;
  std::condition_variable jobs_ready, set_done, room;
  std::deque<Job> jobs;
  std::deque<std::shared_ptr<Set>> in_flight;  // in the order they came
  std::size_t max_in_flight = 8;
  bool closing = false;
  std::vector<std::thread> encoders;
  std::thread writer;
};

Recorder::Recorder(RecorderConfig config, const FrameSource& source, const nlohmann::json& settings,
                   const nlohmann::json& extra)
    : config_(std::move(config)), frames_(config_.queue_frames), data_(kRecorderDataQueue) {
  if (!config_.layout) throw std::invalid_argument("Recorder: no sample layout");
  table_.emplace(*config_.layout, config_.outputs, settings, config_.view_corners);
  fs::create_directories(config_.folder);
  const auto base = config_.folder / config_.name;
  auto path = [&](const std::string& suffix) { return fs::path(base.string() + suffix); };

  samples_.open(path("_samples.tsv"));
  events_.open(path("_events.tsv"));
  log_ = std::make_unique<SessionLog>(path("_log.jsonl"));
  frames_tsv_.open(path("_frames.tsv"));
  if (!samples_ || !events_ || !log_->ok() || !frames_tsv_) throw std::runtime_error("can't create files in " + config_.folder.string());

  {
    std::string header;
    for (const auto& c : table_->columns()) {
      if (!header.empty()) header += '\t';
      header += c.name;
    }
    samples_ << header << '\n';
  }
  events_ << tab_header(kEventColumns);
  frames_tsv_ << tab_header(kFrameColumns);

  const auto cams = source.cameras();
  nlohmann::json cam_json = nlohmann::json::array();
  for (std::size_t i = 0; i < cams.size(); ++i) {
    // The camera's mounting (the rig's rotation, clockwise, then mirror, a flip left to right): the frames are turned and
    // flipped by them before anything sees them, so a position in a recording maps back to the sensor by undoing them
    // (SPEC 9.1). And what its hw_timestamp measures.
    const std::string rig = "rig.camera" + std::to_string(i) + ".";
    const auto rotation = settings.find(rig + "rotation");  // a choice: "0", "90", "180", "270"
    const auto mirror = settings.find(rig + "mirror");
    cam_json.push_back({{"index", i},
                        {"name", cams[i].name},
                        {"role", to_string(cams[i].role)},
                        {"width", cams[i].width},
                        {"height", cams[i].height},
                        {"frame_rate", cams[i].frame_rate},
                        {"rotation", rotation != settings.end() && rotation->is_string() ? std::atoi(rotation->get<std::string>().c_str()) : 0},
                        {"mirror", mirror != settings.end() && mirror->is_boolean() && mirror->get<bool>()},
                        {"clock", to_string(cams[i].clock)},
                        // The camera's raw hw_timestamp that is set time 0 (SPEC 9.5): known from the source's first set; filled in as
                        // the sidecar is written. A replay reads it, so it has the same times.
                        {"hw_timestamp_zero", nullptr}});
    if (config_.raw_video && config_.video_format == VideoFormat::Oivid) {
      OividHeader h;
      h.camera = static_cast<int>(i);
      h.max_width = cams[i].width;
      h.max_height = cams[i].height;
      h.role = cams[i].role;
      writers_.push_back(std::make_unique<OividWriter>(path("_cam" + std::to_string(i) + ".oivid"), h,
                                                       config_.compression_level));
    } else if (config_.raw_video && config_.video_format == VideoFormat::Avi) {
      AviWriter::Options o;
      o.width = cams[i].width;
      o.height = cams[i].height;
      o.frame_rate = cams[i].frame_rate;
      o.title = config_.name + " camera " + std::to_string(i);
      o.comment = "OpenIris 2 (" + build_id() + "). Frame i of this video (from 0) is camera " + std::to_string(i) +
                  "'s i-th row in " + config_.name + "_frames.tsv, with its frame number and timestamps.";
      writers_.push_back(std::make_unique<AviWriter>(path("_cam" + std::to_string(i) + ".avi"), o));
    } else if (config_.raw_video) {
      FfmpegWriterOptions o;
      o.format = config_.video_format;
      o.width = cams[i].width;
      o.height = cams[i].height;
      o.frame_rate = cams[i].frame_rate;
      o.ffmpeg = config_.ffmpeg;
      o.live = true;
      o.title = config_.name + " camera " + std::to_string(i);
      o.comment = "OpenIris 2 (" + build_id() + "). Frame i of this video (from 0) is camera " + std::to_string(i) +
                  "'s i-th row in " + config_.name + "_frames.tsv, with its frame number and timestamps.";
      writers_.push_back(std::make_unique<FfmpegWriter>(path("_cam" + std::to_string(i) + video_extension(o.format)), o));
    }
  }
  const auto mapping = config_.eyes ? *config_.eyes : source.eye_mapping();
  // Every view: each eye as each camera saw it (PLUGINS-SPEC 19.4), in the samples' view order.
  nlohmann::json views_json = nlohmann::json::array();
  for (const auto& v : config_.views.empty() ? source.views() : config_.views) {
    views_json.push_back({{"eye", v.both ? "both" : to_string(v.eye)},
                          {"camera", v.camera},
                          {"region", {v.region.x, v.region.y, v.region.width, v.region.height}}});
  }
  nlohmann::json eyes = nlohmann::json::object();
  for (Eye e : kEyes) {
    const auto& r = mapping[static_cast<std::size_t>(index(e))];
    eyes[to_string(e)] = {{"camera", r.camera},
                          {"region", {r.region.x, r.region.y, r.region.width, r.region.height}}};
  }
  const auto caps = source.capabilities();

  nlohmann::json columns = nlohmann::json::array();
  for (const auto& c : table_->columns()) {
    columns.push_back({{"name", c.name}, {"units", c.units}, {"signs", c.signs}, {"description", c.description}});
    if (c.decimals >= 0) columns.back()["decimals"] = c.decimals;  // the file is rounded to it (file-formats.md)
    if (!c.output.empty()) {
      columns.back()["output"] = c.output;
      columns.back()["field"] = c.field;
      if (!c.step.empty()) columns.back()["step"] = c.step;  // which step made it (PLUGINS-SPEC 18.8)
    }
    if (c.eye >= 0) columns.back()["eye"] = to_string(static_cast<Eye>(c.eye));
  }
  sidecar_ = {
      // The version of the folder's text files, once (docs/interfaces.md): a reader checks it first.
      {kRecordingVersionKey, kRecordingVersion},
      {"software", {{"name", "OpenIris 2"}, {"version", std::string(version())}, {"commit", std::string(git_commit())},
                    {"dirty", built_dirty()}, {"build", build_id()}}},
      {"model_files", model_files_json()},
      // The plugin modules loaded (PLUGINS-SPEC 17.7): each one's version and the core it was built for.
      {"plugins", plugins_json()},
      {"session", config_.name},
      // The time of day with its UTC offset: when recording started, and at host_time 0, so any sample's host_time is a time of day (SPEC 9.5).
      {"started", wall_clock_text(now())},
      {"host_time_zero", wall_clock_text(0.0)},
      // The time of day at set time 0 (the source's first set), which `time` in the samples file counts from; null until there is a set.
      {"time_zero", nullptr},
      {"conventions", conventions()},
      {"source",
       {{"name", source.id()},
        {"cameras", cam_json},
        {"eyes", eyes},
        {"views", views_json},
        {"capabilities", {{"seekable", caps.seekable}, {"hardware_timestamps", caps.hardware_timestamps}}}}},
      {"columns", columns},
      {"column_names",
       "eye, output ID without oi/, field path; a field named like its facet or family left out; list items from 1 "
       "(PLUGINS-SPEC 3.10)"},
      {"settings", settings},
      {"files",
       {{"samples", config_.name + "_samples.tsv"},
        {"events", config_.name + "_events.tsv"},
        {"log", config_.name + "_log.jsonl"},
        {"frames", config_.name + "_frames.tsv"},
        {"raw_video_format", video_format_description(config_.video_format)}}},
  };
  sidecar_["record"] = {{"outputs", config_.outputs}};
  // The definition of every output recorded, with where its fields are, so the files read without
  // the modules that made them (PLUGINS-SPEC 18.10).
  {
    nlohmann::json defs = nlohmann::json::array();
    std::vector<const OutputDef*> seen;
    for (const auto& e : config_.layout->entries()) {
      if (!record_list_has(config_.outputs, e.def->id) || std::find(seen.begin(), seen.end(), e.def) != seen.end()) continue;
      seen.push_back(e.def);
      defs.push_back(output_def_json(*e.def));
    }
    sidecar_["outputs"] = defs;
  }
  for (const auto& [k, v] : extra.items()) sidecar_[k] = v;
  write_sidecar(false);

  bool all_oivid = !writers_.empty();
  for (const auto& w : writers_) all_oivid = all_oivid && dynamic_cast<OividWriter*>(w.get()) != nullptr;
  if (all_oivid) {
    // Two compressing threads per camera, at most half the computer's cores (the other half for the
    // cameras, tracking and the interface), at least two.
    const unsigned cores = std::max(2u, std::thread::hardware_concurrency());
    const std::size_t n = std::clamp<std::size_t>(2 * writers_.size(), 2, std::max<std::size_t>(2, cores / 2));
    pipeline_ = std::make_unique<Pipeline>();
    pipeline_->max_in_flight = 4 * n;
    for (std::size_t i = 0; i < n; ++i) {
      pipeline_->encoders.emplace_back([this, i] {
        configure_current_thread("oi-record-zstd" + std::to_string(i), ThreadPriority::High);
        pipeline_encode();
      });
    }
    pipeline_->writer = std::thread([this] {
      configure_current_thread("oi-record-write", ThreadPriority::High);
      pipeline_write();
    });
  } else {
    for (std::size_t c = 1; c < writers_.size(); ++c) {
      auto w = std::make_unique<CameraWorker>();
      CameraWorker* worker = w.get();
      FrameWriter* writer = writers_[c].get();
      w->thread = std::thread([worker, writer, c] {
        configure_current_thread("oi-record-cam" + std::to_string(c), ThreadPriority::High);
        worker->run(*writer);
      });
      camera_workers_.push_back(std::move(w));
    }
  }
  video_thread_ = std::thread([this] { video_loop(); });
  data_thread_ = std::thread([this] { data_loop(); });
}



void Recorder::pipeline_dispatch() {
  Pipeline& p = *pipeline_;
  while (auto set = frames_.pop()) {
    if (video_failed_.load(std::memory_order_relaxed)) {
      if (!set->lone) dropped_.fetch_add(1, std::memory_order_relaxed);
      continue;
    }
    auto s = std::make_shared<Pipeline::Set>();
    s->n = std::min(set->camera_count, static_cast<int>(writers_.size()));
    s->present.assign(static_cast<std::size_t>(s->n), false);
    s->info.resize(static_cast<std::size_t>(s->n));
    s->width.assign(static_cast<std::size_t>(s->n), 0);
    s->height.assign(static_cast<std::size_t>(s->n), 0);
    s->out.resize(static_cast<std::size_t>(s->n));
    s->errors.resize(static_cast<std::size_t>(s->n));
    for (int c = 0; c < s->n; ++c) {
      const FrameRef& f = set->frame(c);
      if (!f) continue;
      const auto k = static_cast<std::size_t>(c);
      s->present[k] = true;
      s->info[k] = f->info();
      s->width[k] = f->width();
      s->height[k] = f->height();
      ++s->left;
    }
    s->frames = std::move(*set);
    std::unique_lock lock(p.mutex);
    p.room.wait(lock, [&] { return p.in_flight.size() < p.max_in_flight; });
    p.in_flight.push_back(s);
    for (int c = 0; c < s->n; ++c) {
      if (s->present[static_cast<std::size_t>(c)]) p.jobs.push_back({s, c});
    }
    p.jobs_ready.notify_all();
    p.set_done.notify_all();  // a set without frames is done already
  }
  std::lock_guard lock(p.mutex);
  p.closing = true;
  p.jobs_ready.notify_all();
  p.set_done.notify_all();
}

void Recorder::pipeline_encode() {
  Pipeline& p = *pipeline_;
  void* context = nullptr;
  const int level = static_cast<OividWriter*>(writers_[0].get())->level();
  for (;;) {
    Pipeline::Job job;
    {
      std::unique_lock lock(p.mutex);
      p.jobs_ready.wait(lock, [&] { return p.closing || !p.jobs.empty(); });
      if (p.jobs.empty()) break;  // closing, nothing left
      job = std::move(p.jobs.front());
      p.jobs.pop_front();
    }
    const auto k = static_cast<std::size_t>(job.camera);
    try {
      OividWriter::encode(*job.set->frames.frame(job.camera), level, context, job.set->out[k]);
    } catch (const std::exception& e) {
      job.set->errors[k] = e.what();
    }
    job.set->frames.frames[k] = FrameRef();  // back to the pool now
    std::lock_guard lock(p.mutex);
    if (--job.set->left == 0) p.set_done.notify_all();
  }
  OividWriter::free_context(context);
}

void Recorder::pipeline_write() {
  Pipeline& p = *pipeline_;
  for (;;) {
    std::shared_ptr<Pipeline::Set> s;
    {
      std::unique_lock lock(p.mutex);
      p.set_done.wait(lock, [&] { return (!p.in_flight.empty() && p.in_flight.front()->left == 0) || (p.closing && p.in_flight.empty()); });
      if (p.in_flight.empty()) break;  // closing, all written
      s = std::move(p.in_flight.front());
      p.in_flight.pop_front();
      p.room.notify_all();
    }
    if (video_failed_.load(std::memory_order_relaxed)) {
      if (!s->frames.lone) dropped_.fetch_add(1, std::memory_order_relaxed);
      continue;
    }
    std::string error;
    for (int c = 0; c < s->n && error.empty(); ++c) {
      const auto k = static_cast<std::size_t>(c);
      if (!s->present[k]) continue;
      if (!s->errors[k].empty()) {
        error = "camera " + std::to_string(c) + ": " + s->errors[k];
        break;
      }
      try {
        static_cast<OividWriter*>(writers_[k].get())->append(s->out[k]);
      } catch (const std::exception& e) {
        error = "camera " + std::to_string(c) + ": " + e.what();
      }
    }
    if (!error.empty()) {
      video_failed_.store(true, std::memory_order_relaxed);
      if (!s->frames.lone) dropped_.fetch_add(1, std::memory_order_relaxed);
      log(LogLevel::Error, "recording",
          "the camera videos can't be written, so no more frames are recorded (samples and events still are): " + error);
      continue;
    }
    for (int c = 0; c < s->n; ++c) {
      const auto k = static_cast<std::size_t>(c);
      if (s->present[k]) write_frame_lines(c, s->info[k], s->width[k], s->height[k], set_number(s->frames));
    }
    if (!s->frames.lone) written_.fetch_add(1, std::memory_order_relaxed);  // a lone frame is no set
  }
}

void Recorder::write_frame_lines(int camera, const FrameInfo& i, int width, int height, std::uint64_t set) {
  // What the camera used for the frame, `NaN` where it can't say (as the samples file writes a missing value).
  auto number = [](char* out, std::size_t size, double v) {
    if (std::isnan(v)) std::snprintf(out, size, "NaN");
    else std::snprintf(out, size, "%.6f", v);
  };
  char exposure[32], gain[32], time[32], set_text[32] = "";
  number(exposure, sizeof exposure, i.exposure_ms);
  number(gain, sizeof gain, i.gain_db);
  number(time, sizeof time, i.time);
  if (set != kNoSet) std::snprintf(set_text, sizeof set_text, "%llu", static_cast<unsigned long long>(set));  // a lone frame: empty
  char buf[384];
  std::snprintf(buf, sizeof buf, "%d\t%llu\t%lld\t%.6f\t%.6f\t%d\t%d\t%d\t%d\t%d\t%s\t%s\t%s\t%s\n", camera,
                static_cast<unsigned long long>(i.frame_number), static_cast<long long>(i.source_position),
                i.hw_timestamp, i.host_timestamp, i.roi.x, i.roi.y, width, height, static_cast<int>(i.lines), exposure, gain,
                set_text, time);
  frames_tsv_ << buf;
}


Recorder::~Recorder() { close(); }

std::uint64_t Recorder::set_number(const FrameSet& set) const {
  // The set's place in what this recording was given: its sequence less the first set's (the samples' and events' frame_number).
  if (set.lone) return kNoSet;
  return set.sequence - first_sequence_.load(std::memory_order_acquire);
}

void Recorder::push_lone(const FrameRef& frame, int camera_count) {
  if (!frame || first_sequence_.load(std::memory_order_acquire) == ~std::uint64_t{0} || writers_.empty()) return;
  const int c = frame->info().camera;
  if (c < 0 || c >= kMaxCameras) return;
  FrameSet lone;
  lone.lone = true;
  lone.camera_count = camera_count;
  lone.frames[static_cast<std::size_t>(c)] = frame;
  (void)frames_.try_push(lone);  // not a frame set: neither queued nor dropped as one
}

void Recorder::push(const FrameSet& set) {
  // Only the sync thread gives frame sets. It gives one before handing it to the live path, so
  // the live path sees this before it gives that set's sample.
  if (first_sequence_.load(std::memory_order_relaxed) == ~std::uint64_t{0}) {
    first_sequence_.store(set.sequence, std::memory_order_release);
    table_->set_sequence_origin(set.sequence);
    if (log_) log_->set_frame_origin(set.sequence);
    write_sidecar(false);  // the run's zero is known now: the sidecar says it, in case the recording is not stopped cleanly
  }
  if (writers_.empty()) return;
  if (frames_.try_push(set)) {
    queued_.fetch_add(1, std::memory_order_relaxed);
  } else {
    dropped_.fetch_add(1, std::memory_order_relaxed);
  }
}

void Recorder::push(SampleRef sample) {
  // A frame set the live path took before recording started: its frames aren't in the recording,
  // so its row would be one that reprocessing can't make again.
  if (!sample || sample->info.sequence < first_sequence_.load(std::memory_order_acquire)) return;
  DataItem item;
  item.sample = std::move(sample);
  push_item(std::move(item));
}

void Recorder::push_event(const Event& event) {
  if (!record_list_has(config_.outputs, event.type)) return;
  DataItem item;
  item.is_event = true;
  item.event = event;
  push_item(std::move(item));
}

void Recorder::count_losses(const Event& event) {
  if (event.source == "frames" && event.data.is_object()) {
    std::lock_guard lock(losses_mutex_);
    for (const auto& [cause, n] : event.data.items()) {
      if (n.is_number_integer() && n.get<std::int64_t>() >= 0) {
        losses_[cause] = losses_.value(cause, std::uint64_t{0}) + n.get<std::uint64_t>();
      }
    }
  }
}

void Recorder::push_item(DataItem item) {
  const bool queued = config_.wait_for_room ? data_.push(std::move(item)) : data_.try_push(std::move(item));
  if (!queued) data_dropped_.fetch_add(1, std::memory_order_relaxed);
}

void Recorder::video_loop() {
  configure_current_thread("oi-record-video", ThreadPriority::High);
  if (pipeline_) {
    pipeline_dispatch();
    return;
  }
  while (auto set = frames_.pop()) {
    // Once the videos can't be written, the sets are only counted, so the frames go back to the
    // cameras at once and tracking goes on; the log and the sidecar say what happened.
    if (video_failed_.load(std::memory_order_relaxed)) {
      if (!set->lone) dropped_.fetch_add(1, std::memory_order_relaxed);
      continue;
    }
    const int n = std::min(set->camera_count, static_cast<int>(writers_.size()));
    // Cameras 1, 2... on their own threads, camera 0 here, at the same time.
    for (int c = 1; c < n; ++c) {
      if (const FrameRef& f = set->frame(c)) camera_workers_[static_cast<std::size_t>(c - 1)]->give(*f);
    }
    std::string error;
    if (n > 0 && set->frame(0)) {
      try {
        writers_[0]->write(*set->frame(0));
      } catch (const std::exception& e) {
        error = e.what();
      } catch (...) {
        error = "unknown error";
      }
    }
    for (int c = 1; c < n; ++c) {
      if (!set->frame(c)) continue;
      std::string e = camera_workers_[static_cast<std::size_t>(c - 1)]->wait();
      if (error.empty() && !e.empty()) error = "camera " + std::to_string(c) + ": " + e;
    }
    if (!error.empty()) {
      video_failed_.store(true, std::memory_order_relaxed);
      if (!set->lone) dropped_.fetch_add(1, std::memory_order_relaxed);
      log(LogLevel::Error, "recording",
          "the camera videos can't be written, so no more frames are recorded (samples and events still are): " + error);
      continue;
    }
    for (int c = 0; c < n; ++c) {
      const FrameRef& f = set->frame(c);
      if (f) write_frame_lines(c, f->info(), f->width(), f->height(), set_number(*set));
    }
    if (!set->lone) written_.fetch_add(1, std::memory_order_relaxed);  // a lone frame is no set
  }
}

void Recorder::data_loop() {
  configure_current_thread("oi-record-data", ThreadPriority::Normal);
  std::string row;
  while (auto item = data_.pop()) {
    if (item->is_event) {
      const Event& e = item->event;
      char buf[96];
      // `time` is the set time, `frame_number` the frame set's number counted from the recording's first (as the samples'; 0 before it).
      const std::uint64_t origin = first_sequence_.load(std::memory_order_acquire);
      const std::uint64_t set = e.frame_number >= origin ? e.frame_number - origin : 0;
      char when[32];
      if (std::isnan(e.time)) std::snprintf(when, sizeof when, "NaN");
      else std::snprintf(when, sizeof when, "%.6f", e.time);
      std::snprintf(buf, sizeof buf, "%.6f\t%s\t%llu\t", e.host_time, when, static_cast<unsigned long long>(set));
      events_ << buf << clean_text(e.source) << '\t' << clean_text(e.type) << '\t' << clean_text(e.message) << '\t'
              << (e.data.is_null() ? std::string() : clean_text(e.data.dump())) << '\n';
      events_written_.fetch_add(1, std::memory_order_relaxed);
      continue;
    }
    if (!item->sample) continue;
    const SampleBlock& s = *item->sample;
    table_->row(s, row);
    samples_ << row << '\n';
    item->sample.reset();  // back to the live path's pool now, not when the slot is reused
    samples_written_.fetch_add(1, std::memory_order_relaxed);
  }
}

void Recorder::close() {
  if (closed_) return;
  closed_ = true;
  frames_.close();
  data_.close();
  if (video_thread_.joinable()) video_thread_.join();
  for (auto& w : camera_workers_) w->stop();  // after the video thread: it waits for them
  if (pipeline_) {
    // The video thread has handed out everything and said it's closing: the encoders finish what's
    // left, the writer writes it in order.
    for (auto& t : pipeline_->encoders) {
      if (t.joinable()) t.join();
    }
    if (pipeline_->writer.joinable()) pipeline_->writer.join();
  }
  if (data_thread_.joinable()) data_thread_.join();
  for (auto& w : writers_) {
    try {
      w->close();
    } catch (const std::exception& e) {
      log(LogLevel::Error, "recording", std::string("closing a camera video: ") + e.what());
    }
  }
  samples_.close();
  events_.close();
  log_->close();
  frames_tsv_.close();
  write_sidecar(true);
}

RecorderStats Recorder::stats() const {
  RecorderStats s;
  s.framesets_queued = queued_.load();
  s.framesets_written = written_.load();
  s.framesets_dropped = dropped_.load();
  s.samples_written = samples_written_.load();
  s.events_written = events_written_.load();
  s.log_lines = log_ ? log_->lines() : 0;
  s.data_dropped = data_dropped_.load();
  for (const auto& w : writers_) {
    s.raw_bytes += w->raw_bytes();
    s.stored_bytes += w->stored_bytes();
  }
  s.queue_depth = frames_.size();
  s.queue_peak = frames_.peak();
  s.queue_capacity = frames_.capacity();
  s.video_failed = video_failed_.load(std::memory_order_relaxed);
  return s;
}

void Recorder::refresh_time_zero() {
  if (!config_.time_zero) return;
  const TimeZero z = config_.time_zero();
  auto& cameras = sidecar_["source"]["cameras"];
  for (std::size_t i = 0; i < cameras.size() && i < z.camera.size(); ++i) {
    cameras[i]["hw_timestamp_zero"] = std::isfinite(z.camera[i]) ? nlohmann::json(z.camera[i]) : nlohmann::json(nullptr);
  }
  // The time of day at set time 0, once: written at the first set, when the engine's clock against the set time is closest to it.
  if (sidecar_["time_zero"].is_null() && !z.wall.empty()) sidecar_["time_zero"] = z.wall;
  // Each camera's clock mapped onto the engine's (D560), as the mapping is now: a frame's `time` in `_frames.tsv` is its
  // hw_timestamp through it, less `set_time_zero_host`. Null where a camera's clock isn't mapped.
  for (std::size_t i = 0; i < cameras.size() && i < z.map.size(); ++i) {
    const auto& m = z.map[i];
    cameras[i]["clock_map"] = m.method.empty() ? nlohmann::json(nullptr)
                                               : nlohmann::json{{"method", m.method}, {"hw", m.hw}, {"host", m.host}, {"rate", m.rate}};
  }
  sidecar_["source"]["set_time_zero_host"] = std::isfinite(z.host) ? nlohmann::json(z.host) : nlohmann::json(nullptr);
}

void Recorder::write_sidecar(bool final) {
  std::lock_guard lock(sidecar_mutex_);
  refresh_time_zero();
  if (final) {
    const auto st = stats();
    sidecar_["finished"] = wall_clock_text(now());
    sidecar_["model_files"] = model_files_json();  // networks loaded on the first frames, after the start
    sidecar_["summary"] = {
        {"framesets_recorded", st.framesets_written},
        {"framesets_dropped_by_recording", st.framesets_dropped},
        {"video_failed", st.video_failed},  // the camera videos stopped: the log says why
        {"samples", st.samples_written},
        {"events", st.events_written},
        {"log_lines", st.log_lines},
        {"data_items_dropped", data_dropped_.load()},
        {"raw_bytes", st.raw_bytes},
        {"stored_bytes", st.stored_bytes},
        {"compression_ratio", st.stored_bytes > 0 ? static_cast<double>(st.raw_bytes) / static_cast<double>(st.stored_bytes) : 0.0},
        {"recording_queue_peak", st.queue_peak},
    };
    for (const auto& w : writers_) {
      if (!w->error().empty()) sidecar_["summary"]["video_errors"].push_back(w->error());
    }
    if (config_.step_timing) sidecar_["summary"]["step_timing"] = config_.step_timing();
    // Frames that never reached the recording, by cause (the `frames` log entries): zeros when
    // nothing was lost, so a reader can tell "none" from "not counted".
    {
      std::lock_guard lock(losses_mutex_);
      nlohmann::json lost = {{"camera", 0}, {"no_free_frame", 0}, {"recording_behind", 0}, {"unpaired", 0}};
      for (const auto& [cause, n] : losses_.items()) lost[cause] = n;
      lost["not_recorded"] = st.framesets_dropped;
      sidecar_["summary"]["frames_lost"] = std::move(lost);
    }
  }
  std::ofstream out(config_.folder / (config_.name + "_samples.json"));
  out << sidecar_.dump(2) << '\n';
}

std::string session_name(const fs::path& folder) {
  for (const auto& entry : fs::directory_iterator(folder)) {
    const std::string f = entry.path().filename().string();
    const std::string suffix = "_samples.json";
    if (f.size() > suffix.size() && f.compare(f.size() - suffix.size(), suffix.size(), suffix) == 0) {
      return f.substr(0, f.size() - suffix.size());
    }
  }
  throw std::runtime_error("no OpenIris 2 session in " + folder.string());
}

RecordingVersionError::~RecordingVersionError() = default;

void check_recording_version(const nlohmann::json& sidecar, const fs::path& file) {
  const std::string key = kRecordingVersionKey;
  const std::string reads = "this build of OpenIris 2 reads recording format version " + std::to_string(kRecordingVersion);
  const auto found = sidecar.is_object() ? sidecar.find(key) : sidecar.end();
  if (found == sidecar.end()) {
    throw RecordingVersionError(file.string() + ": no \"" + key + "\", the version of the recording format; " + reads +
                                ". It was made before recordings had one (or is not an OpenIris 2 recording).");
  }
  if (!found->is_number_integer() || found->get<std::int64_t>() < 1) {
    throw RecordingVersionError(file.string() + ": \"" + key + "\" is " + found->dump() + ", not a version number (a whole number from 1); " +
                                reads + ".");
  }
  if (found->get<std::int64_t>() > kRecordingVersion) {
    throw RecordingVersionError(file.string() + ": this recording is format version " + found->dump() + ", newer than the version " +
                                std::to_string(kRecordingVersion) + " this build of OpenIris 2 reads. Open it with a newer OpenIris 2.");
  }
}

nlohmann::json read_sidecar(const fs::path& folder) {
  const fs::path file = folder / (session_name(folder) + "_samples.json");
  std::ifstream in(file);
  nlohmann::json side = nlohmann::json::parse(in, nullptr, false);
  if (!side.is_object()) throw std::runtime_error("the session's sidecar can't be read: " + file.string());
  check_recording_version(side, file);
  return side;
}

// ---------------------------------------------------------------------------------------------
// A recorded session as a seekable source
// ---------------------------------------------------------------------------------------------

namespace {

class RecordingSource : public FrameSource {
 public:
  RecordingSource(const fs::path& folder, bool loop, bool recorded_timing) : loop_(loop), recorded_timing_(recorded_timing) {
    const std::string name = session_name(folder);
    nlohmann::json side = read_sidecar(folder);  // the version, before anything else of the folder is read
    for (int i = 0; i < kMaxCameras; ++i) {
      fs::path f = folder / (name + "_cam" + std::to_string(i) + ".oivid");
      if (!fs::exists(f)) f.replace_extension(".avi");
      if (!fs::exists(f)) break;
      cams_.push_back(std::make_unique<Cam>(f));
    }
    if (cams_.empty()) {
      throw std::runtime_error("no raw video (.avi or .oivid) in " + folder.string() +
                               ": a session recorded as .mkv or .mp4 plays after openiris2-convert --to avi");
    }
    // Positions follow camera 0's frames; each frame's set is in `_frames.tsv` (the samples' and events' frame_number), and the other
    // cameras' frames of a set are the rows with its number: a row's place is not its set's number (the recorder can drop a set).
    {
      const auto rows = read_frames_tsv(folder / (name + "_frames.tsv"));
      for (std::size_t c = 0; c < cams_.size(); ++c) {
        const auto mine = rows.find(static_cast<int>(c));
        if (mine == rows.end() || mine->second.size() != cams_[c]->reader.size()) {
          throw std::runtime_error((folder / (name + "_frames.tsv")).string() + ": camera " + std::to_string(c) + " has " +
                                   std::to_string(mine == rows.end() ? 0 : mine->second.size()) + " rows, its video " +
                                   std::to_string(cams_[c]->reader.size()) + " frames");
        }
        for (std::size_t i = 0; i < mine->second.size(); ++i) {
          const std::uint64_t set = mine->second[i].set;
          if (c == 0) sets_.push_back(set);
          else if (set != RecordedFrameRow::kNoSet) cams_[c]->by_set[set] = i;  // a frame in no set (D560) is never another's partner
        }
      }
      // Camera 0's frames in no set still have their places (its video's frames): they play with the next set's frames, the
      // last ones with the set before.
      std::uint64_t next = RecordedFrameRow::kNoSet;
      for (std::size_t i = sets_.size(); i-- > 0;) {
        if (sets_[i] == RecordedFrameRow::kNoSet) sets_[i] = next;
        else next = sets_[i];
      }
      std::uint64_t before = RecordedFrameRow::kNoSet;
      for (auto& s : sets_) {
        if (s == RecordedFrameRow::kNoSet) s = before;
        else before = s;
      }
    }
    count_ = static_cast<std::int64_t>(cams_[0]->reader.size());
    if (count_ >= 2) {
      const double t0 = cams_[0]->reader.record(0).info.hw_timestamp;
      const double t1 = cams_[0]->reader.record(static_cast<std::size_t>(count_ - 1)).info.hw_timestamp;
      if (t1 > t0) rate_ = static_cast<double>(count_ - 1) / (t1 - t0);
    }
    play_ = std::make_unique<PlayTogether>(static_cast<int>(cams_.size()), rate_);
    // The eye mapping is kept in the sidecar; milestone 1 records whole frames, one eye per camera.
    samples_file_ = folder / (name + "_samples.tsv");
    // What each camera's hw_timestamp measures: the recorded camera's own, passed on to a session made from this one.
    for (std::size_t i = 0; i < cams_.size(); ++i) {
      const bool listed = side.is_object() && side.contains("source") && side["source"].contains("cameras") &&
                          side["source"]["cameras"].is_array() && side["source"]["cameras"].size() > i;
      if (!listed || !side["source"]["cameras"][i].contains("clock")) {
        throw std::runtime_error((folder / (name + "_samples.json")).string() + ": camera " + std::to_string(i) + " has no clock in source.cameras");
      }
      clocks_.push_back(camera_clock_named(side["source"]["cameras"][i]["clock"].get<std::string>()));
      const auto& zero = side["source"]["cameras"][i];
      if (!zero.contains("hw_timestamp_zero")) {
        throw std::runtime_error((folder / (name + "_samples.json")).string() + ": camera " + std::to_string(i) +
                                 " has no hw_timestamp_zero in source.cameras");
      }
      clock_zeros_.push_back(zero["hw_timestamp_zero"].is_number() ? zero["hw_timestamp_zero"].get<double>() : kNaN);
    }
    read_given(side);
    for (Eye e : kEyes) {
      auto& r = mapping_[static_cast<std::size_t>(index(e))];
      r.camera = -1;
      if (side.is_object() && side.contains("source") && side["source"].contains("eyes")) {
        const auto& j = side["source"]["eyes"][to_string(e)];
        if (j.is_object()) {
          r.camera = j.value("camera", -1);
          if (j.contains("region") && j["region"].size() == 4) {
            r.region = Rect{j["region"][0], j["region"][1], j["region"][2], j["region"][3]};
          }
        }
      }
      if (r.camera >= static_cast<int>(cams_.size())) r.camera = -1;
    }
    // Every view, when the sidecar lists them (PLUGINS-SPEC 19.4): several cameras per eye.
    if (side.is_object() && side.contains("source") && side["source"].contains("views")) {
      for (const auto& j : side["source"]["views"]) {
        EyeRegion r;
        r.eye = j.value("eye", "left") == "right" ? Eye::Right : Eye::Left;
        r.both = j.value("eye", "left") == "both";
        r.camera = j.value("camera", -1);
        if (j.contains("region") && j["region"].size() == 4) {
          r.region = Rect{j["region"][0], j["region"][1], j["region"][2], j["region"][3]};
        }
        if (r.camera >= 0 && r.camera < static_cast<int>(cams_.size())) views_.push_back(r);
      }
    }
  }


  // What the recorded source gave besides its images (PLUGINS-SPEC 9.1), given back: the same
  // outputs, read from the samples file, frame by frame.
  void declare(Declarations& d) override {
    if (given_.outputs.empty()) return;
    d.describe("As recorded", "What the recording's source gave besides its images",
               "What the recording's source gave besides its images (a headset's head pose), as its samples file has it.",
               "The columns the samples file has from the step \"source\", given back by frame number. A frame the "
               "live path skipped while recording has no row: not measured (PLUGINS-SPEC 9.1).");
    for (const OutputDef* def : given_.outputs) d.provide(*def, "As the recording's source gave it.");
  }
  void open() override { load_given(); }
  void write(const FrameSet& set, SampleBlock& sample) override {
    if (given_.rows.empty() || set.camera_count <= 0 || !set.frames[0]) return;
    const std::int64_t pos = set.frames[0]->info().source_position;
    if (pos < 0 || pos >= count_) return;
    // A recorded sample's frame_number is its frame set's number (SPEC 9.5): found through `_frames.tsv`'s `set`.
    const std::uint64_t frame = sets_[static_cast<std::size_t>(pos)];
    // The columns of this run's layout, matched by name: once per layout (the run's first frame).
    if (sample.layout_ptr() != given_.layout) map_given(sample.layout_ptr());
    const auto it = std::lower_bound(given_.rows.begin(), given_.rows.end(), std::make_pair(frame, std::size_t{0}));
    if (it == given_.rows.end() || it->first != frame) return;  // no row: skipped live, not measured
    const double* row = given_.values.data() + it->second * given_.names.size();
    for (const auto& [k, j] : given_.map) given_.table->write(k, row[j], sample);
  }

  [[nodiscard]] std::vector<CameraInfo> cameras() const override {
    std::vector<CameraInfo> out;
    for (std::size_t i = 0; i < cams_.size(); ++i) {
      const auto& c = cams_[i];
      out.push_back({"recorded camera " + std::to_string(c->reader.header().camera), c->reader.header().role,
                     c->reader.header().max_width, c->reader.header().max_height, rate_, false, clocks_[i], clock_zeros_[i]});
    }
    return out;
  }
  [[nodiscard]] Capabilities capabilities() const override {
    Capabilities caps;
    caps.seekable = true;
    caps.hardware_timestamps = true;
    return caps;
  }
  [[nodiscard]] std::array<EyeRegion, kEyeCount> eye_mapping() const override { return mapping_; }
  [[nodiscard]] std::vector<EyeRegion> views() const override { return views_.empty() ? FrameSource::views() : views_; }

  void start(Pacing pacing) override {
    FrameSource::start(pacing);
    stopping_ = false;
    play_->restart(cams_[0]->position, pacing == Pacing::RealTime);  // the frame camera 0 would give next
  }
  void stop() override { stopping_ = true; }

  bool grab(int camera, Frame& frame) override {
    if (stopping_ || camera < 0 || camera >= static_cast<int>(cams_.size())) return false;
    Cam& c = *cams_[static_cast<std::size_t>(camera)];
    // When this frame is due and what it shows, decided by its number as for every camera
    // (PlayTogether): the frame sets stay in step through seeks, pauses and slow reads. What it
    // shows is asked after the wait, so a seek or pause that came during it applies now (with the
    // state from before it, a paused source moved on one frame).
    sleep_until(play_->due(camera));
    if (stopping_) return false;
    const PlayTogether::Next next = play_->next(camera);
    if (next.seek) c.position = *next.seek;
    std::int64_t pos = c.position;
    if (pos >= count_) {
      if (!loop_) return false;
      pos = 0;
    }
    // Camera 0 defines positions; the others give their frame of the same set (the next one, if that camera has none of it).
    std::size_t idx = static_cast<std::size_t>(pos);
    if (camera > 0) {
      auto it = c.by_set.lower_bound(sets_[static_cast<std::size_t>(pos)]);
      if (it == c.by_set.end()) it = std::prev(c.by_set.end());
      idx = it->second;
    }
    c.reader.read(idx, frame);
    auto& info = frame.mutable_info();
    info.source_position = pos;
    if (recorded_timing_) {
      // Reprocessing: the recorded frame number (camera 0's, so the frame set holds together) and
      // the recorded host time, as read.
      info.frame_number = cams_[0]->reader.record(static_cast<std::size_t>(pos)).info.frame_number;
    } else {
      info.frame_number = next.number;
      info.host_timestamp = now();
    }
    if (!next.hold) c.position = pos + 1;
    if (camera == 0) position_.store(pos);
    return true;
  }

  [[nodiscard]] std::int64_t frame_count() const override { return count_; }
  [[nodiscard]] std::uint64_t frame_set_at(std::int64_t pos) const override {
    return sets_.empty() ? 0 : sets_[static_cast<std::size_t>(std::clamp<std::int64_t>(pos, 0, static_cast<std::int64_t>(sets_.size()) - 1))];
  }
  [[nodiscard]] std::int64_t position() const override { return position_.load(); }
  void seek(std::int64_t pos) override {
    play_->seek(std::clamp<std::int64_t>(pos, 0, std::max<std::int64_t>(0, count_ - 1)));
  }
  void set_paused(bool p) override { play_->set_paused(p); }
  [[nodiscard]] bool paused() const override { return play_->paused(); }
  void set_looping(bool looping) override { loop_ = looping; }

 private:
  // The recorded source's columns (PLUGINS-SPEC 9.1): those the sidecar says came from the step
  // "source", whose definitions this build has or the recording carries (18.10).
  void read_given(const nlohmann::json& side) {
    if (!side.is_object() || !side.contains("columns") || !side["columns"].is_array()) return;
    std::map<std::string, nlohmann::json> carried;
    if (side.contains("outputs") && side["outputs"].is_array()) {
      for (const auto& d : side["outputs"]) {
        if (d.is_object()) carried[d.value("id", "")] = d;
      }
    }
    for (const auto& c : side["columns"]) {
      if (!c.is_object() || c.value("step", "") != kSourceStep) continue;
      const std::string id = c.value("output", "");
      const OutputDef* def = OutputCatalog::instance().find(id);
      if (!def) {
        const auto it = carried.find(id);
        if (it == carried.end()) continue;
        try {
          OutputCatalog::instance().add_carried({output_def_from_json(it->second)}, "recording");
        } catch (const std::exception&) {
          continue;  // its ID means something else here: not given back
        }
        def = OutputCatalog::instance().find(id);
        if (!def) continue;
      }
      if (std::find(given_.outputs.begin(), given_.outputs.end(), def) == given_.outputs.end()) given_.outputs.push_back(def);
      given_.names.push_back(c.value("name", ""));
      given_.fields.push_back(c.value("field", ""));
      given_.defs.push_back(def);
    }
  }

  // A cell of the samples file as SampleTable::numbers() has it: a status as its code, a label as
  // its index, NaN when empty.
  [[nodiscard]] double given_number(std::string_view text, std::size_t j) const {
    if (text.empty()) return kNaN;
    const std::string& field = given_.fields[j];
    if (field == "status") {
      if (text == "not_tracked") return kStatusNotTracked;
      for (int i = 0; i <= static_cast<int>(Status::CutShort); ++i) {
        if (text == to_string(static_cast<Status>(i))) return i;
      }
      return kNaN;
    }
    const std::string t(text);
    char* end = nullptr;
    const double x = std::strtod(t.c_str(), &end);
    if (end != t.c_str() && *end == '\0') return x;
    // A label: its index among the values its field lists (the field's own name ends the path).
    const std::string leaf = field.substr(field.rfind('.') == std::string::npos ? 0 : field.rfind('.') + 1);
    std::function<double(const std::vector<FieldDef>&)> find = [&](const std::vector<FieldDef>& fields) {
      for (const FieldDef& f : fields) {
        if (f.type == FieldType::Label && leaf.rfind(f.id, 0) == 0) {
          for (std::size_t v = 0; v < f.values.size(); ++v) {
            if (f.values[v] == t) return static_cast<double>(v);
          }
        }
        if (!f.items.empty()) {
          const double x2 = find(f.items);
          if (!std::isnan(x2)) return x2;
        }
      }
      return kNaN;
    };
    return find(given_.defs[j]->fields);
  }

  // Reads the recorded source's columns from the samples file, when tracking starts: a few numbers
  // per frame, kept for the run.
  void load_given() {
    if (given_.names.empty() || given_.loaded) return;
    given_.loaded = true;
    std::ifstream in(samples_file_);
    std::string line;
    if (!std::getline(in, line)) return;
    auto split = [](const std::string& l, std::vector<std::string_view>& out) {
      out.clear();
      std::size_t start = 0;
      while (true) {
        const std::size_t tab = l.find('\t', start);
        out.emplace_back(l.data() + start, (tab == std::string::npos ? l.size() : tab) - start);
        if (tab == std::string::npos) break;
        start = tab + 1;
      }
    };
    std::vector<std::string_view> cells;
    split(line, cells);
    std::vector<int> at(given_.names.size(), -1);
    int frame_at = -1;
    for (std::size_t i = 0; i < cells.size(); ++i) {
      if (cells[i] == "frame_number") frame_at = static_cast<int>(i);
      for (std::size_t j = 0; j < given_.names.size(); ++j) {
        if (cells[i] == given_.names[j]) at[j] = static_cast<int>(i);
      }
    }
    if (frame_at < 0) return;
    while (std::getline(in, line)) {
      split(line, cells);
      if (static_cast<std::size_t>(frame_at) >= cells.size()) continue;
      const std::string number(cells[static_cast<std::size_t>(frame_at)]);
      given_.rows.emplace_back(std::strtoull(number.c_str(), nullptr, 10), given_.rows.size());
      for (std::size_t j = 0; j < given_.names.size(); ++j) {
        const int a = at[j];
        given_.values.push_back(a >= 0 && static_cast<std::size_t>(a) < cells.size()
                                    ? given_number(cells[static_cast<std::size_t>(a)], j)
                                    : kNaN);
      }
    }
    std::stable_sort(given_.rows.begin(), given_.rows.end(),
                     [](const auto& a, const auto& b) { return a.first < b.first; });
  }

  // Which column of this layout's table each recorded column fills, by name: the source is the
  // first producer, so its columns have the plain names, as they had when recording.
  void map_given(const SampleLayoutPtr& layout) {
    given_.layout = layout;
    given_.map.clear();
    given_.table.reset();
    if (!layout) return;
    std::vector<std::string> ids;
    for (const OutputDef* def : given_.outputs) ids.push_back(def->id);
    given_.table.emplace(*layout, ids, nlohmann::json::object());
    const auto& columns = given_.table->columns();
    for (std::size_t k = 0; k < columns.size(); ++k) {
      if (columns[k].step != kSourceStep) continue;
      for (std::size_t j = 0; j < given_.names.size(); ++j) {
        if (given_.names[j] == columns[k].name) given_.map.emplace_back(k, j);
      }
    }
  }

  struct Given {
    std::vector<const OutputDef*> outputs;  // declared, in the recorded order
    std::vector<std::string> names;         // each recorded column's name
    std::vector<std::string> fields;        // and its field ("status", "euler.z"…)
    std::vector<const OutputDef*> defs;     // and its output
    bool loaded = false;
    std::vector<std::pair<std::uint64_t, std::size_t>> rows;  // frame number → row, sorted
    std::vector<double> values;                               // rows × names
    SampleLayoutPtr layout;                                   // what `table` and `map` are for
    std::optional<SampleTable> table;
    std::vector<std::pair<std::size_t, std::size_t>> map;  // table column → recorded column
  };
  Given given_;
  fs::path samples_file_;

  struct Cam {
    explicit Cam(const fs::path& f) : reader(f) {}
    OividReader reader;
    std::map<std::uint64_t, std::size_t> by_set;  // its frames by the set they belong to (the row of `_frames.tsv`)
    std::int64_t position = 0;
  };
  std::vector<std::unique_ptr<Cam>> cams_;
  std::vector<CameraClock> clocks_;  // each camera's, from the sidecar
  std::vector<double> clock_zeros_;  // and each camera's hw_timestamp_zero: the recorded session's set time 0
  std::unique_ptr<PlayTogether> play_;
  std::array<EyeRegion, kEyeCount> mapping_{};
  std::vector<EyeRegion> views_;  // from the sidecar, when it lists them
  std::int64_t count_ = 0;
  std::vector<std::uint64_t> sets_;  // the frame set of each position (camera 0's rows of `_frames.tsv`), increasing
  double rate_ = 30.0;
  bool loop_ = true;
  bool recorded_timing_ = false;
  std::atomic<bool> stopping_{false};
  std::atomic<std::int64_t> position_{0};
};

}  // namespace

FrameSourcePtr make_recording_source(const fs::path& session_folder, bool loop, bool recorded_timing) {
  return std::make_unique<RecordingSource>(session_folder, loop, recorded_timing);
}

}  // namespace oi
