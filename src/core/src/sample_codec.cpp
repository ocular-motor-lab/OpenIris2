#include "openiris/sample_codec.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <stdexcept>

#include <zstd.h>

namespace oi {

namespace {

using Json = nlohmann::json;

Json number(double v) { return std::isnan(v) ? Json(nullptr) : Json(v); }
double number_of(const Json& j, const char* key) {
  const auto it = j.find(key);
  return it != j.end() && it->is_number() ? it->get<double>() : kNaN;
}

std::string hex64(std::uint64_t v) {
  char buf[17];
  std::snprintf(buf, sizeof buf, "%016llx", static_cast<unsigned long long>(v));
  return buf;
}

std::uint64_t fnv1a(const std::string& s) {
  std::uint64_t h = 1469598103934665603ULL;
  for (unsigned char c : s) {
    h ^= c;
    h *= 1099511628211ULL;
  }
  return h;
}

/// The field table's numbers of each output, in layout order: how many there are.
std::size_t numbers_of(const SampleLayout& layout, const OutputDef* def) {
  std::size_t n = 0;
  for (const auto& c : layout.field_table()) {
    if (c.output == def) n += static_cast<std::size_t>(c.length);
  }
  return n;
}

}  // namespace

Json describe_layout(const SampleLayout& layout) {
  Json views = Json::array();
  for (int v = 0; v < layout.view_count(); ++v) views.push_back(to_string(layout.view_eye(v)));
  std::vector<bool> analysis(layout.producers().size(), false);
  Json entries = Json::array();
  for (const auto& e : layout.entries()) {
    if (e.producer >= 0 && static_cast<std::size_t>(e.producer) < analysis.size()) analysis[static_cast<std::size_t>(e.producer)] = e.analysis;
    entries.push_back({{"id", e.def->id},
                       {"hash", hex64(e.def->hash)},
                       {"producer", e.producer},
                       {"instances", e.count},
                       {"numbers", numbers_of(layout, e.def)}});
  }
  Json producers = Json::array();
  for (std::size_t k = 0; k < layout.producers().size(); ++k) {
    producers.push_back({{"plugin", layout.producers()[k]},
                         {"prefix", k < layout.producer_prefixes().size() ? layout.producer_prefixes()[k] : std::string()},
                         {"analysis", static_cast<bool>(analysis[k])}});
  }
  // Each output's definition, so a client without the module that made one still reads it
  // (PLUGINS-SPEC 18.10).
  Json definitions = Json::array();
  std::vector<const OutputDef*> seen;
  for (const auto& e : layout.entries()) {
    if (std::find(seen.begin(), seen.end(), e.def) != seen.end()) continue;
    seen.push_back(e.def);
    definitions.push_back(output_def_json(*e.def));
  }
  Json d = {{"views", views}, {"producers", producers}, {"entries", entries}, {"definitions", definitions}};
  d["generation"] = hex64(fnv1a(d.dump()));
  return d;
}

SampleLayoutPtr layout_from_description(const Json& d, std::vector<std::string>* unknown) {
  if (!d.is_object() || !d.contains("views") || !d.contains("producers") || !d.contains("entries")) {
    throw std::invalid_argument("not a sample layout's description");
  }
  // Definitions this process doesn't have (a module loaded only by the engine): registered from
  // the description. One whose ID means something else here is left out with its entries.
  for (const auto& def : d.value("definitions", Json::array())) {
    const std::string id = def.value("id", std::string());
    if (id.empty() || OutputCatalog::instance().find(id) != nullptr) continue;
    try {
      OutputCatalog::instance().add({output_def_from_json(def)}, "remote");
    } catch (const std::exception&) {
      // left out below, as unknown
    }
  }
  std::vector<Eye> eyes;
  for (const auto& v : d["views"]) eyes.push_back(v == "right" ? Eye::Right : Eye::Left);
  std::vector<PluginDeclaration> plugins;
  for (const auto& p : d["producers"]) {
    PluginDeclaration decl;
    decl.plugin = p.value("plugin", std::string());
    decl.prefix = p.value("prefix", std::string());
    decl.analysis = p.value("analysis", false);
    plugins.push_back(std::move(decl));
  }
  for (const auto& e : d["entries"]) {
    const std::string id = e.value("id", std::string());
    const int producer = e.value("producer", -1);
    const OutputDef* def = OutputCatalog::instance().find(id);
    // The same ID with other fields isn't the same output: leave it out rather than misread it.
    if (!def || hex64(def->hash) != e.value("hash", std::string()) || producer < 0 ||
        producer >= static_cast<int>(plugins.size())) {
      if (unknown) unknown->push_back(id);
      continue;
    }
    plugins[static_cast<std::size_t>(producer)].provides.push_back({def, {}});
  }
  return SampleLayout::build(plugins, std::move(eyes));
}

Json sample_info_json(const SampleInfo& info, int views) {
  Json v = Json::array();
  for (int i = 0; i < views && i < kMaxViews; ++i) {
    const ViewInfo& w = info.views[static_cast<std::size_t>(i)];
    v.push_back({{"tracked", w.tracked},
                 {"camera", w.camera},
                 {"region", {{"x", w.region.x}, {"y", w.region.y}, {"width", w.region.width}, {"height", w.region.height}}},
                 {"corners", w.corners.set ? Json(w.corners.xy) : Json(nullptr)},
                 {"frame_number", w.frame_number},
                 {"hw_timestamp", number(w.hw_timestamp)},
                 {"display_pixels", w.display_pixels}});
  }
  return {{"sequence", info.sequence},
          {"frame_number", info.frame_number},
          {"source_position", info.source_position},
          {"hw_timestamp", number(info.hw_timestamp)},
          {"settings_version", info.settings_version},
          {"discontinuity", info.discontinuity},
          {"times",
           {{"arrival", number(info.times.arrival)},
            {"process_start", number(info.times.process_start)},
            {"process_end", number(info.times.process_end)},
            {"published", number(info.times.published)}}},
          {"views", v}};
}

void sample_info_from_json(const Json& j, SampleInfo& info) {
  info.sequence = j.value("sequence", std::uint64_t{0});
  info.frame_number = j.value("frame_number", std::uint64_t{0});
  info.source_position = j.value("source_position", std::int64_t{-1});
  info.hw_timestamp = number_of(j, "hw_timestamp");
  info.settings_version = j.value("settings_version", std::uint64_t{0});
  info.discontinuity = j.value("discontinuity", false);
  if (const auto t = j.find("times"); t != j.end() && t->is_object()) {
    info.times.arrival = number_of(*t, "arrival");
    info.times.process_start = number_of(*t, "process_start");
    info.times.process_end = number_of(*t, "process_end");
    info.times.published = number_of(*t, "published");
  }
  if (const auto vs = j.find("views"); vs != j.end() && vs->is_array()) {
    for (std::size_t i = 0; i < vs->size() && i < static_cast<std::size_t>(kMaxViews); ++i) {
      const Json& w = (*vs)[i];
      ViewInfo& v = info.views[i];
      v.tracked = w.value("tracked", false);
      v.camera = w.value("camera", -1);
      if (const auto r = w.find("region"); r != w.end() && r->is_object()) {
        v.region = {r->value("x", 0), r->value("y", 0), r->value("width", 0), r->value("height", 0)};
      }
      v.corners.set = w.contains("corners") && w["corners"].is_array() && w["corners"].size() == 8;
      if (v.corners.set) v.corners.xy = w["corners"].get<std::array<double, 8>>();
      v.frame_number = w.value("frame_number", std::uint64_t{0});
      v.hw_timestamp = number_of(w, "hw_timestamp");
      v.display_pixels = w.value("display_pixels", 0);
    }
  }
}

Json full_sample_json(const SampleBlock& s, const std::string& generation) {
  // Every number of the field table, in order (little-endian float64: every platform built for).
  std::vector<double> numbers;
  for (const auto& c : s.layout().field_table()) {
    for (int i = 0; i < c.length; ++i) numbers.push_back(read_number(s, c, i));
  }
  const std::size_t raw = numbers.size() * sizeof(double);
  std::vector<char> packed(ZSTD_compressBound(raw));
  const std::size_t z = ZSTD_compress(packed.data(), packed.size(), numbers.data(), raw, 1);
  if (ZSTD_isError(z)) throw std::runtime_error("can't compress a sample");
  std::string fields;
  append_base64(fields, packed.data(), z);
  return {{"layout", generation},
          {"info", sample_info_json(s.info, s.layout().view_count())},
          {"format", "float64-zstd"},
          {"fields", std::move(fields)}};
}

std::unique_ptr<SampleBlock> sample_from_json(const Json& full, const Json& description, const SampleLayoutPtr& layout) {
  if (!layout || !full.is_object() || full.value("format", std::string()) != "float64-zstd") {
    throw std::invalid_argument("not a full sample");
  }
  const auto packed = base64_decode(full.value("fields", std::string()));
  const unsigned long long raw = ZSTD_getFrameContentSize(packed.data(), packed.size());
  if (raw == ZSTD_CONTENTSIZE_ERROR || raw == ZSTD_CONTENTSIZE_UNKNOWN || raw % sizeof(double) != 0) {
    throw std::invalid_argument("a full sample's fields aren't readable");
  }
  std::vector<double> numbers(static_cast<std::size_t>(raw / sizeof(double)));
  const std::size_t got = ZSTD_decompress(numbers.data(), static_cast<std::size_t>(raw), packed.data(), packed.size());
  if (ZSTD_isError(got) || got != raw) throw std::invalid_argument("a full sample's fields aren't readable");

  auto block = SampleBlock::make(layout);
  sample_info_from_json(full.value("info", Json::object()), block->info);
  // Each output's columns in this layout: written from its numbers, in the same order.
  std::map<std::string, std::vector<const FieldColumn*>> runs;
  for (const auto& c : layout->field_table()) runs[c.output->id].push_back(&c);
  std::size_t at = 0;
  for (const auto& e : description.at("entries")) {
    const auto n = e.value("numbers", std::size_t{0});
    if (at + n > numbers.size()) throw std::invalid_argument("a full sample has fewer numbers than its layout");
    const auto it = runs.find(e.value("id", std::string()));
    if (it != runs.end()) {
      std::size_t mine = 0;
      for (const FieldColumn* c : it->second) mine += static_cast<std::size_t>(c->length);
      if (mine == n) {
        std::size_t k = at;
        for (const FieldColumn* c : it->second) {
          for (int i = 0; i < c->length; ++i) write_number(*block, *c, i, numbers[k++]);
        }
      }
    }
    at += n;  // an output this build doesn't have: skipped
  }
  return block;
}

void append_base64(std::string& out, const void* bytes, std::size_t n) {
  static constexpr char kDigits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  const auto* data = static_cast<const std::uint8_t*>(bytes);
  out.reserve(out.size() + (n + 2) / 3 * 4);
  std::size_t i = 0;
  for (; i + 2 < n; i += 3) {
    const std::uint32_t v = (std::uint32_t{data[i]} << 16) | (std::uint32_t{data[i + 1]} << 8) | data[i + 2];
    out += kDigits[(v >> 18) & 63];
    out += kDigits[(v >> 12) & 63];
    out += kDigits[(v >> 6) & 63];
    out += kDigits[v & 63];
  }
  if (i < n) {
    const std::uint32_t v = (std::uint32_t{data[i]} << 16) | (i + 1 < n ? std::uint32_t{data[i + 1]} << 8 : 0);
    out += kDigits[(v >> 18) & 63];
    out += kDigits[(v >> 12) & 63];
    out += i + 1 < n ? kDigits[(v >> 6) & 63] : '=';
    out += '=';
  }
}

std::vector<std::uint8_t> base64_decode(const std::string& text) {
  auto value = [](char c) -> int {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
  };
  std::vector<std::uint8_t> out;
  out.reserve(text.size() / 4 * 3);
  std::uint32_t acc = 0;
  int bits = 0;
  for (char c : text) {
    if (c == '=') break;
    const int v = value(c);
    if (v < 0) throw std::invalid_argument("not base64");
    acc = (acc << 6) | static_cast<std::uint32_t>(v);
    bits += 6;
    if (bits >= 8) {
      bits -= 8;
      out.push_back(static_cast<std::uint8_t>((acc >> bits) & 0xFF));
    }
  }
  return out;
}

}  // namespace oi
