#include "openiris/component_catalog.hpp"

#include <algorithm>
#include <set>
#include <string_view>

#include "openiris/analysis.hpp"
#include "openiris/calibration.hpp"
#include "openiris/families.hpp"
#include "openiris/output_store.hpp"
#include "openiris/pipeline.hpp"
#include "openiris/plugin_loader.hpp"
#include "openiris/settings.hpp"

namespace oi {

namespace {

using Json = nlohmann::json;

Json value_json(const Value& v) {
  return std::visit([](const auto& x) { return Json(x); }, v);
}

/// The settings a component declares, read from a scratch Settings object. Per-eye settings appear
/// once, under their base path.
Json settings_json(const Settings& s) {
  Json out = Json::array();
  std::set<std::string> seen;
  for (const auto& d : s.descriptors()) {
    const std::string path = d.base.empty() ? d.path : d.base;
    if (!seen.insert(path).second) continue;
    Json j = {{"path", path},
              {"type", to_string(d.type)},
              {"mark", to_string(s.mark_of(path))},
              {"default", value_json(d.default_value)},
              {"units", d.units},
              {"help", d.help},
              {"per_eye", !d.base.empty()},
              {"live", to_string(d.live)}};
    if (!d.family.empty()) j["family"] = d.family;        // a family's shared setting (PLUGINS-SPEC 25.4); else its own
    if (!d.standard.empty()) j["standard"] = d.standard;  // the standard of its kind it is declared from (D538)
    if (d.min < d.max) j["range"] = {d.min, d.max};
    if (!d.choices.empty()) j["choices"] = d.choices;
    if (!d.preview.empty()) j["preview"] = to_json(d.preview);  // UI-SPEC 8.2
    out.push_back(std::move(j));
  }
  return out;
}

Json item_json(const DeclaredItem& i, bool with_required) {
  Json j = {{"id", i.id}, {"note", i.note}};
  if (with_required) j["required"] = i.required;
  return j;
}

/// A component as it declares itself: descriptions, what it reads and produces (measures, models,
/// images, regions) and its events, its procedures and its settings.
Json declaration_json(const std::string& id, const std::string& kind, const std::string& description,
                      const ComponentDeclaration& d, const Settings& settings) {
  Json in = Json::array();
  for (const auto& i : d.inputs) {
    Json item = {{"id", i.def->id}, {"required", i.required}, {"note", i.note}};
    if (i.past) item["past"] = true;  // read from earlier frames
    in.push_back(std::move(item));
  }
  Json out = Json::array();
  for (const auto& o : d.provides) out.push_back({{"id", o.def->id}, {"note", o.note}});
  for (const auto& e : d.events) out.push_back(item_json(e, false));
  Json j = {{"id", id},
            {"kind", kind},
            {"mark", to_string(d.mark)},
            {"description", description},
            {"name", d.name.empty() ? id : d.name},
            {"summary", d.summary},
            {"user", d.user.empty() ? description : d.user},
            {"developer", d.developer},
            {"inputs", in},
            {"outputs", out},
            {"settings", settings_json(settings)}};
  // It reads the rig (PLUGINS-SPEC 8.14): what for, and whether it waits for the cameras to be known.
  if (!d.rig_note.empty()) j["rig"] = {{"note", d.rig_note}, {"needs_known", d.needs_known_rig}};
  // What its settings in a folder of their own are (an interface gives them a block).
  if (!d.setting_folders.empty()) {
    Json folders = Json::object();
    for (const auto& [folder, note] : d.setting_folders) folders[folder] = note;
    j["setting_folders"] = std::move(folders);
  }
  // How far back it reads the samples (PLUGINS-SPEC 23.3).
  if (d.past_ms > 0 || !d.past_setting.empty()) {
    Json past = {{"note", d.past_note}};
    if (!d.past_setting.empty()) {
      past["setting"] = d.past_setting;
    } else {
      past["ms"] = d.past_ms;
    }
    j["past"] = past;
  }
  // How far ahead (23.3): a step that runs that far behind the live path, its outputs as late.
  if (d.reads_ahead) {
    Json ahead = {{"note", d.ahead_note}};
    if (!d.ahead_setting.empty()) {
      ahead["setting"] = d.ahead_setting;
    } else {
      ahead["ms"] = d.ahead_ms;
    }
    // A longer one used only when reprocessing (23.7, decision 3).
    if (!d.ahead_reprocessing_setting.empty()) ahead["reprocessing_setting"] = d.ahead_reprocessing_setting;
    if (d.ahead_reprocessing_ms > 0) ahead["reprocessing_ms"] = d.ahead_reprocessing_ms;
    j["ahead"] = ahead;
  }
  if (!d.overlay.empty()) {
    Json marks = Json::array();
    for (const auto& m : d.overlay) marks.push_back(to_json(m));
    j["overlay"] = marks;
  }
  if (!d.debug_images.empty()) {
    Json images = Json::array();
    for (const auto& i : d.debug_images) {
      images.push_back(
          {{"id", i.id}, {"title", i.title}, {"help", i.help}, {"black", i.black}, {"white", i.white}, {"stretch", i.stretch}});
    }
    j["debug_images"] = images;
  }
  if (!d.procedures.empty()) {
    Json procs = Json::array();
    for (const auto& p : d.procedures) {
      Json pin = Json::array();
      for (const auto& i : p.inputs) pin.push_back(item_json(i, true));
      Json pout = Json::array();
      for (const auto& o : p.outputs) pout.push_back(item_json(o, false));
      procs.push_back({{"id", p.id}, {"name", p.name}, {"user", p.user}, {"inputs", pin}, {"outputs", pout}});
    }
    j["procedures"] = procs;
  }
  return j;
}

}  // namespace

Json component_kinds() {
  return Json::array({
      {{"kind", "frame_set_stage"},
       {"name", "Whole-frame stages"},
       {"one", "Whole-frame stage"},
       {"short", "Whole frames, before the eyes"},
       {"user",
        "Work on whole camera frames, once per frame, before anything looks at a single eye: finding the face "
        "and where each eye is in a webcam's image, or giving what a setup doesn't measure (a head that doesn't "
        "move). They can say where each eye is, for the eye stages after them. A profile runs any number of them, "
        "in the order it lists them."},
       {"developer",
        "FrameSetStage, scope frame set (PLUGINS-SPEC 4.2): process(FrameSet&, settings, SampleBlock&) on the live "
        "thread, before the eye stages. It may set each view's region (set.eyes: the `views` it gives) and writes "
        "its outputs, per frame or per view, through its handles. One instance per run: it may keep state across "
        "frames; reset() when tracking starts and when the samples jump (a seek)."}},
      {{"kind", "eye_stage"},
       {"name", "Eye stages"},
       {"one", "Eye stage"},
       {"short", "One eye's image"},
       {"user",
        "Work on one eye's image: the pupil, the reflections of the lights (glints), the iris and the eyelids. "
        "A profile has any number of them, for each eye, both eyes at the same time; each runs after the steps "
        "whose outputs it reads, and several may produce the same thing (two pupil finders, to compare)."},
       {"developer",
        "Stage, scope one view (PLUGINS-SPEC 4.2, 6): process(ViewContext&) gets the view's image, the settings "
        "and the frame's sample, read and written through the handles declare() gave it. One instance per view, "
        "so it may keep state across frames; reset() when tracking starts and when the samples jump."}},
      {{"kind", "calibration"},
       {"name", "Calibration"},
       {"one", "Calibration"},
       {"short", "Measures to degrees"},
       {"user",
        "Turn what the stages measure into calibrated data (where each eye looks, in degrees; the head relative "
        "to looking straight ahead) with models fitted by a procedure you run from the Calibrate tab (look at "
        "targets, look straight ahead). Once fitted, applied to every sample as it's tracked."},
       {"developer",
        "Calibration (PLUGINS-SPEC 8): its procedures show targets while the core collects tagged samples; "
        "fit() makes models (oi/model/…), kept in the model store; apply() runs on every sample on the live "
        "thread, after the eye stages, reading the models in effect and writing calibrated outputs."}},
      {{"kind", "analysis"},
       {"name", "Analysis"},
       {"one", "Analysis"},
       {"short", "Samples over time"},
       {"user",
        "Look at the samples over time, both eyes together, and report events: a saccade started, a blink "
        "ended. Live, so a stimulus program can react, and in the log, and the recording's copy of it. They never delay "
        "tracking: they run on a thread of their own."},
       {"developer",
        "Analysis (PLUGINS-SPEC 7): process(const SampleBlock&) for every sample, on the analysis thread; "
        "events with their type, fields and when they happened (PLUGINS-SPEC 3.9); close_spans() ends what's "
        "going on, so every start gets an end. Causal ones run live; the others only offline."}},
  });
}

namespace {

/// The components of one kind, each declared on settings of its own, as the tracker gives it to a step of the component's
/// own ID (PLUGINS-SPEC 18.7), in the order they were registered (the core's: in the order frames go through them).
template <class Registry>
void describe_kind(const Registry& registry, const std::string& id, Json& all) {
  for (const auto& info : registry.all()) {
    if (!id.empty() && info.id != id) continue;
    auto component = registry.create(info.id);
    if (!component) continue;
    const bool analysis = std::string_view(info.kKind) == "analysis";
    Settings scratch;
    Declarations d(scratch, settings_address(info.kArea, info.id), info.id, 0, analysis);
    component->declare(d);
    Json j = declaration_json(info.id, info.kKind, info.description, d.declaration(), scratch);
    j["family"] = info.family;
    j["method"] = info.method;
    // The families of what it gives (PLUGINS-SPEC 25.7): for people; a component gives outputs of any family.
    Json gives = Json::array();
    for (const auto& o : d.declaration().provides) {
      const std::string family = output_family(o.def->id);
      if (FamilyRegistry::instance().declared_by(family).empty()) continue;  // an ID from before the families (the outputs' renames, D545)
      if (std::find(gives.begin(), gives.end(), family) == gives.end()) gives.push_back(family);
    }
    j["gives_families"] = std::move(gives);
    if constexpr (requires { component->causal(); }) j["causal"] = component->causal();
    // Which plugin gives it: "core", or a plugin's name (PLUGINS-SPEC 17, 18.1).
    j["plugin"] = registry.plugin_of(info.id);
    all.push_back(std::move(j));
  }
}

}  // namespace

Json describe_components(const std::string& id) {
  load_plugins();
  Json all = Json::array();
  describe_kind(FrameSetStageRegistry::instance(), id, all);
  describe_kind(StageRegistry::instance(), id, all);
  describe_kind(CalibrationRegistry::instance(), id, all);
  describe_kind(AnalysisRegistry::instance(), id, all);
  return all;
}

Json describe_families() {
  load_plugins();
  Json all = Json::array();
  for (const auto& family : FamilyRegistry::instance().all()) {
    Json j = family_json(family);
    j["plugin"] = FamilyRegistry::instance().declared_by(family.name);
    all.push_back(std::move(j));
  }
  return all;
}

}  // namespace oi
