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

/// The kinds of plugins, in the order frames go through them (PLUGINS-SPEC 2): for each, `kind`
/// (as in describe_plugins), `name` (plural, for a list), `one` (singular), `short` (a few words),
/// `user` and `developer` (the two levels of description, PLUGINS-SPEC 11.2).
nlohmann::json plugin_kinds();

}  // namespace oi
