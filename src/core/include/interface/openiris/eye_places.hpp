// Where the eyes are, and where they look on a screen (PLUGINS-SPEC 8.12): the head's geometry, with
// no calibration in it. A target's Fick angles and the screen they meet, each eye's place, its own
// direction to a target (parallax), how the head has moved against the cameras. What the head steps,
// the calibrations and the simulated subjects (simulated_subject.hpp) all read.
#pragma once

#include <array>
#include <limits>
#include <optional>

#include "openiris/frameset.hpp"
#include "openiris/geometry.hpp"
#include "openiris/output_types.hpp"

namespace oi {

/// Where a target is: the Fick angles of the line of sight to it, in degrees from straight ahead
/// (h positive to the subject's right, v up; h first, then v), as gaze angles are (SPEC 10.8).
struct Target {
  double h = 0.0;
  double v = 0.0;
};

/// A target's distance so far that both eyes look along the same line (eye_target).
inline constexpr double kFarAway = std::numeric_limits<double>::infinity();

/// Where the line of sight at Fick angles (h, v) meets a flat screen square to straight ahead at
/// `distance` (PLUGINS-SPEC 8.3): x right, y up from the screen's center, in the distance's units.
/// x = distance·tan h, y = distance·tan v / cos h. False when the line doesn't reach the screen.
bool fick_to_screen(double h_deg, double v_deg, double distance, double& x, double& y);
/// The Fick angles (deg) of the line of sight through (x, y) on that screen.
void screen_to_fick(double x, double y, double distance, double& h_deg, double& v_deg);

/// Where each eye is (PLUGINS-SPEC 8.12): its center of rotation, mm, in the head's axes (x forward,
/// y to the subject's right, z down), from the point between where a typical head's eyes are. The
/// screen is square to x, at its distance from that point.
using EyePlaces = std::array<Vec3, kEyeCount>;
/// A typical head's eyes apart (centers of rotation): the head model's until a calibration finds
/// this subject's (PLUGINS-SPEC 8.14), never a setting.
inline constexpr double kTypicalEyeDistanceMm = 63.0;
/// Where a typical head's eyes are (PLUGINS-SPEC 8.14): the head model's default, half of
/// kTypicalEyeDistanceMm to each side. Approximate: no subject's eyes sit exactly there.
[[nodiscard]] EyePlaces usual_eye_places();
/// The same for a kind of eye: half of its population's eye distance to each side (the human's and Le Grand's are 63 mm).
[[nodiscard]] EyePlaces usual_eye_places(double eye_distance_mm);

/// How the head has moved against the cameras since a calibration found the eyes (PLUGINS-SPEC 8.12,
/// parts 2b and 4, the slip, `oi/head/slip`): the point midway between the eyes, left and up (mm), and the line
/// between them turned about it, around the head's forward axis (deg, right ear down +). Forward
/// and back, yaw and pitch aren't measured.
struct HeadMove {
  double left_mm = 0.0;
  double up_mm = 0.0;
  double roll_deg = 0.0;
  /// The eyes' cameras are fixed to the head (`rig.camera<N>.fixed_to`: goggles, a headset): they
  /// slipped on it, and the head didn't move against the world. False: fixed to the world (a desk),
  /// the head moved.
  bool cameras_on_head = false;
};
/// The eyes' cameras are all fixed to the head (the rig's `fixed_to`; `on_world`: per eye, its camera is fixed to the world):
/// what moved is then the cameras, slipping on the head, and not the head, which the slip's output doesn't say.
[[nodiscard]] inline bool cameras_on_head(const std::array<bool, kEyeCount>& on_world) { return !on_world[0] && !on_world[1]; }
/// The eyes found at `places`, moved with the head: where they are against the cameras.
[[nodiscard]] EyePlaces moved_places(const EyePlaces& places, const HeadMove& move);
/// Where the eyes are against the world, and so against a screen in it: moved with the head when the
/// cameras are fixed to the world; where the calibration found them when the cameras are fixed to
/// the head, since then they slipped and the head stayed.
[[nodiscard]] EyePlaces eyes_in_world(const EyePlaces& places, const HeadMove& move);
/// The head's move from how far each eye at `places` seems to have moved (mm, head frame; only y and
/// z are read; none: not seen): the point midway between them, and the line between them turning.
/// One eye seen: its move, with the roll `held_roll_deg`. False when neither is.
bool head_move_from_eyes(const EyePlaces& places, const std::array<std::optional<Vec3>, kEyeCount>& moved,
                         double held_roll_deg, HeadMove& out);

/// The Fick angles (deg) of the line of sight from an eye at `place` to a target seen at Fick
/// angles `at` from the point between the eyes, on the screen at `distance` mm: the eye's own
/// direction to it (parallax: at 600 mm, the center target is about 3° nasal for each eye).
[[nodiscard]] Target eye_target(const Target& at, const Vec3& place, double distance);
/// The Fick angles (deg) of the direction `d` (unit).
[[nodiscard]] Target fick_of(const Vec3& d);
/// A direction (Fick, deg) in the rig's frame, in the axes of the head `rig_from_head`.
[[nodiscard]] Target turned_into(const Target& t, const Pose& rig_from_head);
/// A target shown at `at` (Fick, from the point between the eyes, on the screen at `distance`), as an eye at
/// `place` (the rig's frame) sees it in the frame of a head at `head`: the eye's own direction to it, turned
/// into the head's axes, as gaze is measured.
[[nodiscard]] Target target_in_head(const Target& at, const Vec3& place, double distance, const Pose& head);
/// Where the line of sight from an eye at `place`, at Fick angles (h, v), meets the screen at
/// `distance`: x right, y up, from its center, mm. False when it doesn't reach the screen.
bool eye_to_screen(double h_deg, double v_deg, const Vec3& place, double distance, double& x, double& y);

}  // namespace oi
