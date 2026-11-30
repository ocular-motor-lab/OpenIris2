// What each component reads and produces, and how it describes itself (PLUGINS-SPEC 2, 3.10, 11,
// 18.1): the catalog behind the in-app help and the `components.describe` command. Read from the
// components' own declarations (declare()), so it can't drift from what they do.
#pragma once

#include <string>

#include <nlohmann/json.hpp>

namespace oi {

/// Every component of the plugins that are on and the core (sources and file readers, frame-set stages,
/// eye stages in slot order, calibration, analysis), with its family and method (its `id` is `<who>.<family>.<method>`,
/// PLUGINS-SPEC 25.2), its descriptions, what it reads and produces, the families of what it gives
/// (`gives_families`: for people; they need not be its own), its procedures, its settings (each with
/// `family` when it is a family's shared one, `standard` when it is declared from one) and the plugin
/// that gives it (`plugin`: "core" or a plugin's name): each from a temporary instance declaring
/// itself, so components not in use are listed too. A source (kind "source") also says `files`, `reader`,
/// `devices`, `camera_type`, `source_object` and its `min_cameras` and `max_cameras`; one that can't be made
/// without a person's files gives no settings, and one refused for where its settings are says why
/// (`problem`). With `id`, only that component; empty array if unknown.
nlohmann::json describe_components(const std::string& id = {});

/// The same without the sources: the components a profile's lists name (the stages, the calibrations, the
/// analysis). For what asks only about steps: describing every source makes each one, and the sample videos'
/// opens its files.
nlohmann::json describe_steps(const std::string& id = {});

/// The kinds of components, in the order frames go through them (PLUGINS-SPEC 2): for each, `kind`
/// (as in describe_components), `name` (plural, for a list), `one` (singular), `short` (a few words),
/// `user` and `developer` (the two levels of description, PLUGINS-SPEC 11.2).
nlohmann::json component_kinds();

/// The families declared (PLUGINS-SPEC 25.1, families.hpp), the core's first: for each, `name`, `function`
/// (what it does, in words), `plugin` (what declared it: "core" or a plugin's name) and `settings`, the
/// ones its members share (as a setting is described, with `per_eye` and `mark`).
nlohmann::json describe_families();

}  // namespace oi
