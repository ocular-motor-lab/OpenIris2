// Gaze smoothed with zero phase: the first step that reads ahead (PLUGINS-SPEC 23.3, 23.8 step 3).
#pragma once

namespace oi {

/// Registers "smoothing.gaze.smooth": each eye's gaze averaged over the samples within ±window ms of each one
/// (pipeline.smoothing.gaze.smooth.window, 20 ms), the samples after it read ahead, so its outputs come that
/// much later than the live path's.
void register_smoothing_steps();

}  // namespace oi
