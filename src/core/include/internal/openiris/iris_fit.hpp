// The eye model fitted from eye movements, by the iris (PLUGINS-SPEC 8.8.4): each eye's globe placed
// where its iris unwraps the same on every frame but for torsion. The frames as it keeps them, the
// reference frame chosen from the frames alone, the loss (the mean peak correlation against the
// reference, both read through the same eye), and the search over where the globe shows and its
// size. The 3D eye model's procedure From eye movements uses them, as the hidden experiment does
// (tests/test_iris_fit.cpp).
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

#include "openiris/eye_model.hpp"
#include "openiris/frameset.hpp"
#include "openiris/geometry.hpp"
#include "openiris/iris_pattern.hpp"
#include "openiris/measures.hpp"

namespace oi {

/// One eye's frame as the fit keeps it: its pixels (shared, so copies are cheap and `view` stays
/// valid), the pupil and the glints as the steps found them.
struct IrisFrame {
  std::uint64_t frame = 0;
  std::shared_ptr<const std::vector<std::uint8_t>> pixels;
  GrayView view;  ///< Over `pixels`.
  Point pupil;
  double pupil_r = kNaN;         ///< px: the pupil ellipse's longest half-axis, as torsion reads it.
  std::vector<IrisMask> masks;   ///< The glints and their halos.
  double roundness = kNaN;       ///< The pupil ellipse's short axis over its long one.
  double speed = kNaN;           ///< px a frame, the pupil since the frame before (NaN: none just before).
  double time = kNaN;            ///< s, the camera's clock.
};

/// The iris as the fit reads it: torsion's rings and step (8.5.1), the shifts it searches.
inline constexpr int kIrisFitRings = 8;
inline constexpr int kIrisFitAngles = 360;
inline constexpr int kIrisFitMaxShift = 25;  ///< samples: 25° at 1° a sample.

/// The reference's frame of one eye, from the frames alone (no model, nothing known of the
/// recording): of the frames whose pupil moved no faster than the median (not in a saccade), the one
/// with the roundest pupil (the eye looking nearest the camera, its iris least foreshortened).
/// frames.size() when none has a pupil ellipse.
[[nodiscard]] std::size_t iris_reference_frame(const std::vector<IrisFrame>& frames);

/// The reference's frame for both eyes, one moment (each eye's index in its frames), so each eye's
/// torsion is zero at the same moment: of the frames both eyes have, both pupils no faster than
/// their medians, the one whose less round pupil is roundest. An eye's frames.size() when none.
/// `skip`: frame numbers not to choose (another reference, for how well the globe is known).
[[nodiscard]] std::array<std::size_t, kEyeCount> iris_reference_frames(const std::array<std::vector<IrisFrame>, kEyeCount>& frames,
                                                                      const std::vector<std::uint64_t>& skip = {});

/// The reference: frame `ref` read through `eye` (empty when it can't be).
[[nodiscard]] std::vector<float> iris_reference(const std::vector<IrisFrame>& frames, std::size_t ref, const Eye3D& eye);

/// Each frame's peak correlation with the reference (frame `ref` read through `eye`), the frame
/// read through the same eye; 0 where a frame isn't read.
[[nodiscard]] std::vector<double> iris_correlations(const std::vector<IrisFrame>& frames, std::size_t ref, const Eye3D& eye);

/// The loss: the mean of iris_correlations (a frame not read counts 0). The reference is read
/// through each eye tried, so it carries no model of its own.
[[nodiscard]] double iris_mean_correlation(const std::vector<IrisFrame>& frames, std::size_t ref, const Eye3D& eye);

/// The globe as the search moves it: where it shows (px) and its size (a positive number; what it
/// makes of the eye is the caller's).
struct Globe {
  double cx = 0, cy = 0, f = 0;
};

/// Nelder–Mead over (cx, cy, log f), maximizing `score`, from a simplex `step_px` and `step_f`
/// (relative) wide, for at most `evals` scores. The best found.
[[nodiscard]] Globe globe_nelder_mead(const Globe& start, const std::function<double(const Globe&)>& score, double step_px,
                                      double step_f, int evals);

/// A coarse look around the start first (every 15 px within ±`reach_px`, the size ×0.85, 1 and
/// 1.15: the correlation falls off within some 20 to 30 px), then Nelder–Mead from the best.
[[nodiscard]] Globe fit_globe(const Globe& start, const std::function<double(const Globe&)>& score, double reach_px, double step_px);

}  // namespace oi
