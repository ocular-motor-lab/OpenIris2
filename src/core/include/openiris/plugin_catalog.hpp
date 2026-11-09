// What each plugin reads and produces, and how it describes itself (PLUGINS-SPEC 2, 3.10, 11): the
// catalog behind the in-app help and the `plugins.describe` command. Read from the plugins' own
// declarations (declare()), so it can't drift from what they do.
#pragma once

#include <string>

#include <nlohmann/json.hpp>

namespace oi {

/// Every plugin in this build (frame-set stages, eye stages in slot order, calibration, analysis),
/// with its descriptions, what it reads and produces, its procedures and its settings: each from a
/// temporary instance declaring itself, so plugins not in use are listed too. With `id`, only that
/// plugin; empty array if unknown.
nlohmann::json describe_plugins(const std::string& id = {});

}  // namespace oi
