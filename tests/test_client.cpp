// The client an interface talks to (ENGINE-SPEC 6), here with the engine in the same process.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <functional>
#include <stdexcept>
#include <string>
#include <thread>
#include <variant>
#include <vector>

#include "openiris/clock.hpp"
#include "openiris/engine.hpp"
#include "openiris/glint_search.hpp"
#include "openiris/local_client.hpp"
#include "openiris/monitor.hpp"

using namespace oi;

namespace {

bool wait_for(const std::function<bool()>& done, double seconds) {
  const double end = now() + seconds;
  while (now() < end) {
    if (done()) return true;
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
  return done();
}

}  // namespace

TEST_CASE("client: commands go through the engine's registry, and say why they're refused") {
  Engine e;
  LocalClient c(e);
  CHECK(c.local());
  CHECK(c.call("source.set", {{"type", "oi.cameras.synthetic"}}).at("source") == "oi.cameras.synthetic");
  CHECK_THROWS_AS(c.call("no.such.command"), CommandError);
  CHECK_THROWS_AS(c.call("recording.start"), CommandError);  // not while idle
  CHECK(c.available("tracking.start"));
  CHECK_FALSE(c.available("recording.stop"));
  CHECK_FALSE(c.available("no.such.command"));
}

TEST_CASE("client: run() doesn't wait; its replies come from poll(), in order, on the caller's thread") {
  Engine e;
  e.tracker().settings().set("source.cameras.synthetic.frame_rate", 500.0);
  LocalClient c(e);
  std::vector<std::string> replies;
  const auto caller = std::this_thread::get_id();
  bool same_thread = true;
  auto note = [&](const std::string& name) {
    return [&, name](const Client::Reply& r) {
      same_thread = same_thread && std::this_thread::get_id() == caller;
      replies.push_back(name + (r.ok ? ": ok" : ": " + r.error));
    };
  };
  c.run("tracking.start", {}, note("start"));
  c.run("recording.stop", {}, note("stop recording"));  // refused: not recording
  c.run("event.add", {{"message", "hello"}}, note("event"));
  c.run("event.add", {{"message", "no reply wanted"}});
  REQUIRE(wait_for([&] { return c.status().state == State::Tracking; }, 5.0));
  CHECK(replies.empty());  // nothing until poll()
  REQUIRE(wait_for([&] {
    c.poll();
    return replies.size() == 3;
  }, 5.0));
  CHECK(same_thread);
  CHECK(replies[0] == "start: ok");
  CHECK(replies[1].rfind("stop recording: ", 0) == 0);
  CHECK(replies[1] != "stop recording: ok");
  CHECK(replies[2] == "event: ok");
  c.call("tracking.stop");
  CHECK(c.status().state == State::Idle);
}

TEST_CASE("client: queries are the commands' replies, fresh after a command and after poll()") {
  Engine e;
  LocalClient c(e);
  const auto list = c.query("pipeline.list");
  CHECK(list->at("in_use") == e.tracker().pipeline_config());
  CHECK(c.query("pipeline.list") == list);  // the same reply until something changes
  CHECK(c.query("analysis.list")->at("running") == e.tracker().analysis_config());
  CHECK(c.query("calibration.list")->at("in_use") == e.tracker().calibration_config());
  CHECK(c.query("source.describe")->at("id") == e.tracker().source_contract().at("id"));
  CHECK(c.query("status")->at("state") == "idle");
  CHECK(c.query("status")->contains("clients"));  // the engine's status
  CHECK_THROWS_AS(c.query("tracking.start"), std::invalid_argument);

  // A command through the client: the next query sees what it changed.
  c.call("pipeline.remove", {{"step", "oi.glints.blob"}});
  const auto after = c.query("pipeline.list");
  CHECK(after != list);
  CHECK(after->at("in_use") == e.tracker().pipeline_config());
  CHECK(after->at("in_use") != list->at("in_use"));

  // A change made elsewhere (a remote client, the tracker directly) shows after poll().
  e.tracker().add_step("oi.glints.blob");
  CHECK(c.query("pipeline.list") == after);
  c.poll();
  CHECK(c.query("pipeline.list")->at("in_use") == e.tracker().pipeline_config());
  CHECK(c.query("pipeline.list")->at("in_use")["eye"].size() == list->at("in_use")["eye"].size());
}

TEST_CASE("client: the status is the tracker's statistics") {
  Engine e;
  LocalClient c(e);
  CHECK(c.status().state == State::Idle);
  c.call("tracking.start");
  CHECK(c.status().state == State::Tracking);
  CHECK(c.status().source == "oi.cameras.synthetic");
  c.call("tracking.stop");
}

TEST_CASE("client: going away with commands waiting doesn't hang or run them") {
  Engine e;
  {
    LocalClient c(e);
    c.run("tracking.start");
    for (int i = 0; i < 100; ++i) c.run("event.add", {{"message", "queued " + std::to_string(i)}});
  }  // waits for the command running, drops the rest
  const State st = e.tracker().state();
  CHECK((st == State::Idle || st == State::Tracking));
  e.tracker().stop();
  CHECK(e.tracker().state() == State::Idle);
}

TEST_CASE("client: asking a query doesn't log it; changing something does") {
  Engine e;
  LocalClient c(e);
  auto commands_logged = [&] {
    int n = 0;
    for (const auto& ev : e.tracker().recent_events()) n += ev.source == "command" ? 1 : 0;
    return n;
  };
  const int before = commands_logged();
  for (int frame = 0; frame < 20; ++frame) {
    c.poll();
    for (const char* q : {"status", "pipeline.list", "analysis.list", "calibration.list", "calibration.status",
                          "models.list", "profile.list", "recording.outputs", "source.describe", "components.describe"}) {
      CHECK(c.query(q));
    }
  }
  CHECK(commands_logged() == before);
  // recording.outputs with parameters changes the record list: logged.
  c.call("recording.outputs", {{"outputs", {"oi/pupil/*"}}});
  CHECK(commands_logged() == before + 1);
  CHECK(c.query("recording.outputs")->at("outputs") == Json::array({"oi/pupil/*"}));
}

TEST_CASE("settings commands: describe, edits, reset to the profile's value, and the interface's own") {
  Engine e;
  Tracker& t = e.tracker();
  t.load_profile("Basic synthetic eyes, 1000 Hz");  // sets source.cameras.synthetic.frame_rate to 1000

  const Json d = t.commands().invoke("settings.describe");
  CHECK(d.at("version").get<std::uint64_t>() == t.settings().snapshot()->version());
  CHECK(d.at("schema").get<std::uint64_t>() == t.settings().snapshot()->schema());
  const Json* left = nullptr;
  const Json* rate = nullptr;
  for (const auto& s : d.at("settings")) {
    if (s["path"] == "pipeline.pupil.threshold.left") left = &s;
    if (s["path"] == "source.cameras.synthetic.frame_rate") rate = &s;
  }
  REQUIRE(left);
  CHECK((*left)["base"] == "pipeline.pupil.threshold");
  CHECK((*left)["eye"] == "left");
  CHECK((*left)["type"] == "double");
  CHECK((*left).contains("preview"));  // a subject parameter: it draws on the eye
  CHECK((*left)["profile"].is_null());  // the profile doesn't set it
  REQUIRE(rate);
  CHECK((*rate)["profile"] == 1000.0);

  // Reset: to the profile's value, or the default; a base path resets both eyes.
  t.commands().invoke("settings.set", {{"path", "source.cameras.synthetic.frame_rate"}, {"value", 200.0}});
  t.commands().invoke("settings.set", {{"path", "pipeline.pupil.threshold"}, {"value", 77.0}});
  CHECK(t.commands().invoke("settings.reset", {{"path", "source.cameras.synthetic.frame_rate"}})["values"]["source.cameras.synthetic.frame_rate"] == 1000.0);
  t.commands().invoke("settings.reset", {{"path", "pipeline.pupil.threshold"}});
  const Json values = t.settings().to_json();
  CHECK(values["source.cameras.synthetic.frame_rate"] == 1000.0);
  const Json def = (*left)["default"];
  CHECK(values["pipeline.pupil.threshold.left"] == def);
  CHECK(values["pipeline.pupil.threshold.right"] == def);
  CHECK_THROWS_AS(t.commands().invoke("settings.reset", {{"path", "no.such.setting"}}), CommandError);

  // Several values as one change (a group's parts, UI-SPEC 13.3), and a group's reset: one version each.
  const auto before = t.settings().snapshot()->version();
  t.commands().invoke("settings.set", {{"values", {{"pipeline.glints.blob.min_diameter", 0.4}, {"pipeline.glints.blob.max_diameter", 2.7}}}});  // mm at the eye
  CHECK(t.settings().snapshot()->version() == before + 1);
  CHECK(t.settings().to_json()["pipeline.glints.blob.max_diameter.left"] == 2.7);
  CHECK_THROWS_AS(t.commands().invoke("settings.set", {{"values", {{"pipeline.glints.blob.min_diameter", 4.0}}}}), CommandError);
  const Json reset = t.commands().invoke("settings.reset", {{"path", "pipeline.glints.blob.size"}})["values"];
  CHECK(reset.size() == 4);  // both parts, both eyes
  CHECK(t.settings().snapshot()->version() == before + 2);
  CHECK(t.settings().to_json()["pipeline.glints.blob.min_diameter.left"] == 1.5 * kSizeDefaultsMmPerPx);  // the 1.5 px it was, at the defaults' scale

  // Interactive edits.
  t.commands().invoke("settings.begin_edit", {{"path", "pipeline.pupil.threshold.left"}});
  CHECK(t.settings().editing() == std::vector<std::string>{"pipeline.pupil.threshold.left"});
  t.commands().invoke("settings.end_edit", {{"path", "pipeline.pupil.threshold.left"}});
  CHECK(t.settings().editing().empty());

  // An interface declares its own settings, under ui. only.
  t.commands().invoke("settings.declare", {{"path", "ui.test_order"}, {"type", "choice"}, {"choices", {"a", "b"}}, {"default", "b"}});
  CHECK(t.settings().to_json()["ui.test_order"] == "b");
  CHECK_THROWS_AS(t.commands().invoke("settings.declare", {{"path", "pipeline.mine"}, {"type", "bool"}}), CommandError);
  CHECK_THROWS_AS(t.commands().invoke("settings.declare", {{"path", "ui.bad"}}), CommandError);
}

TEST_CASE("settings commands: a change counts as its caller's") {
  Engine e;
  Tracker& t = e.tracker();
  auto logged = [&](const std::string& what) {
    for (const auto& ev : t.recent_events()) {
      if (ev.source == "settings" && ev.message.find(what) != std::string::npos) return true;
    }
    return false;
  };
  // A person's change is logged, a script's and the interface's alike, recording or not (spec 13.4).
  t.commands().invoke("settings.set", {{"path", "pipeline.pupil.threshold.left"}, {"value", 61.0}});
  CHECK(logged("pipeline.pupil.threshold.left = 61 (remote)"));
  t.commands().invoke("settings.set", {{"path", "pipeline.pupil.threshold.left"}, {"value", 62.0}}, Caller{ChangeOrigin::Ui, 0});
  CHECK(logged("pipeline.pupil.threshold.left = 62 (ui)"));
  // Outside a command, the caller is nobody in particular.
  CHECK(CommandRegistry::caller().client == 0);
}

TEST_CASE("client: settings, as the interface changes and sees them") {
  Engine e;
  LocalClient c(e);
  const auto view = c.settings();
  const std::string path = "pipeline.pupil.threshold.left";
  const int i = view->index_of(path);
  REQUIRE(i >= 0);
  CHECK(view->descriptors()[static_cast<std::size_t>(i)].path == path);
  CHECK(view->index_of("no.such.setting") == -1);
  CHECK(view->value("no.such.setting") == nullptr);
  CHECK(view->snapshot() == e.tracker().settings().snapshot());  // shared, not copied
  CHECK(c.settings() == view);  // nothing changed: the same view

  std::vector<Client::Reply> replies;
  c.set(path, 70.0, [&](const Client::Reply& r) { replies.push_back(r); });
  const auto after = c.settings();
  CHECK(std::get<double>(*after->value(path)) == 70.0);  // applied at once
  CHECK(after->index() == view->index());                // same declarations, same index
  CHECK(after->reset_value(path) == view->snapshot()->desc(i).default_value);
  c.set(path, 1e9, [&](const Client::Reply& r) { replies.push_back(r); });  // out of range
  CHECK(replies.empty());  // replies come from poll()
  c.poll();
  REQUIRE(replies.size() == 2);
  CHECK(replies[0].ok);
  CHECK_FALSE(replies[1].ok);
  CHECK_FALSE(replies[1].error.empty());

  c.begin_edit(path);
  CHECK(c.settings()->editing(path));
  c.end_edit(path);
  CHECK_FALSE(c.settings()->editing(path));

  c.reset(path);
  CHECK(*c.settings()->value(path) == view->snapshot()->desc(i).default_value);

  ParamDesc mine;
  mine.path = "ui.test_flag";
  mine.type = ParamType::Bool;
  mine.default_value = true;
  c.declare(mine);
  CHECK(c.settings()->index_of("ui.test_flag") >= 0);
  CHECK(c.settings()->index() != view->index());  // new declarations, new index
  mine.path = "recording.mine";
  CHECK_THROWS_AS(c.declare(mine), CommandError);
}

TEST_CASE("client: the profile's values are what reset goes back to") {
  Engine e;
  LocalClient c(e);
  c.call("profile.load", {{"name", "Basic synthetic eyes, 1000 Hz"}});
  const auto v = c.settings();
  CHECK(v->profile_value("source.cameras.synthetic.frame_rate") == 1000.0);
  CHECK(v->profile_value("pipeline.pupil.threshold.left").is_null());
  CHECK(std::get<double>(v->reset_value("source.cameras.synthetic.frame_rate")) == 1000.0);
}

TEST_CASE("change notices: each change names what it changed") {
  Engine e;
  Tracker& t = e.tracker();
  std::vector<std::string> heard;
  const int id = t.on_change([&](const std::vector<std::string>& topics) { heard.insert(heard.end(), topics.begin(), topics.end()); });
  auto heard_only = [&](std::initializer_list<const char*> expected) {
    for (const char* topic : expected) {
      if (std::find(heard.begin(), heard.end(), topic) == heard.end()) return false;
    }
    heard.clear();
    return true;
  };
  t.commands().invoke("pipeline.remove", {{"step", "oi.glints.blob"}});
  CHECK(heard_only({"steps", "profile"}));
  t.commands().invoke("settings.set", {{"path", "pipeline.pupil.threshold.left"}, {"value", 50.0}});
  CHECK(heard_only({"profile"}));
  t.commands().invoke("settings.set", {{"path", "rig.camera0.sees"}, {"value", "right eye"}});
  CHECK(heard_only({"source", "profile"}));
  t.commands().invoke("monitor.panels", {{"panels", {"oi/pupil/center:center.x"}}});
  CHECK(heard_only({"profile"}));
  t.commands().invoke("recording.outputs", {{"outputs", {"oi/pupil/*"}}});
  CHECK(heard_only({"recording"}));
  t.commands().invoke("models.reset");
  CHECK(heard_only({"calibration"}));
  t.commands().invoke("settings.declare", {{"path", "ui.x"}, {"type", "bool"}});
  CHECK(heard_only({"settings.schema"}));
  t.commands().invoke("profile.load", {{"name", "Basic synthetic eyes, 1000 Hz"}});
  CHECK(heard_only({"profile", "steps", "source", "recording", "calibration"}));
  t.remove_change_listener(id);
  t.commands().invoke("pipeline.remove", {{"step", "oi.glints.blob"}});
  CHECK(heard.empty());
}

TEST_CASE("state commands: the profile, the panels, the outputs, the columns, the cameras, the engine") {
  Engine e;
  e.start_channels([] {
    ChannelOptions o;
    o.json_rpc = false;
    o.shm = false;
    return o;
  }());
  LocalClient c(e);
  c.call("profile.load", {{"name", "Basic synthetic eyes, 1000 Hz"}});
  Json ps = *c.query("profile.status");
  CHECK(ps["current"] == "Basic synthetic eyes, 1000 Hz");
  CHECK(ps["built_in"] == true);
  CHECK(ps["unsaved"].empty());
  CHECK(ps["adjust"] == Json(e.tracker().adjust_parameters()));
  CHECK(ps["monitor_panels"] == Json(e.tracker().monitor_panels()));
  c.call("settings.set", {{"path", "pipeline.pupil.threshold.left"}, {"value", 55.0}});
  CHECK_FALSE(c.query("profile.status")->at("unsaved").empty());

  c.call("monitor.panels", {{"panels", {"oi/pupil/center:center.y", "oi/pupil/center:center.x"}}});
  CHECK(c.query("monitor.panels")->at("panels") == Json::array({"oi/pupil/center:center.y", "oi/pupil/center:center.x"}));
  CHECK_THROWS_AS(c.call("monitor.panels", {{"panels", "oi/pupil/center:center.y"}}), CommandError);

  bool pupil_center = false;
  for (const auto& d : c.query("outputs.describe")->at("definitions")) {
    if (d.value("id", "") == "oi/pupil/center") pupil_center = d.value("kind", "") == "measure";
  }
  CHECK(pupil_center);
  const Json produced = c.query("outputs.produced")->at("outputs");
  CHECK(std::find(produced.begin(), produced.end(), "oi/pupil/center") != produced.end());
  const Json columns = c.query("recording.columns")->at("columns");
  CHECK(columns.size() == e.tracker().record_columns().size());
  CHECK(std::find(columns.begin(), columns.end(), "left_pupil_center_x") != columns.end());

  const auto source = c.query("source.describe");
  REQUIRE(source->at("cameras").size() == 2);
  CHECK(source->at("cameras")[0]["width"].get<int>() > 0);
  CHECK(source->at("cameras")[0]["role"] == "eye");
  CHECK(source->at("capabilities")["seekable"] == false);
  REQUIRE(source->at("eyes").size() == 2);
  CHECK(source->at("eyes")[0]["eye"] == "left");
  CHECK(source->at("eyes")[0]["camera"].get<int>() >= 0);

  const auto engine = c.query("engine.describe");
  CHECK(engine->at("capabilities").contains("video_files"));
  CHECK(engine->at("capabilities").contains("sample_videos"));
  // Every source, the core's and the plugins' in one list, by its ID (PLUGINS-SPEC 25.6), and among them the camera types a
  // new profile starts from: not the ones that play a person's files, nor the one only its tool makes.
  auto ids = [](const Json& list) {
    std::vector<std::string> out;
    for (const auto& s : list) out.push_back(s.at("id").get<std::string>());
    return out;
  };
  const auto sources = ids(engine->at("capabilities").at("sources"));
  const auto types = ids(engine->at("capabilities").at("camera_types"));
  auto in = [](const std::vector<std::string>& list, const char* id) { return std::find(list.begin(), list.end(), id) != list.end(); };
  for (const char* id : {"oi.cameras.synthetic", "oi.cameras.rendered", "oi.cameras.samples", "oi.cameras.video", "oi.cameras.recording",
                         "oi.cameras.webcam", "oi.cameras.latency"}) {
    INFO(id);
    CHECK(in(sources, id));
  }
  CHECK(in(types, "oi.cameras.synthetic"));
  CHECK(in(types, "oi.cameras.webcam"));
  CHECK_FALSE(in(types, "oi.cameras.video"));
  CHECK_FALSE(in(types, "oi.cameras.recording"));
  CHECK_FALSE(in(types, "oi.cameras.latency"));
  CHECK_FALSE(engine->at("capabilities").contains("plugin_sources"));
  for (const auto& s : engine->at("capabilities").at("sources")) {
    if (s.at("id") == "oi.cameras.rendered") {
      CHECK(s.at("plugin") == "core");
      CHECK(s.at("title") == "Realistic synthetic eyes");
      CHECK(s.at("lists") == false);
    }
  }
  const Json views = engine->at("camera_views");
  CHECK(std::find(views.begin(), views.end(), "left eye") != views.end());
  REQUIRE(engine->at("endpoints").size() == 1);
  CHECK(engine->at("endpoints")[0]["address"] == "off");
  CHECK(engine->at("folders").contains("recordings"));
}

TEST_CASE("client: replies are kept until a change notice; the status is fresh every poll") {
  Engine e;
  LocalClient c(e);
  const auto components = c.query("components.describe");
  const auto list = c.query("pipeline.list");
  const auto status = c.query("status");
  c.poll();
  CHECK(c.query("components.describe") == components);  // no plugin turned on or off
  CHECK(c.query("pipeline.list") == list);        // nothing changed
  CHECK(c.query("status") != status);             // fetched again
  e.tracker().remove_step("oi.glints.blob");   // a change from elsewhere
  CHECK(c.query("pipeline.list") == list);        // seen at the next poll
  c.poll();
  CHECK(c.query("pipeline.list") != list);
  CHECK(c.query("components.describe") == components);
}

TEST_CASE("traces: the base columns, and the lines of a panel naming any output, each named") {
  Engine e;
  Tracker& t = e.tracker();
  t.settings().set("source.cameras.synthetic.frame_rate", 500.0);
  t.set_monitor_panels({"oi/pupil/center:center.x", "oi/pupil_approx/center"});
  const Json lines = t.panel_lines_json();
  CHECK(lines["oi/pupil/center:center.x"] == Json::array({{{"column", "left_pupil_center_x"}, {"label", "Left eye"}, {"eye", "left"}},
                                            {{"column", "right_pupil_center_x"}, {"label", "Right eye"}, {"eye", "right"}}}));
  std::vector<std::string> approx;
  for (const auto& l : lines["oi/pupil_approx/center"]) approx.push_back(l["column"]);
  REQUIRE_FALSE(approx.empty());
  // Its two numbers per eye: named by the eye and the part of the point.
  CHECK(lines["oi/pupil_approx/center"][0]["label"] == "Left eye, x");
  const auto kept = t.trace_columns();
  for (const auto& c : base_trace_columns()) CHECK(std::find(kept.begin(), kept.end(), c) != kept.end());
  for (const auto& c : approx) CHECK(std::find(kept.begin(), kept.end(), c) != kept.end());

  t.commands().invoke("tracking.start");
  REQUIRE(wait_for([&] { return t.trace_since(-1e300, 4000).time.size() > 200; }, 5.0));
  const Traces tr = t.trace_since(-1e300, 4000);
  REQUIRE(tr.names.size() == tr.columns.size());
  for (const auto& c : tr.columns) CHECK(c.size() == tr.time.size());
  for (std::size_t i = 1; i < tr.time.size(); ++i) CHECK(tr.frame_number[i] > tr.frame_number[i - 1]);
  auto measured = [&](const std::string& name) {
    const auto* col = tr.column(name);
    if (!col) return false;
    return std::any_of(col->begin(), col->end(), [](float v) { return !std::isnan(v); });
  };
  CHECK(measured("left_pupil_center_x"));
  CHECK(measured("right_pupil_size_area"));
  CHECK(measured(approx.front()));
  CHECK_FALSE(measured("head_angles_h"));  // nothing tracks the head here
  CHECK(tr.column("no_such_column") == nullptr);

  // A panel changed while tracking: its channel starts over (no other column's history in it).
  t.set_monitor_panels({"oi/pupil/center:center.x"});
  const auto after = t.trace_columns();
  CHECK(std::find(after.begin(), after.end(), approx.front()) == after.end());
  t.commands().invoke("tracking.stop");

  // Every line is named and says whose it is (UI-SPEC 6.1): both eyes together on the eye panels,
  // the head's angles by name, an output's several numbers by their fields. All the eye panels are the eye in the head
  // (no gaze in the world: issue #102).
  t.set_monitor_panels({"oi/eye/angles:h", "oi/eye/angles:v"});
  const Json named = t.panel_lines_json();
  const Json& eye_h = named["oi/eye/angles:h"];
  REQUIRE(eye_h.size() == 3);
  CHECK(eye_h[0]["column"] == "left_eye_angles_h");
  CHECK(eye_h[1]["column"] == "right_eye_angles_h");
  CHECK(eye_h[2]["column"] == "gaze_conjugate_angles_h");
  CHECK(eye_h[2]["label"] == "Both eyes");
  CHECK(eye_h[2]["eye"] == "both");
  REQUIRE(named["oi/eye/angles:v"].size() == 3);
  CHECK(named["oi/eye/angles:v"][2]["column"] == "gaze_conjugate_angles_v");
  t.set_monitor_panels({"oi/gaze/vergence"});
  const Json vergence = t.panel_lines_json()["oi/gaze/vergence"];
  REQUIRE(vergence.size() == 4);  // h, v, t and the Listing torsion
  CHECK(vergence[0]["label"] == "Horizontal vergence");  // (an output's whole panel: by its fields' names)
  CHECK(vergence[0]["eye"] == "");

  // An output's rings, outlines and weights are drawings, not traces: torsion's panel is its angle, and the panel of its
  // rings (the 12 wedges, the two rings of 36 points, the weights: an output of their own) has no line, whatever the
  // record list names.
  t.commands().invoke("pipeline.add", {{"component", "oi.torsion.iris"}});
  t.set_monitor_panels({"oi/torsion/angle", "oi/torsion/rings"});
  const Json panels = t.panel_lines_json();
  REQUIRE(panels["oi/torsion/angle"].size() == 2);  // the angle of each eye
  CHECK(panels["oi/torsion/rings"].empty());
}

TEST_CASE("panels are named from the output definitions: one number each for an eye's, a frame's together (D589)") {
  const auto h = panel_info("oi/eye/angles:h");
  REQUIRE(h);
  CHECK(h->title == "Eye horizontal");
  CHECK(h->units == "deg");
  CHECK(h->group == "Eye");
  const auto x = panel_info("oi/pupil/center:center.x");
  REQUIRE(x);
  CHECK(x->title == "Pupil center x");
  CHECK(x->units == "px");
  const auto head = panel_info("oi/head/angles");
  REQUIRE(head);
  CHECK(head->title == "Head angles");
  CHECK(head->units == "deg");
  const auto raw = panel_info("oi/torsion/angle");
  REQUIRE(raw);
  CHECK(raw->title == "Raw torsion");
  CHECK_FALSE(panel_info("horizontal"));  // a name of no output
  CHECK_FALSE(panel_info("oi/eye/angles:nope"));
  CHECK_FALSE(panel_info("oi/eye/orientation"));  // a quaternion: nothing to plot as a line
  CHECK(parse_panel("oi/eye/angles:h").field == "h");
  CHECK(parse_panel("oi/head/angles").field.empty());
  CHECK(default_panels({"oi/eye/angles", "oi/pupil/center"}) == std::vector<std::string>{"oi/eye/angles:h", "oi/eye/angles:v"});
  CHECK(default_panels({"oi/pupil/center"}) == std::vector<std::string>{"oi/pupil/center:center.x", "oi/pupil/center:center.y"});
}

TEST_CASE("history commands: traces.recent, events.recent, monitor.panels") {
  Engine e;
  LocalClient c(e);
  e.tracker().settings().set("source.cameras.synthetic.frame_rate", 500.0);
  c.call("tracking.start");
  REQUIRE(wait_for([&] { return c.trace_last(1e300, 10).time.size() >= 10; }, 5.0));
  const double before = c.now();
  c.call("event.add", {{"message", "stimulus on"}});

  const Json tr = c.call("traces.recent", {{"max_points", 50}, {"columns", {"left_pupil_center_x", "head_angles_h"}}});
  REQUIRE(tr["frame_number"].size() > 0);
  CHECK(tr["frame_number"].size() <= 51);
  CHECK(tr["time"].size() == tr["frame_number"].size());
  CHECK(tr["columns"].size() == 2);
  CHECK(tr["columns"]["left_pupil_center_x"].size() == tr["frame_number"].size());
  CHECK(tr["columns"]["head_angles_h"][0].is_null());  // not measured: null

  const Json ev = c.call("events.recent", {{"since", before}});
  bool stimulus = false;
  for (const auto& x : ev["events"]) {
    CHECK(x["host_time"].get<double>() > before);  // asked for by the engine's clock; its `time` is the set time
    stimulus = stimulus || x["message"] == "stimulus on";
  }
  CHECK(stimulus);
  // Reading history isn't logged as an event.
  for (const auto& x : c.recent_events()) CHECK(x.message.find("traces.recent") == std::string::npos);

  const auto panels = c.query("monitor.panels");
  CHECK_FALSE(panels->at("offered").empty());
  for (const auto& p : panels->at("offered")) {
    CHECK_FALSE(p.at("title").get<std::string>().empty());
    CHECK_FALSE(p.at("group").get<std::string>().empty());
  }
  for (const auto& id : panels->at("panels")) {
    CHECK(panels->at("info").contains(id.get<std::string>()));
    CHECK(panels->at("lines").contains(id.get<std::string>()));
  }

  // The client's view of the same: the tracker's, shared.
  const Display d = c.display();
  CHECK(d.sample);
  CHECK(c.trace_last(1e300, 4000).names == e.tracker().trace_columns());
  CHECK(c.now() >= before);
  c.call("tracking.stop");
}
