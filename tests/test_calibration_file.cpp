// The calibration record (PLUGINS-SPEC 8.7): a run is kept in the store with the models it fitted, and
// the record (models, runs, steps) is saved and loaded as one file, and kept with a recording as one
// file in its folder; a run's frames fit again with other settings; a drift check of a loaded
// calibration moves only the offset and names the run it came from.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <random>
#include <thread>

#include "rig_support.hpp"
#include "openiris/calibration_file.hpp"
#include "openiris/clock.hpp"
#include "openiris/model_files.hpp"
#include "openiris/outputs.hpp"
#include "openiris/playback.hpp"
#include "openiris/simulated_subject.hpp"
#include "openiris/tracker.hpp"

using namespace oi;
using Catch::Matchers::WithinAbs;
namespace fs = std::filesystem;

namespace {

// Every test of this program writes its data (logs, recordings) to a temporary folder,
// not the user's ~/OpenIris2, unless OPENIRIS_DATA is already set.
const bool kTestData = [] {
  const fs::path p = fs::temp_directory_path() / "openiris2-tests-data";
#if defined(_WIN32)
  if (!std::getenv("OPENIRIS_DATA")) _putenv_s("OPENIRIS_DATA", p.string().c_str());
#else
  setenv("OPENIRIS_DATA", p.string().c_str(), 0);
#endif
  return true;
}();

fs::path temp_folder(const std::string& name) {
  static std::mt19937_64 rng(std::random_device{}());
  fs::path p = fs::temp_directory_path() / ("openiris2-test-" + name + "-" + std::to_string(rng()));
  fs::create_directories(p);
  return p;
}

bool wait_for(const std::function<bool()>& done, double seconds) {
  const double end = now() + seconds;
  while (now() < end) {
    if (done()) return true;
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  return done();
}

void set(Tracker& t, const std::string& path, const Json& value) {
  t.commands().invoke("settings.set", {{"path", path}, {"value", value}});
}

/// A run as a procedure would keep it, with these models (no frames: the tests that read them run a
/// procedure), in effect; its id.
std::string keep_run(Tracker& t, const std::string& plugin, const std::string& procedure, std::vector<Model> models) {
  CalibrationRunInfo info;
  info.component = plugin;
  info.procedure = procedure;
  info.name = procedure;
  FitResult fit;
  fit.ok = true;
  RunRecord run = make_run_record(info, fit, {}, {});
  run.id = t.models().unused_run_id(run.id);
  for (auto& m : models) m.run = run.id;
  t.models().add({std::move(models), {std::make_shared<const RunRecord>(run)}});
  return run.id;
}

/// The calibration in effect, saved to `file` and read back.
Json saved_record(Tracker& t, const fs::path& file) {
  t.commands().invoke("calibration.save", {{"file", file.string()}});
  return read_calibration_record(file);
}

Json run_procedure(Tracker& t, const std::string& plugin, const std::string& procedure) {
  t.commands().invoke("calibration.start", {{"component", plugin}, {"procedure", procedure}});
  REQUIRE(wait_for([&] { return t.calibration_status()["active"] == false; }, 40.0));
  return t.calibration_status()["result"];
}

/// Gaze of the left eye while the subject looks at (h, v), once the tracker has caught up.
Output<out::EyeAngles> look(Tracker& t, double h, double v, SampleRef& keep) {
  t.source()->subject()->look_at({h, v}, kFarAway);
  std::this_thread::sleep_for(std::chrono::milliseconds(400));
  keep = t.latest_sample();
  REQUIRE(keep);
  return keep->read<out::EyeAngles>(Eye::Left);
}

/// A model's values without what a drift check changes (offsets, the checks).
Json without_offsets(Json values) {
  for (auto& [key, group] : values["groups"].items()) group.erase("offset");
  values.erase("drift");
  return values;
}

}  // namespace

TEST_CASE("calibration record: a run is kept with its models; saved, loaded, fitted again; a drift check names its run", "[slow]") {
  REQUIRE(kTestData);
  const fs::path data = temp_folder("calfiles");
  Tracker t;
  test::use_rig_of_source(t);  // the rig is the profile's: this test's source draws with its own
  set(t, "recording.folder", data.string());
  set(t, "recording.participant", "P01");
  t.commands().invoke("calibration.set", {{"steps", Json::array({"oi.gaze.regression"})}});
  set(t, "calibration.gaze.regression.settle", 0.3);
  set(t, "calibration.gaze.regression.collect", 0.25);
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 100; }, 5.0));

  // A run, not recording: kept in memory with its models, no file (PLUGINS-SPEC 8.7).
  const Json result = run_procedure(t, "oi.gaze.regression", "grid");
  INFO(result.dump());
  REQUIRE(result["ok"] == true);
  REQUIRE(result["run"].is_string());
  const std::string run_id = result["run"].get<std::string>();
  CHECK(run_id.rfind("P01_", 0) == 0);
  CHECK_FALSE(fs::exists(data / "calibrations"));
  const auto fitted = t.models().get("oi/gaze/regression_model");
  REQUIRE(fitted);
  CHECK(fitted->run == run_id);
  REQUIRE(t.models().run(run_id));

  // Saved: the record holds the models, the run behind them and the steps.
  const fs::path file = data / "cal.json";
  const Json saved = saved_record(t, file);
  CHECK(saved["version"] == 10);
  CHECK(saved["pipeline"]["eye"].size() == 3);
  REQUIRE(saved["calibration"].size() == 1);
  CHECK(saved["calibration"][0]["step"] == "oi.gaze.regression");
  CHECK_FALSE(saved["build"].get<std::string>().empty());
  REQUIRE(saved["models"].size() == 1);
  CHECK(saved["models"][0]["id"] == "oi/gaze/regression_model");
  CHECK(saved["models"][0]["run"] == run_id);
  REQUIRE(saved["runs"].size() == 1);
  const Json& run = saved["runs"][0];
  CHECK(run["id"] == run_id);
  CHECK(run["component"] == "oi.gaze.regression");
  CHECK(run["procedure"] == "grid");
  CHECK(run["ok"] == true);
  CHECK(run["participant"] == "P01");
  REQUIRE(run["targets"].size() == 10);  // as shown: the 9, and the center again last
  CHECK(run["targets"][9] == run["targets"][0]);
  CHECK(run["settings"]["calibration.gaze.regression.collect"] == 0.25);
  CHECK(run["settings"].contains("rig.screen.distance"));  // the screen: the rig's
  // The rig it used, and which camera each view is (PLUGINS-SPEC 8.9).
  CHECK(run["settings"].contains("rig.camera0.x"));
  CHECK(run["settings"].contains("rig.camera1.focal_px"));
  CHECK(run["settings"].contains("rig.camera1.calibration"));
  CHECK(run["settings"].contains("rig.lights_fixed_to"));
  CHECK_FALSE(run["settings"].contains("rig.eye_distance"));  // the head model's, not the rig's (8.14)
  CHECK(run["frames"]["cameras"] == Json::array({0, 1}));
  REQUIRE(run["inputs"].size() == 2);  // the pupil, and the glints the profile finds
  // Every frame used: one row each, with the target showing and the inputs' numbers.
  const Json& frames = run["frames"];
  CHECK(frames["rows"].size() == result["samples"].get<std::size_t>());
  const auto& columns = frames["columns"];
  auto has = [&](const std::string& c) { return std::find(columns.begin(), columns.end(), c) != columns.end(); };
  CHECK(has("target"));
  CHECK(has("oi/pupil/center[0].center.x"));
  CHECK(has("oi/pupil/center[1].status"));
  CHECK(has("oi/glints[0].glints.count"));
  SampleRef keep;
  const auto before = look(t, 6.0, -4.0, keep);
  REQUIRE(before.good());
  const double h_before = before->h, v_before = before->v;

  // Loading it puts the same model back: the same gaze, with its run.
  t.commands().invoke("models.reset", {{"id", "oi/gaze/regression_model"}});
  CHECK_FALSE(look(t, 6.0, -4.0, keep).good());
  CHECK_FALSE(t.models().run(run_id));  // nothing in effect points to it: let go
  const Json loaded = t.commands().invoke("calibration.load", {{"file", file.string()}});
  CHECK_FALSE(loaded.contains("warning"));
  const auto back = t.models().get("oi/gaze/regression_model");
  REQUIRE(back);
  CHECK(back->source == "loaded");
  CHECK(back->run == run_id);
  CHECK(t.models().run(run_id));
  CHECK(back->values == fitted->values);
  const auto after = look(t, 6.0, -4.0, keep);
  REQUIRE(after.good());
  CHECK_THAT(after->h, WithinAbs(h_before, 0.3));
  CHECK_THAT(after->v, WithinAbs(v_before, 0.3));

  // Fitted again from its frames with the λ it chose, fixed: the same model (linear, the default).
  const Json& full = fitted->values["groups"]["left"]["variants"][0];
  CHECK(full["terms"] == Json{{"quadratic", false}, {"cubic", false}, {"interactions", false}});
  const Json same = t.commands().invoke(
      "calibration.refit", {{"run", run_id}, {"settings", {{"calibration.gaze.regression.lambda", full["lambda"].get<double>()}}}});
  INFO(same.dump().substr(0, 400));
  REQUIRE(same["ok"] == true);
  CHECK(same["samples"] == result["samples"]);
  CHECK(same["run"] == run_id);
  // The setting fixes λ for both eyes, taken from the left eye's full fit (the fallback without the
  // glint chose its own). The right eye is the same model only when it chose the same λ; otherwise
  // it now uses the left's.
  for (const char* eye : {"left", "right"}) {
    const Json& a = fitted->values["groups"][eye]["variants"][0];
    const Json& b = same["models"][0]["values"]["groups"][eye]["variants"][0];
    CHECK(b["terms"] == full["terms"]);
    CHECK(b["lambda"] == full["lambda"]);
    if (a["lambda"] != full["lambda"]) continue;
    for (const char* c : {"coef_h", "coef_v", "mean", "scale"}) {
      REQUIRE(a[c].size() == b[c].size());
      for (std::size_t i = 0; i < a[c].size(); ++i) CHECK_THAT(b[c][i].get<double>(), WithinAbs(a[c][i].get<double>(), 1e-9));
    }
    CHECK_THAT(b["b_h"].get<double>(), WithinAbs(a["b_h"].get<double>(), 1e-9));
  }
  // The same from the saved record (one run: no need to name it); with more terms, another model;
  // the models in effect don't change.
  const Json changed = t.commands().invoke(
      "calibration.refit", {{"file", file.string()},
                            {"settings", {{"calibration.gaze.regression.quadratic", true}, {"calibration.gaze.regression.interactions", true}}}});
  REQUIRE(changed["ok"] == true);
  CHECK(changed["models"][0]["values"]["groups"]["left"]["variants"][0]["terms"] ==
        Json{{"quadratic", true}, {"cubic", false}, {"interactions", true}});
  CHECK(t.models().get("oi/gaze/regression_model")->run == run_id);
  CHECK_THROWS_AS(t.commands().invoke("calibration.refit", {{"run", "no such run"}}), CommandError);
  CHECK_THROWS_AS(t.commands().invoke("calibration.refit", Json::object()), CommandError);

  // A drift check of the loaded calibration: only the offset changes, and its run names the first,
  // which stays (the record keeps what the model moved on from).
  const Json drift = run_procedure(t, "oi.gaze.regression", "one_point");
  INFO(drift.dump());
  REQUIRE(drift["ok"] == true);
  const std::string drift_id = drift["run"].get<std::string>();
  const RunPtr drift_run = t.models().run(drift_id);
  REQUIRE(drift_run);
  CHECK(drift_run->from() == run_id);
  CHECK(drift_run->head["procedure"] == "one_point");
  CHECK(t.models().run(run_id));
  const auto updated = t.models().get("oi/gaze/regression_model");
  REQUIRE(updated);
  CHECK(updated->run == drift_id);
  CHECK(without_offsets(updated->values) == without_offsets(back->values));
  CHECK(updated->values["drift"].size() == 2);  // one check per eye
  CHECK(updated->values["groups"]["left"]["offset"] != back->values["groups"]["left"]["offset"]);
  const Json after_drift = saved_record(t, data / "drifted.json");
  CHECK(after_drift["runs"].size() == 2);
  CHECK(after_drift["runs"][1]["from"] == run_id);  // sorted by id: the drift check is the later

  t.commands().invoke("tracking.stop");
  std::error_code ec;
  fs::remove_all(data, ec);
}

TEST_CASE("calibration record: which eyes saw each target, saved and fitted again so (PLUGINS-SPEC 20.4)", "[slow]") {
  const fs::path data = temp_folder("caleyes");
  Tracker t;
  test::use_rig_of_source(t);  // the rig is the profile's: this test's source draws with its own
  set(t, "recording.folder", data.string());
  t.commands().invoke("calibration.set", {{"steps", Json::array({"oi.gaze.regression"})}});
  set(t, "calibration.gaze.regression.settle", 0.3);
  set(t, "calibration.gaze.regression.collect", 0.25);
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 100; }, 5.0));
  REQUIRE(run_procedure(t, "oi.gaze.regression", "grid")["ok"] == true);
  const auto before = t.models().get("oi/gaze/regression_model");
  REQUIRE(before);

  // The left eye only: its map fitted again, the right's as it was.
  set(t, "calibration.target_eyes", "left");
  const Json result = run_procedure(t, "oi.gaze.regression", "grid");
  INFO(result.dump());
  REQUIRE(result["ok"] == true);
  CHECK(result["eyes"] == "left");
  const auto after = t.models().get("oi/gaze/regression_model");
  CHECK(after->values["groups"]["right"] == before->values["groups"]["right"]);
  const RunPtr run = t.models().run(result["run"].get<std::string>());
  REQUIRE(run);
  CHECK(run->head["eyes"] == "left");
  CHECK(run->head["target_eyes"] == Json(std::vector<std::string>(10, "left")));  // the 9, and the center again last

  // Fitted again: each target's eyes as the run says, the right's map as it was then.
  const Json again = t.commands().invoke("calibration.refit", {{"run", run->id}});
  REQUIRE(again["ok"] == true);
  CHECK(again["eyes"] == "left");
  const Json& refit = again["models"][0]["values"]["groups"];
  CHECK(refit["right"] == before->values["groups"]["right"]);
  const Json& a = after->values["groups"]["left"]["variants"][0];
  const Json& b = refit["left"]["variants"][0];
  REQUIRE(a["coef_h"].size() == b["coef_h"].size());
  for (std::size_t i = 0; i < a["coef_h"].size(); ++i)
    CHECK_THAT(b["coef_h"][i].get<double>(), WithinAbs(a["coef_h"][i].get<double>(), 1e-9));

  // A run that didn't say which eyes saw its targets: both saw every one.
  RunRecord old = *run;
  old.head.erase("eyes");
  old.head.erase("target_eyes");
  const Refit both = refit_calibration(old, Json::object());
  CHECK(both.eyes == "binocular");
  REQUIRE(both.result.ok);
  CHECK(both.result.models[0].values["groups"]["right"] !=
        before->values["groups"]["right"]);  // fitted on these frames

  t.commands().invoke("tracking.stop");
  std::error_code ec;
  fs::remove_all(data, ec);
}

TEST_CASE("calibration record: a failed run is not kept; the models only go with the runs that made them") {
  const fs::path data = temp_folder("calfail");
  Tracker t;
  test::use_rig_of_source(t);  // the rig is the profile's: this test's source draws with its own
  set(t, "recording.folder", data.string());
  t.commands().invoke("calibration.set", {{"steps", Json::array({"oi.gaze.regression"})}});
  set(t, "calibration.gaze.regression.settle", 0.2);
  set(t, "calibration.gaze.regression.collect", 0.3);
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 50; }, 5.0));

  // One target with no pupil found (nothing is darker than 0): it fails, and nothing is kept.
  set(t, "pipeline.pupil.threshold", 0.0);
  const Json result = run_procedure(t, "oi.gaze.regression", "one_point");
  INFO(result.dump());
  REQUIRE(result["ok"] == false);
  CHECK(result["run"].is_null());
  CHECK(t.models().contents().runs.empty());
  // Nothing to save.
  CHECK_THROWS_AS(t.commands().invoke("calibration.save", {{"file", (data / "none.json").string()}}), CommandError);
  CHECK_FALSE(fs::exists(data / "none.json"));

  // A run is kept while a model in effect points to it, or a run kept does (its `from`).
  Model one;
  one.id = "oi/gaze/regression_model";
  const std::string first = keep_run(t, "oi.gaze.regression", "grid", {one});
  CHECK(t.models().run(first));
  CHECK(t.models().unused_run_id(first) == first + "_2");
  CHECK(t.models().contents().runs.size() == 1);
  t.models().clear("oi/gaze/regression_model");
  CHECK_FALSE(t.models().run(first));
  t.commands().invoke("tracking.stop");
  std::error_code ec;
  fs::remove_all(data, ec);
}

TEST_CASE("calibration record: one format, the steps it was made with, and a profile's own") {
  const fs::path data = temp_folder("calsave");
  Tracker t;
  set(t, "recording.folder", data.string());
  set(t, "profiles.folder", (data / "profiles").string());
  t.commands().invoke("calibration.set", {{"steps", Json::array({"oi.gaze.regression", "oi.gaze.eye_model"})}});
  // Nothing in effect, nothing to save.
  CHECK_THROWS_AS(t.commands().invoke("calibration.save", {{"file", (data / "empty.json").string()}}), CommandError);
  Model gaze;
  gaze.id = "oi/gaze/regression_model";
  gaze.source = "fitted";
  gaze.by = "oi.gaze.regression: grid";
  gaze.values = {{"k", 1}};
  Model torsion;
  torsion.id = "oi/torsion/reference";
  torsion.source = "fitted";
  torsion.by = "oi.gaze.eye_model: Calibrate, 1 target";
  torsion.values = {{"left", {{"rings", 1}, {"angles", 2}, {"pattern", {0.5, -0.5}}}}};
  const std::string run_id = keep_run(t, "oi.gaze.eye_model", "one_point", {gaze, torsion});
  const fs::path file = data / "cal.json";
  const Json content = saved_record(t, file);
  CHECK(content["models"].size() == 2);
  CHECK(content["pipeline"]["eye"].size() == 3);
  CHECK(content["calibration"].size() == 2);
  REQUIRE(content["runs"].size() == 1);
  CHECK(content["runs"][0]["id"] == run_id);
  CHECK(content["runs"][0].contains("frames"));
  CHECK(t.commands().invoke("calibration.check", {{"file", file.string()}})["differences"].empty());

  // Cleared, then loaded: its models back, with their run.
  t.models().clear_all();
  CHECK(t.models().contents().runs.empty());
  const Json loaded = t.commands().invoke("calibration.load", {{"file", file.string()}});
  CHECK_FALSE(loaded.contains("warning"));
  REQUIRE(t.models().get("oi/gaze/regression_model"));
  CHECK(t.models().get("oi/gaze/regression_model")->source == "loaded");
  CHECK(t.models().get("oi/gaze/regression_model")->run == run_id);  // the run, with its frames
  CHECK(t.models().run(run_id));
  REQUIRE(t.models().get("oi/torsion/reference"));
  CHECK(t.models().get("oi/torsion/reference")->values == torsion.values);
  // The same run again is no other: loading twice is fine. A different one with its id is refused.
  CHECK_NOTHROW(t.commands().invoke("calibration.load", {{"file", file.string()}}));
  {
    Json other = content;
    other["runs"][0]["procedure"] = "another";
    std::ofstream out(data / "other.json");
    out << other.dump();
  }
  CHECK_THROWS_AS(t.commands().invoke("calibration.load", {{"file", (data / "other.json").string()}}), CommandError);

  // Steps added, other steps giving the same outputs: a note at most, never a problem (PLUGINS-SPEC 8.7, D540). The calibration
  // can be used when the component that made it is there and the steps give what it was fitted on.
  {
    Json eye = t.pipeline_config()["eye"];
    eye.push_back("oi.eyelids.edges");
    t.commands().invoke("pipeline.set", {{"eye", eye}});
    CHECK(t.commands().invoke("calibration.check", {{"file", file.string()}})["problems"].empty());
  }
  t.commands().invoke("pipeline.set", {{"eye", Json::array({"oi.pupil_approx.blob", "oi.pupil.centroid"})}});
  const Json check = t.commands().invoke("calibration.check", {{"file", file.string()}});
  CHECK(check["problems"].empty());
  REQUIRE(check["differences"].size() == 1);  // a note: fewer steps fed it
  CHECK(check["differences"][0].get<std::string>().find("eye steps") != std::string::npos);
  t.models().clear_all();
  const Json noted = t.commands().invoke("calibration.load", {{"file", file.string()}});  // loads, with the note
  CHECK(noted.contains("note"));
  CHECK(t.models().get("oi/gaze/regression_model"));
  // What it was fitted on: each input a run kept is an output some step in use gives.
  {
    Json ins = Json::array();
    const OutputDef* center = OutputCatalog::instance().find("oi/pupil/center");
    REQUIRE(center);
    ins.push_back({{"id", "oi/pupil/center"}, {"hash", center->hash}});
    Json kept = content;
    kept["runs"][0]["inputs"] = ins;
    auto write = [&](const char* name) { std::ofstream(data / name) << kept.dump(); };
    write("inputs.json");
    CHECK(t.commands().invoke("calibration.check", {{"file", (data / "inputs.json").string()}})["problems"].empty());
    // A step that gives it from nothing else is as good as another; none that gives it is a problem, said and refused.
    ins[0] = {{"id", "oi/pupil/ellipse"}, {"hash", OutputCatalog::instance().find("oi/pupil/ellipse")->hash}};  // oi.pupil.centroid gives it too
    ins.push_back({{"id", "oi/glints"}, {"hash", OutputCatalog::instance().find("oi/glints")->hash}});  // oi.glints.blob: not in these steps
    kept["runs"][0]["inputs"] = ins;
    write("inputs2.json");
    const Json absent = t.commands().invoke("calibration.check", {{"file", (data / "inputs2.json").string()}});
    INFO(absent["problems"].dump());
    REQUIRE(absent["problems"].size() == 1);
    CHECK(absent["problems"][0].get<std::string>().find("oi/glints") != std::string::npos);
    t.models().clear_all();
    CHECK_THROWS_AS(t.commands().invoke("calibration.load", {{"file", (data / "inputs2.json").string()}}), CommandError);
    CHECK_FALSE(t.models().get("oi/gaze/regression_model"));
    // An input defined differently from when it was fitted.
    ins = Json::array();
    ins.push_back({{"id", "oi/pupil/center"}, {"hash", center->hash + 1}});
    kept["runs"][0]["inputs"] = ins;
    write("inputs3.json");
    // (a note: a field added to a stable output changes its hash too, and the sample calibrations of the profiles are older than most)
    const Json changed = t.commands().invoke("calibration.check", {{"file", (data / "inputs3.json").string()}});
    CHECK(changed["problems"].empty());
    bool noted = false;
    for (const auto& d : changed["differences"]) noted = noted || d.get<std::string>().find("defined differently") != std::string::npos;
    CHECK(noted);
  }
  // The calibration in use lacking the component that made its models is a problem: loading says so, and "use" changes to its steps.
  t.commands().invoke("calibration.set", {{"steps", Json::array()}});
  CHECK(t.commands().invoke("calibration.check", {{"file", file.string()}})["problems"].size() == 1);
  CHECK_THROWS_AS(t.commands().invoke("calibration.load", {{"file", file.string()}}), CommandError);
  const Json used = t.commands().invoke("calibration.load", {{"file", file.string()}, {"pipeline", "use"}});
  CHECK_FALSE(used.contains("note"));
  CHECK(t.commands().invoke("calibration.check", {{"file", file.string()}})["problems"].empty());
  CHECK(t.commands().invoke("calibration.check", {{"file", file.string()}})["differences"].empty());
  // "keep" and the like are no longer a choice.
  CHECK_THROWS_AS(t.commands().invoke("calibration.load", {{"file", file.string()}, {"pipeline", "keep"}}), CommandError);
  CHECK_THROWS_AS(t.commands().invoke("calibration.load", {{"file", file.string()}, {"pipeline", "other"}}), CommandError);

  // A record of another version, or without its runs, is refused.
  {
    Json old = content;
    old["version"] = 4;
    std::ofstream out(data / "old.json");
    out << old.dump();
  }
  CHECK_THROWS_AS(t.commands().invoke("calibration.load", {{"file", (data / "old.json").string()}}), CommandError);
  // Version 5 had the earlier frame (y left, z up), and named components before an ID had three parts (D545), as version 6
  // did: refused, and the message says why and what to do; nothing reads or converts it (issue #94).
  {
    Json before = content;
    before["version"] = 5;
    std::ofstream out(data / "frame5.json");
    out << before.dump();
  }
  CHECK_THROWS_WITH(t.commands().invoke("calibration.load", {{"file", (data / "frame5.json").string()}}),
                    Catch::Matchers::ContainsSubstring("version 5") && Catch::Matchers::ContainsSubstring("reads version 10") &&
                        Catch::Matchers::ContainsSubstring("<who>.<family>.<method>") &&
                        Catch::Matchers::ContainsSubstring("<library>/<family>/<what>") &&
                        Catch::Matchers::ContainsSubstring("x forward, y right, z down") &&
                        Catch::Matchers::ContainsSubstring("calibrate again"));
  // Version 8 named the gaze calibrations by the role of the fit in a pair that was never built, before each
  // said its method (D553): refused as any other version is, and nothing converts it.
  {
    Json before = content;
    before["version"] = 8;
    std::ofstream out(data / "names8.json");
    out << before.dump();
  }
  CHECK_THROWS_WITH(t.commands().invoke("calibration.load", {{"file", (data / "names8.json").string()}}),
                    Catch::Matchers::ContainsSubstring("version 8") && Catch::Matchers::ContainsSubstring("reads version 10") &&
                        Catch::Matchers::ContainsSubstring("oi.gaze.eye_model") &&
                        Catch::Matchers::ContainsSubstring("calibrate again"));
  {
    Json alone = content;
    alone.erase("runs");
    std::ofstream out(data / "alone.json");
    out << alone.dump();
  }
  CHECK_THROWS_AS(t.commands().invoke("calibration.load", {{"file", (data / "alone.json").string()}}), CommandError);

  // A profile naming a calibration record loads it, after the models are cleared: a relative path is
  // beside the profile's file.
  fs::create_directories(data / "profiles");
  fs::copy_file(file, data / "profiles" / "cal.json");
  Json profile = {{"openiris2_profile", kProfileVersion},
                  {"name", "With its calibration"},
                  {"source", {{"type", "oi.cameras.synthetic"}}},
                  {"pipeline", content["pipeline"]},
                  {"calibration", Json::array({"oi.gaze.regression", "oi.gaze.eye_model"})},
                  {"calibration_files", Json::array({"cal.json"})}};
  {
    std::ofstream out(data / "profiles" / "With its calibration.json");
    out << profile.dump();
  }
  t.models().clear_all();
  t.models().set(gaze);  // cleared by the profile
  const Json r = t.commands().invoke("profile.load", {{"name", "With its calibration"}});
  CHECK(r["problems"].empty());
  REQUIRE(t.models().get("oi/torsion/reference"));
  CHECK(t.models().get("oi/torsion/reference")->run == run_id);
  // Missing: the profile loads, and says so.
  profile["name"] = "Its calibration missing";
  profile["calibration_files"] = Json::array({"missing.json"});
  {
    std::ofstream out(data / "profiles" / "Its calibration missing.json");
    out << profile.dump();
  }
  const Json missing = t.commands().invoke("profile.load", {{"name", "Its calibration missing"}});
  REQUIRE(missing["problems"].size() == 1);
  CHECK(missing["problems"][0].get<std::string>().find("isn't there") != std::string::npos);
  CHECK(t.models().all().empty());

  std::error_code ec;
  fs::remove_all(data, ec);
}

TEST_CASE("calibration record: a recording keeps it as one file in its folder, named in the sidecar with its hash; no run starts while it records", "[slow]") {
  const fs::path data = temp_folder("calrec");
  Tracker t;
  test::use_rig_of_source(t);  // the rig is the profile's: this test's source draws with its own
  set(t, "recording.folder", data.string());
  t.commands().invoke("calibration.set", {{"steps", Json::array({"oi.gaze.regression"})}});
  set(t, "calibration.gaze.regression.settle", 0.1);
  set(t, "calibration.gaze.regression.collect", 0.15);
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 20; }, 5.0));
  // Calibrated, then a drift check of it, then recorded: the runs behind the model are in the record.
  const Json before = run_procedure(t, "oi.gaze.regression", "grid");
  REQUIRE(before["ok"] == true);
  const std::string run = before["run"].get<std::string>();
  const Json during = run_procedure(t, "oi.gaze.regression", "one_point");
  REQUIRE(during["ok"] == true);
  const std::string drift = during["run"].get<std::string>();
  // Not while a procedure runs: it would end inside the recording.
  t.commands().invoke("calibration.start", {{"component", "oi.gaze.regression"}, {"procedure", "grid"}});
  CHECK_THROWS_AS(t.commands().invoke("recording.start", {{"name", "busy"}}), CommandError);
  t.commands().invoke("calibration.stop");
  const fs::path session = t.commands().invoke("recording.start", {{"name", "cal"}}).at("folder").get<std::string>();
  const fs::path record = session / "cal_calibration.json";
  REQUIRE(fs::exists(record));
  CHECK_FALSE(fs::exists(session / "calibrations"));
  // Nothing that makes a model or the cameras runs while it records (PLUGINS-SPEC 8.7, decision 2).
  CHECK_THROWS_AS(t.commands().invoke("calibration.start", {{"component", "oi.gaze.regression"}, {"procedure", "one_point"}}), CommandError);
  CHECK_THROWS_AS(t.commands().invoke("calibration.load", {{"file", record.string()}}), CommandError);
  CHECK_THROWS_AS(t.commands().invoke("models.reset", Json::object()), CommandError);
  CHECK(t.models().get("oi/gaze/regression_model"));
  t.commands().invoke("recording.stop");
  t.commands().invoke("tracking.stop");

  // The record holds the models, the drift check and the grid it moved (its `from`); the sidecar
  // names it with its hash, and holds none of it.
  const Json content = read_calibration_record(record);
  REQUIRE(content["runs"].size() == 2);
  CHECK(content["runs"][0]["id"] == run);
  CHECK(content["runs"][1]["id"] == drift);
  CHECK(content["runs"][1]["from"] == run);
  CHECK_FALSE(content["runs"][0]["frames"]["rows"].empty());
  const Json side = Json::parse(std::ifstream(session / "cal_samples.json"));
  REQUIRE(side.contains("calibration_record"));
  CHECK(side["calibration_record"]["file"] == "cal_calibration.json");
  std::ifstream in(record, std::ios::binary);
  const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  CHECK(side["calibration_record"]["sha256"] == sha256_hex(text.data(), text.size()));
  CHECK_FALSE(side.contains("models"));
  CHECK_FALSE(side.contains("pipeline"));
  CHECK_FALSE(side.contains("calibration"));
  const RecordedSession replayed = read_recorded_session(session);
  CHECK(replayed.initial.models.size() == 1);
  CHECK(replayed.initial.runs.size() == 2);
  CHECK(replayed.pipeline["eye"].size() == 3);

  // The session's record loads as any: its models and their frames.
  t.models().clear_all();
  t.commands().invoke("calibration.load", {{"file", record.string()}});
  REQUIRE(t.models().get("oi/gaze/regression_model"));
  CHECK(t.models().get("oi/gaze/regression_model")->run == drift);
  CHECK(t.models().run(run));
  // A recording itself isn't a calibration record.
  CHECK_THROWS_AS(t.commands().invoke("calibration.load", {{"file", session.string()}}), CommandError);

  // Changed since it was recorded: the session isn't opened with it.
  {
    std::ofstream out(record, std::ios::app);
    out << " ";
  }
  CHECK_THROWS_AS(read_recorded_session(session), std::runtime_error);

  std::error_code ec;
  fs::remove_all(data, ec);
}
