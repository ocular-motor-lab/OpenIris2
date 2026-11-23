#include "openiris/rig.hpp"
#include "openiris/calibration_file.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <map>
#include <sstream>
#include <stdexcept>

#include "openiris/eye_model.hpp"
#include "openiris/frameset.hpp"
#include "openiris/measures.hpp"
#include "openiris/model_files.hpp"
#include "openiris/outputs.hpp"
#include "openiris/plugin_catalog.hpp"
#include "openiris/version.hpp"

namespace oi {

namespace fs = std::filesystem;
using Json = nlohmann::json;

namespace {

constexpr const char* kFormat = "openiris2-calibration";
constexpr int kVersion = 2;  // 2: the steps it was made with, and saved calibrations

std::string local_time(const char* format) {
  const auto t = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
  std::tm tm{};
#if defined(_WIN32)
  localtime_s(&tm, &t);
#else
  localtime_r(&t, &tm);
#endif
  std::ostringstream s;
  s << std::put_time(&tm, format);
  return s.str();
}

Json number(double v) { return std::isnan(v) ? Json(nullptr) : Json(v); }

/// "oi/pupil/center[0].center.x": the output, its instance (a view, an eye: 0 left, 1 right; 0
/// for the frame set) and the field's path.
std::string column_name(const FieldColumn& c) {
  return c.output->id + "[" + std::to_string(c.instance) + "]." + c.path;
}

bool is_count(const FieldColumn& c) { return c.path.size() >= 5 && c.path.compare(c.path.size() - 5, 5, "count") == 0; }

const OutputDef* output_def(const std::string& id) { return OutputCatalog::instance().find(id); }

Eye eye_named(const std::string& name) {
  if (name == "left") return Eye::Left;
  if (name == "right") return Eye::Right;
  throw std::runtime_error("unknown eye \"" + name + "\" in the file's views");
}

/// The frames table: one row per collected frame, the inputs' numbers by column.
Json frames_json(const std::vector<TaggedSample>& samples, const std::vector<const OutputDef*>& inputs) {
  Json columns = {"frame", "time", "target", "h", "v", "tracked"};
  Json rows = Json::array();
  Json views = Json::array();
  Json cameras = Json::array();
  if (samples.empty()) return {{"views", views}, {"cameras", cameras}, {"columns", columns}, {"rows", rows}};
  const SampleLayout& layout = samples.front().sample->layout();
  for (int v = 0; v < layout.view_count(); ++v) {
    views.push_back(to_string(layout.view_eye(v)));
    // Which camera each view is: the rig the file keeps is the cameras' (PLUGINS-SPEC 8.9).
    cameras.push_back(samples.front().sample->info.views[static_cast<std::size_t>(v)].camera);
  }
  std::vector<const FieldColumn*> cols;
  for (const FieldColumn& c : layout.field_table()) {
    if (c.analysis || std::find(inputs.begin(), inputs.end(), c.output) == inputs.end()) continue;
    cols.push_back(&c);
    columns.push_back(column_name(c));
  }
  for (const auto& t : samples) {
    const SampleBlock& s = *t.sample;
    if (&s.layout() != &layout) continue;  // the layout changed mid-run (it can't while tracking)
    Json tracked = Json::array();
    for (int v = 0; v < layout.view_count(); ++v) tracked.push_back(s.info.views[static_cast<std::size_t>(v)].tracked);
    Json row = {s.info.frame_number, number(s.info.times.arrival), t.target, t.at.h, t.at.v, tracked};
    for (const FieldColumn* c : cols) {
      if (c->length == 1) {
        row.push_back(number(read_number(s, *c)));
        continue;
      }
      Json values = Json::array();
      int used = 0;
      for (int i = 0; i < c->length; ++i) {
        const double v = read_number(s, *c, i);
        values.push_back(number(v));
        if (!std::isnan(v)) used = i + 1;
      }
      values.erase(values.begin() + used, values.end());  // the unused end of an array
      row.push_back(std::move(values));
    }
    rows.push_back(std::move(row));
  }
  return {{"views", views}, {"cameras", cameras}, {"columns", columns}, {"rows", rows}};
}

/// The file as text: a key per line, and the frames table a row per line (readable, and a diff of
/// two files shows what changed).
std::string file_text(const Json& j) {
  static const char* kOrder[] = {"format",      "version",  "kind",   "plugin",        "procedure", "name",
                                 "time",        "participant", "ok", "message",       "from",      "recording",
                                 "eyes",        "targets",  "target_eyes", "eye_targets", "settle", "collect",
                                 "placed",      "images",   "pipeline",    "calibration", "settings", "models",
                                 "models_before", "build",
                                 "model_files", "inputs",   "statuses"};
  std::string out = "{\n";
  bool first = true;
  auto key = [&](const std::string& k, const std::string& value) {
    out += std::string(first ? "" : ",\n") + "  " + Json(k).dump() + ": " + value;
    first = false;
  };
  for (const char* k : kOrder) {
    if (j.contains(k)) key(k, j[k].dump());
  }
  for (const auto& [k, v] : j.items()) {
    if (k == "frames" || std::find(std::begin(kOrder), std::end(kOrder), k) != std::end(kOrder)) continue;
    key(k, v.dump());
  }
  if (j.contains("frames")) {
    const Json& f = j["frames"];
    std::string rows = "[";
    for (std::size_t i = 0; i < f["rows"].size(); ++i) rows += std::string(i ? ",\n    " : "\n    ") + f["rows"][i].dump();
    rows += f["rows"].empty() ? "]" : "\n  ]";
    key("frames", "{\"views\": " + f["views"].dump() + ", \"cameras\": " + f.value("cameras", Json::array()).dump() +
                      ", \"columns\": " + f["columns"].dump() + ",\n  \"rows\": " + rows + "}");
  }
  return out + "\n}\n";
}

}  // namespace

Json calibration_file_json(const CalibrationRunInfo& run, const FitResult& result, const std::vector<TaggedSample>& samples,
                           const std::vector<const OutputDef*>& inputs) {
  // Only the inputs the profile provided: a "can use" input it didn't is no input of this fit.
  std::vector<const OutputDef*> used;
  for (const OutputDef* def : inputs) {
    if (samples.empty()) {
      used.push_back(def);
      continue;
    }
    const auto* e = samples.front().sample->layout().entry(def->index);
    if (e && e->producer >= 0) used.push_back(def);
  }
  Json targets = Json::array(), target_eyes = Json::array();
  for (std::size_t k = 0; k < run.targets.size(); ++k) {
    targets.push_back({run.targets[k].h, run.targets[k].v});
    target_eyes.push_back(to_string(k < run.target_eyes.size() ? run.target_eyes[k] : TargetEyes::Both));
  }
  // Each eye's own direction to each target, as the fit used it (PLUGINS-SPEC 8.12): the left eye's
  // h and v, then the right's; null for a target no frame was collected at.
  Json eye_targets = Json::array();
  for (std::size_t k = 0; k < run.targets.size(); ++k) {
    Json row;
    for (const auto& t : samples) {
      if (t.target != static_cast<int>(k)) continue;
      row = {t.eyes[0].h, t.eyes[0].v, t.eyes[1].h, t.eyes[1].v};
      break;
    }
    eye_targets.push_back(std::move(row));
  }
  Json models = Json::array(), before = Json::array(), files = Json::array(), ins = Json::array();
  for (const auto& m : result.models) models.push_back(m.to_json());
  for (const auto& m : run.models_before) before.push_back(m.to_json());
  for (const auto& f : model_files()) {
    files.push_back({{"plugin", f.plugin}, {"name", f.name}, {"version", f.version}, {"sha256", f.sha256}});
  }
  // Each with its definition, so the file reads without the module that made it (PLUGINS-SPEC 18.10).
  for (const OutputDef* d : used) ins.push_back({{"id", d->id}, {"hash", d->hash}, {"definition", output_def_json(*d)}});
  Json statuses = Json::object();
  for (int s = 0; s <= static_cast<int>(Status::CutShort); ++s) statuses[std::to_string(s)] = to_string(static_cast<Status>(s));
  return {{"format", kFormat},
          {"version", kVersion},
          {"kind", "run"},
          {"plugin", run.plugin},
          {"procedure", run.procedure},
          {"name", run.name},
          {"time", local_time("%Y-%m-%dT%H:%M:%S")},
          {"participant", run.participant},
          {"ok", result.ok},
          {"message", result.message},
          {"from", run.from.empty() ? Json() : Json(run.from)},
          {"recording", run.recording.empty() ? Json() : Json(run.recording)},
          {"targets", targets},
          {"eye_targets", eye_targets},
          // How the targets were shown to the eyes (PLUGINS-SPEC 20.4), and each target's eyes.
          {"eyes", run.eyes},
          {"target_eyes", target_eyes},
          {"settle", run.settle_seconds},
          {"collect", run.collect_seconds},
          // Placed by hand (PLUGINS-SPEC 8.8.1): what the person placed on the frame, in place of a
          // target, and the frame's images when they were kept.
          {"placed", samples.empty() ? Json() : samples.front().placed},
          {"images", run.images},
          {"pipeline", run.pipeline},
          {"calibration", run.calibration},
          {"settings", run.settings},
          {"models", models},
          {"models_before", before},
          {"build", build_id()},
          {"model_files", files},
          {"inputs", ins},
          {"statuses", statuses},
          {"frames", frames_json(samples, used)}};
}

Json saved_calibration_json(const Json& in_effect, const std::string& participant, const Json& settings) {
  Json files = Json::array();
  for (const auto& f : model_files()) {
    files.push_back({{"plugin", f.plugin}, {"name", f.name}, {"version", f.version}, {"sha256", f.sha256}});
  }
  Json out = {{"format", kFormat},
              {"version", kVersion},
              {"kind", "saved"},
              {"time", local_time("%Y-%m-%dT%H:%M:%S")},
              {"participant", participant},
              {"settings", settings},
              {"build", build_id()},
              {"model_files", files}};
  for (const char* key : {"pipeline", "calibration", "models"}) out[key] = in_effect.at(key);
  return out;
}

std::string saved_calibration_file_name(const std::string& participant) {
  std::string name = (participant.empty() ? "" : participant + "_") + local_time("%Y%m%d-%H%M%S") + "_saved";
  for (char& c : name) {
    if (c == '/' || c == '\\' || c == ':' || c == ' ') c = '-';
  }
  return name + ".json";
}

std::string calibration_file_name(const std::string& participant, const std::string& plugin, const std::string& procedure) {
  std::string name = (participant.empty() ? "" : participant + "_") + local_time("%Y%m%d-%H%M%S") + "_" + plugin + "_" + procedure;
  for (char& c : name) {
    if (c == '/' || c == '\\' || c == ':' || c == ' ') c = '-';
  }
  return name + ".json";
}

fs::path free_calibration_path(const fs::path& folder, const std::string& name) {
  fs::path path = folder / name;
  for (int k = 2; fs::exists(path); ++k) {
    path = folder / (fs::path(name).stem().string() + "_" + std::to_string(k) + ".json");
  }
  return path;
}

fs::path write_calibration_file(const Json& content, const fs::path& folder, const std::string& name) {
  fs::create_directories(folder);
  const fs::path path = free_calibration_path(folder, name);
  std::ofstream out(path, std::ios::binary);
  if (!out) throw std::runtime_error("can't write " + path.string());
  out << file_text(content);
  if (!out) throw std::runtime_error("can't write " + path.string());
  return path;
}

void write_calibration_file_at(const Json& content, const fs::path& path) {
  if (path.has_parent_path()) fs::create_directories(path.parent_path());
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  if (!out) throw std::runtime_error("can't write " + path.string());
  out << file_text(content);
  if (!out) throw std::runtime_error("can't write " + path.string());
}

Json read_calibration_file(const fs::path& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) throw std::runtime_error("can't read " + path.string());
  Json j;
  try {
    j = Json::parse(in);
  } catch (const std::exception& e) {
    throw std::runtime_error(path.filename().string() + " isn't JSON: " + e.what());
  }
  if (!j.is_object() || j.value("format", "") != kFormat) {
    throw std::runtime_error(path.filename().string() + " isn't a calibration file");
  }
  if (j.value("version", 0) != kVersion) {
    throw std::runtime_error(path.filename().string() + " is a calibration file of version " +
                             std::to_string(j.value("version", 0)) + ", from before files said their pipeline: run its procedure again");
  }
  const std::string kind = j.value("kind", "");
  if ((kind != "run" && kind != "saved") || !j.contains("pipeline") || !j["pipeline"].is_object() ||
      !j.contains("calibration") || !j["calibration"].is_array()) {
    throw std::runtime_error(path.filename().string() + " isn't a complete calibration file (kind, pipeline, calibration)");
  }
  return j;
}

namespace {

/// The plugins a list of steps names, in order: a step is a plugin's ID or {"step", "plugin", ...}.
std::vector<std::string> step_plugins(const Json& list) {
  std::vector<std::string> out;
  if (!list.is_array()) return out;
  for (const auto& s : list) {
    if (s.is_string()) out.push_back(s.get<std::string>());
    else if (s.is_object()) out.push_back(s.value("plugin", s.value("step", "")));
  }
  return out;
}

std::string joined(const std::vector<std::string>& v) {
  if (v.empty()) return "none";
  std::string out;
  for (const auto& x : v) out += (out.empty() ? "" : ", ") + x;
  return out;
}

}  // namespace

std::vector<std::string> calibration_pipeline_differences(const Json& file, const Json& pipeline, const Json& calibration) {
  std::vector<std::string> out;
  // The calibration plugins its models come from (a run's own, and each model's "by").
  std::vector<std::string> need;
  auto add = [&](const std::string& p) {
    if (!p.empty() && std::find(need.begin(), need.end(), p) == need.end()) need.push_back(p);
  };
  add(file.value("plugin", ""));
  for (const auto& m : file.value("models", Json::array())) {
    const std::string by = m.value("by", "");
    add(by.substr(0, by.find(':')));
  }
  // What it read (PLUGINS-SPEC 8.7): those plugins' inputs, as they declare them, and a run's own
  // list. Only the steps that make it, or feed a step that does, count: a step it never read from
  // (the lids, for a gaze calibration) makes no difference.
  std::map<std::string, std::pair<std::vector<std::string>, std::vector<std::string>>> declared;  // plugin → in, out
  for (const auto& d : describe_plugins()) {
    auto& [ins, outs] = declared[d.value("id", "")];
    for (const auto& i : d.value("inputs", Json::array())) ins.push_back(i.value("id", ""));
    for (const auto& o : d.value("outputs", Json::array())) outs.push_back(o.value("id", ""));
  }
  std::vector<std::string> read;
  for (const auto& p : need) {
    if (const auto it = declared.find(p); it != declared.end()) read.insert(read.end(), it->second.first.begin(), it->second.first.end());
  }
  for (const auto& in : file.value("inputs", Json::array())) read.push_back(in.value("id", ""));
  auto has = [](const std::vector<std::string>& v, const std::string& x) { return std::find(v.begin(), v.end(), x) != v.end(); };
  // The steps of a list that feed what it read: a step that makes it, then whatever feeds that
  // step, until nothing more is added. A step whose plugin isn't here counts (it may).
  auto feeding = [&](const std::vector<std::string>& steps) {
    std::vector<std::string> wanted = read;
    std::vector<bool> in(steps.size(), false);
    for (bool more = true; more;) {
      more = false;
      for (std::size_t k = 0; k < steps.size(); ++k) {
        if (in[k]) continue;
        const auto it = declared.find(steps[k]);
        bool feeds = it == declared.end();
        if (!feeds) {
          for (const auto& o : it->second.second) feeds = feeds || has(wanted, o);
        }
        if (!feeds) continue;
        in[k] = more = true;
        if (it != declared.end()) wanted.insert(wanted.end(), it->second.first.begin(), it->second.first.end());
      }
    }
    std::vector<std::string> kept;
    for (std::size_t k = 0; k < steps.size(); ++k) {
      if (in[k]) kept.push_back(steps[k]);
    }
    return kept;
  };
  const Json their = file.value("pipeline", Json::object());
  for (const char* list : {"frameset", "eye"}) {
    const auto a = feeding(step_plugins(their.value(list, Json::array())));
    const auto b = feeding(step_plugins(pipeline.value(list, Json::array())));
    if (a != b) {
      out.push_back(std::string("its ") + list + " steps that feed it are " + joined(a) + "; in use: " + joined(b));
    }
  }
  const auto have = step_plugins(calibration);
  std::vector<std::string> missing;
  for (const auto& p : need) {
    if (std::find(have.begin(), have.end(), p) == have.end()) missing.push_back(p);
  }
  if (!missing.empty()) {
    out.push_back("its models are " + joined(missing) + "'s, not in the calibration in use (" + joined(have) + ")");
  }
  return out;
}

namespace {

std::uint32_t crc32(const std::uint8_t* data, std::size_t n, std::uint32_t crc = 0) {
  static const auto table = [] {
    std::array<std::uint32_t, 256> t{};
    for (std::uint32_t i = 0; i < 256; ++i) {
      std::uint32_t c = i;
      for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
      t[i] = c;
    }
    return t;
  }();
  crc = ~crc;
  for (std::size_t i = 0; i < n; ++i) crc = table[(crc ^ data[i]) & 0xFF] ^ (crc >> 8);
  return ~crc;
}

void put32(std::vector<std::uint8_t>& out, std::uint32_t v) {
  for (int s = 24; s >= 0; s -= 8) out.push_back(static_cast<std::uint8_t>(v >> s));
}

void chunk(std::vector<std::uint8_t>& out, const char* type, const std::vector<std::uint8_t>& data) {
  put32(out, static_cast<std::uint32_t>(data.size()));
  const std::size_t start = out.size();
  out.insert(out.end(), type, type + 4);
  out.insert(out.end(), data.begin(), data.end());
  put32(out, crc32(out.data() + start, out.size() - start));
}

}  // namespace

void write_gray_png(const fs::path& path, int width, int height, const std::uint8_t* pixels) {
  if (width <= 0 || height <= 0 || !pixels) throw std::runtime_error("no image to write");
  std::vector<std::uint8_t> png = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
  std::vector<std::uint8_t> header;
  put32(header, static_cast<std::uint32_t>(width));
  put32(header, static_cast<std::uint32_t>(height));
  header.insert(header.end(), {8, 0, 0, 0, 0});  // 8-bit gray, deflate, adaptive filters, no interlace
  chunk(png, "IHDR", header);
  // The rows, each after its filter byte (none), as zlib's stored blocks of up to 65535 bytes.
  const std::size_t row = static_cast<std::size_t>(width) + 1;
  std::vector<std::uint8_t> raw(row * static_cast<std::size_t>(height));
  for (int y = 0; y < height; ++y) {
    raw[static_cast<std::size_t>(y) * row] = 0;
    std::copy_n(pixels + static_cast<std::size_t>(y) * static_cast<std::size_t>(width), static_cast<std::size_t>(width),
                raw.begin() + static_cast<std::ptrdiff_t>(static_cast<std::size_t>(y) * row + 1));
  }
  std::vector<std::uint8_t> z = {0x78, 0x01};
  std::uint32_t a = 1, b = 0;  // Adler-32
  for (std::size_t at = 0; at < raw.size() || raw.empty(); at += 65535) {
    const std::size_t n = std::min<std::size_t>(65535, raw.size() - at);
    z.push_back(at + n >= raw.size() ? 1 : 0);
    z.push_back(static_cast<std::uint8_t>(n & 0xFF));
    z.push_back(static_cast<std::uint8_t>(n >> 8));
    z.push_back(static_cast<std::uint8_t>(~n & 0xFF));
    z.push_back(static_cast<std::uint8_t>((~n >> 8) & 0xFF));
    z.insert(z.end(), raw.begin() + static_cast<std::ptrdiff_t>(at), raw.begin() + static_cast<std::ptrdiff_t>(at + n));
    for (std::size_t i = at; i < at + n; ++i) {
      a = (a + raw[i]) % 65521;
      b = (b + a) % 65521;
    }
    if (raw.empty()) break;
  }
  put32(z, (b << 16) | a);
  chunk(png, "IDAT", z);
  chunk(png, "IEND", {});
  fs::create_directories(path.parent_path());
  std::ofstream out(path, std::ios::binary);
  if (!out) throw std::runtime_error("can't write " + path.string());
  out.write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
  if (!out) throw std::runtime_error("can't write " + path.string());
}

Refit refit_calibration(const Json& file, const Json& overrides) {
  Refit out;
  const std::string name = file.value("plugin", "");
  auto plugin = CalibrationRegistry::instance().create(name);
  if (!plugin) throw std::runtime_error("the calibration plugin \"" + name + "\" isn't loaded");
  // The plugin, alone, with the file's settings and the changes asked for.
  Settings settings;
  declare_subject(settings);  // the subject's iris width, the core's: the run's (PLUGINS-SPEC 8.13)
  const std::string prefix = "calibration." + name + ".";
  Declarations d(settings, prefix, name, 1);
  plugin->declare(d);
  PluginDeclaration declared = d.take();
  // The rig it used, for the cameras the file names (PLUGINS-SPEC 8.9).
  const Json file_settings = file.value("settings", Json::object());
  for (const auto& [path, value] : file_settings.items()) {
    constexpr std::string_view kCam = "rig.camera";
    if (path.rfind(kCam, 0) == 0) declare_camera_rig(settings, std::atoi(path.c_str() + kCam.size()));
  }
  settings.load_json(file_settings, ChangeOrigin::Code);
  if (overrides.is_object()) {
    for (const auto& [path, value] : overrides.items()) {
      const std::string err = settings.set_json(path, value, ChangeOrigin::Code);
      if (!err.empty()) throw std::runtime_error(err);
    }
  }
  // Its inputs, from a stand-in that provides what the file has, in the same views.
  PluginDeclaration standin;
  standin.plugin = "calibration file";
  for (const auto& in : file.value("inputs", Json::array())) {
    const std::string id = in.value("id", "");
    const OutputDef* def = output_def(id);
    if (!def && in.contains("definition")) {
      // A module's output, the module not loaded: the file's own definition (PLUGINS-SPEC 18.10).
      OutputCatalog::instance().add({output_def_from_json(in["definition"])}, "calibration file");
      def = output_def(id);
    }
    if (!def) throw std::runtime_error("this build has no output " + id);
    if (in.value("hash", std::uint64_t{0}) != def->hash) {
      throw std::runtime_error(id + " is defined differently in this build than when the file was written");
    }
    standin.provides.push_back({def, ""});
    out.inputs.push_back(def);
  }
  // And the cameras' model, as the source gives it: made from the file's settings below.
  if (const OutputDef* cameras = output_def(out::ModelCamera::kId);
      std::none_of(standin.provides.begin(), standin.provides.end(), [&](const DeclaredOutput& o) { return o.def == cameras; })) {
    standin.provides.push_back({cameras, ""});
  }
  const Json frames = file.value("frames", Json::object());
  std::vector<Eye> eyes;
  for (const auto& v : frames.value("views", Json::array())) eyes.push_back(eye_named(v.get<std::string>()));
  if (eyes.empty()) eyes = {Eye::Left, Eye::Right};
  SampleLayoutPtr layout;
  try {
    layout = SampleLayout::build({standin, declared}, eyes);
  } catch (const LayoutError& e) {
    std::string why;
    for (const auto& p : e.problems()) why += (why.empty() ? "" : "; ") + p;
    throw std::runtime_error("the file's inputs don't fit " + name + ": " + why);
  }
  std::map<std::string, const FieldColumn*> by_name;
  for (const FieldColumn& c : layout->field_table()) by_name[column_name(c)] = &c;
  const Json columns = frames.value("columns", Json::array());
  std::vector<const FieldColumn*> cols(columns.size(), nullptr);
  for (std::size_t k = 6; k < columns.size(); ++k) {
    const auto it = by_name.find(columns[k].get<std::string>());
    if (it != by_name.end()) cols[k] = it->second;
  }
  auto as_number = [](const Json& v) { return v.is_number() ? v.get<double>() : kNaN; };
  for (const auto& row : frames.value("rows", Json::array())) {
    auto block = SampleBlock::make(layout);
    block->info.frame_number = row[0].get<std::uint64_t>();
    block->info.times.arrival = as_number(row[1]);
    for (std::size_t v = 0; v < row[5].size() && v < static_cast<std::size_t>(kMaxViews); ++v) block->info.views[v].tracked = row[5][v].get<bool>();
    const Json view_cameras = frames.value("cameras", Json::array());
    for (std::size_t v = 0; v < view_cameras.size() && v < static_cast<std::size_t>(kMaxViews); ++v) {
      block->info.views[v].camera = view_cameras[v].get<int>();
    }
    // Counts first: an array's or a list's values beyond its count aren't written.
    for (int pass = 0; pass < 2; ++pass) {
      for (std::size_t k = 6; k < cols.size() && k < row.size(); ++k) {
        const FieldColumn* c = cols[k];
        if (!c || is_count(*c) != (pass == 0)) continue;
        if (row[k].is_array()) {
          for (std::size_t i = 0; i < row[k].size(); ++i) write_number(*block, *c, static_cast<int>(i), as_number(row[k][i]));
        } else {
          write_number(*block, *c, 0, as_number(row[k]));
        }
      }
    }
    out.samples.push_back({row[2].get<int>(), Target{row[3].get<double>(), row[4].get<double>()},
                           std::shared_ptr<const SampleBlock>(std::move(block))});
  }
  // Placed by hand: what the person placed is every frame's tag (there's one).
  const Json placed = file.value("placed", Json());
  if (!placed.is_null()) {
    for (auto& t : out.samples) t.placed = placed;
  }
  // Which eyes saw each target (PLUGINS-SPEC 20.4); a file from before it was said: both, every one.
  std::vector<TargetEyes> seen;
  for (const auto& e : file.value("target_eyes", Json::array()))
    seen.push_back(target_eyes(e.is_string() ? e.get<std::string>() : ""));
  for (auto& t : out.samples) {
    const auto k = static_cast<std::size_t>(t.target);
    t.seen_by = t.target >= 0 && k < seen.size() ? seen[k] : TargetEyes::Both;
  }
  ModelStore models;
  for (const auto& m : file.value("models_before", Json::array())) models.set(Model::from_json(m));
  const std::string procedure = file.value("procedure", "");
  const auto snapshot = settings.snapshot();
  models.give(camera_model(*snapshot, "the file's"));  // its rig (PLUGINS-SPEC 8.14)
  // From the file's settings, with any changed, and its head model (PLUGINS-SPEC 8.12, 8.14).
  place_eye_targets(out.samples, *snapshot, models.get(out::ModelHead::kId).get());
  out.result = plugin->fit(procedure, out.samples, Models(&models), *snapshot);
  keep_unseen_eye(out.result, seen_by(out.samples), models);  // one eye's: the other's as they were then

  CalibrationRunInfo& run = out.run;
  run.plugin = name;
  run.procedure = procedure;
  run.name = file.value("name", "");
  for (const auto& t : file.value("targets", Json::array())) run.targets.push_back({t[0].get<double>(), t[1].get<double>()});
  run.settle_seconds = file.value("settle", 0.0);
  run.collect_seconds = file.value("collect", 0.0);
  const Json mode = file.value("eyes", Json());
  run.eyes = mode.is_string() ? mode.get<std::string>() : "binocular";
  run.target_eyes = seen;
  const Json used = settings.to_json();  // kept: items() refers to it
  for (const auto& [path, value] : used.items()) {
    if (path.rfind(prefix, 0) == 0 || path.rfind("calibration.display.", 0) == 0 || path.rfind("rig.", 0) == 0 ||
        path.rfind("subject.", 0) == 0) {
      run.settings[path] = value;
    }
  }
  for (const auto& m : file.value("models_before", Json::array())) run.models_before.push_back(Model::from_json(m));
  run.participant = file.value("participant", "");
  run.pipeline = file.value("pipeline", Json::object());
  run.calibration = file.value("calibration", Json::array());
  return out;
}

}  // namespace oi
