#include "openiris/calibration_file.hpp"
#include "openiris/eye_population.hpp"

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
#include "openiris/component_catalog.hpp"
#include "openiris/rig.hpp"
#include "openiris/version.hpp"

namespace oi {

namespace fs = std::filesystem;
using Json = nlohmann::json;

namespace {

constexpr const char* kFormat = "openiris2-calibration";
// 5: the record (models, the runs behind them, the steps); before it a file was one run.
// 6: the head, world and rig frame is x forward, y right, z down (issue #94): every position, direction and rotation
// in the models and the runs is in it; the eye and the gaze outputs have their new names (oi/eye/..., oi/gaze).
// 7: a component's ID is <who>.<family>.<method> and its settings follow it (D545): the runs' `component`, the models' `by`,
// the steps and the settings' paths.
// 8: an output's ID is <library>/<family>/<what> (D545): the models' `id` (oi/eye/model, a model in its family), the
// steps' inputs (oi/image/eye) and the runs' inputs.
// 9: a gaze calibration is named by its method (D553): oi.gaze.eye_model, oi.gaze.regression,
// sam.gaze.iris, webcam.gaze.embedding, in the runs' `component`, the models' `by`, the steps and the settings' paths; the
// regression's model is oi/gaze/regression_model.
// 10: an eye model names its angles alpha (the line of sight from the model's axis: `alpha_deg`, the priors' `alpha_h`, `alpha_v`, the fitted list's `alpha`) and
// kappa (from the pupil's axis: `kappa_deg`, `kappa_h`, `kappa_v`, `kappa`); the pupil's decentration is alpha less kappa and no longer written. Version 9
// called alpha kappa, and its `pupil_decentration_deg` was a fitted number; the vertical-to-horizontal ratio's key is `vertical_to_horizontal_ratio` (was `reach_ratio`).
// Nothing earlier is read or converted.
constexpr int kVersion = 10;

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
  throw std::runtime_error("unknown eye \"" + name + "\" in the run's views");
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
    // Which camera each view is: the rig the run keeps is the cameras' (PLUGINS-SPEC 8.9).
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
    Json row = {s.info.frame_number, number(s.info.time), t.target, t.at.h, t.at.v, tracked};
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

/// The frames as the record writes them: a row a line.
std::string frames_text(const Json& f) {
  std::string rows = "[";
  for (std::size_t i = 0; i < f["rows"].size(); ++i) rows += std::string(i ? ",\n      " : "\n      ") + f["rows"][i].dump();
  rows += f["rows"].empty() ? "]" : "\n    ]";
  return "{\"views\": " + f["views"].dump() + ", \"cameras\": " + f.value("cameras", Json::array()).dump() +
         ", \"columns\": " + f["columns"].dump() + ",\n    \"rows\": " + rows + "}";
}

/// A run's keys in the order the file writes them (its frames last).
constexpr const char* kRunOrder[] = {"component", "procedure", "name",    "time",     "participant", "ok",       "message",
                                     "from",      "eyes",      "targets", "target_eyes", "target_pass", "eye_targets", "settle", "collect",
                                     "placed",    "fixations", "targets_file", "images",  "settings", "models_before", "inputs"};

std::string run_text(const RunRecord& r) {
  std::string out = "    {\n      \"id\": " + Json(r.id).dump();
  auto key = [&](const std::string& k, const Json& v) { out += ",\n      " + Json(k).dump() + ": " + v.dump(); };
  for (const char* k : kRunOrder) {
    if (r.head.contains(k)) key(k, r.head[k]);
  }
  for (const auto& [k, v] : r.head.items()) {
    if (std::find(std::begin(kRunOrder), std::end(kRunOrder), k) == std::end(kRunOrder)) key(k, v);
  }
  return out + ",\n      \"frames\": " + r.frames + "\n    }";
}

}  // namespace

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

std::string gray_png_base64(int width, int height, const std::uint8_t* pixels) {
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
  static const char kDigits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string text;
  for (std::size_t i = 0; i < png.size(); i += 3) {
    const std::size_t n = std::min<std::size_t>(3, png.size() - i);
    const std::uint32_t v = (static_cast<std::uint32_t>(png[i]) << 16) | (n > 1 ? static_cast<std::uint32_t>(png[i + 1]) << 8 : 0) |
                            (n > 2 ? png[i + 2] : 0);
    text += kDigits[(v >> 18) & 63];
    text += kDigits[(v >> 12) & 63];
    text += n > 1 ? kDigits[(v >> 6) & 63] : '=';
    text += n > 2 ? kDigits[v & 63] : '=';
  }
  return text;
}

}  // namespace

std::string targets_known_by(const Json& fixations, const Json& targets_file) {
  if (!fixations.is_null()) return ", on fixations";
  if (targets_file.is_object()) return targets_file.contains("rows") ? ", on a targets file" : ", on the file's own targets";
  return {};
}

RunRecord make_run_record(const CalibrationRunInfo& run, const FitResult& result, const std::vector<TaggedSample>& samples,
                          const std::vector<const OutputDef*>& inputs, const std::vector<HeldImage>* images) {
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
  Json targets = Json::array(), target_eyes = Json::array(), target_pass = Json::array();
  for (std::size_t k = 0; k < run.targets.size(); ++k) {
    targets.push_back({run.targets[k].h, run.targets[k].v});
    target_eyes.push_back(to_string(k < run.target_eyes.size() ? run.target_eyes[k] : TargetEyes::Both));
    target_pass.push_back(k < run.target_pass.size() ? run.target_pass[k] : 0);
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
  Json before = Json::array(), ins = Json::array(), pictures = Json::array();
  for (const auto& m : run.models_before) before.push_back(m.to_json());
  // Each with its definition, so the record reads without the module that made it (PLUGINS-SPEC 18.10).
  for (const OutputDef* d : used) ins.push_back({{"id", d->id}, {"hash", d->hash}, {"definition", output_def_json(*d)}});
  if (images) {
    for (const auto& im : *images) {
      pictures.push_back({{"camera", im.camera},
                          {"roi", {im.roi.x, im.roi.y, im.roi.width, im.roi.height}},
                          {"png", gray_png_base64(im.width, im.height, im.gray.data())}});
    }
  }
  RunRecord out;
  std::string id = (run.participant.empty() ? "" : run.participant + "_") + local_time("%Y%m%d-%H%M%S") + "_" + run.component + "_" + run.procedure;
  for (char& c : id) {
    if (c == '/' || c == '\\' || c == ':' || c == ' ') c = '-';
  }
  out.id = std::move(id);
  out.head = {{"component", run.component},
              {"procedure", run.procedure},
              {"name", run.name},
              {"time", local_time("%Y-%m-%dT%H:%M:%S")},
              {"participant", run.participant},
              {"ok", result.ok},
              {"message", result.message},
              {"from", run.from.empty() ? Json() : Json(run.from)},
              {"targets", targets},
              {"eye_targets", eye_targets},
              // How the targets were shown to the eyes (PLUGINS-SPEC 20.4), and each target's eyes.
              {"eyes", run.eyes},
              {"target_eyes", target_eyes},
              // Which pass of the grid each target is in (the grid shown `repeats` times): what an error estimate leaves out together.
              {"target_pass", target_pass},
              {"settle", run.settle_seconds},
              {"collect", run.collect_seconds},
              {"background", run.background},
              // Placed by hand (PLUGINS-SPEC 8.8.1): what the person placed on the frame, in place of a
              // target, and the frame's images when they were kept.
              {"placed", samples.empty() ? Json() : samples.front().placed},
              // On a file's fixations (PLUGINS-SPEC 8.8.3): the window, how they were found, and each
              // cluster's target as typed in (the frames are the kept clusters', by target).
              {"fixations", run.fixations},
              // On a file that gave its targets (PLUGINS-SPEC 8.8.3): the targets file's rows, or that the file's own oi/target was read.
              {"targets_file", run.targets_file},
              {"images", pictures},
              {"settings", run.settings},
              {"models_before", before},
              {"inputs", ins}};
  out.frames = frames_text(frames_json(samples, used));
  return out;
}

std::string calibration_record_text(const Json& pipeline, const Json& calibration, const StoreContents& contents) {
  Json files = Json::array();
  for (const auto& f : model_files()) {
    files.push_back({{"component", f.component}, {"name", f.name}, {"version", f.version}, {"sha256", f.sha256}});
  }
  Json statuses = Json::object();
  for (int s = 0; s <= static_cast<int>(Status::CutShort); ++s) statuses[std::to_string(s)] = to_string(static_cast<Status>(s));
  std::string out = "{\n";
  auto key = [&](const std::string& k, const std::string& value) { out += "  " + Json(k).dump() + ": " + value + ",\n"; };
  key("format", Json(kFormat).dump());
  key("version", std::to_string(kVersion));
  key("time", Json(local_time("%Y-%m-%dT%H:%M:%S")).dump());
  key("build", Json(build_id()).dump());
  key("pipeline", pipeline.dump());
  key("calibration", calibration.dump());
  key("model_files", files.dump());
  key("statuses", statuses.dump());
  out += "  \"models\": [";
  for (std::size_t i = 0; i < contents.models.size(); ++i) out += std::string(i ? ",\n    " : "\n    ") + contents.models[i].to_json().dump();
  out += contents.models.empty() ? "],\n" : "\n  ],\n";
  out += "  \"runs\": [";
  for (std::size_t i = 0; i < contents.runs.size(); ++i) out += std::string(i ? ",\n" : "\n") + run_text(*contents.runs[i]);
  out += contents.runs.empty() ? "]\n" : "\n  ]\n";
  return out + "}\n";
}

void write_calibration_record(const fs::path& path, const std::string& text) {
  if (!path.parent_path().empty()) fs::create_directories(path.parent_path());
  std::ofstream out(path, std::ios::binary);
  if (!out) throw std::runtime_error("can't write " + path.string());
  out << text;
  if (!out) throw std::runtime_error("can't write " + path.string());
}

Json read_calibration_record(const fs::path& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) throw std::runtime_error("can't read " + path.string());
  Json j;
  try {
    j = Json::parse(in);
  } catch (const std::exception& e) {
    throw std::runtime_error(path.filename().string() + " isn't JSON: " + e.what());
  }
  if (!j.is_object() || j.value("format", "") != kFormat) {
    throw std::runtime_error(path.filename().string() + " isn't a calibration record");
  }
  if (j.value("version", 0) != kVersion) {
    throw std::runtime_error(path.filename().string() + " is a calibration record of version " +
                             std::to_string(j.value("version", 0)) + "; this OpenIris 2 reads version " +
                             std::to_string(kVersion) +
                             ", where a component's ID is <who>.<family>.<method>, a gaze calibration's method saying what it "
                             "is (oi.gaze.eye_model, oi.gaze.regression), and an output's <library>/<family>/<what> "
                             "(PLUGINS-SPEC 25), and the frame is x forward, y right, z down. An older record names its models and "
                             "its components another way (and, before version 6, has its positions and directions in the earlier "
                             "frame, y left, z up) and isn't read: calibrate again");
  }
  if (!j.contains("pipeline") || !j["pipeline"].is_object() || !j.contains("calibration") || !j["calibration"].is_array() ||
      !j.contains("models") || !j["models"].is_array() || !j.contains("runs") || !j["runs"].is_array()) {
    throw std::runtime_error(path.filename().string() +
                             " isn't a complete calibration record (pipeline, calibration, models, runs)");
  }
  for (const auto& r : j["runs"]) {
    if (!r.is_object() || !r.contains("id") || !r.contains("component") || !r.contains("procedure") || !r.contains("frames")) {
      throw std::runtime_error(path.filename().string() + " has a run without its id, component, procedure and frames");
    }
  }
  return j;
}

StoreContents contents_of_record(const Json& record) {
  StoreContents out;
  for (const auto& m : record.value("models", Json::array())) {
    Model model = Model::from_json(m);
    if (!model.id.empty()) out.models.push_back(std::move(model));
  }
  for (const auto& r : record.value("runs", Json::array())) {
    RunRecord run;
    run.id = r.value("id", "");
    run.head = r;
    run.head.erase("id");
    run.head.erase("frames");
    run.frames = frames_text(r["frames"]);
    out.runs.push_back(std::make_shared<const RunRecord>(std::move(run)));
  }
  return out;
}

namespace {

/// The components a list of steps names, in order: a step is a component's ID or {"step", "component", ...}.
std::vector<std::string> step_plugins(const Json& list) {
  std::vector<std::string> out;
  if (!list.is_array()) return out;
  for (const auto& s : list) {
    if (s.is_string()) out.push_back(s.get<std::string>());
    else if (s.is_object()) out.push_back(s.value("component", s.value("step", "")));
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

namespace {

/// The calibrations a record's models come from (each run's own, and each model's "by").
std::vector<std::string> record_components(const Json& record) {
  std::vector<std::string> need;
  auto add = [&](const std::string& p) {
    if (!p.empty() && std::find(need.begin(), need.end(), p) == need.end()) need.push_back(p);
  };
  for (const auto& r : record.value("runs", Json::array())) add(r.value("component", ""));
  for (const auto& m : record.value("models", Json::array())) {
    const std::string by = m.value("by", "");
    add(by.substr(0, by.find(':')));
  }
  return need;
}

/// Each component's declared inputs and outputs (by output ID).
using Declared = std::map<std::string, std::pair<std::vector<std::string>, std::vector<std::string>>>;
Declared declared_components() {
  Declared declared;
  for (const auto& d : describe_steps()) {  // a record's components and a pipeline's are steps: no source is asked
    auto& [ins, outs] = declared[d.value("id", "")];
    for (const auto& i : d.value("inputs", Json::array())) ins.push_back(i.value("id", ""));
    for (const auto& o : d.value("outputs", Json::array())) outs.push_back(o.value("id", ""));
  }
  return declared;
}

}  // namespace

std::vector<std::string> calibration_problems(const Json& record, const Json& pipeline, const Json& calibration) {
  std::vector<std::string> out;
  const auto need = record_components(record);
  // The component that made each model must be in the calibration in use: it is what applies the model.
  const auto have = step_plugins(calibration);
  std::vector<std::string> missing;
  for (const auto& p : need) {
    if (std::find(have.begin(), have.end(), p) == have.end()) missing.push_back(p);
  }
  if (!missing.empty()) {
    out.push_back("its models are " + joined(missing) + "'s, not in the calibration in use (" + joined(have) + ")");
  }
  // And the pipeline must give it what it was fitted on: each input a run kept is an output some step in use makes. Which step makes
  // it is not asked: an output's definition is the contract (PLUGINS-SPEC 3, D540).
  const Declared declared = declared_components();
  std::vector<std::string> given;
  for (const char* list : {"frameset", "eye"}) {
    for (const auto& step : step_plugins(pipeline.value(list, Json::array()))) {
      if (const auto it = declared.find(step); it != declared.end()) given.insert(given.end(), it->second.second.begin(), it->second.second.end());
    }
  }
  std::vector<std::string> absent;
  for (const auto& r : record.value("runs", Json::array())) {
    for (const auto& in : r.value("inputs", Json::array())) {
      const std::string id = in.value("id", "");
      if (!id.empty() && std::find(given.begin(), given.end(), id) == given.end() && std::find(absent.begin(), absent.end(), id) == absent.end()) {
        absent.push_back(id);
      }
    }
  }
  if (!absent.empty()) out.push_back("no step in use gives " + joined(absent) + ", which it was fitted on");
  return out;
}

std::vector<std::string> calibration_pipeline_differences(const Json& record, const Json& pipeline) {
  std::vector<std::string> out;
  const auto need = record_components(record);
  // What it read (PLUGINS-SPEC 8.7): those components' inputs, as they declare them, and the runs' own
  // lists. Only the steps that make it, or feed a step that does, count: a step it never read from
  // (the lids, for a gaze calibration) makes no difference.
  const Declared declared = declared_components();
  std::vector<std::string> read;
  for (const auto& p : need) {
    if (const auto it = declared.find(p); it != declared.end()) read.insert(read.end(), it->second.first.begin(), it->second.first.end());
  }
  for (const auto& r : record.value("runs", Json::array())) {
    for (const auto& in : r.value("inputs", Json::array())) read.push_back(in.value("id", ""));
  }
  auto has = [](const std::vector<std::string>& v, const std::string& x) { return std::find(v.begin(), v.end(), x) != v.end(); };
  // The steps of a list that feed what it read: a step that makes it, then whatever feeds that
  // step, until nothing more is added. A step whose component isn't here counts (it may).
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
  // An input whose definition has changed since the run (its hash: the fields and the scope) is a note: a field added to a stable output
  // changes it too, and the model may not use what changed.
  std::vector<std::string> changed;
  for (const auto& r : record.value("runs", Json::array())) {
    for (const auto& in : r.value("inputs", Json::array())) {
      const std::string id = in.value("id", "");
      const OutputDef* now = OutputCatalog::instance().find(id);
      if (in.contains("hash") && now && in["hash"].get<std::uint64_t>() != now->hash && std::find(changed.begin(), changed.end(), id) == changed.end()) {
        changed.push_back(id);
      }
    }
  }
  if (!changed.empty()) out.push_back(joined(changed) + (changed.size() > 1 ? " are" : " is") + " defined differently from when it was fitted");
  const Json their = record.value("pipeline", Json::object());
  for (const char* list : {"frameset", "eye"}) {
    const auto a = feeding(step_plugins(their.value(list, Json::array())));
    const auto b = feeding(step_plugins(pipeline.value(list, Json::array())));
    if (a != b) {
      out.push_back(std::string("its ") + list + " steps that feed it were " + joined(a) + "; in use: " + joined(b));
    }
  }
  return out;
}

Refit refit_calibration(const RunRecord& run, const Json& overrides) {
  Refit out;
  const Json& head = run.head;
  const Json frames = Json::parse(run.frames);
  const std::string name = head.value("component", "");
  auto calibration = CalibrationRegistry::instance().create(name);
  if (!calibration) throw std::runtime_error("the calibration \"" + name + "\" isn't loaded");
  // The calibration, alone, with the run's settings and the changes asked for.
  Settings settings;
  const std::string prefix = settings_address(CalibrationInfo::kArea, name);
  Declarations d(settings, prefix, name, 1);
  calibration->declare(d);
  ComponentDeclaration declared = d.take();
  // The rig it used (PLUGINS-SPEC 8.9): its count, every camera, and what they share (the screen, the head's tolerance); and the
  // subject's population, as the run had them.
  declare_rig_cameras(settings);
  declare_subject(settings);
  const Json run_settings = head.value("settings", Json::object());
  settings.load_json(run_settings, ChangeOrigin::Code);
  if (overrides.is_object()) {
    for (const auto& [path, value] : overrides.items()) {
      const std::string err = settings.set_json(path, value, ChangeOrigin::Code);
      if (!err.empty()) throw std::runtime_error(err);
    }
  }
  // Its inputs, from a stand-in that provides what the run has, in the same views.
  ComponentDeclaration standin;
  standin.step = "calibration record";
  for (const auto& in : head.value("inputs", Json::array())) {
    const std::string id = in.value("id", "");
    const OutputDef* def = output_def(id);
    if (!def && in.contains("definition")) {
      // A module's output, the module not loaded: the run's own definition (PLUGINS-SPEC 18.10).
      OutputCatalog::instance().add_carried({output_def_from_json(in["definition"])}, "calibration record");
      def = output_def(id);
    }
    if (!def) throw std::runtime_error("this build has no output " + id);
    if (in.value("hash", std::uint64_t{0}) != def->hash) {
      throw std::runtime_error(id + " is defined differently in this build than when the run was made");
    }
    standin.provides.push_back({def, ""});
  }
  std::vector<Eye> eyes;
  for (const auto& v : frames.value("views", Json::array())) eyes.push_back(eye_named(v.get<std::string>()));
  if (eyes.empty()) eyes = {Eye::Left, Eye::Right};
  SampleLayoutPtr layout;
  try {
    layout = SampleLayout::build({standin, declared}, eyes);
  } catch (const LayoutError& e) {
    std::string why;
    for (const auto& p : e.problems()) why += (why.empty() ? "" : "; ") + p;
    throw std::runtime_error("the run's inputs don't fit " + name + ": " + why);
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
  std::vector<TaggedSample> samples;
  for (const auto& row : frames.value("rows", Json::array())) {
    auto block = SampleBlock::make(layout);
    block->info.frame_number = row[0].get<std::uint64_t>();
    block->info.time = as_number(row[1]);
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
    samples.push_back({row[2].get<int>(), Target{row[3].get<double>(), row[4].get<double>()},
                       std::shared_ptr<const SampleBlock>(std::move(block))});
  }
  // Placed by hand: what the person placed is every frame's tag (there's one).
  const Json placed = head.value("placed", Json());
  if (!placed.is_null()) {
    for (auto& t : samples) t.placed = placed;
  }
  // Which eyes saw each target (PLUGINS-SPEC 20.4).
  std::vector<TargetEyes> seen;
  for (const auto& e : head.value("target_eyes", Json::array()))
    seen.push_back(target_eyes(e.is_string() ? e.get<std::string>() : ""));
  std::vector<int> pass_of;  // which pass of the grid each target is in; none: one pass
  for (const auto& p : head.value("target_pass", Json::array())) pass_of.push_back(p.is_number_integer() ? p.get<int>() : 0);
  for (auto& t : samples) {
    const auto k = static_cast<std::size_t>(t.target);
    t.seen_by = t.target >= 0 && k < seen.size() ? seen[k] : TargetEyes::Both;
    t.pass = t.target >= 0 && k < pass_of.size() ? pass_of[k] : 0;
  }
  ModelStore models;
  for (const auto& m : head.value("models_before", Json::array())) models.set(Model::from_json(m));
  const std::string procedure = head.value("procedure", "");
  const auto snapshot = settings.snapshot();  // its rig (PLUGINS-SPEC 8.14), from the run's settings
  // From the run's settings, with any changed, and its head model (PLUGINS-SPEC 8.12, 8.14).
  place_eye_targets(samples, *snapshot, models.get(out::HeadModel::kId).get());
  out.result = calibration->fit(procedure, samples, Models(&models), *snapshot);
  keep_unseen_eye(out.result, seen_by(samples), models);  // one eye's: the other's as they were then
  // The error on frames it was not fitted on, as a run made it (PLUGINS-SPEC 8.8.6), from the same frames and settings.
  if (out.result.ok) {
    out.estimate = estimate_error(*calibration, procedure, samples, models, *snapshot);
  } else {
    out.estimate.why = "not fitted";
  }
  attach_estimate(out.result.models, out.estimate);
  out.component = name;
  out.procedure = procedure;
  const Json mode = head.value("eyes", Json());
  out.eyes = mode.is_string() ? mode.get<std::string>() : "binocular";
  out.targets_by = targets_known_by(head.value("fixations", Json()), head.value("targets_file", Json()));  // known on a file: still so
  out.samples = samples.size();
  return out;
}

}  // namespace oi
