#include "openiris/eye_places.hpp"

#include <cmath>

#include "openiris/euler.hpp"
#include "openiris/eye_model.hpp"
#include "openiris/measures.hpp"

namespace oi {

bool fick_to_screen(double h_deg, double v_deg, double distance, double& x, double& y) {
  const double h = h_deg * kRadPerDeg, v = v_deg * kRadPerDeg;
  // The line of sight (Fick: turned h about the vertical, then v up): forward cos v cos h, right
  // cos v sin h, up sin v; it meets the screen where forward = distance.
  const double forward = std::cos(v) * std::cos(h);
  if (!(forward > 1e-9) || !(distance > 0)) return false;
  x = distance * std::cos(v) * std::sin(h) / forward;
  y = distance * std::sin(v) / forward;
  return true;
}

void screen_to_fick(double x, double y, double distance, double& h_deg, double& v_deg) {
  h_deg = std::atan2(x, distance) * kDegPerRad;
  v_deg = std::atan2(y, std::hypot(distance, x)) * kDegPerRad;
}

EyePlaces usual_eye_places() { return usual_eye_places(kTypicalEyeDistanceMm); }

EyePlaces usual_eye_places(double eye_distance_mm) {
  const double half = eye_distance_mm / 2;
  return {Vec3{.x = 0, .y = -half, .z = 0}, Vec3{.x = 0, .y = half, .z = 0}};  // the left eye to the subject's left, -y
}

EyePlaces moved_places(const EyePlaces& places, const HeadMove& move) {
  const double cy = (places[0].y + places[1].y) / 2, cz = (places[0].z + places[1].z) / 2;
  const double c = std::cos(move.roll_deg * kRadPerDeg), s = std::sin(move.roll_deg * kRadPerDeg);
  EyePlaces out = places;
  for (auto& p : out) {
    const double y = p.y - cy, z = p.z - cz;  // about the point midway, around the forward axis
    p.y = cy - move.left_mm + c * y - s * z;  // left is -y, up is -z; the roll right-hand about x (right ear down +)
    p.z = cz - move.up_mm + s * y + c * z;
  }
  return out;
}

EyePlaces eyes_in_world(const EyePlaces& places, const HeadMove& move) {
  return move.cameras_on_head ? places : moved_places(places, move);
}

bool head_move_from_eyes(const EyePlaces& places, const std::array<std::optional<Vec3>, kEyeCount>& moved,
                         double held_roll_deg, HeadMove& out) {
  const auto& l = moved[0];
  const auto& r = moved[1];
  if (l && r) {
    // Where each eye is now: the point midway moved, and the line between them turned.
    const double ly = places[0].y + l->y, lz = places[0].z + l->z, ry = places[1].y + r->y, rz = places[1].z + r->z;
    out.left_mm = -(l->y + r->y) / 2;
    out.up_mm = -(l->z + r->z) / 2;
    // The line from the left eye to the right one, turned about the forward axis (right-hand: right ear down +); its angle in the (y, z) plane is near 0, away from the branch cut.
    out.roll_deg = (std::atan2(rz - lz, ry - ly) - std::atan2(places[1].z - places[0].z, places[1].y - places[0].y)) * kDegPerRad;
    return true;
  }
  if (!l && !r) return false;
  // One eye: the head moved so that this eye is where it's seen, with the roll held.
  const int e = l ? 0 : 1;
  const Vec3& d = l ? *l : *r;
  out = {.left_mm = 0, .up_mm = 0, .roll_deg = held_roll_deg};
  const Vec3 turned = moved_places(places, out)[static_cast<std::size_t>(e)];
  const Vec3& at = places[static_cast<std::size_t>(e)];
  out.left_mm = turned.y - (at.y + d.y);
  out.up_mm = turned.z - (at.z + d.z);
  return true;
}

Target eye_target(const Target& at, const Vec3& place, double distance) {
  double x = 0, y = 0;
  // Far away, or not on the screen: as seen from between the eyes.
  if (!std::isfinite(distance) || !fick_to_screen(at.h, at.v, distance, x, y)) return at;
  // The target from the eye: forward, to the subject's right (+y) and up (-z).
  Target t;
  screen_to_fick(x - place.y, y + place.z, distance - place.x, t.h, t.v);
  return t;
}

bool eye_to_screen(double h_deg, double v_deg, const Vec3& place, double distance, double& x, double& y) {
  if (!fick_to_screen(h_deg, v_deg, distance - place.x, x, y)) return false;
  x += place.y;  // the eye is place.y to the subject's right
  y -= place.z;  // and place.z below the point between the eyes
  return true;
}

/// The Fick angles (deg) of the direction `d` (unit).
Target fick_of(const Vec3& d) {
  Target t;
  angles_of_direction(d, t.h, t.v);
  return t;
}

/// A direction (Fick, deg) in the rig's frame, in the axes of the head `rig_from_head`.
Target turned_into(const Target& t, const Pose& rig_from_head) {
  return fick_of(inverse(rig_from_head).turn(fick_direction(t.h, t.v)));
}

/// A target shown at `at` (Fick, from the point between the eyes, on the screen at `distance`), as
/// an eye at `place` (the rig's frame) sees it in the frame of a head at `head` (PLUGINS-SPEC 8.12
/// parts 3 and 5): the eye's own direction to it, turned into the head's axes, as gaze is measured.
Target target_in_head(const Target& at, const Vec3& place, double distance, const Pose& head) {
  return turned_into(eye_target(at, place, distance), head);
}

}  // namespace oi
