// What each component reads and produces, and how it describes itself (PLUGINS-SPEC 2, 3.10, 11,
// 18.1): the catalog behind the in-app help and the `components.describe` command. Read from the
// components' own declarations (declare()), so it can't drift from what they do.
#pragma once

#include <string>

#include <nlohmann/json.hpp>

namespace oi {

/// Every component of the plugins that are on and the core (frame-set stages, eye stages in slot
/// order, calibration, analysis), with its descriptions, what it reads and produces, its procedures,
/// its settings and the plugin that gives it (`plugin`: "core" or a plugin's name): each from a
/// temporary instance declaring itself, so components not in use are listed too. With `id`, only
/// that component; empty array if unknown.
nlohmann::json describe_components(const std::string& id = {});

/// The kinds of components, in the order frames go through them (PLUGINS-SPEC 2): for each, `kind`
/// (as in describe_components), `name` (plural, for a list), `one` (singular), `short` (a few words),
/// `user` and `developer` (the two levels of description, PLUGINS-SPEC 11.2).
nlohmann::json component_kinds();

}  // namespace oi
