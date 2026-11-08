// The host clock: one steady time base, in seconds, for everything in a process (spec 17.1).
#pragma once

#include <chrono>
#include <thread>

namespace oi {

/// Seconds on the host's steady clock since the process started.
double now();

/// Sleeps until a time on the now() clock. Sleeps most of the way, then spins briefly, because
/// operating system sleeps overshoot by up to a millisecond or more.
void sleep_until(double t);

}  // namespace oi
