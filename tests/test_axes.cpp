// The head, world and rig frame and the signs of its angles (SPEC 9.2, 9.3; issue #85): x forward, y to
// the subject's right, z down, right-handed. So the right-hand rule is the subject's rule: a turn
// about z (down) is yaw, + to the right; about y (right), pitch, + up (a turn about the right-hand
// axis moves the nose up); about x (forward), roll and torsion, + clockwise as the subject sees
// (right ear down). The Euler angles of a rotation are the plain conversion of its quaternion, with
// no negation, for eyes, head, cameras and trackers alike.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cmath>

#include "openiris/eye_model.hpp"
#include "openiris/eye_places.hpp"
#include "openiris/euler.hpp"
#include "openiris/rendered_eye.hpp"
#include "openiris/rig.hpp"

using namespace oi;
using Catch::Matchers::WithinAbs;

namespace {

constexpr Vec3 kForward{.x = 1.0, .y = 0.0, .z = 0.0};
constexpr Vec3 kRight{.x = 0.0, .y = 1.0, .z = 0.0};
constexpr Vec3 kDown{.x = 0.0, .y = 0.0, .z = 1.0};
constexpr double kTolerance = 1e-9;

void same(const Vec3& a, const Vec3& b, double tol = kTolerance) {
  CHECK_THAT(a.x, WithinAbs(b.x, tol));
  CHECK_THAT(a.y, WithinAbs(b.y, tol));
  CHECK_THAT(a.z, WithinAbs(b.z, tol));
}

}  // namespace

TEST_CASE("the frame: forward is +x, the subject's right is +y, down is +z, and up is -z", "[axes]") {
  same(fick_direction(0, 0), kForward);
  const Vec3 right = fick_direction(20, 0);
  CHECK(right.y > 0.3);
  CHECK_THAT(right.z, WithinAbs(0.0, kTolerance));
  const Vec3 left = fick_direction(-20, 0);
  CHECK(left.y < -0.3);
  const Vec3 up = fick_direction(0, 20);
  CHECK(up.z < -0.3);  // up is -z
  CHECK_THAT(up.y, WithinAbs(0.0, kTolerance));
  const Vec3 down = fick_direction(0, -20);
  CHECK(down.z > 0.3);
  // Fick's direction: (cos v cos h, cos v sin h, -sin v).
  const double h = 25 * kPi / 180, v = -15 * kPi / 180;
  same(fick_direction(25, -15), Vec3{.x = std::cos(v) * std::cos(h), .y = std::cos(v) * std::sin(h), .z = -std::sin(v)});
  // The axes are right-handed: forward × right = down.
  same(cross(kForward, kRight), kDown);
}

TEST_CASE("the angles: yaw + to the right, pitch + up, roll and torsion + clockwise as the subject sees", "[axes]") {
  // One rotation about each axis, right-hand, 10 degrees: the plain Euler angle is that one's.
  const Quaternion yaw = quaternion_from_euler_zyx({.z = 10.0, .y = 0.0, .x = 0.0});
  const Quaternion pitch = quaternion_from_euler_zyx({.z = 0.0, .y = 10.0, .x = 0.0});
  const Quaternion roll = quaternion_from_euler_zyx({.z = 0.0, .y = 0.0, .x = 10.0});
  // Yaw: the nose turns to the right.
  CHECK(rotate(yaw, kForward).y > 0.1);
  CHECK_THAT(rotate(yaw, kForward).z, WithinAbs(0.0, kTolerance));
  // Pitch: the nose turns up (-z).
  CHECK(rotate(pitch, kForward).z < -0.1);
  CHECK_THAT(rotate(pitch, kForward).y, WithinAbs(0.0, kTolerance));
  // Roll: the right ear (+y) goes down (+z).
  CHECK(rotate(roll, kRight).z > 0.1);
  CHECK_THAT(rotate(roll, kForward).y, WithinAbs(0.0, kTolerance));
  // And back, with no sign anywhere.
  const Euler y = euler_zyx_from_quaternion(yaw), p = euler_zyx_from_quaternion(pitch), r = euler_zyx_from_quaternion(roll);
  CHECK_THAT(y.z, WithinAbs(10.0, 1e-9));
  CHECK_THAT(p.y, WithinAbs(10.0, 1e-9));
  CHECK_THAT(r.x, WithinAbs(10.0, 1e-9));
  CHECK_THAT(y.y, WithinAbs(0.0, 1e-9));
  CHECK_THAT(p.z, WithinAbs(0.0, 1e-9));
  CHECK_THAT(r.z, WithinAbs(0.0, 1e-9));
}

TEST_CASE("Fick angles are the plain Euler angles of the orientation, for any gaze and torsion", "[axes]") {
  for (const double h : {0.0, 10.0, -12.0, 25.0, -30.0, 40.0}) {
    for (const double v : {0.0, 7.0, -15.0, 20.0, 35.0}) {
      for (const double t : {0.0, 4.0, -3.0}) {
        INFO("h " << h << ", v " << v << ", torsion " << t);
        const Quaternion q = fick_quaternion(h, v, t);
        const Euler e = euler_zyx_from_quaternion(q);
        CHECK_THAT(e.z, WithinAbs(h, 1e-9));
        CHECK_THAT(e.y, WithinAbs(v, 1e-9));
        CHECK_THAT(e.x, WithinAbs(t, 1e-9));
        const Quaternion again = quaternion_from_euler_zyx({.z = h, .y = v, .x = t});
        CHECK_THAT(std::abs(again.w * q.w + again.x * q.x + again.y * q.y + again.z * q.z), WithinAbs(1.0, 1e-12));
        // The line of sight is the orientation's forward.
        same(rotate(q, kForward), fick_direction(h, v));
        // The Fick angles of that direction.
        const Target back = fick_of(fick_direction(h, v));
        CHECK_THAT(back.h, WithinAbs(h, 1e-9));
        CHECK_THAT(back.v, WithinAbs(v, 1e-9));
      }
    }
  }
}

TEST_CASE("the eye's torsion: + is clockwise as the subject sees, right ear down, about the line of sight", "[axes]") {
  const Quaternion q = eye_orientation(fick_direction(0, 0), 5.0);
  CHECK(rotate(q, kRight).z > 0.05);  // the eye's right side goes down
  CHECK_THAT(listing_torsion(q), WithinAbs(5.0, 1e-9));
  CHECK_THAT(euler_zyx_from_quaternion(q).x, WithinAbs(5.0, 1e-9));
  // Torsion about an oblique line of sight is still about that line.
  const Vec3 line = fick_direction(20, 10);
  const Quaternion o = eye_orientation(line, -4.0);
  same(rotate(o, kForward), line);
  CHECK_THAT(listing_torsion(o), WithinAbs(-4.0, 1e-9));
}

TEST_CASE("alpha is nasal: the line of sight minus the model's axis, + to the subject's right", "[axes]") {
  // The pupil's axis is the line of sight turned by alpha_turn: alpha_h 5 puts the axis 5° to the left.
  CHECK(rotate(alpha_turn(5.0, 0.0), kForward).y < 0);
  CHECK(rotate(alpha_turn(-5.0, 0.0), kForward).y > 0);
  // alpha_v 3: the axis 3° below the line of sight (+z).
  CHECK(rotate(alpha_turn(0.0, 3.0), kForward).z > 0);
}

TEST_CASE("the eyes' places: the left eye is on the subject's left, -y", "[axes]") {
  const EyePlaces places = usual_eye_places();
  CHECK(places[0].y < -30.0);
  CHECK(places[1].y > 30.0);
  // Looking at a target straight ahead on a screen: each eye turns toward the nose (parallax).
  CHECK(eye_target({0, 0}, places[0], 600.0).h > 1.0);
  CHECK(eye_target({0, 0}, places[1], 600.0).h < -1.0);
  // A target at the level of the point between the eyes: an eye below it (+z) looks up at it, one above it (-z) down.
  const Vec3 below{.x = 0.0, .y = 0.0, .z = 5.0};
  CHECK(eye_target({0, 0}, below, 600.0).v > 0.1);
  const Vec3 above{.x = 0.0, .y = 0.0, .z = -5.0};
  CHECK(eye_target({0, 0}, above, 600.0).v < -0.1);
}

TEST_CASE("the head's move: left is -y, up is -z, roll + right ear down", "[axes]") {
  const Pose rest;
  const Pose moved = head_slipped(rest, 2.0, 1.5, 0.0);
  CHECK_THAT(moved.translation.y, WithinAbs(-2.0, kTolerance));  // 2 mm to the left
  CHECK_THAT(moved.translation.z, WithinAbs(-1.5, kTolerance));  // 1.5 mm up
  const Pose rolled = head_slipped(rest, 0.0, 0.0, 10.0);
  CHECK_THAT(euler_zyx_from_quaternion(rolled.rotation).x, WithinAbs(10.0, 1e-9));
  CHECK(rotate(rolled.rotation, kRight).z > 0.1);  // right ear down
  // The eyes seen to have moved to the left and up, 2 and 1.5 mm, are the head's move left 2, up 1.5.
  const EyePlaces places = usual_eye_places();
  std::array<std::optional<Vec3>, kEyeCount> seen = {Vec3{.x = 0, .y = -2.0, .z = -1.5}, Vec3{.x = 0, .y = -2.0, .z = -1.5}};
  HeadMove move;
  REQUIRE(head_move_from_eyes(places, seen, 0.0, move));
  CHECK_THAT(move.left_mm, WithinAbs(2.0, 1e-9));
  CHECK_THAT(move.up_mm, WithinAbs(1.5, 1e-9));
  CHECK_THAT(move.roll_deg, WithinAbs(0.0, 1e-9));
  // The right ear down: the right eye (+y) goes down (+z), the left eye (-y) up (-z).
  seen = {Vec3{.x = 0, .y = 0.0, .z = -1.0}, Vec3{.x = 0, .y = 0.0, .z = 1.0}};
  REQUIRE(head_move_from_eyes(places, seen, 0.0, move));
  CHECK(move.roll_deg > 1.0);
  const EyePlaces turned = moved_places(places, HeadMove{.left_mm = 0.0, .up_mm = 0.0, .roll_deg = 10.0});
  CHECK(turned[1].z > 1.0);   // the right eye down
  CHECK(turned[0].z < -1.0);  // the left eye up
}

TEST_CASE("the rig: a camera's place is forward, right, down; its angles are the subject's", "[axes]") {
  CameraRig rig = default_camera_rig(0);
  rig.x = 50.0;
  rig.y = 30.0;   // 30 mm to the subject's right
  rig.z = 10.0;   // 10 mm below the point between the eyes
  rig.yaw = 180.0;  // facing the subject
  rig.pitch = 0.0;
  rig.roll = 0.0;
  const Pose pose = rig_from_camera(rig);
  same(pose.translation, Vec3{.x = 50.0, .y = 30.0, .z = 10.0});
  const Camera camera = rig_camera(rig);
  same(camera.forward(), Vec3{.x = -1.0, .y = 0.0, .z = 0.0}, 1e-9);
  // Facing the subject, the camera's right is the subject's left, and down is down.
  same(camera.right(), Vec3{.x = 0.0, .y = -1.0, .z = 0.0}, 1e-9);
  same(camera.down(), kDown, 1e-9);
  // Pitch + is up: the camera looks up (-z).
  rig.pitch = 10.0;
  CHECK(rig_camera(rig).forward().z < -0.1);
  // Yaw 170: the camera turned 10° to the right of facing the subject's... from straight back: forward.y of a
  // camera facing back and turned to the subject's right (yaw + right) points to the camera's own side.
  rig.pitch = 0.0;
  rig.yaw = 170.0;
  CHECK(rig_camera(rig).forward().y > 0.1);
  // A camera put in front of an eye, below it and to the eye's right (azimuth +, elevation -).
  const Vec3 eye{.x = 0.0, .y = 31.5, .z = 0.0};
  const CameraRig facing = camera_facing(default_camera_rig(1), eye, 55.0, 10.0, -20.0);
  CHECK(facing.x > 40.0);
  CHECK(facing.y > eye.y);   // to the eye's right
  CHECK(facing.z > 10.0);    // below: +z
}

TEST_CASE("the rendered eyes follow it: the truth's gaze, orientation and angles agree with the axes", "[axes]") {
  RenderedEyeParams p;
  p.model = RenderedModel::Simple;
  for (const Eye eye : kEyes) {
    const RenderedEyeTruth truth = rendered_eye_truth(p, 0, eye, rendered_eye_looking(eye, 0.0, 12.0, -7.0, p));
    CHECK_THAT(truth.h, WithinAbs(12.0, 1e-9));
    CHECK_THAT(truth.v, WithinAbs(-7.0, 1e-9));
    CHECK(truth.gaze.y > 0.1);   // to the right
    CHECK(truth.gaze.z > 0.05);  // below
    const Euler e = euler_zyx_from_quaternion(truth.orientation);
    CHECK_THAT(e.z, WithinAbs(12.0, 1e-6));
    CHECK_THAT(e.y, WithinAbs(-7.0, 1e-6));
  }
  // The subject's left eye is on its left, -y.
  CHECK(rendered_subject_eye(p, Eye::Left).y < -30.0);
  CHECK(rendered_subject_eye(p, Eye::Right).y > 30.0);
}
