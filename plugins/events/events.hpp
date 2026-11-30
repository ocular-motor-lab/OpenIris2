// The events plugin: saccades and blinks, as analysis on the samples (PLUGINS-SPEC 7, 21).
#pragma once

namespace oi {

/// Registers "events.saccades.velocity" and "events.blinks.status", both run by default (a profile that names no
/// analysis runs them).
void register_event_analysis();

}  // namespace oi
