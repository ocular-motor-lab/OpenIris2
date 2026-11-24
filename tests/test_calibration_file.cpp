// Calibration files (PLUGINS-SPEC 8.7): every procedure run writes one, recording or not, failed or
// not; loading one puts its models back; its frames fit again with other settings; a drift check of
// a loaded calibration moves only the offset and names the file it came from.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <random>
#include <thread>

#include "openiris/calibration_file.hpp"
#include "openiris/clock.hpp"
#include "openiris/outputs.hpp"
#include "openiris/simulated_subject.hpp"
#include "openiris/tracker.hpp"

using namespace oi;
using Catch::Matchers::WithinAbs;
namespace fs = std::filesystem;

namespace {

// Every test of this program writes its data (calibration files, logs) to a temporary folder,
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

/// A run's file as a procedure would write it (the only kind of calibration file): its models and
/// the steps in use, with no frames (the tests that read them run a procedure).
fs::path write_run(Tracker& t, const fs::path& folder, const std::string& plugin, const std::string& procedure,
                   const std::vector<Model>& models) {
  CalibrationRunInfo info;
  info.component = plugin;
  info.procedure = procedure;
  info.name = procedure;
  info.pipeline = t.pipeline_config();
  info.calibration = t.calibration_config();
  FitResult fit;
  fit.ok = true;
  fit.models = models;
  return write_calibration_file(calibration_file_json(info, fit, {}, {}), folder, calibration_file_name("", plugin, procedure));
}

Json run_procedure(Tracker& t, const std::string& plugin, const std::string& procedure) {
  t.commands().invoke("calibration.start", {{"component", plugin}, {"procedure", procedure}});
  REQUIRE(wait_for([&] { return t.calibration_status()["active"] == false; }, 40.0));
  return t.calibration_status()["result"];
}

/// Gaze of the left eye while the subject looks at (h, v), once the tracker has caught up.
Output<out::GazeAngles> look(Tracker& t, double h, double v, SampleRef& keep) {
  t.source()->subject()->look_at({h, v}, kFarAway);
  std::this_thread::sleep_for(std::chrono::milliseconds(400));
  keep = t.latest_sample();
  REQUIRE(keep);
  return keep->read<out::GazeAngles>(Eye::Left);
}

/// A model's values without what a drift check changes (offsets, the checks).
Json without_offsets(Json values) {
  for (auto& [key, group] : values["groups"].items()) group.erase("offset");
  values.erase("drift");
  return values;
}

}  // namespace

TEST_CASE("calibration files: written by every run, loaded, fitted again, and updated by a drift check") {
  REQUIRE(kTestData);
  const fs::path data = temp_folder("calfiles");
  Tracker t;
  set(t, "recording.folder", data.string());
  set(t, "recording.participant", "P01");
  t.commands().invoke("calibration.set", {{"steps", Json::array({"gaze.pupil"})}});
  set(t, "calibration.gaze.pupil.settle", 0.3);
  set(t, "calibration.gaze.pupil.collect", 0.25);
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 100; }, 5.0));

  // A run, not recording: its file, in <data>/calibrations, named after the participant.
  const Json result = run_procedure(t, "gaze.pupil", "grid");
  INFO(result.dump());
  REQUIRE(result["ok"] == true);
  REQUIRE(result["file"].is_string());
  const fs::path file = result["file"].get<std::string>();
  REQUIRE(fs::exists(file));
  CHECK(file.parent_path() == data / "calibrations");
  CHECK(file.filename().string().rfind("P01_", 0) == 0);
  const Json saved = read_calibration_file(file);
  CHECK(saved["version"] == 4);
  CHECK_FALSE(saved.contains("kind"));  // one kind of calibration file
  CHECK(saved["component"] == "gaze.pupil");
  CHECK(saved["procedure"] == "grid");
  // The steps it ran with: the pipeline and the calibration.
  CHECK(saved["pipeline"]["eye"].size() == 3);
  REQUIRE(saved["calibration"].size() == 1);
  CHECK(saved["calibration"][0]["step"] == "gaze.pupil");
  CHECK(saved["ok"] == true);
  CHECK(saved["participant"] == "P01");
  REQUIRE(saved["targets"].size() == 10);  // as shown: the 9, and the center again last
  CHECK(saved["targets"][9] == saved["targets"][0]);
  CHECK(saved["settings"]["calibration.gaze.pupil.collect"] == 0.25);
  CHECK(saved["settings"].contains("rig.screen.distance"));  // the screen: the rig's
  // The rig it used, and which camera each view is (PLUGINS-SPEC 8.9).
  CHECK(saved["settings"].contains("rig.camera0.x"));
  CHECK(saved["settings"].contains("rig.camera1.focal_px"));
  CHECK(saved["settings"].contains("rig.camera1.calibration"));
  CHECK(saved["settings"].contains("rig.lights_fixed_to"));
  CHECK_FALSE(saved["settings"].contains("rig.eye_distance"));  // the head model's, not the rig's (8.14)
  CHECK(saved["frames"]["cameras"] == Json::array({0, 1}));
  CHECK_FALSE(saved["build"].get<std::string>().empty());
  REQUIRE(saved["models"].size() == 1);
  CHECK(saved["models"][0]["id"] == "oi/model/gaze_pupil");
  REQUIRE(saved["inputs"].size() == 2);  // the pupil, and the glints the profile finds
  // Every frame used: one row each, with the target showing and the inputs' numbers.
  const Json& frames = saved["frames"];
  CHECK(frames["rows"].size() == result["samples"].get<std::size_t>());
  const auto& columns = frames["columns"];
  auto has = [&](const std::string& c) { return std::find(columns.begin(), columns.end(), c) != columns.end(); };
  CHECK(has("target"));
  CHECK(has("oi/pupil/center[0].center.x"));
  CHECK(has("oi/pupil/center[1].status"));
  CHECK(has("oi/glints[0].glints.count"));
  // The model in effect knows its file.
  const auto fitted = t.models().get("oi/model/gaze_pupil");
  REQUIRE(fitted);
  CHECK(fitted->file == file.string());
  SampleRef keep;
  const auto before = look(t, 6.0, -4.0, keep);
  REQUIRE(before.good());
  const double h_before = before->h, v_before = before->v;

  // Loading it puts the same model back: the same gaze.
  t.commands().invoke("models.reset", {{"id", "oi/model/gaze_pupil"}});
  CHECK_FALSE(look(t, 6.0, -4.0, keep).good());
  const Json loaded = t.commands().invoke("calibration.load", {{"file", file.string()}});
  CHECK(loaded["component"] == "gaze.pupil");
  CHECK_FALSE(loaded.contains("warning"));
  const auto back = t.models().get("oi/model/gaze_pupil");
  REQUIRE(back);
  CHECK(back->source == "loaded");
  CHECK(back->file == file.string());
  CHECK(back->values == fitted->values);
  const auto after = look(t, 6.0, -4.0, keep);
  REQUIRE(after.good());
  CHECK_THAT(after->h, WithinAbs(h_before, 0.3));
  CHECK_THAT(after->v, WithinAbs(v_before, 0.3));

  // Fitted again from its frames with the λ it chose, fixed: the same model (linear, the default).
  const Json& full = fitted->values["groups"]["left"]["variants"][0];
  CHECK(full["terms"] == Json{{"quadratic", false}, {"cubic", false}, {"interactions", false}});
  const Json same = t.commands().invoke(
      "calibration.refit",
      {{"file", file.string()}, {"settings", {{"calibration.gaze.pupil.lambda", full["lambda"].get<double>()}}}});
  INFO(same.dump().substr(0, 400));
  REQUIRE(same["ok"] == true);
  CHECK(same["samples"] == result["samples"]);
  CHECK(same["from"] == file.string());
  const fs::path refit_file = same["file"].get<std::string>();
  REQUIRE(fs::exists(refit_file));
  CHECK(refit_file != file);
  CHECK(read_calibration_file(refit_file)["from"] == file.string());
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
  // With more terms, another model; the models in effect don't change.
  const Json changed = t.commands().invoke(
      "calibration.refit", {{"file", file.string()},
                            {"settings", {{"calibration.gaze.pupil.quadratic", true}, {"calibration.gaze.pupil.interactions", true}}}});
  REQUIRE(changed["ok"] == true);
  CHECK(changed["models"][0]["values"]["groups"]["left"]["variants"][0]["terms"] ==
        Json{{"quadratic", true}, {"cubic", false}, {"interactions", true}});
  CHECK(t.models().get("oi/model/gaze_pupil")->file == file.string());

  // A drift check of the loaded calibration: only the offset changes, and its file names the first.
  const Json drift = run_procedure(t, "gaze.pupil", "one_point");
  INFO(drift.dump());
  REQUIRE(drift["ok"] == true);
  const fs::path drift_file = drift["file"].get<std::string>();
  const Json drift_saved = read_calibration_file(drift_file);
  CHECK(drift_saved["from"] == file.string());
  CHECK(drift_saved["procedure"] == "one_point");
  CHECK(drift_saved["frames"]["rows"].size() > 3);
  const auto updated = t.models().get("oi/model/gaze_pupil");
  REQUIRE(updated);
  CHECK(updated->file == drift_file.string());
  CHECK(without_offsets(updated->values) == without_offsets(back->values));
  CHECK(updated->values["drift"].size() == 2);  // one check per eye
  CHECK(updated->values["groups"]["left"]["offset"] != back->values["groups"]["left"]["offset"]);

  t.commands().invoke("tracking.stop");
  std::error_code ec;
  fs::remove_all(data, ec);
}

TEST_CASE("calibration files: which eyes saw each target, saved and fitted again so (PLUGINS-SPEC 20.4)") {
  const fs::path data = temp_folder("caleyes");
  Tracker t;
  set(t, "recording.folder", data.string());
  t.commands().invoke("calibration.set", {{"steps", Json::array({"gaze.pupil"})}});
  set(t, "calibration.gaze.pupil.settle", 0.3);
  set(t, "calibration.gaze.pupil.collect", 0.25);
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 100; }, 5.0));
  REQUIRE(run_procedure(t, "gaze.pupil", "grid")["ok"] == true);
  const auto before = t.models().get("oi/model/gaze_pupil");
  REQUIRE(before);

  // The left eye only: its map fitted again, the right's as it was.
  set(t, "calibration.eyes", "left");
  const Json result = run_procedure(t, "gaze.pupil", "grid");
  INFO(result.dump());
  REQUIRE(result["ok"] == true);
  CHECK(result["eyes"] == "left");
  const auto after = t.models().get("oi/model/gaze_pupil");
  CHECK(after->values["groups"]["right"] == before->values["groups"]["right"]);
  const Json saved = read_calibration_file(result["file"].get<std::string>());
  CHECK(saved["eyes"] == "left");
  CHECK(saved["target_eyes"] == Json(std::vector<std::string>(10, "left")));  // the 9, and the center again last

  // Fitted again: each target's eyes as the file says, the right's map as it was then.
  const Json again = t.commands().invoke("calibration.refit", {{"file", result["file"]}});
  REQUIRE(again["ok"] == true);
  CHECK(again["eyes"] == "left");
  const Json& refit = again["models"][0]["values"]["groups"];
  CHECK(refit["right"] == before->values["groups"]["right"]);
  const Json& a = after->values["groups"]["left"]["variants"][0];
  const Json& b = refit["left"]["variants"][0];
  REQUIRE(a["coef_h"].size() == b["coef_h"].size());
  for (std::size_t i = 0; i < a["coef_h"].size(); ++i)
    CHECK_THAT(b["coef_h"][i].get<double>(), WithinAbs(a["coef_h"][i].get<double>(), 1e-9));
  CHECK(read_calibration_file(again["file"].get<std::string>())["target_eyes"] == saved["target_eyes"]);

  // A file from before the eyes were said: both saw every target.
  Json old = saved;
  old.erase("eyes");
  old.erase("target_eyes");
  const Refit both = refit_calibration(old, Json::object());
  CHECK(both.run.eyes == "binocular");
  CHECK(std::all_of(both.samples.begin(), both.samples.end(),
                    [](const TaggedSample& s) { return s.seen_by == TargetEyes::Both; }));
  REQUIRE(both.result.ok);
  CHECK(both.result.models[0].values["groups"]["right"] !=
        before->values["groups"]["right"]);  // fitted on these frames

  t.commands().invoke("tracking.stop");
  std::error_code ec;
  fs::remove_all(data, ec);
}

TEST_CASE("calibration files: a failed run is saved too") {
  const fs::path data = temp_folder("calfail");
  Tracker t;
  set(t, "recording.folder", data.string());
  t.commands().invoke("calibration.set", {{"steps", Json::array({"gaze.pupil"})}});
  set(t, "calibration.gaze.pupil.settle", 0.2);
  set(t, "calibration.gaze.pupil.collect", 0.3);
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 50; }, 5.0));

  // One target with no pupil found (nothing is darker than 0): it fails, and is saved with its frames.
  set(t, "pipeline.pupil.threshold", 0.0);
  const Json result = run_procedure(t, "gaze.pupil", "one_point");
  INFO(result.dump());
  REQUIRE(result["ok"] == false);
  REQUIRE(result["file"].is_string());
  const fs::path file = result["file"].get<std::string>();
  const Json saved = read_calibration_file(file);
  CHECK(saved["ok"] == false);
  CHECK(saved["models"].empty());
  CHECK(saved["frames"]["rows"].size() > 3);
  // Nothing to load from it.
  CHECK_THROWS_AS(t.commands().invoke("calibration.load", {{"file", file.string()}}), CommandError);
  // It's listed, newest first.
  const Json files = t.commands().invoke("calibration.files", {{"limit", 5}})["files"];
  REQUIRE_FALSE(files.empty());
  CHECK(files[0]["file"] == file.string());

  t.commands().invoke("tracking.stop");
  std::error_code ec;
  fs::remove_all(data, ec);
}

TEST_CASE("calibration files: one kind, a run's; the steps it was made with, and a profile's own") {
  const fs::path data = temp_folder("calsave");
  Tracker t;
  set(t, "recording.folder", data.string());
  set(t, "profiles.folder", (data / "profiles").string());
  t.commands().invoke("calibration.set", {{"steps", Json::array({"gaze.pupil", "gaze.eye_model"})}});
  // Nothing saves the models in effect alone: no command for it (PLUGINS-SPEC 8.7).
  CHECK_THROWS(t.commands().invoke("calibration.save", Json::object()));
  Model gaze;
  gaze.id = "oi/model/gaze_pupil";
  gaze.source = "fitted";
  gaze.by = "gaze.pupil: grid";
  gaze.values = {{"k", 1}};
  Model torsion;
  torsion.id = "oi/model/torsion_reference";
  torsion.source = "fitted";
  torsion.by = "gaze.eye_model: Calibrate, 1 target";
  torsion.values = {{"left", {{"rings", 1}, {"angles", 2}, {"pattern", {0.5, -0.5}}}}};
  const fs::path file = write_run(t, data / "calibrations", "gaze.eye_model", "one_point", {gaze, torsion});
  const Json content = read_calibration_file(file);
  CHECK(content["models"].size() == 2);
  CHECK(content["pipeline"]["eye"].size() == 3);
  CHECK(content["calibration"].size() == 2);
  CHECK(content.contains("frames"));
  CHECK(t.commands().invoke("calibration.check", {{"file", file.string()}})["differences"].empty());
  // Listed, newest first: only the files this build reads.
  {
    std::ofstream other(data / "calibrations" / "notes.json");
    other << Json{{"format", "openiris2-calibration"}, {"version", 2}, {"kind", "saved"}}.dump(2);
  }
  const Json files = t.commands().invoke("calibration.files", {{"limit", 10}})["files"];
  REQUIRE(files.size() == 1);
  CHECK(files[0]["file"] == file.string());

  // Loaded: its models back.
  const Json loaded = t.commands().invoke("calibration.load", {{"file", file.string()}});
  CHECK(loaded["component"] == "gaze.eye_model");
  CHECK_FALSE(loaded.contains("warning"));
  REQUIRE(t.models().get("oi/model/gaze_pupil"));
  CHECK(t.models().get("oi/model/gaze_pupil")->source == "loaded");
  CHECK(t.models().get("oi/model/gaze_pupil")->file == file.string());  // the run, with its frames
  REQUIRE(t.models().get("oi/model/torsion_reference"));
  CHECK(t.models().get("oi/model/torsion_reference")->values == torsion.values);

  // A step that feeds nothing it read (the lids: no gaze calibration reads them) makes no
  // difference (PLUGINS-SPEC 8.7, the PI 2026-11-19).
  {
    Json eye = t.pipeline_config()["eye"];
    eye.push_back("eyelids.edges");
    t.commands().invoke("pipeline.set", {{"eye", eye}});
    CHECK(t.commands().invoke("calibration.check", {{"file", file.string()}})["differences"].empty());
  }
  // Made with other steps: the check says how, and loading needs a choice.
  t.commands().invoke("pipeline.set", {{"eye", Json::array({"pupil.centroid.approx", "pupil.centroid"})}});
  const Json check = t.commands().invoke("calibration.check", {{"file", file.string()}});
  REQUIRE(check["differences"].size() == 1);
  CHECK(check["differences"][0].get<std::string>().find("eye steps") != std::string::npos);
  CHECK_THROWS_AS(t.commands().invoke("calibration.load", {{"file", file.string()}}), CommandError);
  // Keep: the steps in use stay, with a warning.
  t.models().clear_all();
  const Json kept = t.commands().invoke("calibration.load", {{"file", file.string()}, {"pipeline", "keep"}});
  CHECK(kept.contains("warning"));
  CHECK(t.models().get("oi/model/gaze_pupil"));
  CHECK(t.commands().invoke("calibration.check", {{"file", file.string()}})["differences"].size() == 1);
  // Use: its pipeline and its calibration first. The calibration in use lacking its models'
  // plugins is a difference too.
  t.commands().invoke("calibration.set", {{"steps", Json::array()}});
  CHECK(t.commands().invoke("calibration.check", {{"file", file.string()}})["differences"].size() == 2);
  const Json used = t.commands().invoke("calibration.load", {{"file", file.string()}, {"pipeline", "use"}});
  CHECK_FALSE(used.contains("warning"));
  CHECK(t.commands().invoke("calibration.check", {{"file", file.string()}})["differences"].empty());
  CHECK_THROWS_AS(t.commands().invoke("calibration.load", {{"file", file.string()}, {"pipeline", "other"}}), CommandError);

  // A file of another version, or models alone (no frames), is refused.
  {
    std::ofstream old(data / "old.json");
    old << Json{{"format", "openiris2-calibration"}, {"version", 2}, {"kind", "saved"}, {"pipeline", content["pipeline"]},
                {"calibration", content["calibration"]}, {"models", Json::array({gaze.to_json()})}}.dump();
  }
  CHECK_THROWS_AS(t.commands().invoke("calibration.load", {{"file", (data / "old.json").string()}}), CommandError);
  {
    Json alone = content;
    alone.erase("frames");
    std::ofstream out(data / "alone.json");
    out << alone.dump();
  }
  CHECK_THROWS_AS(t.commands().invoke("calibration.load", {{"file", (data / "alone.json").string()}}), CommandError);

  // A profile naming a calibration file loads it, after the models are cleared: a relative path is
  // beside the profile's file.
  fs::create_directories(data / "profiles");
  fs::copy_file(file, data / "profiles" / "cal.json");
  Json profile = {{"openiris2_profile", 1},
                  {"name", "With its calibration"},
                  {"source", {{"type", "synthetic"}}},
                  {"pipeline", content["pipeline"]},
                  {"calibration", Json::array({"gaze.pupil", "gaze.eye_model"})},
                  {"calibration_files", Json::array({"cal.json"})}};
  {
    std::ofstream out(data / "profiles" / "With its calibration.json");
    out << profile.dump();
  }
  t.models().clear_all();
  t.models().set(gaze);  // cleared by the profile
  const Json r = t.commands().invoke("profile.load", {{"name", "With its calibration"}});
  CHECK(r["problems"].empty());
  REQUIRE(t.models().get("oi/model/torsion_reference"));
  CHECK(t.models().get("oi/model/torsion_reference")->file == (data / "profiles" / "cal.json").string());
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

TEST_CASE("calibration files: a recording keeps the runs behind its models, frames and all; no run starts while it records") {
  const fs::path data = temp_folder("calrec");
  Tracker t;
  set(t, "recording.folder", data.string());
  t.commands().invoke("calibration.set", {{"steps", Json::array({"gaze.pupil"})}});
  set(t, "calibration.gaze.pupil.settle", 0.1);
  set(t, "calibration.gaze.pupil.collect", 0.15);
  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.stats().live_processed > 20; }, 5.0));
  // Calibrated, then a drift check of it, then recorded: the runs behind the model are copied in as
  // the recording starts.
  const Json before = run_procedure(t, "gaze.pupil", "grid");
  REQUIRE(before["ok"] == true);
  const fs::path run = before["file"].get<std::string>();
  const Json during = run_procedure(t, "gaze.pupil", "one_point");
  REQUIRE(during["ok"] == true);
  const fs::path drift = during["file"].get<std::string>();
  // Not while a procedure runs: it would end inside the recording.
  t.commands().invoke("calibration.start", {{"component", "gaze.pupil"}, {"procedure", "grid"}});
  CHECK_THROWS_AS(t.commands().invoke("recording.start", {{"name", "busy"}}), CommandError);
  t.commands().invoke("calibration.stop");
  const fs::path session = t.commands().invoke("recording.start", {{"name", "cal"}}).at("folder").get<std::string>();
  CHECK(fs::exists(session / "calibrations" / drift.filename()));
  CHECK(fs::exists(session / "calibrations" / run.filename()));  // the grid it moved (its `from`)
  CHECK(read_calibration_file(drift)["from"] == run.string());
  // Nothing that makes a model or the cameras runs while it records (PLUGINS-SPEC 8.7, decision 2).
  CHECK_THROWS_AS(t.commands().invoke("calibration.start", {{"component", "gaze.pupil"}, {"procedure", "one_point"}}), CommandError);
  CHECK_THROWS_AS(t.commands().invoke("calibration.load", {{"file", drift.string()}}), CommandError);
  CHECK_THROWS_AS(t.commands().invoke("models.reset", Json::object()), CommandError);
  CHECK(t.models().get("oi/model/gaze_pupil"));
  t.commands().invoke("recording.stop");
  t.commands().invoke("tracking.stop");
  CHECK(fs::exists(session / "calibrations" / drift.filename()));

  // A recording's copy loads as any run's file: its models and their frames.
  t.models().clear_all();
  const fs::path copy = session / "calibrations" / run.filename();
  const Json loaded = t.commands().invoke("calibration.load", {{"file", copy.string()}});
  REQUIRE(t.models().get("oi/model/gaze_pupil"));
  CHECK(t.models().get("oi/model/gaze_pupil")->file == copy.string());
  CHECK_FALSE(read_calibration_file(copy)["frames"]["rows"].empty());
  // A recording itself isn't a calibration file.
  CHECK_THROWS_AS(t.commands().invoke("calibration.load", {{"file", session.string()}}), CommandError);

  std::error_code ec;
  fs::remove_all(data, ec);
}
