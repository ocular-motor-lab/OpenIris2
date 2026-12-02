// An eye's region against its camera's ROI (UI-SPEC 5.2, D579): a camera that sees one eye is the
// whole frame wherever its ROI goes until a region is set; a set region the ROI cuts is known as cut;
// a drag fixes only the eyes of the camera dragged.
#include <catch2/catch_test_macros.hpp>

#include "openiris/eye_region.hpp"
#include "openiris/tracker.hpp"

using namespace oi;

TEST_CASE("a camera that sees one eye is the whole frame wherever its ROI is, until a region is set") {
  Tracker t;
  REQUIRE(t.settings().set("rig.camera0.sees", std::string("left eye")).empty());
  REQUIRE(t.settings().set("rig.camera1.sees", std::string("right eye")).empty());
  CHECK(t.eye_mapping()[0].region.empty());
  for (const auto& [x, y, w, h] : {std::tuple{40, 30, 200, 180}, {0, 0, 160, 120}, {160, 120, 160, 120}, {0, 0, 320, 240}}) {
    for (const char* cam : {"camera0", "camera1"}) {
      const std::string p = std::string("source.cameras.synthetic.") + cam + ".roi.";
      t.settings().set(p + "x", std::int64_t{x});
      t.settings().set(p + "y", std::int64_t{y});
      t.settings().set(p + "width", std::int64_t{w});
      t.settings().set(p + "height", std::int64_t{h});
    }
    INFO(x << ", " << y << ", " << w << " × " << h);
    CHECK(t.eye_mapping()[0].region.empty());
    CHECK(t.eye_mapping()[1].region.empty());
  }
}

TEST_CASE("a region the ROI cuts is known as cut, one wholly outside as outside") {
  const Rect roi{40, 30, 200, 180};
  CHECK(region_fit({}, roi) == RegionFit::Automatic);
  CHECK(region_fit({50, 40, 100, 100}, roi) == RegionFit::Inside);
  CHECK(region_fit({0, 0, 100, 100}, roi) == RegionFit::Cut);
  CHECK(region_fit({0, 0, 20, 20}, roi) == RegionFit::Outside);
  // The ROI moved away from a region drawn when it was the whole sensor.
  CHECK(region_fit({0, 0, 320, 240}, {0, 0, 160, 120}) == RegionFit::Cut);
  CHECK(region_fit({0, 0, 320, 240}, {0, 0, 320, 240}) == RegionFit::Inside);
}

TEST_CASE("which cameras see one eye") {
  CHECK(sees_one_eye("left eye"));
  CHECK(sees_one_eye("right eye"));
  CHECK_FALSE(sees_one_eye("both eyes"));
  CHECK_FALSE(sees_one_eye("face"));
  CHECK_FALSE(sees_one_eye("nothing"));
}

TEST_CASE("a drag fixes only the eyes of the camera dragged") {
  std::array<EyeRegion, kEyeCount> one_per_eye{};
  one_per_eye[0].camera = 0;
  one_per_eye[1].camera = 1;
  CHECK(eyes_fixed_by_drag(one_per_eye, 0) == std::vector<Eye>{Eye::Left});
  CHECK(eyes_fixed_by_drag(one_per_eye, 1) == std::vector<Eye>{Eye::Right});
  std::array<EyeRegion, kEyeCount> shared{};
  shared[0].camera = 0;
  shared[1].camera = 0;
  CHECK(eyes_fixed_by_drag(shared, 0) == std::vector<Eye>{Eye::Left, Eye::Right});
}
