// The frame change's before/after table (issue #85): what the code's words-to-axes functions give
// on fixed inputs, written to a file so the build before the change and the build after it can be
// compared row by row. Hidden: it runs only by its tag and only when OI_FRAME_DUMP names the file.
//
//   OI_FRAME_DUMP=/path/table.tsv build/bin/openiris_tests "[.frame-dump]"
//
// Each row: name, kind, numbers. The kind says how the row must change when the head, world and
// rig frame goes from x forward / y left / z up to x forward / y right / z down (compare_frame.py):
//   ang    angles, pixels, mm along a word: identical
//   vec    a position or direction in the frame: y and z negated
//   quat   a rotation between two flipped frames (head, world, eye): y and z negated
//   quatL  a rotation from an unflipped frame (the camera's) to a flipped one: turned by a half turn about x after
//   quatR  from a flipped frame to an unflipped one: before a half turn about x
//   eul    right-hand Euler angles (z, y, x) of a quat row: z and y negated, x identical
// OI_DUMP_NEW_FRAME: 0 in the old build, 1 in the new one, where the inputs that are vectors and rotations
// in the frame are the same physical ones, so flipped as the change flips them.
#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <initializer_list>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "openiris/eye_model.hpp"
#include "openiris/clock.hpp"
#include "openiris/frame.hpp"
#include "openiris/eye_places.hpp"
#include "openiris/euler.hpp"
#include "openiris/rendered_eye.hpp"
#include "openiris/rig.hpp"
#include "openiris/tracker.hpp"
#include "rendered_support.hpp"

#ifndef OI_DUMP_NEW_FRAME
#define OI_DUMP_NEW_FRAME 1
#endif

using namespace oi;

namespace {

constexpr bool kNewFrame = OI_DUMP_NEW_FRAME != 0;

/// An input given in the old frame, as the frame in effect has it.
Vec3 in(const Vec3& v) { return kNewFrame ? Vec3{.x = v.x, .y = -v.y, .z = -v.z} : v; }
Quaternion in(const Quaternion& q) { return kNewFrame ? Quaternion{.w = q.w, .x = q.x, .y = -q.y, .z = -q.z} : q; }
class Table {
 public:
  void row(const std::string& name, const char* kind, std::initializer_list<double> values) {
    out_ << name << '\t' << kind;
    char buffer[40];
    for (const double v : values) {
      std::snprintf(buffer, sizeof buffer, "\t%.12g", v);
      out_ << buffer;
    }
    out_ << '\n';
  }
  void vec(const std::string& name, const Vec3& v) { row(name, "vec", {v.x, v.y, v.z}); }
  void quat(const std::string& name, const Quaternion& q) {
    row(name, "quat", {q.w, q.x, q.y, q.z});
    const Euler e = euler_zyx_from_quaternion(q);
    row(name + ".euler", "eul", {e.z, e.y, e.x});
  }
  void quat_left(const std::string& name, const Quaternion& q) { row(name, "quatL", {q.w, q.x, q.y, q.z}); }
  void quat_right(const std::string& name, const Quaternion& q) { row(name, "quatR", {q.w, q.x, q.y, q.z}); }
  void ang(const std::string& name, std::initializer_list<double> values) { row(name, "ang", values); }
  [[nodiscard]] std::string text() const { return out_.str(); }

 private:
  std::ostringstream out_;
};

struct HV {
  double h, v;
};
constexpr HV kGaze[] = {{0, 0}, {10, 0}, {0, 10}, {-12, 7}, {25, -15}, {-30, 20}, {40, 35}};
constexpr double kTorsion[] = {0.0, 4.0, -3.0};

std::string label(const char* what, double a, double b, double c) {
  char buffer[100];
  std::snprintf(buffer, sizeof buffer, "%s(%g,%g,%g)", what, a, b, c);
  return buffer;
}

void eye_angles(Table& t) {
  for (const HV g : kGaze) {
    t.vec(label("fick_direction", g.h, g.v, 0), fick_direction(g.h, g.v));
    for (const double tor : kTorsion) {
      const Quaternion q = fick_quaternion(g.h, g.v, tor);
      t.quat(label("fick_quaternion", g.h, g.v, tor), q);
      t.ang(label("listing_torsion(fick_quaternion)", g.h, g.v, tor), {listing_torsion(q)});
      const Quaternion e = eye_orientation(fick_direction(g.h, g.v), tor);
      t.quat(label("eye_orientation", g.h, g.v, tor), e);
      t.ang(label("listing_torsion(eye_orientation)", g.h, g.v, tor), {listing_torsion(e)});
      t.vec(label("line_of_sight", g.h, g.v, tor), line_of_sight(fick_direction(g.h, g.v), 5.0, -3.0, tor));
    }
    for (const HV other : kGaze) t.ang(label("fick_angle_between", g.h, g.v, other.h * 1000 + other.v), {fick_angle_between(g.h, g.v, other.h, other.v)});
    const Target at = fick_of(fick_direction(g.h, g.v));
    t.ang(label("fick_of(fick_direction)", g.h, g.v, 0), {at.h, at.v});
    // A direction given in the frame: the same physical one.
    const Target of_vec = fick_of(in(unit(Vec3{.x = 1.0, .y = 0.3 * g.h / 40.0, .z = 0.2 * g.v / 40.0})));
    t.ang(label("fick_of(vector)", g.h, g.v, 0), {of_vec.h, of_vec.v});
  }
  t.quat("kappa_turn(5,-3)", kappa_turn(5.0, -3.0));
  t.quat("kappa_turn(-5,2)", kappa_turn(-5.0, 2.0));
  // The turns the 3D eye applies, as angles of a quaternion.
  t.ang("euler_zyx_from_quaternion(plain z 30 y 20 x 10)", {euler_zyx_from_quaternion(quaternion_from_euler_zyx({.z = 30, .y = 20, .x = 10})).z});
}

void screens_and_places(Table& t) {
  for (const HV g : kGaze) {
    double x = 0, y = 0;
    if (fick_to_screen(g.h, g.v, 600.0, x, y)) t.ang(label("fick_to_screen(600)", g.h, g.v, 0), {x, y});
    double h = 0, v = 0;
    screen_to_fick(x, y, 600.0, h, v);
    t.ang(label("screen_to_fick", x, y, 600), {h, v});
    for (const Vec3 place : {Vec3{.x = 0, .y = 31.5, .z = 0.3}, Vec3{.x = 0, .y = -31.5, .z = -0.3}, Vec3{.x = 1.0, .y = 20.0, .z = -1.5}}) {
      const Vec3 p = in(place);
      const Target e = eye_target({g.h, g.v}, p, 600.0);
      t.ang(label("eye_target", g.h, g.v, place.y * 100 + place.z), {e.h, e.v});
      double sx = 0, sy = 0;
      if (eye_to_screen(g.h, g.v, p, 600.0, sx, sy)) t.ang(label("eye_to_screen", g.h, g.v, place.y * 100 + place.z), {sx, sy});
      // A head turned a little and shifted, in the frame: the same physical pose.
      const Pose head{.rotation = in(quaternion_from_euler_zyx({.z = 7, .y = -4, .x = 3})), .translation = in(Vec3{.x = 2, .y = 3, .z = -1})};
      const Target in_head = target_in_head({g.h, g.v}, p, 600.0, head);
      t.ang(label("target_in_head", g.h, g.v, place.y * 100 + place.z), {in_head.h, in_head.v});
      const Target turned = turned_into({g.h, g.v}, head);
      t.ang(label("turned_into", g.h, g.v, 0), {turned.h, turned.v});
    }
  }
  const EyePlaces usual = usual_eye_places();
  t.vec("usual_eye_places.left", usual[0]);
  t.vec("usual_eye_places.right", usual[1]);
  const EyePlaces some = {in(Vec3{.x = 1, .y = 31, .z = 0.5}), in(Vec3{.x = 0, .y = -32, .z = -0.5})};
  // Words: left, up, roll right ear down.
  const HeadMove move{.left_mm = 2.0, .up_mm = -1.5, .roll_deg = 2.0, .cameras_on_head = false};
  const EyePlaces moved = moved_places(some, move);
  t.vec("moved_places.left", moved[0]);
  t.vec("moved_places.right", moved[1]);
  const EyePlaces world = eyes_in_world(some, move);
  t.vec("eyes_in_world.left", world[0]);
  // The eyes seen to have moved by (dy, dz) in the old frame.
  std::array<std::optional<Vec3>, kEyeCount> seen = {in(Vec3{.x = 0, .y = 2.2, .z = -1.1}), in(Vec3{.x = 0, .y = 1.8, .z = -1.9})};
  HeadMove out;
  REQUIRE(head_move_from_eyes(some, seen, 0.0, out));
  t.ang("head_move_from_eyes(both)", {out.left_mm, out.up_mm, out.roll_deg});
  seen[0].reset();
  REQUIRE(head_move_from_eyes(some, seen, 1.0, out));
  t.ang("head_move_from_eyes(right only, roll 1)", {out.left_mm, out.up_mm, out.roll_deg});
  const Pose at{.rotation = in(quaternion_from_euler_zyx({.z = 5, .y = 2, .x = 1})), .translation = in(Vec3{.x = 0, .y = 1, .z = 2})};
  const Pose slipped = head_slipped(at, 2.0, -1.5, 2.0);
  t.quat("head_slipped.rotation", slipped.rotation);
  t.vec("head_slipped.translation", slipped.translation);
  const Pose camera_slipped = cameras_slipped(at, 2.0, -1.5, 2.0);
  t.quat("cameras_slipped.rotation", camera_slipped.rotation);
  t.vec("cameras_slipped.translation", camera_slipped.translation);
}

void rigs(Table& t) {
  for (int eye = 0; eye < 2; ++eye) {
    CameraRig rig = default_camera_rig(eye);
    rig.x = 50.0;
    rig.y = in(Vec3{.x = 0, .y = 12.0, .z = 0}).y;
    rig.z = in(Vec3{.x = 0, .y = 0, .z = -8.0}).z;
    rig.yaw = 170.0;
    rig.pitch = 12.0;
    rig.roll = -5.0;
    const std::string n = "rig" + std::to_string(eye);
    const Pose pose = rig_from_camera(rig);
    t.quat_left(n + ".rig_from_camera.rotation", pose.rotation);
    t.vec(n + ".rig_from_camera.translation", pose.translation);
    const Camera camera = rig_camera(rig);
    t.vec(n + ".camera.forward", camera.forward());
    t.vec(n + ".camera.right", camera.right());
    t.vec(n + ".camera.down", camera.down());
    // Set from axes (the frame's, the same physical ones), the angles that give them.
    CameraRig set = rig;
    set_camera_orientation(set, in(unit(Vec3{.x = -1.0, .y = 0.2, .z = 0.1})), in(unit(Vec3{.x = 0.1, .y = 1.0, .z = 0.0})));
    t.ang(n + ".set_camera_orientation", {set.yaw, set.pitch, set.roll});
    for (const double az : {0.0, 10.0, -20.0}) {
      for (const double el : {0.0, -15.0, 25.0}) {
        const Vec3 eye_at = usual_eye_places()[static_cast<std::size_t>(eye)];
        const CameraRig facing = camera_facing(default_camera_rig(eye), eye_at, 55.0, az, el);  // usual_eye_places() is already the frame's own
        t.vec(label((n + ".camera_facing position").c_str(), az, el, 0), Vec3{.x = facing.x, .y = facing.y, .z = facing.z});
        t.ang(label((n + ".camera_facing angles").c_str(), az, el, 0), {facing.yaw, facing.pitch, facing.roll});
      }
    }
  }
}

void eye_cameras(Table& t) {
  for (const double az : {0.0, 20.0, -35.0}) {
    for (const double el : {-10.0, 0.0, 30.0}) {
      for (const bool direct : {false, true}) {
        const EyeCamera c{.azimuth = az, .elevation = el, .roll = 7.0, .direct_view = direct};
        const EyeCameraAxes a = eye_camera_axes(c);
        const std::string n = label(direct ? "eye_camera_axes direct" : "eye_camera_axes mirrored", az, el, 7);
        t.vec(n + ".right", a.right);
        t.vec(n + ".down", a.down);
        t.vec(n + ".toward", a.toward);
        EyeCamera back = eye_camera_of_axes(a, direct);
        t.ang(n + ".of_axes", {back.azimuth, back.elevation, back.roll});
        EyeGeometry g;
        g.center_x = 160;
        g.center_y = 120;
        g.gain = 150;
        g.camera = c;
        g.kappa_h = 5.0;
        g.kappa_v = -2.0;
        for (const HV h : kGaze) {
          double x = 0, y = 0;
          if (eye_project(g, h.h, h.v, x, y)) {
            t.ang(n + label(".eye_project", h.h, h.v, 0), {x, y});
            double rh = 0, rv = 0;
            if (eye_unproject(g, x, y, rh, rv)) t.ang(n + label(".eye_unproject", h.h, h.v, 0), {rh, rv});
          }
        }
      }
    }
  }
  // An eye in the head seen by a camera.
  Eye3D eye;
  eye.rest_center = in(Vec3{.x = 0, .y = 31.5, .z = 0.3});
  CameraRig rig = default_camera_rig(0);
  eye.camera = rig_camera(rig);
  eye.kappa_h = 5.0;
  eye.kappa_v = -1.0;
  for (const HV g : kGaze) {
    for (const double tor : kTorsion) {
      double x = 0, y = 0;
      if (eye_project(eye, fick_direction(g.h, g.v), tor, x, y)) t.ang(label("eye3d.eye_project", g.h, g.v, tor), {x, y});
      t.vec(label("eye3d.pupil_axis_of", g.h, g.v, tor), pupil_axis_of(eye, fick_direction(g.h, g.v), tor));
      double rh = 0, rv = 0;
      (void)rh, (void)rv;
      Vec3 axis;
      if (eye_pupil_axis(eye, x, y, axis)) t.vec(label("eye3d.eye_pupil_axis", g.h, g.v, tor), axis);
    }
  }
  double az = 0, el = 0, dist = 0;
  camera_seen_from(rig_camera(rig), eye.rest_center, az, el, dist);
  t.ang("camera_seen_from", {az, el, dist});
  EyeCamera seen;
  double d = 0;
  if (camera_from_globe(rig_camera(rig), eye.rest_center, false, seen, d)) t.ang("camera_from_globe", {seen.azimuth, seen.elevation, seen.roll, d});
  const EyeCamera along = camera_seen_along(in(unit(Vec3{.x = 1.0, .y = 0.3, .z = -0.2})), in(unit(Vec3{.x = 0.0, .y = 0.2, .z = 1.0})), false);
  t.ang("camera_seen_along", {along.azimuth, along.elevation, along.roll});
}

void rendered(Table& t) {
  for (const RenderedSetup setup : {RenderedSetup::Goggles, RenderedSetup::Desk, RenderedSetup::Headset}) {
    for (const RenderedCameraRig rig : {RenderedCameraRig::OnePerEye, RenderedCameraRig::BothEyes, RenderedCameraRig::Five}) {
      RenderedEyeParams p;
      p.setup = setup;
      p.rig = rig;
      p.model = RenderedModel::Simple;
      p.head_y = in(Vec3{.x = 0, .y = 2.0, .z = 0}).y;  // 2 mm to the left
      p.head_z = in(Vec3{.x = 0, .y = 0, .z = -1.5}).z;  // 1.5 mm up
      p.head_roll = 2.0;
      const std::string n = std::string("rendered ") + std::string(to_string(setup)) + " " + std::to_string(static_cast<int>(rig));
      for (const Eye eye : kEyes) t.vec(n + " subject_eye " + std::string(to_string(eye)), rendered_subject_eye(p, eye));
      for (int camera = 0; camera < rendered_camera_count(p); ++camera) {
        const CameraRig cr = rendered_camera_rig(p, camera);
        const std::string c = n + " camera " + std::to_string(camera);
        const Pose pose = rig_from_camera(cr);
        t.vec(c + " position", Vec3{.x = cr.x, .y = cr.y, .z = cr.z});
        t.quat_left(c + " rig_from_camera", pose.rotation);
        t.ang(c + " yaw pitch roll", {cr.yaw, cr.pitch, cr.roll});
        for (const auto& view : rendered_eyes_of(p, camera)) {
          for (const HV g : {HV{0, 0}, HV{10, 5}, HV{-15, -10}}) {
            const RenderedEyeTruth truth = rendered_eye_truth(p, camera, view.eye, rendered_eye_looking(view.eye, 0.3, g.h, g.v, p));
            const std::string k = c + " " + std::string(to_string(view.eye)) + label(" truth", g.h, g.v, 0);
            t.ang(k + " pupil px", {truth.pupil_x, truth.pupil_y, truth.pupil_area});
            t.ang(k + " hvt", {truth.h, truth.v, truth.torsion});
            t.vec(k + " gaze", truth.gaze);
            t.vec(k + " optical_axis", truth.optical_axis);
            t.quat(k + " orientation", truth.orientation);
            for (int led = 0; led < truth.leds; ++led) {
              for (int i = 0; i < 4; ++i) {
                const PurkinjeImage& pi = truth.purkinje[static_cast<std::size_t>(led)][static_cast<std::size_t>(i)];
                t.ang(k + " led" + std::to_string(led) + " P" + std::to_string(i + 1), {pi.x, pi.y});
              }
            }
          }
        }
      }
    }
  }
}

/// FNV-1a of a rendered frame's pixels: a picture that didn't change byte for byte hashes the same.
double picture_hash(const Frame& f) {
  std::uint64_t h = 1469598103934665603ull;
  for (int y = 0; y < f.height(); ++y) {
    const std::uint8_t* row = f.row(y);
    for (int x = 0; x < f.width(); ++x) h = (h ^ row[x]) * 1099511628211ull;
  }
  return static_cast<double>(h >> 12);  // 52 bits: exact in a double
}

/// The rendered pictures themselves: every setup, rig and light, a head moved and rolled, both models.
/// They look the same from the same eye whatever the axes are called: identical, byte for byte.
void pictures(Table& t) {
  for (const RenderedModel model : {RenderedModel::Simple, RenderedModel::RayTraced}) {
    for (const RenderedSetup setup : {RenderedSetup::Goggles, RenderedSetup::Headset, RenderedSetup::Desk, RenderedSetup::Dpi}) {
      for (const RenderedCameraRig rig : {RenderedCameraRig::OnePerEye, RenderedCameraRig::OneEye, RenderedCameraRig::BothEyes,
                                          RenderedCameraRig::ThreePerEye, RenderedCameraRig::Five}) {
        if (model == RenderedModel::RayTraced && rig != RenderedCameraRig::OnePerEye && rig != RenderedCameraRig::BothEyes) continue;
        for (const RenderedLights lights : {RenderedLights::One, RenderedLights::Two, RenderedLights::Ring, RenderedLights::Coaxial}) {
          if (model == RenderedModel::RayTraced && lights != RenderedLights::One && lights != RenderedLights::Ring) continue;
          if (rig != RenderedCameraRig::OnePerEye && lights != RenderedLights::One && lights != RenderedLights::Ring) continue;
          RenderedEyeParams p;
          p.model = model;
          p.setup = setup;
          p.rig = rig;
          p.lights = lights;
          p.width = 320;
          p.height = 240;
          p.noise = 0.0;
          p.samples = 2;
          p.threads = 1;
          if (rig == RenderedCameraRig::BothEyes) p.width = 640;
          for (const bool moved : {false, true}) {
            if (moved) {
              p.head_x = 1.0;
              p.head_y = in(Vec3{.x = 0, .y = 2.0, .z = 0}).y;
              p.head_z = in(Vec3{.x = 0, .y = 0, .z = -1.5}).z;
              p.head_roll = 2.0;
              p.eyes_wider = 1.5;
            }
            FramePool big(1, p.width, p.height);
            for (int camera = 0; camera < rendered_camera_count(p); ++camera) {
              FrameRef ref = big.acquire();
              Frame& f = *ref.writable();
              f.resize(p.width, p.height);
              const Eye eye = rendered_eyes_of(p, camera)[0].eye;
              const RenderedEyeState s = rendered_eye_looking(eye, 0.3, 8.0, -5.0, p);
              render_rendered_eye(f, p, camera, s, Rect{0, 0, p.width, p.height}, 7);
              t.ang(std::string("picture ") + to_string(model) + " " + to_string(setup) + " " + to_string(rig) + " " + to_string(lights) +
                        (moved ? " moved" : " still") + " camera " + std::to_string(camera),
                    {picture_hash(f)});
            }
          }
        }
      }
    }
  }
}

}  // namespace

TEST_CASE("the frame table: what the words-to-axes functions give on fixed inputs", "[.frame-dump]") {
  const char* file = std::getenv("OI_FRAME_DUMP");
  if (!file) SKIP("OI_FRAME_DUMP names the file to write");
  Table t;
  eye_angles(t);
  screens_and_places(t);
  rigs(t);
  eye_cameras(t);
  rendered(t);
  pictures(t);
  std::ofstream(file, std::ios::binary) << t.text();
  WARN("wrote " << file);
}

namespace {

bool wait_until(const std::function<bool()>& done, double seconds) {
  const double end = now() + seconds;
  while (now() < end) {
    if (done()) return true;
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  return done();
}

void put(Tracker& t, const std::string& path, const Json& value) {
  t.commands().invoke("settings.set", {{"path", path}, {"value", value}});
}

}  // namespace

// A rendered desk session with a calibration, recorded, then the head moved in it: a scene to reprocess
// with both builds (openiris2-process FOLDER --as-recorded). OI_FRAME_DUMP_SESSIONS names the folder.
TEST_CASE("the frame table: a rendered session with a calibration, recorded", "[.frame-dump-session]") {
  const char* folder = std::getenv("OI_FRAME_DUMP_SESSIONS");
  if (!folder) SKIP("OI_FRAME_DUMP_SESSIONS names the folder to record into");
  Tracker t;
  REQUIRE(t.load_profile("Realistic synthetic eyes, one camera per eye").empty());
  put(t, "source.rendered.setup", "desk");
  for (const int cam : {0, 1}) t.commands().invoke("rig.reset", {{"camera", cam}});
  RenderedEyeParams where;
  where.setup = RenderedSetup::Desk;
  for (const int cam : {0, 1}) REQUIRE(oi::test::window_about_eye(t, where, cam));
  put(t, "source.rendered.frame_rate", 30.0);
  (void)t.add_step("head.slip");
  (void)t.add_step("head.fixed");
  REQUIRE(t.plugin_problems().empty());
  put(t, "calibration.gaze.eye_model.use_glints", false);
  put(t, "calibration.gaze.eye_model.settle", 0.4);
  put(t, "calibration.gaze.eye_model.collect", 0.3);
  put(t, "pipeline.head.slip.window", 1000.0);
  t.commands().invoke("tracking.start", {{"pacing", "as_fast_as_possible"}});
  REQUIRE(wait_until([&] { return t.stats().live_processed > 30; }, 60.0));
  auto* source = dynamic_cast<RenderedEyeSource*>(t.source());
  REQUIRE(source);
  const double swing = source->params().torsion;
  put(t, "source.rendered.torsion", 0.0);
  t.commands().invoke("calibration.start", {{"component", "gaze.eye_model"}, {"procedure", "grid"}});
  REQUIRE(wait_until([&] { return t.calibration_status()["active"] == false; }, 120.0));
  REQUIRE(t.calibration_status()["result"]["ok"] == true);
  put(t, "source.rendered.torsion", swing);
  REQUIRE(oi::test::wait_frame_time(t, 1.3));
  t.settings().set("recording.folder", std::string(folder));
  const std::string session = t.commands().invoke("recording.start", {{"name", "rendered"}}).at("folder").get<std::string>();
  REQUIRE(oi::test::wait_frame_time(t, 2.0));
  put(t, "source.rendered.head_y", 2.0);
  put(t, "source.rendered.head_z", -1.5);
  put(t, "source.rendered.head_roll", 2.0);
  put(t, "pipeline.head.slip.range", 5.0);
  REQUIRE(oi::test::wait_frame_time(t, 2.5));
  t.commands().invoke("recording.stop");
  t.commands().invoke("tracking.stop");
  WARN("recorded " << session);
}
