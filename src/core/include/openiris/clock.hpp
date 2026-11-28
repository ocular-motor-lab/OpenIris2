// The host clock: one steady time base, in seconds, for everything in a process (spec 17.1).
#pragma once

#include <chrono>
#include <string>
#include <thread>

namespace oi {

/// The engine's own clock: seconds since the program started (not since a recording began, not the time of day). Every
/// `host_time` is on it (SPEC 9.5).
double now();

/// The time of day at `host_time` seconds on now()'s clock, with its UTC offset and milliseconds, as ISO 8601: for example
/// "2026-11-27T14:32:07.250-08:00". Of 0, the wall-clock anchor of every host_time (the sidecar's `host_time_zero`).
std::string wall_clock_text(double host_time);

/// Sleeps until a time on the now() clock. Sleeps most of the way, then spins briefly, because
/// operating system sleeps overshoot by up to a millisecond or more.
void sleep_until(double t);

}  // namespace oi
