// What an external surface promises (#80, docs/interfaces.md): a name that a script, a profile, a
// recording or another program uses is `stable` (it only grows: new names, new choices; a break
// needs a new integer version) or `changing` (anything may change). The default is `changing`:
// nothing is promised by accident, someone writes it down.
//
// Commands (CommandRegistry::set_stable), settings (Settings::mark) and components
// (Declarations::mark) carry a Mark; an output definition has its `status` ("stable" is stable,
// "draft" and "proposed" count as changing; mark_of in output_store.hpp).
#pragma once

#include <cstdint>

namespace oi {

enum class Mark : std::uint8_t { Changing, Stable };

/// "changing", "stable".
inline const char* to_string(Mark mark) { return mark == Mark::Stable ? "stable" : "changing"; }

}  // namespace oi
