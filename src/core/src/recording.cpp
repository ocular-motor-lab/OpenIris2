#include "openiris/recording.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <ctime>
#include <functional>
#include <iomanip>
#include <map>
#include <mutex>
#include <sstream>
#include <stdexcept>

#include <zstd.h>

#include "openiris/clock.hpp"

namespace oi {

namespace fs = std::filesystem;

// ---------------------------------------------------------------------------------------------
// .oivid
// ---------------------------------------------------------------------------------------------

namespace {

constexpr char kOividMagic[8] = {'O', 'I', 'V', 'I', 'D', '0', '0', '1'};
constexpr std::uint32_t kOividVersion = 1;
constexpr std::uint32_t kCompressionZstd = 1;
constexpr std::uint32_t kRecordMagic = 0x314D5246;  // "FRM1"
constexpr std::size_t kHeaderSize = 64;
// Samples and events waiting to be written: 10 s at 1000 Hz. Preallocated (about 40 MB), so the
// live thread never allocates when it hands one over.
constexpr std::size_t kDataQueue = 10000;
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
  cctx_ = ZSTD_createCCtx();
}

OividWriter::~OividWriter() {
  close();
  ZSTD_freeCCtx(static_cast<ZSTD_CCtx*>(cctx_));
}

void OividWriter::write(const Frame& frame) {
  const std::size_t raw = static_cast<std::size_t>(frame.width()) * static_cast<std::size_t>(frame.height());
  const std::size_t bound = ZSTD_compressBound(raw);
  buffer_.resize(kRecordHeaderSize + bound);
  std::uint8_t* dst = buffer_.data() + kRecordHeaderSize;
  std::size_t size;
  if (frame.stride() == frame.width()) {
    size = ZSTD_compressCCtx(static_cast<ZSTD_CCtx*>(cctx_), dst, bound, frame.data(), raw, level_);
  } else {
    std::vector<std::uint8_t> packed(raw);
    for (int y = 0; y < frame.height(); ++y) {
      std::memcpy(packed.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(frame.width()), frame.row(y),
                  static_cast<std::size_t>(frame.width()));
    }
    size = ZSTD_compressCCtx(static_cast<ZSTD_CCtx*>(cctx_), dst, bound, packed.data(), raw, level_);
  }
  if (ZSTD_isError(size)) throw std::runtime_error(std::string("zstd: ") + ZSTD_getErrorName(size));
  const FrameInfo& i = frame.info();
  std::uint8_t* p = buffer_.data();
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
  out_.write(reinterpret_cast<const char*>(buffer_.data()), static_cast<std::streamsize>(kRecordHeaderSize + size));
  ++frames_;
  raw_bytes_ += raw;
  stored_bytes_ += kRecordHeaderSize + size;
}

void OividWriter::close() {
  if (out_.is_open()) {
    out_.flush();
    out_.close();
  }
}

OividReader::OividReader(const fs::path& file) : in_(file, std::ios::binary) {
  if (!in_) throw std::runtime_error("can't open " + file.string());
  std::uint8_t h[kHeaderSize];
  if (!in_.read(reinterpret_cast<char*>(h), kHeaderSize) || std::memcmp(h, kOividMagic, 8) != 0) {
    throw std::runtime_error(file.string() + " isn't an OpenIris frame file");
  }
  const std::uint8_t* p = h + 8;
  const auto version = get<std::uint32_t>(p);
  if (version != kOividVersion) throw std::runtime_error(file.string() + ": unsupported version");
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

void OividReader::read(std::size_t i, Frame& frame) {
  const OividRecord& r = records_.at(i);
  buffer_.resize(r.compressed);
  in_.seekg(static_cast<std::streamoff>(r.offset));
  if (!in_.read(reinterpret_cast<char*>(buffer_.data()), r.compressed)) throw std::runtime_error("read error");
  frame.resize(r.width, r.height);
  const std::size_t raw = static_cast<std::size_t>(r.width) * static_cast<std::size_t>(r.height);
  const std::size_t n = ZSTD_decompressDCtx(static_cast<ZSTD_DCtx*>(dctx_), frame.mutable_data(), raw,
                                            buffer_.data(), buffer_.size());
  if (ZSTD_isError(n) || n != raw) throw std::runtime_error("corrupt frame in recording");
  frame.mutable_info() = r.info;
}

// ---------------------------------------------------------------------------------------------
// Sample columns
// ---------------------------------------------------------------------------------------------

namespace {

struct ColumnDef {
  Column column;
  std::function<void(const Sample&, std::string&)> write;
};

void append_number(std::string& out, double v, int decimals) {
  if (std::isnan(v)) {
    out += "NaN";
    return;
  }
  char buf[64];
  std::snprintf(buf, sizeof buf, "%.*f", decimals, v);
  out += buf;
}

// The y of a lid at the pupil's column, from the eyelid outline (0 to 8 along the lower lid, then
// back along the upper lid); NaN if the column isn't within the eye.
double lid_at(const EyeResult& r, bool upper) {
  const auto& l = r.eyelids;
  const double x = std::isnan(r.pupil.cx) ? r.iris.cx : r.pupil.cx;
  if (l.count != kMaxEyelidPoints || std::isnan(x)) return kNaN;
  auto px = [&](int i) { return static_cast<double>(l.outline[static_cast<std::size_t>(2 * (i % l.count))]); };
  auto py = [&](int i) { return static_cast<double>(l.outline[static_cast<std::size_t>(2 * (i % l.count) + 1)]); };
  const int first = upper ? 8 : 0;
  for (int i = first; i < first + 8; ++i) {
    const double x0 = px(i), x1 = px(i + 1);
    if ((x - x0) * (x - x1) <= 0 && x0 != x1) return py(i) + (py(i + 1) - py(i)) * (x - x0) / (x1 - x0);
  }
  return kNaN;
}

const std::vector<ColumnDef>& column_defs() {
  static const std::vector<ColumnDef> defs = [] {
    std::vector<ColumnDef> d;
    std::string output;  // the output the next columns record ("" = timing, always written)
    auto num = [&](std::string name, std::string units, std::string desc, int decimals,
                   std::function<double(const Sample&)> f) {
      d.push_back({{std::move(name), std::move(units), std::move(desc), output},
                   [f = std::move(f), decimals](const Sample& s, std::string& out) { append_number(out, f(s), decimals); }});
    };
    num("frame_number", "", "Frame number from the camera(s); gaps are dropped frames.", 0,
        [](const Sample& s) { return static_cast<double>(s.frame_number); });
    num("source_position", "", "Position in the played file, -1 when live.", 0,
        [](const Sample& s) { return static_cast<double>(s.source_position); });
    num("hw_timestamp", "s", "Camera clock.", 6, [](const Sample& s) { return s.hw_timestamp; });
    num("host_time", "s", "Host clock when the frames arrived.", 6, [](const Sample& s) { return s.times.arrival; });
    num("latency", "s", "From arrival to the sample being published.", 6,
        [](const Sample& s) { return s.times.latency(); });
    num("settings_version", "", "Version of the settings that produced this row.", 0,
        [](const Sample& s) { return static_cast<double>(s.settings_version); });

    for (Eye eye : kEyes) {
      const std::string e = to_string(eye);
      const int ei = index(eye);
      auto eyenum = [&](const std::string& suffix, std::string units, std::string desc, int decimals,
                        std::function<double(const EyeResult&)> f) {
        num(e + "_" + suffix, std::move(units), std::move(desc), decimals,
            [ei, f = std::move(f)](const Sample& s) { return f(s.eyes[static_cast<std::size_t>(ei)]); });
      };
      output = "oi/pupil/center";
      d.push_back({{e + "_status", "", "Pupil status: good, no_pupil, out_of_roi, not_measured…", output},
                   [ei](const Sample& s, std::string& out) {
                     const auto& r = s.eyes[static_cast<std::size_t>(ei)];
                     out += r.tracked ? to_string(r.pupil.status) : "not_tracked";
                   }});
      eyenum("quality", "", "Pupil quality, 0 to 1 (fraction of the edge seen).", 3,
             [](const EyeResult& r) { return r.pupil.quality; });
      eyenum("pupil_x", "px", "Pupil area centroid x, full-sensor image coordinates.", 4,
             [](const EyeResult& r) { return r.pupil.cx; });
      eyenum("pupil_y", "px", "Pupil area centroid y (down is positive).", 4,
             [](const EyeResult& r) { return r.pupil.cy; });
      output = "oi/pupil/size";
      eyenum("pupil_area", "px^2", "Pupil area.", 2, [](const EyeResult& r) { return r.pupil.area; });
      eyenum("pupil_diameter", "px", "Equivalent diameter: 2 sqrt(area / pi).", 4,
             [](const EyeResult& r) { return r.pupil.diameter; });
      output = "oi/glints/points";
      for (int g = 0; g < 2; ++g) {
        const std::string gn = e + "_glint" + std::to_string(g + 1);
        auto glint = [g](const EyeResult& r) -> const Glint* {
          return g < r.glints.count ? &r.glints.items[static_cast<std::size_t>(g)] : nullptr;
        };
        num(gn + "_x", "px", "Glint x.", 4, [ei, glint](const Sample& s) {
          auto* p = glint(s.eyes[static_cast<std::size_t>(ei)]);
          return p ? p->x : kNaN;
        });
        num(gn + "_y", "px", "Glint y.", 4, [ei, glint](const Sample& s) {
          auto* p = glint(s.eyes[static_cast<std::size_t>(ei)]);
          return p ? p->y : kNaN;
        });
        num(gn + "_size", "px", "Glint size.", 3, [ei, glint](const Sample& s) {
          auto* p = glint(s.eyes[static_cast<std::size_t>(ei)]);
          return p ? p->size : kNaN;
        });
      }
      output = "oi/iris/center";
      eyenum("iris_x", "px", "Iris center x.", 4, [](const EyeResult& r) { return r.iris.cx; });
      eyenum("iris_y", "px", "Iris center y.", 4, [](const EyeResult& r) { return r.iris.cy; });
      eyenum("iris_radius", "px", "Iris radius.", 4, [](const EyeResult& r) { return r.iris.radius; });
      output = "oi/eyelids/opening";
      eyenum("eyelid_upper", "px", "Upper lid y at the pupil's column.", 4,
             [](const EyeResult& r) { return lid_at(r, true); });
      eyenum("eyelid_lower", "px", "Lower lid y at the pupil's column.", 4,
             [](const EyeResult& r) { return lid_at(r, false); });
      eyenum("eye_opening", "px", "Eye opening: between the lids at the middle of the eye.", 4,
             [](const EyeResult& r) { return r.eyelids.opening; });
      // The eye's region when a face stage gives it as four corners (PLUGINS-SPEC 4.1).
      output = "views";
      static constexpr const char* kCorner[] = {"top-left", "top-right", "bottom-right", "bottom-left"};
      for (int c = 0; c < 4; ++c) {
        for (int k = 0; k < 2; ++k) {
          const int i = 2 * c + k;
          eyenum("roi_" + std::string(k == 0 ? "x" : "y") + std::to_string(c), "px",
                 std::string("Eye region corner ") + std::to_string(c) + " (" + kCorner[c] + " of the eye image) " +
                     (k == 0 ? "x" : "y") + ", full-sensor pixels, outer pixel edges; NaN unless a face stage set it.",
                 2, [i](const EyeResult& r) { return r.view.resampled ? r.view.corners[static_cast<std::size_t>(i)] : kNaN; });
        }
      }
      // Measured from v3 on: present now as NaN, so files keep the same columns (spec 15.3).
      const auto nan = [](const EyeResult&) { return kNaN; };
      output = "oi/torsion/angle";
      eyenum("torsion_raw", "deg", "Iris rotation vs. reference, image coordinates, clockwise as displayed (v3).", 4, nan);
      output = "oi/gaze/eye_orientation";
      eyenum("q_w", "", "Eye orientation quaternion w, head frame (v3).", 6, nan);
      eyenum("q_x", "", "Quaternion x (v3).", 6, nan);
      eyenum("q_y", "", "Quaternion y (v3).", 6, nan);
      eyenum("q_z", "", "Quaternion z (v3).", 6, nan);
      output = "oi/gaze/angles";
      eyenum("fick_h", "deg", "Fick horizontal, positive rightward (subject's view), from a gaze calibration.", 4,
             [](const EyeResult& r) { return r.gaze.good() ? r.gaze.h : kNaN; });
      eyenum("fick_v", "deg", "Fick vertical, positive upward, from a gaze calibration.", 4,
             [](const EyeResult& r) { return r.gaze.good() ? r.gaze.v : kNaN; });
      output = "oi/gaze/eye_orientation";
      eyenum("fick_t", "deg", "Fick torsion, positive clockwise (subject's view) (v3).", 4, nan);
      output = "oi/gaze/direction";
      eyenum("gaze_x", "", "Gaze unit vector x, head frame: forward (v3).", 6, nan);
      eyenum("gaze_y", "", "Gaze unit vector y, head frame: left (v3).", 6, nan);
      eyenum("gaze_z", "", "Gaze unit vector z, head frame: up (v3).", 6, nan);
      output = "oi/gaze/screen_point";
      eyenum("screen_x", "mm", "Gaze on the screen x, from center, right positive (v3).", 3, nan);
      eyenum("screen_y", "mm", "Gaze on the screen y, from center, up positive (v3).", 3, nan);
      output.clear();
    }
    // Head pose, from a camera that sees the face (spec 10.6); NaN otherwise.
    output = "oi/head/orientation";
    d.push_back({{"head_status", "", "Head pose status: good, no_face, not_measured…", output},
                 [](const Sample& s, std::string& out) { out += to_string(s.head.status); }});
    num("head_yaw", "deg", "Head yaw vs. facing the camera, positive toward the subject's right.", 3,
        [](const Sample& s) { return s.head.yaw; });
    num("head_pitch", "deg", "Head pitch, positive chin up.", 3, [](const Sample& s) { return s.head.pitch; });
    num("head_roll", "deg", "Head roll, positive right ear down.", 3, [](const Sample& s) { return s.head.roll; });
    output = "oi/head/position";
    num("head_x", "mm", "Nose tip from the camera, toward the subject's right.", 1, [](const Sample& s) { return s.head.x; });
    num("head_y", "mm", "Nose tip from the camera, up.", 1, [](const Sample& s) { return s.head.y; });
    num("head_z", "mm", "Nose tip's distance from the camera.", 1, [](const Sample& s) { return s.head.z; });
    return d;
  }();
  return defs;
}

std::string clean_text(std::string s) {
  for (char& c : s) {
    if (c == '\t' || c == '\n' || c == '\r') c = ' ';
  }
  return s;
}

std::string iso_now() {
  const auto t = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
  std::tm tm{};
#if defined(_WIN32)
  localtime_s(&tm, &t);
#else
  localtime_r(&t, &tm);
#endif
  std::ostringstream s;
  s << std::put_time(&tm, "%Y-%m-%dT%H:%M:%S");
  return s.str();
}

nlohmann::json conventions() {
  return {
      {"image_coordinates",
       "pixels, full-sensor; origin top-left; x right, y down; pixel centers at integers (OpenCV)"},
      {"angles_in_image", "degrees from +x toward +y (clockwise as displayed)"},
      {"head_frame", "right-handed; x forward, y left, z up; mm (Haslwanter 1995)"},
      {"quaternion_order", "w, x, y, z (w first), in the head frame"},
      {"fick_signs", "positive = rightward, upward, clockwise, from the subject's point of view"},
      {"right_hand_rule_note",
       "a right-handed rotation about z (up) moves the gaze to the subject's LEFT; Fick signs differ"},
      {"radial_shape",
       "pupil radius r(theta) at N equally spaced angles from the area centroid, theta from +x toward +y; "
       "NaN where the edge wasn't seen"},
      {"missing_values", "NaN"},
  };
}

}  // namespace

const std::vector<Column>& sample_columns() {
  static const std::vector<Column> cols = [] {
    std::vector<Column> c;
    for (const auto& d : column_defs()) c.push_back(d.column);
    return c;
  }();
  return cols;
}

bool record_list_has(const std::vector<std::string>& list, const std::string& output) {
  for (const auto& p : list) {
    if (p == output) return true;
    if (!p.empty() && p.back() == '*' && output.compare(0, p.size() - 1, p, 0, p.size() - 1) == 0) return true;
  }
  return false;
}

void format_sample_row(const Sample& s, std::string& out) {
  out.clear();
  bool first = true;
  for (const auto& d : column_defs()) {
    if (!first) out += '\t';
    first = false;
    d.write(s, out);
  }
}

// ---------------------------------------------------------------------------------------------
// Recorder
// ---------------------------------------------------------------------------------------------

Recorder::Recorder(RecorderConfig config, const FrameSource& source, const nlohmann::json& settings,
                   const nlohmann::json& extra)
    : config_(std::move(config)), frames_(config_.queue_frames), data_(kDataQueue) {
  fs::create_directories(config_.folder);
  const auto base = config_.folder / config_.name;
  auto path = [&](const std::string& suffix) { return fs::path(base.string() + suffix); };

  samples_.open(path("_samples.tsv"));
  events_.open(path("_events.tsv"));
  frames_tsv_.open(path("_frames.tsv"));
  if (!samples_ || !events_ || !frames_tsv_) throw std::runtime_error("can't create files in " + config_.folder.string());

  // The columns of the outputs on the record list, and the timing ones.
  for (std::size_t i = 0; i < sample_columns().size(); ++i) {
    const auto& c = sample_columns()[i];
    const bool made = config_.produced.empty() ||
                      std::find(config_.produced.begin(), config_.produced.end(), c.output) != config_.produced.end();
    if (c.output.empty() || (record_list_has(config_.outputs, c.output) && made)) columns_.push_back(i);
  }
  {
    std::string header;
    for (std::size_t i : columns_) {
      if (!header.empty()) header += '\t';
      header += sample_columns()[i].name;
    }
    samples_ << header << '\n';
  }
  events_ << "host_time\tframe_number\tsource\tmessage\n";
  frames_tsv_ << "camera\tframe_number\tsource_position\thw_timestamp\thost_time\troi_x\troi_y\twidth\theight\n";

  if (config_.shapes) {
    shapes_.open(path("_shapes.bin"), std::ios::binary);
    const char magic[8] = {'O', 'I', 'S', 'H', 'P', '0', '0', '1'};
    shapes_.write(magic, 8);
    const std::uint32_t version = 1;
    shapes_.write(reinterpret_cast<const char*>(&version), 4);
  }

  const auto cams = source.cameras();
  nlohmann::json cam_json = nlohmann::json::array();
  for (std::size_t i = 0; i < cams.size(); ++i) {
    cam_json.push_back({{"index", i},
                        {"name", cams[i].name},
                        {"role", to_string(cams[i].role)},
                        {"width", cams[i].width},
                        {"height", cams[i].height},
                        {"frame_rate", cams[i].frame_rate}});
    if (config_.raw_video) {
      OividHeader h;
      h.camera = static_cast<int>(i);
      h.max_width = cams[i].width;
      h.max_height = cams[i].height;
      h.role = cams[i].role;
      writers_.push_back(std::make_unique<OividWriter>(path("_cam" + std::to_string(i) + ".oivid"), h,
                                                       config_.compression_level));
    }
  }
  const auto mapping = config_.eyes ? *config_.eyes : source.eye_mapping();
  nlohmann::json eyes = nlohmann::json::object();
  for (Eye e : kEyes) {
    const auto& r = mapping[static_cast<std::size_t>(index(e))];
    eyes[to_string(e)] = {{"camera", r.camera},
                          {"region", {r.region.x, r.region.y, r.region.width, r.region.height}}};
  }
  const auto caps = source.capabilities();

  nlohmann::json columns = nlohmann::json::array();
  for (std::size_t i : columns_) {
    const auto& c = sample_columns()[i];
    columns.push_back({{"name", c.name}, {"units", c.units}, {"description", c.description}});
    if (!c.output.empty()) columns.back()["output"] = c.output;
  }

  sidecar_ = {
      {"software", {{"name", "OpenIris 2"}, {"version", "0.1.0"}}},
      {"session", config_.name},
      {"started", iso_now()},
      {"conventions", conventions()},
      {"source",
       {{"name", source.name()},
        {"cameras", cam_json},
        {"eyes", eyes},
        {"capabilities",
         {{"seekable", caps.seekable},
          {"hardware_timestamps", caps.hardware_timestamps},
          {"provides_measures", caps.provides_measures}}}}},
      {"columns", columns},
      {"settings", settings},
      {"files",
       {{"samples", config_.name + "_samples.tsv"},
        {"events", config_.name + "_events.tsv"},
        {"frames", config_.name + "_frames.tsv"},
        {"shapes", config_.shapes ? nlohmann::json(config_.name + "_shapes.bin") : nlohmann::json(nullptr)},
        {"raw_video_format",
         "OpenIris frame file (.oivid): one file per camera, each frame compressed with zstd, see docs/file-formats.md"}}},
  };
  sidecar_["record"] = {{"outputs", config_.outputs}};
  for (const auto& [k, v] : extra.items()) sidecar_[k] = v;
  write_sidecar(false);

  video_thread_ = std::thread([this] { video_loop(); });
  data_thread_ = std::thread([this] { data_loop(); });
}

Recorder::~Recorder() { close(); }

void Recorder::push(const FrameSet& set) {
  if (writers_.empty()) return;
  if (frames_.try_push(set)) {
    queued_.fetch_add(1, std::memory_order_relaxed);
  } else {
    dropped_.fetch_add(1, std::memory_order_relaxed);
  }
}

void Recorder::push(const Sample& sample) {
  DataItem item;
  item.sample = sample;
  if (!data_.try_push(std::move(item))) data_dropped_.fetch_add(1, std::memory_order_relaxed);
}

void Recorder::push(const Event& event) {
  DataItem item;
  item.is_event = true;
  item.event = event;
  if (!data_.try_push(std::move(item))) data_dropped_.fetch_add(1, std::memory_order_relaxed);
}

void Recorder::video_loop() {
  configure_current_thread("oi-record-video", ThreadPriority::High);
  std::string line;
  while (auto set = frames_.pop()) {
    for (int c = 0; c < set->camera_count && c < static_cast<int>(writers_.size()); ++c) {
      const FrameRef& f = set->frame(c);
      if (!f) continue;
      writers_[static_cast<std::size_t>(c)]->write(*f);
      const FrameInfo& i = f->info();
      char buf[256];
      std::snprintf(buf, sizeof buf, "%d\t%llu\t%lld\t%.6f\t%.6f\t%d\t%d\t%d\t%d\n", c,
                    static_cast<unsigned long long>(i.frame_number), static_cast<long long>(i.source_position),
                    i.hw_timestamp, i.host_timestamp, i.roi.x, i.roi.y, f->width(), f->height());
      frames_tsv_ << buf;
    }
    written_.fetch_add(1, std::memory_order_relaxed);
  }
}

void Recorder::data_loop() {
  configure_current_thread("oi-record-data", ThreadPriority::Normal);
  std::string row;
  while (auto item = data_.pop()) {
    if (item->is_event) {
      const Event& e = item->event;
      char buf[64];
      std::snprintf(buf, sizeof buf, "%.6f\t%llu\t", e.time, static_cast<unsigned long long>(e.frame_number));
      events_ << buf << clean_text(e.source) << '\t' << clean_text(e.message) << '\n';
      events_written_.fetch_add(1, std::memory_order_relaxed);
      continue;
    }
    const Sample& s = item->sample;
    row.clear();
    for (std::size_t k = 0; k < columns_.size(); ++k) {
      if (k > 0) row += '\t';
      column_defs()[columns_[k]].write(s, row);
    }
    samples_ << row << '\n';
    if (shapes_.is_open()) {
      for (const auto& eye : s.eyes) {
        if (!eye.tracked || eye.pupil.angles <= 0) continue;
        const std::uint64_t fn = s.frame_number;
        const std::uint8_t e = static_cast<std::uint8_t>(index(eye.eye));
        const std::uint8_t pad = 0;
        const auto n = static_cast<std::uint16_t>(eye.pupil.angles);
        shapes_.write(reinterpret_cast<const char*>(&fn), 8);
        shapes_.write(reinterpret_cast<const char*>(&e), 1);
        shapes_.write(reinterpret_cast<const char*>(&pad), 1);
        shapes_.write(reinterpret_cast<const char*>(&n), 2);
        shapes_.write(reinterpret_cast<const char*>(eye.pupil.radii.data()), static_cast<std::streamsize>(n * sizeof(float)));
      }
    }
    samples_written_.fetch_add(1, std::memory_order_relaxed);
  }
}

void Recorder::close() {
  if (closed_) return;
  closed_ = true;
  frames_.close();
  data_.close();
  if (video_thread_.joinable()) video_thread_.join();
  if (data_thread_.joinable()) data_thread_.join();
  for (auto& w : writers_) w->close();
  samples_.close();
  events_.close();
  frames_tsv_.close();
  if (shapes_.is_open()) shapes_.close();
  write_sidecar(true);
}

RecorderStats Recorder::stats() const {
  RecorderStats s;
  s.framesets_queued = queued_.load();
  s.framesets_written = written_.load();
  s.framesets_dropped = dropped_.load();
  s.samples_written = samples_written_.load();
  s.events_written = events_written_.load();
  for (const auto& w : writers_) {
    s.raw_bytes += w->raw_bytes();
    s.stored_bytes += w->stored_bytes();
  }
  s.queue_depth = frames_.size();
  s.queue_peak = frames_.peak();
  s.queue_capacity = frames_.capacity();
  return s;
}

void Recorder::write_sidecar(bool final) {
  if (final) {
    const auto st = stats();
    sidecar_["finished"] = iso_now();
    sidecar_["summary"] = {
        {"framesets_recorded", st.framesets_written},
        {"framesets_dropped_by_recording", st.framesets_dropped},
        {"samples", st.samples_written},
        {"events", st.events_written},
        {"data_items_dropped", data_dropped_.load()},
        {"raw_bytes", st.raw_bytes},
        {"stored_bytes", st.stored_bytes},
        {"compression_ratio", st.stored_bytes > 0 ? static_cast<double>(st.raw_bytes) / static_cast<double>(st.stored_bytes) : 0.0},
        {"recording_queue_peak", st.queue_peak},
    };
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

// ---------------------------------------------------------------------------------------------
// A recorded session as a seekable source
// ---------------------------------------------------------------------------------------------

namespace {

class RecordingSource : public FrameSource {
 public:
  RecordingSource(const fs::path& folder, bool loop) : loop_(loop) {
    const std::string name = session_name(folder);
    for (int i = 0; i < kMaxCameras; ++i) {
      const fs::path f = folder / (name + "_cam" + std::to_string(i) + ".oivid");
      if (!fs::exists(f)) break;
      cams_.push_back(std::make_unique<Cam>(f));
    }
    if (cams_.empty()) throw std::runtime_error("no raw video in " + folder.string());
    // Positions follow camera 0's frames; other cameras are matched by frame number.
    for (std::size_t c = 1; c < cams_.size(); ++c) {
      for (std::size_t i = 0; i < cams_[c]->reader.size(); ++i) {
        cams_[c]->by_number[cams_[c]->reader.record(i).info.frame_number] = i;
      }
    }
    count_ = static_cast<std::int64_t>(cams_[0]->reader.size());
    if (count_ >= 2) {
      const double t0 = cams_[0]->reader.record(0).info.hw_timestamp;
      const double t1 = cams_[0]->reader.record(static_cast<std::size_t>(count_ - 1)).info.hw_timestamp;
      if (t1 > t0) rate_ = static_cast<double>(count_ - 1) / (t1 - t0);
    }
    // The eye mapping is kept in the sidecar; v1 records whole frames, one eye per camera.
    std::ifstream in(folder / (name + "_samples.json"));
    nlohmann::json side = nlohmann::json::parse(in, nullptr, false);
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
  }

  [[nodiscard]] std::string name() const override { return "recording"; }
  [[nodiscard]] std::vector<CameraInfo> cameras() const override {
    std::vector<CameraInfo> out;
    for (const auto& c : cams_) {
      out.push_back({"recorded camera " + std::to_string(c->reader.header().camera), c->reader.header().role,
                     c->reader.header().max_width, c->reader.header().max_height, rate_});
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

  void start(Pacing pacing) override {
    FrameSource::start(pacing);
    stopping_ = false;
    for (auto& c : cams_) {
      c->emitted = 0;
      c->next_due = 0.0;
    }
  }
  void stop() override { stopping_ = true; }

  bool grab(int camera, Frame& frame) override {
    if (stopping_ || camera < 0 || camera >= static_cast<int>(cams_.size())) return false;
    Cam& c = *cams_[static_cast<std::size_t>(camera)];
    const bool is_paused = paused_.load();
    if (pacing_ == Pacing::RealTime || is_paused) {
      const double period = is_paused ? 1.0 / 30.0 : 1.0 / rate_;
      if (c.next_due == 0.0 || c.next_due < now() - 0.5) c.next_due = now();
      sleep_until(c.next_due);
      c.next_due += period;
      if (stopping_) return false;
    }
    std::lock_guard lock(c.mutex);
    // Read again: a pause (and seek) may have come while this thread slept. With the value from
    // before the sleep, a paused source would move on one frame.
    const bool hold = paused_.load();
    if (c.seek_generation != seek_generation_.load()) {
      c.seek_generation = seek_generation_.load();
      c.position = seek_target_.load();
    }
    std::int64_t pos = c.position;
    if (pos >= count_) {
      if (!loop_) return false;
      pos = 0;
    }
    // Camera 0 defines positions; others use the frame with the same frame number.
    std::size_t idx = static_cast<std::size_t>(pos);
    if (camera > 0) {
      const auto fn = cams_[0]->reader.record(static_cast<std::size_t>(pos)).info.frame_number;
      auto it = c.by_number.lower_bound(fn);
      if (it == c.by_number.end()) it = std::prev(c.by_number.end());
      idx = it->second;
    }
    c.reader.read(idx, frame);
    auto& info = frame.mutable_info();
    info.source_position = pos;
    info.frame_number = c.emitted++;
    info.host_timestamp = now();
    if (!hold) c.position = pos + 1;
    if (camera == 0) position_.store(pos);
    return true;
  }

  [[nodiscard]] std::int64_t frame_count() const override { return count_; }
  [[nodiscard]] std::int64_t position() const override { return position_.load(); }
  void seek(std::int64_t pos) override {
    seek_target_.store(std::clamp<std::int64_t>(pos, 0, std::max<std::int64_t>(0, count_ - 1)));
    seek_generation_.fetch_add(1);
  }
  void set_paused(bool p) override { paused_.store(p); }
  [[nodiscard]] bool paused() const override { return paused_.load(); }
  void set_looping(bool looping) override { loop_ = looping; }

 private:
  struct Cam {
    explicit Cam(const fs::path& f) : reader(f) {}
    OividReader reader;
    std::map<std::uint64_t, std::size_t> by_number;
    std::int64_t position = 0;
    std::uint64_t emitted = 0;
    std::uint64_t seek_generation = 0;
    double next_due = 0.0;
    std::mutex mutex;
  };
  std::vector<std::unique_ptr<Cam>> cams_;
  std::array<EyeRegion, kEyeCount> mapping_{};
  std::int64_t count_ = 0;
  double rate_ = 30.0;
  bool loop_ = true;
  std::atomic<bool> stopping_{false};
  std::atomic<bool> paused_{false};
  std::atomic<std::int64_t> position_{0};
  std::atomic<std::int64_t> seek_target_{0};
  std::atomic<std::uint64_t> seek_generation_{0};
};

}  // namespace

FrameSourcePtr make_recording_source(const fs::path& session_folder, bool loop) {
  return std::make_unique<RecordingSource>(session_folder, loop);
}

}  // namespace oi
