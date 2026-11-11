// Frame-set stages in the engine (PLUGINS-SPEC 4): they run before the eyes, can move them, and
// a camera that sees the face gives both eyes; and the rotated squares a view can be.
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <functional>
#include <thread>

#include "openiris/clock.hpp"
#include "openiris/head_angles.hpp"
#include "openiris/pipeline.hpp"
#include "openiris/profiles.hpp"
#include "openiris/rotated_square.hpp"
#include "openiris/tracker.hpp"

using namespace oi;
using Catch::Approx;

TEST_CASE("a rotated square maps its resampled pixels onto the image") {
  const RotatedSquare level{100, 50, 64, 0};
  // The middle of a 64-pixel image (31.5, 31.5) is the square's center.
  auto c = level.to_image({31.5, 31.5}, 64);
  REQUIRE(c.x == Approx(100));
  REQUIRE(c.y == Approx(50));
  // One resampled pixel is size / pixels image pixels.
  auto p = level.to_image({0, 0}, 32);
  REQUIRE(p.x == Approx(100 - 2 * 15.5));
  REQUIRE(p.y == Approx(50 - 2 * 15.5));
  REQUIRE(level.bounding_box() == Rect{68, 18, 64, 64});

  // Turned a quarter: +u in the resampled image goes down (+y) in the image.
  const RotatedSquare turned{100, 50, 64, 3.14159265358979 / 2};
  auto a = turned.to_image({31.5, 31.5}, 64);
  auto b = turned.to_image({41.5, 31.5}, 64);
  REQUIRE(b.x - a.x == Approx(0).margin(1e-9));
  REQUIRE(b.y - a.y == Approx(10));
  // At 45 degrees the bounding box is √2 times larger.
  const Rect box = RotatedSquare{0, 0, 100, 3.14159265358979 / 4}.bounding_box();
  REQUIRE(box.width == 142);
}

namespace {

// A frame-set stage for tests: says where the eyes are, measures a head and part of each eye.
class MoveEyesStage : public FrameSetStage {
 public:
  [[nodiscard]] std::string name() const override { return "test.move_eyes"; }
  void declare(Declarations& d) override {
    d.describe("Move eyes (tests)", "Moves the left eye's region; measures a head and each eye's iris.", "For tests.");
    head_ = d.provide<out::HeadOrientation>();
    iris_ = d.provide<out::IrisCenter>();
  }
  void reset() override { ++resets; }
  void process(FrameSet& set, const SettingsSnapshot&, SampleBlock& s) override {
    if (EyeRegion* left = set.first_view(Eye::Left)) left->region = Rect{8, 8, 120, 100};
    s.write(head_, 0, Status::Good).euler = head_euler_from_ypr(12, 0, 0);
    s.set(iris_, s.layout().view_of(Eye::Left), {.center = {5, kNaN}}, Status::Good);
    s.set(iris_, s.layout().view_of(Eye::Right), {.center = {7, kNaN}}, Status::Good);
  }
  static inline int resets = 0;

 private:
  Out<out::HeadOrientation> head_;
  Out<out::IrisCenter> iris_;
};

bool wait_for(const std::function<bool()>& done, double seconds) {
  const double end = now() + seconds;
  while (now() < end) {
    if (done()) return true;
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  return done();
}

}  // namespace

TEST_CASE("frame-set stages run before the eyes, can move them, and their measures are kept") {
  FrameSetStageRegistry::instance().add({"test.move_eyes", "test", [] { return std::make_unique<MoveEyesStage>(); }});
  Tracker t;
  REQUIRE_THROWS_AS(t.commands().invoke("pipeline.set", {{"frameset", {"no.such"}}}), CommandError);
  t.commands().invoke("pipeline.set", {{"frameset", {"test.move_eyes"}}});
  REQUIRE(t.pipeline_config()["frameset"] == Json::array({{{"step", "test.move_eyes"}}}));
  bool listed = false;
  const Json listing = t.commands().invoke("pipeline.list");
  for (const auto& a : listing["available"]) {
    listed = listed || (a["name"] == "test.move_eyes" && a["scope"] == "frameset");
  }
  REQUIRE(listed);
  REQUIRE_THROWS_AS(t.set_pipeline({{"eye", {"test.move_eyes"}}}), CommandError);  // not an eye stage

  const int resets = MoveEyesStage::resets;
  t.settings().set("source.synthetic.frame_rate", 200.0);
  t.commands().invoke("tracking.start");
  REQUIRE(MoveEyesStage::resets > resets);
  REQUIRE_THROWS_AS(t.commands().invoke("pipeline.set", {{"frameset", Json::array()}}), CommandError);
  REQUIRE(wait_for([&] { return t.stats().live_processed > 20; }, 10));
  const auto s = t.latest_sample();
  t.commands().invoke("tracking.stop");
  REQUIRE(s);
  const auto head = s->read<out::HeadOrientation>();
  REQUIRE(head.good());
  double yaw = 0, pitch = 0, roll = 0;
  ypr_from_head_euler(head->euler, yaw, pitch, roll);
  REQUIRE(yaw == 12);
  REQUIRE(s->view_info(Eye::Left)->region == Rect{8, 8, 120, 100});
  REQUIRE(s->read<out::IrisCenter>(Eye::Left)->center.x == 5);
  REQUIRE(s->read<out::IrisCenter>(Eye::Right)->center.x == 7);
  REQUIRE(s->read<out::PupilCenter>(Eye::Right).good());  // the eye pipelines still ran
  REQUIRE(s->view_info(Eye::Right)->region.width > 0);

  t.commands().invoke("pipeline.set", {{"frameset", Json::array()}});
  REQUIRE(t.pipeline_config()["frameset"].empty());
}

TEST_CASE("a profile's frame-set stages are a list of names") {
  Json p = {{"openiris2_profile", 1}, {"name", "x"}, {"pipeline", {{"frameset", {"face.mediapipe"}}}}};
  REQUIRE(validate_profile(p).empty());
  p["pipeline"]["frameset"] = "face.mediapipe";
  REQUIRE_FALSE(validate_profile(p).empty());
  p["pipeline"] = {{"pupil", Json::array()}};
  REQUIRE_FALSE(validate_profile(p).empty());
}

TEST_CASE("a camera that sees the face tracks both eyes in the whole image") {
  Tracker t;
  REQUIRE(t.settings().set("cameras.0.sees", std::string("face")).empty());
  REQUIRE(t.settings().set("cameras.1.sees", std::string("nothing")).empty());
  const auto m = t.eye_mapping();
  REQUIRE(m[0].camera == 0);
  REQUIRE(m[1].camera == 0);
  REQUIRE(m[0].region.empty());  // a face stage finds the eyes in every frame
  REQUIRE(m[1].region.empty());
}

