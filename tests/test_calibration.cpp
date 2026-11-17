// Calibration (PLUGINS-SPEC 8): procedures, models and calibrated data, end to end on synthetic
// eyes that look at the targets they're shown.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <random>
#include <sstream>
#include <thread>

#include "openiris/calibration.hpp"
#include "openiris/head_angles.hpp"
#include "openiris/clock.hpp"
#include "openiris/plugin_catalog.hpp"
#include "openiris/synthetic.hpp"
#include "openiris/tracker.hpp"

using namespace oi;

namespace {

double time_scale() {
  const char* s = std::getenv("OI_TEST_TIME_SCALE");
  return s ? std::max(1.0, std::atof(s)) : 1.0;
}

bool wait_for(const std::function<bool()>& done, double seconds) {
  const double end = now() + seconds * time_scale();
  while (now() < end) {
    if (done()) return true;
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  return done();
}

}  // namespace

TEST_CASE("grid targets: center first, then rows from the top, spanning the amplitude") {
  const auto t = grid_targets(3, 10);
  REQUIRE(t.size() == 9);
  CHECK(t[0].h == 0);
  CHECK(t[0].v == 0);
  CHECK(t[1].h == -10);
  CHECK(t[1].v == 10);
  CHECK(t[8].h == 10);
  CHECK(t[8].v == -10);
  CHECK(grid_targets(5, 12).size() == 25);
}

TEST_CASE("targets are Fick angles: drawn where that line of sight meets the screen, and back (PLUGINS-SPEC 8.3)") {
  using Catch::Matchers::WithinAbs;
  constexpr double kPi = 3.14159265358979323846, d = 600;
  double x = 0, y = 0;
  // Straight across and straight up: the plain tangents.
  REQUIRE(fick_to_screen(15, 0, d, x, y));
  CHECK_THAT(x, WithinAbs(d * std::tan(15 * kPi / 180), 1e-9));
  CHECK_THAT(y, WithinAbs(0, 1e-9));
  REQUIRE(fick_to_screen(0, 15, d, x, y));
  CHECK_THAT(x, WithinAbs(0, 1e-9));
  CHECK_THAT(y, WithinAbs(d * std::tan(15 * kPi / 180), 1e-9));
  // A corner: the vertical is the Fick elevation, so the target sits higher than straight up's,
  // by 1 / cos h (3.5 % at 15°: 5.7 mm at 600 mm).
  REQUIRE(fick_to_screen(15, 15, d, x, y));
  CHECK_THAT(x, WithinAbs(d * std::tan(15 * kPi / 180), 1e-9));
  CHECK_THAT(y, WithinAbs(d * std::tan(15 * kPi / 180) / std::cos(15 * kPi / 180), 1e-9));
  // That point's line of sight is 15° up from the horizontal plane: the Fick elevation, asin of
  // the direction's up component.
  const double up = y / std::sqrt(x * x + y * y + d * d);
  CHECK_THAT(std::asin(up) * 180 / kPi, WithinAbs(15, 1e-9));
  // And back, everywhere a target goes.
  for (double h : {-30.0, -12.5, 0.0, 7.0, 25.0}) {
    for (double v : {-20.0, -3.0, 0.0, 9.5, 20.0}) {
      REQUIRE(fick_to_screen(h, v, d, x, y));
      double h2 = 0, v2 = 0;
      screen_to_fick(x, y, d, h2, v2);
      CHECK_THAT(h2, WithinAbs(h, 1e-9));
      CHECK_THAT(v2, WithinAbs(v, 1e-9));
    }
  }
  CHECK_FALSE(fick_to_screen(95, 0, d, x, y));  // behind the subject
}

TEST_CASE("the model store replaces, clears and counts versions") {
  ModelStore store;
  const auto v0 = store.version();
  store.set({"oi/model/gaze_pupil", "fitted", "test", kNaN, "", {{"a", 1}}, {}});
  CHECK(store.version() > v0);
  REQUIRE(store.get("oi/model/gaze_pupil"));
  CHECK(store.get("oi/model/gaze_pupil")->values["a"] == 1);
  store.set({"oi/model/gaze_pupil", "fitted", "test", kNaN, "", {{"a", 2}}, {}});
  CHECK(store.get("oi/model/gaze_pupil")->values["a"] == 2);
  CHECK(store.all().size() == 1);
  store.clear("oi/model/gaze_pupil");
  CHECK_FALSE(store.get("oi/model/gaze_pupil"));
}

TEST_CASE("calibration plugins describe their procedures in the catalog") {
  Tracker t;  // registers the built-in plugins
  const auto gaze = describe_plugins("gaze.pupil");
  REQUIRE(gaze.size() == 1);
  CHECK(gaze[0]["kind"] == "calibration");
  REQUIRE(gaze[0].contains("procedures"));
  CHECK(gaze[0]["procedures"][0]["outputs"][0]["id"] == "oi/model/gaze_pupil");
  bool reads_model = false;
  for (const auto& i : gaze[0]["inputs"]) reads_model = reads_model || i["id"] == "oi/model/gaze_pupil";
  CHECK(reads_model);
}

TEST_CASE("a procedure needs tracking, and a plugin in use") {
  Tracker t;
  REQUIRE_THROWS_AS(t.commands().invoke("calibration.start", {{"plugin", "gaze.eye_model"}}), CommandError);
  t.commands().invoke("calibration.set", {{"plugins", Json::array()}});
  t.set_analysis(Json::array({"blinks.status"}));  // no gaze calibration: no saccades (PLUGINS-SPEC 7)
  t.commands().invoke("tracking.start");
  REQUIRE_THROWS_AS(t.commands().invoke("calibration.start", {{"plugin", "gaze.eye_model"}}), CommandError);
  t.commands().invoke("tracking.stop");
}

TEST_CASE("a 9-point gaze calibration on synthetic eyes gives gaze in degrees") {
  Tracker t;
  t.commands().invoke("calibration.set", {{"plugins", Json::array({"gaze.pupil"})}});
  // Short phases, so the test is quick: the synthetic subject gets to a target in 0.15 s.
  t.commands().invoke("settings.set", {{"path", "calibration.gaze.pupil.settle"}, {"value", 0.3}});
  t.commands().invoke("settings.set", {{"path", "calibration.gaze.pupil.collect"}, {"value", 0.25}});
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 100; }, 5.0));

  // Uncalibrated: no gaze.
  {
    const auto s = t.latest_sample();
    REQUIRE(s);
    CHECK_FALSE(s->read<out::GazeAngles>(Eye::Left).good());
  }

  const Json started = t.commands().invoke("calibration.start", {{"plugin", "gaze.pupil"}, {"procedure", "grid"}});
  CHECK(started["active"] == true);
  CHECK(started["targets"] == 9);
  REQUIRE(wait_for([&] { return t.calibration_status()["active"] == false; }, 20.0));
  const Json result = t.calibration_status()["result"];
  INFO(result.dump());
  REQUIRE(result["ok"] == true);

  const auto model = t.models().get("oi/model/gaze_pupil");
  REQUIRE(model);
  CHECK(model->source == "fitted");
  CHECK(!model->wall_time.empty());
  for (const char* eye : {"left", "right"}) {
    INFO(eye);
    // On targets left out of the fit: small but not zero.
    CHECK(model->quality[std::string(eye) + "_left_out_deg"].get<double>() < 0.3);
  }

  // The subject now looks somewhere new: the calibrated gaze says where.
  t.source()->show_target(true, 6.0, -4.0);
  std::this_thread::sleep_for(std::chrono::milliseconds(400));
  const auto s = t.latest_sample();
  REQUIRE(s);
  for (int e = 0; e < kEyeCount; ++e) {
    INFO("eye " << e);
    const auto gaze = s->read<out::GazeAngles>(kEyes[static_cast<std::size_t>(e)]);
    REQUIRE(gaze.good());
    CHECK_THAT(gaze->h, Catch::Matchers::WithinAbs(6.0, 0.5));
    CHECK_THAT(gaze->v, Catch::Matchers::WithinAbs(-4.0, 0.5));
  }
  // The same calibration gives both eyes together and the vergence (PLUGINS-SPEC 20): the
  // synthetic eyes look at the same point, so they don't converge.
  const auto both = s->read<out::GazeConjugateAngles>();
  REQUIRE(both.good());
  CHECK_THAT(both->h, Catch::Matchers::WithinAbs(6.0, 0.5));
  CHECK_THAT(both->v, Catch::Matchers::WithinAbs(-4.0, 0.5));
  const auto vergence = s->read<out::GazeVergence>();
  REQUIRE(vergence.good());
  CHECK_THAT(vergence->h, Catch::Matchers::WithinAbs(0.0, 0.5));
  CHECK_THAT(vergence->v, Catch::Matchers::WithinAbs(0.0, 0.5));
  CHECK(std::isnan(vergence->t));  // no torsion measured
  CHECK(s->read<out::GazeConjugateScreenPoint>().good());

  // Forgetting the model stops the calibrated data.
  t.commands().invoke("models.reset", {{"id", "oi/model/gaze_pupil"}});
  CHECK_FALSE(t.models().get("oi/model/gaze_pupil"));
  t.commands().invoke("tracking.stop");
}

TEST_CASE("both eyes together and the vergence, from a calibration's per-eye gaze") {
  // PLUGINS-SPEC 20: what every per-eye calibration gives, through BothEyesGaze.
  Settings settings;
  Declarations d(settings, "calibration.test.", "test", 0);
  BothEyesGaze both;
  both.declare(d, true);
  const auto layout = SampleLayout::build({d.take()}, {Eye::Left, Eye::Right});
  using G = BothEyesGaze::EyeGaze;
  {
    // Converging 4 deg, the left eye 1 deg higher, the tops of the eyes turned 2 deg toward each
    // other (the left eye clockwise, the right counterclockwise, as the subject sees them).
    auto s = SampleBlock::make(layout);
    both.write(*s, {G{.status = Status::Good, .h = 3, .v = 1.5, .torsion = 1, .x = 30, .y = 10},
                    G{.status = Status::Good, .h = -1, .v = 0.5, .torsion = -1, .x = -10, .y = 6}});
    const auto c = s->read<out::GazeConjugateAngles>();
    REQUIRE(c.good());
    CHECK(c->h == 1.0);
    CHECK(c->v == 1.0);
    const auto v = s->read<out::GazeVergence>();
    REQUIRE(v.good());
    CHECK(v->h == 4.0);  // left minus right: converging is positive
    CHECK(v->v == 1.0);  // the left eye higher is positive
    CHECK(v->t == 2.0);  // incyclovergence is positive
    const auto p = s->read<out::GazeConjugateScreenPoint>();
    REQUIRE(p.good());
    CHECK(p->point.x == 10.0);
    CHECK(p->point.y == 8.0);
  }
  {
    // The left eye lost (a blink): both together is the right eye's, no vergence.
    auto s = SampleBlock::make(layout);
    both.write(*s, {G{.status = Status::NoPupil}, G{.status = Status::Good, .h = -1, .v = 0.5, .x = -10, .y = 6}});
    REQUIRE(s->read<out::GazeConjugateAngles>().good());
    CHECK(s->read<out::GazeConjugateAngles>()->h == -1.0);
    CHECK(s->read<out::GazeConjugateScreenPoint>()->point.x == -10.0);
    CHECK(s->read<out::GazeVergence>().status() == Status::NoPupil);
  }
  {
    // Torsion in one eye only: h and v vergence, no torsional.
    auto s = SampleBlock::make(layout);
    both.write(*s, {G{.status = Status::Good, .h = 1, .v = 0, .torsion = 3}, G{.status = Status::Good, .h = 0, .v = 0}});
    REQUIRE(s->read<out::GazeVergence>().good());
    CHECK(std::isnan(s->read<out::GazeVergence>()->t));
    CHECK_FALSE(s->read<out::GazeConjugateScreenPoint>().good());  // no screen points given
  }
  {
    // Neither eye: nothing.
    auto s = SampleBlock::make(layout);
    both.write(*s, {G{.status = Status::NotMeasured}, G{.status = Status::NoPupil}});
    CHECK_FALSE(s->read<out::GazeConjugateAngles>().good());
    CHECK_FALSE(s->read<out::GazeVergence>().good());
  }
}

TEST_CASE("the eye model is the default calibration") {
  Tracker t;
  CHECK(t.calibration_config().size() == 1);
  CHECK(t.calibration_config()[0]["step"] == "gaze.eye_model");
}

TEST_CASE("a procedure can be stopped, and nothing is fitted") {
  Tracker t;
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 50; }, 5.0));
  t.commands().invoke("calibration.start", {{"plugin", "gaze.eye_model"}, {"procedure", "grid"}});
  REQUIRE(wait_for([&] { return t.calibration_status().value("phase", "") != "waiting"; }, 5.0));
  const Json stopped = t.commands().invoke("calibration.stop");
  CHECK(stopped["active"] == false);
  CHECK(stopped["result"]["message"] == "stopped");
  CHECK_FALSE(t.models().get("oi/model/eye"));
  t.commands().invoke("tracking.stop");
}

TEST_CASE("the head reference needs a head pose") {
  register_builtin_calibrations();
  auto plugin = CalibrationRegistry::instance().create("head.reference");
  REQUIRE(plugin);
  Settings settings;
  // A stage before it provides the head's orientation, as a face stage would.
  Declarations head(settings, "test.", "test.head", 0);
  const auto orientation = head.provide<out::HeadOrientation>();
  Declarations reference(settings, "calibration.head.reference.", "head.reference", 1);
  plugin->declare(reference);
  const auto layout = SampleLayout::build({head.take(), reference.take()}, {Eye::Left, Eye::Right});
  auto with_head = [&](double yaw, double pitch, double roll) {
    auto b = SampleBlock::make(layout);
    b->write(orientation, 0, Status::Good).euler = head_euler_from_ypr(yaw, pitch, roll);
    return b;
  };
  ModelStore models;
  std::vector<TaggedSample> samples(20);
  // No head pose: fails, says why.
  for (auto& t : samples) t.sample = SampleBlock::make(layout);
  auto r = plugin->fit("reset", samples, models, *settings.snapshot());
  CHECK_FALSE(r.ok);
  // A head turned 5° right, 2° down: that becomes zero.
  for (auto& t : samples) t.sample = with_head(5, -2, 0.5);
  r = plugin->fit("reset", samples, models, *settings.snapshot());
  REQUIRE(r.ok);
  for (auto& m : r.models) models.set(m);
  auto s = with_head(8, -2, 0.5);
  plugin->apply(*s, models, *settings.snapshot());
  const auto rel = s->read<out::HeadRelative>();
  REQUIRE(rel.good());
  double yaw = 0, pitch = 0, roll = 0;
  ypr_from_head_euler(rel->euler, yaw, pitch, roll);
  CHECK_THAT(yaw, Catch::Matchers::WithinAbs(3.0, 1e-9));
  CHECK_THAT(pitch, Catch::Matchers::WithinAbs(0.0, 1e-9));
}

TEST_CASE("head fixed: the pose set, every frame, so the head reference works without a face") {
  Tracker t;
  t.commands().invoke("pipeline.set", {{"frameset", Json::array({"head.fixed"})}});
  t.commands().invoke("settings.set", {{"path", "pipeline.head.fixed.yaw"}, {"value", 3.0}});
  t.commands().invoke("settings.set", {{"path", "pipeline.head.fixed.distance"}, {"value", 570.0}});
  t.commands().invoke("calibration.set", {{"plugins", Json::array({"head.reference"})}});
  // No gaze calibration: blinks only (saccades read the gaze, PLUGINS-SPEC 7).
  t.set_analysis(Json::array({"blinks.status"}));
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 50; }, 5.0));
  {
    const auto s = t.latest_sample();
    REQUIRE(s);
    const auto head = s->read<out::HeadOrientation>();
    REQUIRE(head.good());
    double yaw = 0, pitch = 0, roll = 0, right = 0, up = 0, distance = 0;
    ypr_from_head_euler(head->euler, yaw, pitch, roll);
    camera_from_head_position(s->read<out::HeadPosition>()->position, right, up, distance);
    CHECK(yaw == 3.0);
    CHECK(distance == 570.0);
  }
  t.commands().invoke("calibration.start", {{"plugin", "head.reference"}});
  REQUIRE(wait_for([&] { return t.calibration_status()["active"] == false; }, 10.0));
  INFO(t.calibration_status().dump());
  CHECK(t.calibration_status()["result"]["ok"] == true);
  std::this_thread::sleep_for(std::chrono::milliseconds(50));
  const auto s = t.latest_sample();
  REQUIRE(s);
  const auto relative = s->read<out::HeadRelative>();
  REQUIRE(relative.good());
  CHECK_THAT(relative->euler.z, Catch::Matchers::WithinAbs(0.0, 1e-9));
  t.commands().invoke("tracking.stop");
}

TEST_CASE("gaze.pupil before a grid: one target places an average eye's map (PLUGINS-SPEC 8.8)") {
  Tracker t;
  t.commands().invoke("calibration.set", {{"plugins", Json::array({"gaze.pupil"})}});
  // The synthetic eyes' rig: 150 px per unit sine of an average eye (10.4 mm): 0.0693 mm per pixel.
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 100; }, 5.0));
  // No grid yet: one target is enough.
  const Json list = t.calibration_list();
  for (const auto& p : list["plugins"]) {
    for (const auto& proc : p["procedures"]) CHECK(proc["ready"] == true);
  }
  t.commands().invoke("calibration.start", {{"plugin", "gaze.pupil"}, {"procedure", "one_point"}});
  REQUIRE(wait_for([&] { return t.calibration_status()["active"] == false; }, 10.0));
  INFO(t.calibration_status().dump());
  REQUIRE(t.calibration_status()["result"]["ok"] == true);
  const auto model = t.models().get("oi/model/gaze_pupil");
  REQUIRE(model);
  CHECK(model->values["default"] == true);
  CHECK(model->values["drift"].empty());  // nothing to compare with yet
  // The truth: where the synthetic eyes look.
  for (const auto& [h, v] : std::vector<std::pair<double, double>>{{6.0, -4.0}, {-8.0, 5.0}}) {
    t.source()->show_target(true, h, v);
    std::this_thread::sleep_for(std::chrono::milliseconds(400));
    const auto s = t.latest_sample();
    REQUIRE(s);
    for (int e = 0; e < kEyeCount; ++e) {
      INFO("eye " << e << " looking at " << h << ", " << v);
      const auto gaze = s->read<out::GazeAngles>(kEyes[static_cast<std::size_t>(e)]);
      REQUIRE(gaze.good());
      CHECK_THAT(gaze->h, Catch::Matchers::WithinAbs(h, 0.3));
      CHECK_THAT(gaze->v, Catch::Matchers::WithinAbs(v, 0.3));
      CHECK(gaze->basis == gaze_basis::kAverage);  // said in the data (PLUGINS-SPEC 8.8)
    }
    const auto both = s->read<out::GazeConjugateAngles>();
    REQUIRE(both.good());
    CHECK(both->basis == gaze_basis::kAverage);
  }
  // And in the data file: the word, in its column next to h and v.
  const std::filesystem::path data =
      std::filesystem::temp_directory_path() / ("openiris2-test-basis-" + std::to_string(std::random_device{}()));
  t.settings().set("recording.folder", data.string());
  const std::string folder = t.commands().invoke("recording.start", {{"name", "basis"}}).at("folder").get<std::string>();
  REQUIRE(wait_for([&] { return t.stats().recorder.framesets_written > 50; }, 5.0));
  t.commands().invoke("recording.stop");
  t.commands().invoke("tracking.stop");
  std::ifstream in(std::filesystem::path(folder) / "basis_samples.tsv");
  std::string header, row;
  REQUIRE(std::getline(in, header));
  REQUIRE(std::getline(in, row));
  auto cells = [](const std::string& line) {
    std::vector<std::string> out;
    std::stringstream ss(line);
    std::string cell;
    while (std::getline(ss, cell, '\t')) out.push_back(cell);
    return out;
  };
  const auto names = cells(header), values = cells(row);
  for (const char* column : {"left_gaze_angles_basis", "right_gaze_angles_basis", "gaze_conjugate_angles_basis"}) {
    INFO(column);
    const auto it = std::find(names.begin(), names.end(), column);
    REQUIRE(it != names.end());
    const auto i = static_cast<std::size_t>(it - names.begin());
    REQUIRE(i < values.size());
    CHECK(values[i] == "average");
  }
  std::error_code ec;
  std::filesystem::remove_all(data, ec);
}

namespace {
// A calibration that gives one gaze for both eyes, as a webcam network's does (gaze.embedding),
// fixed: for the traces' test.
class JointGazeForTest : public CalibrationPlugin {
 public:
  [[nodiscard]] std::string name() const override { return "test.both_eyes"; }
  void declare(Declarations& d) override {
    d.describe("Both eyes (test)", "For tests", "One gaze for both eyes (tests).", "Writes 3°, -2°.");
    out_ = d.provide<out::GazeConjugateAngles>();
  }
  [[nodiscard]] std::vector<ProcedureInfo> procedures(const SettingsSnapshot&) const override { return {}; }
  FitResult fit(const std::string&, const std::vector<TaggedSample>&, const ModelStore&, const SettingsSnapshot&) override {
    return {};
  }
  void apply(SampleBlock& s, const ModelStore&, const SettingsSnapshot&) override {
    auto& g = s.write(out_, 0, Status::Good);
    g.h = 3;
    g.v = -2;
  }

 private:
  Out<out::GazeConjugateAngles> out_;
};
}  // namespace

TEST_CASE("the traces carry the gaze for both eyes, for the Calibrate tab's plot") {
  CalibrationRegistry::instance().add({"test.both_eyes", "One gaze for both eyes (tests).", [] { return std::make_unique<JointGazeForTest>(); }});
  Tracker t;
  t.settings().set("source.synthetic.frame_rate", 500.0);
  t.set_calibration(Json::array({"test.both_eyes"}));
  REQUIRE(t.plugin_problems().empty());
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 50; }, 5.0));
  const auto traces = t.trace_since(-1e300, 200);
  t.commands().invoke("tracking.stop");
  const auto at = std::find(traces.names.begin(), traces.names.end(), "gaze_conjugate_angles_h");
  REQUIRE(at != traces.names.end());
  const auto& h = traces.columns[static_cast<std::size_t>(at - traces.names.begin())];
  REQUIRE_FALSE(h.empty());
  CHECK(h.back() == 3.0f);
}

TEST_CASE("the gaze basis: how each sample's gaze was made, its values as the definitions list them (PLUGINS-SPEC 8.8)") {
  using namespace gaze_basis;
  CHECK(of(true, false, 0, 0, kNaN, kNaN) == kAverage);
  CHECK(of(true, true, 30, 0, 10, 10) == kAverage);  // an average eye has no range
  CHECK(of(false, false, 10.9, -10.9, 10, 10) == kFitted);
  CHECK(of(false, false, 11.1, 0, 10, 10) == kFittedOutside);
  CHECK(of(false, false, 0, -11.1, 10, 10) == kFittedOutside);
  CHECK(of(false, true, 0, 0, 10, 10) == kFallback);
  CHECK(of(false, true, 0, 20, 10, 10) == kFallbackOutside);
  CHECK(of(false, false, 40, 40, kNaN, kNaN) == kFitted);  // no range recorded: never outside
  CHECK(of(false, false, 5, 5, 10, 10, true) == kTaught);  // fitted to another tracker's gaze
  CHECK(of(false, false, 12, 0, 10, 10, true) == kTaughtOutside);
  // The constants are the definitions' values, in order, for each eye and both together.
  for (const OutputDef* def : {&out::GazeAngles::def(), &out::GazeConjugateAngles::def()}) {
    INFO(def->id);
    const FieldDef* basis = nullptr;
    for (const auto& f : def->fields) {
      if (f.id == "basis") basis = &f;
    }
    REQUIRE(basis);
    REQUIRE(basis->values.size() == 8);
    CHECK(basis->values[kFitted] == "fitted");
    CHECK(basis->values[kFittedOutside] == "fitted, outside");
    CHECK(basis->values[kFallback] == "fallback");
    CHECK(basis->values[kFallbackOutside] == "fallback, outside");
    CHECK(basis->values[kTaught] == "taught");
    CHECK(basis->values[kTaughtOutside] == "taught, outside");
    CHECK(basis->values[kAverage] == "average");
    CHECK(basis->values[kByHand] == "by hand");
  }
}
