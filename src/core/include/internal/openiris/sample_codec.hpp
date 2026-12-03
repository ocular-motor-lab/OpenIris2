// Samples in full, for an interface on another computer (ENGINE-SPEC 5.9): it rebuilds the
// engine's sample layout from a description, with its own output types, and fills blocks of it
// from the numbers the engine sends, so it reads a remote sample with the same read<…>() calls as
// a local one (overlays: contours, glints, eyelids, the face).
//
//   engine:  samples.layout → describe_layout(layout);  each sample → full_sample_json(block)
//   client:  layout_from_description(description);      sample_from_json(full, description, layout)
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "openiris/output_store.hpp"

namespace oi {

/// How samples are laid out: each view's eye, the producers in the order they run, and the outputs
/// in layout order with their definition's hash, their instances and how many numbers they have in
/// the field table. "generation" names this layout: it changes when the layout does.
nlohmann::json describe_layout(const SampleLayout& layout);

/// The same layout, from a description, with this build's output types. Outputs it doesn't have (an
/// unknown ID, or the same ID with other fields: another hash) are left out, and named in `unknown`.
/// Throws std::invalid_argument when the description isn't one.
SampleLayoutPtr layout_from_description(const nlohmann::json& description, std::vector<std::string>* unknown = nullptr);

/// A sample in full: {"layout": generation, "info": {frame, times, views…}, "format": "float64-zstd",
/// "fields": base64}, the fields being every number of the layout's field table, in order, as
/// little-endian float64, zstd-compressed.
nlohmann::json full_sample_json(const SampleBlock& sample, const std::string& generation);

/// A sample from full_sample_json(), in a standalone block of `layout` (made from `description` by
/// layout_from_description). The numbers of outputs the layout left out are skipped. Throws
/// std::invalid_argument when it doesn't fit the description.
std::unique_ptr<SampleBlock> sample_from_json(const nlohmann::json& full, const nlohmann::json& description,
                                              const SampleLayoutPtr& layout);

/// What's known about a sample besides its outputs, as JSON, and back.
nlohmann::json sample_info_json(const SampleInfo& info, int views);
void sample_info_from_json(const nlohmann::json& j, SampleInfo& info);

/// Standard base64 (RFC 4648), for bytes in JSON.
void append_base64(std::string& out, const void* data, std::size_t size);
/// Throws std::invalid_argument on characters that aren't base64.
std::vector<std::uint8_t> base64_decode(const std::string& text);

}  // namespace oi
