#include <catch2/catch_test_macros.hpp>

#include <cstring>
#include <filesystem>
#include <fstream>
#include <random>
#include <set>
#include <sstream>

#include "openiris/monitor.hpp"
#include "openiris/recording.hpp"
#include "openiris/rig.hpp"
#include "openiris/settings.hpp"
#include "openiris/synthetic.hpp"

using namespace oi;
namespace fs = std::filesystem;

namespace {

void remove_folder(const fs::path& p) {
  std::error_code ec;
  fs::remove_all(p, ec);  // a reader still open on Windows mustn't fail the test
}

fs::path temp_folder(const std::string& name) {
  static std::mt19937_64 rng(std::random_device{}());
  fs::path p = fs::temp_directory_path() / ("openiris2-test-" + name + "-" + std::to_string(rng()));
  fs::create_directories(p);
  return p;
}

}  // namespace

TEST_CASE("frame files round-trip losslessly with their info") {
  const fs::path dir = temp_folder("oivid");
  const fs::path file = dir / "cam0.oivid";
  FramePool pool(2, 64, 48);
  SyntheticParams p;
  p.width = 64;
  p.height = 48;
  p.pupil_radius = 8;
  {
    OividWriter w(file, OividHeader{0, 64, 48, FrameRole::Eye});
    for (int i = 0; i < 5; ++i) {
      FrameRef f = pool.acquire();
      f.writable()->resize(64, 48);
      render_synthetic_eye(*f.writable(), synthetic_truth(Eye::Left, i * 0.01, p), 2.0, static_cast<std::uint64_t>(i));
      auto& info = f.writable()->mutable_info();
      info.frame_number = 100 + static_cast<std::uint64_t>(i);
      info.hw_timestamp = i * 0.001;
      info.roi = Rect{10, 20, 64, 48};
      w.write(*f);
    }
  }
  {
  OividReader r(file);
  REQUIRE(r.size() == 5);
  REQUIRE(r.header().max_width == 64);
  FrameRef a = pool.acquire();
  FrameRef b = pool.acquire();
  r.read(3, *a.writable());
  REQUIRE(a->info().frame_number == 103);
  REQUIRE(a->info().roi == Rect{10, 20, 64, 48});
  // Same pixels as a fresh render of frame 3.
  b.writable()->resize(64, 48);
  render_synthetic_eye(*b.writable(), synthetic_truth(Eye::Left, 3 * 0.01, p), 2.0, 3);
  for (int y = 0; y < 48; ++y)
    for (int x = 0; x < 64; ++x) REQUIRE(a->at(x, y) == b->at(x, y));
  }
  remove_folder(dir);
}

TEST_CASE("a frame file cut short by a crash still reads up to the last complete frame") {
  const fs::path dir = temp_folder("crash");
  const fs::path file = dir / "cam0.oivid";
  FramePool pool(1, 32, 32);
  {
    OividWriter w(file, OividHeader{0, 32, 32, FrameRole::Eye});
    for (int i = 0; i < 3; ++i) {
      FrameRef f = pool.acquire();
      f.writable()->resize(32, 32);
      for (int y = 0; y < 32; ++y)
        for (int x = 0; x < 32; ++x) f.writable()->mutable_row(y)[x] = static_cast<std::uint8_t>(x * y + i);
      w.write(*f);
    }
  }
  fs::resize_file(file, fs::file_size(file) - 5);  // the last frame is now incomplete
  {
    OividReader r(file);
    REQUIRE(r.size() == 2);
  }
  remove_folder(dir);
}

namespace {

// A layout with every output type of the build, each from one step ("oi.test.all", settings under
// "test."), for two views.
SampleLayoutPtr every_output() {
  ComponentDeclaration all;
  all.step = "oi.test.all";
  all.prefix = "test.";
  for (const OutputDef* d : OutputCatalog::instance().all()) all.provides.push_back({d, ""});
  return SampleLayout::build({all}, {Eye::Left, Eye::Right});
}

bool has_column(const SampleTable& t, const std::string& name) {
  for (const auto& c : t.columns()) {
    if (c.name == name) return true;
  }
  return false;
}

std::size_t column_index(const SampleTable& t, const std::string& name) {
  for (std::size_t i = 0; i < t.columns().size(); ++i) {
    if (t.columns()[i].name == name) return i;
  }
  FAIL("no column " << name);
  return 0;
}

std::vector<std::string> cells(const std::string& row) {
  std::vector<std::string> out(1);
  for (char c : row) {
    if (c == '\t') {
      out.emplace_back();
    } else {
      out.back() += c;
    }
  }
  return out;
}

}  // namespace

TEST_CASE("column names follow the output IDs") {
  using namespace oi::out;
  CHECK(column_name(PupilCenter::def(), 0, "center.x") == "left_pupil_center_x");
  CHECK(column_name(PupilCenter::def(), 1, "status") == "right_pupil_center_status");
  CHECK(column_name(PupilSize::def(), 0, "area") == "left_pupil_size_area");
  CHECK(column_name(PupilApproxCenter::def(), 0, "center.y") == "left_pupil_approx_center_y");
  // One gaze for both eyes: no eye; the traces carry it by this name (base_trace_columns).
  CHECK(column_name(GazeConjugateAngles::def(), -1, "h") == "gaze_conjugate_angles_h");
  CHECK(std::find(base_trace_columns().begin(), base_trace_columns().end(), "gaze_conjugate_angles_v") !=
        base_trace_columns().end());
  CHECK(column_name(Glints::def(), 0, "glints[1].position.x") == "left_glints_2_position_x");
  CHECK(column_name(IrisEllipse::def(), 0, "ellipse.major") == "left_iris_ellipse_major");
  CHECK(column_name(EyelidsOpening::def(), 0, "opening") == "left_eyelids_opening");
  CHECK(column_name(EyelidsOpening::def(), 0, "upper") == "left_eyelids_opening_upper");
  CHECK(column_name(EyeAngles::def(), 1, "h") == "right_eye_angles_h");
  CHECK(column_name(mediapipe::FaceDetection::def(), -1, "score") == "mediapipe_face_detection_score");  // only a leading oi/ is dropped
  CHECK(column_name(HeadOrientation::def(), -1, "quaternion.w") == "head_orientation_quaternion_w");
  CHECK(column_name(HeadAngles::def(), -1, "h") == "head_angles_h");
  // The Torsion panel: the eye's third Fick angle, each eye.
  const auto torsion = panel_lines("torsion", nullptr, nlohmann::json::object());
  REQUIRE(torsion.size() == 2);
  CHECK(torsion[0].column == column_name(EyeAngles::def(), 0, "t"));
  CHECK(torsion[1].column == column_name(EyeAngles::def(), 1, "t"));
  CHECK(column_name(EyeAngles::def(), 0, "listing_torsion") == "left_eye_angles_listing_torsion");
  CHECK(column_name(GazeVergence::def(), -1, "listing_torsion") == "gaze_vergence_listing_torsion");
  CHECK(column_name(EyeOrientation::def(), 1, "quaternion.w") == "right_eye_orientation_quaternion_w");
  CHECK(column_name(HeadPosition::def(), -1, "position.x") == "head_position_x");
  CHECK(column_name(HeadTrackerPose::def(), -1, "position.x") == "head_tracker_pose_position_x");
  CHECK(column_name(PupilCenter::def(), 0, "center.x", 1) == "left_2_pupil_center_x");  // a second view of the eye
}

TEST_CASE("every output's columns have names of their own") {
  const auto layout = every_output();
  const SampleTable t(*layout, {"*"}, nlohmann::json::object());
  std::set<std::string> names;
  for (const auto& c : t.columns()) {
    INFO(c.name);
    REQUIRE(names.insert(c.name).second);
  }
  CHECK(has_column(t, "left_pupil_center_quality"));     // the pupil center says what its quality means
  CHECK_FALSE(has_column(t, "left_pupil_size_quality"));  // the size doesn't
  CHECK(has_column(t, "left_pupil_contour_status"));
  CHECK_FALSE(has_column(t, "left_pupil_contour_radii_1"));  // a wildcard doesn't carry geometry

  // Naming every output by its ID: geometry too, in columns of their own.
  std::vector<std::string> named;
  for (const OutputDef* d : OutputCatalog::instance().all()) named.push_back(d->id);
  const SampleTable all(*layout, named, nlohmann::json::object());
  std::set<std::string> all_names;
  for (const auto& c : all.columns()) {
    INFO(c.name);
    REQUIRE(all_names.insert(c.name).second);
  }
  CHECK(has_column(all, "left_pupil_contour_radii_1"));
  CHECK(has_column(all, "left_pupil_contour_radii_32"));
  CHECK_FALSE(has_column(all, "left_pupil_contour_radii_33"));  // 32 angles, its setting's default
  CHECK(has_column(all, "left_eyelids_outline_32_y"));          // a polygon: x and y of each point
  CHECK(has_column(all, "eyes_embedding_values_256"));          // a vector: its values
  CHECK(has_column(all, "left_pupil_contour_count"));
  CHECK(has_column(all, "left_pupil_contour_origin_x"));
}

TEST_CASE("every sample row has one value per column") {
  const auto layout = every_output();
  const SampleTable t(*layout, {"*"}, nlohmann::json::object());
  auto s = SampleBlock::make(layout);
  s->info.sequence = 7;  // the frame set's number (a table counts from its first set, 0)
  std::string row;
  t.row(*s, row);
  REQUIRE(cells(row).size() == t.columns().size());
  REQUIRE(row.rfind("7\t", 0) == 0);
  REQUIRE(row.find("NaN") != std::string::npos);
}

TEST_CASE("a list with an item per light: an eye's columns are the lights that reach it, numbered as the lights are; with no light known, max_count of them") {
  Settings settings;
  Declarations glints(settings, "pipeline.glints.blob.", "oi.test.glints", 0);
  (void)glints.provide<out::Glints>();
  const auto layout = SampleLayout::build({glints.take()}, {Eye::Left, Eye::Right});
  // A light aimed at each eye from in front of it, and one aimed at the point between the eyes from far away: the left eye has lights 1 and 3, the right eye 2 and 3.
  const std::vector<RigLight> lights = {light_aimed_at(40, -40, 10, aim_place(AimAt::LeftEye)), light_aimed_at(40, 40, 10, aim_place(AimAt::RightEye)),
                                        light_aimed_at(300, 0, 80, aim_place(AimAt::Between))};
  nlohmann::json known = rig_lights_values(lights);
  known.update({{"pipeline.glints.blob.search", "model"}, {"pipeline.glints.blob.max_count", 1}});
  const SampleTable t(*layout, {"*"}, known);
  for (const char* name : {"left_glints_1_position_x", "left_glints_3_position_y", "left_glints_3_size", "right_glints_2_position_x", "right_glints_3_size"}) CHECK(has_column(t, name));
  for (const char* name : {"left_glints_2_position_x", "left_glints_4_position_x", "right_glints_1_position_x", "right_glints_1_size", "right_glints_4_size"}) CHECK_FALSE(has_column(t, name));
  // max_count does not size it while the lights are known, and the columns say which light and what the size is.
  const std::size_t light3 = column_index(t, "right_glints_3_size");
  CHECK(t.columns()[light3].units == "px²");
  CHECK(t.columns()[light3].signs == "none");
  CHECK(t.columns()[light3].description.find("light 3") != std::string::npos);
  CHECK(t.columns()[light3].field == "glints[2].size");
  // Another search: no light known, the bright spots by nearness to the pupil, as many as max_count, numbered 1, 2…
  known["pipeline.glints.blob.search"] = "pupil";
  known["pipeline.glints.blob.max_count"] = 2;
  const SampleTable by_nearness(*layout, {"*"}, known);
  for (const char* name : {"left_glints_1_position_x", "left_glints_2_size", "right_glints_1_position_x", "right_glints_2_size"}) CHECK(has_column(by_nearness, name));
  CHECK_FALSE(has_column(by_nearness, "left_glints_3_position_x"));
  CHECK(by_nearness.columns()[column_index(by_nearness, "left_glints_2_size")].description.find("item 2") != std::string::npos);
  // The model with no light that reaches an eye knows no light for it either: its columns are max_count's too.
  known["pipeline.glints.blob.search"] = "model";
  known.update(rig_lights_values({lights[1]}));  // only the right eye's light
  const SampleTable one_eye(*layout, {"*"}, known);
  CHECK(has_column(one_eye, "right_glints_1_position_x"));  // the right eye's light is light 1 here
  CHECK_FALSE(has_column(one_eye, "right_glints_2_position_x"));
  CHECK(has_column(one_eye, "left_glints_1_position_x"));  // no light reaches the left eye: max_count of them (2) by nearness
  CHECK(has_column(one_eye, "left_glints_2_position_x"));
  CHECK_FALSE(has_column(one_eye, "left_glints_3_position_x"));
}

TEST_CASE("the record list, list sizes, and what the status says") {
  // A pupil stage and a glints stage, as in a profile; glints sized by their setting.
  Settings settings;
  Declarations pupil(settings, "pipeline.pupil.centroid.", "oi.test.pupil", 0);
  const auto center = pupil.provide<out::PupilCenter>();
  const auto contour = pupil.provide<out::PupilContour>();
  Declarations glints(settings, "pipeline.glints.blob.", "oi.test.glints", 1);
  const auto points = glints.provide<out::Glints>();
  const auto layout = SampleLayout::build({pupil.take(), glints.take()}, {Eye::Left, Eye::Right});

  const SampleTable only_pupil(*layout, {"oi/pupil/*"}, nlohmann::json::object());
  CHECK(has_column(only_pupil, "left_pupil_center_x"));
  CHECK_FALSE(has_column(only_pupil, "left_glints_count"));
  CHECK(has_column(only_pupil, "time"));  // timing: always

  const SampleTable t(*layout, {"*"}, {{"pipeline.glints.blob.max_count", 3}});
  CHECK(has_column(t, "left_glints_3_position_x"));
  CHECK_FALSE(has_column(t, "left_glints_4_position_x"));
  CHECK_FALSE(has_column(t, "left_glints_count"));  // the items that aren't NaN: not recorded (#95)
  CHECK_FALSE(has_column(t, "left_glints_1_purkinje"));
  CHECK_FALSE(has_column(t, "left_glints_1_source"));

  auto first = SampleBlock::make(layout);
  first->info.sequence = 10;
  first->info.views[0].tracked = true;  // the right eye's view has no frame
  first->set(center, 0, {.center = {1.5, 2.5}}, Status::Good, 0.75);
  auto& g = first->write(points, 0, Status::Good);
  g.glints.count = 1;
  g.glints.items[0].position = {3, 4};
  std::string row;
  t.row(*first, row);
  auto c = cells(row);
  CHECK(c[column_index(t, "left_pupil_center_status")] == "good");
  CHECK(c[column_index(t, "left_pupil_center_x")] == "1.5000");
  CHECK(c[column_index(t, "left_pupil_center_quality")] == "0.750");
  CHECK(c[column_index(t, "right_pupil_center_status")] == "not_tracked");
  CHECK(c[column_index(t, "left_glints_1_position_x")] == "3.0000");
  CHECK(c[column_index(t, "left_glints_2_position_x")] == "NaN");  // beyond the count

  auto second = SampleBlock::make(layout);
  second->info.sequence = 11;
  second->info.views[0].tracked = true;
  t.row(*second, row);
  c = cells(row);
  CHECK(c[column_index(t, "left_pupil_center_status")] == "not_measured");  // nothing written on this frame

  // The contour: named by its ID, it is origin x, origin y, its count, then the radii.
  const SampleTable named(*layout, {"oi/pupil/*", "oi/pupil/contour"}, {{"pipeline.pupil.centroid.angles", 4}});
  CHECK_FALSE(has_column(only_pupil, "left_pupil_contour_radii_1"));  // "oi/pupil/*": not its radii
  CHECK(has_column(named, "left_pupil_contour_radii_4"));
  CHECK_FALSE(has_column(named, "left_pupil_contour_radii_5"));  // its setting says 4 angles
  auto& r = first->write(contour, 0, Status::Good);
  r.contour.origin = {50, 60};
  r.contour.count = 4;
  for (int i = 0; i < 4; ++i) r.contour.radii[static_cast<std::size_t>(i)] = 10.0F + static_cast<float>(i);
  named.row(*first, row);
  c = cells(row);
  CHECK(c[column_index(named, "left_pupil_contour_origin_x")] == "50.0000");
  CHECK(c[column_index(named, "left_pupil_contour_origin_y")] == "60.0000");
  CHECK(c[column_index(named, "left_pupil_contour_count")] == "4");
  CHECK(c[column_index(named, "left_pupil_contour_radii_1")] == "10.0000");
  CHECK(c[column_index(named, "left_pupil_contour_radii_4")] == "13.0000");
  CHECK(c[column_index(named, "right_pupil_contour_radii_1")] == "NaN");  // not written

  // And back: a recording gives its numbers to the sample (PLUGINS-SPEC 9.1).
  auto again = SampleBlock::make(layout);
  for (std::size_t k = 0; k < named.columns().size(); ++k) {
    const std::string& name = named.columns()[k].name;
    if (name == "left_pupil_contour_origin_x") named.write(k, 7, *again);
    if (name == "left_pupil_contour_count") named.write(k, 2, *again);
    if (name == "left_pupil_contour_radii_2") named.write(k, 9.5, *again);
  }
  named.row(*again, row);
  c = cells(row);
  CHECK(c[column_index(named, "left_pupil_contour_origin_x")] == "7.0000");
  CHECK(c[column_index(named, "left_pupil_contour_radii_2")] == "9.5000");
  CHECK(c[column_index(named, "left_pupil_contour_radii_3")] == "NaN");  // beyond the count
}
