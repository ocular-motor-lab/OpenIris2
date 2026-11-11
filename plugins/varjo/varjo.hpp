// Varjo headsets (docs/spec/VARJO-SPEC.md): the headset's eye cameras as a source, the head's pose
// that comes with each of their frames, and Varjo's own gaze beside OpenIris's.
//
// The source ("varjo") delivers the images; the pose and Varjo's gaze reach the two whole-frame
// steps ("head.varjo", "eyes.varjo") through this plugin's frame record: the source writes what
// came with each frame before the frame is delivered, the steps read it by the frame's number
// (VARJO-SPEC 3). One Varjo source runs at a time in a program.
//
// Axes: Varjo's are right-handed, x right, y up, -z forward, meters (the SDK's convention), and its
// gaze rays are assumed +z forward (VARJO-SPEC 9, question 5). OpenIris's are SPEC 9.2's: x forward,
// y left, z up, mm.
#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <string>

#include "openiris/output_types.hpp"
#include "openiris/source.hpp"

namespace oi::varjo {

// ---------------------------------------------------------------------------------------------
// Varjo's axes to OpenIris's.

/// A head pose in OpenIris's world frame (SPEC 9.2): orientation and position.
struct HeadPose {
  Quaternion orientation;  ///< (w, x, y, z), the head frame's axes in the world's.
  Euler euler;             ///< Right-hand angles about z, then y, then x (oi/head/orientation's), deg.
  Vec3 position;           ///< mm.
};

/// Varjo's HMD pose (`varjo_StreamFrame::hmdPose`: the HMD in the world, a 4 x 4 matrix,
/// column-major, translation in elements 12 to 14, meters) as OpenIris's head pose.
[[nodiscard]] HeadPose head_pose_from_varjo(const double (&m)[16]);
/// The inverse, for the simulated headset: the matrix Varjo would give for a head pose.
void varjo_matrix_from_head(const Quaternion& orientation, const Vec3& position_mm, double (&m)[16]);

/// A Varjo gaze direction (x right, y up, +z forward) in the head frame (x forward, y left, z up),
/// normalized. NaN if it's zero.
[[nodiscard]] Vec3 head_direction_from_varjo_gaze(const double (&forward)[3]);
/// The inverse, for the simulated headset.
void varjo_gaze_from_head_direction(const Vec3& d, double (&forward)[3]);
/// The Fick angles (deg, h right, v up: oi/gaze/angles's) of a unit direction in the head frame.
void fick_angles(const Vec3& d, double& h_deg, double& v_deg);

// ---------------------------------------------------------------------------------------------
// What came with each frame: the record the source writes and the steps read.

/// Varjo's own eye tracking for one moment: each eye's gaze and pupil.
struct EyeSample {
  /// Varjo's status for the eye: 0 not tracked, 1 seen but not tracked (a saccade, a blink),
  /// 2 tracked but the headset moved since its calibration, 3 tracked (varjo_GazeEyeStatus).
  int status = 0;
  Vec3 direction;  ///< Head frame, unit.
  double pupil_mm = kNaN;
  double openness = kNaN;
};
struct GazeSample {
  double time = kNaN;  ///< Capture time, seconds on the frames' clock.
  std::array<EyeSample, 2> eyes;  ///< Left, right.
};

/// The frames' record: each frame's head pose by its number (the last kPoses frames), and
/// Varjo's gaze samples by time (the last kGazes). One writer for each (the source's frame thread,
/// its gaze thread), any number of readers, no locks: a reader that races a writer on a slot sees
/// the slot as missing, never a mix of two samples.
class FrameRecord {
 public:
  static constexpr int kPoses = 1024;
  static constexpr int kGazes = 256;

  /// A new run: everything written so far no longer counts (the source starting and stopping).
  void reset();

  /// The pose that came with frame `frame_number` (taken at `time`, the frame's hw_timestamp).
  void put_pose(std::uint64_t frame_number, double time, const HeadPose& pose);
  /// The pose of that frame, if it's in the record and its time is `time`.
  [[nodiscard]] bool pose(std::uint64_t frame_number, double time, HeadPose& out) const;

  void put_gaze(const GazeSample& g);
  /// The gaze sample nearest `time`, within `tolerance` seconds.
  [[nodiscard]] bool gaze_near(double time, double tolerance, GazeSample& out) const;

 private:
  static constexpr int kPoseValues = 10;  // orientation 4, euler 3, position 3
  static constexpr int kGazeValues = 1 + 2 * 6;  // time; per eye status, direction 3, pupil, openness
  struct PoseSlot {
    std::atomic<std::uint64_t> seq{0};  // odd while written
    std::atomic<std::uint64_t> run{0};
    std::atomic<std::uint64_t> frame{0};
    std::atomic<double> time{0};
    std::array<std::atomic<double>, kPoseValues> v{};
  };
  struct GazeSlot {
    std::atomic<std::uint64_t> seq{0};
    std::atomic<std::uint64_t> run{0};
    std::array<std::atomic<double>, kGazeValues> v{};
  };
  bool read_gaze(int slot, GazeSample& out) const;

  std::atomic<std::uint64_t> run_{1};
  std::array<PoseSlot, kPoses> poses_{};
  std::array<GazeSlot, kGazes> gazes_{};
  std::atomic<std::uint64_t> gaze_count_{0};
};

/// The program's record (one headset per computer, one Varjo source at a time).
FrameRecord& frame_record();

// ---------------------------------------------------------------------------------------------
// The simulated headset (VARJO-SPEC 4).

struct SimulatedParams {
  int width = 640;
  int height = 480;
  double frame_rate = 200.0;
  double head = 30.0;  ///< How far the head turns (yaw; pitch and roll less), deg.
  /// The posture the head moves around: people's yaw, pitch and roll (head_angles.hpp), deg.
  double rest_yaw = 0.0, rest_pitch = 0.0, rest_roll = 0.0;
  double eyes = 12.0;  ///< How far the eyes move in the head, deg.
  double noise = 2.0;  ///< Sensor noise, gray levels.
};

/// The simulated subject at one moment: the head in the world, each eye in the head.
struct SimulatedTruth {
  double yaw = 0, pitch = 0, roll = 0;  ///< People's head angles (head_angles.hpp), deg.
  Vec3 position;                         ///< SPEC 9.2, mm.
  std::array<double, 2> h{}, v{};        ///< Each eye's line of sight in the head, Fick, deg.
  std::array<double, 2> pupil_mm{};
};

/// Where the simulated subject looks: on its own (on false), or at a target (h, v in the head, deg:
/// VR targets move with the head).
struct Look {
  bool on = false;
  double h = 0, v = 0;
};

/// The subject at time t (seconds since the start of tracking: the frame's hw_timestamp).
[[nodiscard]] SimulatedTruth simulated_truth(double t, const SimulatedParams& p, const Look& look = {});

// ---------------------------------------------------------------------------------------------
// The source.

/// True when this build drives a real headset (Varjo's SDK was found).
[[nodiscard]] bool headset_supported();
/// The source "varjo": the headset's eye cameras, or the simulated headset
/// (source.varjo.input). Opens nothing until tracking starts.
FrameSourcePtr make_source();

/// Registers head.varjo and eyes.varjo.
void register_stages();

}  // namespace oi::varjo
