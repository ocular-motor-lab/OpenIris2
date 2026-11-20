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
    d.describe("Move eyes (tests)", "For tests", "Moves the left eye's region; measures a head and each eye's iris.", "For tests.");
    head_ = d.provide<out::HeadOrientation>();
    iris_ = d.provide<out::IrisCenter>();
  }
  void reset() override { ++resets; }
  void process(FrameSetContext& c) override {
    SampleBlock& s = c.sample;
    if (EyeRegion* left = c.set.first_view(Eye::Left)) left->region = Rect{8, 8, 120, 100};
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

namespace {

// A frame-set stage for tests that reads the past: each frame, the frame number of the sample
// before it, and whether it was handed the models (PLUGINS-SPEC 8.12 part 4: the slip's step
// reads the past frames' eyes before the eyes).
class ReadsPastStage : public FrameSetStage {
 public:
  [[nodiscard]] std::string name() const override { return "test.reads_past"; }
  void declare(Declarations& d) override {
    d.describe("Reads the past (tests)", "For tests", "Reads the sample before this one.", "For tests.");
    d.reads_past(100, "The sample before this one.");
    eye_model_ = d.can_use<out::ModelEye>("For the test: that the models are handed over.");
  }
  void process(FrameSetContext& c) override {
    ++frames;
    if (c.models.get(eye_model_)) ++with_models;
    if (const SampleBlock* before = c.past.at(1)) {
      ++with_past;
      if (before->info.frame_number < c.sample.info.frame_number) ++earlier;
    }
  }
  static inline int frames = 0, with_models = 0, with_past = 0, earlier = 0;

 private:
  ModelIn eye_model_;
};

}  // namespace

TEST_CASE("a frame-set stage reads the past and the models, as an eye stage does") {
  FrameSetStageRegistry::instance().add({"test.reads_past", "test", [] { return std::make_unique<ReadsPastStage>(); }});
  Tracker t;
  t.commands().invoke("pipeline.set", {{"frameset", {"test.reads_past"}}});
  t.settings().set("source.synthetic.frame_rate", 200.0);
  Model eye;  // an eye model in effect, handed over through the step's input
  eye.id = out::ModelEye::kId;
  eye.values = nlohmann::json::object();
  t.models().set(eye);
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 30; }, 10));
  t.commands().invoke("tracking.stop");
  INFO(ReadsPastStage::frames << " frames, " << ReadsPastStage::with_past << " with the past, "
                              << ReadsPastStage::earlier << " of them an earlier frame");
  REQUIRE(ReadsPastStage::frames > 30);
  CHECK(ReadsPastStage::with_models == ReadsPastStage::frames);
  CHECK(ReadsPastStage::with_past >= ReadsPastStage::frames - 2);  // all but the first
  // The frame before, or an earlier one when the computer was too busy for some (a loaded test run).
  CHECK(ReadsPastStage::earlier == ReadsPastStage::with_past);
}

TEST_CASE("a profile's frame-set stages are a list of names") {
  Json p = {{"openiris2_profile", 1}, {"name", "x"}, {"pipeline", {{"frameset", {"face.mediapipe"}}}}};
  REQUIRE(validate_profile(p).empty());
  p["pipeline"]["frameset"] = "face.mediapipe";
  REQUIRE_FALSE(validate_profile(p).empty());
  p["pipeline"] = {{"pupil", Json::array()}};
  REQUIRE_FALSE(validate_profile(p).empty());
}

TEST_CASE("a camera that sees the face gives the views its frame-set steps give") {
  // PLUGINS-SPEC 19.4: none without a step that gives them; each eye's (eye regions); one of both
  // eyes together (a strip). Test steps here, so this doesn't need the webcam plugins.
  struct Gives : FrameSetStage {
    ViewsGiven given;
    explicit Gives(ViewsGiven g) : given(g) {}
    [[nodiscard]] std::string name() const override { return given == ViewsGiven::EachEye ? "test.each_eye" : "test.both_eyes"; }
    [[nodiscard]] ViewsGiven views_given() const override { return given; }
    void declare(Declarations& d) override {
      d.describe("Gives views", "For tests", "For a test.", "");
      (void)d.require<out::FrameFace>();
      (void)d.provide<out::Views>();
      if (given == ViewsGiven::EachEye) (void)d.provide<out::Image>();  // each eye's, cut out along its region
    }
    void process(FrameSetContext&) override {}
  };
  static const bool registered = [] {
    FrameSetStageRegistry::instance().add({"test.each_eye", "", [] { return std::make_unique<Gives>(ViewsGiven::EachEye); }});
    FrameSetStageRegistry::instance().add({"test.both_eyes", "", [] { return std::make_unique<Gives>(ViewsGiven::BothEyes); }});
    return true;
  }();
  (void)registered;
  Tracker t;
  REQUIRE(t.settings().set("cameras.0.sees", std::string("face")).empty());
  REQUIRE(t.settings().set("cameras.1.sees", std::string("nothing")).empty());
  REQUIRE(t.views().empty());
  t.commands().invoke("pipeline.set", {{"frameset", {"test.each_eye"}}});
  auto v = t.views();
  REQUIRE(v.size() == 2);
  REQUIRE((v[0].camera == 0 && v[0].eye == Eye::Left && !v[0].both));
  REQUIRE((v[1].camera == 0 && v[1].eye == Eye::Right && !v[1].both));
  REQUIRE(v[0].region.empty());  // the step finds the eyes in every frame
  // One image of both eyes: no eye image, so no eye steps, nor what reads theirs (as the SaccadeJS
  // profile has none).
  t.commands().invoke("pipeline.set", {{"frameset", {"test.both_eyes"}}, {"eye", nlohmann::json::array()}});
  t.commands().invoke("calibration.set", {{"plugins", nlohmann::json::array()}});
  t.set_analysis(nlohmann::json::array());
  v = t.views();
  REQUIRE(v.size() == 1);
  REQUIRE((v[0].camera == 0 && v[0].both));
  REQUIRE(t.eye_mapping()[0].camera == -1);  // no eye has a view of its own
  // The samples have no eye outputs for it.
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return static_cast<bool>(t.latest_sample()); }, 10.0));
  REQUIRE(t.latest_sample()->layout().view_count() == 0);
  t.commands().invoke("tracking.stop");
}

