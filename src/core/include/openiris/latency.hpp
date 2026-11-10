// The built-in latency test (spec 17.2), after Anderson, Cooper & Otero-Millan (2026), "A method
// for measuring closed-loop latency in gaze-contingent rendering without extra equipment",
// Behavior Research Methods 58, 16, https://doi.org/10.3758/s13428-025-02864-3.
//
// The tracker films a screen with two simulated pupils. The first moves along a set path (a
// triangle wave, up and down). The second is drawn at the tracker's measured vertical position of
// the first. The lag between the two recorded traces is the latency of the whole loop: camera,
// processing, transmission, rendering and display.
//
// This file has the analyses, and a simulated loop (camera + stimulus program + display) that
// knows its true latency, so the analyses can be validated without hardware. With a real camera
// (milestone 2), the same analyses run on real recordings.
#pragma once

#include <cstdint>
#include <memory>
#include <vector>

#include "openiris/source.hpp"

namespace oi {

class Tracker;

/// One sample of the two traces: time (s), and the vertical positions of the first (moving) and
/// second (gaze-contingent) pupils, in any common unit.
struct LatencyTrace {
  std::vector<double> t;
  std::vector<double> y1;
  std::vector<double> y2;
};

struct LatencyResult {
  // Matching each display update (the paper's first analysis): the distribution of delays
  // between a change of the first pupil and the same position appearing in the second.
  std::size_t updates = 0;
  double median = 0;  ///< seconds
  double mean = 0;
  double sd = 0;
  double p95 = 0;
  // The lag that best aligns the two traces (second analysis, the robust form of the paper's
  // cross-correlation): one number.
  double alignment = 0;  ///< seconds
  // Velocity-based estimate per sample, for tracker rates close to the display rate.
  double velocity_median = 0;  ///< seconds
};

/// Runs the three analyses. `max_lag` bounds the search (seconds).
LatencyResult analyze_latency(const LatencyTrace& trace, double max_lag = 0.2);

/// The simulated loop's parameters.
struct LatencySimulation {
  double camera_rate = 1000.0;  ///< Hz
  double display_rate = 144.0;  ///< Hz
  double display_delay = 0.0;   ///< Extra delay from a frame being ready to it showing, s (scan-out, panel).
  double added_delay = 0.0;     ///< Extra delay added by the stimulus program, s (the paper's validation).
  double speed = 120.0;         ///< Speed of the first pupil, px/s.
  double amplitude = 60.0;      ///< Half the vertical range, px.
  int width = 320;
  int height = 240;
  double noise = 1.0;
};

/// A camera filming the simulated screen, plus the simulated stimulus program and display. The
/// stimulus program listens to the tracker's samples (call attach() after the tracker uses this
/// source) and draws the second pupil at the first pupil's measured position.
class LatencySimulationSource : public FrameSource {
 public:
  explicit LatencySimulationSource(LatencySimulation sim = {});
  ~LatencySimulationSource() override;

  [[nodiscard]] std::string name() const override { return "latency simulation"; }
  [[nodiscard]] std::vector<CameraInfo> cameras() const override;
  [[nodiscard]] Capabilities capabilities() const override;
  [[nodiscard]] std::array<EyeRegion, kEyeCount> eye_mapping() const override;
  void start(Pacing pacing) override;
  void stop() override;
  bool grab(int camera, Frame& frame) override;

  /// Connects the simulated stimulus program to the tracker's live samples.
  void attach(Tracker& tracker);
  void detach();

  /// The true latency of the simulated loop: the lag between what the display showed for the
  /// first pupil and the same position shown for the second, from the display's own history.
  /// Median (and mean) over frames shown after `skip` seconds (the start isn't steady).
  [[nodiscard]] double true_latency(double skip = 0.5, double* mean = nullptr) const;
  /// The same, every frame's latency, sorted: on a loaded machine they spread over several
  /// display frames, and a median alone jumps a whole display frame.
  [[nodiscard]] std::vector<double> true_latencies(double skip = 0.5) const;
  /// The display's history as a trace (ground truth), for comparison.
  [[nodiscard]] LatencyTrace display_trace() const;

 private:
  struct State;
  std::unique_ptr<State> state_;
};

/// Runs the simulated latency test for `seconds` on a tracker (idle), and analyzes the tracked
/// traces after the first 0.5 s. `truth` receives the simulation's true median latency,
/// `truth_mean` its mean: under load the loop's latency varies, and the alignment tracks the mean.
/// `truths`: every frame's true latency, sorted.
LatencyResult run_latency_simulation(Tracker& tracker, const LatencySimulation& sim, double seconds,
                                     double* truth = nullptr, double* truth_mean = nullptr,
                                     std::vector<double>* truths = nullptr);

}  // namespace oi
