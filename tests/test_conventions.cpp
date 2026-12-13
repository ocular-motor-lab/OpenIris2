// What every column says of itself (issue #96, SPEC 9, docs/outputs/README.md): its unit per part and its sign per column, in the definitions
// and so in the sidecar; and that the sign a definition states is the sign the code writes. The geometry of the signs is in test_axes.cpp;
// here each stated sign meets it.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cmath>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "openiris/eye_model.hpp"
#include "openiris/eye_places.hpp"
#include "openiris/eye_population.hpp"
#include "openiris/euler.hpp"
#include "openiris/geometry.hpp"
#include "openiris/outputs.hpp"
#include "openiris/pupil.hpp"
#include "openiris/recording.hpp"
#include "openiris/rig.hpp"
#include "openiris/rotated_square.hpp"

using namespace oi;
using Catch::Matchers::WithinAbs;

namespace {

SampleLayoutPtr every_output() {
  ComponentDeclaration all;
  all.step = "oi.test.all";
  all.prefix = "test.";
  for (const OutputDef* d : OutputCatalog::instance().all()) all.provides.push_back({d, ""});
  return SampleLayout::build({all}, {Eye::Left, Eye::Right});
}

const Column& column_named(const SampleTable& t, const std::string& name) {
  for (const auto& c : t.columns()) {
    if (c.name == name) return c;
  }
  FAIL("no column " << name);
  return t.columns().front();
}

constexpr Vec3 kForward{.x = 1.0, .y = 0.0, .z = 0.0};
constexpr Vec3 kRight{.x = 0.0, .y = 1.0, .z = 0.0};

// What a displacement of a point of the head or the eye is, in the subject's words: the sign a column states is that word.
std::string direction_of(const Vec3& d) {
  if (std::abs(d.y) >= std::abs(d.x) && std::abs(d.y) >= std::abs(d.z)) return d.y > 0 ? "+ right" : "+ left";
  if (std::abs(d.z) >= std::abs(d.x)) return d.z < 0 ? "+ up" : "+ down";  // up is -z
  return d.x > 0 ? "+ forward" : "+ backward";
}

// A turn about the forward axis: clockwise as the subject sees when the right ear goes down (SPEC 9.3).
std::string turn_of(const Quaternion& q) { return rotate(q, kRight).z > 0 ? "+ clockwise" : "+ counterclockwise"; }

// The sign of each column of an Euler or a quaternion field, as the code's conversions write it: a positive angle about each axis.
std::string euler_sign(const std::string& part) {
  const double a = 10.0;
  if (part == "z") return direction_of(rotate(quaternion_from_euler_zyx({.z = a, .y = 0, .x = 0}), kForward) - kForward);
  if (part == "y") return direction_of(rotate(quaternion_from_euler_zyx({.z = 0, .y = a, .x = 0}), kForward) - kForward);
  return turn_of(quaternion_from_euler_zyx({.z = 0, .y = 0, .x = a}));
}
std::string quaternion_sign(const std::string& part) {
  const Euler about = part == "x" ? Euler{.z = 0, .y = 0, .x = 10} : part == "y" ? Euler{.z = 0, .y = 10, .x = 0} : Euler{.z = 10, .y = 0, .x = 0};
  const Quaternion q = quaternion_from_euler_zyx(about);
  const double component = part == "x" ? q.x : part == "y" ? q.y : q.z;
  const std::string word = euler_sign(part);
  return (component * q.w > 0 ? word : "- " + word.substr(2)) + " (w > 0)";
}
// The head's frame: forward is +x, the subject's right +y, down +z.
std::string axis_sign(const std::string& part) {
  const Vec3 right = fick_direction(20, 0), up = fick_direction(0, 20), ahead = fick_direction(0, 0);
  if (part == "x") return ahead.x > 0 ? "+ forward" : "+ backward";
  if (part == "y") return right.y > 0 ? "+ right" : "+ left";
  return up.z < 0 ? "+ down" : "+ up";  // up is -z: so +z is down
}
std::string horizontal_sign() { return direction_of(fick_direction(10, 0) - kForward); }
std::string vertical_sign() { return direction_of(fick_direction(0, 10) - kForward); }
std::string torsion_sign() { return turn_of(fick_quaternion(0, 0, 5)); }

std::string pupil_center_sign(const std::string& part) {
  // A dark disk to the right of and below the image's middle: its center is where it was drawn.
  constexpr int w = 96, h = 72;
  FramePool pool(1, w, h);
  FrameRef f = pool.acquire();
  f.writable()->resize(w, h);
  f.writable()->mutable_info().roi = Rect{0, 0, w, h};
  for (int y = 0; y < h; ++y) {
    for (int x = 0; x < w; ++x) {
      const bool pupil = std::hypot(x - 64.0, y - 50.0) <= 12.0;
      f.writable()->mutable_data()[y * f.writable()->stride() + x] = pupil ? 10 : 200;
    }
  }
  const EyeImage image{f.get(), Eye::Left, Rect{0, 0, w, h}, {}};
  PupilParams p;
  p.threshold = 60;
  p.min_radius = 3;
  const PupilMeasure m = approximate_pupil(image, p);
  REQUIRE(m.good());
  if (part == "x") return m.cx > (w - 1) / 2.0 ? "+ right" : "+ left";
  return m.cy > (h - 1) / 2.0 ? "+ down" : "+ up";
}

std::string ellipse_angle_sign() {
  // An ellipse long along +x tilted toward +y (the covariance's cross term positive): the angle from +x toward +y is positive.
  const Ellipse e = moment_ellipse(0, 0, 4.0, 1.0, 0.8);
  return e.angle > 0 && e.angle < 90 ? "+ clockwise" : "+ counterclockwise";  // toward +y is clockwise as displayed (SPEC 9.1)
}

std::string search_angle_sign() {
  // The face's search square turned by a positive angle: its right edge's middle goes toward +y.
  const RotatedSquare sq{0, 0, 2, 30.0 * kRadPerDeg};
  const Point2 turned = sq.to_image({1.0, 0.0}, 1);
  const Point2 straight = RotatedSquare{0, 0, 2, 0.0}.to_image({1.0, 0.0}, 1);
  return turned.y > straight.y ? "+ clockwise" : "+ counterclockwise";
}

std::string slip_sign(const std::string& part) {
  const EyePlaces at = {Vec3{.x = 0, .y = -31, .z = 0}, Vec3{.x = 0, .y = 31, .z = 0}};
  HeadMove move;
  if (part == "left") move.left_mm = 2.0;
  if (part == "up") move.up_mm = 2.0;
  if (part == "roll") move.roll_deg = 5.0;
  const EyePlaces now = moved_places(at, move);
  if (part == "roll") return now[1].z > at[1].z && now[0].z < at[0].z ? "+ clockwise" : "+ counterclockwise";  // the right ear down
  const Vec3 shift{.x = 0, .y = now[0].y - at[0].y, .z = now[0].z - at[0].z};
  return part == "left" ? (shift.y < 0 ? "+ left" : "+ right") : (shift.z < 0 ? "+ up" : "+ down");
}

using Witness = std::function<std::string()>;

// Output ID, field, the column's part in it ("" for a one-column field): the sign the code writes, worked out from the code.
std::map<std::string, Witness> witnesses() {
  std::map<std::string, Witness> w;
  auto key = [](const std::string& id, const std::string& field, const std::string& part) { return id + "|" + field + "|" + part; };
  for (const char* id : {"oi/head/camera_pose", "oi/head/tracker_pose"}) {
    for (const char* part : {"z", "y", "x"}) w[key(id, "euler", part)] = [p = std::string(part)] { return euler_sign(p); };
  }
  // The head's angles are the plain conversion of its quaternion, named as the eye's: h about z (yaw), v about y (pitch), t about x (roll).
  w[key("oi/head/angles", "h", "")] = [] { return euler_sign("z"); };
  w[key("oi/head/angles", "v", "")] = [] { return euler_sign("y"); };
  w[key("oi/head/angles", "t", "")] = [] { return euler_sign("x"); };
  for (const char* id : {"oi/eye/orientation", "oi/head/orientation", "oi/head/camera_pose", "oi/head/tracker_pose"}) {
    for (const char* part : {"x", "y", "z"}) w[key(id, "quaternion", part)] = [p = std::string(part)] { return quaternion_sign(p); };  // w says none
  }
  for (const char* id : {"oi/head/camera_pose", "oi/head/tracker_pose", "oi/head/position"}) {
    for (const char* part : {"x", "y", "z"}) w[key(id, "position", part)] = [p = std::string(part)] { return axis_sign(p); };
  }
  for (const char* part : {"x", "y", "z"}) w[key("varjo/eye", "direction", part)] = [p = std::string(part)] { return axis_sign(p); };
  for (const char* part : {"x", "y", "z"}) w[key("omlab/gaze/look_at", "point", part)] = [p = std::string(part)] { return axis_sign(p); };
  for (const char* id : {"oi/eye/angles", "oi/eye/model_angles", "oi/gaze/conjugate_angles", "oi/eye/reference", "oi/target", "smoothing/gaze", "varjo/eye"}) {
    w[key(id, "h", "")] = horizontal_sign;
    w[key(id, "v", "")] = vertical_sign;
  }
  for (const char* id : {"oi/eye/angles", "oi/gaze/conjugate_angles"}) {
    w[key(id, "t", "")] = torsion_sign;
    w[key(id, "listing_torsion", "")] = [] {
      return turn_of(eye_orientation(fick_direction(0, 0), 5.0)) == "+ clockwise" && listing_torsion(eye_orientation(fick_direction(0, 0), 5.0)) > 0
                 ? "+ clockwise"
                 : "+ counterclockwise";
    };
  }
  // Image axes: x right, y down (SPEC 9.1), the pupil's drawn at a known place; every pixel position states the same two.
  w[key("oi/pupil_approx/center", "center", "x")] = [] { return pupil_center_sign("x"); };
  w[key("oi/pupil_approx/center", "center", "y")] = [] { return pupil_center_sign("y"); };
  w[key("oi/pupil/ellipse", "ellipse", "angle")] = ellipse_angle_sign;
  w[key("oi/iris/ellipse", "ellipse", "angle")] = ellipse_angle_sign;
  w[key("mediapipe/face/detection", "search_angle", "")] = search_angle_sign;
  for (const char* part : {"left", "up", "roll"}) w[key("oi/head/slip", part, "")] = [p = std::string(part)] { return slip_sign(p); };
  return w;
}

// Stated, and not checked in this file: where else each is checked, or why not.
std::map<std::string, std::string> unwitnessed() {
  const std::string pixels = "an image position: x right, y down, as the pupil's center is checked above (the same convention in every step)";
  std::map<std::string, std::string> u;
  for (const char* f : {"oi/pupil/center|center", "oi/pupil/shape|center", "oi/glints|position", "oi/iris/center|center", "oi/eye/center|center", "oi/eye/center|steady",
                        "oi/eyelids/landmarks|inner_corner", "oi/eyelids/landmarks|outer_corner", "oi/eyelids/landmarks|upper_extreme",
                        "oi/eyelids/landmarks|lower_extreme", "oi/p4|position", "oi/p4/minus_p1|minus_p1", "oi/p4/predicted|position", "sam/head/skin|center",
                        "mediapipe/face/detection|search_center"}) {
    u[std::string(f) + "|x"] = pixels;
    u[std::string(f) + "|y"] = pixels;
  }
  for (const char* f : {"oi/pupil/ellipse|ellipse|center", "oi/iris/ellipse|ellipse|center"}) {
    u[std::string(f) + ".x"] = pixels;
    u[std::string(f) + ".y"] = pixels;
  }
  for (const char* f : {"oi/pupil/contour|contour|origin", "oi/eyelids/outline|outline|points", "oi/torsion/rings|inner|points",
                        "oi/torsion/rings|outer|points", "oi/torsion/rings|wedges|points", "mediapipe/face/detection|outline|points",
                        "mediapipe/face/landmarks|points|points"}) {
    u[std::string(f) + ".x"] = pixels;
    u[std::string(f) + ".y"] = pixels;
  }
  u["oi/pupil/shape|cosines|values"] = "a positive cosine term lengthens the radius toward +x, right (θ = 0): test_pupil_shape.cpp, \"the signs of the harmonics\"";
  u["oi/pupil/shape|sines|values"] = "a positive sine term lengthens the radius toward the +y side, down (θ from +x toward +y): test_pupil_shape.cpp, \"the signs of the harmonics\"";
  u["oi/eyelids/opening|upper|"] = "the lid's y in the image, down: checked on a rendered eye in test_eyelids.cpp";
  u["oi/eyelids/opening|lower|"] = u["oi/eyelids/opening|upper|"];
  u["oi/eyelids/opening|opening|"] = "lower minus upper, positive when open: test_eyelids.cpp";
  u["oi/eyelids/opening|upper_deg|"] = "the lid's elevation seen from the eye's center, up: test_rendered_eyelids.cpp";
  u["oi/eyelids/opening|lower_deg|"] = u["oi/eyelids/opening|upper_deg|"];
  u["oi/eyelids/opening|opening_deg|"] = "upper_deg minus lower_deg: test_rendered_eyelids.cpp";
  u["oi/gaze/vergence|h|"] = "converging is positive: test_calibration.cpp, \"both eyes together and the vergence\"";
  u["oi/gaze/vergence|v|"] = "the left eye higher is positive: test_calibration.cpp";
  u["oi/gaze/vergence|t|"] = "incyclovergence is positive: test_calibration.cpp";
  u["oi/gaze/vergence|listing_torsion|"] = "the left eye's Listing torsion minus the right's, incyclovergence positive: test_calibration.cpp, \"the Listing torsion of the eyes together\"";
  u["oi/gaze/screen_point|point|x"] = "x = d·tan H from the eye's place, right: test_gaze_regression.cpp";
  u["oi/gaze/screen_point|point|y"] = "y = d·tan V / cos H, up: test_gaze_regression.cpp";
  u["oi/gaze/conjugate_screen_point|point|x"] = u["oi/gaze/screen_point|point|x"];
  u["oi/gaze/conjugate_screen_point|point|y"] = u["oi/gaze/screen_point|point|y"];
  u["oi/torsion/angle|angle|"] = "clockwise as the subject sees, as the eye's angles: test_rendered_eye.cpp, \"rendered eyes: torsion from the iris, against the truth\" (the step run on ray-traced eyes after a calibration, which this file's witnesses do not do: its angle against their true torsion, no sign turned, and the definition's word read there)";
  u["sam/head/skin|roll|"] = "how the skin around the eye turned, clockwise as displayed: a plugin's test (plugins/sam)";
  return u;
}

std::string describe_key(const OutputDef& d, const std::string& field, const std::string& part) { return d.id + "|" + field + "|" + part; }

}  // namespace

TEST_CASE("every column says its unit and its sign, and the units are spelled one way", "[conventions]") {
  const auto layout = every_output();
  std::vector<std::string> named;
  for (const OutputDef* d : OutputCatalog::instance().all()) named.push_back(d->id);  // geometry too: every column there is
  const SampleTable t(*layout, named, nlohmann::json::object());
  const std::set<std::string> units = {"", "px", "px²", "mm", "deg", "s", "ms", "gray level"};
  int signed_columns = 0;
  for (const auto& c : t.columns()) {
    INFO(c.name << ": units \"" << c.units << "\", signs \"" << c.signs << "\"");
    CHECK(units.count(c.units) == 1);
    CHECK_FALSE(c.signs.empty());
    CHECK((c.signs == "none" || c.signs.rfind("+ ", 0) == 0));
    if (c.signs != "none") ++signed_columns;
  }
  CHECK(signed_columns > 50);
  // The unit is the column's, not the field's: an ellipse's center and axes are pixels, its angle degrees.
  CHECK(column_named(t, "left_pupil_ellipse_center_x").units == "px");
  CHECK(column_named(t, "left_pupil_ellipse_major").units == "px");
  CHECK(column_named(t, "left_pupil_ellipse_angle").units == "deg");
  CHECK(column_named(t, "left_pupil_ellipse_angle").signs == "+ clockwise");
  CHECK(column_named(t, "left_pupil_contour_origin_y").signs == "+ down");
  CHECK(column_named(t, "left_pupil_contour_radii_1").signs == "none");
  CHECK(column_named(t, "left_eyelids_outline_3_x").signs == "+ right");  // a polygon's points: x right, y down
  CHECK(column_named(t, "left_eyelids_outline_3_y").signs == "+ down");
  CHECK(column_named(t, "head_angles_h").signs == "+ right");
  CHECK(column_named(t, "head_angles_v").signs == "+ up");
  CHECK(column_named(t, "head_angles_t").signs == "+ clockwise");
  CHECK(column_named(t, "head_angles_h").units == "deg");
  CHECK(column_named(t, "head_position_z").signs == "+ down");
  CHECK(column_named(t, "left_eye_angles_h").signs == "+ right");
  CHECK(column_named(t, "left_eye_angles_v").signs == "+ up");
  CHECK(column_named(t, "left_pupil_size_area").units == "px²");
  CHECK(column_named(t, "left_pupil_size_area").signs == "none");
  CHECK(column_named(t, "left_pupil_contour_count").signs == "none");  // a count has no direction
  CHECK(column_named(t, "time").units == "s");
  // The decimals the file rounds to, by unit (file-formats.md: stated, not promised), each in the sidecar's column.
  CHECK(column_named(t, "left_pupil_center_x").decimals == 4);        // px
  CHECK(column_named(t, "left_pupil_ellipse_angle").decimals == 4);   // deg
  CHECK(column_named(t, "left_pupil_size_area").decimals == 2);       // px²
  CHECK(column_named(t, "head_position_x").decimals == 3);            // mm
  CHECK(column_named(t, "head_orientation_quaternion_w").decimals == 6);  // no unit
  CHECK(column_named(t, "time").decimals == 6);                       // s: a microsecond
  CHECK(column_named(t, "latency").decimals == 6);                    // s
  CHECK(column_named(t, "left_pupil_center_quality").decimals == 3);  // a rating
  CHECK(column_named(t, "left_pupil_center_status").decimals == -1);  // text
  CHECK(column_named(t, "frame_number").decimals == -1);              // an integer
  CHECK(column_named(t, "left_pupil_contour_count").decimals == -1);  // a count
  CHECK(column_named(t, "frame_number").signs == "none");
  CHECK(column_named(t, "left_pupil_center_status").signs == "none");
}

TEST_CASE("the sign a definition states is the sign the code writes", "[conventions]") {
  const auto witness = witnesses();
  const auto elsewhere = unwitnessed();
  std::set<std::string> seen;
  for (const OutputDef* def : OutputCatalog::instance().all()) {
    if (!def->in_sample()) continue;
    auto check = [&](const FieldDef& f, const std::string& list_prefix) {
      (void)list_prefix;
      std::vector<std::string> parts;
      for (const auto& [part, sign] : f.signs) parts.push_back(part);
      for (const std::string& part : parts) {
        const std::string sign = f.signs.at(part);
        if (sign == "none") continue;
        const std::string key = describe_key(*def, f.id, part);
        seen.insert(key);
        INFO(key << " says \"" << sign << "\"");
        if (const auto it = witness.find(key); it != witness.end()) {
          CHECK(it->second() == sign);
        } else {
          // Not worked out here: it must say where it is, or why not (a stated sign nobody checks is the thing this test is for).
          CHECK(elsewhere.count(key) == 1);
        }
      }
    };
    for (const FieldDef& f : def->fields) {
      if (f.type == FieldType::List) {
        for (const FieldDef& item : f.items) check(item, f.id + ".");
      } else {
        check(f, "");
      }
    }
  }
  // Nothing stale: every witness and every excuse is for a column that a definition states a sign for (core outputs: always there).
  for (const auto& [key, how] : witness) {
    INFO(key);
    if (key.rfind("oi/", 0) == 0) CHECK(seen.count(key) == 1);
  }
  for (const auto& [key, why] : elsewhere) {
    if (key.rfind("oi/", 0) == 0) {
      INFO(key << ": " << why);
      CHECK(seen.count(key) == 1);
    }
  }
}

TEST_CASE("a size at the eye is in millimeters: the smallest pupil is more pixels on a camera with finer pixels", "[conventions]") {
  register_builtin_stages();
  constexpr int w = 160, h = 120;
  // A dark disk of 20 px radius, the pupil, on a light image.
  FramePool pool(1, w, h);
  FrameRef f = pool.acquire();
  f.writable()->resize(w, h);
  f.writable()->mutable_info().roi = Rect{0, 0, w, h};
  for (int y = 0; y < h; ++y) {
    for (int x = 0; x < w; ++x) f.writable()->mutable_data()[y * f.writable()->stride() + x] = std::hypot(x - 80.0, y - 60.0) <= 20.0 ? 10 : 200;
  }
  // Whether the first pass finds it, and the pixel size at the eye, with camera 0's lens of this focal length (px): a pixel is the distance over it.
  // `known`: the camera typed in; not known, its scale is only the default camera's guess, and the smallest pupil is 1 px.
  auto found = [&](double focal_px, double& mm_per_px, bool known = true) {
    Settings settings;
    declare_rig_cameras(settings);  // the rig's cameras, as a profile has them; no subject: the human's eye
    auto stage = StageRegistry::instance().create("oi.pupil_approx.blob");
    REQUIRE(stage);
    Declarations source(settings, "source.test.", "source", 0);
    (void)source.provide<out::ImageEye>();
    Declarations d(settings, "pipeline.pupil_approx.blob.", "oi.pupil_approx.blob", 1);
    stage->declare(d);
    const auto layout = SampleLayout::build({source.take(), d.take()}, {Eye::Left});
    REQUIRE(settings.set("rig.camera0.focal_px", focal_px).empty());
    if (known) REQUIRE(settings.set("rig.camera0.calibration", std::string("typed")).empty());
    const auto snap = settings.snapshot();
    mm_per_px = eye_view(snap->rig_ptr()->camera(0), 0).mm_per_px;
    auto sample = SampleBlock::make(layout);
    sample->info.views[static_cast<std::size_t>(layout->view_of(Eye::Left))].camera = 0;
    ViewContext v{EyeImage{f.get(), Eye::Left, Rect{0, 0, w, h}, {}}, layout->view_of(Eye::Left), *snap, *sample,
                  sample->info.views[static_cast<std::size_t>(layout->view_of(Eye::Left))]};
    stage->process(v);
    return sample->read<out::PupilApproxCenter>(layout->view_of(Eye::Left)).good();
  };
  // The finest camera that still takes the 20 px disk for a pupil: there, a disk being round, which may be half as wide as the smallest pupil (D618),
  // half of the smallest pupil (the subject's kind of eye's, as the cornea shows it, halved for a scale 2 times off, D595), in mm at the eye, is 20 px.
  // On a coarser camera it is fewer pixels, on a finer one more, and the disk is too small.
  double finest = 0, scale = kNaN;
  for (double focal = 200; focal < 50000; focal *= 1.02) {
    double mm_per_px = kNaN;
    if (found(focal, mm_per_px)) {
      finest = focal;
      scale = mm_per_px;
    }
  }
  REQUIRE(finest > 0);
  const EyePopulation& human = EyePopulations::instance().human();
  const double smallest_mm = 0.5 * cornea_magnification(human.shape()) * human.mm(human.pupil_min) / 2.0;
  INFO("the finest camera that finds it: " << finest << " px focal length, " << scale << " mm a pixel; the smallest pupil " << smallest_mm
                                           << " mm, " << smallest_mm / scale << " px (a disk may be half)");
  constexpr double kDiskShare = 0.5;  // how small a disk may be, over the smallest pupil (D618)
  CHECK(kDiskShare * smallest_mm / scale > 17.0);
  CHECK(kDiskShare * smallest_mm / scale < 23.0);
  double unused = kNaN;
  CHECK(found(finest / 4, unused));       // a coarser camera: a quarter as many pixels
  CHECK_FALSE(found(finest * 1.5, unused));  // a finer one: half as many again, more than the disk
  CHECK(found(finest * 1.5, unused, false));  // the same lens, not known: no smallest from a guess
}
